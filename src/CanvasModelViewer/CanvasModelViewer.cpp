// CanvasModelViewer.cpp : Defines the entry point for the application.
//

#include "pch.h"
#include "CanvasModelViewer.h"
#include "CanvasCore.h"
#include "CanvasGfx.h"
#include "CanvasFbx.h"
#include "QLogAdapter.h"
#include "TokenParser.h"
#include "InCommand.h"
#include <filesystem>
#include <sstream>
#include <iomanip>
#include <fstream>
#include <algorithm>
#include <cmath>
#include <conio.h>

using Canvas::Platform::Key;
using Canvas::Platform::MouseButton;

namespace
{

// The camera-mode indicator's text while the right mouse button controls the camera, and otherwise
constexpr const char *kCameraActiveText = "Camera: ACTIVE";
constexpr const char *kCameraIdleText = "Camera: hold right mouse button to control";

// A debug build runs with the graphics debug layer unless --gfx-validation says otherwise
#if defined(_DEBUG)
constexpr const char *kDefaultGfxValidation = "debug-layer";
#else
constexpr const char *kDefaultGfxValidation = "off";
#endif

//------------------------------------------------------------------------------------------------
// Decodes an FBX-imported texture (file path or embedded bytes) into an
// XGfxSurface and uploads pixels via the device copy queue. Returns false on
// any decode or upload failure; caller logs a warning and proceeds without
// the texture.
//------------------------------------------------------------------------------------------------
bool LoadFbxTexture(
    Canvas::XGfxDevice*                    pDevice,
    const Canvas::Fbx::ImportedTextureRef& ref,
    Gem::TGemPtr<Canvas::XGfxSurface>&     outSurface,
    Canvas::XLogger*                       pLogger)
{
    using namespace Canvas::Platform;

    outSurface = nullptr;

    Gem::TGemPtr<XImage> img;
    if (ref.Embedded && !ref.EmbeddedBytes.empty())
    {
        if (Gem::Failed(LoadImageData(ref.EmbeddedBytes.data(), ref.EmbeddedBytes.size(),
                Canvas::GfxFormat::R8G8B8A8_UNorm, &img, pLogger)))
        {
            Canvas::LogWarn(pLogger, "LoadFbxTexture: embedded decode failed for '%s'",
                ref.AbsoluteFilePath.c_str());
            return false;
        }
    }
    else
    {
        if (Gem::Failed(LoadImageData(ref.AbsoluteFilePath.c_str(), Canvas::GfxFormat::R8G8B8A8_UNorm, &img, pLogger)))
        {
            Canvas::LogWarn(pLogger, "LoadFbxTexture: file decode failed for '%s'",
                ref.AbsoluteFilePath.c_str());
            return false;
        }
    }

    Canvas::GfxSurfaceDesc desc = Canvas::GfxSurfaceDesc::SurfaceDesc2D(
        Canvas::GfxFormat::R8G8B8A8_UNorm, img->GetWidth(), img->GetHeight(),
        Canvas::GfxSurfaceFlags::ShaderResource);
    Gem::Result r = pDevice->CreateSurface(desc, &outSurface);
    if (Gem::Failed(r))
    {
        Canvas::LogWarn(pLogger, "LoadFbxTexture: CreateSurface failed for '%s'",
            ref.AbsoluteFilePath.c_str());
        outSurface = nullptr;
        return false;
    }

    const UINT rowPitch = img->GetWidth() * img->GetBytesPerPixel();
    r = pDevice->UploadTextureRegion(outSurface.Get(), 0, 0, 0, img->GetWidth(), img->GetHeight(),
        img->GetPixels(), rowPitch);
    if (Gem::Failed(r))
    {
        Canvas::LogWarn(pLogger, "LoadFbxTexture: UploadTextureRegion failed for '%s'",
            ref.AbsoluteFilePath.c_str());
        outSurface = nullptr;
        return false;
    }

    return true;
}

//------------------------------------------------------------------------------------------------
// Why an imported light adds nothing to the rendered image, or nullptr when it contributes. The
// composite shader lights with directional, point, spot and ambient lights; area lights import
// but contribute nothing yet, and neither does a light with zero intensity or a black color.
const char *NonContributingLightReason(const Canvas::Fbx::ImportedLight &light)
{
    if (light.Type == Canvas::LightType::Area)
        return "area lights are not rendered";
    if (light.Intensity <= 0.0f)
        return "zero intensity";
    if (std::max({ light.Color.X, light.Color.Y, light.Color.Z }) <= 0.0f)
        return "black color";
    return nullptr;
}

//------------------------------------------------------------------------------------------------
// The first camera bound to pNode, or nullptr.
Canvas::XCamera *FindBoundCamera(Canvas::XSceneNode *pNode)
{
    for (uint32_t i = 0; pNode && i < pNode->GetBoundElementCount(); ++i)
    {
        Gem::TGemPtr<Canvas::XCamera> pCamera;
        if (Gem::Succeeded(pNode->GetBoundElement(i)->QueryInterface(&pCamera)))
            return pCamera.Get();
    }
    return nullptr;
}

//------------------------------------------------------------------------------------------------
// The first camera bound to pNode or a node in its subtree, in pre-order, or nullptr.
Canvas::XCamera *FindCamera(Canvas::XSceneNode *pNode)
{
    if (!pNode)
        return nullptr;
    if (Canvas::XCamera *pCamera = FindBoundCamera(pNode))
        return pCamera;
    for (Canvas::XSceneNode *pChild = pNode->GetFirstChild(); pChild; pChild = pNode->GetNextChild(pChild))
    {
        if (Canvas::XCamera *pCamera = FindCamera(pChild))
            return pCamera;
    }
    return nullptr;
}

} // anonymous namespace

//------------------------------------------------------------------------------------------------
// D3D12 Agility SDK exports: the D3D12 runtime loads D3D12Core.dll from D3D12SDKPath when its
// SDK version matches D3D12SDKVersion.
//------------------------------------------------------------------------------------------------
extern "C" { __declspec(dllexport) extern const UINT D3D12SDKVersion = CANVAS_D3D12_SDK_VERSION; }
extern "C" { __declspec(dllexport) extern const char* D3D12SDKPath = ".\\D3D12\\"; }

//------------------------------------------------------------------------------------------------
// CConsole - allocates a dedicated console window for live log output.
// Only created when the "log --console" option is specified.  Never
// attaches to the parent terminal, avoiding the console-mode corruption
// that plagued earlier versions.
//------------------------------------------------------------------------------------------------
class CConsole
{
    FILE* m_stdout;
    FILE* m_stderr;

public:
    CConsole()
        : m_stdout(nullptr)
        , m_stderr(nullptr)
    {
        AllocConsole();
        SetConsoleTitleA("CanvasModelViewer - Log");
        freopen_s(&m_stdout, "CONOUT$", "w", stdout);
        freopen_s(&m_stderr, "CONOUT$", "w", stderr);
    }

    ~CConsole()
    {
        if (m_stdout) fclose(m_stdout);
        if (m_stderr) fclose(m_stderr);
        FreeConsole();
    }
};

//------------------------------------------------------------------------------------------------
class CLogSink : public QLog::Sink
{
    std::ofstream m_logFile;
    bool m_consoleOutput;

public:
    CLogSink(const std::filesystem::path& logFilePath, bool consoleOutput)
        : m_consoleOutput(consoleOutput)
    {
        if (!logFilePath.empty())
            m_logFile.open(logFilePath, std::ios::out | std::ios::trunc);
    }

    void Write(const QLog::Message& message) override
    {
        std::ostringstream oss;
        oss << QLog::FormatTimestamp(message) << QLog::ToString(message.level) << ": " << message.text << '\n';
        std::string formatted = oss.str();

        OutputDebugStringA(formatted.c_str());

        if (m_logFile.is_open())
        {
            m_logFile << formatted;
            m_logFile.flush();
        }

        if (m_consoleOutput)
        {
            fputs(formatted.c_str(), stdout);
        }
    }
};


