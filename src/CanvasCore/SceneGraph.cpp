//================================================================================================
// SceneGraph
//================================================================================================

#pragma once

#include "SceneGraph.h"
#include "Camera.h"
#include "Light.h"
#include "Mesh.h"
#include "WorldObject.h"

namespace Canvas
{

//------------------------------------------------------------------------------------------------
CSceneNode::CSceneNode(XEngine *pEngine, CWorldObject *pWorldObject) :
    TObject(pEngine),
    m_pWorldObject(pWorldObject)
{
    // Initialize cached matrices/quaternions
    m_LocalMatrix = Canvas::Math::IdentityMatrix<float, 4, 4>();
    m_GlobalRotation = Canvas::Math::IdentityQuaternion<float>();
    m_GlobalMatrix = Canvas::Math::IdentityMatrix<float, 4, 4>();

    // All dirty flags are already set via member initialization (m_DirtyFlags = TransformDirtyFlags::All)
}

//------------------------------------------------------------------------------------------------
Gem::Result CSceneNode::Create(XEngine *pEngine, CWorldObject *pWorldObject, const char *name, CSceneNode **ppNode)
{
    return TObject<XSceneNode>::CreateAndRegister<CSceneNode>(ppNode, pEngine, name, pWorldObject);
}

//------------------------------------------------------------------------------------------------
bool CSceneNode::IsObjectRoot() const
{
    return m_pWorldObject && m_pWorldObject->GetRoot() == this;
}

//------------------------------------------------------------------------------------------------
void CSceneNode::Unlink()
{
    if (!m_pParent)
        return;
    Gem::TGemPtr<XSceneNode> pKeepAlive(this);
    m_pParent->ReleaseChild(this, m_pParent->FindStructureListener());
}

//------------------------------------------------------------------------------------------------
void CSceneNode::Initialize()
{
}

//------------------------------------------------------------------------------------------------
void CSceneNode::Uninitialize()
{
    // Clean up all child wrapper nodes.  A child held elsewhere, such as the root node of a
    // world object, outlives this node, so its parent pointer is cleared first.
    ChildNode* pChild = m_pFirstChild;
    while (pChild)
    {
        ChildNode* pNext = pChild->m_pNext;
        static_cast<CSceneNode*>(pChild->m_pNode.Get())->m_pParent = nullptr;
        delete pChild;
        pChild = pNext;
    }
    m_pFirstChild = nullptr;
    m_pLastChild = nullptr;
    m_ChildMap.clear();
    m_pAnimationController = nullptr;

    // An element held elsewhere, such as a camera an app holds, outlives this node, so
    // its pointer to this node is cleared
    for (auto &pElement : m_Elements)
    {
        if (pElement->GetAttachedNode() == this)
            pElement->NotifyNodeContextChanged(nullptr);
    }
    m_Elements.clear();
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(XWorldObject *) CSceneNode::GetWorldObject()
{
    return m_pWorldObject;
}

//------------------------------------------------------------------------------------------------
Gem::Result CSceneNode::UpdateObjectNodes(float dtime)
{
    // The controller writes the values the elements observe, so it updates first
    if (m_pAnimationController)
    {
        Gem::Result result = m_pAnimationController->Update(dtime);
        if (Gem::Failed(result))
            return result;
    }

    for (auto &pElement : m_Elements)
    {
        Gem::Result result = pElement->Update(dtime);
        if (Gem::Failed(result))
            return result;
    }

    for (ChildNode *pChild = m_pFirstChild; pChild; pChild = pChild->m_pNext)
    {
        CSceneNode *pNode = static_cast<CSceneNode *>(pChild->m_pNode.Get());
        if (pNode->m_pWorldObject != m_pWorldObject)
            continue;
        Gem::Result result = pNode->UpdateObjectNodes(dtime);
        if (Gem::Failed(result))
            return result;
    }

    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
// Unlinks pWrapper from this node's child list, leaving its map entry and the wrapper itself.
void CSceneNode::UnlinkWrapper(ChildNode *pWrapper)
{
    if (pWrapper->m_pPrev)
        pWrapper->m_pPrev->m_pNext = pWrapper->m_pNext;
    else
        m_pFirstChild = pWrapper->m_pNext;

    if (pWrapper->m_pNext)
        pWrapper->m_pNext->m_pPrev = pWrapper->m_pPrev;
    else
        m_pLastChild = pWrapper->m_pPrev;

    pWrapper->m_pPrev = nullptr;
    pWrapper->m_pNext = nullptr;
}

//------------------------------------------------------------------------------------------------
// Makes pChild a child of this node, placed before pBefore, which is one of this node's child
// wrappers, or last when pBefore is nullptr.  pChild moves from its parent in one step: the new
// wrapper holds it before the old parent releases it, and nothing can fail after it leaves its
// old parent.
Gem::Result CSceneNode::MoveChild(CSceneNode *pChildNode, ChildNode *pBefore)
{
    XSceneNode *pChild = pChildNode;

    // A world object whose root node moves is no longer due for removal
    if (pChildNode->IsObjectRoot())
        pChildNode->m_pWorldObject->SetRemovalPending(false);

    // A child that moves between graphs leaves the one it was in and joins this one.  A move
    // within one graph is no structure change: the transform change reaches the change tracker.
    SceneStructureListener *pOldListener = nullptr;
    SceneStructureListener *pNewListener = nullptr;
    if (pChildNode->m_pParent != this)
    {
        pNewListener = FindStructureListener();
        if (pChildNode->m_pParent)
            pOldListener = pChildNode->m_pParent->FindStructureListener();
        if (pOldListener == pNewListener)
            pOldListener = pNewListener = nullptr;
    }

    ChildNode *pWrapper = nullptr;
    if (pChildNode->m_pParent == this)
    {
        // A move within this node's children reuses its wrapper
        pWrapper = m_ChildMap.at(pChild);
        if (pWrapper == pBefore)
            return Gem::Result::Success;
        UnlinkWrapper(pWrapper);
    }
    else
    {
        try
        {
            auto pNew = std::make_unique<ChildNode>();
            pNew->m_pNode = pChild;
            m_ChildMap.emplace(pChild, pNew.get());
            pWrapper = pNew.release();
        }
        catch (const std::bad_alloc &)
        {
            return Gem::Result::OutOfMemory;
        }

        if (pChildNode->m_pParent)
            pChildNode->m_pParent->ReleaseChild(pChildNode, pOldListener);
    }

    // Link before pBefore, or last
    pWrapper->m_pNext = pBefore;
    pWrapper->m_pPrev = pBefore ? pBefore->m_pPrev : m_pLastChild;
    if (pWrapper->m_pPrev)
        pWrapper->m_pPrev->m_pNext = pWrapper;
    else
        m_pFirstChild = pWrapper;
    if (pBefore)
        pBefore->m_pPrev = pWrapper;
    else
        m_pLastChild = pWrapper;

    pChildNode->m_pParent = this;
    pChildNode->InvalidateTransforms(TransformDirtyFlags::GlobalMatrix | TransformDirtyFlags::GlobalRotation);
    if (pNewListener)
        pNewListener->OnSubtreeAdded(pChildNode);
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
// Takes pChild, one of this node's children, out of its child list.  Its world transform is
// then its local transform.  Releasing the wrapper may destroy pChild.
void CSceneNode::ReleaseChild(CSceneNode *pChild, SceneStructureListener *pListener)
{
    if (pListener)
        pListener->OnSubtreeRemoving(pChild);

    auto it = m_ChildMap.find(pChild);
    ChildNode *pWrapper = it->second;
    m_ChildMap.erase(it);
    UnlinkWrapper(pWrapper);

    pChild->m_pParent = nullptr;
    pChild->InvalidateTransforms(TransformDirtyFlags::GlobalMatrix | TransformDirtyFlags::GlobalRotation);
    if (pChild->IsObjectRoot())
        pChild->m_pWorldObject->SetRemovalPending(false);
    delete pWrapper;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CSceneNode::EmplaceChildNode(const char *name, XSceneNode **ppNode)
{
    CFunctionSentinel sentinel("XSceneNode::EmplaceChildNode", m_pEngine->GetLogger());

    if (ppNode)
        *ppNode = nullptr;

    // A world's root node is internal to its world, which puts only root nodes under it
    if (!m_pWorldObject)
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XSceneNode::EmplaceChildNode: the node belongs to no world object");
        return Gem::Result::InvalidArg;
    }

    Gem::TGemPtr<CSceneNode> pNode;
    Gem::Result result = Create(m_pEngine, m_pWorldObject, name, &pNode);
    if (Gem::Succeeded(result))
        result = MoveChild(pNode, nullptr);
    if (Gem::Failed(result))
        return result;

    if (ppNode)
        *ppNode = pNode.Detach();
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CSceneNode::Move(XSceneNode *pNewParent, XSceneNode *pBefore)
{
    if (!pNewParent)
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XSceneNode::Move: the new parent is nullptr");
        return Gem::Result::InvalidArg;
    }
    if (pNewParent->GetEngine() != m_pEngine || (pBefore && pBefore->GetEngine() != m_pEngine))
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XSceneNode::Move: the new parent or pBefore was created by another engine");
        return Gem::Result::InvalidArg;
    }
    CSceneNode *pParent = static_cast<CSceneNode *>(pNewParent);
    if (pBefore && static_cast<CSceneNode *>(pBefore)->m_pParent != pParent)
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XSceneNode::Move: pBefore is not a child of the new parent");
        return Gem::Result::InvalidArg;
    }

    // A node placed before itself is already in place
    if (pBefore == this)
        return Gem::Result::Success;

    // A root node moves with its world object, and a world's root node does not move
    if (!m_pWorldObject || IsObjectRoot())
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XSceneNode::Move: a root node moves only with XWorldObject::Attach and AttachToWorld");
        return Gem::Result::InvalidArg;
    }

    if (pParent->m_pWorldObject != m_pWorldObject)
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XSceneNode::Move: the new parent belongs to another world object");
        return Gem::Result::InvalidArg;
    }

