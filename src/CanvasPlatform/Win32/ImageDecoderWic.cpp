//================================================================================================
// ImageDecoderWic - DecodeImage on Windows, with the Windows Imaging Component
//================================================================================================

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <wincodec.h>
#include <atlbase.h>

#include "ImageDecoder.h"
#include "CanvasCore.h"
#include <string>

namespace Canvas::Platform {

namespace {

//------------------------------------------------------------------------------------------------
// Initializes COM on the calling thread for one decode, and uninitializes it only when this
// scope's initialization succeeded. A thread already in a single-threaded apartment keeps it:
// WIC works in either apartment.
class CComScope
{
public:
    CComScope()
    {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        m_Uninitialize = SUCCEEDED(hr);
        m_Result = hr == RPC_E_CHANGED_MODE ? S_OK : hr;
    }

    ~CComScope()
    {
        if (m_Uninitialize)
            CoUninitialize();
    }

    CComScope(const CComScope&) = delete;
    CComScope& operator=(const CComScope&) = delete;

    HRESULT Result() const { return m_Result; }

private:
    bool    m_Uninitialize = false;
    HRESULT m_Result = S_OK;
};

Gem::Result Failure(HRESULT hr)
{
    return hr == E_OUTOFMEMORY ? Gem::Result::OutOfMemory : Gem::Result::Fail;
}

Gem::Result LogFailure(Canvas::XLogger* pLogger, const char* pWhat, HRESULT hr)
{
    LogError(pLogger, "LoadImageData: %s failed hr=0x%08X", pWhat, static_cast<unsigned>(hr));
    return Failure(hr);
}

const WICPixelFormatGUID* WicPixelFormat(Canvas::GfxFormat format)
{
    switch (format)
    {
    case Canvas::GfxFormat::R8G8B8A8_UNorm:     return &GUID_WICPixelFormat32bppRGBA;
    case Canvas::GfxFormat::R16G16B16A16_Float: return &GUID_WICPixelFormat64bppRGBAHalf;
    case Canvas::GfxFormat::R8_UNorm:           return &GUID_WICPixelFormat8bppGray;
    case Canvas::GfxFormat::R16_UNorm:          return &GUID_WICPixelFormat16bppGray;
    default:                                    return nullptr;
    }
}

// Converts a UTF-8 path for the -W functions. Returns false if it isn't valid UTF-8.
bool ToWide(const char* pUtf8, std::wstring& wide)
{
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, pUtf8, -1, nullptr, 0);
    if (length <= 0)
        return false;

    // length counts the terminator, which the conversion writes and the string drops.
    wide.assign(static_cast<size_t>(length), wchar_t());
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, pUtf8, -1, wide.data(), length) != length)
        return false;
    wide.pop_back();
    return true;
}

Gem::Result CreateDecoder(
    IWICImagingFactory* pFactory, const ImageSource& source, CComPtr<IWICStream>& pStream,
    CComPtr<IWICBitmapDecoder>& pDecoder, Canvas::XLogger* pLogger)
{
    if (source.Path)
    {
        std::wstring widePath;
        if (!ToWide(source.Path, widePath))
        {
            LogError(pLogger, "LoadImageData: path is not valid UTF-8");
            return Gem::Result::InvalidArg;
        }

        const HRESULT hr = pFactory->CreateDecoderFromFilename(
            widePath.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &pDecoder);
        if (FAILED(hr))
        {
            LogError(pLogger, "LoadImageData: failed to open '%s' hr=0x%08X",
                source.Path, static_cast<unsigned>(hr));
            return Failure(hr);
        }
        return Gem::Result::Success;
    }

    if (source.ByteCount > MAXDWORD)
    {
        LogError(pLogger, "LoadImageData: %zu bytes is too large to decode", source.ByteCount);
        return Gem::Result::InvalidArg;
    }

    // The stream reads the caller's buffer in place; it outlives the decode.
    HRESULT hr = pFactory->CreateStream(&pStream);
    if (FAILED(hr))
        return LogFailure(pLogger, "CreateStream", hr);

    hr = pStream->InitializeFromMemory(
        const_cast<BYTE*>(source.pData), static_cast<DWORD>(source.ByteCount));
    if (FAILED(hr))
        return LogFailure(pLogger, "InitializeFromMemory", hr);

    hr = pFactory->CreateDecoderFromStream(
        pStream, nullptr, WICDecodeMetadataCacheOnDemand, &pDecoder);
    if (FAILED(hr))
        return LogFailure(pLogger, "CreateDecoderFromStream", hr);
    return Gem::Result::Success;
}

} // anonymous namespace