//------------------------------------------------------------------------------------------------
class CApp
{
    std::string m_Title;
    Gem::TGemPtr<Canvas::XLogger> m_pLogger;
    Gem::TGemPtr<Canvas::Platform::XWindow> m_pWindow;
    Gem::TGemPtr<Canvas::Platform::XRawInput>  m_pInput;
    Gem::TGemPtr<Canvas::XEngine> m_pEngine;
    Gem::TGemPtr<Canvas::XGameSession> m_pSession;
    Gem::TGemPtr<Canvas::XWorld> m_pWorld;
    Gem::TGemPtr<Canvas::XCamera> m_pCamera;
    Gem::TGemPtr<Canvas::XPlugin> m_pGfxPlugin;
    Gem::TGemPtr<Canvas::XGfxDevice> m_pGfxDevice;
    Gem::TGemPtr<Canvas::XGfxSwapChain> m_pGfxSwapChain;
    Gem::TGemPtr<Canvas::XRenderer> m_pRenderer;
    Gem::TGemPtr<Canvas::XGfxMeshData> m_pCubeMesh;
    Gem::TGemPtr<Canvas::XMeshInstance> m_pCubeMeshInstance;
    Gem::TGemPtr<Canvas::XSceneNode> m_pDebugCubeNode;
    Gem::TGemPtr<Canvas::XFont> m_pFont;
    Gem::TGemPtr<Canvas::XFont> m_pFontMono;
    Gem::TGemPtr<Canvas::XLight> m_pSunLight;
    Gem::TGemPtr<Canvas::XLight> m_pAmbientLight;
    Gem::TGemPtr<Canvas::XUIGraph> m_pUIGraph;
    Gem::TGemPtr<Canvas::XUITextElement> m_pTitleText;
    Gem::TGemPtr<Canvas::XUITextElement> m_pFpsText;
    Gem::TGemPtr<Canvas::XUITextElement> m_pModeText;
    Gem::TGemPtr<Canvas::XUITextElement> m_pAnimText;
    int m_lastClientW = 0;   // last back-buffer size, for resize detection
    int m_lastClientH = 0;
    int m_exitFrameCount;  // -1 means don't exit automatically; >= 0 means exit after N frames
    bool m_logFps;
    bool m_startFullscreen = false;
    Canvas::GfxDebugSeverity m_gfxDebugSeverity = Canvas::GfxDebugSeverity::Warning;
    Canvas::GfxValidation m_gfxValidation = Canvas::GfxValidation::Off;
    std::string m_modeString;
    float m_fps = 0.0f;
    std::string m_fpsString;
    std::filesystem::path m_ModelPath;

    Gem::TGemPtr<Canvas::XModel> m_pModel;
    Gem::TGemPtr<Canvas::XWorldObject> m_pInstance;
    Gem::TGemPtr<Canvas::XAnimationController> m_pAnimCtrl;
    bool m_inBindPose = true;

    // Camera controller state
    float m_CameraYaw = 0.0f;    // Radians, around world Z (up)
    float m_CameraPitch = 0.0f;  // Radians, around camera right

    // Draws one view of the whole back buffer: the active camera's view of the world, then the
    // HUD.  Returns false, having logged why, when the frame fails.
    bool RenderFrame()
    {
        try
        {
            Gem::TGemPtr<Canvas::XGfxSurface> pBackBuffer;
            Gem::ThrowGemError(m_pGfxSwapChain->GetSurface(&pBackBuffer));

            Gem::ThrowGemError(m_pRenderer->BeginFrame());
            Gem::ThrowGemError(m_pRenderer->BeginView({ pBackBuffer, {} }));
            Gem::ThrowGemError(m_pRenderer->RenderSceneGraph(m_pCamera));
            Gem::ThrowGemError(m_pRenderer->RenderUIGraph(m_pUIGraph));
            Gem::ThrowGemError(m_pRenderer->EndView());
            Gem::ThrowGemError(m_pRenderer->EndFrame());
            Gem::ThrowGemError(m_pRenderer->Present(m_pGfxSwapChain));
        }
        catch (const Gem::GemError &e)
        {
            Canvas::LogError(m_pLogger.Get(), "Rendering failed: %s", Gem::GemResultString(e.Result()));
            return false;
        }
        return true;
    }

    void UpdateAnimText()
    {
        if (!m_pAnimText) return;
        char buf[256];
        const bool hasClips = m_pAnimCtrl && m_pAnimCtrl->GetClipCount() > 0;
        if (m_inBindPose || !hasClips)
        {
            const char* hint = hasClips ? "  (Enter = next)" : "";
            snprintf(buf, sizeof(buf), "Animation: Bind Pose%s", hint);
            m_pAnimText->SetText(buf);
        }
        else
        {
            const char * name = m_pAnimCtrl->GetClipName(m_pAnimCtrl->GetActiveClipIndex());
            snprintf(buf, sizeof(buf), "Animation: %s  (Enter = next)", name ? name : "?");
            m_pAnimText->SetText(buf);
        }
    }

    void FrameCameraToBounds(
        Canvas::XCamera *pCamera,
        Canvas::XSceneNode *pCameraNode,
        const Canvas::Math::AABB &bounds)
    {
        if (!pCameraNode || bounds.IsEmpty())
            return;

        const Canvas::Math::FloatVector4 sceneCenter = bounds.GetCenter();
        const Canvas::Math::FloatVector4 extents = bounds.GetExtents();
        const float radius = std::max(0.5f, sqrtf(extents[0] * extents[0] + extents[1] * extents[1] + extents[2] * extents[2]));

        float fov = static_cast<float>(Canvas::Math::Pi / 4.0);
        if (pCamera)
            fov = std::clamp(pCamera->GetFovAngle(), 0.2f, 2.8f);

        const float distance = std::max(2.0f, (radius / tanf(fov * 0.5f)) * 1.35f);
        // Imported models face +X; view them level from their front-right, at half their height
        // (the height of the bounds' center), looking at the center.
        const Canvas::Math::FloatVector4 viewDir = Canvas::Math::FloatVector4(-1.0f, 1.0f, 0.0f, 0.0f).Normalize();
        const Canvas::Math::FloatVector4 cameraPosition = sceneCenter - viewDir * distance;
        const Canvas::Math::FloatVector4 basisForward = (sceneCenter - cameraPosition).Normalize();
        const Canvas::Math::FloatVector4 worldUp(0.0f, 0.0f, 1.0f, 0.0f);

        Canvas::Math::FloatMatrix4x4 rotationMatrix = Canvas::Math::IdentityMatrix<float, 4, 4>();
        rotationMatrix[0] = basisForward;
        Canvas::Math::ComposePointToBasisVectors(worldUp, basisForward, rotationMatrix[1], rotationMatrix[2]);

        pCameraNode->SetLocalTranslation(cameraPosition);
        pCameraNode->SetLocalRotation(Canvas::Math::QuaternionFromRotationMatrix(rotationMatrix));

        if (pCamera)
        {
            const float nearClip = std::max(0.05f, distance - radius * 2.0f);
            const float farClip = std::max(nearClip + 100.0f, distance + radius * 4.0f);
            pCamera->SetNearClip(nearClip);
            pCamera->SetFarClip(farClip);
        }

        m_CameraYaw = atan2f(basisForward[1], basisForward[0]);
        m_CameraPitch = asinf(std::clamp(basisForward[2], -1.0f, 1.0f));
    }

    void LogCameraTransform(const char *label, Canvas::XCamera *pCamera)
    {
        if (!pCamera)
        {
            Canvas::LogWarn(m_pLogger.Get(), "%s: camera is null", label);
            return;
        }

        Canvas::XSceneNode *pNode = pCamera->GetAttachedNode();
        if (!pNode)
        {
            Canvas::LogWarn(m_pLogger.Get(), "%s: camera '%s' is not attached to a node", label, pCamera->GetName());
            return;
        }

        const Canvas::Math::FloatMatrix4x4 world = pNode->GetGlobalMatrix();
        const Canvas::Math::FloatVector4 position(world[3][0], world[3][1], world[3][2], 0.0f);
        const Canvas::Math::FloatVector4 forward(world[0][0], world[0][1], world[0][2], 0.0f);
        const Canvas::Math::FloatVector4 left(world[1][0], world[1][1], world[1][2], 0.0f);
        const Canvas::Math::FloatVector4 up(world[2][0], world[2][1], world[2][2], 0.0f);
        const float nearClip = pCamera->GetNearClip();
        const float farClip = pCamera->GetFarClip();
        const float fovAngle = pCamera->GetFovAngle();
        const float aspectRatio = pCamera->GetAspectRatio();

        Canvas::LogInfo(m_pLogger.Get(),
            "%s: camera='%s' pos=(%.3f, %.3f, %.3f) forward=(%.3f, %.3f, %.3f) left=(%.3f, %.3f, %.3f) up=(%.3f, %.3f, %.3f) near=%.3f far=%.3f fov=%.3f aspect=%.3f",
            label,
            pCamera->GetName(),
            position[0], position[1], position[2],
            forward[0], forward[1], forward[2],
            left[0], left[1], left[2],
            up[0], up[1], up[2],
            nearClip, farClip, fovAngle, aspectRatio);
    }

