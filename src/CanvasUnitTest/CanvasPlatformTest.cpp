//================================================================================================
// CanvasPlatformTest - Tests for CanvasPlatform's windows and image loading
//================================================================================================

#include "pch.h"
#include "CanvasPlatform.h"
#include "ImageFiles.h"

#include <wincodec.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <thread>

namespace
{
    // A 2x2 image: red, green on the top row; blue, white on the bottom row.
    const uint8_t c_Rgb[] =
    {
        255, 0, 0,     0, 255, 0,
        0, 0, 255,     255, 255, 255,
    };

    // Encodes width x height pixels in pixelFormat with WIC's encoder for container, as the bytes
    // of an image file. TIFF takes compression; other containers ignore it.
    std::string EncodeWithWic(const GUID &container, WICPixelFormatGUID pixelFormat, uint32_t width,
        uint32_t height, const void *pPixels, uint32_t stride,
        WICTiffCompressionOption compression = WICTiffCompressionDontCare)
    {
        struct ComScope
        {
            bool owned = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
            ~ComScope() { if (owned) CoUninitialize(); }
        } com;

        CComPtr<IWICImagingFactory> pFactory;
        CComPtr<IStream> pStream;
        CComPtr<IWICBitmapEncoder> pEncoder;
        CComPtr<IWICBitmapFrameEncode> pFrame;
        CComPtr<IPropertyBag2> pOptions;
        const WICPixelFormatGUID requested = pixelFormat;
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pFactory)))
            || FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &pStream))
            || FAILED(pFactory->CreateEncoder(container, nullptr, &pEncoder))
            || FAILED(pEncoder->Initialize(pStream, WICBitmapEncoderNoCache))
            || FAILED(pEncoder->CreateNewFrame(&pFrame, &pOptions)))
        {
            ADD_FAILURE() << "WIC encoder setup failed";
            return {};
        }

        if (container == GUID_ContainerFormatTiff)
        {
            PROPBAG2 option = {};
            option.pstrName = const_cast<LPOLESTR>(L"TiffCompressionMethod");
            VARIANT value;
            VariantInit(&value);
            value.vt = VT_UI1;
            value.bVal = static_cast<BYTE>(compression);
            if (FAILED(pOptions->Write(1, &option, &value)))
                ADD_FAILURE() << "TiffCompressionMethod failed";
        }

        const UINT byteCount = stride * height;
        if (FAILED(pFrame->Initialize(pOptions))
            || FAILED(pFrame->SetSize(width, height))
            || FAILED(pFrame->SetPixelFormat(&pixelFormat))
            || pixelFormat != requested
            || FAILED(pFrame->WritePixels(height, stride, byteCount, static_cast<BYTE *>(const_cast<void *>(pPixels))))
            || FAILED(pFrame->Commit())
            || FAILED(pEncoder->Commit()))
        {
            ADD_FAILURE() << "WIC encoding failed";
            return {};
        }

        HGLOBAL hMemory = nullptr;
        GetHGlobalFromStream(pStream, &hMemory);
        STATSTG stat = {};
        pStream->Stat(&stat, STATFLAG_NONAME);
        const char *pBytes = static_cast<const char *>(GlobalLock(hMemory));
        std::string bytes(pBytes, size_t(stat.cbSize.QuadPart));
        GlobalUnlock(hMemory);
        return bytes;
    }

    // c_Rgb as 24-bit BGR rows, WIC's order.
    std::string Bgr24()
    {
        std::string bgr;
        for (int i = 0; i < 4; ++i)
        {
            bgr += char(c_Rgb[i * 3 + 2]);
            bgr += char(c_Rgb[i * 3 + 1]);
            bgr += char(c_Rgb[i * 3 + 0]);
        }
        return bgr;
    }

    // Decodes bytes to R8G8B8A8_UNorm and compares each pixel with pExpected (RGBA, top row
    // first), allowing each channel to differ by tolerance.
    void ExpectDecodes(const std::string &bytes, uint32_t width, uint32_t height,
        const uint8_t *pExpected, int tolerance, const char *pWhat)
    {
        SCOPED_TRACE(pWhat);
        Gem::TGemPtr<Canvas::Platform::XImage> pImage;
        ASSERT_EQ(Gem::Result::Success, Canvas::Platform::LoadImageData(
            reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size(),
            Canvas::GfxFormat::R8G8B8A8_UNorm, &pImage));
        ASSERT_EQ(width, pImage->GetWidth());
        ASSERT_EQ(height, pImage->GetHeight());
        const uint8_t *pPixels = pImage->GetPixels();
        for (uint32_t i = 0; i < width * height * 4; ++i)
            EXPECT_LE(std::abs(int(pExpected[i]) - int(pPixels[i])), tolerance) << "byte " << i;
    }

    class CanvasPlatformTest : public ::testing::Test
    {
    protected:
        static std::filesystem::path TempPath(const char8_t *pName)
        {
            return std::filesystem::temp_directory_path() / std::u8string(pName);
        }

        static void WriteFile(const std::filesystem::path &path, const std::string &bytes)
        {
            std::ofstream file(path, std::ios::binary | std::ios::trunc);
            file.write(bytes.data(), std::streamsize(bytes.size()));
        }

        static void ExpectRgba(Canvas::Platform::XImage *pImage)
        {
            ASSERT_EQ(2u, pImage->GetWidth());
            ASSERT_EQ(2u, pImage->GetHeight());
            EXPECT_EQ(Canvas::GfxFormat::R8G8B8A8_UNorm, pImage->GetFormat());
            EXPECT_EQ(4u, pImage->GetBytesPerPixel());
            ASSERT_EQ(16u, pImage->GetPixelByteCount());
            const uint8_t *pPixels = pImage->GetPixels();
            for (int i = 0; i < 4; ++i)
            {
                EXPECT_EQ(c_Rgb[i * 3 + 0], pPixels[i * 4 + 0]) << "pixel " << i;
                EXPECT_EQ(c_Rgb[i * 3 + 1], pPixels[i * 4 + 1]) << "pixel " << i;
                EXPECT_EQ(c_Rgb[i * 3 + 2], pPixels[i * 4 + 2]) << "pixel " << i;
                EXPECT_EQ(255, pPixels[i * 4 + 3]) << "pixel " << i;
            }
        }

    };
}

