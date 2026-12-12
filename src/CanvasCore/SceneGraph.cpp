//================================================================================================
// SceneGraph
//================================================================================================

#pragma once

#include "SceneGraph.h"
#include "Camera.h"
#include "WorldObject.h"

namespace Canvas
{

//------------------------------------------------------------------------------------------------
CSceneNode::CSceneNode(XEngine *pEngine) :
    TObject(pEngine)
{
    // Initialize cached matrices/quaternions
    m_LocalMatrix = Canvas::Math::IdentityMatrix<float, 4, 4>();
    m_GlobalRotation = Canvas::Math::IdentityQuaternion<float>();
    m_GlobalMatrix = Canvas::Math::IdentityMatrix<float, 4, 4>();

    // All dirty flags are already set via member initialization (m_DirtyFlags = TransformDirtyFlags::All)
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
    for (CSceneNode *pNode = this; pNode; pNode = pNode->m_pParent)
    {
        if (pNode->m_pRootedObject)
            return pNode->m_pRootedObject;
    }
    return nullptr;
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
        if (pNode->m_pRootedObject)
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
Gem::Result CSceneNode::MoveChild(XSceneNode *pChild, ChildNode *pBefore)
{
    CSceneNode *pChildNode = static_cast<CSceneNode *>(pChild);

    // A world's root node has no parent, so each scene graph is one world's
    if (pChildNode->IsWorldRoot())
    {
        Canvas::LogError(m_pEngine->GetLogger(),
            "XSceneNode: a world's root node cannot be added to a node");
        return Gem::Result::InvalidArg;
    }

    // A node is never its own ancestor
    for (CSceneNode *pNode = this; pNode; pNode = pNode->m_pParent)
    {
        if (pNode == pChildNode)
        {
            Canvas::LogError(m_pEngine->GetLogger(),
                "XSceneNode: a node cannot be added to its own subtree");
            return Gem::Result::InvalidArg;
        }
    }

    // A world object whose root node moves is no longer due for release
    if (pChildNode->m_pRootedObject)
        pChildNode->m_pRootedObject->SetReleasePending(false);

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
    if (pChild->m_pRootedObject)
        pChild->m_pRootedObject->SetReleasePending(false);
    delete pWrapper;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CSceneNode::AddChild(_In_ XSceneNode* pChild)
{
    if (!pChild)
        return Gem::Result::InvalidArg;
    return MoveChild(pChild, nullptr);
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CSceneNode::RemoveChild(_In_ XSceneNode* pChild)
{
    if (!pChild || m_ChildMap.find(pChild) == m_ChildMap.end())
        return Gem::Result::InvalidArg;
    ReleaseChild(static_cast<CSceneNode *>(pChild), FindStructureListener());
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CSceneNode::InsertChildBefore(_In_ XSceneNode* pChild, _In_ XSceneNode* pSibling)
{
    if (!pChild || !pSibling || pChild == pSibling)
        return Gem::Result::InvalidArg;
    auto it = m_ChildMap.find(pSibling);
    if (it == m_ChildMap.end())
        return Gem::Result::InvalidArg;
    return MoveChild(pChild, it->second);
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CSceneNode::InsertChildAfter(_In_ XSceneNode* pChild, _In_ XSceneNode* pSibling)
{
    if (!pChild || !pSibling || pChild == pSibling)
        return Gem::Result::InvalidArg;
    auto it = m_ChildMap.find(pSibling);
    if (it == m_ChildMap.end())
        return Gem::Result::InvalidArg;

    // Placed before the node after pSibling.  When that node is pChild itself, pChild is
    // already in place.
    ChildNode *pBefore = it->second->m_pNext;
    if (pBefore && pBefore->m_pNode.Get() == pChild)
        return Gem::Result::Success;
    return MoveChild(pChild, pBefore);
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(XSceneNode *) CSceneNode::GetParent()
{
    return this->m_pParent;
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
GEMMETHODIMP CSceneNode::BindElement(_In_ XSceneElement *pElement)
{
    if (!pElement)
        return Gem::Result::Success;

    XSceneNode *pCurrentNode = pElement->GetAttachedNode();
    if (pCurrentNode == this)
        return Gem::Result::Success;

    // This node takes its reference before the previous node releases its own, which may be
    // the last.
    try
    {
        m_Elements.push_back(pElement);
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }

    if (pCurrentNode)
        static_cast<CSceneNode *>(pCurrentNode)->UnbindElement(pElement);

    const Gem::Result result = pElement->NotifyNodeContextChanged(this);
    NotifyChangeTracker();
    if (SceneStructureListener *pListener = FindStructureListener())
        pListener->OnElementBound(this, pElement);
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