    void LogSceneBounds(const char *label, const Canvas::Math::AABB &bounds)
    {
        if (bounds.IsEmpty())
        {
            Canvas::LogWarn(m_pLogger.Get(), "%s: scene bounds empty", label);
            return;
        }

        const Canvas::Math::FloatVector4 minPoint = bounds.Min;
        const Canvas::Math::FloatVector4 maxPoint = bounds.Max;
        const Canvas::Math::FloatVector4 center = bounds.GetCenter();
        const Canvas::Math::FloatVector4 extents = bounds.GetExtents();
        const float radius = sqrtf(extents[0] * extents[0] + extents[1] * extents[1] + extents[2] * extents[2]);

        Canvas::LogInfo(m_pLogger.Get(),
            "%s: min=(%.3f, %.3f, %.3f) max=(%.3f, %.3f, %.3f) center=(%.3f, %.3f, %.3f) extents=(%.3f, %.3f, %.3f) radius=%.3f",
            label,
            minPoint[0], minPoint[1], minPoint[2],
            maxPoint[0], maxPoint[1], maxPoint[2],
            center[0], center[1], center[2],
            extents[0], extents[1], extents[2],
            radius);
    }

    void LogNodeTransform(const char *label, Canvas::XSceneNode *pNode)
    {
        if (!pNode)
        {
            Canvas::LogWarn(m_pLogger.Get(), "%s: node is null", label);
            return;
        }

        const Canvas::Math::FloatVector4 localTranslation = pNode->GetLocalTranslation();
        const Canvas::Math::FloatVector4 localScale = pNode->GetLocalScale();
        const Canvas::Math::FloatMatrix4x4 world = pNode->GetGlobalMatrix();
        const Canvas::Math::FloatVector4 worldPosition(world[3][0], world[3][1], world[3][2], 0.0f);
        const float basisXLen = sqrtf(world[0][0] * world[0][0] + world[0][1] * world[0][1] + world[0][2] * world[0][2]);
        const float basisYLen = sqrtf(world[1][0] * world[1][0] + world[1][1] * world[1][1] + world[1][2] * world[1][2]);
        const float basisZLen = sqrtf(world[2][0] * world[2][0] + world[2][1] * world[2][1] + world[2][2] * world[2][2]);

        Canvas::LogInfo(m_pLogger.Get(),
            "%s: node='%s' localT=(%.3f, %.3f, %.3f) localS=(%.3f, %.3f, %.3f) worldPos=(%.3f, %.3f, %.3f) worldScale=(%.3f, %.3f, %.3f)",
            label,
            pNode->GetName(),
            localTranslation[0], localTranslation[1], localTranslation[2],
            localScale[0], localScale[1], localScale[2],
            worldPosition[0], worldPosition[1], worldPosition[2],
            basisXLen, basisYLen, basisZLen);
    }

    void LogCameraAffineMatrix(const char *label, Canvas::XCamera *pCamera)
    {
        if (!pCamera)
            return;

        Canvas::XSceneNode *pNode = pCamera->GetAttachedNode();
        if (!pNode)
            return;

        const Canvas::Math::FloatMatrix4x4 world = pNode->GetGlobalMatrix();
        Canvas::LogInfo(m_pLogger.Get(),
            "%s: [[%.6f %.6f %.6f][%.6f %.6f %.6f][%.6f %.6f %.6f][%.6f %.6f %.6f]]",
            label,
            world[0][0], world[0][1], world[0][2],
            world[1][0], world[1][1], world[1][2],
            world[2][0], world[2][1], world[2][2],
            world[3][0], world[3][1], world[3][2]);
    }



    // Ambient fill plus a sun from above the default camera's side, so models without
    // lights are visible.
    void AddDefaultLights(Canvas::XEngine *pEngine, Canvas::XWorld *pWorld)
    {
        Gem::TGemPtr<Canvas::XLight> pAmbientLight;
        Gem::ThrowGemError(pEngine->CreateLight(Canvas::LightType::Ambient, &pAmbientLight, "DefaultAmbientLight"));
        pAmbientLight->SetColor(Canvas::Math::FloatVector4(0.15f, 0.15f, 0.2f, 0.0f));
        pAmbientLight->SetIntensity(1.0f);

        Gem::TGemPtr<Canvas::XSceneNode> pAmbientNode;
        Gem::ThrowGemError(pEngine->CreateSceneNode(&pAmbientNode, "DefaultAmbientLightNode"));
        Gem::ThrowGemError(pAmbientNode->BindElement(pAmbientLight));
        Gem::ThrowGemError(pWorld->GetRootNode()->AddChild(pAmbientNode));

        Gem::TGemPtr<Canvas::XLight> pSunLight;
        Gem::ThrowGemError(pEngine->CreateLight(Canvas::LightType::Directional, &pSunLight, "DefaultSunLight"));
        pSunLight->SetColor(Canvas::Math::FloatVector4(1.0f, 0.95f, 0.85f, 0.0f));
        pSunLight->SetIntensity(1.0f);

        // A directional light emits along its node's +X (forward) row.
        Gem::TGemPtr<Canvas::XSceneNode> pSunNode;
        Gem::ThrowGemError(pEngine->CreateSceneNode(&pSunNode, "DefaultSunLightNode"));
        Gem::ThrowGemError(pSunNode->BindElement(pSunLight));
        {
            const Canvas::Math::FloatVector4 up(0.0f, 0.0f, 1.0f, 0.0f);
            Canvas::Math::FloatMatrix4x4 sunRotation = Canvas::Math::IdentityMatrix<float, 4, 4>();
            sunRotation[0] = Canvas::Math::FloatVector4(-0.4f, 0.3f, -1.0f, 0.0f).Normalize();
            Canvas::Math::ComposePointToBasisVectors(up, sunRotation[0], sunRotation[1], sunRotation[2]);
            pSunNode->SetLocalRotation(Canvas::Math::QuaternionFromRotationMatrix(sunRotation));
        }
        Gem::ThrowGemError(pWorld->GetRootNode()->AddChild(pSunNode));

        m_pAmbientLight = pAmbientLight;
        m_pSunLight = pSunLight;
    }

