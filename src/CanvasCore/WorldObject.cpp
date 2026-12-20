//================================================================================================
// WorldObject
//================================================================================================

#include "pch.h"

#include "WorldObject.h"
#include "World.h"

namespace Canvas
{

//------------------------------------------------------------------------------------------------
CWorldObject::CWorldObject(XEngine *pEngine) :
    TObject(pEngine),
    m_EventSource(this, this, pEngine)
{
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
    m_pDevice = nullptr;
    m_EventSource.ClearHandlers();
}

//------------------------------------------------------------------------------------------------
void CWorldObject::SetInstance(CSceneNode *pRootNode, XGfxDevice *pDevice)
{
    m_pRootNode = pRootNode;
    m_pRootNode->SetRootedObject(this);
    m_pDevice = pDevice;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(XWorld *) CWorldObject::GetWorld()
{
    return m_pWorld;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CWorldObject::SetRootNode(XSceneNode *pNode)
{
    CSceneNode *pNew = static_cast<CSceneNode *>(pNode);
    if (pNew == m_pRootNode.Get())
        return Gem::Result::Success;

    if (pNew)
    {
        const char *problem = nullptr;
        if (pNew->GetEngine() != m_pEngine)
            problem = "was created by another engine";
        else if (pNew->GetParent())
            problem = "has a parent";
        else if (pNew->GetRootedObject())
            problem = "is another world object's root node";
        else if (pNew->IsWorldRoot())
            problem = "is a world's root node";
        else if (m_pWorld && pNew->GetScope() != m_pWorld->GetNodeScope())
            problem = "is in another world";

        if (problem)
        {
            Canvas::LogError(m_pEngine->GetLogger(), "XWorldObject::SetRootNode: the node %s", problem);
            return Gem::Result::InvalidArg;
        }
    }

    // The new root node takes the old one's place in the scene graph
    Gem::TGemPtr<CSceneNode> pOld = m_pRootNode;
    if (pOld && pOld->GetParent())
    {
        if (pNew)
        {
            Gem::Result result = pNew->Move(pOld->GetParent(), pOld);
            if (Gem::Failed(result))
                return result;
        }
        Gem::Result result = pOld->Move(nullptr);
        if (Gem::Failed(result))
        {
            if (pNew)
                pNew->Move(nullptr);
            return result;
        }
    }

    if (pOld)
    {
        pOld->SetRootedObject(nullptr);
        Canvas::LogInfo(m_pEngine->GetLogger(), "XWorldObject::SetRootNode: world object '%s' %s its root node",
            GetName() ? GetName() : "", pNew ? "replaced" : "cleared");
    }

    m_pRootNode = pNew;
    if (pNew)
        pNew->SetRootedObject(this);
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(XSceneNode *) CWorldObject::FindNode(const char *name)
{
    if (!name || !m_pRootNode)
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
    return m_pRootNode ? m_pRootNode->UpdateObjectNodes(dtime) : Gem::Result::Success;
}

}
