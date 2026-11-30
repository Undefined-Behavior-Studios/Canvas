//================================================================================================
// Mesh
//================================================================================================

#pragma once

#include "SceneGraph.h"

namespace Canvas
{

//------------------------------------------------------------------------------------------------
class CMeshInstance :
    public TSceneElement<XMeshInstance>
{
    Gem::TGemPtr<XGfxMeshData>                  m_pMeshData;
    // The skeleton instance holds no reference back to the mesh, so a strong reference
    // here forms no cycle.
    Gem::TGemPtr<XSkeletonInstance>             m_pSkinSkeleton;
    std::vector<uint32_t>                       m_SkinSkeletonBoneIndices;
    std::vector<Math::FloatMatrix4x4>           m_SkinInvBindPoses;

public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XNamedElement)
        GEM_INTERFACE_ENTRY(XCanvasElement)
        GEM_INTERFACE_ENTRY(XSceneElement)
        GEM_INTERFACE_ENTRY(XMeshInstance)
    END_GEM_INTERFACE_MAP()

    CMeshInstance(XCanvas *pCanvas) :
        TSceneElement<XMeshInstance>(pCanvas)
    {}

    Gem::Result Initialize() { return Gem::Result::Success; }
    void Uninitialize() {}
    
    // XSceneElement methods
    GEMMETHOD(Update)(float /*dtime*/) final 
    { 
        return Gem::Result::Success; 
    }

    GEMMETHOD(NotifyNodeContextChanged)(_In_ XSceneNode *pNode) final
    {
        return TSceneElement<XMeshInstance>::NotifyNodeContextChanged(pNode);
    }

    // Returns the mesh data's local bounds, or an empty AABB when no
    // mesh data is bound.  Aggregating callers transform this through
    // the attached node's global matrix to obtain a world AABB.
    GEMMETHOD_(Math::AABB, GetLocalBounds)() const final
    {
        return m_pMeshData ? m_pMeshData->GetLocalBounds() : Math::AABB{};
    }

    // XMeshInstance methods
    GEMMETHOD_(XGfxMeshData *, GetMeshData)() final 
    { 
        return m_pMeshData.Get(); 
    }

    GEMMETHOD_(void, SetMeshData)(XGfxMeshData *pMesh) final
    {
        const bool wasEmpty = GetLocalBounds().IsEmpty();
        m_pMeshData = pMesh;
        NotifyBoundsChanged();
        if (GetLocalBounds().IsEmpty() != wasEmpty)
            NotifyStructureChanged();
    }

    GEMMETHOD(SetSkinBinding)(const SkinBindingDesc *pDesc) final
    {
        // Validate before mutating so a rejected call leaves the binding intact.
        // (pDesc == nullptr or BoneCount == 0 is the documented "clear" request.)
        if (pDesc && pDesc->BoneCount > 0)
        {
            if (!pDesc->pSkeleton || !pDesc->pSkeletonBoneIndices || !pDesc->pInvBindPoses)
                return Gem::Result::BadPointer;
            // Every skin bone must name a bone of the skeleton.  Rendering reads each skin
            // bone's skeleton bone unconditionally, so an out-of-range bone is rejected here
            // rather than allowed to produce a degenerate bone matrix later.
            const uint32_t skeletonBoneCount = pDesc->pSkeleton->GetBoneCount();
            for (uint32_t i = 0; i < pDesc->BoneCount; ++i)
                if (pDesc->pSkeletonBoneIndices[i] >= skeletonBoneCount)
                    return Gem::Result::OutOfRange;
        }

        // Copy before replacing, so a failed copy also leaves the binding intact.
        std::vector<uint32_t> boneIndices;
        std::vector<Math::FloatMatrix4x4> invBindPoses;
        if (pDesc && pDesc->BoneCount > 0)
        {
            try
            {
                boneIndices.assign(pDesc->pSkeletonBoneIndices, pDesc->pSkeletonBoneIndices + pDesc->BoneCount);
                invBindPoses.assign(pDesc->pInvBindPoses, pDesc->pInvBindPoses + pDesc->BoneCount);
            }
            catch (const std::bad_alloc &)
            {
                return Gem::Result::OutOfMemory;
            }
        }

        m_pSkinSkeleton = boneIndices.empty() ? nullptr : pDesc->pSkeleton;
        m_SkinSkeletonBoneIndices = std::move(boneIndices);
        m_SkinInvBindPoses = std::move(invBindPoses);
        return Gem::Result::Success;
    }

    GEMMETHOD_(uint32_t, GetSkinBoneCount)() const final
    {
        return static_cast<uint32_t>(m_SkinSkeletonBoneIndices.size());
    }

    GEMMETHOD_(XSkeletonInstance*, GetSkinSkeleton)() const final
    {
        return m_pSkinSkeleton.Get();
    }

    GEMMETHOD_(uint32_t, GetSkinSkeletonBoneIndex)(uint32_t index) const final
    {
        return index < m_SkinSkeletonBoneIndices.size() ? m_SkinSkeletonBoneIndices[index] : InvalidIndex;
    }

    GEMMETHOD_(const Math::FloatMatrix4x4*, GetSkinInvBindPose)(uint32_t index) const final
    {
        return index < m_SkinInvBindPoses.size() ? &m_SkinInvBindPoses[index] : nullptr;
    }

    GEMMETHOD(ComputeSkinMatrices)(Math::FloatMatrix4x4 *pMatrices, uint32_t count) final
    {
        if (count != m_SkinSkeletonBoneIndices.size())
            return Gem::Result::InvalidArg;
        if (count == 0)
            return Gem::Result::Success;
        if (!pMatrices)
            return Gem::Result::BadPointer;

        // Row vectors: geometry -> bone space at bind -> skeleton space -> world.
        XSceneNode *pSkeletonNode = m_pSkinSkeleton->GetAttachedNode();
        const Math::FloatMatrix4x4 skeletonToWorld = pSkeletonNode
            ? pSkeletonNode->GetGlobalMatrix()
            : Math::FloatMatrix4x4::Identity();
        for (uint32_t i = 0; i < count; ++i)
            pMatrices[i] = m_SkinInvBindPoses[i] * m_pSkinSkeleton->GetBoneMatrix(m_SkinSkeletonBoneIndices[i]) * skeletonToWorld;
        return Gem::Result::Success;
    }
};

}