    bool TryLoadImportedScene(
        Canvas::XEngine *pEngine,
        Canvas::XWorld *pWorld,
        Canvas::XCamera *pDefaultCamera,
        Canvas::XSceneNode *pDefaultCameraNode)
    {
        Canvas::XGfxDevice *pDevice = pWorld->GetDevice();
        try
        {
        if (m_ModelPath.empty())
        {
            Canvas::LogError(m_pLogger.Get(), "No --fbx path provided; CanvasModelViewer requires a model path");
            return false;
        }

        const std::filesystem::path requestedPath = m_ModelPath;
        std::error_code pathEc;
        const std::filesystem::path resolvedPath = std::filesystem::absolute(requestedPath, pathEc);
        const std::filesystem::path importPath = pathEc ? requestedPath : resolvedPath;

        std::error_code cwdEc;
        const std::filesystem::path cwdPath = std::filesystem::current_path(cwdEc);
        const std::string cwdString = cwdEc ? std::string("<unavailable>") : cwdPath.string();

        Canvas::LogInfo(m_pLogger.Get(), "FBX request path: '%s'", requestedPath.string().c_str());
        Canvas::LogInfo(m_pLogger.Get(), "FBX resolved path: '%s'", importPath.string().c_str());
        Canvas::LogInfo(m_pLogger.Get(), "Process working directory: '%s'", cwdString.c_str());

        std::error_code existsEc;
        if (!std::filesystem::exists(importPath, existsEc))
        {
            Canvas::LogError(m_pLogger.Get(), "FBX file not found: '%s'", importPath.string().c_str());
            return false;
        }

        Canvas::Fbx::ImportOptions options;
        Canvas::Fbx::ImportedScene imported;

        const std::wstring widePath = importPath.wstring();
        Canvas::LogInfo(m_pLogger.Get(), "Calling FBX importer...");
        const Gem::Result importResult = Canvas::Fbx::ImportScene(widePath.c_str(), options, &imported);
        Canvas::LogInfo(m_pLogger.Get(), "FBX importer returned %s", Gem::GemResultString(importResult));
        Canvas::LogInfo(m_pLogger.Get(), "FBX import counts: meshes=%zu lights=%zu nodes=%zu diagnostics=%zu",
            imported.Meshes.size(), imported.Lights.size(), imported.Nodes.size(), imported.Diagnostics.size());

        for (const Canvas::Fbx::ImportDiag &diag : imported.Diagnostics)
        {
            if (diag.Level == Canvas::Fbx::DiagLevel::Error)
                Canvas::LogError(m_pLogger.Get(), "FBX: %s", diag.Message.c_str());
            else if (diag.Level == Canvas::Fbx::DiagLevel::Warning)
                Canvas::LogWarn(m_pLogger.Get(), "FBX: %s", diag.Message.c_str());
            else
                Canvas::LogInfo(m_pLogger.Get(), "FBX: %s", diag.Message.c_str());
        }

        bool hasImportErrors = Gem::Failed(importResult);
        for (const Canvas::Fbx::ImportDiag &diag : imported.Diagnostics)
        {
            if (diag.Level == Canvas::Fbx::DiagLevel::Error)
            {
                hasImportErrors = true;
                break;
            }
        }

        if (hasImportErrors || imported.Meshes.empty())
        {
            Canvas::LogError(m_pLogger.Get(), "FBX import failed or produced no meshes: %s", m_ModelPath.string().c_str());
            return false;
        }

        LogSceneBounds("Imported scene bounds", imported.SceneBounds);

        // -----------------------------------------------------------------
        // Build XModel from imported FBX data
        // -----------------------------------------------------------------
        Canvas::XLogger *pLocalLogger = m_pLogger.Get();
        Canvas::Fbx::BuildModelOptions buildOpts;
        buildOpts.pModelName = importPath.filename().string().c_str();
        buildOpts.pLogger = pLocalLogger;
        buildOpts.TextureLoader = [pLocalLogger](
            Canvas::XGfxDevice *pDev,
            const Canvas::Fbx::ImportedTextureRef &ref,
            Canvas::XGfxSurface **ppSurface) -> bool
        {
            Gem::TGemPtr<Canvas::XGfxSurface> surface;
            if (!LoadFbxTexture(pDev, ref, surface, pLocalLogger))
                return false;
            *ppSurface = surface.Detach();
            return true;
        };

        Gem::TGemPtr<Canvas::XModel> pModel;
        Gem::ThrowGemError(Canvas::Fbx::BuildModel(pEngine, pDevice, imported, buildOpts, &pModel));

        // -----------------------------------------------------------------
        // Instantiate model into the world
        // -----------------------------------------------------------------
        Gem::TGemPtr<Canvas::XWorldObject> pInstance;
        Gem::ThrowGemError(pEngine->CreateWorldObject(pModel, &pInstance));
        Gem::ThrowGemError(pWorld->AddWorldObject(pInstance));
        Gem::ThrowGemError(pWorld->PlaceObject(pInstance, pWorld->GetRootNode(), false));

        m_pModel = pModel;
        m_pInstance = pInstance;

        // Store animation controller (null for static models with no clips)
        if (Canvas::XAnimationController *pAnimCtrl = pInstance->GetRootNode()->GetAnimationController())
        {
            m_pAnimCtrl = pAnimCtrl;
            m_pAnimCtrl->ResetToBindPose();
            m_inBindPose = true;
        }
        else
        {
            m_pAnimCtrl = nullptr;
            m_inBindPose = true;
        }

        // -----------------------------------------------------------------
        // Default lighting for scenes that bring no lights of their own,
        // typically character and prop models. A scene's own lights are
        // kept even when they do not contribute, since they may be meant
        // to be driven externally.
        // -----------------------------------------------------------------
        if (imported.Lights.empty())
        {
            Canvas::LogInfo(m_pLogger.Get(), "Imported scene has no lights; adding default ambient and sun lights");
            AddDefaultLights(pEngine, pWorld);
        }
        for (const Canvas::Fbx::ImportedLight &light : imported.Lights)
        {
            if (const char *reason = NonContributingLightReason(light))
                Canvas::LogWarn(m_pLogger.Get(), "Imported light '%s' does not contribute to the scene: %s",
                    light.Name.c_str(), reason);
        }

        // -----------------------------------------------------------------
        // Camera selection: the camera on the instance's node for the
        // imported scene's camera node, found by name, or else the
        // instance's first camera
        // -----------------------------------------------------------------
        Canvas::XCamera *pSelectedCamera = nullptr;
        if (imported.ActiveCameraNodeIndex >= 0)
        {
            const std::string &cameraNodeName =
                imported.Nodes[static_cast<size_t>(imported.ActiveCameraNodeIndex)].Name;
            if (!cameraNodeName.empty())
                pSelectedCamera = FindBoundCamera(pInstance->FindNode(cameraNodeName.c_str()));
        }
        if (!pSelectedCamera)
            pSelectedCamera = FindCamera(pInstance->GetRootNode());

        if (pSelectedCamera)
        {
            m_pCamera = pSelectedCamera;
            LogCameraTransform("Imported active camera", pSelectedCamera);
            LogCameraAffineMatrix("Imported camera affine", pSelectedCamera);

            // Keep mouse-look deltas aligned with imported camera orientation.
            Canvas::XSceneNode *pActiveNode = pSelectedCamera->GetAttachedNode();
            if (pActiveNode)
            {
                const Canvas::Math::FloatMatrix4x4 world = pActiveNode->GetGlobalMatrix();
                const Canvas::Math::FloatVector4 forward(world[0][0], world[0][1], world[0][2], 0.0f);
                m_CameraYaw = atan2f(forward[1], forward[0]);
                m_CameraPitch = asinf(std::clamp(forward[2], -1.0f, 1.0f));
            }
            else
            {
                Canvas::LogWarn(m_pLogger.Get(), "Selected imported camera is not attached to a node; using default viewer camera framing");
                if (pDefaultCamera && pDefaultCameraNode)
                {
                    m_pCamera = pDefaultCamera;
                    FrameCameraToBounds(pDefaultCamera, pDefaultCameraNode, imported.SceneBounds);
                    LogCameraTransform("Fallback default camera", pDefaultCamera);
                    LogCameraAffineMatrix("Fallback default camera affine", pDefaultCamera);
                }
                else
                {
                    Canvas::LogError(m_pLogger.Get(), "No usable attached camera available after import");
                    return false;
                }
            }
        }
        else if (pDefaultCamera && pDefaultCameraNode)
        {
            m_pCamera = pDefaultCamera;
            FrameCameraToBounds(pDefaultCamera, pDefaultCameraNode, imported.SceneBounds);
            LogCameraTransform("Fallback default camera", pDefaultCamera);
            LogCameraAffineMatrix("Fallback default camera affine", pDefaultCamera);
            Canvas::LogWarn(m_pLogger.Get(), "Imported scene has no cameras; using default viewer camera framing");
        }
        else
        {
            Canvas::LogError(m_pLogger.Get(), "No usable camera available after import");
            return false;
        }
        Canvas::LogInfo(m_pLogger.Get(), "Loaded FBX scene '%s' (%zu meshes, %zu lights, %zu cameras, %zu nodes, %zu animation clips)",
            m_ModelPath.string().c_str(),
            imported.Meshes.size(),
            imported.Lights.size(),
            imported.Cameras.size(),
            imported.Nodes.size(),
            imported.AnimationClips.size());
        UpdateAnimText();
        return true;
        }
        catch (const std::bad_alloc&)
        {
            Canvas::LogError(m_pLogger.Get(), "Out of memory while importing/building FBX scene '%s'", m_ModelPath.string().c_str());
            return false;
        }
        catch (const Gem::GemError& e)
        {
            Canvas::LogError(m_pLogger.Get(), "Gem error while importing/building FBX scene '%s': %s",
                m_ModelPath.string().c_str(),
                GemResultString(e.Result()));
            return false;
        }
        catch (const std::exception& e)
        {
            Canvas::LogError(m_pLogger.Get(), "Exception while importing/building FBX scene '%s': %s",
                m_ModelPath.string().c_str(),
                e.what());
            return false;
        }
    }

public:
    CApp(
        const char * szTitle,
        Gem::TGemPtr<Canvas::XLogger> pLogger,
        int exitFrameCount = -1,
        bool logFps = false,
        std::filesystem::path modelPath = {},
        bool startFullscreen = false,
        Canvas::GfxDebugSeverity gfxDebugSeverity = Canvas::GfxDebugSeverity::Warning,
        Canvas::GfxValidation gfxValidation = Canvas::GfxValidation::Off) :
        m_pLogger(pLogger),
        m_Title(szTitle),
        m_exitFrameCount(exitFrameCount),
        m_logFps(logFps),
        m_startFullscreen(startFullscreen),
        m_gfxDebugSeverity(gfxDebugSeverity),
        m_gfxValidation(gfxValidation),
        m_ModelPath(std::move(modelPath))
        {
        }

