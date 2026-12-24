//================================================================================================
// WorldCuller
//================================================================================================

#include "pch.h"
#include "WorldCuller.h"
#include "CanvasGfx.h"
#include "SceneGraph.h"
#include "WorldObject.h"

namespace Canvas
{

namespace
{

// Exact AABB of the spot light's influence region: the spherical sector of radius `range` around
// `apex`, containing every direction within `outerHalfAngleRadians` of the unit `axis`.  This
// matches the shader, which lights a point when its distance is within the cutoff (never more
// than `range`) and its angle from the axis is inside the outer cone.
//
// The extreme of the sector along each world direction +/-e is one of:
//   - the apex;
//   - the sphere point apex + range * e, if e lies inside the cone;
//   - the extreme of the rim circle (center apex + axis * range*cos, radius range*sin, normal
//     axis).  Along world axis i a circle of radius r with unit normal n extends
//     r * sqrt(1 - n_i^2) from its center.
// Valid for any half-angle in [0, pi], including cones wider than a hemisphere.
Math::AABB ComputeSpotInfluenceAABB(const Math::FloatVector4& apex,
                                    const Math::FloatVector4& axis,
                                    float range,
                                    float outerHalfAngleRadians)
{
    // A spot light without a range reaches everywhere, as the renderer lights it, so its bounds
    // are empty, which lists it among the lights that reach every query
    Math::AABB box;
    if (range <= 0.0f)
        return box;
    box.ExpandToInclude(apex);

    const float halfAngle = std::clamp(outerHalfAngleRadians, 0.0f, Math::PiF);
    const float cosHalf = std::cos(halfAngle);
    const float rimRadius = range * std::sin(halfAngle);
    const float rimOffset = range * cosHalf;

    Math::FloatVector4 lo(apex.V[0], apex.V[1], apex.V[2], 0.0f);
    Math::FloatVector4 hi = lo;
    for (int i = 0; i < 3; ++i)
    {
        const float a = axis.V[i];
        const float rimCenter = apex.V[i] + a * rimOffset;
        const float rimExtent = rimRadius * std::sqrt((std::max)(0.0f, 1.0f - a * a));
        lo.V[i] = (std::min)(lo.V[i], rimCenter - rimExtent);
        hi.V[i] = (std::max)(hi.V[i], rimCenter + rimExtent);

        // dot(+e_i, axis) = a; dot(-e_i, axis) = -a.
        if (a >= cosHalf)
            hi.V[i] = apex.V[i] + range;
        if (-a >= cosHalf)
            lo.V[i] = apex.V[i] - range;
    }
    box.ExpandToInclude(lo);
    box.ExpandToInclude(hi);
    return box;
}

// AABB of the point-light influence sphere: the bounding box of the sphere of radius `range`
// centered at `position`.
Math::AABB ComputePointInfluenceAABB(const Math::FloatVector4& position, float range)
{
    if (range <= 0.0f)
        return Math::AABB{};
    return Math::AABB(
        Math::FloatVector4(position.V[0] - range, position.V[1] - range, position.V[2] - range, 0.0f),
        Math::FloatVector4(position.V[0] + range, position.V[1] + range, position.V[2] + range, 0.0f));
}

// The light's influence AABB with `world` as its node's global matrix, or the empty AABB when
// the light reaches everywhere: directional, ambient and area lights, and point and spot lights
// with zero range.
Math::AABB ComputeInfluence(XLight* light, const Math::FloatMatrix4x4& world)
{
    const LightType type = light->GetType();
    if (type != LightType::Point && type != LightType::Spot)
        return Math::AABB{};

    // Position is row 3; the spot "forward" is row 0, the local forward axis.
    const Math::FloatVector4 worldPos = world[3];
    const Math::FloatVector4 forward = world[0];
    const float range = light->GetRange();

    if (type == LightType::Point)
        return ComputePointInfluenceAABB(worldPos, range);

    // Full cone angles.  The renderer lights out to the larger of the two, swapping them when
    // inner exceeds outer, and its cone half-angle is half of that.  GetSpotAngles always writes
    // both.
    float innerAngle = 0.0f;
    float outerAngle = 0.0f;
    light->GetSpotAngles(&innerAngle, &outerAngle);
    const float outerHalfAngle = 0.5f * (std::max)(innerAngle, outerAngle);

    // Scale anywhere above the light's node leaves the basis row off unit length.  Normalize as
    // the renderer does, so a degenerate axis falls back to the same direction it lights: +X.
    Math::FloatVector4 axis = forward.Normalize();
    if (axis.IsZero())
        axis = Math::FloatVector4(1.0f, 0.0f, 0.0f, 0.0f);
    return ComputeSpotInfluenceAABB(worldPos, axis, range, outerHalfAngle);
}

// Whether the content on `node` is drawn: its world object is active and not queued for
// deletion.  The world objects attached to its nodes are drawn by their own activity.
bool IsDrawn(const SceneNodeKey& node)
{
    return node.pObject->IsActive();
}

} // anonymous namespace

//------------------------------------------------------------------------------------------------
CWorldCuller::CWorldCuller(XGfxDevice* pDevice) :
    m_pDevice(pDevice),
    m_MeshBoundsGeneration(pDevice->GetMeshBoundsGeneration())
{
}

//------------------------------------------------------------------------------------------------
CWorldCuller::~CWorldCuller()
{
    if (m_pSceneGraph && m_pSceneGraph->GetStructureListener() == this)
        m_pSceneGraph->SetStructureListener(nullptr);
    RemoveAll();
}

//------------------------------------------------------------------------------------------------
void CWorldCuller::Initialize(CSceneGraph* pSceneGraph)
{
    assert(!pSceneGraph->GetStructureListener());
    m_pSceneGraph = pSceneGraph;
    pSceneGraph->SetStructureListener(this);
    try
    {
        Rebuild(); // throw(std::bad_alloc)
    }
    catch (...)
    {
        m_RebuildNeeded = true;
        throw;
    }
}

//------------------------------------------------------------------------------------------------
void CWorldCuller::ApplyChanges()
{
    try
    {
        if (m_RebuildNeeded)
            Rebuild();

        // Composing reports the nodes whose global matrices changed
        m_pSceneGraph->ComposeTransforms();

        const uint64_t meshBoundsGeneration = m_pDevice->GetMeshBoundsGeneration();
        if (meshBoundsGeneration != m_MeshBoundsGeneration)
        {
            for (uint32_t index = 0; index < m_Entries.size(); ++index)
            {
                if (m_Entries[index].Type == EntryType::Mesh)
                    MarkDirty(index);
            }
            m_MeshBoundsGeneration = meshBoundsGeneration;
        }

        for (const SceneNodeKey& node : m_ChangeTracker.GetChangedNodes())
        {
            for (uint32_t index = FirstEntryOnNode(node); index != kNotListed; index = m_Entries[index].NextOnNode)
                MarkDirty(index);
        }
        m_ChangeTracker.ClearChanges();

        for (uint32_t index : m_DirtyEntries)
        {
            Entry& entry = m_Entries[index];
            if (entry.Type == EntryType::Free || !entry.Dirty)
                continue; // Removed since it was marked, or listed twice
            Refresh(index);
            entry.Dirty = false;
        }
        m_DirtyEntries.clear();
    }
    catch (...)
    {
        m_RebuildNeeded = true;
        throw;
    }
}

//------------------------------------------------------------------------------------------------
void CWorldCuller::QueryFrustum(const Math::Frustum& frustum,
                                std::vector<XMeshInstance*>& outMeshes,
                                std::vector<XLight*>& outLights)
{
    ApplyChanges();

    // The trees hold fat bounds, so each entry found is tested by its own bounds too
    auto intersects = [&](const Math::AABB& bounds) { return frustum.IntersectsAABB(bounds); };

    outMeshes.clear();
    m_MeshTree.Query(intersects, [&](uint32_t index)
    {
        const Entry& entry = m_Entries[index];
        if (intersects(entry.Bounds) && IsDrawn(entry.Node))
            outMeshes.push_back(entry.pMesh);
    });

    outLights.clear();
    m_LightTree.Query(intersects, [&](uint32_t index)
    {
        const Entry& entry = m_Entries[index];
        if (intersects(entry.Bounds) && IsDrawn(entry.Node))
            outLights.push_back(entry.pLight);
    });
    for (uint32_t index : m_UnboundedLights)
    {
        if (IsDrawn(m_Entries[index].Node))
            outLights.push_back(m_Entries[index].pLight);
    }
}

//------------------------------------------------------------------------------------------------
void CWorldCuller::QueryDirectionalCasters(const Math::Frustum& frustum,
                                           const Math::FloatVector4& direction,
                                           std::vector<XMeshInstance*>& outMeshes)
{
    ApplyChanges();
    outMeshes.clear();

    // A caster's shadow falls on mesh instances, which all lie within the tree's bounds, so a
    // sweep the length of their diagonal reaches every receiver
    const Math::AABB all = m_MeshTree.GetRootBounds();
    if (all.IsEmpty())
        return;
    const Math::FloatVector4 extent = all.Max - all.Min;
    const float reach = std::sqrt(extent[0] * extent[0] + extent[1] * extent[1] + extent[2] * extent[2]);
    const Math::FloatVector4 sweep(direction[0] * reach, direction[1] * reach, direction[2] * reach, 0.0f);

    // The bounds of a box swept along the light hold the sweep of each box within it, so the
    // test holds for the tree's nodes as for its entries
    auto intersects = [&](const Math::AABB& bounds)
    {
        Math::AABB swept = bounds;
        swept.ExpandToInclude(bounds.Min + sweep);
        swept.ExpandToInclude(bounds.Max + sweep);
        return frustum.IntersectsAABB(swept);
    };

    m_MeshTree.Query(intersects, [&](uint32_t index)
    {
        const Entry& entry = m_Entries[index];
        if (intersects(entry.Bounds) && IsDrawn(entry.Node))
            outMeshes.push_back(entry.pMesh);
    });
}

//------------------------------------------------------------------------------------------------
bool CWorldCuller::IsRenderableNode(CWorldObject* pObject, uint32_t node) const
{
    for (uint32_t index = FirstEntryOnNode(SceneNodeKey{ pObject, node }); index != kNotListed; index = m_Entries[index].NextOnNode)
    {
        const Entry& entry = m_Entries[index];
        if (entry.Type == EntryType::Mesh && !entry.Bounds.IsEmpty())
            return true;
    }
    return false;
}

//------------------------------------------------------------------------------------------------
uint32_t CWorldCuller::FirstEntryOnNode(const SceneNodeKey& node) const
{
    auto it = m_FirstEntryByNode.find(node);
    return it != m_FirstEntryByNode.end() ? it->second : kNotListed;
}

//------------------------------------------------------------------------------------------------
void CWorldCuller::OnObjectAdded(CWorldObject* pObject) noexcept
{
    try
    {
        AddObject(pObject);
    }
    catch (...)
    {
        m_RebuildNeeded = true;
    }
}

//------------------------------------------------------------------------------------------------
void CWorldCuller::OnObjectRemoving(CWorldObject* pObject) noexcept
{
    RemoveObject(pObject);
}

//------------------------------------------------------------------------------------------------
void CWorldCuller::OnElementAdded(CWorldObject* pObject, uint32_t node, XSceneElement* pElement) noexcept
{
    try
    {
        AddElement(SceneNodeKey{ pObject, node }, pElement);
    }
    catch (...)
    {
        m_RebuildNeeded = true;
    }
}

//------------------------------------------------------------------------------------------------
void CWorldCuller::OnElementRemoving(CWorldObject*, uint32_t, XSceneElement* pElement) noexcept
{
    RemoveElement(pElement);
}

//------------------------------------------------------------------------------------------------
void CWorldCuller::AddObject(CWorldObject* pObject)
{
    const uint32_t elementCount = pObject->GetElementCountImpl();
    for (uint32_t i = 0; i < elementCount; ++i)
        AddElement(SceneNodeKey{ pObject, pObject->GetElementNode(i) }, pObject->GetElementImpl(i)); // throw(std::bad_alloc)
}

//------------------------------------------------------------------------------------------------
void CWorldCuller::AddElement(const SceneNodeKey& node, XSceneElement* pElement)
{
    if (m_EntryByElement.find(pElement) != m_EntryByElement.end())
        return;

    Gem::TGemPtr<XMeshInstance> pMesh;
    Gem::TGemPtr<XLight> pLight;
    if (Gem::Failed(pElement->QueryInterface(&pMesh)) && Gem::Failed(pElement->QueryInterface(&pLight)))
        return; // Neither drawn nor lighting

    // Everything that can fail comes before the entry is filled in, and is undone on failure
    uint32_t index = m_FreeEntry;
    if (index == kNotListed)
    {
        m_Entries.emplace_back(); // throw(std::bad_alloc)
        index = static_cast<uint32_t>(m_Entries.size() - 1);
    }
    else
    {
        m_FreeEntry = m_Entries[index].Link;
    }

    auto releaseEntry = [&]()
    {
        m_Entries[index] = Entry{};
        m_Entries[index].Link = m_FreeEntry;
        m_FreeEntry = index;
    };
    uint32_t nextOnNode = kNotListed;
    try
    {
        m_EntryByElement.emplace(pElement, index); // throw(std::bad_alloc)
        try
        {
            auto [it, inserted] = m_FirstEntryByNode.try_emplace(node, index); // throw(std::bad_alloc)
            try
            {
                m_DirtyEntries.push_back(index);                 // throw(std::bad_alloc)
                m_ChangeTracker.Track(node.pObject, node.Node);  // throw(std::bad_alloc)
            }
            catch (...)
            {
                if (inserted)
                    m_FirstEntryByNode.erase(it);
                throw;
            }
            if (!inserted)
            {
                nextOnNode = it->second;
                it->second = index;
            }
        }
        catch (...)
        {
            m_EntryByElement.erase(pElement);
            throw;
        }
    }
    catch (...)
    {
        releaseEntry();
        throw;
    }

    Entry& entry = m_Entries[index];
    entry = Entry{};
    entry.pElement = pElement;
    entry.Node = node;
    entry.NextOnNode = nextOnNode;
    entry.Dirty = true;
    if (pMesh)
    {
        entry.Type = EntryType::Mesh;
        entry.pMesh = pMesh.Get();
        ++m_MeshCount;
    }
    else
    {
        entry.Type = EntryType::Light;
        entry.pLight = pLight.Get();
        ++m_LightCount;
    }
}

//------------------------------------------------------------------------------------------------
void CWorldCuller::RemoveObject(CWorldObject* pObject) noexcept
{
    const uint32_t elementCount = pObject->GetElementCountImpl();
    for (uint32_t i = 0; i < elementCount; ++i)
        RemoveElement(pObject->GetElementImpl(i));
}

//------------------------------------------------------------------------------------------------
void CWorldCuller::RemoveElement(XSceneElement* pElement) noexcept
{
    auto it = m_EntryByElement.find(pElement);
    if (it == m_EntryByElement.end())
        return;
    const uint32_t index = it->second;
    m_EntryByElement.erase(it);

    Entry& entry = m_Entries[index];
    if (entry.Type == EntryType::Mesh)
    {
        if (entry.Leaf != DynamicAABBTree::kNull)
            m_MeshTree.Remove(entry.Leaf);
        --m_MeshCount;
    }
    else
    {
        if (entry.Leaf != DynamicAABBTree::kNull)
            m_LightTree.Remove(entry.Leaf);
        UnlistUnbounded(index);
        --m_LightCount;
    }
    m_ChangeTracker.Untrack(entry.Node.pObject, entry.Node.Node);

    // Out of its node's list
    auto first = m_FirstEntryByNode.find(entry.Node);
    if (first->second == index)
    {
        if (entry.NextOnNode == kNotListed)
            m_FirstEntryByNode.erase(first);
        else
            first->second = entry.NextOnNode;
    }
    else
    {
        uint32_t previous = first->second;
        while (m_Entries[previous].NextOnNode != index)
            previous = m_Entries[previous].NextOnNode;
        m_Entries[previous].NextOnNode = entry.NextOnNode;
    }

    // A listing in m_DirtyEntries stays, and ApplyChanges skips it
    entry = Entry{};
    entry.Link = m_FreeEntry;
    m_FreeEntry = index;
}

//------------------------------------------------------------------------------------------------
void CWorldCuller::RemoveAll() noexcept
{
    for (Entry& entry : m_Entries)
    {
        if (entry.Type == EntryType::Free)
            continue;
        if (entry.Leaf != DynamicAABBTree::kNull)
            (entry.Type == EntryType::Mesh ? m_MeshTree : m_LightTree).Remove(entry.Leaf);
        m_ChangeTracker.Untrack(entry.Node.pObject, entry.Node.Node);
    }
    m_Entries.clear();
    m_FreeEntry = kNotListed;
    m_EntryByElement.clear();
    m_FirstEntryByNode.clear();
    m_DirtyEntries.clear();
    m_UnboundedLights.clear();
    m_MeshCount = 0;
    m_LightCount = 0;
}

//------------------------------------------------------------------------------------------------
void CWorldCuller::Rebuild()
{
    RemoveAll();
    const size_t objectCount = m_pSceneGraph->GetObjectCount();
    for (size_t i = 0; i < objectCount; ++i)
        AddObject(m_pSceneGraph->GetObjectImpl(i)); // throw(std::bad_alloc)
    m_RebuildNeeded = false;
}

//------------------------------------------------------------------------------------------------
void CWorldCuller::MarkDirty(uint32_t index)
{
    Entry& entry = m_Entries[index];
    if (entry.Dirty)
        return;
    m_DirtyEntries.push_back(index); // throw(std::bad_alloc)
    entry.Dirty = true;
}

//------------------------------------------------------------------------------------------------
// Brings the entry's bounds up to date, and its place in its tree, or among the lights that
// reach everywhere.
void CWorldCuller::Refresh(uint32_t index)
{
    Entry& entry = m_Entries[index];
    const Math::FloatMatrix4x4& world = entry.Node.pObject->GetComposedGlobalMatrix(entry.Node.Node);
    const bool isMesh = entry.Type == EntryType::Mesh;
    entry.Bounds = isMesh ? entry.pMesh->GetLocalBounds().Transform(world)
                          : ComputeInfluence(entry.pLight, world);
    DynamicAABBTree& tree = isMesh ? m_MeshTree : m_LightTree;

    if (entry.Bounds.IsEmpty())
    {
        if (entry.Leaf != DynamicAABBTree::kNull)
        {
            tree.Remove(entry.Leaf);
            entry.Leaf = DynamicAABBTree::kNull;
        }
        if (!isMesh)
            ListUnbounded(index); // throw(std::bad_alloc)
        return;
    }

    if (!isMesh)
        UnlistUnbounded(index);
    if (entry.Leaf == DynamicAABBTree::kNull)
        entry.Leaf = tree.Insert(entry.Bounds, index); // throw(std::bad_alloc)
    else
        tree.Move(entry.Leaf, entry.Bounds);
}

//------------------------------------------------------------------------------------------------
void CWorldCuller::ListUnbounded(uint32_t index)
{
    Entry& entry = m_Entries[index];
    if (entry.Link != kNotListed)
        return;
    m_UnboundedLights.push_back(index); // throw(std::bad_alloc)
    entry.Link = static_cast<uint32_t>(m_UnboundedLights.size() - 1);
}

//------------------------------------------------------------------------------------------------
void CWorldCuller::UnlistUnbounded(uint32_t index) noexcept
{
    Entry& entry = m_Entries[index];
    if (entry.Link == kNotListed)
        return;
    const uint32_t last = m_UnboundedLights.back();
    m_UnboundedLights[entry.Link] = last;
    m_Entries[last].Link = entry.Link;
    m_UnboundedLights.pop_back();
    entry.Link = kNotListed;
}

} // namespace Canvas
