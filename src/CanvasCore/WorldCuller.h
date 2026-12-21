//================================================================================================
// WorldCuller
//
// Render visibility for one world.  The culler keeps an entry for each mesh instance and light
// bound to a node of the world's scene graph: a mesh instance's world-space bounds, or the
// world-space bounds of the volume a light reaches, each in a DynamicAABBTree.  Lights that
// reach everywhere (directional, ambient, and area lights, and point lights with no range) are
// kept in a list, and every query reaches them.
//
// The culler listens to the scene graph's structure, adding entries as elements join the graph
// and removing them as they leave, before the elements or their nodes can be destroyed.  It
// tracks each entry's node with a change tracker, and applies the changes when it is next
// queried, so each query sees the scene graph as it stands.
//================================================================================================

#pragma once

#include "pch.h"
#include "SceneChangeTracker.h"
#include "DynamicAABBTree.h"

namespace Canvas
{

struct XGfxDevice;
struct XLight;
struct XMeshInstance;
struct XSceneElement;
struct XSceneNode;

class CWorldCuller : private SceneStructureListener
{
public:
    // `pDevice` reports changes to mesh bounds that no node reports (see
    // XGfxDevice::GetMeshBoundsGeneration).
    CANVAS_API explicit CWorldCuller(XGfxDevice* pDevice);
    CWorldCuller(const CWorldCuller&) = delete;
    CWorldCuller& operator=(const CWorldCuller&) = delete;
    CANVAS_API ~CWorldCuller();

    // Culls the graph under `pRoot`, which has no parent and no other structure listener, for the
    // culler's lifetime.  Throws std::bad_alloc when the graph's entries cannot be added.
    CANVAS_API void Initialize(XSceneNode* pRoot);

    // Brings every entry up to date with the changes reported since the last call.  QueryFrustum
    // calls it first.  Throws std::bad_alloc when an entry cannot be updated; the next call
    // rebuilds every entry.
    CANVAS_API void ApplyChanges();

    // Applies the pending changes, then finds what `frustum` reaches among the content that is
    // drawn, on the nodes of active world objects: in outMeshes, the mesh instances whose bounds
    // intersect it, and in outLights, the lights whose volumes intersect it and the lights that
    // reach everywhere.  Both are cleared first, and are in no particular order.  Throws as
    // ApplyChanges does.
    CANVAS_API void QueryFrustum(const Math::Frustum& frustum,
                                 std::vector<XMeshInstance*>& outMeshes,
                                 std::vector<XLight*>& outLights);

    // Applies the pending changes, then finds in outMeshes the drawn mesh instances that can cast
    // a shadow into `frustum` from a light whose rays travel along the unit vector `direction`:
    // those whose bounds, swept along `direction` as far as every mesh instance's bounds
    // reach, intersect it.  outMeshes is cleared first, and is in no particular order.  Throws
    // as ApplyChanges does.
    CANVAS_API void QueryDirectionalCasters(const Math::Frustum& frustum,
                                            const Math::FloatVector4& direction,
                                            std::vector<XMeshInstance*>& outMeshes);

    // True when a mesh instance bound to `pNode` had non-empty bounds when the culler last
    // applied changes.
    CANVAS_API bool IsRenderableNode(XSceneNode* pNode) const;

    size_t GetMeshCount() const { return m_MeshCount; }
    size_t GetLightCount() const { return m_LightCount; }

    // The tracker of the nodes with elements in the culled graph, which reports them to the culler
    SceneChangeTracker &GetChangeTracker() { return m_ChangeTracker; }

private:
    enum class EntryType : uint8_t { Free, Mesh, Light };

    struct Entry
    {
        EntryType Type = EntryType::Free;

        // Whether the entry is in m_DirtyEntries for ApplyChanges to update
        bool Dirty = false;

        // Weak pointers: the culler removes the entry before either may be destroyed
        XSceneElement* pElement = nullptr;
        XMeshInstance* pMesh = nullptr;   // When Type is Mesh
        XLight* pLight = nullptr;         // When Type is Light
        XSceneNode* pNode = nullptr;

        // World-space bounds, as of the last ApplyChanges; empty for a mesh with no bounds, and
        // for a light that reaches everywhere
        Math::AABB Bounds;

        // The entry's leaf in its tree, or DynamicAABBTree::kNull when its bounds are empty
        uint32_t Leaf = DynamicAABBTree::kNull;

        // A light's index in m_UnboundedLights, or kNotListed; the next free entry while Free
        uint32_t Link = kNotListed;
    };
    static constexpr uint32_t kNotListed = UINT32_MAX;

    // SceneStructureListener methods
    void OnSubtreeAdded(XSceneNode* pNode) noexcept override;
    void OnSubtreeRemoving(XSceneNode* pNode) noexcept override;
    void OnElementBound(XSceneNode* pNode, XSceneElement* pElement) noexcept override;
    void OnElementUnbinding(XSceneNode* pNode, XSceneElement* pElement) noexcept override;

    // Adds entries for the elements of the subtree under pNode, or of pNode alone.  Throw
    // std::bad_alloc; the entries added before the failure stay.
    void AddSubtree(XSceneNode* pNode);
    void AddElement(XSceneNode* pNode, XSceneElement* pElement);

    void RemoveSubtree(XSceneNode* pNode) noexcept;
    void RemoveElement(XSceneElement* pElement) noexcept;
    void RemoveAll() noexcept;

    // Removes every entry, then adds the root's subtree again.
    void Rebuild();

    void MarkDirty(uint32_t index);
    void Refresh(uint32_t index);
    void ListUnbounded(uint32_t index);
    void UnlistUnbounded(uint32_t index) noexcept;

    Gem::TGemPtr<XGfxDevice> m_pDevice;
    Gem::TGemPtr<XSceneNode> m_pRoot;

    // Reports the nodes of the entries that moved or had an element change its bounds
    SceneChangeTracker m_ChangeTracker;

    std::vector<Entry> m_Entries;
    uint32_t m_FreeEntry = kNotListed;
    std::unordered_map<XSceneElement*, uint32_t> m_EntryByElement;
    std::vector<uint32_t> m_DirtyEntries;
    size_t m_MeshCount = 0;
    size_t m_LightCount = 0;

    DynamicAABBTree m_MeshTree;
    DynamicAABBTree m_LightTree;
    std::vector<uint32_t> m_UnboundedLights;

    // m_pDevice->GetMeshBoundsGeneration() when the mesh entries' bounds were last brought up to
    // date; a different value means mesh bounds changed in a way no node reports.
    uint64_t m_MeshBoundsGeneration = 0;

    // Set when a structure change could not be applied, so the next ApplyChanges rebuilds
    bool m_RebuildNeeded = false;
};

} // namespace Canvas