    ~CApp() 
    {
    };

    bool Initialize()
    {
        Canvas::CFunctionSentinel sentinel("CApp::Initialize", m_pLogger.Get());
        const char* initStep = "startup";

        // Construct the CWindow
        try
        {
            initStep = "create_window";
            {
                Canvas::Platform::WindowDesc wdesc;
                wdesc.Title     = m_Title.c_str();
                wdesc.Width     = 1280;
                wdesc.Height    = 768;
                Gem::ThrowGemError(Canvas::Platform::CreatePlatformWindow(wdesc, &m_pWindow, &m_pInput));
            }
            m_pWindow->Show();

            // Apply startup fullscreen before the swap chain is created so the
            // back buffers are sized to the monitor from the outset.
            if (m_startFullscreen)
                m_pWindow->SetFullscreen(true);

            initStep = "load_graphics_plugin";
            // Load the graphics plugin
            Gem::TGemPtr<Canvas::XPlugin> pGfxPlugin;
            Gem::ThrowGemError(Canvas::LoadPluginLibrary("CanvasGfx12.dll", &pGfxPlugin));
            Gem::TGemPtr<Canvas::XGfxBackend> pGfxBackend;
            Gem::ThrowGemError(pGfxPlugin->QueryInterface(&pGfxBackend));

            initStep = "create_canvas";
            // Create the engine, with its graphics device and renderer
            Canvas::EngineDesc engineDesc;
            engineDesc.pLogger = m_pLogger;
            engineDesc.pGraphicsBackend = pGfxBackend;
            engineDesc.GraphicsValidation = m_gfxValidation;
            Gem::TGemPtr<Canvas::XEngine> pEngine;
            Gem::ThrowGemError(Canvas::CreateEngine(engineDesc, &pEngine));
            Gem::TGemPtr<Canvas::XGfxDevice> pDevice = pEngine->GetGfxDevice();
            Gem::TGemPtr<Canvas::XRenderer> pRenderer = pEngine->GetRenderer();

            // Cap graphics debug-layer verbosity per the --gfx-max-sev option
            // (no-op when the device runs without validation).
            pDevice->SetDebugMessageSeverity(m_gfxDebugSeverity);

            initStep = "create_game";
            Gem::TGemPtr<Canvas::XGameSession> pSession;
            Gem::ThrowGemError(pEngine->EmplaceGameSession("ModelViewer", &pSession));

            initStep = "create_world";
            Gem::TGemPtr<Canvas::XWorld> pWorld;
            Gem::ThrowGemError(pSession->EmplaceWorld("MainWorld", &pWorld));
            Gem::ThrowGemError(pSession->ActivateWorld(pWorld));

            initStep = "create_swap_chain";
            // Create the swapchain
            Gem::TGemPtr<Canvas::XGfxSwapChain> pSwapChain;
            Gem::ThrowGemError(pDevice->CreateSwapChain(m_pWindow->GetNativeWindow(), true, &pSwapChain, Canvas::GfxFormat::R16G16B16A16_Float, 4));

            initStep = "create_camera";
            Gem::TGemPtr<Canvas::XCamera> pCamera;
            Gem::ThrowGemError(pEngine->CreateCamera(&pCamera, "MainCamera"));
            pCamera->SetName("MainCamera");
            pCamera->SetNearClip(0.1f);
            pCamera->SetFarClip(1000.f);
            pCamera->SetFovAngle(float(Canvas::Math::Pi / 4));
            Gem::TGemPtr<Canvas::XSceneNode> pCameraNode;
            Gem::ThrowGemError(pEngine->CreateSceneNode(&pCameraNode, "MainCameraNode"));
            pCameraNode->SetName("MainCameraNode");
            Gem::ThrowGemError(pCameraNode->BindElement(pCamera));
            
            // Position the camera
            Canvas::Math::FloatVector4 cameraPosition(7.0f, -7.0f, 5.0f, 0.0f);
            pCameraNode->SetLocalTranslation(cameraPosition);
            
            // Create a look-at rotation to face the origin
            // Camera is at (0, -2, 1), looking at origin (0, 0, 0)
            Canvas::Math::FloatVector4 basisForward =
                (Canvas::Math::FloatVector4(0.0f, 0.0f, 0.0f, 0.0f) - cameraPosition).Normalize();
            
            // World up is Z-up
            Canvas::Math::FloatVector4 worldUp(0.0f, 0.0f, 1.0f, 0.0f); // Z-up world
            
            // Build rotation matrix and compose basis vectors directly into rows
            Canvas::Math::FloatMatrix4x4 rotationMatrix = Canvas::Math::IdentityMatrix<float, 4, 4>();
            rotationMatrix[0] = basisForward;
            Canvas::Math::ComposePointToBasisVectors(worldUp, basisForward, rotationMatrix[1], rotationMatrix[2]);

            // Convert rotation matrix to quaternion
            Canvas::Math::FloatQuaternion cameraRotation = Canvas::Math::QuaternionFromRotationMatrix(rotationMatrix);
            pCameraNode->SetLocalRotation(cameraRotation);
            LogCameraAffineMatrix("Default camera created affine", pCamera);

            // Initialize camera yaw/pitch from the look direction
            m_CameraYaw = atan2f(basisForward[1], basisForward[0]);
            m_CameraPitch = asinf(std::clamp(basisForward[2], -1.0f, 1.0f));
            
            pWorld->GetRootNode()->AddChild(pCameraNode);

            initStep = "load_or_build_world";
            if (!TryLoadImportedScene(pEngine, pWorld, pCamera, pCameraNode))
            {
                Canvas::LogError(m_pLogger.Get(), "Failed to load model scene; initialization aborted");
                return false;
            }

            initStep = "load_fonts";
            // Initialize text rendering
            // Fonts are bundled at bin/fonts/ alongside the executable (fetched at CMake configure time).
            Gem::TGemPtr<Canvas::XFont> pFont;
            Gem::TGemPtr<Canvas::XFont> pFontMono;

            wchar_t exePath[MAX_PATH] = {};
            GetModuleFileNameW(nullptr, exePath, MAX_PATH);
            std::filesystem::path fontsDir =
                std::filesystem::path(exePath).parent_path() / "fonts";

            auto LoadFont = [&](const std::filesystem::path& path, const char * name) -> Gem::TGemPtr<Canvas::XFont>
            {
                std::ifstream f(path, std::ios::binary | std::ios::ate);
                if (!f.is_open())
                {
                    Canvas::LogError(m_pLogger.Get(), "Cannot open font file: %s", path.string().c_str());
                    Gem::ThrowGemError(Gem::Result::NotFound);
                }
                size_t size = static_cast<size_t>(f.tellg());
                f.seekg(0);
                std::vector<uint8_t> data(size);
                f.read(reinterpret_cast<char*>(data.data()), size);

                Gem::TGemPtr<Canvas::XFont> pF;
                Gem::ThrowGemError(pEngine->CreateFont(data.data(), data.size(), name, &pF));
                Canvas::LogInfo(m_pLogger.Get(), "Loaded font: %s", name);
                return pF;
            };

            pFont     = LoadFont(fontsDir / "Inter-Regular.ttf",         "Inter");
            pFontMono = LoadFont(fontsDir / "JetBrainsMono-Regular.ttf", "JetBrainsMono");

            initStep = "create_ui_graph";
            // Create the world's UI graph for the HUD
            Gem::TGemPtr<Canvas::XUIGraph> pUIGraph;
            Gem::ThrowGemError(pWorld->CreateUIGraph(&pUIGraph));

            // Single HUD node for all UI elements
            Gem::TGemPtr<Canvas::XUINode> pHudNode;
            Gem::ThrowGemError(pUIGraph->CreateNode(nullptr, &pHudNode));
            pHudNode->SetLocalPosition(Canvas::Math::FloatVector2(6.0f, 6.0f));

            // HUD background panel
            // A rounded panel, its border thin and gray but for an accent edge on the left, which
            // tapers and blends into the gray around the left corners
            pHudNode->SetSize(Canvas::Math::FloatVector2(428.0f, 116.0f));
            pHudNode->SetBackgroundColor(Canvas::UIColor{ 0.125f, 0.125f, 0.125f, 0.75f });
            pHudNode->SetCornerRadii({ 12.0f, 12.0f, 12.0f, 12.0f });
            pHudNode->SetBorderWidths({ 5.0f, 1.5f, 1.5f, 1.5f });
            Canvas::UIBorderColors hudBorder;
            hudBorder.Left = Canvas::UIColor{ 0.3f, 0.6f, 1.0f, 1.0f };
            hudBorder.Top = hudBorder.Right = hudBorder.Bottom = Canvas::UIColor{ 0.6f, 0.6f, 0.65f, 0.6f };
            pHudNode->SetBorderColors(hudBorder);

            // Title text
            Gem::TGemPtr<Canvas::XUITextElement> pTitleText;
            Gem::ThrowGemError(pEngine->CreateUITextElement(&pTitleText));
            pHudNode->BindElement(pTitleText);
            pTitleText->SetLocalOffset(Canvas::Math::FloatVector2(12.0f, 4.0f));
            pTitleText->SetFont(pFont);
            {
                Canvas::TextLayoutConfig titleConfig;
                titleConfig.FontSize = 32.0f;
                titleConfig.Color = Canvas::UIColor{ 1.0f, 1.0f, 1.0f, 1.0f };
                pTitleText->SetLayoutConfig(titleConfig);
            }
            pTitleText->SetText("Canvas Model Viewer");

            // FPS text
            Gem::TGemPtr<Canvas::XUITextElement> pFpsText;
            Gem::ThrowGemError(pEngine->CreateUITextElement(&pFpsText));
            pHudNode->BindElement(pFpsText);
            pFpsText->SetLocalOffset(Canvas::Math::FloatVector2(12.0f, 40.0f));
            pFpsText->SetFont(pFontMono);
            {
                Canvas::TextLayoutConfig monoConfig;
                monoConfig.FontSize = 18.0f;
                monoConfig.Color = Canvas::UIColor{ 0.8f, 0.8f, 0.8f, 1.0f };
                pFpsText->SetLayoutConfig(monoConfig);
            }
            pFpsText->SetText("FPS: --");

            // Camera-mode indicator text
            Gem::TGemPtr<Canvas::XUITextElement> pModeText;
            Gem::ThrowGemError(pEngine->CreateUITextElement(&pModeText));
            pHudNode->BindElement(pModeText);
            pModeText->SetLocalOffset(Canvas::Math::FloatVector2(12.0f, 64.0f));
            pModeText->SetFont(pFontMono);
            {
                Canvas::TextLayoutConfig modeConfig;
                modeConfig.FontSize = 18.0f;
                modeConfig.Color = Canvas::UIColor{ 0.4f, 1.0f, 0.4f, 1.0f };
                pModeText->SetLayoutConfig(modeConfig);
            }
            pModeText->SetText(kCameraIdleText);

            // Animation indicator text
            Gem::TGemPtr<Canvas::XUITextElement> pAnimText;
            Gem::ThrowGemError(pEngine->CreateUITextElement(&pAnimText));
            pHudNode->BindElement(pAnimText);
            pAnimText->SetLocalOffset(Canvas::Math::FloatVector2(12.0f, 84.0f));
            pAnimText->SetFont(pFontMono);
            {
                Canvas::TextLayoutConfig animConfig;
                animConfig.FontSize = 18.0f;
                animConfig.Color = Canvas::UIColor{ 0.8f, 0.8f, 0.4f, 1.0f };
                pAnimText->SetLayoutConfig(animConfig);
            }
            pAnimText->SetText("Animation: (none)");

            initStep = "finalize_members";
            m_pGfxPlugin.Attach(pGfxPlugin.Detach());
            m_pGfxDevice.Attach(pDevice.Detach());
            m_pRenderer.Attach(pRenderer.Detach());
            m_pGfxSwapChain.Attach(pSwapChain.Detach());
            if (!m_pCamera.Get())
                m_pCamera.Attach(pCamera.Detach());
            m_pEngine.Attach(pEngine.Detach());
            m_pSession.Attach(pSession.Detach());
            m_pWorld.Attach(pWorld.Detach());
            m_pFont.Attach(pFont.Detach());
            m_pFontMono.Attach(pFontMono.Detach());
            m_pUIGraph.Attach(pUIGraph.Detach());
            m_pTitleText.Attach(pTitleText.Detach());
            m_pFpsText.Attach(pFpsText.Detach());
            m_pModeText.Attach(pModeText.Detach());
            m_pAnimText.Attach(pAnimText.Detach());

            UpdateAnimText();  // now that m_pAnimText is live, set the correct initial text

            return true;
        }
        catch (std::bad_alloc &)
        {
            Canvas::LogError(m_pLogger.Get(), "Initialize failed at step '%s' with std::bad_alloc", initStep);
            sentinel.SetResultCode(Gem::Result::OutOfMemory);
            return false;
        }
        catch (Gem::GemError &e)
        {
            Canvas::LogError(m_pLogger.Get(), "Initialize failed at step '%s' with Gem::Result=%s",
                initStep,
                GemResultString(e.Result()));
            sentinel.SetResultCode(e.Result());
            return false;
        }
    }