TEST_F(CanvasPlatformTest, LoadImageDataDecodesMemory)
{
    const std::string bmp = ImageFiles::Bmp(2, 2, c_Rgb);
    Gem::TGemPtr<Canvas::Platform::XImage> pImage;
    ASSERT_EQ(Gem::Result::Success, Canvas::Platform::LoadImageData(
        reinterpret_cast<const uint8_t *>(bmp.data()), bmp.size(),
        Canvas::GfxFormat::R8G8B8A8_UNorm, &pImage));
    ExpectRgba(pImage);
}

TEST_F(CanvasPlatformTest, LoadImageDataDecodesUtf8Path)
{
    // A name outside ASCII, so a path read in any narrow code page but UTF-8 fails to open.
    const std::filesystem::path path = TempPath(u8"CanvasPlatform_\u00fc\u753b.bmp");
    WriteFile(path, ImageFiles::Bmp(2, 2, c_Rgb));

    const std::u8string utf8 = path.u8string();
    Gem::TGemPtr<Canvas::Platform::XImage> pImage;
    const Gem::Result result = Canvas::Platform::LoadImageData(
        reinterpret_cast<const char *>(utf8.c_str()), Canvas::GfxFormat::R8G8B8A8_UNorm, &pImage);
    std::filesystem::remove(path);

    ASSERT_EQ(Gem::Result::Success, result);
    ExpectRgba(pImage);
}

TEST_F(CanvasPlatformTest, LoadImageDataRejectsBadArguments)
{
    Gem::TGemPtr<Canvas::Platform::XImage> pImage;
    EXPECT_EQ(Gem::Result::BadPointer, Canvas::Platform::LoadImageData(
        "image.bmp", Canvas::GfxFormat::R8G8B8A8_UNorm, nullptr));
    EXPECT_EQ(Gem::Result::InvalidArg, Canvas::Platform::LoadImageData(
        "", Canvas::GfxFormat::R8G8B8A8_UNorm, &pImage));
    EXPECT_EQ(Gem::Result::InvalidArg, Canvas::Platform::LoadImageData(
        "\xff\xfe.bmp", Canvas::GfxFormat::R8G8B8A8_UNorm, &pImage));
    EXPECT_EQ(nullptr, pImage.Get());
}

