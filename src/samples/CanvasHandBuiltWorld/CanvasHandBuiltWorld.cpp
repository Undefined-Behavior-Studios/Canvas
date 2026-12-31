// CanvasHandBuiltWorld.cpp
//
// A world built entirely from public Canvas API calls, with the kinds of content a package
// holds, so that a loader built on the same calls can load the same world from a package.
//
// Controls:
//   Right mouse button: hold to control the camera (hides the cursor)
//   WASD / Space-Ctrl : move, while the right mouse button is held
//   Mouse             : look, while the right mouse button is held
//   Alt+Enter         : toggle borderless fullscreen
//   Esc               : exit

#include "pch.h"
#include "QLogAdapter.h"
#include "TokenParser.h"
#include "InCommand.h"

#include <conio.h>

// D3D12 Agility SDK exports: the D3D12 runtime loads D3D12Core.dll from D3D12SDKPath when its
// SDK version matches D3D12SDKVersion.
extern "C" { __declspec(dllexport) extern const UINT D3D12SDKVersion = CANVAS_D3D12_SDK_VERSION; }
extern "C" { __declspec(dllexport) extern const char* D3D12SDKPath = ".\\D3D12\\"; }

using Canvas::Platform::Key;
using Canvas::Platform::MouseButton;

namespace
{

// A debug build runs with the graphics debug layer unless --gfx-validation says otherwise
#if defined(_DEBUG)
constexpr const char *kDefaultGfxValidation = "debug-layer";
#else
constexpr const char *kDefaultGfxValidation = "off";
#endif

constexpr const char *kAppName = "CanvasHandBuiltWorld";

using Canvas::Math::FloatMatrix4x4;
using Canvas::Math::FloatQuaternion;
using Canvas::Math::FloatVector4;

//------------------------------------------------------------------------------------------------
// Writes each log message to the debugger, a log file, and optionally a console window.
class CLogSink : public QLog::Sink
{
    std::ofstream m_LogFile;
    bool m_ConsoleOutput;

public:
    CLogSink(const std::filesystem::path &logFilePath, bool consoleOutput) :
        m_ConsoleOutput(consoleOutput)
    {
        if (!logFilePath.empty())
            m_LogFile.open(logFilePath, std::ios::out | std::ios::trunc);
    }

