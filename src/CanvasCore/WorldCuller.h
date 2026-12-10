//================================================================================================
// WorldCuller
//
// Render visibility for one world: the world-space bounds of the renderable elements of the
// world's scene graph (WorldBVH) and of the volume each light reaches (LightBVH), and the ones a
// frustum reaches.  The scene graph reports its changes to the culler's change tracker as they
// happen, and the culler applies them when it is next queried, so each query sees the scene
// graph as it stands.
//================================================================================================

#pragma once

#include "pch.h"
#include "SceneChangeTracker.h"
#include "WorldBVH.h"
#include "LightBVH.h"

namespace Canvas
{

struct XGfxDevice;
struct XLight;
struct XSceneNode;

class CWorldCuller
{
public:
    // `pDevice` reports changes to mesh bounds that no node reports (see
    // XGfxDevice::GetMeshBoundsGeneration).
    explicit CWorldCuller(XGfxDevice* pDevice) : m_pDevice(pDevice) {}
    CWorldCuller(const CWorldCuller&) = delete;
    CWorldCuller& operator=(const CWorldCuller&) = delete;

    // Culls the scene graph rooted at `pRoot`, the world's root, for the culler's lifetime.
    void Initialize(XSceneNode* pRoot);

    // Brings the bounds up to date with the changes reported since the last call: rebuilds the
    // trees after a structure change, and otherwise refits them to the nodes that changed.
    // QueryFrustum calls it first.
    void ApplyChanges();

    // Applies the pending changes, then finds what `frustum` reaches: in outVisibleNodes, the
    // renderable nodes with an element whose bounds intersect it, and in outVisibleLights, the
    // lights whose volumes intersect it and the lights that reach everywhere, in no particular
    // order.  Both outputs are cleared first.
    void QueryFrustum(const Math::Frustum& frustum,
                      std::unordered_set<XSceneNode*>& outVisibleNodes,
                      std::vector<XLight*>& outVisibleLights);

    // True when `pNode` had a renderable element when the trees were last built.  A node added
    // since then returns false, so a caller passes it through unculled rather than hiding it.
    bool IsRenderableNode(XSceneNode* pNode) const { return m_WorldBVH.IsRenderableNode(pNode); }

private:
    Gem::TGemPtr<XGfxDevice> m_pDevice;
    Gem::TGemPtr<XSceneNode> m_pRoot;

    // Reports the nodes the trees track that moved or had an element change its bounds, and
    // structure changes under the root.  Declared before the trees, which untrack their nodes as
    // they are destroyed.
    SceneChangeTracker m_ChangeTracker;

    WorldBVH m_WorldBVH{ m_ChangeTracker };
    LightBVH m_LightBVH{ m_ChangeTracker };

    // m_pDevice->GetMeshBoundsGeneration() when m_WorldBVH last brought its bounds up to date;
    // a different value means mesh bounds changed in a way no node reports.
    uint64_t m_MeshBoundsGeneration = 0;
};

} // namespace Canvas
