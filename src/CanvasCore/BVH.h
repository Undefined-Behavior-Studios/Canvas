//================================================================================================
// BVH
//
// CPU-side, single-threaded, SAH-binned top-down build over an array of
// BVHPrimitive entries, refit in place when primitive bounds change.  Produces a binary tree of AABB
// nodes whose leaf nodes reference contiguous ranges of a reordered
// primitive-index array.  The BVHPrimitive array itself is owned
// externally (WorldBVH) and is NOT reordered by the BVH; only the
// BVH's internal index array is permuted, so caller-held
// BVHPrimitiveIds remain valid across rebuilds.
//
// Traversal: iterative depth-first with a fixed-size node stack,
// shared by every Query* via a templated shape predicate.  Supported
// queries: frustum (view culling), sphere (point-light influence),
// bounded cone (spot-light influence), and AABB (tile / world-box).
//================================================================================================

#pragma once

#include "pch.h"

namespace Canvas
{

// Reserved for future use.  The current build produces and consumes
// only None / Static.
enum class BVHPrimitiveFlags : uint32_t
{
    None         = 0,
    Static       = 1u << 0,
    Dynamic      = 1u << 1,
    CastsShadow  = 1u << 2,
};
CANVAS_ENUM_FLAG_OPERATORS(BVHPrimitiveFlags)

// Stable index into the WorldBVH-owned primitive table.
using BVHPrimitiveId = uint32_t;

constexpr BVHPrimitiveId kInvalidBVHPrimitiveId = UINT32_MAX;

// A BVHPrimitive is the BVH's user-level payload: a world-space AABB
// and the id of what produced it.
// Primitives live in a flat array owned by WorldBVH.
struct BVHPrimitive
{
    // World-space AABB.  The owner keeps it current and refits the BVH
    // after changing it (see BVH::Refit).
    Math::AABB WorldBounds;

    BVHPrimitiveId Id = kInvalidBVHPrimitiveId;
    BVHPrimitiveFlags Flags = BVHPrimitiveFlags::None;
};

struct BVHNode
{
    // Tight bounds over all primitives in this subtree.
    Math::AABB Bounds;

    // Inner node:  LeftOrFirst    = index of left child node; right = left + 1
    //                               (children are always stored contiguously,
    //                               so one index addresses both).
    //              PrimitiveCount = 0.
    // Leaf node:   LeftOrFirst    = index into BVH::GetPrimitiveIndices() of
    //                               the first primitive belonging to this node.
    //              PrimitiveCount > 0 = number of contiguous primitive entries.
    uint32_t LeftOrFirst    = 0;
    uint32_t PrimitiveCount = 0;

    bool IsLeaf() const { return PrimitiveCount > 0; }
};

class BVH
{
public:
    BVH() = default;

    // (Re)build the BVH from the supplied primitive array.  The
    // primitive array is read-only here; only the BVH's internal index
    // permutation is modified.  Empty input produces an empty BVH;
    // calling any Query* on an empty BVH yields no results.
    // Primitives whose WorldBounds.IsEmpty() are silently skipped to
    // honor the AABB sentinel contract documented on AABB::IsEmpty().
    CANVAS_API void Build(const BVHPrimitive* primitives, size_t count);

    // Recompute every node's bounds from the current WorldBounds of the
    // primitives passed to Build, keeping the tree's shape, so queries
    // see primitives where they are now.  `primitives` and `count` must
    // describe the same array as the last Build, and a primitive's
    // WorldBounds must not have changed between empty and non-empty
    // since then (Build skips empty primitives, so such a change needs
    // a Build).  Rebuilds instead when the refit tree's total node
    // surface area has grown past kRefitRebuildRatio times its value at
    // the last Build: primitives that moved apart from their subtree
    // neighbors leave the shape a poor fit, and queries slow down.
    CANVAS_API void Refit(const BVHPrimitive* primitives, size_t count);

    // Iterative frustum cull.  Appends to outVisiblePrimitiveIndices
    // the index (into the primitive array passed to Build) of every
    // primitive whose WorldBounds passes Frustum::IntersectsAABB.  The
    // output vector is NOT cleared first - callers typically reuse a
    // scratch vector across frames.  Result order is depth-first
    // traversal; stable per build but otherwise unspecified.
    //
    // `primitives` MUST point at the same array (or one with identical
    // bounds at the same indices) that was passed to Build; the BVH
    // stores only indices and needs the bounds back to perform
    // per-primitive retest at leaf nodes.  The retest is non-optional:
    // a leaf node's union bounds can pass the frustum even when none
    // of its individual primitives do, so skipping it produces
    // false-positive visibility.
    CANVAS_API void QueryFrustum(const BVHPrimitive* primitives,
                                 const Math::Frustum& frustum,
                                 std::vector<uint32_t>& outVisiblePrimitiveIndices) const;

