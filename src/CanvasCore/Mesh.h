//================================================================================================
// Mesh
//================================================================================================

#pragma once

#include "SceneElement.h"

namespace Canvas
{

//------------------------------------------------------------------------------------------------
class CMeshInstance :
    public TSceneElement<XMeshInstance>
{
    Gem::TGemPtr<XGfxMeshData>                  m_pMeshData;
    std::vector<Gem::TGemPtr<XGfxMaterial>>     m_Materials;        // per group of m_pMeshData; null = the group's default
    std::vector<uint32_t>                       m_SkinBoneNodes;    // nodes of the world object
    std::vector<Math::FloatMatrix4x4>           m_SkinInvBindPoses; // parallel to m_SkinBoneNodes

public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XObject)
        GEM_INTERFACE_ENTRY(XSceneElement)
        GEM_INTERFACE_ENTRY(XMeshInstance)
    END_GEM_INTERFACE_MAP()

    CMeshInstance(XEngine *pEngine) :
        TSceneElement<XMeshInstance>(pEngine)
    {}

    void Initialize() {}
    void Uninitialize() {}
    
    // XSceneElement methods
    GEMMETHOD(Update)(float /*dtime*/) final 
    { 
        return Gem::Result::Success; 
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
        m_pMeshData = pMesh;
        m_Materials.clear();
        NotifyBoundsChanged();
    }

    GEMMETHOD(SetMaterial)(uint32_t group, XGfxMaterial *pMaterial) final
    {
        if (!m_pMeshData || group >= m_pMeshData->GetNumMaterialGroups())
            return Gem::Result::OutOfRange;
        try
        {
            if (m_Materials.size() <= group)
            {
                if (!pMaterial)
                    return Gem::Result::Success;
                m_Materials.resize(m_pMeshData->GetNumMaterialGroups());
            }
        }
        catch (const std::bad_alloc &)
        {
            return Gem::Result::OutOfMemory;
        }
        m_Materials[group] = pMaterial;
        return Gem::Result::Success;
    }

    GEMMETHOD_(XGfxMaterial *, GetMaterial)(uint32_t group) final
    {
        if (!m_pMeshData || group >= m_pMeshData->GetNumMaterialGroups())
            return nullptr;
        if (group < m_Materials.size() && m_Materials[group])
            return m_Materials[group].Get();
        return m_pMeshData->GetMaterial(group);
    }

    GEMMETHOD(SetSkinBinding)(const SkinBindingDesc *pDesc) final
    {
        // Validate and copy before replacing, so a rejected or failed call leaves the skin intact.
        std::vector<uint32_t> boneNodes;
        std::vector<Math::FloatMatrix4x4> invBindPoses;
        if (pDesc && pDesc->BoneCount > 0)
        {
            if (!pDesc->pBoneNodes || !pDesc->pInvBindPoses)
                return Gem::Result::BadPointer;
            XWorldObject *pObject = GetWorldObjectInterface();
            const uint32_t nodeCount = pObject ? pObject->GetNodeCount() : 0;
            for (uint32_t i = 0; i < pDesc->BoneCount; ++i)
                if (pDesc->pBoneNodes[i] >= nodeCount)
                    return Gem::Result::OutOfRange;
            try
            {
                boneNodes.assign(pDesc->pBoneNodes, pDesc->pBoneNodes + pDesc->BoneCount);
                invBindPoses.assign(pDesc->pInvBindPoses, pDesc->pInvBindPoses + pDesc->BoneCount);
            }
            catch (const std::bad_alloc &)
            {
                return Gem::Result::OutOfMemory;
            }
        }

        m_SkinBoneNodes = std::move(boneNodes);
        m_SkinInvBindPoses = std::move(invBindPoses);
        return Gem::Result::Success;
    }

    GEMMETHOD_(uint32_t, GetSkinBoneCount)() const final
    {
        return static_cast<uint32_t>(m_SkinBoneNodes.size());
    }

    GEMMETHOD_(uint32_t, GetSkinBoneNode)(uint32_t index) const final
    {
        return index < m_SkinBoneNodes.size() ? m_SkinBoneNodes[index] : InvalidIndex;
    }

    GEMMETHOD_(const Math::FloatMatrix4x4*, GetSkinInvBindPose)(uint32_t index) const final
    {
        return index < m_SkinInvBindPoses.size() ? &m_SkinInvBindPoses[index] : nullptr;
    }

    GEMMETHOD(ComputeSkinMatrices)(Math::FloatMatrix4x4 *pMatrices, uint32_t count) final
    {
        if (count != m_SkinBoneNodes.size())
            return Gem::Result::InvalidArg;
        if (count == 0)
            return Gem::Result::Success;
        if (!pMatrices)
            return Gem::Result::BadPointer;

        // Row vectors: geometry -> bone space at bind -> world.  A mesh instance on no node has
        // no bones to follow, and its palette is its inverse bind matrices.
        XWorldObject *pObject = GetWorldObjectInterface();
        for (uint32_t i = 0; i < count; ++i)
            pMatrices[i] = pObject
                ? m_SkinInvBindPoses[i] * pObject->GetNodeGlobalMatrix(m_SkinBoneNodes[i])
                : m_SkinInvBindPoses[i];
        return Gem::Result::Success;
    }
};

}
