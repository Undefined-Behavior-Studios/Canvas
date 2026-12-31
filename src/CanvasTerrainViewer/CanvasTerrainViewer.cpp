// CanvasTerrainViewer.cpp
//
// Entry point + application shell for the Canvas terrain viewer.
//
// v1 milestone: load a heightfield bitmap (any WIC-decodable format), build a
// CPU triangulated grid mesh from it, render with the existing PBR deferred
// path, drive a 5-minute day/night cycle (sun + moon directional lights), and
// expose FPS-style camera controls plus a small HUD.

#include "pch.h"
#include "HeightField.h"
#include "SceneConfig.h"
#include "SkyCubeLoader.h"
#include "TerrainMaterial.h"
#include "QLogAdapter.h"
#include "TokenParser.h"
#include "InCommand.h"

//-------------------------------------------------------------------------------------------------
// D3D12 Agility SDK exports: the D3D12 runtime loads D3D12Core.dll from D3D12SDKPath when its
// SDK version matches D3D12SDKVersion.
extern "C" { __declspec(dllexport) extern const UINT D3D12SDKVersion = CANVAS_D3D12_SDK_VERSION; }
extern "C" { __declspec(dllexport) extern const char* D3D12SDKPath = ".\\D3D12\\"; }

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

//-------------------------------------------------------------------------------------------------
// Optional dedicated console window for live log output.
class CConsole
{
    FILE* m_stdout = nullptr;
    FILE* m_stderr = nullptr;

public:
    CConsole()
    {
        AllocConsole();
        SetConsoleTitleA("CanvasTerrainViewer - Log");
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

//-------------------------------------------------------------------------------------------------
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
        oss << QLog::FormatTimestamp(message) << QLog::ToString(message.level)
            << ": " << message.text << '\n';
        std::string formatted = oss.str();

        OutputDebugStringA(formatted.c_str());
        if (m_logFile.is_open())
        {
            m_logFile << formatted;
            m_logFile.flush();
        }
        if (m_consoleOutput)
            fputs(formatted.c_str(), stdout);
    }
};

//-------------------------------------------------------------------------------------------------
// Day/night cycle helper.
//
// Drives two polar-opposite directional lights (sun, moon) plus an ambient
// fill from a single phase angle theta = 2*pi * t / cycleSeconds. Sun direction
// is the *light direction* (i.e., pointing away from the surface toward the
// "source"), which Canvas reads from the attached node's row-0 forward axis.
class CDayNightCycle
{
public:
    static constexpr float kDefaultCycleSeconds = 300.0f; // 5 minutes
    static constexpr float kSunPeakIntensity    = 4.0f;   // tuned for HDR lit scene
    static constexpr float kMoonPeakIntensity   = kSunPeakIntensity / 40.0f;

    void Initialize(Canvas::XWorld* pWorld)
    {
        // The sun, moon, and ambient fill are the nodes of one world object
        Gem::ThrowGemError(pWorld->GetSceneGraph()->EmplaceWorldObject(nullptr, "Sky", &m_pSky));
        uint32_t ambientNode = Canvas::InvalidIndex;
        Gem::ThrowGemError(m_pSky->AppendNode(0, "SunNode", Canvas::Transform{}, &m_SunNode));
        Gem::ThrowGemError(m_pSky->AppendNode(0, "MoonNode", Canvas::Transform{}, &m_MoonNode));
        Gem::ThrowGemError(m_pSky->AppendNode(0, "AmbientNode", Canvas::Transform{}, &ambientNode));

        Canvas::LightDesc dirLight;
        dirLight.Type  = Canvas::LightType::Directional;
        dirLight.Flags = Canvas::LightFlags::Enabled | Canvas::LightFlags::CastsShadows;
        Canvas::LightDesc ambient;
        ambient.Type   = Canvas::LightType::Ambient;
        ambient.Flags  = Canvas::LightFlags::Enabled;
        Gem::ThrowGemError(m_pSky->EmplaceLight(dirLight, m_SunNode, "Sun", &m_pSun));
        Gem::ThrowGemError(m_pSky->EmplaceLight(dirLight, m_MoonNode, "Moon", &m_pMoon));
        Gem::ThrowGemError(m_pSky->EmplaceLight(ambient, ambientNode, "Ambient", &m_pAmbient));

        // Per-light shadow resolution + bias.  The shadow frustum extent
        // depends on the loaded terrain (heightScale drives shadow tail
        // length at low sun angles) and is configured later via
        // XLight::SetDirectionalShadowAutoFit once LoadTerrain has run.
        // Until that runs the XLight defaults apply.
        for (auto* pDirLight : { m_pSun.Get(), m_pMoon.Get() })
        {
            pDirLight->SetShadowResolution(2048);
            pDirLight->SetShadowDepthBias(1e-4f, 2.0f, 0.5f);
        }

        // Initial state - start at a sunrise-ish angle so the user sees colored
        // lighting on the first frame.  TimeString interprets phase=0.25 as
        // 06:00, and Update's sun-position math now puts the sun at the +X
        // horizon there, so this lands on the dawn crossfade as intended.
        m_TimeOfDay = 0.25f * kDefaultCycleSeconds; // ~6:00 AM equivalent
        Update(0.0f);
    }

    void SetCycleSeconds(float s) { m_CycleSeconds = s > 1.0f ? s : 1.0f; }
    void SetPaused(bool p)        { m_Paused = p; }
    void TogglePaused()           { m_Paused = !m_Paused; }
    void ScrubMinutes(float mins)
    {
        // Treat one full cycle as 24 in-world hours.
        const float secondsPerInWorldMin = m_CycleSeconds / (24.0f * 60.0f);
        m_TimeOfDay += mins * secondsPerInWorldMin;
        // Wrap into [0, cycleSeconds)
        m_TimeOfDay = std::fmod(m_TimeOfDay, m_CycleSeconds);
        if (m_TimeOfDay < 0.0f) m_TimeOfDay += m_CycleSeconds;
    }

    // Advance time and refresh the sun/moon/ambient state.
    void Update(float dtime)
    {
        if (!m_Paused)
            m_TimeOfDay = std::fmod(m_TimeOfDay + dtime, m_CycleSeconds);

        const float theta = (m_TimeOfDay / m_CycleSeconds)
                          * static_cast<float>(2.0 * Canvas::Math::Pi);
        // Sun's apparent position in the sky, parameterised so the phase
        // values match the TimeString clock:
        //   theta = 0    (00:00, midnight) -> sun at nadir   (0, 0, -1)
        //   theta = pi/2 (06:00, sunrise)  -> sun at +X      (1, 0,  0)
        //   theta = pi   (12:00, noon)     -> sun at zenith  (0, 0,  1)
        //   theta = 3pi/2 (18:00, sunset)  -> sun at -X      (-1, 0, 0)
        // The deferred shader treats the directional light's basis-row-0
        // forward as the *direction photons travel* (it negates it to
        // compute L), so we point the light *away* from the sun's
        // position.  Moon is the polar opposite.
        const Canvas::Math::FloatVector4 sunPos (
            std::sin(theta), 0.0f, -std::cos(theta), 0.0f);
        const Canvas::Math::FloatVector4 sunDir  = -sunPos;  // photons travel away from sun
        const Canvas::Math::FloatVector4 moonDir =  sunPos;  // polar opposite
        const Canvas::Math::FloatVector4 worldUp(0.0f, 0.0f, 1.0f, 0.0f);

        OrientLightNode(m_pSky, m_SunNode,  sunDir,  worldUp);
        OrientLightNode(m_pSky, m_MoonNode, moonDir, worldUp);

        // Intensity fades smoothly across the horizon.  sunPos.z is the
        // sun's height above the horizon plane (positive = above, negative
        // = below); smoothstep(-0.1, 0.2, sunPos.z) gives a gentle
        // dawn/dusk crossfade where both lights contribute.
        const float sunHeight = sunPos.Z;
        const float sunGate  = SmoothStep(-0.1f, 0.2f,  sunHeight);
        const float moonGate = SmoothStep(-0.1f, 0.2f, -sunHeight);

        // Warm sun: yellowish-white. Color tints toward orange near horizon.
        const float horizonness = 1.0f - std::min(1.0f, std::abs(sunHeight) * 2.5f);
        const Canvas::Math::FloatVector4 sunDay   (1.00f, 0.95f, 0.80f, 1.0f);
        const Canvas::Math::FloatVector4 sunDawn  (1.00f, 0.55f, 0.25f, 1.0f);
        const Canvas::Math::FloatVector4 sunColor = Lerp(sunDay, sunDawn, horizonness * sunGate);

        m_pSun->SetColor(sunColor);
        m_pSun->SetIntensity(kSunPeakIntensity * sunGate);

        const Canvas::Math::FloatVector4 moonColor(0.55f, 0.65f, 0.95f, 1.0f);
        m_pMoon->SetColor(moonColor);
        m_pMoon->SetIntensity(kMoonPeakIntensity * moonGate);

        // Ambient: a non-trivial floor so back-facing slopes stay readable.
        // Day ambient is roughly sunIntensity / 8; night ambient is moon-anchored
        // with a small irreducible floor so totally moonless scenes still show
        // shape against the sky.
        const float ambDay     = 0.45f * sunGate;
        const float ambNight   = 0.10f * moonGate;
        const float ambFloor   = 0.05f;
        const Canvas::Math::FloatVector4 ambDayColor (0.55f, 0.65f, 0.85f, 1.0f);
        const Canvas::Math::FloatVector4 ambNightColor(0.15f, 0.20f, 0.35f, 1.0f);
        const float ambBlend = sunGate / std::max(0.001f, sunGate + moonGate);
        const Canvas::Math::FloatVector4 ambColor = Lerp(ambNightColor, ambDayColor, ambBlend);
        m_pAmbient->SetColor(ambColor);
        m_pAmbient->SetIntensity(ambDay + ambNight + ambFloor);

        // Cache display-side state for the composite background to read.
        // sunPos is the direction toward the sun in the sky (same vector
        // the procedural composite shader expects via SunDirection); the
        // moon is the polar opposite.  Display colours pack intensity
        // (sunGate / moonGate) into .a so a single field carries both
        // tint and brightness.  Stars fade out during the day by gating
        // on moonGate (which is 1 when the sun is below the horizon).
        m_SunPos  = sunPos;
        m_MoonPos = -sunPos;
        m_SunDisplayColor  = Canvas::Math::FloatVector4(
            sunColor.X,  sunColor.Y,  sunColor.Z,  kSunPeakIntensity * sunGate);
        // Moon disc display colour is the moon's visual appearance (very
        // pale neutral white), NOT the cooler moonColor used above for
        // the directional light's tint of the scene.  Moonlight is the
        // sun's light reflected off a near-grey surface and arrives at
        // the eye after a Rayleigh-scattering bias toward blue, hence
        // the cool tint for the *lighting*; but the moon disc itself
        // looks roughly white-grey.
        m_MoonDisplayColor = Canvas::Math::FloatVector4(
            0.95f, 0.95f, 0.92f, moonGate);
        m_StarsIntensity = moonGate;
    }