TEST_F(CanvasPlatformTest, LoadImageDataFails)
{
    const std::string bmp = ImageFiles::Bmp(2, 2, c_Rgb);
    const uint8_t *pBytes = reinterpret_cast<const uint8_t *>(bmp.data());
    Gem::TGemPtr<Canvas::Platform::XImage> pImage;

    // A target format the loader doesn't decode to
    EXPECT_TRUE(Gem::Failed(Canvas::Platform::LoadImageData(
        pBytes, bmp.size(), Canvas::GfxFormat::BC1_UNorm, &pImage)));
    EXPECT_EQ(nullptr, pImage.Get());

    // Bytes in no image encoding
    const uint8_t notAnImage[] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    EXPECT_TRUE(Gem::Failed(Canvas::Platform::LoadImageData(
        notAnImage, sizeof(notAnImage), Canvas::GfxFormat::R8G8B8A8_UNorm, &pImage)));
    EXPECT_EQ(nullptr, pImage.Get());

    // A file that doesn't exist
    const std::u8string missing = TempPath(u8"CanvasPlatform_missing.bmp").u8string();
    EXPECT_TRUE(Gem::Failed(Canvas::Platform::LoadImageData(
        reinterpret_cast<const char *>(missing.c_str()), Canvas::GfxFormat::R8G8B8A8_UNorm, &pImage)));
    EXPECT_EQ(nullptr, pImage.Get());
}

TEST_F(CanvasPlatformTest, LoadImageDataInitializesCom)
{
    const std::string bmp = ImageFiles::Bmp(2, 2, c_Rgb);
    const uint8_t *pBytes = reinterpret_cast<const uint8_t *>(bmp.data());

    // A thread that never initialized COM, and one already in a single-threaded apartment
    for (bool singleThreaded : { false, true })
    {
        Gem::Result result = Gem::Result::Fail;
        HRESULT afterHr = E_FAIL;
        std::thread thread([&]
        {
            if (singleThreaded)
                CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

            Gem::TGemPtr<Canvas::Platform::XImage> pImage;
            result = Canvas::Platform::LoadImageData(
                pBytes, bmp.size(), Canvas::GfxFormat::R8G8B8A8_UNorm, &pImage);

            // The decode leaves the thread's apartment as it found it: initializing a
            // single-threaded apartment afterward finds none (S_OK) on the thread that had none,
            // and the thread's own (S_FALSE) on the other. A multithreaded apartment the decode
            // left behind would return RPC_E_CHANGED_MODE.
            afterHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            if (SUCCEEDED(afterHr))
                CoUninitialize();
            if (singleThreaded)
                CoUninitialize();
        });
        thread.join();

        EXPECT_EQ(Gem::Result::Success, result) << "single-threaded " << singleThreaded;
        EXPECT_EQ(singleThreaded ? S_FALSE : S_OK, afterHr) << "single-threaded " << singleThreaded;
    }
}

