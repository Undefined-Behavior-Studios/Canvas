//================================================================================================
// ImageDecoder - the image decoder each platform implements for LoadImageData
//================================================================================================

#pragma once

#include "CanvasPlatform.h"
#include <cstddef>
#include <cstdint>
#include <vector>

namespace Canvas { struct XLogger; }

namespace Canvas::Platform {

// An encoded image: a file, or a buffer of the file's bytes.
struct ImageSource
{
    const char*    Path      = nullptr;     // UTF-8; null for a buffer
    const uint8_t* pData     = nullptr;
    size_t         ByteCount = 0;
};

// The pixels of a decoded image, row-major and tightly packed.
struct DecodedPixels
{
    uint32_t             Width  = 0;
    uint32_t             Height = 0;
    std::vector<uint8_t> Bytes;
};

// Decodes the first frame of source into pixels of format, which LoadImageData has checked is
// a format it supports, with bytesPerPixel bytes each. Logs each failure through pLogger.
// Callable from any thread. Each platform's source file defines it.
Gem::Result DecodeImage(
    const ImageSource& source,
    Canvas::GfxFormat  format,
    uint32_t           bytesPerPixel,
    DecodedPixels&     pixels,
    Canvas::XLogger*   pLogger);

} // namespace Canvas::Platform
