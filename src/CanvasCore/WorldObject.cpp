//================================================================================================
// WorldObject
//================================================================================================

#include "pch.h"

#include "WorldObject.h"
#include "World.h"

namespace Canvas
{

//------------------------------------------------------------------------------------------------
CWorldObject::CWorldObject(XEngine *pEngine, const std::shared_ptr<NodeScope> &pScope, const char *rootName) :
    TObject(pEngine),
    m_EventSource(this, this, pEngine)
{
    Gem::ThrowGemError(CSceneNode::Create(pEngine, pScope, rootName, &m_pRootNode));
    m_pRootNode->SetRootedObject(this);
}

//------------------------------------------------------------------------------------------------
bool CWorldObject::IsOnCallbackThread() const
{
    return m_pWorld && m_pWorld->IsOnCallbackThread();
}

//------------------------------------------------------------------------------------------------
bool CWorldObject::CanRaiseEvents() const
{
    return m_pWorld && m_pWorld->IsObjectActive(this);
}

//------------------------------------------------------------------------------------------------
void CWorldObject::Uninitialize()
{
    if (m_pRootNode && m_pRootNode->GetRootedObject() == this)
        m_pRootNode->SetRootedObject(nullptr);
    m_pRootNode = nullptr;
    m_EventSource.ClearHandlers();
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(XWorld *) CWorldObject::GetWorld()
{
    return m_pWorld;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(XSceneNode *) CWorldObject::FindNode(const char *name)
{
    if (!name)
        return nullptr;

    // Pre-order over the object's own nodes: a node whose world object is another one is the
    // root node of that world object, and its subtree is left out. The walk follows parent and
    // sibling links, so it allocates nothing.
    auto ownChildFrom = [](XSceneNode *pParent, XSceneNode *pChild)
    {
        while (pChild && static_cast<CSceneNode *>(pChild)->GetRootedObject())
            pChild = pParent->GetNextChild(pChild);
        return pChild;
    };

    XSceneNode *pRoot = m_pRootNode.Get();
    XSceneNode *pNode = pRoot;
    while (pNode)
    {
        const char *nodeName = pNode->GetName();
        if (nodeName && std::strcmp(nodeName, name) == 0)
            return pNode;

        XSceneNode *pNext = ownChildFrom(pNode, pNode->GetFirstChild());
        while (!pNext && pNode != pRoot)
        {
            XSceneNode *pParent = pNode->GetParent();
            pNext = ownChildFrom(pParent, pParent->GetNextChild(pNode));
            pNode = pParent;
        }
        pNode = pNext;
    }
    return nullptr;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CWorldObject::Attach(XSceneNode *pParent, bool keepWorldTransform)
{
    if (!m_pWorld)
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XWorldObject::Attach: the world object is in no world");
        return Gem::Result::Unavailable;
    }
    return m_pWorld->AttachObject(this, pParent, keepWorldTransform);
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CWorldObject::Detach()
{
    if (!m_pWorld)
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XWorldObject::Detach: the world object is in no world");
        return Gem::Result::Unavailable;
    }
    return m_pWorld->DetachObject(this);
}

//------------------------------------------------------------------------------------------------
Gem::Result CWorldObject::Update(float dtime)
{
    return m_pRootNode->UpdateObjectNodes(dtime);
}

}
