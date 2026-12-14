#include "pch.h"
#include "LightBinning.h"

namespace CanvasUnitTest
{
namespace
{
//------------------------------------------------------------------------------------------------
// Bins lights in a camera at the world origin looking down +Z (an identity view matrix), with a
// 90 degree vertical field of view and clip distances 0.1 and 1000.  The default view is
// 256 x 256 pixels, 8 x 8 tiles.
class LightBinningTest : public ::testing::Test
{
protected:
    static constexpr float kNear = 0.1f;
    static constexpr float kFar = 1000.0f;

    // A point light centered at view-space (x, y, z) that reaches radius
    static HlslTypes::HlslLight PointLight(float x, float y, float z, float radius)
    {
        HlslTypes::HlslLight light = {};
        light.Type = LIGHT_POINT;
        light.DirectionOrPosition = { x, y, z, 1.0f };
        light.AttenuationAndRange = { 1.0f, 0.0f, 0.0f, radius };
        return light;
    }

    void Bin(uint32_t width = 256, uint32_t height = 256)
    {
        const float aspect = static_cast<float>(width) / static_cast<float>(height);
        Bin(Math::IdentityMatrix<float, 4, 4>(), width, height, aspect);
    }

    void Bin(const Math::FloatMatrix4x4 &view, uint32_t width, uint32_t height, float aspect)
    {
        const Math::FloatMatrix4x4 projection = Math::PerspectiveReverseZ(
            static_cast<float>(Math::Pi / 2.0), aspect, kNear, kFar);
        BinLights(m_Lights, view, projection, width, height, m_Bins);
    }

    bool HasBit(uint32_t tileX, uint32_t tileY, uint32_t light) const
    {
        const size_t tile = static_cast<size_t>(tileY) * m_Bins.TileCountX + tileX;
        return (m_Bins.TileMasks[tile * m_Bins.TileWordCount + light / 32] >> (light % 32)) & 1u;
    }

    uint32_t CountTilesWithBit(uint32_t light) const
    {
        uint32_t count = 0;
        for (uint32_t ty = 0; ty < m_Bins.TileCountY; ++ty)
            for (uint32_t tx = 0; tx < m_Bins.TileCountX; ++tx)
                count += HasBit(tx, ty, light) ? 1 : 0;
        return count;
    }

    const LightZBin &ZBinAt(float depth) const
    {
        const float bin = std::floor(std::log2(depth) * m_Bins.ZBinScale + m_Bins.ZBinBias);
        return m_Bins.ZBins[static_cast<size_t>(std::clamp(bin, 0.0f, static_cast<float>(LIGHT_ZBIN_COUNT - 1)))];
    }

    static bool IsEmpty(const LightZBin &zBin) { return zBin.First > zBin.Last; }

    bool AllZBinsEmpty() const
    {
        return std::all_of(m_Bins.ZBins.begin(), m_Bins.ZBins.end(), IsEmpty);
    }