    // 24-hour clock string: 00:00 at theta=0 (midnight), 06:00 at theta=pi/2, etc.
    std::string TimeString() const
    {
        const float frac     = m_TimeOfDay / m_CycleSeconds;
        const float hours24  = frac * 24.0f;
        const int   hours    = static_cast<int>(hours24) % 24;
        const int   minutes  = static_cast<int>((hours24 - std::floor(hours24)) * 60.0f);
        char buf[16];
        snprintf(buf, sizeof(buf), "%02d:%02d", hours, minutes);
        return buf;
    }

    bool IsPaused() const { return m_Paused; }

    // Direct access to the directional lights.  Used by the application
    // when it needs to apply per-light state that isn't part of the
    // day/night cycle itself.
    Canvas::XLight* GetSunLight()  const { return m_pSun.Get(); }
    Canvas::XLight* GetMoonLight() const { return m_pMoon.Get(); }

    // Time-of-day phase in [0, 1).  0 = midnight, 0.25 = sunrise, 0.5 = noon,
    // 0.75 = sunset.  Used by the sky preset selector to crossfade between
    // authored skybox cubemaps.
    float GetPhase() const
    {
        const float p = m_TimeOfDay / m_CycleSeconds;
        return p - std::floor(p);
    }

    // Display-side accessors used by the composite background:
    //   GetSunPosition / GetMoonPosition return the unit world vector
    //   pointing from the viewer TOWARD the body (opposite of the
    //   matching directional light's photon direction).
    //   Get*DisplayColor returns rgb tint with intensity baked into .a;
    //   GetStarsIntensity is 1 at night, fades to 0 around dawn/dusk.
    Canvas::Math::FloatVector4 GetSunPosition()      const { return m_SunPos; }
    Canvas::Math::FloatVector4 GetMoonPosition()     const { return m_MoonPos; }
    Canvas::Math::FloatVector4 GetSunDisplayColor()  const { return m_SunDisplayColor; }
    Canvas::Math::FloatVector4 GetMoonDisplayColor() const { return m_MoonDisplayColor; }
    float                      GetStarsIntensity()   const { return m_StarsIntensity; }

private:
    static float SmoothStep(float edge0, float edge1, float x)
    {
        const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

    static Canvas::Math::FloatVector4 Lerp(
        const Canvas::Math::FloatVector4& a,
        const Canvas::Math::FloatVector4& b,
        float t)
    {
        return Canvas::Math::FloatVector4(
            a[0] + (b[0] - a[0]) * t,
            a[1] + (b[1] - a[1]) * t,
            a[2] + (b[2] - a[2]) * t,
            a[3] + (b[3] - a[3]) * t);
    }

    static void OrientLightNode(
        Canvas::XWorldObject*       pObject,
        uint32_t                    node,
        const Canvas::Math::FloatVector4& forward,
        const Canvas::Math::FloatVector4& worldUp)
    {
        Canvas::Math::FloatMatrix4x4 rot = Canvas::Math::IdentityMatrix<float, 4, 4>();
        rot[0] = forward;
        // If forward is collinear with worldUp, fall back to a stable up.
        Canvas::Math::FloatVector4 upRef = worldUp;
        if (std::abs(forward[2]) > 0.999f)
            upRef = Canvas::Math::FloatVector4(0.0f, 1.0f, 0.0f, 0.0f);
        Canvas::Math::ComposePointToBasisVectors(upRef, forward, rot[1], rot[2]);
        Canvas::Transform transform = pObject->GetNodeTransform(node);
        transform.Rotation = Canvas::Math::QuaternionFromRotationMatrix(rot);
        pObject->SetNodeTransform(node, transform);
    }

    Gem::TGemPtr<Canvas::XLight>          m_pSun;
    Gem::TGemPtr<Canvas::XLight>          m_pMoon;
    Gem::TGemPtr<Canvas::XLight>          m_pAmbient;
    Gem::TGemPtr<Canvas::XWorldObject>    m_pSky;

    // Cached display-side state produced by Update for the composite
    // background to consume each frame.  Sun/moon positions are the
    // sky-facing directions (toward the body), display colours pack
    // intensity into .a, and stars intensity fades to zero during day.
    // Kept together up front to avoid alignment padding between the
    // alignas(16) FloatVector4 members and the trailing scalars.
    Canvas::Math::FloatVector4 m_SunPos          { 0.0f, 0.0f, -1.0f, 0.0f };
    Canvas::Math::FloatVector4 m_MoonPos         { 0.0f, 0.0f,  1.0f, 0.0f };
    Canvas::Math::FloatVector4 m_SunDisplayColor { 1.0f, 1.0f, 1.0f, 0.0f };
    Canvas::Math::FloatVector4 m_MoonDisplayColor{ 1.0f, 1.0f, 1.0f, 0.0f };

    float m_CycleSeconds   = kDefaultCycleSeconds;
    float m_TimeOfDay      = 0.0f;
    float m_StarsIntensity = 0.0f;
    bool  m_Paused         = false;
    uint32_t m_SunNode     = Canvas::InvalidIndex;
    uint32_t m_MoonNode    = Canvas::InvalidIndex;
};

} // anonymous namespace

//-------------------------------------------------------------------------------------------------
class CTerrainApp
{
    std::string m_Title;
    Gem::TGemPtr<Canvas::XLogger>           m_pLogger;
    Gem::TGemPtr<Canvas::Platform::XWindow> m_pWindow;
    Gem::TGemPtr<Canvas::Platform::XRawInput>  m_pInput;
    Gem::TGemPtr<Canvas::XEngine>           m_pEngine;
    Gem::TGemPtr<Canvas::XGameSession>             m_pSession;
    Gem::TGemPtr<Canvas::XWorld>       m_pWorld;
    Gem::TGemPtr<Canvas::XCamera>           m_pCamera;
    Gem::TGemPtr<Canvas::XPlugin>     m_pGfxPlugin;
    Gem::TGemPtr<Canvas::XGfxDevice>        m_pGfxDevice;
    Gem::TGemPtr<Canvas::XGfxSwapChain>     m_pGfxSwapChain;
    Gem::TGemPtr<Canvas::XGfxRenderQueue>   m_pGfxRenderQueue;
    Gem::TGemPtr<Canvas::XRenderer>         m_pRenderer;
    Gem::TGemPtr<Canvas::XGfxTexture>       m_pHeightmapTexture;
    Gem::TGemPtr<Canvas::XGfxTexture>       m_pSkyCubeDay;
    Gem::TGemPtr<Canvas::XGfxTexture>       m_pSkyCubeDusk;
    Gem::TGemPtr<Canvas::XGfxTexture>       m_pSkyCubeNight;
    Gem::TGemPtr<Canvas::XGfxTexture>       m_pSkyCubeStars;
    Gem::TGemPtr<Canvas::XGfxTexture>       m_pMoonTexture;
    Gem::TGemPtr<Canvas::XGfxMaterial>      m_pTerrainMaterial;
    Gem::TGemPtr<Canvas::XWorldObject> m_pTerrain;
    std::vector<Gem::TGemPtr<Canvas::XGfxMeshData>>    m_SubtileMeshes;
    std::vector<Gem::TGemPtr<Canvas::XMeshInstance>>   m_SubtileInstances;
    Gem::TGemPtr<Canvas::XFont>             m_pFont;
    Gem::TGemPtr<Canvas::XFont>             m_pFontMono;
    Gem::TGemPtr<Canvas::XUIGraph>          m_pUIGraph;
    Gem::TGemPtr<Canvas::XUITextElement>    m_pTitleText;
    Gem::TGemPtr<Canvas::XUITextElement>    m_pStatusText;
    Gem::TGemPtr<Canvas::XUITextElement>    m_pModeText;

