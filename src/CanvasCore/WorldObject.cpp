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
    m_pRootNode->SetIndex(0);
    m_Nodes.push_back(m_pRootNode.Get()); // throw(std::bad_alloc)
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
void CWorldObject::Delete()
{
    // The nodes outlive the object while the graph holds them, so they let go of it first
    for (CSceneNode *pNode : m_Nodes)
        pNode->ClearWorldObject();
    m_Nodes.clear();
    m_Elements.clear();
    m_pAnimationController = nullptr;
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
CSceneNode *CWorldObject::GetNodeImpl(uint32_t node, const char *method) const
{
    if (node < m_Nodes.size())
        return m_Nodes[node];
    Canvas::LogError(m_pEngine->GetLogger(), "XWorldObject::%s: node %u is not one of the world object's %zu nodes",
        method, node, m_Nodes.size());
    return nullptr;
}

//------------------------------------------------------------------------------------------------
Gem::Result CWorldObject::ReserveNode()
{
    try
    {
        m_Nodes.reserve(m_Nodes.size() + 1);
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
void CWorldObject::AppendReservedNode(CSceneNode *pNode)
{
    pNode->SetIndex(static_cast<uint32_t>(m_Nodes.size()));
    m_Nodes.push_back(pNode);
}

//------------------------------------------------------------------------------------------------
void CWorldObject::EraseElement(XSceneElement *pElement)
{
    auto it = std::find_if(m_Elements.begin(), m_Elements.end(),
        [pElement](const Gem::TGemPtr<XSceneElement> &p) { return p.Get() == pElement; });
    if (it != m_Elements.end())
        m_Elements.erase(it);
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(uint32_t) CWorldObject::FindNode(const char *name)
{
    if (!name)
        return InvalidIndex;
    for (CSceneNode *pNode : m_Nodes)
    {
        const char *nodeName = pNode->GetName();
        if (nodeName && std::strcmp(nodeName, name) == 0)
            return pNode->GetIndex();
    }
    return InvalidIndex;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(const char *) CWorldObject::GetNodeName(uint32_t node)
{
    CSceneNode *pNode = GetNodeImpl(node, "GetNodeName");
    return pNode ? pNode->GetName() : nullptr;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(uint32_t) CWorldObject::GetNodeParent(uint32_t node)
{
    CSceneNode *pNode = GetNodeImpl(node, "GetNodeParent");
    if (!pNode || node == 0)
        return InvalidIndex;
    return pNode->GetParentNode()->GetIndex();
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(const Transform &) CWorldObject::GetNodeTransform(uint32_t node)
{
    static const Transform identity;
    CSceneNode *pNode = GetNodeImpl(node, "GetNodeTransform");
    return pNode ? pNode->GetLocalTransform() : identity;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(void) CWorldObject::SetNodeTransform(uint32_t node, const Transform &transform)
{
    if (CSceneNode *pNode = GetNodeImpl(node, "SetNodeTransform"))
        pNode->SetLocalTransform(transform);
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(const Math::FloatMatrix4x4) CWorldObject::GetNodeGlobalMatrix(uint32_t node)
{
    CSceneNode *pNode = GetNodeImpl(node, "GetNodeGlobalMatrix");
    return pNode ? pNode->GetGlobalMatrix() : Math::IdentityMatrix<float, 4, 4>();
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CWorldObject::AppendNode(uint32_t parent, const char *name, const Transform &transform, uint32_t *pNode)
{
    if (pNode)
        *pNode = InvalidIndex;

    CSceneNode *pParent = GetNodeImpl(parent, "AppendNode");
    if (!pParent)
        return Gem::Result::InvalidArg;

    Gem::TGemPtr<XSceneNode> pNew;
    Gem::Result result = pParent->EmplaceChildNode(name, &pNew);
    if (Gem::Failed(result))
        return result;
    pNew->SetLocalTransform(transform);

    if (pNode)
        *pNode = static_cast<CSceneNode *>(pNew.Get())->GetIndex();
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CWorldObject::EmplaceCamera(const CameraDesc &desc, uint32_t node, const char *name, XCamera **ppCamera)
{
    CSceneNode *pNode = GetEmplaceNode(node, "EmplaceCamera", ppCamera);
    return pNode ? pNode->EmplaceCamera(desc, name, ppCamera) : Gem::Result::InvalidArg;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CWorldObject::EmplaceLight(const LightDesc &desc, uint32_t node, const char *name, XLight **ppLight)
{
    CSceneNode *pNode = GetEmplaceNode(node, "EmplaceLight", ppLight);
    return pNode ? pNode->EmplaceLight(desc, name, ppLight) : Gem::Result::InvalidArg;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CWorldObject::EmplaceMeshInstance(XGfxMeshData *pMeshData, uint32_t node, const char *name, XMeshInstance **ppMeshInstance)
{
    CSceneNode *pNode = GetEmplaceNode(node, "EmplaceMeshInstance", ppMeshInstance);
    return pNode ? pNode->EmplaceMeshInstance(pMeshData, name, ppMeshInstance) : Gem::Result::InvalidArg;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CWorldObject::RemoveSceneElement(XSceneElement *pElement)
{
    if (!pElement || pElement->GetWorldObject() != this)
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XWorldObject::RemoveSceneElement: the element is not on one of the world object's nodes");
        return Gem::Result::InvalidArg;
    }
    return pElement->GetAttachedNode()->RemoveSceneElement(pElement);
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(XSceneElement *) CWorldObject::GetElement(uint32_t index)
{
    return index < m_Elements.size() ? m_Elements[index].Get() : nullptr;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CWorldObject::Move(XWorldObject *pObject, uint32_t node, bool keepWorldTransform)
{
    if (pObject && pObject->GetEngine() != m_pEngine)
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XWorldObject::Move: the world object was created by another engine");
        return Gem::Result::InvalidArg;
    }
    return m_pSceneGraph->AttachObject(this, static_cast<CWorldObject *>(pObject), node, keepWorldTransform);
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(void) CWorldObject::GetParent(XWorldObject **ppObject, uint32_t *pNode)
{
    // A top-level world object's root node is a child of the scene graph's root node, which
    // belongs to no world object
    CSceneNode *pParent = m_pRootNode ? m_pRootNode->GetParentNode() : nullptr;
    CWorldObject *pParentObject = pParent ? pParent->GetWorldObjectImpl() : nullptr;
    if (ppObject)
        *ppObject = pParentObject;
    if (pNode)
        *pNode = pParentObject ? pParent->GetIndex() : 0;
}

//------------------------------------------------------------------------------------------------
Gem::Result CWorldObject::Update(float dtime)
{
    // The controller writes the values the elements observe, so it updates first
    if (m_pAnimationController)
    {
        Gem::Result result = m_pAnimationController->Update(dtime);
        if (Gem::Failed(result))
            return result;
    }

    for (size_t i = 0; i < m_Nodes.size(); ++i)
    {
        Gem::Result result = m_Nodes[i]->UpdateElements(dtime);
        if (Gem::Failed(result))
            return result;
    }
    return Gem::Result::Success;
}

}