TEST_F(CanvasPlatformTest, LoadImageDataDecodesSourceFormats)
{
    const uint8_t rgba[] =
    {
        255, 0, 0, 255,     0, 255, 0, 255,
        0, 0, 255, 255,     255, 255, 255, 255,
    };
    const std::string bgr = Bgr24();

    // PNG, 8 bits per channel without alpha, and with alpha
    ExpectDecodes(EncodeWithWic(GUID_ContainerFormatPng, GUID_WICPixelFormat24bppBGR, 2, 2, bgr.data(), 6),
        2, 2, rgba, 0, "PNG 8-bit RGB");
    const uint8_t translucent[] =
    {
        255, 0, 0, 255,     0, 255, 0, 128,
        0, 0, 255, 64,      255, 255, 255, 0,
    };
    std::string bgra;
    for (int i = 0; i < 4; ++i)
        bgra += { char(translucent[i * 4 + 2]), char(translucent[i * 4 + 1]), char(translucent[i * 4]), char(translucent[i * 4 + 3]) };
    ExpectDecodes(EncodeWithWic(GUID_ContainerFormatPng, GUID_WICPixelFormat32bppBGRA, 2, 2, bgra.data(), 8),
        2, 2, translucent, 0, "PNG 8-bit RGBA");

    // PNG, 16 bits per channel
    uint16_t rgba16[16];
    for (int i = 0; i < 16; ++i)
        rgba16[i] = uint16_t(rgba[i] * 257);
    ExpectDecodes(EncodeWithWic(GUID_ContainerFormatPng, GUID_WICPixelFormat64bppRGBA, 2, 2, rgba16, 16),
        2, 2, rgba, 0, "PNG 16-bit RGBA");

    // JPEG is lossy: one color, so chroma subsampling has no edges to blur
    uint8_t solidBgr[8 * 8 * 3];
    uint8_t solidRgba[8 * 8 * 4];
    for (int i = 0; i < 64; ++i)
    {
        solidBgr[i * 3 + 0] = 50;  solidBgr[i * 3 + 1] = 100;  solidBgr[i * 3 + 2] = 200;
        solidRgba[i * 4 + 0] = 200; solidRgba[i * 4 + 1] = 100; solidRgba[i * 4 + 2] = 50; solidRgba[i * 4 + 3] = 255;
    }
    ExpectDecodes(EncodeWithWic(GUID_ContainerFormatJpeg, GUID_WICPixelFormat24bppBGR, 8, 8, solidBgr, 24),
        8, 8, solidRgba, 4, "JPEG");

    // TIFF, uncompressed and LZW
    ExpectDecodes(EncodeWithWic(GUID_ContainerFormatTiff, GUID_WICPixelFormat24bppBGR, 2, 2, bgr.data(), 6,
        WICTiffCompressionNone), 2, 2, rgba, 0, "TIFF uncompressed");
    ExpectDecodes(EncodeWithWic(GUID_ContainerFormatTiff, GUID_WICPixelFormat24bppBGR, 2, 2, bgr.data(), 6,
        WICTiffCompressionLZW), 2, 2, rgba, 0, "TIFF LZW");

    // DDS, one 4x4 block each: BC1's color endpoints both red (565 0xF800) with every index 0,
    // and BC2's and BC3's alpha opaque before the same color block
    uint8_t red[16 * 4];
    for (int i = 0; i < 16; ++i)
    {
        red[i * 4 + 0] = 255; red[i * 4 + 1] = 0; red[i * 4 + 2] = 0; red[i * 4 + 3] = 255;
    }
    const uint8_t color[8] = { 0x00, 0xf8, 0x00, 0xf8, 0, 0, 0, 0 };
    const uint8_t bc2Alpha[8] = { 255, 255, 255, 255, 255, 255, 255, 255 };
    const uint8_t bc3Alpha[8] = { 255, 255, 0, 0, 0, 0, 0, 0 };
    const std::string colorBlock(reinterpret_cast<const char *>(color), 8);
    ExpectDecodes(ImageFiles::Dds(4, 4, "DXT1", colorBlock), 4, 4, red, 0, "DDS BC1");
    ExpectDecodes(ImageFiles::Dds(4, 4, "DXT3",
        std::string(reinterpret_cast<const char *>(bc2Alpha), 8) + colorBlock), 4, 4, red, 0, "DDS BC2");
    ExpectDecodes(ImageFiles::Dds(4, 4, "DXT5",
        std::string(reinterpret_cast<const char *>(bc3Alpha), 8) + colorBlock), 4, 4, red, 0, "DDS BC3");
}

TEST_F(CanvasPlatformTest, CreatePlatformWindow)
{
    Canvas::Platform::WindowDesc desc;
    desc.Title = "CanvasPlatformTest";
    desc.Width = 320;
    desc.Height = 200;

    // Windows open hidden, so these never appear on screen.
    Gem::TGemPtr<Canvas::Platform::XWindow> pWindow;
    Gem::TGemPtr<Canvas::Platform::XRawInput> pInput;
    ASSERT_EQ(Gem::Result::Success, Canvas::Platform::CreatePlatformWindow(desc, &pWindow, &pInput));
    ASSERT_NE(nullptr, pWindow.Get());
    ASSERT_NE(nullptr, pInput.Get());
    int width = 0, height = 0;
    pWindow->GetClientSize(width, height);
    EXPECT_EQ(320, width);
    EXPECT_EQ(200, height);
    EXPECT_TRUE(pWindow->PumpMessages());

    // Without ppInput, a window with no raw input
    Gem::TGemPtr<Canvas::Platform::XWindow> pUIWindow;
    ASSERT_EQ(Gem::Result::Success, Canvas::Platform::CreatePlatformWindow(desc, &pUIWindow));
    ASSERT_NE(nullptr, pUIWindow.Get());
    EXPECT_TRUE(pUIWindow->PumpMessages());

    EXPECT_EQ(Gem::Result::BadPointer, Canvas::Platform::CreatePlatformWindow(desc, nullptr));
}