    CDayNightCycle    m_DayNight;
    int               m_exitFrameCount;
    bool              m_logFps;
    bool              m_startFullscreen = false;
    Canvas::GfxDebugSeverity m_gfxDebugSeverity = Canvas::GfxDebugSeverity::Warning;
    Canvas::GfxValidation m_gfxValidation = Canvas::GfxValidation::Off;
    std::string       m_modeString;
    int               m_lastClientW = 0;
    int               m_lastClientH = 0;
    float             m_fps = 0.0f;
    std::string       m_statusString;
    Canvas::TerrainViewer::SceneConfig m_SceneConfig;
    float             m_CycleSeconds = CDayNightCycle::kDefaultCycleSeconds;

    float m_CameraYaw   = 0.0f;
    float m_CameraPitch = 0.0f;

    bool LoadTerrain()
    {
        if (m_SceneConfig.Tiles.empty())
        {
            Canvas::LogError(m_pLogger.Get(), "Scene has no tiles");
            return false;
        }
        const Canvas::TerrainViewer::SceneTile& tile = m_SceneConfig.Tiles[0];

        if (tile.Heightmap.empty())
        {
            Canvas::LogError(m_pLogger.Get(), "Scene tile has no heightmap path");
            return false;
        }
        if (!std::filesystem::exists(tile.Heightmap))
        {
            Canvas::LogError(m_pLogger.Get(), "Heightmap file not found: '%s'",
                tile.Heightmap.string().c_str());
            return false;
        }

        Canvas::HeightField::LoadOptions loadOpts;
        loadOpts.DxyMeters   = tile.Dxy;
        loadOpts.HeightScale = tile.HeightScale;
        loadOpts.HeightBias  = tile.HeightBias;

        Canvas::HeightField::HeightField field;
        const std::wstring widePath = tile.Heightmap.wstring();
        if (!Canvas::HeightField::LoadHeightFieldWIC(
                widePath.c_str(), loadOpts, &field, m_pLogger.Get()))
        {
            Canvas::LogError(m_pLogger.Get(), "Failed to load heightmap '%s'",
                tile.Heightmap.string().c_str());
            return false;
        }

        const Canvas::TerrainViewer::SceneMaterial& mat = m_SceneConfig.Material;
        if (mat.AtlasAlbedo.empty() || mat.AtlasORM.empty())
        {
            Canvas::LogError(m_pLogger.Get(), "Scene material is missing atlas paths");
            return false;
        }

        Gem::TGemPtr<Canvas::Platform::XImage> albedoAtlas, ormAtlas;
        if (Gem::Failed(Canvas::Platform::LoadImageData(reinterpret_cast<const char*>(mat.AtlasAlbedo.u8string().c_str()),
                Canvas::GfxFormat::R8G8B8A8_UNorm, &albedoAtlas, m_pLogger.Get())))
        {
            Canvas::LogError(m_pLogger.Get(), "Failed to load atlas albedo '%s'",
                mat.AtlasAlbedo.string().c_str());
            return false;
        }
        if (Gem::Failed(Canvas::Platform::LoadImageData(reinterpret_cast<const char*>(mat.AtlasORM.u8string().c_str()),
                Canvas::GfxFormat::R8G8B8A8_UNorm, &ormAtlas, m_pLogger.Get())))
        {
            Canvas::LogError(m_pLogger.Get(), "Failed to load atlas ORM '%s'",
                mat.AtlasORM.string().c_str());
            return false;
        }

        Canvas::TerrainViewer::TerrainMaterialOptions matOpts;
        matOpts.OriginX           = tile.OriginX - 0.5f * field.WorldWidth();
        matOpts.OriginY           = tile.OriginY - 0.5f * field.WorldHeight();
        matOpts.AtlasRepeatMeters = mat.AtlasRepeatMeters;
        matOpts.SandMaxMeters     = mat.Biome.SandMaxMeters;
        matOpts.SandFadeMeters    = mat.Biome.SandFadeMeters;
        matOpts.SnowMinMeters     = mat.Biome.SnowMinMeters;
        matOpts.SnowFadeMeters    = mat.Biome.SnowFadeMeters;
        matOpts.SlopeRockMin      = mat.Biome.SlopeRockMin;
        matOpts.SlopeRockMax      = mat.Biome.SlopeRockMax;

        Canvas::TerrainViewer::TerrainMaterialOutputs matOutputs;
        Gem::Result mr = Canvas::TerrainViewer::BuildTerrainMaterial(
            m_pGfxDevice, field, albedoAtlas, ormAtlas, matOpts, &matOutputs, m_pLogger.Get());
        if (Gem::Failed(mr))
        {
            Canvas::LogError(m_pLogger.Get(),
                "BuildTerrainMaterial failed: %s", GemResultString(mr));
            return false;
        }
        // BuildTerrainMaterial uploads the atlases via the device copy queue
        // but leaves them in LAYOUT_COMMON. Schedule the COMMON ->
        // SHADER_RESOURCE finalization so the terrain PS can sample them
        // through DATA_STATIC SRVs.
        Gem::ThrowGemError(m_pGfxRenderQueue->FinalizeUploadAsShaderResource(matOutputs.pAlbedo));
        Gem::ThrowGemError(m_pGfxRenderQueue->FinalizeUploadAsShaderResource(matOutputs.pAO));
        Gem::ThrowGemError(m_pGfxRenderQueue->FinalizeUploadAsShaderResource(matOutputs.pRoughness));

        // Upload the heightmap into an R16_UNorm 2D texture; the GPU
        // tessellation pipeline's DS samples it to lift patch vertices into Z.
        {
            Canvas::GfxTextureDesc hd = Canvas::GfxTextureDesc::TextureDesc2D(
                Canvas::GfxFormat::R16_UNorm,
                field.Desc.Width, field.Desc.Height,
                Canvas::GfxTextureFlags::ShaderResource);
            Gem::ThrowGemError(m_pGfxDevice->CreateTexture(hd, &m_pHeightmapTexture));
            const uint32_t rowPitchBytes = field.Desc.Width * sizeof(uint16_t);
            Gem::ThrowGemError(m_pGfxDevice->UploadTextureRegion(
                m_pHeightmapTexture, 0, 0, 0,
                field.Desc.Width, field.Desc.Height,
                field.Samples.data(), rowPitchBytes));
            // Schedule the COMMON -> SHADER_RESOURCE transition on the
            // render queue so the heightmap is sampleable by the terrain
            // tessellation pipeline. The render queue stamps the texture
            // with a fence token; the terrain drain waits for retirement
            // before binding (terrain root sig uses DATA_STATIC SRVs).
            Gem::ThrowGemError(m_pGfxRenderQueue->FinalizeUploadAsShaderResource(
                m_pHeightmapTexture));
        }

        // Build the terrain material: standard albedo / AO / roughness
        // textures plus a displacement extension that carries the heightmap
        // and the tessellation-LOD knobs. The engine picks the
        // displacement render path automatically when DrawMesh sees a
        // procedural-patch mesh whose material has displacement attached.
        Gem::ThrowGemError(m_pGfxDevice->CreateMaterial(&m_pTerrainMaterial));
        m_pTerrainMaterial->SetTexture(Canvas::MaterialLayerRole::Albedo,           matOutputs.pAlbedo);
        m_pTerrainMaterial->SetTexture(Canvas::MaterialLayerRole::AmbientOcclusion, matOutputs.pAO);
        m_pTerrainMaterial->SetTexture(Canvas::MaterialLayerRole::Roughness,        matOutputs.pRoughness);

        Canvas::GfxDisplacementDesc disp = {};
        disp.pDisplacementMap  = m_pHeightmapTexture;
        disp.MapScale          = field.Desc.HeightScale;
        disp.MapBias           = field.Desc.HeightBias;
        disp.MinTessFactor     = 2.0f;
        disp.MaxTessFactor     = 32.0f;
        disp.DistanceLodScale  = 10.0f;
        disp.CurvatureLodScale = 0.5f;
        m_pTerrainMaterial->SetDisplacement(&disp);

        // Break the terrain into an N x N grid of subtile scene-graph
        // nodes, each a smaller PatchList4CP mesh covering one slice of
        // the shared displacement map.  Each subtile gets its own
        // LocalBounds and so becomes an independent target for engine
        // frustum culling.  All subtiles share the heightmap texture
        // and material -- only the per-CP positions / UVs and the node
        // translation differ.
        static constexpr uint32_t kSubtileCellsPerSide = 128;
        static constexpr uint32_t kPatchesPerSideTotal = 64;

        const uint32_t srcCells = field.Desc.Width - 1;   // assumes square heightmap
        if (srcCells == 0 || (srcCells % kSubtileCellsPerSide) != 0)
        {
            Canvas::LogError(m_pLogger.Get(),
                "Heightmap cell count (%u) must be a positive multiple of subtile cells (%u)",
                srcCells, kSubtileCellsPerSide);
            return false;
        }
        const uint32_t N = srcCells / kSubtileCellsPerSide;
        if (N == 0 || (kPatchesPerSideTotal % N) != 0)
        {
            Canvas::LogError(m_pLogger.Get(),
                "Total patches per side (%u) must divide evenly by subtile count per side (%u)",
                kPatchesPerSideTotal, N);
            return false;
        }
        const uint32_t subPatchesPerSide = kPatchesPerSideTotal / N;
        const float    subSizeWorld      = kSubtileCellsPerSide * field.Desc.DxyMeters;
        const float    invSubPatches     = 1.0f / static_cast<float>(subPatchesPerSide);
        const float    invN              = 1.0f / static_cast<float>(N);

        // Subtile CP corners in subtile-local parametric space (quad HS order:
        // 0=(0,0), 1=(1,0), 2=(1,1), 3=(0,1)).
        static const float kCornerOffsets[4][2] =
        {
            { 0.0f, 0.0f },
            { 1.0f, 0.0f },
            { 1.0f, 1.0f },
            { 0.0f, 1.0f },
        };

        // The terrain is a world object, whose root node places it
        Gem::ThrowGemError(m_pWorld->GetSceneGraph()->EmplaceWorldObject(nullptr, "TerrainRoot", &m_pTerrain));
        {
            Canvas::Transform origin;
            origin.Translation = Canvas::Math::FloatVector4{ matOpts.OriginX, matOpts.OriginY, 0.0f, 1.0f };
            m_pTerrain->SetNodeTransform(0, origin);
        }

        m_SubtileMeshes   .reserve(static_cast<size_t>(N) * N);
        m_SubtileInstances.reserve(static_cast<size_t>(N) * N);

        const size_t cpPerSubtile = static_cast<size_t>(subPatchesPerSide) * subPatchesPerSide * 4u;
        std::vector<Canvas::Math::FloatVector4> cpPositions;
        std::vector<Canvas::Math::FloatVector2> cpUVs;
        std::vector<Canvas::Math::FloatVector4> cpNormals;
        cpPositions.reserve(cpPerSubtile);
        cpUVs      .reserve(cpPerSubtile);
        cpNormals  .reserve(cpPerSubtile);

        for (uint32_t ty = 0; ty < N; ++ty)
        {
            for (uint32_t tx = 0; tx < N; ++tx)
            {
                cpPositions.clear();
                cpUVs      .clear();
                cpNormals  .clear();

                for (uint32_t py = 0; py < subPatchesPerSide; ++py)
                {
                    for (uint32_t px = 0; px < subPatchesPerSide; ++px)
                    {
                        for (int c = 0; c < 4; ++c)
                        {
                            // Subtile-local parametric coords in [0, 1].
                            const float lu = (static_cast<float>(px) + kCornerOffsets[c][0]) * invSubPatches;
                            const float lv = (static_cast<float>(py) + kCornerOffsets[c][1]) * invSubPatches;

                            // Mesh-local XY (Z=0); node translation places the subtile.
                            cpPositions.push_back(Canvas::Math::FloatVector4(
                                lu * subSizeWorld, lv * subSizeWorld, 0.0f, 1.0f));

                            // UV into the shared full displacement map.  U grows with
                            // tx + lu; V uses the standard image-top-to-Canvas-left flip
                            // (image v=0 maps to high worldY, i.e. high ty + lv).
                            cpUVs.push_back(Canvas::Math::FloatVector2(
                                (static_cast<float>(tx) + lu)        * invN,
                                1.0f - (static_cast<float>(ty) + lv) * invN));

                            cpNormals.push_back(Canvas::Math::FloatVector4(
                                0.0f, 0.0f, 1.0f, 0.0f));
                        }
                    }
                }

                char meshName[64];
                snprintf(meshName, sizeof(meshName), "TerrainSubtile_%u_%u", tx, ty);

                Canvas::MeshDataGroupDesc group = {};
                group.VertexCount = static_cast<uint32_t>(cpPositions.size());
                group.pPositions  = cpPositions.data();
                group.pNormals    = cpNormals.data();
                group.pUV0        = cpUVs.data();
                group.pMaterial   = m_pTerrainMaterial;

                Canvas::MeshDataDesc meshDesc = {};
                meshDesc.pGroups    = &group;
                meshDesc.GroupCount = 1;
                meshDesc.pName      = meshName;
                meshDesc.Topology   = Canvas::GfxPrimitiveTopology::PatchList4CP;
                // LocalBounds left empty: engine computes from CP positions
                // and inflates by the material's displacement magnitude.

                Gem::TGemPtr<Canvas::XGfxMeshData> pMesh;
                Gem::ThrowGemError(m_pGfxDevice->CreateMeshData(meshDesc, &pMesh));

                // Subtile placement is relative to the terrain root, which
                // carries the heightfield's world origin.
                Canvas::Transform placement;
                placement.Translation = Canvas::Math::FloatVector4{
                    static_cast<float>(tx) * subSizeWorld,
                    static_cast<float>(ty) * subSizeWorld,
                    0.0f, 1.0f };
                uint32_t node = Canvas::InvalidIndex;
                Gem::ThrowGemError(m_pTerrain->AppendNode(0, meshName, placement, &node));
                Gem::TGemPtr<Canvas::XMeshInstance> pInstance;
                Gem::ThrowGemError(m_pTerrain->EmplaceMeshInstance(pMesh, node, meshName, &pInstance));

                m_SubtileMeshes   .push_back(std::move(pMesh));
                m_SubtileInstances.push_back(std::move(pInstance));
            }
        }

        Canvas::LogInfo(m_pLogger.Get(),
            "Terrain subtile grid: %ux%u subtiles, %u cells/side, %u patches/side per subtile (%zu subtiles total, %zu patches total)",
            N, N, kSubtileCellsPerSide, subPatchesPerSide,
            m_SubtileInstances.size(),
            m_SubtileInstances.size() * subPatchesPerSide * subPatchesPerSide);

        // Camera start pose from the scene config.
        const Canvas::TerrainViewer::SceneCamera& sc = m_SceneConfig.Camera;
        const float halfDiag = 0.5f * std::sqrt(
            field.WorldWidth()  * field.WorldWidth() +
            field.WorldHeight() * field.WorldHeight());

        if (m_pCamera)
        {
            m_pCamera->SetFovAngle(sc.FovDegrees * static_cast<float>(Canvas::Math::Pi / 180.0));
            // Far clip large enough to see the whole tile from any reasonable
            // start vantage.
            const float farClip = std::max(1000.0f, halfDiag * 6.0f);
            m_pCamera->SetFarClip(farClip);
        }

        if (Canvas::XWorldObject* pCamObject = m_pCamera ? m_pCamera->GetWorldObject() : nullptr)
        {

            Canvas::Math::FloatVector4 forward = (sc.StartLookAt - sc.StartPosition).Normalize();
            Canvas::Math::FloatVector4 worldUp(0.0f, 0.0f, 1.0f, 0.0f);
            Canvas::Math::FloatMatrix4x4 rot = Canvas::Math::IdentityMatrix<float, 4, 4>();
            rot[0] = forward;
            Canvas::Math::ComposePointToBasisVectors(worldUp, forward, rot[1], rot[2]);
            Canvas::Transform view = pCamObject->GetNodeTransform(m_pCamera->GetNode());
            view.Translation = sc.StartPosition;
            view.Rotation    = Canvas::Math::QuaternionFromRotationMatrix(rot);
            pCamObject->SetNodeTransform(m_pCamera->GetNode(), view);

            m_CameraYaw   = std::atan2(forward[1], forward[0]);
            m_CameraPitch = std::asin(std::clamp(forward[2], -1.0f, 1.0f));
        }

        Canvas::LogInfo(m_pLogger.Get(),
            "Terrain ready: scene='%s' tile=%u x %u texels (%.1f x %.1f m), heightScale=%.1fm",
            m_SceneConfig.Name.c_str(),
            field.Desc.Width, field.Desc.Height,
            field.WorldWidth(), field.WorldHeight(),
            field.Desc.HeightScale);

        // Build the heightfield mip chain. v2 GPU tessellation will sample
        // this in the HS for stable curvature LOD; for v1 we only validate
        // that the chain builds and log its shape so any regression is
        // visible in the load log.
        std::vector<Canvas::HeightField::HeightMipLevel> mips;
        if (Canvas::HeightField::BuildMipChain(field, &mips) && !mips.empty())
        {
            Canvas::LogInfo(m_pLogger.Get(),
                "Heightfield mip chain: %zu levels (mip 0 = %ux%u, mip %zu = %ux%u)",
                mips.size(),
                mips.front().Width, mips.front().Height,
                mips.size() - 1,
                mips.back().Width, mips.back().Height);
        }
        else
        {
            Canvas::LogWarn(m_pLogger.Get(), "BuildMipChain failed; v2 curvature LOD will lack mip-matched sampling");
        }
        return true;
    }