    void Write(const QLog::Message &message) override
    {
        std::ostringstream oss;
        oss << QLog::FormatTimestamp(message) << QLog::ToString(message.level) << ": " << message.text << '\n';
        const std::string formatted = oss.str();

        OutputDebugStringA(formatted.c_str());
        if (m_LogFile.is_open())
        {
            m_LogFile << formatted;
            m_LogFile.flush();
        }
        if (m_ConsoleOutput)
            fputs(formatted.c_str(), stdout);
    }
};

//------------------------------------------------------------------------------------------------
// A console window for live log output, for the app's lifetime.
class CConsole
{
    FILE *m_pStdout = nullptr;
    FILE *m_pStderr = nullptr;

public:
    CConsole()
    {
        AllocConsole();
        SetConsoleTitleA("CanvasHandBuiltWorld - Log");
        freopen_s(&m_pStdout, "CONOUT$", "w", stdout);
        freopen_s(&m_pStderr, "CONOUT$", "w", stderr);
    }
    ~CConsole()
    {
        if (m_pStdout) fclose(m_pStdout);
        if (m_pStderr) fclose(m_pStderr);
        FreeConsole();
    }
};

//------------------------------------------------------------------------------------------------
// The rotation that turns an object's local +X (forward) along forward, keeping its +Z toward
// worldUp.
FloatQuaternion QuaternionLookingAlong(const FloatVector4 &forward, const FloatVector4 &worldUp)
{
    FloatMatrix4x4 m = Canvas::Math::IdentityMatrix<float, 4, 4>();
    m[0] = forward.Normalize();
    Canvas::Math::ComposePointToBasisVectors(worldUp, m[0], m[1], m[2]);
    return Canvas::Math::QuaternionFromRotationMatrix(m);
}

//------------------------------------------------------------------------------------------------
// Sky

// The world-space direction through texel (x, y) of a cube face of size texels, in the
// device's face order: +X, -X, +Y, -Y, +Z, -Z.  World +Z is up.
FloatVector4 CubeTexelDirection(uint32_t face, uint32_t x, uint32_t y, uint32_t size)
{
    const float s = 2.0f * (float(x) + 0.5f) / float(size) - 1.0f;
    const float t = 2.0f * (float(y) + 0.5f) / float(size) - 1.0f;
    FloatVector4 dir;
    switch (face)
    {
    case 0:  dir = FloatVector4( 1.0f,   -t,   -s, 0.0f); break;
    case 1:  dir = FloatVector4(-1.0f,   -t,    s, 0.0f); break;
    case 2:  dir = FloatVector4(    s, 1.0f,    t, 0.0f); break;
    case 3:  dir = FloatVector4(    s,-1.0f,   -t, 0.0f); break;
    case 4:  dir = FloatVector4(    s,   -t, 1.0f, 0.0f); break;
    default: dir = FloatVector4(   -s,   -t,-1.0f, 0.0f); break;
    }
    return dir.Normalize();
}

// The sky's linear color in direction dir: a pale horizon fading to a deep zenith above, and
// to a dark ground below.
FloatVector4 SkyColor(const FloatVector4 &dir)
{
    const FloatVector4 zenith(0.10f, 0.28f, 0.70f, 1.0f);
    const FloatVector4 horizon(0.70f, 0.80f, 0.92f, 1.0f);
    const FloatVector4 ground(0.18f, 0.16f, 0.13f, 1.0f);
    if (dir.Z >= 0.0f)
    {
        const float t = std::sqrt(dir.Z);
        return horizon + (zenith - horizon) * t;
    }
    const float t = std::min(1.0f, -dir.Z * 8.0f);
    return horizon + (ground - horizon) * t;
}

uint8_t ToUNorm8(float value)
{
    return uint8_t(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
}

// Creates a cube map of the sky, uploads its six faces, and seals it.
Gem::TGemPtr<Canvas::XGfxTexture> CreateSkyCube(Canvas::XGfxDevice *pDevice, uint32_t size)
{
    const Canvas::GfxTextureDesc desc = Canvas::GfxTextureDesc::TextureDescCube(
        Canvas::GfxFormat::R8G8B8A8_UNorm, size, 1, Canvas::GfxTextureFlags::ShaderResource);
    Gem::TGemPtr<Canvas::XGfxTexture> pCube;
    Gem::ThrowGemError(pDevice->CreateTexture(desc, &pCube));

    std::vector<uint8_t> pixels(size_t(size) * size * 4);
    for (uint32_t face = 0; face < 6; ++face)
    {
        for (uint32_t y = 0; y < size; ++y)
        {
            for (uint32_t x = 0; x < size; ++x)
            {
                const FloatVector4 color = SkyColor(CubeTexelDirection(face, x, y, size));
                uint8_t *pTexel = &pixels[(size_t(y) * size + x) * 4];
                pTexel[0] = ToUNorm8(color.X);
                pTexel[1] = ToUNorm8(color.Y);
                pTexel[2] = ToUNorm8(color.Z);
                pTexel[3] = 255;
            }
        }
        // A one-mip cube's subresource index is its face index
        Gem::ThrowGemError(pDevice->UploadTextureRegion(pCube, face, 0, 0, size, size, pixels.data(), size * 4));
    }
    Gem::ThrowGemError(pCube->Seal());
    return pCube;
}

//------------------------------------------------------------------------------------------------
struct AppOptions
{
    int ExitFrameCount = -1;
    bool Fullscreen = false;
    bool LogFps = false;
    Canvas::GfxDebugSeverity GfxDebugSeverity = Canvas::GfxDebugSeverity::Warning;
    Canvas::GfxValidation GfxValidation = Canvas::GfxValidation::Off;
};

//------------------------------------------------------------------------------------------------
class CApp
{
    AppOptions m_Options;
    Gem::TGemPtr<Canvas::XLogger> m_pLogger;
    Gem::TGemPtr<Canvas::Platform::XWindow> m_pWindow;
    Gem::TGemPtr<Canvas::Platform::XRawInput> m_pInput;
    Gem::TGemPtr<Canvas::XGfxBackend> m_pGfxBackend;
    Gem::TGemPtr<Canvas::XEngine> m_pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> m_pDevice;
    Gem::TGemPtr<Canvas::XRenderer> m_pRenderer;
    Gem::TGemPtr<Canvas::XGfxSwapChain> m_pSwapChain;
    Gem::TGemPtr<Canvas::XGameSession> m_pSession;
    Gem::TGemPtr<Canvas::XWorld> m_pWorld;
    Gem::TGemPtr<Canvas::XGfxTexture> m_pSkyCube;

    // The free camera is a world object of its own, which the controls move by its root node
    Gem::TGemPtr<Canvas::XWorldObject> m_pFreeCameraObject;
    Gem::TGemPtr<Canvas::XCamera> m_pFreeCamera;
    float m_CameraYaw = 0.0f;
    float m_CameraPitch = 0.0f;

    int m_LastClientWidth = 0;
    int m_LastClientHeight = 0;

public:
    CApp(const AppOptions &options, Gem::TGemPtr<Canvas::XLogger> pLogger) :
        m_Options(options),
        m_pLogger(std::move(pLogger))
    {
    }

    bool Initialize()
    {
        const char *step = "startup";
        try
        {
            step = "create_window";
            Canvas::Platform::WindowDesc windowDesc;
            windowDesc.Title = kAppName;
            windowDesc.Width = 1280;
            windowDesc.Height = 768;
            Gem::ThrowGemError(Canvas::Platform::CreatePlatformWindow(windowDesc, &m_pWindow, &m_pInput));
            m_pWindow->Show();
            if (m_Options.Fullscreen)
                m_pWindow->SetFullscreen(true);

            step = "load_gfx_plugin";
            Gem::TGemPtr<Canvas::XPlugin> pGfxPlugin;
            Gem::ThrowGemError(Canvas::LoadPluginLibrary("CanvasGfx12.dll", &pGfxPlugin));
            Gem::ThrowGemError(pGfxPlugin->QueryInterface(&m_pGfxBackend));

            step = "create_engine";
            Canvas::EngineDesc engineDesc;
            engineDesc.pLogger = m_pLogger;
            engineDesc.pGraphicsBackend = m_pGfxBackend;
            engineDesc.GraphicsValidation = m_Options.GfxValidation;
            Gem::ThrowGemError(Canvas::CreateEngine(engineDesc, &m_pEngine));
            m_pDevice = m_pEngine->GetGfxDevice();
            m_pRenderer = m_pEngine->GetRenderer();
            m_pDevice->SetDebugMessageSeverity(m_Options.GfxDebugSeverity);

            step = "create_swap_chain";
            Gem::ThrowGemError(m_pDevice->CreateSwapChain(
                m_pWindow->GetNativeWindow(), true, &m_pSwapChain, Canvas::GfxFormat::R16G16B16A16_Float, 4));

            step = "create_world";
            Gem::ThrowGemError(m_pEngine->EmplaceGameSession("HandBuiltWorld", &m_pSession));
            Gem::ThrowGemError(m_pSession->EmplaceWorld("Village", &m_pWorld));
            Gem::ThrowGemError(m_pSession->ActivateWorld(m_pWorld));

            step = "create_sky";
            CreateSky();

            step = "create_camera";
            CreateFreeCamera();
            return true;
        }
        catch (const Gem::GemError &e)
        {
            Canvas::LogError(m_pLogger.Get(), "Initialize failed at '%s': %s", step, GemResultString(e.Result()));
            return false;
        }
        catch (const std::exception &e)
        {
            Canvas::LogError(m_pLogger.Get(), "Initialize failed at '%s': %s", step, e.what());
            return false;
        }
    }

    int Execute()
    {
        using Clock = std::chrono::high_resolution_clock;

        struct CursorGuard
        {
            Canvas::Platform::XWindow *pWindow;
            ~CursorGuard() { pWindow->SetMouseCaptured(false); }
        } cursorGuard{ m_pWindow.Get() };

        Clock::time_point prevTime = {};
        Clock::time_point fpsTime = Clock::now();
        size_t fpsFrames = 0;
        int frameCount = 0;

        for (bool running = true; running;)
        {
            const Clock::time_point currTime = Clock::now();
            const float dtime = prevTime != Clock::time_point{}
                ? std::chrono::duration<float>(currTime - prevTime).count() : 0.0f;
            prevTime = currTime;

            ++fpsFrames;
            const float fpsSeconds = std::chrono::duration<float>(currTime - fpsTime).count();
            if (m_Options.LogFps && fpsSeconds > 0.5f)
            {
                Canvas::LogInfo(m_pLogger.Get(), "FPS: %.1f", float(fpsFrames) / fpsSeconds);
                fpsTime = currTime;
                fpsFrames = 0;
            }

            HandleResize();
            HandleInputAndCamera(dtime);
            if (m_pInput->IsKeyDown(Key::Escape))
                running = false;

            m_pEngine->Update(dtime);
            if (!RenderFrame())
                running = false;

            if (m_Options.ExitFrameCount > 0 && ++frameCount >= m_Options.ExitFrameCount)
            {
                Canvas::LogInfo(m_pLogger.Get(), "Auto-exit after %d frames", frameCount);
                running = false;
            }
            if (!m_pWindow->PumpMessages())
                running = false;
        }
        return 0;
    }

private:
    // Draws one view of the whole back buffer: the free camera's view of the world.  Returns
    // false, having logged why, when the frame fails.
    bool RenderFrame()
    {
        try
        {
            Gem::TGemPtr<Canvas::XGfxTexture> pBackBuffer;
            Gem::ThrowGemError(m_pSwapChain->GetBackBuffer(&pBackBuffer));

            Gem::ThrowGemError(m_pRenderer->BeginFrame());
            Gem::ThrowGemError(m_pRenderer->BeginView({ pBackBuffer, {} }));
            Gem::ThrowGemError(m_pRenderer->RenderSceneGraph(m_pFreeCamera));
            Gem::ThrowGemError(m_pRenderer->EndView());
            Gem::ThrowGemError(m_pRenderer->EndFrame());
            Gem::ThrowGemError(m_pRenderer->Present(m_pSwapChain));
        }
        catch (const Gem::GemError &e)
        {
            Canvas::LogError(m_pLogger.Get(), "Rendering failed: %s", GemResultString(e.Result()));
            return false;
        }
        return true;
    }

    // The world's background: a procedural sky cube map with the sun's disc in it.
    void CreateSky()
    {
        m_pSkyCube = CreateSkyCube(m_pDevice, 128);

        Canvas::GfxBackgroundDesc background;
        background.pSkyboxCubemapA = m_pSkyCube;
        background.SunDirection = FloatVector4(0.45f, -0.35f, 0.82f, 0.0f).Normalize();
        background.SunColor = FloatVector4(1.0f, 0.95f, 0.85f, 1.0f);
        m_pWorld->GetSceneGraph()->SetBackground(&background);
    }

    void CreateFreeCamera()
    {
        Canvas::CameraDesc desc;
        desc.NearClip = 0.1f;
        desc.FarClip = 500.0f;
        desc.FovAngle = float(Canvas::Math::Pi / 4.0);
        Gem::ThrowGemError(m_pWorld->GetSceneGraph()->EmplaceWorldObject(nullptr, "FreeCamera", &m_pFreeCameraObject));
        Gem::ThrowGemError(m_pFreeCameraObject->EmplaceCamera(desc, 0, "FreeCamera", &m_pFreeCamera));

        // Stand at eye height, looking a little above the horizon
        m_CameraYaw = 0.0f;
        m_CameraPitch = 0.1f;
        Canvas::Transform view;
        view.Translation = FloatVector4(-20.0f, 0.0f, 1.7f, 1.0f);
        view.Rotation = QuaternionLookingAlong(CameraForward(), FloatVector4(0.0f, 0.0f, 1.0f, 0.0f));
        m_pFreeCameraObject->SetNodeTransform(0, view);
    }

    FloatVector4 CameraForward() const
    {
        const float cy = std::cos(m_CameraYaw), sy = std::sin(m_CameraYaw);
        const float cp = std::cos(m_CameraPitch), sp = std::sin(m_CameraPitch);
        return FloatVector4(cy * cp, sy * cp, sp, 0.0f);
    }

    void HandleResize()
    {
        int width = 0, height = 0;
        m_pWindow->GetClientSize(width, height);
        if (width > 0 && height > 0 && (width != m_LastClientWidth || height != m_LastClientHeight))
        {
            m_pSwapChain->ResizeBuffers(uint32_t(width), uint32_t(height));
            m_LastClientWidth = width;
            m_LastClientHeight = height;
        }
    }

    void HandleInputAndCamera(float dtime)
    {
        const bool hasFocus = m_pWindow->HasFocus();
        if (hasFocus && (m_pInput->IsKeyDown(Key::LeftAlt) || m_pInput->IsKeyDown(Key::RightAlt)) && m_pInput->IsKeyPressed(Key::Enter))
            m_pWindow->SetFullscreen(!m_pWindow->IsFullscreen());

        // Holding the right mouse button controls the camera: it captures the mouse, which hides
        // the cursor, and mouse look and WASD move the camera.  Otherwise the pointer is free.
        const bool cameraControl = hasFocus && m_pInput->IsMouseButtonDown(MouseButton::Right);
        if (cameraControl != m_pWindow->IsMouseCaptured())
            m_pWindow->SetMouseCaptured(cameraControl);
        if (!cameraControl)
            return;

        float dx = 0.0f, dy = 0.0f;
        m_pInput->GetMouseDelta(dx, dy);

        constexpr float kMouseSensitivity = 0.003f;
        constexpr float kPitchLimit = float(Canvas::Math::Pi / 2.0) - 0.01f;
        constexpr float kMoveSpeed = 8.0f;

        m_CameraYaw -= dx * kMouseSensitivity;
        m_CameraPitch = std::clamp(m_CameraPitch - dy * kMouseSensitivity, -kPitchLimit, kPitchLimit);

        const FloatVector4 forward = CameraForward();
        const FloatVector4 worldUp(0.0f, 0.0f, 1.0f, 0.0f);
        FloatMatrix4x4 rotation = Canvas::Math::IdentityMatrix<float, 4, 4>();
        rotation[0] = forward;
        Canvas::Math::ComposePointToBasisVectors(worldUp, forward, rotation[1], rotation[2]);
        const FloatVector4 left = rotation[1];

        FloatVector4 move(0.0f, 0.0f, 0.0f, 0.0f);
        if (m_pInput->IsKeyDown(Key::W)) move = move + forward;
        if (m_pInput->IsKeyDown(Key::S)) move = move - forward;
        if (m_pInput->IsKeyDown(Key::A)) move = move + left;
        if (m_pInput->IsKeyDown(Key::D)) move = move - left;
        if (m_pInput->IsKeyDown(Key::Space)) move = move + worldUp;
        if (m_pInput->IsKeyDown(Key::LeftCtrl) || m_pInput->IsKeyDown(Key::RightCtrl)) move = move - worldUp;

        const float length = std::sqrt(Canvas::Math::DotProduct(move, move));
        if (length > 1e-4f)
            move = move * (kMoveSpeed * dtime / length);

        Canvas::Transform view = m_pFreeCameraObject->GetNodeTransform(0);
        view.Translation = view.Translation + move;
        view.Rotation = Canvas::Math::QuaternionFromRotationMatrix(rotation);
        m_pFreeCameraObject->SetNodeTransform(0, view);
    }
};

//------------------------------------------------------------------------------------------------
QLog::Level ParseLogLevel(const std::string &level)
{
    if (level == "trace")    return QLog::Level::Trace;
    if (level == "debug")    return QLog::Level::Debug;
    if (level == "info")     return QLog::Level::Info;
    if (level == "error")    return QLog::Level::Error;
    if (level == "critical") return QLog::Level::Critical;
    if (level == "off")      return QLog::Level::Off;
    return QLog::Level::Warn;
}

Canvas::GfxDebugSeverity ParseGfxDebugSeverity(const std::string &severity)
{
    if (severity == "off")        return Canvas::GfxDebugSeverity::Off;
    if (severity == "corruption") return Canvas::GfxDebugSeverity::Corruption;
    if (severity == "error")      return Canvas::GfxDebugSeverity::Error;
    if (severity == "info")       return Canvas::GfxDebugSeverity::Info;
    if (severity == "verbose")    return Canvas::GfxDebugSeverity::Verbose;
    return Canvas::GfxDebugSeverity::Warning;
}

Canvas::GfxValidation ParseGfxValidation(const std::string &validation)
{
    if (validation == "debug-layer") return Canvas::GfxValidation::DebugLayer;
    if (validation == "gpu-based")   return Canvas::GfxValidation::GpuBased;
    return Canvas::GfxValidation::Off;
}

// The default log file: CanvasHandBuiltWorld_<timestamp>.log next to the executable.
std::filesystem::path DefaultLogPath()
{
    wchar_t exePath[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm local = {};
    localtime_s(&local, &now);
    char stamp[32];
    std::strftime(stamp, sizeof(stamp), "%Y%m%d%H%M%S", &local);
    return std::filesystem::path(exePath).parent_path() / (std::string(kAppName) + "_" + stamp + ".log");
}

} // namespace

int APIENTRY WinMain(_In_ HINSTANCE hInstance, _In_opt_ HINSTANCE hPrevInstance, _In_ LPSTR lpCmdLine, _In_ int nCmdShow)
{
    UNREFERENCED_PARAMETER(hInstance);
    UNREFERENCED_PARAMETER(hPrevInstance);
    UNREFERENCED_PARAMETER(nCmdShow);

    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool comOwned = SUCCEEDED(comHr);

    Canvas::CTokenParser tokenParser(lpCmdLine);
    std::vector<const char *> argv;
    argv.push_back(kAppName);
    for (size_t i = 0; i < tokenParser.GetTokenCount(); ++i)
        argv.push_back(tokenParser[i]);

    AppOptions options;
    std::string logFile;
    bool logConsole = false;
    std::string logLevel = "warn";
    std::string gfxMaxSev = "warning";
    std::string gfxValidation = kDefaultGfxValidation;

    try
    {
        InCommand::CommandParser parser(kAppName);
        auto &root = parser.GetAppCommandDecl();
        root.SetDescription("A Canvas world built entirely from public API calls");
        root.AddOption(InCommand::OptionType::Variable, "exitframecount")
            .SetDescription("Exit after N frames (testing)").BindTo(options.ExitFrameCount);
        root.AddOption(InCommand::OptionType::Switch, "fullscreen")
            .SetDescription("Start in borderless fullscreen").BindTo(options.Fullscreen);
        root.AddOption(InCommand::OptionType::Variable, "gfx-validation")
            .SetDescription("Graphics validation (default: debug-layer in debug builds, off in release builds)")
            .SetDomain({ "off", "debug-layer", "gpu-based" })
            .BindTo(gfxValidation);

        auto &logCmd = root.AddSubCommand("log");
        logCmd.SetDescription("Configure logging output");
        logCmd.AddOption(InCommand::OptionType::Variable, "level", 'l')
            .SetDescription("Set logging level")
            .SetDomain({ "trace", "debug", "info", "warn", "error", "critical", "off" }).BindTo(logLevel);
        logCmd.AddOption(InCommand::OptionType::Variable, "file", 'f')
            .SetDescription("Log file path (default: CanvasHandBuiltWorld_<timestamp>.log next to executable)")
            .BindTo(logFile);
        logCmd.AddOption(InCommand::OptionType::Switch, "console", 'c')
            .SetDescription("Spawn a console window with live log output").BindTo(logConsole);
        logCmd.AddOption(InCommand::OptionType::Switch, "fps")
            .SetDescription("Log FPS to the log output").BindTo(options.LogFps);
        logCmd.AddOption(InCommand::OptionType::Variable, "gfx-max-sev")
            .SetDescription("Cap graphics debug-layer verbosity, independent of the Canvas log level (with --gfx-validation other than off)")
            .SetDomain({ "off", "corruption", "error", "warning", "info", "verbose" })
            .BindTo(gfxMaxSev);

        std::ostringstream helpStream;
        parser.EnableAutoHelp("help", 'h', helpStream);
        parser.ParseArgs(int(argv.size()), argv.data());

        if (parser.WasAutoHelpRequested())
        {
            AllocConsole();
            SetConsoleTitleA("CanvasHandBuiltWorld - Help");
            FILE *pOut = nullptr;
            freopen_s(&pOut, "CONOUT$", "w", stdout);
            std::cout << helpStream.str() << std::endl;
            std::cout << "Press any key to close..." << std::endl;
            (void)_getch();
            if (pOut) fclose(pOut);
            FreeConsole();
            if (comOwned) CoUninitialize();
            return 0;
        }
    }
    catch (const InCommand::SyntaxException &e)
    {
        MessageBoxA(nullptr, e.GetMessage().c_str(), kAppName, MB_OK | MB_ICONERROR);
        if (comOwned) CoUninitialize();
        return -1;
    }

    options.GfxDebugSeverity = ParseGfxDebugSeverity(gfxMaxSev);
    options.GfxValidation = ParseGfxValidation(gfxValidation);

    const std::filesystem::path logPath = logFile.empty() ? DefaultLogPath() : std::filesystem::path(logFile);
    std::unique_ptr<CConsole> pConsole;
    if (logConsole)
        pConsole = std::make_unique<CConsole>();

    CLogSink sink(logPath, logConsole);
    auto pQLogger = std::make_unique<QLog::Logger>(sink, ParseLogLevel(logLevel));
    Gem::TGemPtr<Canvas::QLogAdapter> pAdapter;
    Gem::ThrowGemError(Gem::TGenericImpl<Canvas::QLogAdapter>::Create(&pAdapter, pQLogger.release()));
    Gem::TGemPtr<Canvas::XLogger> pLogger;
    pAdapter->QueryInterface(&pLogger);
    Canvas::LogInfo(pLogger.Get(), "Log file: %s", logPath.string().c_str());

    int result = 0;
    {
        CApp app(options, pLogger);
        if (!app.Initialize())
        {
            MessageBoxA(nullptr, "Initialization failed; see log for details.", kAppName, MB_OK | MB_ICONERROR);
            result = -1;
        }
        else
        {
            result = app.Execute();
        }
    }

    pConsole.reset();
    if (comOwned) CoUninitialize();
    return result;
}
