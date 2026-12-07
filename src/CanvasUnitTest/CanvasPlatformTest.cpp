//================================================================================================
// CanvasPlatformTest - Tests for CanvasPlatform's image loading
//================================================================================================

#include "pch.h"
#include "CanvasPlatform.h"
#include "ImageFiles.h"

#include <filesystem>
#include <fstream>

namespace
{
    // A 2x2 image: red, green on the top row; blue, white on the bottom row.
    const uint8_t c_Rgb[] =
    {
        255, 0, 0,     0, 255, 0,
        0, 0, 255,     255, 255, 255,
    };

    class CanvasPlatformTest : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            m_ComInitialized = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        }

        void TearDown() override
        {
            if (m_ComInitialized)
                CoUninitialize();
        }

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

        bool m_ComInitialized = false;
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
