//================================================================================================
// DynamicAABBTree
//
// A bounding volume tree that changes one entry at a time: each entry is a leaf holding bounds a
// little larger than the entry's own (its fat bounds), so an entry that moves within its fat
// bounds leaves the tree as it is.  Inserting places a leaf beside the subtree where it adds the
// least surface area, and inserting and removing rebalance the tree with rotations, so its
// height stays logarithmic in its leaf count.  Inserting, removing, and moving an entry outside
// its fat bounds each cost O(log n).
//
// Leaf ids are stable for the life of the leaf.  Each leaf carries a caller-chosen 32-bit value.
// Queries test fat bounds, so a caller that keeps each entry's own bounds retests them against
// the query's shape.
//================================================================================================

#pragma once

#include "pch.h"

#include <cassert>

namespace Canvas
{

class DynamicAABBTree
{
public:
    static constexpr uint32_t kNull = UINT32_MAX;

    DynamicAABBTree() = default;
    DynamicAABBTree(const DynamicAABBTree&) = delete;
    DynamicAABBTree& operator=(const DynamicAABBTree&) = delete;

    // Adds a leaf for an entry with non-empty `bounds` and returns its id.  Throws
    // std::bad_alloc, and adds nothing, when the tree cannot grow.
    CANVAS_API uint32_t Insert(const Math::AABB& bounds, uint32_t value);

    // Removes the leaf `id`, which the tree holds.
    CANVAS_API void Remove(uint32_t id);

    // Brings the leaf `id` up to the entry's new, non-empty `bounds`.  Leaves the tree as it is,
    // and returns false, while its fat bounds still contain `bounds` and are not much larger than
    // they would be for `bounds`; otherwise reinserts the leaf with new fat bounds, keeping its
    // id, and returns true.
    CANVAS_API bool Move(uint32_t id, const Math::AABB& bounds);

    // Calls visit(value) for every leaf whose fat bounds pass test(bounds).  test is also called
    // on the bounds of inner nodes, to skip the subtrees whose bounds fail it.
    template <typename Test, typename Visit>
    void Query(Test&& test, Visit&& visit) const
    {
        if (m_Root == kNull)
            return;

        uint32_t stack[kMaxHeight + 1];
        uint32_t top = 0;
        stack[top++] = m_Root;
        while (top > 0)
        {
            const Node& node = m_Nodes[stack[--top]];
            if (!test(node.Bounds))
                continue;
            if (node.IsLeaf())
            {
                visit(node.Value);
            }
            else
            {
                assert(top + 2 <= kMaxHeight + 1);
                stack[top++] = node.Child1;
                stack[top++] = node.Child2;
            }
        }
    }

    const Math::AABB& GetFatBounds(uint32_t id) const { return m_Nodes[id].Bounds; }
    uint32_t GetValue(uint32_t id) const { return m_Nodes[id].Value; }

    bool IsEmpty() const { return m_Root == kNull; }

    // The fat bounds of every leaf together; empty when the tree is
    Math::AABB GetRootBounds() const { return m_Root == kNull ? Math::AABB{} : m_Nodes[m_Root].Bounds; }
    size_t GetLeafCount() const { return m_LeafCount; }

    // The number of edges on the longest path from the root to a leaf; 0 for a tree of one leaf
    // or none.
    uint32_t GetHeight() const { return m_Root == kNull ? 0 : m_Nodes[m_Root].Height; }

    // Checks every node's links, height, and bounds against its children's, and the leaf count;
    // for tests.
    CANVAS_API bool IsValid() const;

private:
    // AVL balance keeps the height within 1.44 log2(n + 2), so 64 holds any tree a 32-bit id
    // can address.
    static constexpr uint32_t kMaxHeight = 64;

    struct Node
    {
        Math::AABB Bounds;      // A leaf's fat bounds, or the union of an inner node's children
        uint32_t Parent = kNull; // The next free node, while the node is free
        uint32_t Child1 = kNull; // kNull for a leaf
        uint32_t Child2 = kNull;
        uint32_t Value = 0;
        int32_t Height = -1;     // 0 for a leaf, -1 while the node is free

        bool IsLeaf() const { return Child1 == kNull; }
    };

    uint32_t AllocateNode();
    void FreeNode(uint32_t id);
    void InsertLeaf(uint32_t leaf);
    void RemoveLeaf(uint32_t leaf);

    // Restores the AVL balance at `index` with one rotation, and returns the node now in its
    // place.
    uint32_t Balance(uint32_t index);

    // Brings the bounds and heights of `index` and its ancestors up to date, balancing each.
    void RefitAncestors(uint32_t index);

    bool IsSubtreeValid(uint32_t index) const;

    std::vector<Node> m_Nodes;
    uint32_t m_Root = kNull;
    uint32_t m_FreeList = kNull;
    size_t m_LeafCount = 0;
};

} // namespace Canvas