// Posts a window message, for the window's next pump to dispatch.
static void PostToWindow(Canvas::Platform::XWindow* pWindow, UINT message, WPARAM wParam, LPARAM lParam)
{
    const HWND hWnd = static_cast<HWND>(pWindow->GetNativeWindow().Win32.hWnd);
    ASSERT_TRUE(PostMessageW(hWnd, message, wParam, lParam));
}

// Posts a key message, as the keyboard would send it.
static void PostKey(Canvas::Platform::XWindow* pWindow, UINT scanCode, bool pressed, bool repeat = false)
{
    LPARAM lParam = LPARAM(1) | (LPARAM(scanCode) << 16);
    if (!pressed)
        lParam |= LPARAM(3) << 30;      // Previously down, and released
    else if (repeat)
        lParam |= LPARAM(1) << 30;      // Previously down
    PostToWindow(pWindow, pressed ? WM_KEYDOWN : WM_KEYUP, 0, lParam);
}

static std::vector<Canvas::Platform::InputMessage> InputMessages(Canvas::Platform::XWindow* pWindow)
{
    const Canvas::Platform::InputMessage* pMessages = nullptr;
    uint32_t count = 0;
    pWindow->GetInputMessages(&pMessages, &count);
    return std::vector<Canvas::Platform::InputMessage>(pMessages, pMessages + count);
}

static Gem::TGemPtr<Canvas::Platform::XWindow> CreateTestWindow(
    Canvas::Platform::XRawInput** ppInput = nullptr)
{
    Canvas::Platform::WindowDesc desc;
    desc.Title = "CanvasPlatformTest";
    desc.Width = 320;
    desc.Height = 200;
    Gem::TGemPtr<Canvas::Platform::XWindow> pWindow;
    EXPECT_EQ(Gem::Result::Success,
        Canvas::Platform::CreatePlatformWindow(desc, &pWindow, ppInput));
    if (pWindow)
        pWindow->PumpMessages();    // Dispatches the messages of creation
    return pWindow;
}

constexpr UINT ScanW = 0x11;
constexpr UINT ScanS = 0x1F;
constexpr UINT ScanLeftShift = 0x2A;

TEST_F(CanvasPlatformTest, InputLatchesPerWindow)
{
    using Canvas::Platform::Key;

    Gem::TGemPtr<Canvas::Platform::XRawInput> pInputA, pInputB;
    Gem::TGemPtr<Canvas::Platform::XWindow> pWindowA = CreateTestWindow(&pInputA);
    Gem::TGemPtr<Canvas::Platform::XWindow> pWindowB = CreateTestWindow(&pInputB);
    ASSERT_TRUE(pWindowA && pWindowB);

    // A pumps first, dispatching both windows' messages, but latches only its own.
    PostKey(pWindowA, ScanW, true);
    PostKey(pWindowB, ScanS, true);
    pWindowA->PumpMessages();
    EXPECT_TRUE(pInputA->IsKeyPressed(Key::W));
    EXPECT_FALSE(pInputA->IsKeyDown(Key::S));
    EXPECT_FALSE(pInputB->IsKeyDown(Key::S));
    ASSERT_EQ(1u, InputMessages(pWindowA).size());
    EXPECT_EQ(Key::W, InputMessages(pWindowA)[0].Key);
    EXPECT_TRUE(InputMessages(pWindowB).empty());
    pWindowB->PumpMessages();
    EXPECT_TRUE(pInputB->IsKeyPressed(Key::S));
    EXPECT_FALSE(pInputB->IsKeyDown(Key::W));
    ASSERT_EQ(1u, InputMessages(pWindowB).size());
    EXPECT_EQ(Key::S, InputMessages(pWindowB)[0].Key);

    // B pumps first.
    PostKey(pWindowA, ScanW, false);
    PostKey(pWindowB, ScanS, false);
    pWindowB->PumpMessages();
    EXPECT_TRUE(pInputB->IsKeyReleased(Key::S));
    EXPECT_TRUE(pInputA->IsKeyDown(Key::W));
    pWindowA->PumpMessages();
    EXPECT_TRUE(pInputA->IsKeyReleased(Key::W));
    EXPECT_FALSE(pInputB->IsKeyReleased(Key::W));
    ASSERT_EQ(1u, InputMessages(pWindowA).size());
    EXPECT_EQ(Canvas::Platform::InputMessageType::KeyUp, InputMessages(pWindowA)[0].Type);
    ASSERT_EQ(1u, InputMessages(pWindowB).size());
    EXPECT_EQ(Canvas::Platform::InputMessageType::KeyUp, InputMessages(pWindowB)[0].Type);
}

