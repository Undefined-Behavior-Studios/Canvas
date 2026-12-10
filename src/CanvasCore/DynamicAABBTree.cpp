//================================================================================================
// DynamicAABBTree
//================================================================================================

#include "pch.h"
#include "DynamicAABBTree.h"

#include <cassert>

namespace Canvas
{

namespace
{

// The fat bounds of a leaf extend past the entry's bounds by this fraction of the entry's
// largest dimension on every side, so an entry can move about that far before its leaf moves.
constexpr float kFatMarginFraction = 0.1f;

// A leaf whose fat bounds no longer fit inside fat bounds this many times the margin wide is
// reinserted, so an entry that shrinks or comes back toward where it started does not keep
// oversized bounds.
constexpr float kHugeMarginMultiple = 4.0f;

float SurfaceArea(const Math::AABB& box)
{
    const float dx = box.Max.V[0] - box.Min.V[0];
    const float dy = box.Max.V[1] - box.Min.V[1];
    const float dz = box.Max.V[2] - box.Min.V[2];
    return 2.0f * (dx * dy + dy * dz + dz * dx);
}

Math::AABB Union(const Math::AABB& a, const Math::AABB& b)
{
    Math::AABB result = a;
    result.ExpandToInclude(b);
    return result;
}

bool Contains(const Math::AABB& outer, const Math::AABB& inner)
{
    for (int i = 0; i < 3; ++i)
    {
        if (inner.Min.V[i] < outer.Min.V[i] || inner.Max.V[i] > outer.Max.V[i])
            return false;
    }
    return true;
}

float FatMargin(const Math::AABB& bounds)
{
    const float size = (std::max)({ bounds.Max.V[0] - bounds.Min.V[0],
                                    bounds.Max.V[1] - bounds.Min.V[1],
                                    bounds.Max.V[2] - bounds.Min.V[2] });
    return kFatMarginFraction * size;
}

Math::AABB Grow(const Math::AABB& bounds, float margin)
{
    return Math::AABB(
        Math::FloatVector4(bounds.Min.V[0] - margin, bounds.Min.V[1] - margin, bounds.Min.V[2] - margin, 0.0f),
        Math::FloatVector4(bounds.Max.V[0] + margin, bounds.Max.V[1] + margin, bounds.Max.V[2] + margin, 0.0f));
}

} // anonymous namespace

//------------------------------------------------------------------------------------------------
uint32_t DynamicAABBTree::Insert(const Math::AABB& bounds, uint32_t value)
{
    assert(!bounds.IsEmpty() && bounds.IsValid());

    // The leaf and its new parent, reserved together so a failure leaves the tree as it was
    if (m_FreeList == kNull || m_Nodes[m_FreeList].Parent == kNull)
    {
        if (m_Nodes.capacity() < m_Nodes.size() + 2)
            m_Nodes.reserve((std::max)(size_t(16), 2 * m_Nodes.size())); // throw(std::bad_alloc)
    }

    const uint32_t leaf = AllocateNode();
    Node& node = m_Nodes[leaf];
    node.Bounds = Grow(bounds, FatMargin(bounds));
    node.Value = value;
    node.Height = 0;
    InsertLeaf(leaf);
    ++m_LeafCount;
    return leaf;
}

//------------------------------------------------------------------------------------------------
void DynamicAABBTree::Remove(uint32_t id)
{
    assert(id < m_Nodes.size() && m_Nodes[id].IsLeaf() && m_Nodes[id].Height == 0);
    RemoveLeaf(id);
    FreeNode(id);
    --m_LeafCount;
}

//------------------------------------------------------------------------------------------------
bool DynamicAABBTree::Move(uint32_t id, const Math::AABB& bounds)
{
    assert(id < m_Nodes.size() && m_Nodes[id].IsLeaf() && m_Nodes[id].Height == 0);
    assert(!bounds.IsEmpty() && bounds.IsValid());

    const float margin = FatMargin(bounds);
    const Math::AABB& fat = m_Nodes[id].Bounds;
    if (Contains(fat, bounds) && Contains(Grow(bounds, kHugeMarginMultiple * margin), fat))
        return false;

    RemoveLeaf(id);
    m_Nodes[id].Bounds = Grow(bounds, margin);
    InsertLeaf(id);
    return true;
}

//------------------------------------------------------------------------------------------------
uint32_t DynamicAABBTree::AllocateNode()
{
    if (m_FreeList == kNull)
    {
        assert(m_Nodes.size() < kNull);
        m_Nodes.emplace_back(); // throw(std::bad_alloc)
        return static_cast<uint32_t>(m_Nodes.size() - 1);
    }

    const uint32_t id = m_FreeList;
    m_FreeList = m_Nodes[id].Parent;
    m_Nodes[id] = Node{};
    return id;
}

//------------------------------------------------------------------------------------------------
void DynamicAABBTree::FreeNode(uint32_t id)
{
    Node& node = m_Nodes[id];
    node = Node{};
    node.Parent = m_FreeList;
    m_FreeList = id;
}

//------------------------------------------------------------------------------------------------
void DynamicAABBTree::InsertLeaf(uint32_t leaf)
{
    if (m_Root == kNull)
    {
        m_Root = leaf;
        m_Nodes[leaf].Parent = kNull;
        return;
    }

    // Descend toward the sibling that adds the least surface area.  Every node passed on the way
    // grows to hold the leaf, which is the cost inherited by the nodes below it.
    const Math::AABB leafBounds = m_Nodes[leaf].Bounds;
    uint32_t index = m_Root;
    while (!m_Nodes[index].IsLeaf())
    {
        const Node& node = m_Nodes[index];
        const float area = SurfaceArea(node.Bounds);
        const float combinedArea = SurfaceArea(Union(node.Bounds, leafBounds));

        // Cost of making the leaf this node's sibling, under a new parent
        const float cost = 2.0f * combinedArea;
        const float inheritedCost = 2.0f * (combinedArea - area);

        auto descendCost = [&](uint32_t child)
        {
            const Node& c = m_Nodes[child];
            const float unionArea = SurfaceArea(Union(c.Bounds, leafBounds));
            return c.IsLeaf() ? unionArea + inheritedCost
                              : unionArea - SurfaceArea(c.Bounds) + inheritedCost;
        };
        const float cost1 = descendCost(node.Child1);
        const float cost2 = descendCost(node.Child2);

        if (cost < cost1 && cost < cost2)
            break;
        index = cost1 < cost2 ? node.Child1 : node.Child2;
    }

    // A new parent joins the leaf and its sibling.  Insert reserved room for it, and Move reuses
    // the node RemoveLeaf freed, so allocating it neither throws nor moves m_Nodes.
    const uint32_t sibling = index;
    const uint32_t newParent = AllocateNode();
    const uint32_t oldParent = m_Nodes[sibling].Parent;
    Node& parent = m_Nodes[newParent];
    parent.Parent = oldParent;
    parent.Bounds = Union(leafBounds, m_Nodes[sibling].Bounds);
    parent.Height = m_Nodes[sibling].Height + 1;
    parent.Child1 = sibling;
    parent.Child2 = leaf;
    m_Nodes[sibling].Parent = newParent;
    m_Nodes[leaf].Parent = newParent;

    if (oldParent == kNull)
        m_Root = newParent;
    else if (m_Nodes[oldParent].Child1 == sibling)
        m_Nodes[oldParent].Child1 = newParent;
    else
        m_Nodes[oldParent].Child2 = newParent;

    RefitAncestors(oldParent);
}

//------------------------------------------------------------------------------------------------
void DynamicAABBTree::RemoveLeaf(uint32_t leaf)
{
    if (leaf == m_Root)
    {
        m_Root = kNull;
        return;
    }

    // The leaf's sibling takes its parent's place
    const uint32_t parent = m_Nodes[leaf].Parent;
    const uint32_t grandParent = m_Nodes[parent].Parent;
    const uint32_t sibling = m_Nodes[parent].Child1 == leaf ? m_Nodes[parent].Child2 : m_Nodes[parent].Child1;

    m_Nodes[sibling].Parent = grandParent;
    if (grandParent == kNull)
        m_Root = sibling;
    else if (m_Nodes[grandParent].Child1 == parent)
        m_Nodes[grandParent].Child1 = sibling;
    else
        m_Nodes[grandParent].Child2 = sibling;
    FreeNode(parent);
    m_Nodes[leaf].Parent = kNull;

    RefitAncestors(grandParent);
}

//------------------------------------------------------------------------------------------------
void DynamicAABBTree::RefitAncestors(uint32_t index)
{
    while (index != kNull)
    {
        index = Balance(index);

        Node& node = m_Nodes[index];
        const Node& child1 = m_Nodes[node.Child1];
        const Node& child2 = m_Nodes[node.Child2];
        node.Height = 1 + (std::max)(child1.Height, child2.Height);
        node.Bounds = Union(child1.Bounds, child2.Bounds);
        index = node.Parent;
    }
}

//------------------------------------------------------------------------------------------------
// When one child of A is more than one level taller than the other, the taller child (C below)
// takes A's place, and A takes C's shorter child, keeping C's taller one:
//
//        A              C
//       / \            / \
//      B   C    ->    A   F      (F taller than G)
//         / \        / \
//        F   G      B   G
uint32_t DynamicAABBTree::Balance(uint32_t iA)
{
    Node& A = m_Nodes[iA];
    if (A.IsLeaf() || A.Height < 2)
        return iA;

    // Rotates iUp, a child of A, into A's place.  iOther is A's other child, which A keeps.
    auto rotateUp = [&](uint32_t iUp, uint32_t iOther, bool upIsChild2) -> uint32_t
    {
        Node& up = m_Nodes[iUp];
        const uint32_t iF = up.Child1;
        const uint32_t iG = up.Child2;
        Node& F = m_Nodes[iF];
        Node& G = m_Nodes[iG];
        const Node& other = m_Nodes[iOther];

        // up takes A's place under A's parent
        up.Child1 = iA;
        up.Parent = A.Parent;
        A.Parent = iUp;
        if (up.Parent == kNull)
            m_Root = iUp;
        else if (m_Nodes[up.Parent].Child1 == iA)
            m_Nodes[up.Parent].Child1 = iUp;
        else
            m_Nodes[up.Parent].Child2 = iUp;

        // up keeps its taller child, and A takes the shorter in up's old place
        const bool keepF = F.Height > G.Height;
        const uint32_t iKeep = keepF ? iF : iG;
        const uint32_t iGive = keepF ? iG : iF;
        up.Child2 = iKeep;
        if (upIsChild2)
            A.Child2 = iGive;
        else
            A.Child1 = iGive;
        m_Nodes[iGive].Parent = iA;

        A.Bounds = Union(other.Bounds, m_Nodes[iGive].Bounds);
        A.Height = 1 + (std::max)(other.Height, m_Nodes[iGive].Height);
        up.Bounds = Union(A.Bounds, m_Nodes[iKeep].Bounds);
        up.Height = 1 + (std::max)(A.Height, m_Nodes[iKeep].Height);
        return iUp;
    };

    const uint32_t iB = A.Child1;
    const uint32_t iC = A.Child2;
    const int32_t balance = m_Nodes[iC].Height - m_Nodes[iB].Height;
    if (balance > 1)
        return rotateUp(iC, iB, true);
    if (balance < -1)
        return rotateUp(iB, iC, false);
    return iA;
}

//------------------------------------------------------------------------------------------------
bool DynamicAABBTree::IsValid() const
{
    if (m_Root == kNull)
        return m_LeafCount == 0;
    if (m_Nodes[m_Root].Parent != kNull)
        return false;

    size_t leafCount = 0;
    std::vector<uint32_t> stack{ m_Root };
    while (!stack.empty())
    {
        const uint32_t index = stack.back();
        stack.pop_back();
        if (!IsSubtreeValid(index))
            return false;
        const Node& node = m_Nodes[index];
        if (node.IsLeaf())
        {
            ++leafCount;
        }
        else
        {
            stack.push_back(node.Child1);
            stack.push_back(node.Child2);
        }
    }
    return leafCount == m_LeafCount;
}

//------------------------------------------------------------------------------------------------
// Checks one node against its children: links, height, and bounds.
bool DynamicAABBTree::IsSubtreeValid(uint32_t index) const
{
    const Node& node = m_Nodes[index];
    if (node.IsLeaf())
        return node.Child2 == kNull && node.Height == 0 && !node.Bounds.IsEmpty();

    const Node& child1 = m_Nodes[node.Child1];
    const Node& child2 = m_Nodes[node.Child2];
    if (node.Child2 == kNull || child1.Parent != index || child2.Parent != index)
        return false;
    if (node.Height != 1 + (std::max)(child1.Height, child2.Height))
        return false;

    const Math::AABB bounds = Union(child1.Bounds, child2.Bounds);
    for (int i = 0; i < 3; ++i)
    {
        if (node.Bounds.Min.V[i] != bounds.Min.V[i] || node.Bounds.Max.V[i] != bounds.Max.V[i])
            return false;
    }
    return true;
}

} // namespace Canvas