    int Execute()
    {
        using clock = std::chrono::high_resolution_clock;
        using time_point = std::chrono::time_point<clock>;

        bool running = true;
        float dtime = 0.0;
        size_t fpsCounter = 0;
        time_point prevTime{};
        time_point fpsTime = clock::now();
        int frameCount = 0;  // Track frames for auto-exit

        // Camera control constants
        constexpr float kMoveSpeed = 3.0f;          // units per second
        constexpr float kMouseSensitivity = 0.003f;  // radians per pixel (~360° over ~2094 px ≈ 8 inches at 96 DPI)
        constexpr float kPitchLimit = static_cast<float>(Canvas::Math::Pi / 2.0) - 0.01f;

        // RAII guard to release mouse capture on exit (normal or exceptional).
        struct CursorGuard
        {
            Canvas::Platform::XWindow* pWindow;
            ~CursorGuard() { pWindow->SetMouseCaptured(false); }
        } cursorGuard{m_pWindow.Get()};

        for (; running;)
        {
            time_point currTime = clock::now();
            if(prevTime != time_point{})
            {
                dtime = std::chrono::duration<float>(currTime - prevTime).count();
            }
            prevTime = currTime;

            float fpsDTime = std::chrono::duration<float>(currTime - fpsTime).count();
            if (fpsDTime > 1.0f)
            {
                m_fps = fpsCounter / fpsDTime;
                if (m_logFps) Canvas::LogInfo(m_pLogger.Get(), "FPS: %.1f", m_fps);
                fpsTime = currTime;
                fpsCounter = 0;
            }
            ++fpsCounter;
            ++frameCount;

            //==================================================================
            // Resize handling: keep the swap-chain back buffers and the HUD's
            // bounds in sync with the window client area (covers manual
            // resize and Alt+Enter / --fullscreen toggles).
            //==================================================================
            {
                int cw = 0, ch = 0;
                m_pWindow->GetClientSize(cw, ch);
                if (cw > 0 && ch > 0 && (cw != m_lastClientW || ch != m_lastClientH))
                {
                    m_pGfxSwapChain->ResizeBuffers(static_cast<uint32_t>(cw), static_cast<uint32_t>(ch));
                    if (m_pUIGraph.Get())
                        m_pUIGraph->SetBounds({ 0, 0, cw, ch });
                    m_lastClientW = cw;
                    m_lastClientH = ch;
                }
            }

            //==================================================================
            // Camera controller: mouse look + WASD movement
            //==================================================================

            // Track focus changes - release/acquire mouse capture as needed
            const bool hasFocus = m_pWindow->HasFocus();

            // Alt+Enter toggles borderless fullscreen.  Edge-detected via raw input
            // (IsKeyPressed fires once per physical press), so holding the combo
            // does not repeatedly toggle.
            if (hasFocus && (m_pInput->IsKeyDown(Key::LeftAlt) || m_pInput->IsKeyDown(Key::RightAlt)) && m_pInput->IsKeyPressed(Key::Enter))
                m_pWindow->SetFullscreen(!m_pWindow->IsFullscreen());

            // Enter cycles through available animation clips
            if (hasFocus && m_pInput->IsKeyPressed(Key::Enter) && m_pAnimCtrl)
            {
                if (m_inBindPose)
                {
                    if (m_pAnimCtrl->GetClipCount() > 0)
                    {
                        if (Gem::Succeeded(m_pAnimCtrl->Play(0, 0.2f)))
                            m_inBindPose = false;
                    }
                }
                else
                {
                    const uint32_t next = m_pAnimCtrl->GetActiveClipIndex() + 1;
                    if (next >= m_pAnimCtrl->GetClipCount())
                    {
                        m_pAnimCtrl->ResetToBindPose();
                        m_inBindPose = true;
                    }
                    else
                    {
                        if (Gem::Failed(m_pAnimCtrl->Play(next, 0.2f)))
                            Canvas::LogWarn(m_pLogger.Get(), "Animation: Play(%u) failed", next);
                    }
                }
                UpdateAnimText();
            }

            // Holding the right mouse button controls the camera: it captures the mouse, which
            // hides the cursor, and mouse look and WASD move the camera.  Otherwise the pointer
            // is free.
            const bool cameraControl = hasFocus && m_pInput->IsMouseButtonDown(MouseButton::Right);
            if (cameraControl != m_pWindow->IsMouseCaptured())
                m_pWindow->SetMouseCaptured(cameraControl);

            float dx = 0.0f;
            float dy = 0.0f;
            bool rotated = false;
            if (m_pWindow->IsMouseCaptured())
            {
                m_pInput->GetMouseDelta(dx, dy);

                if (fabsf(dx) > 0.0f || fabsf(dy) > 0.0f)
                {
                    m_CameraYaw   -= dx * kMouseSensitivity;
                    m_CameraPitch -= dy * kMouseSensitivity;
                    m_CameraPitch = std::clamp(m_CameraPitch, -kPitchLimit, kPitchLimit);
                    rotated = true;
                }
            }

            // Build camera orientation matrix from yaw/pitch (Z-up world)
            // Canvas local basis: row 0 = forward, row 1 = left, row 2 = up
            float cy = cosf(m_CameraYaw), sy = sinf(m_CameraYaw);
            float cp = cosf(m_CameraPitch), sp = sinf(m_CameraPitch);

            Canvas::Math::FloatVector4 forward(cy * cp, sy * cp, sp, 0.0f);
            Canvas::Math::FloatVector4 worldUp(0.0f, 0.0f, 1.0f, 0.0f);

            Canvas::Math::FloatMatrix4x4 rotMat = Canvas::Math::IdentityMatrix<float, 4, 4>();
            rotMat[0] = forward;
            Canvas::Math::ComposePointToBasisVectors(worldUp, forward, rotMat[1], rotMat[2]);
            Canvas::Math::FloatQuaternion cameraQuat = Canvas::Math::QuaternionFromRotationMatrix(rotMat);

            // Left vector for WASD strafing (from the rotation matrix)
            Canvas::Math::FloatVector4 left = rotMat[1];

            if (hasFocus && m_pInput->IsKeyDown(Key::Escape)) { running = false; break; }

            if (cameraControl)
            {
                // WASD movement in camera-local space.
                Canvas::Math::FloatVector4 moveDir(0.0f, 0.0f, 0.0f, 0.0f);
                if (m_pInput->IsKeyDown(Key::W))                                                 moveDir = moveDir + forward;
                if (m_pInput->IsKeyDown(Key::S))                                                 moveDir = moveDir - forward;
                if (m_pInput->IsKeyDown(Key::D))                                                 moveDir = moveDir - left;
                if (m_pInput->IsKeyDown(Key::A))                                                 moveDir = moveDir + left;
                if (m_pInput->IsKeyDown(Key::Space))                                             moveDir = moveDir + Canvas::Math::FloatVector4(0, 0, 1, 0);
                if (m_pInput->IsKeyDown(Key::LeftShift) || m_pInput->IsKeyDown(Key::RightShift)) moveDir = moveDir + Canvas::Math::FloatVector4(0, 0, 1, 0);
                if (m_pInput->IsKeyDown(Key::LeftCtrl) || m_pInput->IsKeyDown(Key::RightCtrl))   moveDir = moveDir - Canvas::Math::FloatVector4(0, 0, 1, 0);

                float moveMag = sqrtf(Canvas::Math::DotProduct(moveDir, moveDir));
                bool moved = false;
                if (moveMag > 0.001f)
                {
                    moveDir = moveDir * (1.0f / moveMag);
                    moved = true;
                }

                auto *pCamNode = m_pCamera->GetAttachedNode();
                if (pCamNode && (rotated || moved))
                {
                    auto pos = pCamNode->GetLocalTranslation();
                    if (moved)
                        pos = pos + moveDir * (kMoveSpeed * dtime);
                    pCamNode->SetLocalTranslation(pos);
                    pCamNode->SetLocalRotation(cameraQuat);
                    LogCameraAffineMatrix("Camera moved affine", m_pCamera);
                }
            }

            // Update FPS text only when the formatted string changes
            if (m_fps > 0.0f)
            {
                char fpsBuf[32];
                snprintf(fpsBuf, sizeof(fpsBuf), "FPS: %.1f", m_fps);
                if (m_fpsString != fpsBuf)
                {
                    m_fpsString = fpsBuf;
                    m_pFpsText->SetText(fpsBuf);
                }
            }

            // Update camera-mode indicator only when it changes.
            {
                const char* modeStr = cameraControl ? kCameraActiveText : kCameraIdleText;
                if (m_modeString != modeStr)
                {
                    m_modeString = modeStr;
                    m_pModeText->SetText(modeStr);
                    Canvas::TextLayoutConfig modeConfig;
                    modeConfig.FontSize = 18.0f;
                    modeConfig.Color = cameraControl
                        ? Canvas::UIColor{ 0.4f, 1.0f, 0.4f, 1.0f }
                        : Canvas::UIColor{ 1.0f, 0.8f, 0.3f, 1.0f };
                    m_pModeText->SetLayoutConfig(modeConfig);
                }
            }

            m_pEngine->Update(dtime);
            if (!RenderFrame())
            {
                running = false;
                continue;
            }

            // Check if we should exit after N frames
            if (m_exitFrameCount > 0 && frameCount >= m_exitFrameCount)
            {
                Canvas::LogInfo(m_pLogger.Get(), "Auto-exiting after %d frames", frameCount);
                running = false;
                continue;
            }

            if (!m_pWindow->PumpMessages())
                running = false;
        }

        return 0;
    }
};

