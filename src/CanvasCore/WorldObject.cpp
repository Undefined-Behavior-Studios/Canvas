//================================================================================================
// WorldObject
//================================================================================================

#include "pch.h"

#include "WorldObject.h"
#include "Camera.h"
#include "Light.h"
#include "Mesh.h"
#include "SceneGraph.h"

namespace Canvas
{

//------------------------------------------------------------------------------------------------
CWorldObject::CWorldObject(XEngine *pEngine, const char *rootName) :
    TObject(pEngine),
    m_EventSource(this, this, pEngine)
{
    // throw(std::bad_alloc)
    m_NodeNames.push_back(rootName ? std::optional<std::string>(rootName) : std::nullopt);
    m_NodeParents.push_back(InvalidIndex);
    m_NodeTransforms.emplace_back();
    m_NodeGlobals.push_back(Math::IdentityMatrix<float, 4, 4>());
    m_NodeComposedAt.push_back(0);
    m_NodeDirty.push_back(1);
    m_NodeTracking.emplace_back();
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
    // An element held elsewhere, such as a camera an app holds, outlives the object
    for (ElementEntry &entry : m_Elements)
        entry.pLink->Unlink();
    m_Elements.clear();
    m_pAnimationController = nullptr;

    AttachTo(nullptr, 0);
    for (CWorldObject *pAttached : m_AttachedObjects)
    {
        pAttached->m_pParentObject = nullptr;
        pAttached->m_ParentNode = InvalidIndex;
        pAttached->m_ParentComposedAt = UINT64_MAX;
        pAttached->MarkDirty(0);
    }
    m_AttachedObjects.clear();

    m_NodeNames.clear();
    m_NodeParents.clear();
    m_NodeTransforms.clear();
    m_NodeGlobals.clear();
    m_NodeComposedAt.clear();
    m_NodeDirty.clear();
    m_NodeTracking.clear();
    m_FirstDirty = InvalidIndex;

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
GEMMETHODIMP_(XSceneGraph *) CWorldObject::GetSceneGraph()
{
    return m_pSceneGraph;
}

//------------------------------------------------------------------------------------------------
bool CWorldObject::CheckNode(uint32_t node, const char *method) const
{
    if (node < m_NodeParents.size())
        return true;
    Canvas::LogError(m_pEngine->GetLogger(), "XWorldObject::%s: node %u is not one of the world object's %zu nodes",
        method, node, m_NodeParents.size());
    return false;
}

//------------------------------------------------------------------------------------------------
void CWorldObject::AttachTo(CWorldObject *pParent, uint32_t node)
{
    if (pParent && (pParent != m_pParentObject))
        pParent->m_AttachedObjects.reserve(pParent->m_AttachedObjects.size() + 1); // throw(std::bad_alloc)

    if (pParent != m_pParentObject)
    {
        if (m_pParentObject)
        {
            auto &siblings = m_pParentObject->m_AttachedObjects;
            siblings.erase(std::find(siblings.begin(), siblings.end(), this));
        }
        if (pParent)
            pParent->m_AttachedObjects.push_back(this);
    }

    m_pParentObject = pParent;
    m_ParentNode = pParent ? node : InvalidIndex;
    m_ParentComposedAt = UINT64_MAX;
    if (!m_NodeDirty.empty())
        MarkDirty(0);
}

//------------------------------------------------------------------------------------------------
void CWorldObject::ComposeTransforms()
{
    if (m_NodeParents.empty())
        return;

    // Node 0 follows the node the object is attached to
    const Math::FloatMatrix4x4 *pParentGlobal = nullptr;
    if (m_pParentObject)
    {
        m_pParentObject->ComposeTransforms();
        pParentGlobal = &m_pParentObject->m_NodeGlobals[m_ParentNode];
        const uint64_t parentComposedAt = m_pParentObject->m_NodeComposedAt[m_ParentNode];
        if (parentComposedAt != m_ParentComposedAt)
        {
            m_ParentComposedAt = parentComposedAt;
            MarkDirty(0);
        }
    }

    if (m_FirstDirty == InvalidIndex)
        return;

    // One pass, parents first: a node is composed when it is dirty or its parent was composed in
    // this pass
    const uint64_t pass = ++m_ComposeCount;
    const uint32_t count = static_cast<uint32_t>(m_NodeParents.size());
    for (uint32_t i = m_FirstDirty; i < count; ++i)
    {
        const uint32_t parent = m_NodeParents[i];
        if (!m_NodeDirty[i] && (i == 0 || m_NodeComposedAt[parent] != pass))
            continue;

        const Math::FloatMatrix4x4 local = m_NodeTransforms[i].ToMatrix();
        if (i != 0)
            m_NodeGlobals[i] = local * m_NodeGlobals[parent];
        else
            m_NodeGlobals[i] = pParentGlobal ? local * *pParentGlobal : local;
        m_NodeComposedAt[i] = pass;
        m_NodeDirty[i] = 0;
        NotifyNodeChanged(i);
    }
    m_FirstDirty = InvalidIndex;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(uint32_t) CWorldObject::FindNode(const char *name)
{
    if (!name)
        return InvalidIndex;
    for (size_t i = 0; i < m_NodeNames.size(); ++i)
    {
        if (m_NodeNames[i] && *m_NodeNames[i] == name)
            return static_cast<uint32_t>(i);
    }
    return InvalidIndex;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(const char *) CWorldObject::GetNodeName(uint32_t node)
{
    if (!CheckNode(node, "GetNodeName"))
        return nullptr;
    return m_NodeNames[node] ? m_NodeNames[node]->c_str() : nullptr;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(uint32_t) CWorldObject::GetNodeParent(uint32_t node)
{
    if (!CheckNode(node, "GetNodeParent"))
        return InvalidIndex;
    return m_NodeParents[node];
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(Transform) CWorldObject::GetNodeTransform(uint32_t node)
{
    if (!CheckNode(node, "GetNodeTransform"))
        return Transform();
    return m_NodeTransforms[node];
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(void) CWorldObject::SetNodeTransform(uint32_t node, const Transform &transform)
{
    if (!CheckNode(node, "SetNodeTransform"))
        return;
    m_NodeTransforms[node] = transform;
    MarkDirty(node);
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(const Math::FloatMatrix4x4) CWorldObject::GetNodeGlobalMatrix(uint32_t node)
{
    if (!CheckNode(node, "GetNodeGlobalMatrix"))
        return Math::IdentityMatrix<float, 4, 4>();
    return GetComposedGlobalMatrix(node);
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CWorldObject::AppendNode(uint32_t parent, const char *name, const Transform &transform, uint32_t *pNode)
{
    if (pNode)
        *pNode = InvalidIndex;

    if (!CheckNode(parent, "AppendNode"))
        return Gem::Result::InvalidArg;

    // Every array makes room first, and the name is appended last, so appending to the others
    // cannot fail
    try
    {
        std::optional<std::string> nodeName;
        if (name)
            nodeName = name;
        const size_t count = m_NodeParents.size() + 1;
        m_NodeParents.reserve(count);
        m_NodeTransforms.reserve(count);
        m_NodeGlobals.reserve(count);
        m_NodeComposedAt.reserve(count);
        m_NodeDirty.reserve(count);
        m_NodeTracking.reserve(count);
        m_NodeNames.push_back(std::move(nodeName));
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }

    const uint32_t index = static_cast<uint32_t>(m_NodeParents.size());
    m_NodeParents.push_back(parent);
    m_NodeTransforms.push_back(transform);
    m_NodeGlobals.push_back(Math::IdentityMatrix<float, 4, 4>());
    m_NodeComposedAt.push_back(0);
    m_NodeDirty.push_back(0);
    m_NodeTracking.emplace_back();
    MarkDirty(index);

    if (pNode)
        *pNode = index;
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
std::vector<CWorldObject::ElementEntry>::iterator CWorldObject::FindElement(XSceneElement *pElement)
{
    return std::find_if(m_Elements.begin(), m_Elements.end(),
        [pElement](const ElementEntry &entry) { return entry.pElement.Get() == pElement; });
}

//------------------------------------------------------------------------------------------------
Gem::Result CWorldObject::AddElement(XSceneElement *pElement, CSceneElementLink *pLink, uint32_t node)
{
    try
    {
        m_Elements.push_back(ElementEntry{ pElement, pLink });
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }
    pLink->Link(this, node);

    NotifyNodeChanged(node);
    if (m_pSceneGraph)
    {
        if (SceneStructureListener *pListener = m_pSceneGraph->GetStructureListener())
            pListener->OnElementAdded(this, node, pElement);
    }
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CWorldObject::EmplaceCamera(const CameraDesc &desc, uint32_t node, const char *name, XCamera **ppCamera)
{
    CFunctionSentinel sentinel("XWorldObject::EmplaceCamera", m_pEngine->GetLogger());

    if (ppCamera)
        *ppCamera = nullptr;
    if (!CheckNode(node, "EmplaceCamera"))
        return Gem::Result::InvalidArg;

    Gem::TGemPtr<CCamera> pCamera;
    Gem::Result result = CreateAndRegister(&pCamera, m_pEngine, name);
    if (Gem::Failed(result))
        return result;
    pCamera->SetNearClip(desc.NearClip);
    pCamera->SetFarClip(desc.FarClip);
    pCamera->SetFovAngle(desc.FovAngle);
    pCamera->SetAspectRatio(desc.AspectRatio);
    pCamera->SetExposureStops(desc.ExposureStops);
    result = AddElement(pCamera, pCamera, node);
    if (Gem::Failed(result))
        return result;

    if (ppCamera)
        *ppCamera = pCamera.Detach();
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CWorldObject::EmplaceLight(const LightDesc &desc, uint32_t node, const char *name, XLight **ppLight)
{
    CFunctionSentinel sentinel("XWorldObject::EmplaceLight", m_pEngine->GetLogger());

    if (ppLight)
        *ppLight = nullptr;
    if (!CheckNode(node, "EmplaceLight"))
        return Gem::Result::InvalidArg;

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
    result = AddElement(pLight, pLight, node);
    if (Gem::Failed(result))
        return result;

    if (ppLight)
        *ppLight = pLight.Detach();
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CWorldObject::EmplaceMeshInstance(XGfxMeshData *pMeshData, uint32_t node, const char *name, XMeshInstance **ppMeshInstance)
{
    CFunctionSentinel sentinel("XWorldObject::EmplaceMeshInstance", m_pEngine->GetLogger());

    if (ppMeshInstance)
        *ppMeshInstance = nullptr;
    if (!CheckNode(node, "EmplaceMeshInstance"))
        return Gem::Result::InvalidArg;

    Gem::TGemPtr<CMeshInstance> pMesh;
    Gem::Result result = CreateAndRegister(&pMesh, m_pEngine, name);
    if (Gem::Failed(result))
        return result;
    pMesh->SetMeshData(pMeshData);
    result = AddElement(pMesh, pMesh, node);
    if (Gem::Failed(result))
        return result;

    if (ppMeshInstance)
        *ppMeshInstance = pMesh.Detach();
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CWorldObject::RemoveSceneElement(XSceneElement *pElement)
{
    auto it = pElement ? FindElement(pElement) : m_Elements.end();
    if (it == m_Elements.end())
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XWorldObject::RemoveSceneElement: the element is not on one of the world object's nodes");
        return Gem::Result::InvalidArg;
    }

    // The object may hold the last reference to the element
    Gem::TGemPtr<XSceneElement> pKeepAlive(pElement);
    CSceneElementLink *pLink = it->pLink;
    if (m_pSceneGraph)
    {
        if (SceneStructureListener *pListener = m_pSceneGraph->GetStructureListener())
            pListener->OnElementRemoving(this, pLink->GetNodeIndex(), pElement);
    }
    m_Elements.erase(it);
    pLink->Unlink();
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(XSceneElement *) CWorldObject::GetElement(uint32_t index)
{
    return index < m_Elements.size() ? m_Elements[index].pElement.Get() : nullptr;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(XSceneElement *) CWorldObject::FindElement(const char *name)
{
    if (!name)
        return nullptr;
    for (const ElementEntry &entry : m_Elements)
    {
        const char *elementName = entry.pElement->GetName();
        if (elementName && std::strcmp(elementName, name) == 0)
            return entry.pElement.Get();
    }
    return nullptr;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CWorldObject::Attach(XWorldObject *pObject, uint32_t node, bool keepWorldTransform)
{
    if (!pObject)
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XWorldObject::Attach: no world object");
        return Gem::Result::BadPointer;
    }
    if (pObject->GetEngine() != m_pEngine)
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XWorldObject::Attach: the world object was created by another engine");
        return Gem::Result::InvalidArg;
    }
    return m_pSceneGraph->AttachObject(this, static_cast<CWorldObject *>(pObject), node, keepWorldTransform);
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(void) CWorldObject::Detach(bool keepWorldTransform)
{
    m_pSceneGraph->DetachObject(this, keepWorldTransform);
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

    for (size_t i = 0; i < m_Elements.size(); ++i)
    {
        Gem::Result result = m_Elements[i].pElement->Update(dtime);
        if (Gem::Failed(result))
            return result;
    }
    return Gem::Result::Success;
}

}