//------------------------------------------------------------------------------------------------
Gem::Result DecodeImage(
    const ImageSource& source,
    Canvas::GfxFormat  format,
    uint32_t           bytesPerPixel,
    DecodedPixels&     pixels,
    Canvas::XLogger*   pLogger)
{
    const WICPixelFormatGUID* pWicFormat = WicPixelFormat(format);
    if (!pWicFormat)
    {
        LogError(pLogger, "LoadImageData: unsupported GfxFormat %d", static_cast<int>(format));
        return Gem::Result::InvalidArg;
    }

    // Declared first, so the COM objects below are released before COM is uninitialized.
    CComScope com;
    if (FAILED(com.Result()))
        return LogFailure(pLogger, "CoInitializeEx", com.Result());

    CComPtr<IWICImagingFactory> pFactory;
    HRESULT hr = CoCreateInstance(
        CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pFactory));
    if (FAILED(hr))
        return LogFailure(pLogger, "WIC factory creation", hr);

    CComPtr<IWICStream> pStream;
    CComPtr<IWICBitmapDecoder> pDecoder;
    Gem::Result result = CreateDecoder(pFactory, source, pStream, pDecoder, pLogger);
    if (Gem::Failed(result))
        return result;

    CComPtr<IWICBitmapFrameDecode> pFrame;
    hr = pDecoder->GetFrame(0, &pFrame);
    if (FAILED(hr))
        return LogFailure(pLogger, "GetFrame", hr);

    UINT width = 0, height = 0;
    hr = pFrame->GetSize(&width, &height);
    if (FAILED(hr) || width == 0 || height == 0)
    {
        LogError(pLogger, "LoadImageData: invalid size %ux%u", width, height);
        return Gem::Result::Fail;
    }

    CComPtr<IWICFormatConverter> pConverter;
    hr = pFactory->CreateFormatConverter(&pConverter);
    if (FAILED(hr))
        return LogFailure(pLogger, "CreateFormatConverter", hr);

    hr = pConverter->Initialize(
        pFrame, *pWicFormat, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
    if (FAILED(hr))
        return LogFailure(pLogger, "format converter initialization", hr);

    // WIC takes the row pitch and the buffer size as UINTs. Checking the pitch first keeps the
    // product below 2^64.
    const uint64_t rowPitch = uint64_t(width) * bytesPerPixel;
    const uint64_t byteCount = rowPitch * height;
    if (rowPitch > MAXUINT || byteCount > MAXUINT)
    {
        LogError(pLogger, "LoadImageData: %ux%u is too large to decode", width, height);
        return Gem::Result::Fail;
    }

    try
    {
        pixels.Bytes.resize(static_cast<size_t>(byteCount));
    }
    catch (const std::bad_alloc&)
    {
        LogError(pLogger, "LoadImageData: out of memory for %ux%u (%llu bytes)",
            width, height, static_cast<unsigned long long>(byteCount));
        return Gem::Result::OutOfMemory;
    }

    hr = pConverter->CopyPixels(nullptr, static_cast<UINT>(rowPitch),
        static_cast<UINT>(byteCount), pixels.Bytes.data());
    if (FAILED(hr))
        return LogFailure(pLogger, "CopyPixels", hr);

    pixels.Width = width;
    pixels.Height = height;
    return Gem::Result::Success;
}

} // namespace Canvas::Platform
