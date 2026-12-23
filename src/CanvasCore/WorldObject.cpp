//================================================================================================
// WorldObject
//================================================================================================

#include "pch.h"

#include "WorldObject.h"
#include "World.h"

namespace Canvas
{

//------------------------------------------------------------------------------------------------
CWorldObject::CWorldObject(XEngine *pEngine, const char *rootName) :
    TObject(pEngine),
    m_EventSource(this, this, pEngine)
{
    Gem::ThrowGemError(CSceneNode::Create(pEngine, this, rootName, &m_pRootNode));
}

//------------------------------------------------------------------------------------------------
bool CWorldObject::IsOnCallbackThread() const
{
    return m_pSceneGraph && m_pSceneGraph->IsOnCallbackThread();
}

//------------------------------------------------------------------------------------------------
bool CWorldObject::CanRaiseEvents() const
{
    return IsActive();
}

//------------------------------------------------------------------------------------------------
bool CWorldObject::IsActive() const
{
    return m_pSceneGraph && m_pSceneGraph->IsObjectActive(this);
}

//------------------------------------------------------------------------------------------------
// Clears the world object of pNode and of the nodes below it that belong to the same world
// object.
static void ClearNodeWorldObjects(CSceneNode *pNode)
{
    CWorldObject *pWorldObject = pNode->GetWorldObjectImpl();
    pNode->ClearWorldObject();
    for (XSceneNode *pChild = pNode->GetFirstChild(); pChild; pChild = pNode->GetNextChild(pChild))
    {
        CSceneNode *pChildNode = static_cast<CSceneNode *>(pChild);
        if (pChildNode->GetWorldObjectImpl() == pWorldObject)
            ClearNodeWorldObjects(pChildNode);
    }
}

//------------------------------------------------------------------------------------------------
void CWorldObject::Delete()
{
    if (m_pRootNode)
        ClearNodeWorldObjects(m_pRootNode);
    m_pRootNode = nullptr;
    m_pSceneGraph = nullptr;
    m_pUniqueName = nullptr;
    m_RemovalPending = false;
}

//------------------------------------------------------------------------------------------------
void CWorldObject::Uninitialize()
{
    Delete();
    m_EventSource.ClearHandlers();
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(XWorld *) CWorldObject::GetWorld()
{
    return m_pSceneGraph ? m_pSceneGraph->GetWorld() : nullptr;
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
        while (pChild && static_cast<CSceneNode *>(pChild)->IsObjectRoot())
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
    if (!pParent)
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XWorldObject::Attach: no parent node; AttachToWorld returns a world object to the top level");
        return Gem::Result::InvalidArg;
    }
    return m_pSceneGraph->AttachObject(this, pParent, keepWorldTransform);
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CWorldObject::AttachToWorld(bool keepWorldTransform)
{
    return m_pSceneGraph->AttachObject(this, nullptr, keepWorldTransform);
}

//------------------------------------------------------------------------------------------------
Gem::Result CWorldObject::Update(float dtime)
{
    return m_pRootNode->UpdateObjectNodes(dtime);
}

}