const UINT MAX_LOADSTRING = 100;

// Forward declarations of functions included in this code module:
int APIENTRY WinMain(_In_ HINSTANCE hInstance,
                     _In_opt_ HINSTANCE hPrevInstance,
                     _In_ LPSTR    lpCmdLine,
                     _In_ int       nCmdShow)
    {
    UNREFERENCED_PARAMETER(hPrevInstance);
    UNREFERENCED_PARAMETER(nCmdShow);

    // COM initialization for shell APIs. LoadImageData reuses this apartment rather than
    // setting COM up for each texture it decodes on this thread.
    // STA on the UI thread is the conventional choice for Win32 GUI apps.
    // Tolerate a pre-existing apartment selection to stay friendly to anything
    // that might have CoInitialize'd ahead of us.
    HRESULT comInitHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool comOwned = SUCCEEDED(comInitHr);

    auto comCleanup = [comOwned]()
    {
        if (comOwned)
            CoUninitialize();
    };

    // Parse command line arguments using TokenParser and InCommand
    Canvas::CTokenParser tokenParser(lpCmdLine);
    
    // Build argc/argv format for InCommand
    std::vector<const char*> argv;
    argv.push_back("CanvasModelViewer"); // Program name
    for (size_t i = 0; i < tokenParser.GetTokenCount(); ++i)
    {
        argv.push_back(tokenParser[i]);
    }
    int argc = static_cast<int>(argv.size());

    std::string logLevel = "warn";
    std::string logFile;
    bool logConsole = false;
    bool logFps = false;
    std::string gfxMaxSev = "warning";
    std::string gfxValidation = kDefaultGfxValidation;
    std::string fbxPath;
    int exitFrameCount = -1;  // -1 means don't exit automatically
    bool fullscreen = false;

    try
    {
        // Setup command line parser
        InCommand::CommandParser cmdParser("CanvasModelViewer");
        auto& rootCmd = cmdParser.GetAppCommandDecl();
        rootCmd.SetDescription("Canvas 3D Model Viewer");

        rootCmd.AddOption(InCommand::OptionType::Variable, "exitframecount")
            .SetDescription("Exit application after N frames (useful for automated testing)")
            .BindTo(exitFrameCount);

        rootCmd.AddOption(InCommand::OptionType::Variable, "fbx")
            .SetDescription("Path to an FBX file to import at startup")
            .BindTo(fbxPath);

        rootCmd.AddOption(InCommand::OptionType::Switch, "fullscreen")
            .SetDescription("Start in borderless fullscreen mode (toggle at runtime with Alt+Enter)")
            .BindTo(fullscreen);

        rootCmd.AddOption(InCommand::OptionType::Variable, "gfx-validation")
            .SetDescription("Graphics validation (default: debug-layer in debug builds, off in release builds)")
            .SetDomain({"off", "debug-layer", "gpu-based"})
            .BindTo(gfxValidation);

        // "log" subcommand - all logging configuration lives here
        //   CanvasModelViewer.exe log --level debug --file mylog.txt --console --fps
        auto& logCmd = rootCmd.AddSubCommand("log");
        logCmd.SetDescription("Configure logging output");

        logCmd.AddOption(InCommand::OptionType::Variable, "level", 'l')
            .SetDescription("Set logging level")
            .SetDomain({"trace", "debug", "info", "warn", "error", "critical", "off"})
            .BindTo(logLevel);

        logCmd.AddOption(InCommand::OptionType::Variable, "file", 'f')
            .SetDescription("Log file path (default: CanvasModelViewer_<timestamp>.log next to executable)")
            .BindTo(logFile);

        logCmd.AddOption(InCommand::OptionType::Switch, "console", 'c')
            .SetDescription("Spawn a console window with live log output")
            .BindTo(logConsole);

        logCmd.AddOption(InCommand::OptionType::Switch, "fps")
            .SetDescription("Log FPS to the log output")
            .BindTo(logFps);

        logCmd.AddOption(InCommand::OptionType::Variable, "gfx-max-sev")
            .SetDescription("Cap graphics debug-layer verbosity, independent of the Canvas log level (with --gfx-validation other than off)")
            .SetDomain({"off", "corruption", "error", "warning", "info", "verbose"})
            .BindTo(gfxMaxSev);

        // Capture help text to a stream - no console is attached to write to directly
        std::ostringstream helpStream;
        cmdParser.EnableAutoHelp("help", 'h', helpStream);
        
        // Parse the command line
        cmdParser.ParseArgs(argc, argv.data());
        
        // If help was requested, show in a dedicated console window
        if (cmdParser.WasAutoHelpRequested())
        {
            AllocConsole();
            SetConsoleTitleA("CanvasModelViewer - Help");
            FILE* tmpOut = nullptr;
            FILE* tmpIn = nullptr;
            freopen_s(&tmpOut, "CONOUT$", "w", stdout);
            freopen_s(&tmpIn, "CONIN$", "r", stdin);
            std::cout << helpStream.str() << std::endl;
            std::cout << "Press any key to close..." << std::endl;
            (void)_getch();
            if (tmpOut) fclose(tmpOut);
            if (tmpIn) fclose(tmpIn);
            FreeConsole();
            return 0;
        }
    }
    catch (const InCommand::SyntaxException& e)
    {
        std::ostringstream oss;
        oss << "Command line error: " << e.GetMessage();
        if (!e.GetToken().empty())
            oss << " (token: '" << e.GetToken() << "')";
        MessageBoxA(nullptr, oss.str().c_str(), "CanvasModelViewer", MB_OK | MB_ICONERROR);
        return -1;
    }
    catch (const InCommand::ApiException& e)
    {
        std::ostringstream oss;
        oss << "Internal error: " << e.GetMessage();
        MessageBoxA(nullptr, oss.str().c_str(), "CanvasModelViewer", MB_OK | MB_ICONERROR);
        return -1;
    }

    // Map log level string to QLog::Level
    QLog::Level qlogLevel = QLog::Level::Warn; // default
    if (logLevel == "trace")
        qlogLevel = QLog::Level::Trace;
    else if (logLevel == "debug")
        qlogLevel = QLog::Level::Debug;
    else if (logLevel == "info")
        qlogLevel = QLog::Level::Info;
    else if (logLevel == "warn")
        qlogLevel = QLog::Level::Warn;
    else if (logLevel == "error")
        qlogLevel = QLog::Level::Error;
    else if (logLevel == "critical")
        qlogLevel = QLog::Level::Critical;
    else if (logLevel == "off")
        qlogLevel = QLog::Level::Off;

    // Map the graphics debug-layer verbosity cap to the engine enum.
    Canvas::GfxDebugSeverity gfxDebugSeverity = Canvas::GfxDebugSeverity::Warning;
    if (gfxMaxSev == "off")
        gfxDebugSeverity = Canvas::GfxDebugSeverity::Off;
    else if (gfxMaxSev == "corruption")
        gfxDebugSeverity = Canvas::GfxDebugSeverity::Corruption;
    else if (gfxMaxSev == "error")
        gfxDebugSeverity = Canvas::GfxDebugSeverity::Error;
    else if (gfxMaxSev == "warning")
        gfxDebugSeverity = Canvas::GfxDebugSeverity::Warning;
    else if (gfxMaxSev == "info")
        gfxDebugSeverity = Canvas::GfxDebugSeverity::Info;
    else if (gfxMaxSev == "verbose")
        gfxDebugSeverity = Canvas::GfxDebugSeverity::Verbose;

    Canvas::GfxValidation gfxValidationLevel = Canvas::GfxValidation::Off;
    if (gfxValidation == "debug-layer")
        gfxValidationLevel = Canvas::GfxValidation::DebugLayer;
    else if (gfxValidation == "gpu-based")
        gfxValidationLevel = Canvas::GfxValidation::GpuBased;

    // Determine log file path - default to a timestamped file next to the executable
    wchar_t exePathBuf[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exePathBuf, MAX_PATH);
    std::filesystem::path logFilePath;
    if (logFile.empty())
    {
        auto now = std::chrono::system_clock::now();
        std::time_t tt = std::chrono::system_clock::to_time_t(now);
        std::tm tm{};
        localtime_s(&tm, &tt);
        char timeBuf[32];
        std::strftime(timeBuf, sizeof(timeBuf), "%Y%m%d%H%M%S", &tm);
        std::string filename = std::string("CanvasModelViewer_") + timeBuf + ".log";
        logFilePath = std::filesystem::path(exePathBuf).parent_path() / filename;
    }
    else
        logFilePath = logFile;

    // Spawn optional console window for live log output (--log-console)
    std::unique_ptr<CConsole> pConsole;
    if (logConsole)
        pConsole = std::make_unique<CConsole>();

    // Initialize logger - writes to OutputDebugString always, log file, and optional console
    CLogSink logSink(logFilePath, logConsole);
    auto qlogLogger = std::make_unique<QLog::Logger>(logSink, qlogLevel);
    
    // Create QLogAdapter to wrap QLog logger for Canvas
    Gem::TGemPtr<Canvas::QLogAdapter> pAdapter;
    Gem::ThrowGemError(Gem::TGenericImpl<Canvas::QLogAdapter>::Create(&pAdapter, qlogLogger.release()));
    
    Gem::TGemPtr<Canvas::XLogger> pLogger;
    pAdapter->QueryInterface(&pLogger);

    Canvas::LogInfo(pLogger.Get(), "Log file: %s", logFilePath.string().c_str());
    Canvas::LogInfo(pLogger.Get(), "Startup options: --fbx='%s', --exitframecount=%d, --fullscreen=%d, log level='%s'",
        fbxPath.c_str(), exitFrameCount, fullscreen ? 1 : 0, logLevel.c_str());

    std::error_code cwdEc;
    const std::filesystem::path cwdPath = std::filesystem::current_path(cwdEc);
    Canvas::LogInfo(pLogger.Get(), "Startup working directory: %s",
        cwdEc ? "<unavailable>" : cwdPath.string().c_str());

    char szTitle[MAX_LOADSTRING];
    LoadStringA(hInstance, IDS_APP_TITLE, szTitle, MAX_LOADSTRING);

    // Create the application object
    std::filesystem::path modelPath;
    if (!fbxPath.empty())
        modelPath = std::filesystem::path(std::u8string(fbxPath.begin(), fbxPath.end()));

    std::unique_ptr<CApp> pApp(std::make_unique<CApp>(szTitle, pLogger, exitFrameCount, logFps, modelPath, fullscreen, gfxDebugSeverity, gfxValidationLevel));

    // Initialize the application
    if (!pApp->Initialize())
    {
        Canvas::LogError(pLogger.Get(), "Application initialization failed; exiting");
        comCleanup();
        return FALSE;
    }

    int rc = pApp->Execute();
    pApp.reset();
    comCleanup();
    return rc;
}
