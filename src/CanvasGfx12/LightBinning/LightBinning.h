//================================================================================================
// LightBinning.h - Z-bins and tile masks of a view's point and spot lights
//
// The composition shader lights a pixel with the binned lights that both its tile mask and its
// z-bin select.  A tile mask has one bit per binned light, set when the light's sphere covers part
// of the tile on screen.  The binned lights are sorted by view depth, so a z-bin holds the first
// and last binned index of the lights that reach its depths.  The CanvasGfx12 README describes
// the design under Light Binning.
//================================================================================================

#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "CanvasMath.hpp"
#include "HlslTypes.h"

namespace Canvas
{
//------------------------------------------------------------------------------------------------
// A z-bin's candidate lights: the binned lights from First to Last.  A z-bin that no light reaches
// has First above Last.  Matches the shader's uint2.
struct LightZBin
{
    uint32_t First;
    uint32_t Last;
};
static_assert(sizeof(LightZBin) == 8, "LightZBin must match the shader's uint2");

//------------------------------------------------------------------------------------------------
// The z-bins and tile masks of a view's binned lights, and the values that describe them.
// BinLights refills it, keeping the capacity of its vectors.
struct LightBins
{
    uint32_t TileCountX = 0;
    uint32_t TileCountY = 0;

    // The 32-bit mask words of each tile, enough for one bit per binned light
    uint32_t TileWordCount = 0;

    // The z-bin of view depth z is floor(log2(z) * ZBinScale + ZBinBias), clamped to the z-bins
    float ZBinScale = 0.0f;
    float ZBinBias = 0.0f;

    // LIGHT_ZBIN_COUNT z-bins, nearest first
    std::vector<LightZBin> ZBins;

    // Each tile's TileWordCount words, tiles in row order from the top left.  Bit b % 32 of word
    // b / 32 is binned light b.
    std::vector<uint32_t> TileMasks;
};

//------------------------------------------------------------------------------------------------
// Sorts the binned lights, the point and spot lights of a light table, by the view depth of their
// centers, and bins them into the z-bins and tile masks of a view viewWidth x viewHeight pixels
// in size.  A light's sphere is centered at DirectionOrPosition.xyz with radius
// AttenuationAndRange.w; a light with no radius reaches nothing.
//
// projection is a reverse-Z perspective projection, such as Math::PerspectiveReverseZ makes.
void BinLights(
    std::span<HlslTypes::HlslLight> lights,
    const Math::FloatMatrix4x4 &view,
    const Math::FloatMatrix4x4 &projection,
    uint32_t viewWidth,
    uint32_t viewHeight,
    LightBins &bins);
}
