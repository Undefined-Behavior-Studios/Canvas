//================================================================================================
// DynamicAABBTreeTest -- DynamicAABBTree stays valid, balanced, and complete for queries as
// entries are inserted, moved, and removed.
//================================================================================================

#include "pch.h"
#include "DynamicAABBTree.h"

using namespace Canvas;
using namespace Canvas::Math;

namespace CanvasUnitTest
{

namespace
{

AABB Box(float x, float y, float z, float size)
{
    return AABB(FloatVector4(x, y, z, 0.0f), FloatVector4(x + size, y + size, z + size, 0.0f));
}

// Deterministic pseudo-random floats in [0, 1)
class Random
{
public:
    explicit Random(uint32_t seed) : m_State(seed) {}
    float Next()
    {
        m_State = m_State * 1664525u + 1013904223u;
        return float(m_State >> 8) / float(1u << 24);
    }

private:
    uint32_t m_State;
};

// The values of the leaves whose fat bounds intersect `query`
std::set<uint32_t> QueryBox(const DynamicAABBTree& tree, const AABB& query)
{
    std::set<uint32_t> values;
    tree.Query([&](const AABB& bounds) { return bounds.Intersects(query); },
               [&](uint32_t value) { values.insert(value); });
    return values;
}

// A tree of entries with known bounds, checked against a linear scan
struct Entries
{
    DynamicAABBTree Tree;
    std::vector<AABB> Bounds;   // By value
    std::vector<uint32_t> Ids;  // By value; DynamicAABBTree::kNull once removed

    void Insert(const AABB& bounds)
    {
        const uint32_t value = static_cast<uint32_t>(Bounds.size());
        Bounds.push_back(bounds);
        Ids.push_back(Tree.Insert(bounds, value));
    }

