//================================================================================================
// LightBinning.cpp - Z-bins and tile masks of a view's point and spot lights
//================================================================================================

#include "LightBinning.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <numeric>

namespace Canvas
{
namespace
{
//------------------------------------------------------------------------------------------------
// A binned light's sphere, in view space
struct ViewSphere
{
    float X;
    float Y;
    float Z;
    float Radius;
};

constexpr uint32_t kNoLight = UINT32_MAX;

//------------------------------------------------------------------------------------------------
// The range of slopes c / z of the lines through the eye that touch a sphere, in the plane of one
// screen axis: c is the sphere center's coordinate on that axis.  The sphere lies wholly in front
// of the eye (z > radius).  A large sphere just past the eye makes z * z - radius * radius and
// c * z - radius * t small differences of large values, so they are taken in double precision,
// as products where they can be.
void TangentSlopes(float c, float z, float radius, float &slopeMin, float &slopeMax)
{
    const double cd = c;
    const double zd = z;
    const double rd = radius;
    const double denom = (zd - rd) * (zd + rd);
    const double t = std::sqrt(cd * cd + denom);
    slopeMin = static_cast<float>((cd * zd - rd * t) / denom);
    slopeMax = static_cast<float>((cd * zd + rd * t) / denom);
}

//------------------------------------------------------------------------------------------------
// The tile holding pixel coordinate p, clamped to tileCount tiles
uint32_t TileOf(float p, uint32_t tileCount)
{
    const float tile = std::floor(p / static_cast<float>(LIGHT_TILE_SIZE_PIXELS));
    return static_cast<uint32_t>(std::clamp(tile, 0.0f, static_cast<float>(tileCount - 1)));
}
}

//------------------------------------------------------------------------------------------------
void BinLights(
    std::span<HlslTypes::HlslLight> lights,
    const Math::FloatMatrix4x4 &view,
    const Math::FloatMatrix4x4 &projection,
    uint32_t viewWidth,
    uint32_t viewHeight,
    LightBins &bins)
{
    using Math::FloatVector4;

    // A reverse-Z perspective projection maps view depth z to d = A + B / z, with d = 1 at the
    // near clip and d = 0 at the far clip
    assert(projection[2][3] == 1.0f && projection[3][3] == 0.0f);
    const float depthA = projection[2][2];
    const float depthB = projection[3][2];
    const float nearClip = depthB / (1.0f - depthA);
    const float farClip = -depthB / depthA;

    const uint32_t lightCount = static_cast<uint32_t>(lights.size());
    bins.TileCountX = (viewWidth + LIGHT_TILE_SIZE_PIXELS - 1) / LIGHT_TILE_SIZE_PIXELS;
    bins.TileCountY = (viewHeight + LIGHT_TILE_SIZE_PIXELS - 1) / LIGHT_TILE_SIZE_PIXELS;
    bins.TileWordCount = (lightCount + 31) / 32;
    bins.ZBinScale = static_cast<float>(LIGHT_ZBIN_COUNT) / std::log2(farClip / nearClip);
    bins.ZBinBias = -std::log2(nearClip) * bins.ZBinScale;
    bins.ZBins.assign(LIGHT_ZBIN_COUNT, LightZBin{ kNoLight, 0 });
    bins.TileMasks.assign(static_cast<size_t>(bins.TileCountX) * bins.TileCountY * bins.TileWordCount, 0u);

    if (lightCount == 0 || bins.TileCountX == 0 || bins.TileCountY == 0)
        return;

    // Sort the lights by the view depth of their centers
    std::vector<ViewSphere> spheres(lightCount);
    for (uint32_t i = 0; i < lightCount; ++i)
    {
        const HlslTypes::HlslLight &light = lights[i];
        const FloatVector4 center = FloatVector4(
            light.DirectionOrPosition.x, light.DirectionOrPosition.y, light.DirectionOrPosition.z, 1.0f) * view;
        spheres[i] = { center.X, center.Y, center.Z, light.AttenuationAndRange.w };
    }

    std::vector<uint32_t> order(lightCount);
    std::iota(order.begin(), order.end(), 0u);
    std::stable_sort(order.begin(), order.end(),
        [&spheres](uint32_t a, uint32_t b) { return spheres[a].Z < spheres[b].Z; });

    std::vector<HlslTypes::HlslLight> sortedLights(lightCount);
    std::vector<ViewSphere> sortedSpheres(lightCount);
    for (uint32_t i = 0; i < lightCount; ++i)
    {
        sortedLights[i] = lights[order[i]];
        sortedSpheres[i] = spheres[order[i]];
    }
    std::copy(sortedLights.begin(), sortedLights.end(), lights.begin());

    auto zBinOf = [&bins](float depth) -> uint32_t
    {
        const float bin = std::floor(std::log2(depth) * bins.ZBinScale + bins.ZBinBias);
        return static_cast<uint32_t>(std::clamp(bin, 0.0f, static_cast<float>(LIGHT_ZBIN_COUNT - 1)));
    };

    const float width = static_cast<float>(viewWidth);
    const float height = static_cast<float>(viewHeight);

    for (uint32_t i = 0; i < lightCount; ++i)
    {
        const ViewSphere &sphere = sortedSpheres[i];
        if (sphere.Radius <= 0.0f)
            continue;

        const float zMin = sphere.Z - sphere.Radius;
        const float zMax = sphere.Z + sphere.Radius;
        if (zMax < nearClip || zMin > farClip)
            continue;

        // The tiles of the screen rectangle around the sphere's projection, or every tile when
        // the sphere reaches the near clip
        uint32_t tileXMin = 0;
        uint32_t tileXMax = bins.TileCountX - 1;
        uint32_t tileYMin = 0;
        uint32_t tileYMax = bins.TileCountY - 1;
        if (zMin > nearClip)
        {
            float slopeXMin, slopeXMax, slopeYMin, slopeYMax;
            TangentSlopes(sphere.X, sphere.Z, sphere.Radius, slopeXMin, slopeXMax);
            TangentSlopes(sphere.Y, sphere.Z, sphere.Radius, slopeYMin, slopeYMax);
            const float ndcXMin = slopeXMin * projection[0][0] + projection[2][0];
            const float ndcXMax = slopeXMax * projection[0][0] + projection[2][0];
            const float ndcYMin = slopeYMin * projection[1][1] + projection[2][1];
            const float ndcYMax = slopeYMax * projection[1][1] + projection[2][1];
            if (ndcXMax < -1.0f || ndcXMin > 1.0f || ndcYMax < -1.0f || ndcYMin > 1.0f)
                continue;

            // Pixel y runs down from the top of the view
            tileXMin = TileOf((ndcXMin * 0.5f + 0.5f) * width, bins.TileCountX);
            tileXMax = TileOf((ndcXMax * 0.5f + 0.5f) * width, bins.TileCountX);
            tileYMin = TileOf((0.5f - ndcYMax * 0.5f) * height, bins.TileCountY);
            tileYMax = TileOf((0.5f - ndcYMin * 0.5f) * height, bins.TileCountY);
        }

        const uint32_t word = i / 32;
        const uint32_t bit = 1u << (i % 32);
        for (uint32_t ty = tileYMin; ty <= tileYMax; ++ty)
        {
            for (uint32_t tx = tileXMin; tx <= tileXMax; ++tx)
            {
                const size_t tile = static_cast<size_t>(ty) * bins.TileCountX + tx;
                bins.TileMasks[tile * bins.TileWordCount + word] |= bit;
            }
        }

        // The lights are visited in binned order, so a z-bin's first light is the first to reach
        // it, and its last light the last
        const uint32_t binMin = zBinOf((std::max)(zMin, nearClip));
        const uint32_t binMax = zBinOf((std::min)(zMax, farClip));
        for (uint32_t b = binMin; b <= binMax; ++b)
        {
            LightZBin &zBin = bins.ZBins[b];
            if (zBin.First == kNoLight)
                zBin.First = i;
            zBin.Last = i;
        }
    }
}
}