    // Iterative sphere overlap query.  Exact at the per-primitive
    // tier: a primitive is returned iff its WorldBounds is within
    // `radius` of `center` (closest-point AABB test).  Same output /
    // aliasing contract as QueryFrustum.  Intended for point-light
    // influence culling.
    //
    // radius <= 0 yields no results.
    CANVAS_API void QuerySphere(const BVHPrimitive* primitives,
                                const Math::FloatVector4& center,
                                float radius,
                                std::vector<uint32_t>& outVisiblePrimitiveIndices) const;

    // Iterative bounded-cone overlap query.  Conservative: each AABB
    // (node or primitive) is bounded by its outer sphere and tested
    // against the cone via Math::Cone::IntersectsAABB.  False positives
    // are possible at the BVH culling tier but never false negatives.
    // Intended for spot-light influence culling.
    CANVAS_API void QueryCone(const BVHPrimitive* primitives,
                              const Math::Cone& cone,
                              std::vector<uint32_t>& outVisiblePrimitiveIndices) const;

    // Iterative AABB overlap query.  Exact axis-aligned overlap test
    // at both the node and primitive tier (no looseness introduced).
    // Empty query box yields no results.  Intended for callers that
    // already have a world-space box (e.g. spatial-region selections).
    CANVAS_API void QueryAABB(const BVHPrimitive* primitives,
                              const Math::AABB& box,
                              std::vector<uint32_t>& outVisiblePrimitiveIndices) const;

    bool Empty() const { return m_Nodes.empty(); }
    size_t NodeCount() const { return m_Nodes.size(); }
    size_t PrimitiveCount() const { return m_PrimitiveIndices.size(); }
    const std::vector<BVHNode>& GetNodes() const { return m_Nodes; }
    const std::vector<uint32_t>& GetPrimitiveIndices() const { return m_PrimitiveIndices; }

private:
    // BVH depth grows like ~1.44*log2(N); 64 covers any plausible scene
    // by a wide margin.
    static constexpr uint32_t kMaxTraversalStack = 64;

    // Growth in total node surface area, relative to the last Build, at
    // which Refit rebuilds.
    static constexpr float kRefitRebuildRatio = 2.0f;

    // Sum of the surface areas of every node's bounds.
    float TotalNodeSurfaceArea() const;

    // Shared iterative traversal.  `test(aabb) -> bool` is invoked both
    // for node bounds (to prune subtrees) and for per-primitive bounds
    // (to filter false positives within accepted leaves).  Inline so
    // each query specializes the test at the call site without an
    // indirect call.
    template <typename ShapeTest>
    void Traverse(const BVHPrimitive* primitives,
                  ShapeTest&& test,
                  std::vector<uint32_t>& out) const
    {
        if (m_Nodes.empty())
            return;

        uint32_t stack[kMaxTraversalStack];
        int top = 0;
        stack[top++] = 0; // root

        while (top > 0)
        {
            const uint32_t idx = stack[--top];
            const BVHNode& n = m_Nodes[idx];

            if (!test(n.Bounds))
                continue;

            if (n.IsLeaf())
            {
                const uint32_t first = n.LeftOrFirst;
                const uint32_t end   = first + n.PrimitiveCount;
                for (uint32_t i = first; i < end; ++i)
                {
                    const uint32_t primIdx = m_PrimitiveIndices[i];
                    if (test(primitives[primIdx].WorldBounds))
                        out.push_back(primIdx);
                }
            }
            else
            {
                stack[top++] = n.LeftOrFirst;
                stack[top++] = n.LeftOrFirst + 1;
            }
        }
    }

    // Recursive SAH binned split.  Operates on m_PrimitiveIndices in
    // place over [first, first+count); produces m_Nodes[nodeIndex] and
    // (when split) two child nodes appended at the back of m_Nodes.
    void BuildRecursive(const BVHPrimitive* primitives,
                        uint32_t nodeIndex,
                        uint32_t first,
                        uint32_t count);

    std::vector<BVHNode> m_Nodes;             // node 0 is root when non-empty
    std::vector<uint32_t> m_PrimitiveIndices; // permutation of [0, primitiveCount)
    float m_BuildSurfaceArea = 0.0f;          // TotalNodeSurfaceArea() after the last Build
};

} // namespace Canvas
