//================================================================================================
// CpkgVertexOrderTest - Tests for the order cpkg gives an imported mesh's triangles and vertices
//================================================================================================

#include "pch.h"
#include "VertexOrder.h"

#include <array>
#include <random>

namespace
{
    // The indices of a grid of cells by cells quads, two triangles each, over (cells + 1)^2
    // vertices, in shuffled order
    std::vector<uint32_t> ShuffledGrid(uint32_t cells)
    {
        std::vector<std::array<uint32_t, 3>> triangles;
        for (uint32_t y = 0; y < cells; ++y)
        {
            for (uint32_t x = 0; x < cells; ++x)
            {
                const uint32_t v = y * (cells + 1) + x;
                triangles.push_back({ v, v + 1, v + cells + 2 });
                triangles.push_back({ v, v + cells + 2, v + cells + 1 });
            }
        }
        std::mt19937 random(7);
        std::shuffle(triangles.begin(), triangles.end(), random);
        std::vector<uint32_t> indices;
        for (const auto &triangle : triangles)
            indices.insert(indices.end(), triangle.begin(), triangle.end());
        return indices;
    }

    // The vertices shaded per triangle with a FIFO cache of 16 vertices
    double AverageCacheMissRatio(const std::vector<uint32_t> &indices)
    {
        std::deque<uint32_t> cache;
        size_t misses = 0;
        for (const uint32_t index : indices)
        {
            if (std::find(cache.begin(), cache.end(), index) != cache.end())
                continue;
            ++misses;
            cache.push_back(index);
            if (cache.size() > 16)
                cache.pop_front();
        }
        return double(misses) / double(indices.size() / 3);
    }

    // The triangles of indices, each rotated to begin at its least index, which keeps its
    // winding, in sorted order
    std::vector<std::array<uint32_t, 3>> Triangles(const std::vector<uint32_t> &indices)
    {
        std::vector<std::array<uint32_t, 3>> triangles;
        for (size_t i = 0; i < indices.size(); i += 3)
        {
            std::array<uint32_t, 3> triangle = { indices[i], indices[i + 1], indices[i + 2] };
            std::rotate(triangle.begin(), std::min_element(triangle.begin(), triangle.end()), triangle.end());
            triangles.push_back(triangle);
        }
        std::sort(triangles.begin(), triangles.end());
        return triangles;
    }
}

// The triangle order shades far fewer vertices per triangle than a shuffled order, and keeps
// every triangle with its winding
TEST(CpkgVertexOrder, OrdersTrianglesForVertexReuse)
{
    const std::vector<uint32_t> shuffled = ShuffledGrid(16);
    std::vector<uint32_t> ordered = shuffled;
    CpkgTool::OrderTrianglesForVertexReuse(ordered, 17 * 17);

    EXPECT_EQ(Triangles(ordered), Triangles(shuffled));
    const double before = AverageCacheMissRatio(shuffled);
    const double after = AverageCacheMissRatio(ordered);
    EXPECT_GT(before, 1.5);
    EXPECT_LT(after, 0.85) << "before " << before;

    // Fewer than two triangles, and a degenerate triangle, keep their order
    std::vector<uint32_t> one = { 2, 1, 0 };
    CpkgTool::OrderTrianglesForVertexReuse(one, 3);
    EXPECT_EQ(one, (std::vector<uint32_t>{ 2, 1, 0 }));
    std::vector<uint32_t> degenerate = { 0, 0, 0, 0, 1, 2 };
    CpkgTool::OrderTrianglesForVertexReuse(degenerate, 3);
    EXPECT_EQ(Triangles(degenerate), Triangles({ 0, 0, 0, 0, 1, 2 }));
}

// Vertices are renumbered in the order the indices first use them, with unused vertices last
TEST(CpkgVertexOrder, OrdersVerticesByFirstUse)
{
    std::vector<uint32_t> indices = { 5, 3, 5, 0, 3, 5 };
    const std::vector<uint32_t> renumbered = CpkgTool::OrderVerticesByFirstUse(indices, 7);
    EXPECT_EQ(indices, (std::vector<uint32_t>{ 0, 1, 0, 2, 1, 0 }));
    EXPECT_EQ(renumbered, (std::vector<uint32_t>{ 2, 3, 4, 1, 5, 0, 6 }));
}