TEST_F(CanvasPlatformTest, InputMessagesInOrder)
{
    using namespace Canvas::Platform;
    Gem::TGemPtr<XWindow> pWindow = CreateTestWindow();
    ASSERT_TRUE(pWindow);

    PostToWindow(pWindow, WM_MOUSEMOVE, 0, MAKELPARAM(10, 20));
    PostKey(pWindow, ScanLeftShift, true);
    PostKey(pWindow, ScanW, true);
    PostKey(pWindow, ScanW, true, true);
    PostKey(pWindow, ScanW, false);
    PostKey(pWindow, ScanLeftShift, false);
    PostToWindow(pWindow, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(10, 20));
    PostToWindow(pWindow, WM_LBUTTONUP, 0, MAKELPARAM(10, 20));
    PostToWindow(pWindow, WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), 0);
    PostToWindow(pWindow, WM_MOUSEHWHEEL, MAKEWPARAM(0, -WHEEL_DELTA), 0);

    // Nothing is latched until the window pumps.
    EXPECT_TRUE(InputMessages(pWindow).empty());
    EXPECT_TRUE(pWindow->PumpMessages());
    const std::vector<InputMessage> messages = InputMessages(pWindow);
    ASSERT_EQ(10u, messages.size());

    EXPECT_EQ(InputMessageType::PointerMove, messages[0].Type);
    EXPECT_EQ(10.0f, messages[0].X);
    EXPECT_EQ(20.0f, messages[0].Y);
    EXPECT_EQ(ModifierKeys::None, messages[0].Modifiers);

    // A modifier's own KeyDown has it held, and its KeyUp has it released.
    EXPECT_EQ(InputMessageType::KeyDown, messages[1].Type);
    EXPECT_EQ(Key::LeftShift, messages[1].Key);
    EXPECT_EQ(ModifierKeys::Shift, messages[1].Modifiers);
    EXPECT_EQ(InputMessageType::KeyDown, messages[2].Type);
    EXPECT_EQ(Key::W, messages[2].Key);
    EXPECT_FALSE(messages[2].Repeat);
    EXPECT_EQ(ModifierKeys::Shift, messages[2].Modifiers);
    EXPECT_EQ(InputMessageType::KeyDown, messages[3].Type);
    EXPECT_TRUE(messages[3].Repeat);
    EXPECT_EQ(InputMessageType::KeyUp, messages[4].Type);
    EXPECT_EQ(Key::W, messages[4].Key);
    EXPECT_EQ(ModifierKeys::Shift, messages[4].Modifiers);
    EXPECT_EQ(InputMessageType::KeyUp, messages[5].Type);
    EXPECT_EQ(Key::LeftShift, messages[5].Key);
    EXPECT_EQ(ModifierKeys::None, messages[5].Modifiers);

    EXPECT_EQ(InputMessageType::ButtonDown, messages[6].Type);
    EXPECT_EQ(MouseButton::Left, messages[6].Button);
    EXPECT_EQ(10.0f, messages[6].X);
    EXPECT_EQ(20.0f, messages[6].Y);
    EXPECT_EQ(InputMessageType::ButtonUp, messages[7].Type);
    EXPECT_EQ(MouseButton::Left, messages[7].Button);

    EXPECT_EQ(InputMessageType::Wheel, messages[8].Type);
    EXPECT_EQ(0.0f, messages[8].DeltaX);
    EXPECT_EQ(1.0f, messages[8].DeltaY);
    EXPECT_EQ(10.0f, messages[8].X);
    EXPECT_EQ(InputMessageType::Wheel, messages[9].Type);
    EXPECT_EQ(-1.0f, messages[9].DeltaX);
    EXPECT_EQ(0.0f, messages[9].DeltaY);

    for (size_t i = 1; i < messages.size(); ++i)
        EXPECT_LE(messages[i - 1].Time, messages[i].Time);

    // Reading consumes nothing; the next pump replaces the messages.
    EXPECT_EQ(10u, InputMessages(pWindow).size());
    EXPECT_TRUE(pWindow->PumpMessages());
    EXPECT_TRUE(InputMessages(pWindow).empty());
}

