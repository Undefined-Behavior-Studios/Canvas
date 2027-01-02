// TextureBuilder.h
//
// Creates sealed 2D textures for the samples from RGBA8 pixels made on the CPU, with a full mip
// chain box-filtered from them.

#pragma once

#include <vector>

#include <Gem.hpp>
#include "CanvasGfx.h"

namespace Samples
{

//------------------------------------------------------------------------------------------------
// The mip below a square RGBA8 image size texels on a side: each texel the average of four
inline std::vector<uint8_t> DownsampleRGBA8(const std::vector<uint8_t> &pixels, uint32_t size)
{
    const uint32_t half = size / 2;
    std::vector<uint8_t> mip(size_t(half) * half * 4);
    for (uint32_t y = 0; y < half; ++y)
    {
        for (uint32_t x = 0; x < half; ++x)
        {
            for (uint32_t c = 0; c < 4; ++c)
            {
                const auto at = [&](uint32_t sx, uint32_t sy) { return uint32_t(pixels[(size_t(sy) * size + sx) * 4 + c]); };
                const uint32_t sum = at(2 * x, 2 * y) + at(2 * x + 1, 2 * y) + at(2 * x, 2 * y + 1) + at(2 * x + 1, 2 * y + 1);
                mip[(size_t(y) * half + x) * 4 + c] = uint8_t((sum + 2) / 4);
            }
        }
    }
    return mip;
}

//------------------------------------------------------------------------------------------------
// Creates an R8G8B8A8_UNorm texture named name from a square image size texels on a side, size
// a power of two, uploads it and the mips below it, and seals it.
inline Gem::TGemPtr<Canvas::XGfxTexture> CreateSealedTexture2D(
    Canvas::XGfxDevice *pDevice, const char *name, uint32_t size, std::vector<uint8_t> pixels)
{
    uint32_t mipCount = 1;
    while ((size >> mipCount) != 0)
        ++mipCount;

    Gem::TGemPtr<Canvas::XGfxTexture> pTexture;
    Gem::ThrowGemError(pDevice->CreateTexture(Canvas::GfxTextureDesc::TextureDesc2D(
        Canvas::GfxFormat::R8G8B8A8_UNorm, size, size, Canvas::GfxTextureFlags::ShaderResource, mipCount), name, &pTexture));

    // A 2D texture's subresource index is its mip level
    for (uint32_t mip = 0; mip < mipCount; ++mip)
    {
        const uint32_t mipSize = size >> mip;
        Gem::ThrowGemError(pDevice->UploadTextureRegion(pTexture, mip, 0, 0, mipSize, mipSize, pixels.data(), mipSize * 4));
        if (mipSize > 1)
            pixels = DownsampleRGBA8(pixels, mipSize);
    }
    Gem::ThrowGemError(pTexture->Seal());
    return pTexture;
}

} // namespace Samples
