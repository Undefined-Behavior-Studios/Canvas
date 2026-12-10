//================================================================================================
// WorldCuller
//================================================================================================

#include "pch.h"
#include "WorldCuller.h"
#include "CanvasGfx.h"

namespace Canvas
{

//------------------------------------------------------------------------------------------------
void CWorldCuller::Initialize(XSceneNode* pRoot)
{
    m_pRoot = pRoot;
    m_ChangeTracker.WatchStructure(pRoot);
}

//------------------------------------------------------------------------------------------------
void CWorldCuller::ApplyChanges()
{
    const uint64_t meshBoundsGeneration = m_pDevice->GetMeshBoundsGeneration();
    if (meshBoundsGeneration != m_MeshBoundsGeneration)
    {
        m_WorldBVH.InvalidateAllBounds();
        m_MeshBoundsGeneration = meshBoundsGeneration;
    }

    // Both trees read the same changes, so they are cleared after both
    const bool structureChanged = m_ChangeTracker.HasStructureChanged();
    if (m_WorldBVH.IsBuilt() && !structureChanged)
        m_WorldBVH.Refit();
    else
        m_WorldBVH.Build(m_pRoot.Get());
    if (m_LightBVH.IsBuilt() && !structureChanged)
        m_LightBVH.Refit();
    else
        m_LightBVH.Build(m_pRoot.Get());
    m_ChangeTracker.ClearChanges();
}

//------------------------------------------------------------------------------------------------
void CWorldCuller::QueryFrustum(const Math::Frustum& frustum,
                                std::unordered_set<XSceneNode*>& outVisibleNodes,
                                std::vector<XLight*>& outVisibleLights)
{
    ApplyChanges();

    m_WorldBVH.QueryFrustum(frustum, outVisibleNodes);

    // The tracked lights the frustum reaches, then the lights that reach everywhere
    m_LightBVH.QueryFrustum(frustum, outVisibleLights);
    const std::vector<XLight*>& untracked = m_LightBVH.GetUntrackedLights();
    outVisibleLights.insert(outVisibleLights.end(), untracked.begin(), untracked.end());
}

} // namespace Canvas