TEST_F(CanvasPlatformTest, InputMessagesWhileCaptured)
{
    using namespace Canvas::Platform;
    Gem::TGemPtr<XRawInput> pInput;
    Gem::TGemPtr<XWindow> pWindow = CreateTestWindow(&pInput);
    ASSERT_TRUE(pWindow);

    PostToWindow(pWindow, WM_MOUSEMOVE, 0, MAKELPARAM(10, 20));
    pWindow->PumpMessages();

    // Capture sends PointerLeave, records no motion, and buttons keep the position from before.
    pWindow->SetMouseCaptured(true);
    ASSERT_TRUE(pWindow->IsMouseCaptured());
    PostToWindow(pWindow, WM_MOUSEMOVE, 0, MAKELPARAM(30, 40));
    PostToWindow(pWindow, WM_RBUTTONDOWN, MK_RBUTTON, MAKELPARAM(30, 40));
    PostToWindow(pWindow, WM_RBUTTONUP, 0, MAKELPARAM(30, 40));
    pWindow->PumpMessages();
    pWindow->SetMouseCaptured(false);

    const std::vector<InputMessage> messages = InputMessages(pWindow);
    ASSERT_EQ(3u, messages.size());
    EXPECT_EQ(InputMessageType::PointerLeave, messages[0].Type);
    EXPECT_EQ(InputMessageType::ButtonDown, messages[1].Type);
    EXPECT_EQ(MouseButton::Right, messages[1].Button);
    EXPECT_EQ(10.0f, messages[1].X);
    EXPECT_EQ(20.0f, messages[1].Y);
    EXPECT_EQ(InputMessageType::ButtonUp, messages[2].Type);

    // Capturing again while captured sends nothing.
    pWindow->SetMouseCaptured(true);
    pWindow->SetMouseCaptured(true);
    pWindow->SetMouseCaptured(false);
    pWindow->PumpMessages();
    EXPECT_EQ(1u, InputMessages(pWindow).size());
}

TEST_F(CanvasPlatformTest, InputMessagesFocus)
{
    using namespace Canvas::Platform;
    Gem::TGemPtr<XWindow> pWindow = CreateTestWindow();
    ASSERT_TRUE(pWindow);

    // Losing focus releases the modifiers, whose KeyUp goes to another window.
    PostToWindow(pWindow, WM_SETFOCUS, 0, 0);
    PostKey(pWindow, ScanLeftShift, true);
    PostToWindow(pWindow, WM_KILLFOCUS, 0, 0);
    PostKey(pWindow, ScanW, true);
    pWindow->PumpMessages();

    const std::vector<InputMessage> messages = InputMessages(pWindow);
    ASSERT_EQ(4u, messages.size());
    EXPECT_EQ(InputMessageType::FocusGained, messages[0].Type);
    EXPECT_EQ(InputMessageType::KeyDown, messages[1].Type);
    EXPECT_EQ(InputMessageType::FocusLost, messages[2].Type);
    EXPECT_EQ(InputMessageType::KeyDown, messages[3].Type);
    EXPECT_EQ(ModifierKeys::None, messages[3].Modifiers);
}