    // A node is never its own ancestor
    for (CSceneNode *pNode = pParent; pNode; pNode = pNode->m_pParent)
    {
        if (pNode == this)
        {
            Canvas::LogError(m_pEngine->GetLogger(), "XSceneNode::Move: the new parent is in this node's subtree");
            return Gem::Result::InvalidArg;
        }
    }

    return pParent->MoveChild(this, pBefore ? pParent->m_ChildMap.at(pBefore) : nullptr);
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(XSceneNode *) CSceneNode::GetParent()
{
    // A world's root node is internal to its world
    if (m_pParent && m_pParent->IsWorldRoot())
        return nullptr;
    return m_pParent;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(XSceneNode *) CSceneNode::GetNextChild(_In_ XSceneNode* pCurrent)
{
    if (!pCurrent)
        return nullptr;

    // Find wrapper for current child
    auto it = m_ChildMap.find(pCurrent);
    if (it == m_ChildMap.end())
        return nullptr;

    ChildNode* pWrapper = it->second;
    if (!pWrapper->m_pNext)
        return nullptr;

    return pWrapper->m_pNext->m_pNode.Get();
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(XSceneNode *) CSceneNode::GetPrevChild(_In_ XSceneNode* pCurrent)
{
    if (!pCurrent)
        return nullptr;

    // Find wrapper for current child
    auto it = m_ChildMap.find(pCurrent);
    if (it == m_ChildMap.end())
        return nullptr;

    ChildNode* pWrapper = it->second;
    if (!pWrapper->m_pPrev)
        return nullptr;

    return pWrapper->m_pPrev->m_pNode.Get();
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(XSceneNode *) CSceneNode::GetFirstChild()
{
    if (!m_pFirstChild)
        return nullptr;
    return m_pFirstChild->m_pNode.Get();
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(XSceneNode *) CSceneNode::FindChild(const char *name)
{
    if (!name)
        return nullptr;
    for (ChildNode *pChild = m_pFirstChild; pChild; pChild = pChild->m_pNext)
    {
        const char *childName = pChild->m_pNode->GetName();
        if (childName && std::strcmp(childName, name) == 0)
            return pChild->m_pNode.Get();
    }
    return nullptr;
}

//------------------------------------------------------------------------------------------------
Gem::Result CSceneNode::AddElement(XSceneElement *pElement)
{
    try
    {
        m_Elements.push_back(pElement);
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }

    const Gem::Result result = pElement->NotifyNodeContextChanged(this);
    NotifyChangeTracker();
    if (SceneStructureListener *pListener = FindStructureListener())
        pListener->OnElementBound(this, pElement);
    return result;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CSceneNode::EmplaceCamera(const CameraDesc &desc, const char *name, XCamera **ppCamera)
{
    CFunctionSentinel sentinel("XSceneNode::EmplaceCamera", m_pEngine->GetLogger());

    if (ppCamera)
        *ppCamera = nullptr;

    Gem::TGemPtr<CCamera> pCamera;
    Gem::Result result = CreateAndRegister(&pCamera, m_pEngine, name);
    if (Gem::Failed(result))
        return result;
    pCamera->SetNearClip(desc.NearClip);
    pCamera->SetFarClip(desc.FarClip);
    pCamera->SetFovAngle(desc.FovAngle);
    pCamera->SetAspectRatio(desc.AspectRatio);
    pCamera->SetExposureStops(desc.ExposureStops);
    result = AddElement(pCamera);
    if (Gem::Failed(result))
        return result;

    if (ppCamera)
        *ppCamera = pCamera.Detach();
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CSceneNode::EmplaceLight(const LightDesc &desc, const char *name, XLight **ppLight)
{
    CFunctionSentinel sentinel("XSceneNode::EmplaceLight", m_pEngine->GetLogger());

    if (ppLight)
        *ppLight = nullptr;

    Gem::TGemPtr<CLight> pLight;
    Gem::Result result = CreateAndRegister(&pLight, m_pEngine, name, desc.Type);
    if (Gem::Failed(result))
        return result;
    pLight->SetColor(desc.Color);
    pLight->SetIntensity(desc.Intensity);
    pLight->SetFlags(desc.Flags);
    pLight->SetRange(desc.Range);
    pLight->SetAttenuation(desc.AttenuationConstant, desc.AttenuationLinear, desc.AttenuationQuadratic);
    pLight->SetSpotAngles(desc.SpotInnerAngle, desc.SpotOuterAngle);
    result = AddElement(pLight);
    if (Gem::Failed(result))
        return result;

    if (ppLight)
        *ppLight = pLight.Detach();
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CSceneNode::EmplaceMeshInstance(XGfxMeshData *pMeshData, const char *name, XMeshInstance **ppMeshInstance)
{
    CFunctionSentinel sentinel("XSceneNode::EmplaceMeshInstance", m_pEngine->GetLogger());

    if (ppMeshInstance)
        *ppMeshInstance = nullptr;

    Gem::TGemPtr<CMeshInstance> pMesh;
    Gem::Result result = CreateAndRegister(&pMesh, m_pEngine, name);
    if (Gem::Failed(result))
        return result;
    pMesh->SetMeshData(pMeshData);
    result = AddElement(pMesh);
    if (Gem::Failed(result))
        return result;

    if (ppMeshInstance)
        *ppMeshInstance = pMesh.Detach();
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CSceneNode::RemoveSceneElement(XSceneElement *pElement)
{
    if (!pElement || pElement->GetAttachedNode() != this)
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XSceneNode::RemoveSceneElement: the element is not on this node");
        return Gem::Result::InvalidArg;
    }

    // This node may hold the last reference to the element
    Gem::TGemPtr<XSceneElement> pKeepAlive(pElement);

    // Through the virtual, so elements that cache node-derived state, such as a camera's view
    // matrix, see the change, as they do when their node is destroyed
    const Gem::Result result = pElement->NotifyNodeContextChanged(nullptr);
    UnbindElement(pElement);
    return result;
}

//------------------------------------------------------------------------------------------------
void CSceneNode::UnbindElement(XSceneElement *pElement)
{
    auto it = std::find_if(m_Elements.begin(), m_Elements.end(),
        [pElement](const Gem::TGemPtr<XSceneElement> &pBound) { return pBound.Get() == pElement; });
    if (it == m_Elements.end())
        return;

    if (SceneStructureListener *pListener = FindStructureListener())
        pListener->OnElementUnbinding(this, pElement);
    m_Elements.erase(it);
}

//------------------------------------------------------------------------------------------------
SceneStructureListener *CSceneNode::FindStructureListener() const
{
    const CSceneNode *pRoot = this;
    while (pRoot->m_pParent)
        pRoot = pRoot->m_pParent;
    return pRoot->m_pStructureListener;
}

//------------------------------------------------------------------------------------------------
void CSceneNode::InvalidateTransforms(TransformDirtyFlags flags)
{
    // Check if this node's transforms need updating
    TransformDirtyFlags requestedFlags = flags & TransformDirtyFlags::All;
    TransformDirtyFlags alreadyDirty = m_DirtyFlags & requestedFlags;
    
    // If all requested flags are already dirty, our subtree is already dirty too
    // BUT we still need to notify attached elements that global transform is dirty
    if (alreadyDirty == requestedFlags)
    {
        // Notify attached elements that the global transform is dirty
        if (HasAnyFlag(flags, TransformDirtyFlags::GlobalMatrix | TransformDirtyFlags::GlobalRotation))
        {
            for (auto& element : m_Elements)
            {
                element->NotifyNodeContextChanged(this);
            }
            NotifyChangeTracker();
        }
        return;
    }
    
    // Notify attached elements that the global transform is dirty
    if (HasAnyFlag(flags, TransformDirtyFlags::GlobalMatrix | TransformDirtyFlags::GlobalRotation))
    {
        for (auto& element : m_Elements)
        {
            element->NotifyNodeContextChanged(this);
        }
        NotifyChangeTracker();
    }

    // Mark this node's transforms dirty
    m_DirtyFlags |= flags;
    
    // Recursively invalidate children
    // Important: Don't propagate LocalMatrix to children - their local matrices
    // are independent of parent transforms
    TransformDirtyFlags childFlags = flags & ~TransformDirtyFlags::LocalMatrix;
    
    for (ChildNode* pWrapper = m_pFirstChild; pWrapper; pWrapper = pWrapper->m_pNext)
    {
        static_cast<CSceneNode *>(pWrapper->m_pNode.Get())->InvalidateTransforms(childFlags);
    }
}

}