    // Every entry whose bounds intersect `query` is found, and each one found has fat bounds that
    // intersect it and contain the entry's bounds.
    void ExpectQueryComplete(const AABB& query) const
    {
        const std::set<uint32_t> found = QueryBox(Tree, query);
        for (uint32_t value = 0; value < Bounds.size(); ++value)
        {
            if (Ids[value] != DynamicAABBTree::kNull && Bounds[value].Intersects(query))
                EXPECT_TRUE(found.count(value)) << "entry " << value << " missed";
        }
        for (uint32_t value : found)
        {
            ASSERT_LT(value, Bounds.size());
            ASSERT_NE(Ids[value], DynamicAABBTree::kNull) << "removed entry " << value << " found";
            const AABB& fat = Tree.GetFatBounds(Ids[value]);
            EXPECT_TRUE(fat.Intersects(query));
            for (int i = 0; i < 3; ++i)
            {
                EXPECT_LE(fat.Min.V[i], Bounds[value].Min.V[i]);
                EXPECT_GE(fat.Max.V[i], Bounds[value].Max.V[i]);
            }
        }
    }
};

// A generous bound on the height of a balanced tree of `leafCount` leaves
uint32_t MaxBalancedHeight(size_t leafCount)
{
    return 2 * static_cast<uint32_t>(std::ceil(std::log2(double(leafCount) + 2.0))) + 2;
}

} // anonymous namespace

TEST(DynamicAABBTreeTest, EmptyTreeFindsNothing)
{
    DynamicAABBTree tree;
    EXPECT_TRUE(tree.IsEmpty());
    EXPECT_EQ(tree.GetLeafCount(), 0u);
    EXPECT_EQ(tree.GetHeight(), 0u);
    EXPECT_TRUE(tree.IsValid());
    EXPECT_TRUE(QueryBox(tree, Box(-100, -100, -100, 200)).empty());
}

TEST(DynamicAABBTreeTest, SingleLeafIsFoundWhereItIs)
{
    DynamicAABBTree tree;
    const uint32_t id = tree.Insert(Box(0, 0, 0, 1), 7);
    EXPECT_EQ(tree.GetValue(id), 7u);
    EXPECT_EQ(tree.GetLeafCount(), 1u);
    EXPECT_TRUE(tree.IsValid());
    EXPECT_EQ(QueryBox(tree, Box(0.5f, 0.5f, 0.5f, 0.1f)), std::set<uint32_t>{ 7 });
    EXPECT_TRUE(QueryBox(tree, Box(10, 10, 10, 1)).empty());

    tree.Remove(id);
    EXPECT_TRUE(tree.IsEmpty());
    EXPECT_TRUE(tree.IsValid());
}

TEST(DynamicAABBTreeTest, RandomInsertsAndRemovesStayValidAndComplete)
{
    Random random(1234);
    Entries entries;
    for (int i = 0; i < 1000; ++i)
        entries.Insert(Box(random.Next() * 100, random.Next() * 100, random.Next() * 100, 0.5f + random.Next() * 4));
    ASSERT_TRUE(entries.Tree.IsValid());
    EXPECT_EQ(entries.Tree.GetLeafCount(), 1000u);
    EXPECT_LE(entries.Tree.GetHeight(), MaxBalancedHeight(1000));

    for (int q = 0; q < 50; ++q)
        entries.ExpectQueryComplete(Box(random.Next() * 100, random.Next() * 100, random.Next() * 100, random.Next() * 20));

    // Remove every other entry
    for (uint32_t value = 0; value < entries.Ids.size(); value += 2)
    {
        entries.Tree.Remove(entries.Ids[value]);
        entries.Ids[value] = DynamicAABBTree::kNull;
    }
    ASSERT_TRUE(entries.Tree.IsValid());
    EXPECT_EQ(entries.Tree.GetLeafCount(), 500u);
    EXPECT_LE(entries.Tree.GetHeight(), MaxBalancedHeight(500));
    for (int q = 0; q < 50; ++q)
        entries.ExpectQueryComplete(Box(random.Next() * 100, random.Next() * 100, random.Next() * 100, random.Next() * 20));

    // Freed nodes are reused, and the remaining ids keep their values
    for (int i = 0; i < 500; ++i)
        entries.Insert(Box(random.Next() * 100, random.Next() * 100, random.Next() * 100, 1));
    ASSERT_TRUE(entries.Tree.IsValid());
    for (uint32_t value = 1; value < 1000; value += 2)
        EXPECT_EQ(entries.Tree.GetValue(entries.Ids[value]), value);
    entries.ExpectQueryComplete(Box(0, 0, 0, 100));
}

TEST(DynamicAABBTreeTest, SortedInsertsStayBalanced)
{
    // Entries in a line, inserted in order: the worst case for a tree without rotations
    DynamicAABBTree tree;
    for (uint32_t i = 0; i < 1024; ++i)
        tree.Insert(Box(float(i) * 2, 0, 0, 1), i);
    ASSERT_TRUE(tree.IsValid());
    EXPECT_LE(tree.GetHeight(), MaxBalancedHeight(1024));
}

TEST(DynamicAABBTreeTest, SmallMovesKeepTheLeaf)
{
    DynamicAABBTree tree;
    const uint32_t id = tree.Insert(Box(0, 0, 0, 10), 0);
    const AABB fat = tree.GetFatBounds(id);

    // Within the fat margin, which is a tenth of the entry's size
    EXPECT_FALSE(tree.Move(id, Box(0.5f, 0, 0, 10)));
    EXPECT_EQ(tree.GetFatBounds(id).Min.V[0], fat.Min.V[0]);
    EXPECT_TRUE(tree.IsValid());
}

TEST(DynamicAABBTreeTest, LargeMovesReinsertTheLeafWhereTheEntryIs)
{
    Random random(99);
    Entries entries;
    for (int i = 0; i < 200; ++i)
        entries.Insert(Box(random.Next() * 50, random.Next() * 50, random.Next() * 50, 1));

    // Move every entry far away, keeping its id
    for (uint32_t value = 0; value < entries.Bounds.size(); ++value)
    {
        const AABB moved = Box(1000 + random.Next() * 50, random.Next() * 50, random.Next() * 50, 1);
        EXPECT_TRUE(entries.Tree.Move(entries.Ids[value], moved));
        entries.Bounds[value] = moved;
    }
    ASSERT_TRUE(entries.Tree.IsValid());
    EXPECT_EQ(entries.Tree.GetLeafCount(), 200u);
    EXPECT_TRUE(QueryBox(entries.Tree, Box(-10, -10, -10, 80)).empty());
    entries.ExpectQueryComplete(Box(990, -10, -10, 80));
}

TEST(DynamicAABBTreeTest, ShrinkingReinsertsWithSmallerFatBounds)
{
    DynamicAABBTree tree;
    const uint32_t id = tree.Insert(Box(0, 0, 0, 100), 0);

    // Still inside the fat bounds, but far smaller than they are
    EXPECT_TRUE(tree.Move(id, Box(10, 10, 10, 1)));
    const AABB fat = tree.GetFatBounds(id);
    EXPECT_LT(fat.Max.V[0] - fat.Min.V[0], 2.0f);
    EXPECT_TRUE(tree.IsValid());
}

TEST(DynamicAABBTreeTest, QuerySkipsSubtreesThatFailTheTest)
{
    DynamicAABBTree tree;
    for (uint32_t i = 0; i < 64; ++i)
        tree.Insert(Box(float(i) * 10, 0, 0, 1), i);

    // A query that rejects everything tests only the root
    int tests = 0;
    tree.Query([&](const AABB&) { ++tests; return false; }, [](uint32_t) {});
    EXPECT_EQ(tests, 1);
}

} // namespace CanvasUnitTest
