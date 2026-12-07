//================================================================================================
// ImageFiles - the bytes of small image files for tests of image handling
//
// Png, Jpeg, and Tiff hold the signature and header of their encoding, giving a width and
// height, and no pixel data a decoder could read: cpkg reads only headers and stores the bytes
// unchanged. Bmp and Dds hold pixels, for tests that decode.
//================================================================================================

#pragma once

#include <cstdint>
#include <string>

namespace ImageFiles
{
    inline void AppendBigEndian(std::string *pBytes, uint32_t value, int size)
    {
        for (int shift = (size - 1) * 8; shift >= 0; shift -= 8)
            *pBytes += char((value >> shift) & 0xff);
    }

    inline void AppendLittleEndian(std::string *pBytes, uint32_t value, int size)
    {
        for (int shift = 0; shift < size * 8; shift += 8)
            *pBytes += char((value >> shift) & 0xff);
    }

    // A PNG file: its signature, an IHDR chunk, and an IEND chunk. tag varies the bytes of files
    // of one size.
    inline std::string Png(uint32_t width, uint32_t height, char tag = 0)
    {
        std::string bytes("\x89PNG\r\n\x1a\n", 8);
        AppendBigEndian(&bytes, 13, 4);
        bytes += "IHDR";
        AppendBigEndian(&bytes, width, 4);
        AppendBigEndian(&bytes, height, 4);
        bytes += std::string("\x08\x02\x00\x00\x00", 5);   // 8-bit RGB
        bytes += std::string("\x00\x00\x00", 3) + tag;     // CRC, unchecked
        AppendBigEndian(&bytes, 0, 4);
        bytes += "IEND";
        AppendBigEndian(&bytes, 0, 4);
        return bytes;
    }

    // A JPEG file: SOI, an APP0 segment and fill bytes before the SOF0 frame, and EOI.
    inline std::string Jpeg(uint32_t width, uint32_t height)
    {
        std::string bytes("\xff\xd8", 2);
        bytes += std::string("\xff\xe0", 2);
        AppendBigEndian(&bytes, 16, 2);
        bytes += std::string("JFIF\0\x01\x01\0\0\x01\0\x01\0\0", 14);
        bytes += std::string("\xff\xff\xc0", 3);
        AppendBigEndian(&bytes, 17, 2);
        bytes += char(8);
        AppendBigEndian(&bytes, height, 2);
        AppendBigEndian(&bytes, width, 2);
        bytes += char(3);
        bytes += std::string("\x01\x22\x00\x02\x11\x01\x03\x11\x01", 9);
        bytes += std::string("\xff\xd9", 2);
        return bytes;
    }

    // A TIFF file in either byte order: its header and one image file directory holding
    // ImageWidth as a LONG and ImageLength as a SHORT.
    inline std::string Tiff(uint32_t width, uint32_t height, bool bigEndian)
    {
        auto append = [bigEndian](std::string *pBytes, uint32_t value, int size)
        {
            if (bigEndian)
                AppendBigEndian(pBytes, value, size);
            else
                AppendLittleEndian(pBytes, value, size);
        };
        std::string bytes = bigEndian ? std::string("MM\x00\x2a", 4) : std::string("II\x2a\x00", 4);
        append(&bytes, 8, 4);
        append(&bytes, 2, 2);
        append(&bytes, 256, 2);
        append(&bytes, 4, 2);
        append(&bytes, 1, 4);
        append(&bytes, width, 4);
        append(&bytes, 257, 2);
        append(&bytes, 3, 2);
        append(&bytes, 1, 4);
        append(&bytes, height, 2);
        append(&bytes, 0, 2);
        append(&bytes, 0, 4);
        return bytes;
    }

    // A decodable 24-bit uncompressed BMP file. pRgb holds width * height RGB triples, top row
    // first.
    inline std::string Bmp(uint32_t width, uint32_t height, const uint8_t *pRgb)
    {
        const uint32_t rowBytes = (width * 3 + 3) & ~3u;
        const uint32_t pixelBytes = rowBytes * height;
        std::string bytes("BM", 2);
        AppendLittleEndian(&bytes, 54 + pixelBytes, 4);    // File size
        AppendLittleEndian(&bytes, 0, 4);                   // Reserved
        AppendLittleEndian(&bytes, 54, 4);                  // Pixel data offset
        AppendLittleEndian(&bytes, 40, 4);                  // BITMAPINFOHEADER size
        AppendLittleEndian(&bytes, width, 4);
        AppendLittleEndian(&bytes, height, 4);              // Positive: bottom row first
        AppendLittleEndian(&bytes, 1, 2);                   // Planes
        AppendLittleEndian(&bytes, 24, 2);                  // Bits per pixel
        AppendLittleEndian(&bytes, 0, 4);                   // BI_RGB
        AppendLittleEndian(&bytes, pixelBytes, 4);
        AppendLittleEndian(&bytes, 2835, 4);                // 72 DPI
        AppendLittleEndian(&bytes, 2835, 4);
        AppendLittleEndian(&bytes, 0, 4);                   // Palette colors
        AppendLittleEndian(&bytes, 0, 4);
        for (uint32_t y = height; y-- > 0;)
        {
            const uint8_t *pRow = pRgb + size_t(y) * width * 3;
            for (uint32_t x = 0; x < width; ++x)
            {
                bytes += char(pRow[x * 3 + 2]);
                bytes += char(pRow[x * 3 + 1]);
                bytes += char(pRow[x * 3 + 0]);
            }
            bytes.append(rowBytes - width * 3, char(0));
        }
        return bytes;
    }

    // A DDS file of one 2D image in block-compressed fourCC, such as "DXT1", whose blocks are
    // payload.
    inline std::string Dds(uint32_t width, uint32_t height, const char *pFourCC, const std::string &payload)
    {
        std::string bytes("DDS ", 4);
        AppendLittleEndian(&bytes, 124, 4);                 // dwSize
        AppendLittleEndian(&bytes, 0x81007, 4);             // CAPS, HEIGHT, WIDTH, PIXELFORMAT, LINEARSIZE
        AppendLittleEndian(&bytes, height, 4);
        AppendLittleEndian(&bytes, width, 4);
        AppendLittleEndian(&bytes, uint32_t(payload.size()), 4);
        AppendLittleEndian(&bytes, 0, 4);                   // dwDepth
        AppendLittleEndian(&bytes, 0, 4);                   // dwMipMapCount
        bytes.append(11 * 4, char(0));                      // dwReserved1
        AppendLittleEndian(&bytes, 32, 4);                  // ddspf.dwSize
        AppendLittleEndian(&bytes, 0x4, 4);                 // DDPF_FOURCC
        bytes.append(pFourCC, 4);
        bytes.append(5 * 4, char(0));                       // Bit count and masks
        AppendLittleEndian(&bytes, 0x1000, 4);              // DDSCAPS_TEXTURE
        bytes.append(4 * 4, char(0));                       // dwCaps2-4, dwReserved2
        return bytes + payload;
    }
}
