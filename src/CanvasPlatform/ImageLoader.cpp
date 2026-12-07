#include "pch.h"
#include "ImageDecoder.h"
#include "CanvasCore.h"

namespace Canvas::Platform {

namespace {

//------------------------------------------------------------------------------------------------
// CImage - XImage implementation. Holds the decoded pixels in a std::vector that never
// escapes this library; callers only ever see the XImage interface.
//------------------------------------------------------------------------------------------------
class CImage : public XImage
{
public:
    CImage() = default;

    void Initialize() {}
    void Uninitialize() {}

    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XImage)
    END_GEM_INTERFACE_MAP()

    GEMMETHOD_(uint32_t, GetWidth)() final { return m_Width; }
    GEMMETHOD_(uint32_t, GetHeight)() final { return m_Height; }
    GEMMETHOD_(Canvas::GfxFormat, GetFormat)() final { return m_Format; }
    GEMMETHOD_(uint32_t, GetBytesPerPixel)() final { return m_BytesPerPixel; }

    GEMMETHOD_(const uint8_t*, GetPixels)() final
    {
        return m_Pixels.empty() ? nullptr : m_Pixels.data();
    }

    GEMMETHOD_(size_t, GetPixelByteCount)() final { return m_Pixels.size(); }

    GEMMETHOD_(bool, IsEmpty)() final
    {
        return m_Pixels.empty() || m_Width == 0 || m_Height == 0;
    }

    // Internal - takes ownership of a freshly decoded frame. Called once by the loader.
    void SetPixels(Canvas::GfxFormat format, uint32_t bytesPerPixel, DecodedPixels&& pixels)
    {
        m_Width         = pixels.Width;
        m_Height        = pixels.Height;
        m_Format        = format;
        m_BytesPerPixel = bytesPerPixel;
        m_Pixels        = std::move(pixels.Bytes);
    }

private:
    uint32_t              m_Width         = 0;
    uint32_t              m_Height        = 0;
    Canvas::GfxFormat     m_Format        = Canvas::GfxFormat::Unknown;
    uint32_t              m_BytesPerPixel = 0;
    std::vector<uint8_t>  m_Pixels;
};

// The size of a pixel of each format LoadImageData decodes to, or 0 for any other format. Each
// platform's decoder maps the same formats.
uint32_t BytesPerPixel(Canvas::GfxFormat format)
{
    switch (format)
    {
    case Canvas::GfxFormat::R8G8B8A8_UNorm:     return 4;
    case Canvas::GfxFormat::R16G16B16A16_Float: return 8;
    case Canvas::GfxFormat::R8_UNorm:           return 1;
    case Canvas::GfxFormat::R16_UNorm:          return 2;
    default:                                    return 0;
    }
}

Gem::Result Load(
    const ImageSource& source, Canvas::GfxFormat format, XImage** ppImage, Canvas::XLogger* pLogger)
{
    const uint32_t bytesPerPixel = BytesPerPixel(format);
    if (bytesPerPixel == 0)
    {
        LogError(pLogger, "LoadImageData: unsupported GfxFormat %d", static_cast<int>(format));
        return Gem::Result::InvalidArg;
    }

    DecodedPixels pixels;
    Gem::Result result = DecodeImage(source, format, bytesPerPixel, pixels, pLogger);
    if (Gem::Failed(result))
        return result;

    Gem::TGemPtr<CImage> pImage;
    result = Gem::TGenericImpl<CImage>::Create(&pImage);
    if (Gem::Failed(result))
    {
        LogError(pLogger, "LoadImageData: failed to allocate image object");
        return result;
    }
    pImage->SetPixels(format, bytesPerPixel, std::move(pixels));

    if (source.Path)
        LogInfo(pLogger, "LoadImageData: loaded %ux%u from '%s'",
            pImage->GetWidth(), pImage->GetHeight(), source.Path);
    else
        LogInfo(pLogger, "LoadImageData: loaded %ux%u from memory (%zu bytes)",
            pImage->GetWidth(), pImage->GetHeight(), source.ByteCount);

    *ppImage = pImage.Detach();
    return Gem::Result::Success;
}

} // anonymous namespace

Gem::Result LoadImageData(
    const char* path, Canvas::GfxFormat format, XImage** ppImage, Canvas::XLogger* pLogger)
{
    if (!ppImage)
        return Gem::Result::BadPointer;
    *ppImage = nullptr;

    if (!path || !*path)
    {
        LogError(pLogger, "LoadImageData: null/empty path");
        return Gem::Result::InvalidArg;
    }

    ImageSource source;
    source.Path = path;
    return Load(source, format, ppImage, pLogger);
}

Gem::Result LoadImageData(
    const uint8_t* data, size_t byteCount, Canvas::GfxFormat format,
    XImage** ppImage, Canvas::XLogger* pLogger)
{
    if (!ppImage)
        return Gem::Result::BadPointer;
    *ppImage = nullptr;

    if (!data || byteCount == 0)
    {
        LogError(pLogger, "LoadImageData: null/empty data buffer");
        return Gem::Result::InvalidArg;
    }

    ImageSource source;
    source.pData = data;
    source.ByteCount = byteCount;
    return Load(source, format, ppImage, pLogger);
}

} // namespace Canvas::Platform