    std::vector<HlslTypes::HlslLight> m_Lights;
    LightBins m_Bins;
};

//------------------------------------------------------------------------------------------------
TEST_F(LightBinningTest, NoLights)
{
    Bin();

    EXPECT_EQ(8u, m_Bins.TileCountX);
    EXPECT_EQ(8u, m_Bins.TileCountY);
    EXPECT_EQ(0u, m_Bins.TileWordCount);
    EXPECT_TRUE(m_Bins.TileMasks.empty());
    ASSERT_EQ(static_cast<size_t>(LIGHT_ZBIN_COUNT), m_Bins.ZBins.size());
    EXPECT_TRUE(AllZBinsEmpty());

    // The z-bins span the clip distances
    EXPECT_NEAR(0.0f, std::log2(kNear) * m_Bins.ZBinScale + m_Bins.ZBinBias, 1e-2f);
    EXPECT_NEAR(static_cast<float>(LIGHT_ZBIN_COUNT), std::log2(kFar) * m_Bins.ZBinScale + m_Bins.ZBinBias, 1e-2f);
}

//------------------------------------------------------------------------------------------------
TEST_F(LightBinningTest, SortsLightsByViewDepth)
{
    m_Lights = { PointLight(0, 0, 50, 1), PointLight(0, 0, 10, 1), PointLight(0, 0, 30, 1) };
    Bin();

    EXPECT_EQ(10.0f, m_Lights[0].DirectionOrPosition.z);
    EXPECT_EQ(30.0f, m_Lights[1].DirectionOrPosition.z);
    EXPECT_EQ(50.0f, m_Lights[2].DirectionOrPosition.z);
}

//------------------------------------------------------------------------------------------------
TEST_F(LightBinningTest, SortsInViewSpace)
{
    // A camera at world z = 100 looking down -Z: the world's nearest light to the origin is the
    // farthest from the camera
    Math::FloatMatrix4x4 view = Math::IdentityMatrix<float, 4, 4>();
    view[0][0] = -1.0f;
    view[2][2] = -1.0f;
    view[3][2] = 100.0f;
    m_Lights = { PointLight(0, 0, 10, 1), PointLight(0, 0, 90, 1) };
    Bin(view, 256, 256, 1.0f);

    EXPECT_EQ(90.0f, m_Lights[0].DirectionOrPosition.z);
    EXPECT_EQ(10.0f, m_Lights[1].DirectionOrPosition.z);
    EXPECT_FALSE(IsEmpty(ZBinAt(10.0f)));
    EXPECT_FALSE(IsEmpty(ZBinAt(90.0f)));
    EXPECT_TRUE(IsEmpty(ZBinAt(50.0f)));
}

//------------------------------------------------------------------------------------------------
TEST_F(LightBinningTest, LightCoversTheTilesAndZBinsAroundIt)
{
    // Projects to pixels 121.6 through 134.4 on each axis: tiles 3 and 4
    m_Lights = { PointLight(0, 0, 20, 1) };
    Bin();

    EXPECT_EQ(1u, m_Bins.TileWordCount);
    EXPECT_TRUE(HasBit(3, 3, 0));
    EXPECT_TRUE(HasBit(4, 3, 0));
    EXPECT_TRUE(HasBit(3, 4, 0));
    EXPECT_TRUE(HasBit(4, 4, 0));
    EXPECT_EQ(4u, CountTilesWithBit(0));

    for (float depth : { 19.01f, 20.0f, 20.99f })
    {
        EXPECT_EQ(0u, ZBinAt(depth).First) << depth;
        EXPECT_EQ(0u, ZBinAt(depth).Last) << depth;
    }
    EXPECT_TRUE(IsEmpty(ZBinAt(18.9f)));
    EXPECT_TRUE(IsEmpty(ZBinAt(21.1f)));
}

//------------------------------------------------------------------------------------------------
TEST_F(LightBinningTest, LightBehindTheCameraReachesNothing)
{
    m_Lights = { PointLight(0, 0, -20, 1) };
    Bin();

    EXPECT_EQ(0u, CountTilesWithBit(0));
    EXPECT_TRUE(AllZBinsEmpty());
}

//------------------------------------------------------------------------------------------------
TEST_F(LightBinningTest, LightPastTheFarClipReachesNothing)
{
    m_Lights = { PointLight(0, 0, 1100, 10) };
    Bin();

    EXPECT_EQ(0u, CountTilesWithBit(0));
    EXPECT_TRUE(AllZBinsEmpty());
}

//------------------------------------------------------------------------------------------------
TEST_F(LightBinningTest, LightBesideTheViewReachesNothing)
{
    m_Lights = { PointLight(100, 0, 20, 1) };
    Bin();

    EXPECT_EQ(0u, CountTilesWithBit(0));
    EXPECT_TRUE(AllZBinsEmpty());
}

//------------------------------------------------------------------------------------------------
TEST_F(LightBinningTest, LightWithNoRadiusReachesNothing)
{
    m_Lights = { PointLight(0, 0, 20, 0) };
    Bin();

    EXPECT_EQ(0u, CountTilesWithBit(0));
    EXPECT_TRUE(AllZBinsEmpty());
}

//------------------------------------------------------------------------------------------------
TEST_F(LightBinningTest, LightReachingTheNearClipCoversEveryTile)
{
    m_Lights = { PointLight(0, 0, 0.5f, 2) };
    Bin();

    EXPECT_EQ(m_Bins.TileCountX * m_Bins.TileCountY, CountTilesWithBit(0));
    EXPECT_EQ(0u, m_Bins.ZBins.front().First);
    EXPECT_FALSE(IsEmpty(ZBinAt(2.49f)));
    EXPECT_TRUE(IsEmpty(ZBinAt(2.6f)));
}

//------------------------------------------------------------------------------------------------
TEST_F(LightBinningTest, LargeLightJustPastTheNearClip)
{
    // A sphere of radius 1e6 whose near side is 0.3125 past the eye, placed so its left edge on
    // screen is pixel x = 161, one pixel into tile 5.  Its tangent slopes are small differences
    // of values near 1e12, which single precision gets wrong by tens of percent.
    const float radius = 1.0e6f;
    const float z = radius + 0.3125f;
    const double slope = 161.0 / 128.0 - 1.0;
    const double c = slope * z + radius * std::sqrt(1.0 + slope * slope);
    m_Lights = { PointLight(static_cast<float>(c), 0, z, radius) };
    Bin();

    EXPECT_FALSE(HasBit(4, 4, 0));
    EXPECT_TRUE(HasBit(5, 4, 0));
    EXPECT_TRUE(HasBit(7, 4, 0));
}

//------------------------------------------------------------------------------------------------
TEST_F(LightBinningTest, ZBinsHoldTheRangeOfLightsThatReachThem)
{
    // Sorted: 0 reaches 9-11, 1 reaches 5-35, 2 reaches 29-31
    m_Lights = { PointLight(0, 0, 30, 1), PointLight(0, 0, 20, 15), PointLight(0, 0, 10, 1) };
    Bin();

    EXPECT_EQ(0u, ZBinAt(10.0f).First);
    EXPECT_EQ(1u, ZBinAt(10.0f).Last);
    EXPECT_EQ(1u, ZBinAt(20.0f).First);
    EXPECT_EQ(1u, ZBinAt(20.0f).Last);
    EXPECT_EQ(1u, ZBinAt(30.0f).First);
    EXPECT_EQ(2u, ZBinAt(30.0f).Last);
    EXPECT_TRUE(IsEmpty(ZBinAt(40.0f)));
}

//------------------------------------------------------------------------------------------------
TEST_F(LightBinningTest, ManyLightsInOneTileAndOneZBin)
{
    // 100 lights need four mask words, the last with four bits
    m_Lights.assign(100, PointLight(0.5f, 0.5f, 20, 0.05f));
    Bin();

    ASSERT_EQ(4u, m_Bins.TileWordCount);
    // Pixel (131.2, 124.8): tile (4, 3)
    const size_t tile = static_cast<size_t>(3) * m_Bins.TileCountX + 4;
    EXPECT_EQ(0xFFFFFFFFu, m_Bins.TileMasks[tile * 4 + 0]);
    EXPECT_EQ(0xFFFFFFFFu, m_Bins.TileMasks[tile * 4 + 1]);
    EXPECT_EQ(0xFFFFFFFFu, m_Bins.TileMasks[tile * 4 + 2]);
    EXPECT_EQ(0x0000000Fu, m_Bins.TileMasks[tile * 4 + 3]);
    EXPECT_EQ(1u, CountTilesWithBit(99));

    EXPECT_EQ(0u, ZBinAt(20.0f).First);
    EXPECT_EQ(99u, ZBinAt(20.0f).Last);
}

//------------------------------------------------------------------------------------------------
TEST_F(LightBinningTest, PartialTilesCoverTheViewEdges)
{
    // A 100 x 60 view has 4 x 2 tiles, the last column 4 pixels wide and the last row 28 tall.
    // The light projects near pixel (97.5, 45): tile (3, 1).
    const float aspect = 100.0f / 60.0f;
    m_Lights = { PointLight(0.95f * 20.0f * aspect, -0.5f * 20.0f, 20, 0.1f) };
    Bin(100, 60);

    EXPECT_EQ(4u, m_Bins.TileCountX);
    EXPECT_EQ(2u, m_Bins.TileCountY);
    EXPECT_TRUE(HasBit(3, 1, 0));
    EXPECT_EQ(1u, CountTilesWithBit(0));
}
}
}
