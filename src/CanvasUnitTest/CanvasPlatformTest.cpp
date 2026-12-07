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

// Posts a key message, as the keyboard would send it, for the window's next pump to dispatch.
static void PostKey(Canvas::Platform::XWindow* pWindow, UINT scanCode, bool pressed)
{
    const HWND hWnd = static_cast<HWND>(pWindow->GetNativeWindow().Win32.hWnd);
    const LPARAM lParam = LPARAM(1) | (LPARAM(scanCode) << 16) | (pressed ? 0 : (LPARAM(3) << 30));
    ASSERT_TRUE(PostMessageW(hWnd, pressed ? WM_KEYDOWN : WM_KEYUP, 0, lParam));
}

TEST_F(CanvasPlatformTest, RawInputLatchesPerWindow)
{
    using Canvas::Platform::Key;
    constexpr UINT ScanW = 0x11;
    constexpr UINT ScanS = 0x1F;

    Canvas::Platform::WindowDesc desc;
    desc.Title = "CanvasPlatformTest";
    desc.Width = 320;
    desc.Height = 200;
    Gem::TGemPtr<Canvas::Platform::XWindow> pWindowA, pWindowB;
    Gem::TGemPtr<Canvas::Platform::XRawInput> pInputA, pInputB;
    ASSERT_EQ(Gem::Result::Success, Canvas::Platform::CreatePlatformWindow(desc, &pWindowA, &pInputA));
    ASSERT_EQ(Gem::Result::Success, Canvas::Platform::CreatePlatformWindow(desc, &pWindowB, &pInputB));
    pWindowA->PumpMessages();
    pWindowB->PumpMessages();

    // A pumps first, dispatching both windows' messages, but latches only its own.
    PostKey(pWindowA, ScanW, true);
    PostKey(pWindowB, ScanS, true);
    pWindowA->PumpMessages();
    EXPECT_TRUE(pInputA->IsKeyPressed(Key::W));
    EXPECT_FALSE(pInputA->IsKeyDown(Key::S));
    EXPECT_FALSE(pInputB->IsKeyDown(Key::S));
    pWindowB->PumpMessages();
    EXPECT_TRUE(pInputB->IsKeyPressed(Key::S));
    EXPECT_FALSE(pInputB->IsKeyDown(Key::W));

    // B pumps first.
    PostKey(pWindowA, ScanW, false);
    PostKey(pWindowB, ScanS, false);
    pWindowB->PumpMessages();
    EXPECT_TRUE(pInputB->IsKeyReleased(Key::S));
    EXPECT_TRUE(pInputA->IsKeyDown(Key::W));
    pWindowA->PumpMessages();
    EXPECT_TRUE(pInputA->IsKeyReleased(Key::W));
    EXPECT_FALSE(pInputB->IsKeyReleased(Key::W));
}