    // Load the three skybox cubemap presets (day, dusk, night) from the same
    // assets directory as the heightmap, and schedule the COMMON ->
    // SHADER_RESOURCE transitions so the composite pass can sample them.  The
    // per-frame UpdateSkyBackground picks an adjacent pair + crossfade factor
    // by time of day and pushes it into XWorld::SetBackground.
    bool LoadSky()
    {
        // Sky assets live next to the rest of the bundled tile assets
        // (staged into bin/assets/CanvasTerrainViewer/sky/).
        wchar_t exePath[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        const std::filesystem::path skyDir =
            std::filesystem::path(exePath).parent_path()
            / "assets" / "CanvasTerrainViewer" / "sky";

        auto loadOne = [&](const char* name, Gem::TGemPtr<Canvas::XGfxTexture>& out) -> bool
        {
            Canvas::XGfxTexture* pRaw = nullptr;
            if (!Canvas::TerrainViewer::LoadSkyCube(
                    m_pGfxDevice, skyDir, name, &pRaw, m_pLogger.Get()))
            {
                Canvas::LogError(m_pLogger.Get(),
                    "LoadSky: failed to load preset '%s' from '%s'",
                    name, skyDir.string().c_str());
                return false;
            }
            out.Attach(pRaw);
            Gem::ThrowGemError(m_pGfxRenderQueue->FinalizeUploadAsShaderResource(out.Get()));
            return true;
        };

        if (!loadOne("day",   m_pSkyCubeDay))   return false;
        if (!loadOne("dusk",  m_pSkyCubeDusk))  return false;
        if (!loadOne("night", m_pSkyCubeNight)) return false;
        if (!loadOne("stars", m_pSkyCubeStars)) return false;

        // Moon billboard sprite (2D RGBA).  Composite samples it inside
        // the angular disc around MoonDirection (see GfxBackgroundDesc).
        const std::filesystem::path moonPath = skyDir / "moon.png";
        Gem::TGemPtr<Canvas::Platform::XImage> moonImg;
        if (Gem::Failed(Canvas::Platform::LoadImageData(
                reinterpret_cast<const char*>(moonPath.u8string().c_str()),
                Canvas::GfxFormat::R8G8B8A8_UNorm, &moonImg, m_pLogger.Get())))
        {
            Canvas::LogError(m_pLogger.Get(), "LoadSky: failed to load '%s'",
                moonPath.string().c_str());
            return false;
        }
        {
            Canvas::GfxTextureDesc desc = Canvas::GfxTextureDesc::TextureDesc2D(
                Canvas::GfxFormat::R8G8B8A8_UNorm,
                moonImg->GetWidth(), moonImg->GetHeight(),
                Canvas::GfxTextureFlags::ShaderResource);
            Gem::ThrowGemError(m_pGfxDevice->CreateTexture(desc, &m_pMoonTexture));
            Gem::ThrowGemError(m_pGfxDevice->UploadTextureRegion(
                m_pMoonTexture, 0, 0, 0,
                moonImg->GetWidth(), moonImg->GetHeight(),
                moonImg->GetPixels(), moonImg->GetWidth() * 4));
            Gem::ThrowGemError(m_pGfxRenderQueue->FinalizeUploadAsShaderResource(m_pMoonTexture.Get()));
        }
        return true;
    }

    // Pick the adjacent (A, B) cubemap pair and blend factor for the current
    // time of day, then publish them through the world background API.  The
    // four anchor presets across the 24-hour cycle are
    //   phase 0.00 = night   0.25 = dusk    0.50 = day    0.75 = dusk
    // each segment crossfading linearly to the next, so dusk is the shared
    // transition preset for both sunrise and sunset.
    void UpdateSkyBackground()
    {
        const float phase   = m_DayNight.GetPhase();
        const float segment = phase * 4.0f;            // [0, 4)
        const int   segIdx  = static_cast<int>(segment);
        const float t       = segment - static_cast<float>(segIdx);

        Canvas::XGfxTexture* pA = nullptr;
        Canvas::XGfxTexture* pB = nullptr;
        switch (segIdx)
        {
            case 0: pA = m_pSkyCubeNight; pB = m_pSkyCubeDusk;  break;  // [00:00, 06:00) night -> dusk
            case 1: pA = m_pSkyCubeDusk;  pB = m_pSkyCubeDay;   break;  // [06:00, 12:00) dusk  -> day
            case 2: pA = m_pSkyCubeDay;   pB = m_pSkyCubeDusk;  break;  // [12:00, 18:00) day   -> dusk
            default: pA = m_pSkyCubeDusk; pB = m_pSkyCubeNight; break;  // [18:00, 24:00) dusk  -> night
        }

        Canvas::GfxBackgroundDesc bg = {};
        bg.pSkyboxCubemapA = pA;
        bg.pSkyboxCubemapB = pB;
        bg.BlendFactor     = t;
        bg.Intensity       = 1.0f;

        // Stars cube: rotated around the world +Y "polar" axis so the
        // entire star sphere sweeps with the diurnal cycle.  Stars cube
        // is authored such that the rest position aligns with world
        // forward (+X) at sunrise; matching the sun/moon rotation keeps
        // their relative positions on the celestial sphere stable.
        //   theta around +Y = pi/2 - 2*pi*phase
        // (same derivation as the prior celestial cube; see
        // CDayNightCycle::Update for the position semantics.)
        const float theta =
            static_cast<float>(Canvas::Math::Pi * 0.5)
            - 2.0f * static_cast<float>(Canvas::Math::Pi) * phase;
        const float halfTheta = 0.5f * theta;
        bg.pStarsCubemap   = m_pSkyCubeStars;
        bg.StarsOrientation = Canvas::Math::FloatQuaternion(
            0.0f, std::sin(halfTheta), 0.0f, std::cos(halfTheta));
        bg.StarsIntensity  = m_DayNight.GetStarsIntensity();

        // Sun: procedural disc driven by the same direction vector the
        // sun directional light uses.  Display colour packs intensity
        // into .a (sun fades to zero across the horizon via sunGate).
        const auto sunPos   = m_DayNight.GetSunPosition();
        const auto sunColor = m_DayNight.GetSunDisplayColor();
        bg.SunDirection     = sunPos;
        bg.SunColor         = sunColor;
        bg.SunAngularRadius = 0.07f;     // ~4 deg, matches the celestial-cube authoring

        // Moon: textured billboard at the anti-sun direction.
        const auto moonPos   = m_DayNight.GetMoonPosition();
        const auto moonColor = m_DayNight.GetMoonDisplayColor();
        bg.pMoonTexture      = m_pMoonTexture;
        bg.MoonDirection     = moonPos;
        bg.MoonColor         = moonColor;
        bg.MoonAngularRadius = 0.05f;    // ~3 deg

        m_pWorld->GetSceneGraph()->SetBackground(&bg);
    }

public:
    CTerrainApp(
        const char *     szTitle,
        Gem::TGemPtr<Canvas::XLogger> pLogger,
        int       exitFrameCount,
        bool      logFps,
        Canvas::TerrainViewer::SceneConfig scene,
        float     cycleSeconds,
        bool      startFullscreen = false,
        Canvas::GfxDebugSeverity gfxDebugSeverity = Canvas::GfxDebugSeverity::Warning,
        Canvas::GfxValidation gfxValidation = Canvas::GfxValidation::Off)
        : m_Title(szTitle)
        , m_pLogger(pLogger)
        , m_exitFrameCount(exitFrameCount)
        , m_logFps(logFps)
        , m_startFullscreen(startFullscreen)
        , m_gfxDebugSeverity(gfxDebugSeverity)
        , m_gfxValidation(gfxValidation)
        , m_SceneConfig(std::move(scene))
        , m_CycleSeconds(cycleSeconds)
    {
    }

    // Draws one view of the whole back buffer: the active camera's view of the world, then the
    // HUD.  Returns false, having logged why, when the frame fails.
    bool RenderFrame()
    {
        try
        {
            Gem::TGemPtr<Canvas::XGfxTexture> pBackBuffer;
            Gem::ThrowGemError(m_pGfxSwapChain->GetBackBuffer(&pBackBuffer));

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

    bool Initialize()
    {
        Canvas::CFunctionSentinel sentinel("CTerrainApp::Initialize", m_pLogger.Get());
        const char* initStep = "startup";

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
            Gem::TGemPtr<Canvas::XPlugin> pGfxPlugin;
            Gem::ThrowGemError(Canvas::LoadPluginLibrary("CanvasGfx12.dll", &pGfxPlugin));
            Gem::TGemPtr<Canvas::XGfxBackend> pGfxBackend;
            Gem::ThrowGemError(pGfxPlugin->QueryInterface(&pGfxBackend));

            initStep = "create_canvas";
            Canvas::EngineDesc engineDesc;
            engineDesc.pLogger = m_pLogger;
            engineDesc.pGraphicsBackend = pGfxBackend;
            engineDesc.GraphicsValidation = m_gfxValidation;
            Gem::TGemPtr<Canvas::XEngine> pEngine;
            Gem::ThrowGemError(Canvas::CreateEngine(engineDesc, &pEngine));
            Gem::TGemPtr<Canvas::XGfxDevice> pDevice = pEngine->GetGfxDevice();
            m_pRenderer = pEngine->GetRenderer();

            // Cap graphics debug-layer verbosity per the --gfx-max-sev option
            // (no-op when the device runs without validation).
            pDevice->SetDebugMessageSeverity(m_gfxDebugSeverity);

            initStep = "create_game";
            Gem::TGemPtr<Canvas::XGameSession> pSession;
            Gem::ThrowGemError(pEngine->EmplaceGameSession("TerrainViewer", &pSession));

            initStep = "create_world";
            Gem::TGemPtr<Canvas::XWorld> pWorld;
            Gem::ThrowGemError(pSession->EmplaceWorld("TerrainWorld", &pWorld));
            Gem::ThrowGemError(pSession->ActivateWorld(pWorld));

            Canvas::XGfxRenderQueue *pRq = pDevice->GetRenderQueue();

            initStep = "create_swap_chain";
            Gem::TGemPtr<Canvas::XGfxSwapChain> pSwap;
            Gem::ThrowGemError(pDevice->CreateSwapChain(
                m_pWindow->GetNativeWindow(), true, &pSwap,
                Canvas::GfxFormat::R16G16B16A16_Float, 4));

            initStep = "create_camera";
            Canvas::CameraDesc cameraDesc;
            cameraDesc.NearClip = 0.5f;
            cameraDesc.FarClip  = 4000.0f;
            cameraDesc.FovAngle = static_cast<float>(Canvas::Math::Pi / 3.0);

            // The camera is a world object of its own, which the camera controls move by its root node
            Gem::TGemPtr<Canvas::XWorldObject> pCameraObject;
            Gem::ThrowGemError(pWorld->GetSceneGraph()->EmplaceWorldObject(nullptr, "MainCameraNode", &pCameraObject));
            Gem::TGemPtr<Canvas::XCamera> pCamera;
            Gem::ThrowGemError(pCameraObject->EmplaceCamera(cameraDesc, 0, "MainCamera", &pCamera));

            // Stash early so LoadTerrain can use them.
            m_pEngine = pEngine;
            m_pSession   = pSession;
            m_pWorld  = pWorld;
            m_pGfxPlugin = pGfxPlugin;
            m_pGfxDevice = pDevice;
            m_pGfxRenderQueue = pRq;
            m_pGfxSwapChain   = pSwap;
            m_pCamera = pCamera;

            initStep = "init_day_night";
            m_DayNight.SetCycleSeconds(m_CycleSeconds);
            m_DayNight.Initialize(pWorld);

            initStep = "load_terrain";
            if (!LoadTerrain())
                return false;

            initStep = "load_sky";
            if (!LoadSky())
                return false;

            initStep = "load_fonts";
            wchar_t exePath[MAX_PATH] = {};
            GetModuleFileNameW(nullptr, exePath, MAX_PATH);
            const std::filesystem::path fontsDir =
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
                return pF;
            };
            m_pFont     = LoadFont(fontsDir / "Inter-Regular.ttf",         "Inter");
            m_pFontMono = LoadFont(fontsDir / "JetBrainsMono-Regular.ttf", "JetBrainsMono");

            initStep = "create_ui";
            Gem::ThrowGemError(pWorld->EmplaceUIGraph(&m_pUIGraph));

            Gem::TGemPtr<Canvas::XUINode> pHudNode;
            Gem::ThrowGemError(m_pUIGraph->GetRootNode()->EmplaceChildNode("Hud", &pHudNode));
            pHudNode->SetLocalPosition(Canvas::Math::FloatVector2(6.0f, 6.0f));

            // A rounded panel, its border thin and gray but for an accent edge on the left, which
            // tapers and blends into the gray around the left corners
            pHudNode->SetSize(Canvas::Math::FloatVector2(384.0f, 116.0f));
            pHudNode->SetBackgroundColor(Canvas::UIColor{ 0.10f, 0.10f, 0.12f, 0.78f });
            pHudNode->SetCornerRadii({ 12.0f, 12.0f, 12.0f, 12.0f });
            pHudNode->SetBorderWidths({ 5.0f, 1.5f, 1.5f, 1.5f });
            Canvas::UIBorderColors hudBorder;
            hudBorder.Left = Canvas::UIColor{ 0.4f, 0.85f, 0.4f, 1.0f };
            hudBorder.Top = hudBorder.Right = hudBorder.Bottom = Canvas::UIColor{ 0.6f, 0.6f, 0.65f, 0.6f };
            pHudNode->SetBorderColors(hudBorder);

            Gem::ThrowGemError(pHudNode->EmplaceUITextElement("TitleText", &m_pTitleText));
            m_pTitleText->SetLocalOffset(Canvas::Math::FloatVector2(12.0f, 6.0f));
            m_pTitleText->SetFont(m_pFont);
            {
                Canvas::TextLayoutConfig cfg;
                cfg.FontSize = 28.0f;
                cfg.Color = Canvas::UIColor{ 1.0f, 1.0f, 1.0f, 1.0f };
                m_pTitleText->SetLayoutConfig(cfg);
            }
            m_pTitleText->SetText("Canvas Terrain Viewer");

            Gem::ThrowGemError(pHudNode->EmplaceUITextElement("StatusText", &m_pStatusText));
            m_pStatusText->SetLocalOffset(Canvas::Math::FloatVector2(12.0f, 42.0f));
            m_pStatusText->SetFont(m_pFontMono);
            {
                Canvas::TextLayoutConfig cfg;
                cfg.FontSize = 16.0f;
                cfg.Color = Canvas::UIColor{ 0.85f, 0.85f, 0.85f, 1.0f };
                m_pStatusText->SetLayoutConfig(cfg);
            }
            m_pStatusText->SetText("loading...");

            Gem::ThrowGemError(pHudNode->EmplaceUITextElement("ModeText", &m_pModeText));
            m_pModeText->SetLocalOffset(Canvas::Math::FloatVector2(12.0f, 66.0f));
            m_pModeText->SetFont(m_pFontMono);
            {
                Canvas::TextLayoutConfig cfg;
                cfg.FontSize = 16.0f;
                cfg.Color = Canvas::UIColor{ 0.4f, 1.0f, 0.4f, 1.0f };
                m_pModeText->SetLayoutConfig(cfg);
            }
            m_pModeText->SetText(kCameraIdleText);

            return true;
        }
        catch (std::bad_alloc&)
        {
            Canvas::LogError(m_pLogger.Get(), "Initialize failed at '%s' with std::bad_alloc", initStep);
            sentinel.SetResultCode(Gem::Result::OutOfMemory);
            return false;
        }
        catch (Gem::GemError& e)
        {
            Canvas::LogError(m_pLogger.Get(), "Initialize failed at '%s' with Gem::Result=%s",
                initStep, GemResultString(e.Result()));
            sentinel.SetResultCode(e.Result());
            return false;
        }
    }

    int Execute()
    {
        using clock = std::chrono::high_resolution_clock;
        using time_point = std::chrono::time_point<clock>;

        bool running = true;
        float dtime = 0.0f;
        size_t fpsCounter = 0;
        time_point prevTime{};
        time_point fpsTime = clock::now();
        int frameCount = 0;

        constexpr float kMoveSpeedSlow = 32.0f;
        constexpr float kMoveSpeedFast = 320.0f;
        constexpr float kMouseSensitivity = 0.003f;
        constexpr float kPitchLimit = static_cast<float>(Canvas::Math::Pi / 2.0) - 0.01f;

        struct CursorGuard
        {
            Canvas::Platform::XWindow* p;
            ~CursorGuard() { p->SetMouseCaptured(false); }
        } cursorGuard{m_pWindow.Get()};

        for (; running;)
        {
            time_point currTime = clock::now();
            if (prevTime != time_point{})
                dtime = std::chrono::duration<float>(currTime - prevTime).count();
            prevTime = currTime;

            float fpsDt = std::chrono::duration<float>(currTime - fpsTime).count();
            if (fpsDt > 1.0f)
            {
                m_fps = fpsCounter / fpsDt;
                if (m_logFps) Canvas::LogInfo(m_pLogger.Get(), "FPS: %.1f", m_fps);
                fpsTime = currTime;
                fpsCounter = 0;
            }
            ++fpsCounter;
            ++frameCount;

            // Keep swap-chain back buffers + the HUD's bounds in sync with the
            // window client area (manual resize and Alt+Enter / --fullscreen).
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

            const bool hasFocus = m_pWindow->HasFocus();

            // Alt+Enter toggles borderless fullscreen.  Edge-detected via raw input
            // (IsKeyPressed fires once per physical press), so holding the combo
            // does not repeatedly toggle.
            if (hasFocus && (m_pInput->IsKeyDown(Key::LeftAlt) || m_pInput->IsKeyDown(Key::RightAlt)) && m_pInput->IsKeyPressed(Key::Enter))
                m_pWindow->SetFullscreen(!m_pWindow->IsFullscreen());

            // Holding the right mouse button controls the camera: it captures the mouse, which
            // hides the cursor, and mouse look and WASD move the camera.  Otherwise the pointer
            // is free.
            const bool cameraControl = hasFocus && m_pInput->IsMouseButtonDown(MouseButton::Right);
            if (cameraControl != m_pWindow->IsMouseCaptured())
                m_pWindow->SetMouseCaptured(cameraControl);

            // Camera mouse-look.
            float dx = 0.0f, dy = 0.0f;
            bool rotated = false;
            if (m_pWindow->IsMouseCaptured())
            {
                m_pInput->GetMouseDelta(dx, dy);
                if (std::fabs(dx) > 0.0f || std::fabs(dy) > 0.0f)
                {
                    m_CameraYaw   -= dx * kMouseSensitivity;
                    m_CameraPitch -= dy * kMouseSensitivity;
                    m_CameraPitch = std::clamp(m_CameraPitch, -kPitchLimit, kPitchLimit);
                    rotated = true;
                }
            }

            const float cy = std::cos(m_CameraYaw),   sy = std::sin(m_CameraYaw);
            const float cp = std::cos(m_CameraPitch), sp = std::sin(m_CameraPitch);
            Canvas::Math::FloatVector4 forward(cy * cp, sy * cp, sp, 0.0f);
            Canvas::Math::FloatVector4 worldUp(0.0f, 0.0f, 1.0f, 0.0f);
            Canvas::Math::FloatMatrix4x4 rotMat = Canvas::Math::IdentityMatrix<float, 4, 4>();
            rotMat[0] = forward;
            Canvas::Math::ComposePointToBasisVectors(worldUp, forward, rotMat[1], rotMat[2]);
            const auto cameraQuat = Canvas::Math::QuaternionFromRotationMatrix(rotMat);
            Canvas::Math::FloatVector4 right = rotMat[1];

            if (hasFocus && m_pInput->IsKeyDown(Key::Escape)) { running = false; break; }

            if (cameraControl)
            {
                Canvas::Math::FloatVector4 moveDir(0.0f, 0.0f, 0.0f, 0.0f);
                if (m_pInput->IsKeyDown(Key::W))                                               moveDir = moveDir + forward;
                if (m_pInput->IsKeyDown(Key::S))                                               moveDir = moveDir - forward;
                if (m_pInput->IsKeyDown(Key::D))                                               moveDir = moveDir - right;
                if (m_pInput->IsKeyDown(Key::A))                                               moveDir = moveDir + right;
                if (m_pInput->IsKeyDown(Key::Space))                                           moveDir = moveDir + Canvas::Math::FloatVector4(0,0,1,0);
                if (m_pInput->IsKeyDown(Key::LeftCtrl) || m_pInput->IsKeyDown(Key::RightCtrl)) moveDir = moveDir - Canvas::Math::FloatVector4(0,0,1,0);

                const bool fast = m_pInput->IsKeyDown(Key::LeftShift) || m_pInput->IsKeyDown(Key::RightShift);
                const float speed = fast ? kMoveSpeedFast : kMoveSpeedSlow;

                float moveMag = std::sqrt(Canvas::Math::DotProduct(moveDir, moveDir));
                bool moved = false;
                if (moveMag > 0.001f)
                {
                    moveDir = moveDir * (1.0f / moveMag);
                    moved = true;
                }

                Canvas::XWorldObject* pCamObject = m_pCamera->GetWorldObject();
                if (pCamObject && (rotated || moved))
                {
                    Canvas::Transform view = pCamObject->GetNodeTransform(m_pCamera->GetNode());
                    if (moved)
                        view.Translation = view.Translation + moveDir * (speed * dtime);
                    view.Rotation = cameraQuat;
                    pCamObject->SetNodeTransform(m_pCamera->GetNode(), view);
                }

                // Day/night hotkeys (edge-triggered).
                if (m_pInput->IsKeyPressed(Key::LeftBracket))  m_DayNight.ScrubMinutes(-15.0f);
                if (m_pInput->IsKeyPressed(Key::RightBracket)) m_DayNight.ScrubMinutes( 15.0f);
                if (m_pInput->IsKeyPressed(Key::Backslash))    m_DayNight.TogglePaused();
                if (m_pInput->IsKeyPressed(Key::G))            // wireframe toggle
                {
                    const bool newState = !m_pRenderer->GetGeometryWireframe();
                    m_pRenderer->SetGeometryWireframe(newState);
                    Canvas::LogInfo(m_pLogger.Get(), "Wireframe %s", newState ? "ON" : "OFF");
                }
            }

            m_DayNight.Update(dtime);
            UpdateSkyBackground();

            // Refresh status HUD.
            char buf[128];
            snprintf(buf, sizeof(buf),
                "FPS %.1f   time %s%s",
                m_fps, m_DayNight.TimeString().c_str(),
                m_DayNight.IsPaused() ? " (paused)" : "");
            if (m_statusString != buf)
            {
                m_statusString = buf;
                m_pStatusText->SetText(buf);
            }

            // Camera-mode indicator.
            {
                const char* modeStr = cameraControl ? kCameraActiveText : kCameraIdleText;
                if (m_modeString != modeStr)
                {
                    m_modeString = modeStr;
                    m_pModeText->SetText(modeStr);
                    Canvas::TextLayoutConfig cfg;
                    cfg.FontSize = 16.0f;
                    cfg.Color = cameraControl
                        ? Canvas::UIColor{ 0.4f, 1.0f, 0.4f, 1.0f }
                        : Canvas::UIColor{ 1.0f, 0.8f, 0.3f, 1.0f };
                    m_pModeText->SetLayoutConfig(cfg);
                }
            }

            m_pEngine->Update(dtime);
            if (!RenderFrame())
            {
                running = false;
                continue;
            }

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

int APIENTRY WinMain(_In_ HINSTANCE hInstance,
                     _In_opt_ HINSTANCE hPrevInstance,
                     _In_ LPSTR    lpCmdLine,
                     _In_ int       nCmdShow)
{
    UNREFERENCED_PARAMETER(hPrevInstance);
    UNREFERENCED_PARAMETER(hInstance);
    UNREFERENCED_PARAMETER(nCmdShow);

    HRESULT comInitHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool comOwned = SUCCEEDED(comInitHr);
    // RAII guard so every return path (including early-out on help / parse
    // errors) releases COM exactly once.
    struct ComGuard
    {
        bool owned;
        ~ComGuard() { if (owned) CoUninitialize(); }
    } comGuard{comOwned};

    Canvas::CTokenParser tokenParser(lpCmdLine);
    std::vector<const char*> argv;
    argv.push_back("CanvasTerrainViewer");
    for (size_t i = 0; i < tokenParser.GetTokenCount(); ++i)
        argv.push_back(tokenParser[i]);
    int argc = static_cast<int>(argv.size());

    std::string logLevel = "warn";
    std::string logFile;
    bool        logConsole = false;
    bool        logFps     = false;
    std::string gfxValidation = kDefaultGfxValidation;
    std::string gfxMaxSev  = "warning";
    std::string scenePath;
    std::string heightmapPath;
    std::string atlasAlbedoPath;
    std::string atlasORMPath;
    int         exitFrameCount = -1;
    bool        fullscreen     = false;
    // Float sentinels: NaN means "user did not supply this flag" so we know
    // whether to override the corresponding scene field.
    constexpr float kFltUnset = std::numeric_limits<float>::quiet_NaN();
    float       dxy = kFltUnset;
    float       heightScale = kFltUnset;
    float       cycleSeconds = CDayNightCycle::kDefaultCycleSeconds; // viewer pref, no override semantics

    try
    {
        InCommand::CommandParser cmdParser("CanvasTerrainViewer");
        auto& rootCmd = cmdParser.GetAppCommandDecl();
        rootCmd.SetDescription("Canvas Terrain Viewer - heightfield-driven terrain renderer");

        rootCmd.AddOption(InCommand::OptionType::Variable, "exitframecount")
            .SetDescription("Exit application after N frames (useful for automated testing)")
            .BindTo(exitFrameCount);

        rootCmd.AddOption(InCommand::OptionType::Variable, "scene")
            .SetDescription("Path to a JSON scene file (default: assets/CanvasTerrainViewer/scene.json beside the exe)")
            .BindTo(scenePath);

        rootCmd.AddOption(InCommand::OptionType::Variable, "heightmap")
            .SetDescription("Heightfield bitmap path (overrides scene.tiles[0].heightmap)")
            .BindTo(heightmapPath);

        rootCmd.AddOption(InCommand::OptionType::Variable, "atlas-albedo")
            .SetDescription("Material atlas albedo path (overrides scene.material.atlasAlbedo)")
            .BindTo(atlasAlbedoPath);

        rootCmd.AddOption(InCommand::OptionType::Variable, "atlas-orm")
            .SetDescription("Material atlas ORM path (overrides scene.material.atlasORM)")
            .BindTo(atlasORMPath);

        rootCmd.AddOption(InCommand::OptionType::Variable, "dxy")
            .SetDescription("World spacing per heightmap texel, in meters (overrides scene.tiles[0].dxy)")
            .BindTo(dxy);

        rootCmd.AddOption(InCommand::OptionType::Variable, "heightscale")
            .SetDescription("Maximum terrain height in meters (overrides scene.tiles[0].heightScale)")
            .BindTo(heightScale);

        rootCmd.AddOption(InCommand::OptionType::Variable, "cycleseconds")
            .SetDescription("Day/night cycle length in seconds (default 300)")
            .BindTo(cycleSeconds);

        rootCmd.AddOption(InCommand::OptionType::Switch, "fullscreen")
            .SetDescription("Start in borderless fullscreen mode (toggle at runtime with Alt+Enter)")
            .BindTo(fullscreen);
        rootCmd.AddOption(InCommand::OptionType::Variable, "gfx-validation")
            .SetDescription("Graphics validation (default: debug-layer in debug builds, off in release builds)")
            .SetDomain({"off", "debug-layer", "gpu-based"})
            .BindTo(gfxValidation);

        auto& logCmd = rootCmd.AddSubCommand("log");
        logCmd.SetDescription("Configure logging output");
        logCmd.AddOption(InCommand::OptionType::Variable, "level", 'l')
            .SetDescription("Set logging level")
            .SetDomain({"trace","debug","info","warn","error","critical","off"})
            .BindTo(logLevel);
        logCmd.AddOption(InCommand::OptionType::Variable, "file", 'f')
            .SetDescription("Log file path")
            .BindTo(logFile);
        logCmd.AddOption(InCommand::OptionType::Switch, "console", 'c')
            .SetDescription("Spawn a console window with live log output")
            .BindTo(logConsole);
        logCmd.AddOption(InCommand::OptionType::Switch, "fps")
            .SetDescription("Log FPS to log output")
            .BindTo(logFps);
        logCmd.AddOption(InCommand::OptionType::Variable, "gfx-max-sev")
            .SetDescription("Cap graphics debug-layer verbosity, independent of the Canvas log level (with --gfx-validation other than off)")
            .SetDomain({"off", "corruption", "error", "warning", "info", "verbose"})
            .BindTo(gfxMaxSev);

        std::ostringstream helpStream;
        cmdParser.EnableAutoHelp("help", 'h', helpStream);
        cmdParser.ParseArgs(argc, argv.data());
        if (cmdParser.WasAutoHelpRequested())
        {
            AllocConsole();
            SetConsoleTitleA("CanvasTerrainViewer - Help");
            FILE* tmpOut = nullptr; FILE* tmpIn = nullptr;
            freopen_s(&tmpOut, "CONOUT$", "w", stdout);
            freopen_s(&tmpIn,  "CONIN$",  "r", stdin);
            std::cout << helpStream.str() << std::endl;
            std::cout << "Press any key to close..." << std::endl;
            (void)_getch();
            if (tmpOut) fclose(tmpOut);
            if (tmpIn)  fclose(tmpIn);
            FreeConsole();
            return 0;
        }
    }
    catch (const InCommand::SyntaxException& e)
    {
        std::ostringstream oss;
        oss << "Command line error: " << e.GetMessage();
        if (!e.GetToken().empty()) oss << " (token: '" << e.GetToken() << "')";
        MessageBoxA(nullptr, oss.str().c_str(), "CanvasTerrainViewer", MB_OK | MB_ICONERROR);
        return -1;
    }
    catch (const InCommand::ApiException& e)
    {
        std::ostringstream oss;
        oss << "Internal error: " << e.GetMessage();
        MessageBoxA(nullptr, oss.str().c_str(), "CanvasTerrainViewer", MB_OK | MB_ICONERROR);
        return -1;
    }

    QLog::Level qlogLevel = QLog::Level::Warn;
    if      (logLevel == "trace")    qlogLevel = QLog::Level::Trace;
    else if (logLevel == "debug")    qlogLevel = QLog::Level::Debug;
    else if (logLevel == "info")     qlogLevel = QLog::Level::Info;
    else if (logLevel == "warn")     qlogLevel = QLog::Level::Warn;
    else if (logLevel == "error")    qlogLevel = QLog::Level::Error;
    else if (logLevel == "critical") qlogLevel = QLog::Level::Critical;
    else if (logLevel == "off")      qlogLevel = QLog::Level::Off;

    Canvas::GfxDebugSeverity gfxDebugSeverity = Canvas::GfxDebugSeverity::Warning;
    if      (gfxMaxSev == "off")        gfxDebugSeverity = Canvas::GfxDebugSeverity::Off;
    else if (gfxMaxSev == "corruption") gfxDebugSeverity = Canvas::GfxDebugSeverity::Corruption;
    else if (gfxMaxSev == "error")      gfxDebugSeverity = Canvas::GfxDebugSeverity::Error;
    else if (gfxMaxSev == "warning")    gfxDebugSeverity = Canvas::GfxDebugSeverity::Warning;
    else if (gfxMaxSev == "info")       gfxDebugSeverity = Canvas::GfxDebugSeverity::Info;
    else if (gfxMaxSev == "verbose")    gfxDebugSeverity = Canvas::GfxDebugSeverity::Verbose;

    Canvas::GfxValidation gfxValidationLevel = Canvas::GfxValidation::Off;
    if      (gfxValidation == "debug-layer") gfxValidationLevel = Canvas::GfxValidation::DebugLayer;
    else if (gfxValidation == "gpu-based")   gfxValidationLevel = Canvas::GfxValidation::GpuBased;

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
        logFilePath = std::filesystem::path(exePathBuf).parent_path() /
            (std::string("CanvasTerrainViewer_") + timeBuf + ".log");
    }
    else
        logFilePath = logFile;

    std::unique_ptr<CConsole> pConsole;
    if (logConsole) pConsole = std::make_unique<CConsole>();

    CLogSink logSink(logFilePath, logConsole);
    auto qlogLogger = std::make_unique<QLog::Logger>(logSink, qlogLevel);

    Gem::TGemPtr<Canvas::QLogAdapter> pAdapter;
    Gem::ThrowGemError(Gem::TGenericImpl<Canvas::QLogAdapter>::Create(
        &pAdapter, qlogLogger.release()));
    Gem::TGemPtr<Canvas::XLogger> pLogger;
    pAdapter->QueryInterface(&pLogger);

    Canvas::LogInfo(pLogger.Get(), "Log file: %s", logFilePath.string().c_str());
    Canvas::LogInfo(pLogger.Get(),
        "Startup: --scene='%s' --heightmap='%s' --atlas-albedo='%s' --atlas-orm='%s' "
        "--dxy=%g --heightscale=%g --cycleseconds=%.1f --fullscreen=%d log='%s'",
        scenePath.c_str(), heightmapPath.c_str(), atlasAlbedoPath.c_str(), atlasORMPath.c_str(),
        static_cast<double>(dxy), static_cast<double>(heightScale),
        cycleSeconds, fullscreen ? 1 : 0, logLevel.c_str());

    auto pathFromUtf8 = [](const std::string& s) {
        return s.empty() ? std::filesystem::path{} : std::filesystem::path(std::u8string(s.begin(), s.end()));
    };

    // -------------------------------------------------------------------------
    // Scene: load JSON (or fall back to built-in defaults), then apply CLI
    // overrides on top.
    // -------------------------------------------------------------------------
    const std::filesystem::path exeDir = std::filesystem::path(exePathBuf).parent_path();

    Canvas::TerrainViewer::SceneConfig scene;
    Canvas::TerrainViewer::ApplyDefaults(scene);
    // Resolve the built-in default paths against the exe directory, which is
    // where the staged sample assets live.
    {
        auto resolveExe = [&](std::filesystem::path& p) {
            if (!p.empty() && p.is_relative())
                p = std::filesystem::weakly_canonical(exeDir / p);
        };
        for (auto& t : scene.Tiles) resolveExe(t.Heightmap);
        resolveExe(scene.Material.AtlasAlbedo);
        resolveExe(scene.Material.AtlasORM);
    }

    std::filesystem::path resolvedScenePath;
    if (!scenePath.empty())
        resolvedScenePath = pathFromUtf8(scenePath);
    else if (std::filesystem::exists(exeDir / "assets" / "CanvasTerrainViewer" / "scene.json"))
        resolvedScenePath = exeDir / "assets" / "CanvasTerrainViewer" / "scene.json";

    if (!resolvedScenePath.empty())
    {
        if (!Canvas::TerrainViewer::LoadSceneConfig(resolvedScenePath, &scene, pLogger.Get()))
        {
            Canvas::LogError(pLogger.Get(), "Failed to load scene '%s'; aborting",
                resolvedScenePath.string().c_str());
            return FALSE;
        }
    }
    else
    {
        Canvas::LogInfo(pLogger.Get(), "No --scene supplied and no assets/CanvasTerrainViewer/scene.json found; using built-in defaults");
    }

    // Apply CLI overrides on top of the loaded/default scene.
    if (scene.Tiles.empty()) scene.Tiles.emplace_back();
    Canvas::TerrainViewer::SceneTile& tile0 = scene.Tiles.front();
    if (!heightmapPath.empty())   tile0.Heightmap = pathFromUtf8(heightmapPath);
    if (std::isfinite(dxy))       tile0.Dxy = dxy;
    if (std::isfinite(heightScale)) tile0.HeightScale = heightScale;
    if (!atlasAlbedoPath.empty()) scene.Material.AtlasAlbedo = pathFromUtf8(atlasAlbedoPath);
    if (!atlasORMPath.empty())    scene.Material.AtlasORM    = pathFromUtf8(atlasORMPath);

    auto pApp = std::make_unique<CTerrainApp>(
        "CanvasTerrainViewer", pLogger,
        exitFrameCount, logFps,
        std::move(scene), cycleSeconds, fullscreen, gfxDebugSeverity, gfxValidationLevel);

    if (!pApp->Initialize())
    {
        Canvas::LogError(pLogger.Get(), "Application initialization failed; exiting");
        return FALSE;
    }

    int rc = pApp->Execute();
    pApp.reset();
    return rc;
}
