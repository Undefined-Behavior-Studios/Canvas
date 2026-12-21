//================================================================================================
// World
//================================================================================================

#include "pch.h"

#include "World.h"
#include "WorldObjectTemplate.h"
#include "UIGraph.h"

namespace Canvas
{

//------------------------------------------------------------------------------------------------
CWorld::CWorld(XEngine *pEngine, XGfxDevice *pDevice) :
    TObject(pEngine),
    m_pDevice(pDevice),
    m_Culler(pDevice),
    m_EventSource(this, this, pEngine)
{
}

//------------------------------------------------------------------------------------------------
void CWorld::Initialize()
{
    Gem::ThrowGemError(CSceneNode::Create(m_pEngine, nullptr, "WorldRoot", &m_pRoot)); // throw(Gem::GemError)
    m_pRoot->SetWorldRoot(this);
    m_Culler.Initialize(m_pRoot);
}

//------------------------------------------------------------------------------------------------
void CWorld::Uninitialize()
{
    // Nodes the app still holds reach no world through the world root
    if (m_pRoot)
        m_pRoot->ClearRootWorld();

    // Teardown raises no events
    m_PendingEvents.clear();
    m_EventSource.ClearHandlers();
    m_UniqueNames.clear();

    // A world object the app still holds outlives its world.
    for (auto &pObject : m_WorldObjects)
        pObject->ClearWorld();
    m_WorldObjects.clear();
    m_ActiveObjectCount = 0;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CWorld::EmplaceWorldObject(XWorldObjectTemplate *pTemplate, const char *name, XWorldObject **ppObject)
{
    CFunctionSentinel sentinel("XWorld::EmplaceWorldObject", m_pEngine->GetLogger());

    if (ppObject)
        *ppObject = nullptr;

    if (pTemplate && pTemplate->GetEngine() != m_pEngine)
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XWorld::EmplaceWorldObject: the template was created by another engine");
        return Gem::Result::InvalidArg;
    }

    // A world object is named after the template it instantiates unless a name is given
    if (!name && pTemplate)
        name = pTemplate->GetName();

    try
    {
        Gem::TGemPtr<CWorldObject> pObject;
        Gem::ThrowGemError(TObject<XWorldObject>::CreateAndRegister(&pObject, m_pEngine, name, name));
        // A template instance's nodes go under the world object's root node, its instance root
        if (pTemplate)
            Gem::ThrowGemError(static_cast<CWorldObjectTemplate *>(pTemplate)->Instantiate(pObject->GetRoot()));

        // A world object starts at the top level, and active.  Nothing fails once its root node
        // is in the graph.
        m_WorldObjects.reserve(m_WorldObjects.size() + 1); // throw(std::bad_alloc)
        Gem::ThrowGemError(pObject->GetRoot()->MoveUnder(m_pRoot));
        const size_t index = m_WorldObjects.size();
        m_WorldObjects.push_back(pObject);
        pObject->SetWorldIndex(index);
        pObject->SetWorld(this);
        SwapObjects(index, m_ActiveObjectCount);
        ++m_ActiveObjectCount;

        if (ppObject)
            *ppObject = pObject.Detach();
    }
    catch (const Gem::GemError &e)
    {
        return e.Result();
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }

    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
CWorldObject *CWorld::FindObject(XWorldObject *pObject) const
{
    if (!pObject)
        return nullptr;
    CWorldObject *pImpl = static_cast<CWorldObject *>(pObject);
    const size_t index = pImpl->GetWorldIndex();
    if (index >= m_WorldObjects.size() || m_WorldObjects[index].Get() != pImpl)
        return nullptr;
    return pImpl;
}

//------------------------------------------------------------------------------------------------
void CWorld::SwapObjects(size_t a, size_t b)
{
    if (a == b)
        return;
    std::swap(m_WorldObjects[a], m_WorldObjects[b]);
    m_WorldObjects[a]->SetWorldIndex(a);
    m_WorldObjects[b]->SetWorldIndex(b);
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CWorld::ActivateObject(XWorldObject *pObject)
{
    CWorldObject *pImpl = FindObject(pObject);
    if (!pImpl)
        return Gem::Result::NotFound;

    // Swap it with the first inactive world object and move the boundary past it
    const size_t index = pImpl->GetWorldIndex();
    if (index >= m_ActiveObjectCount)
    {
        SwapObjects(index, m_ActiveObjectCount);
        ++m_ActiveObjectCount;
    }
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CWorld::DeactivateObject(XWorldObject *pObject)
{
    CWorldObject *pImpl = FindObject(pObject);
    if (!pImpl)
        return Gem::Result::NotFound;

    // Swap it with the last active world object and move the boundary before it
    const size_t index = pImpl->GetWorldIndex();
    if (index < m_ActiveObjectCount)
    {
        SwapObjects(index, m_ActiveObjectCount - 1);
        --m_ActiveObjectCount;
    }
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
void CWorld::EraseObject(size_t index)
{
    // Keep the active range contiguous, then move the object to the end and drop it
    if (index < m_ActiveObjectCount)
    {
        SwapObjects(index, m_ActiveObjectCount - 1);
        index = --m_ActiveObjectCount;
    }
    SwapObjects(index, m_WorldObjects.size() - 1);
    ReleaseUniqueName(m_WorldObjects.back());
    m_WorldObjects.back()->ClearWorld();
    m_WorldObjects.pop_back();
}

//------------------------------------------------------------------------------------------------
// The scale, rotation, and translation of an affine matrix (row vectors).  A matrix sheared by
// non-uniform scale under rotation has no exact decomposition; the shear is lost.
static Transform TransformFromMatrix(const Math::FloatMatrix4x4 &m)
{
    Math::FloatVector4 rows[3] = { m[0], m[1], m[2] };
    float scale[3];
    for (int i = 0; i < 3; ++i)
        scale[i] = std::sqrt(Math::DotProduct(rows[i], rows[i]));

    // A mirrored basis gets a negative X scale
    if (Math::DotProduct(Math::CrossProduct(rows[0], rows[1]), rows[2]) < 0.0f)
        scale[0] = -scale[0];

    Math::FloatMatrix4x4 rotation = Math::IdentityMatrix<float, 4, 4>();
    for (int i = 0; i < 3; ++i)
    {
        const float inv = scale[i] != 0.0f ? 1.0f / scale[i] : 0.0f;
        for (int c = 0; c < 3; ++c)
            rotation[i][c] = rows[i][c] * inv;
    }

    Transform t;
    t.Scale       = Math::FloatVector4(scale[0], scale[1], scale[2], 0.0f);
    t.Rotation    = Math::QuaternionFromRotationMatrix(rotation);
    t.Translation = Math::FloatVector4(m[3][0], m[3][1], m[3][2], 1.0f);
    return t;
}

//------------------------------------------------------------------------------------------------
// Moves pNode to be the last child of pParent, with the local transform that keeps the given
// world matrix.
static Gem::Result ReparentKeepingWorld(CSceneNode *pNode, CSceneNode *pParent,
                                        const Math::FloatMatrix4x4 &world)
{
    const Math::FloatMatrix4x4 local = world * Math::AffineInverse(pParent->GetGlobalMatrix());

    Gem::Result result = pNode->MoveUnder(pParent);
    if (Gem::Failed(result))
        return result;

    pNode->SetLocalTransform(TransformFromMatrix(local));
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
Gem::Result CWorld::AttachObject(CWorldObject *pObject, XSceneNode *pParentNode, bool keepWorldTransform)
{
    CSceneNode *pObjectRoot = pObject->GetRoot();
    CSceneNode *pParent = m_pRoot;
    if (pParentNode)
    {
        if (pParentNode->GetEngine() != m_pEngine)
        {
            Canvas::LogError(m_pEngine->GetLogger(), "XWorldObject::Attach: the parent node was created by another engine");
            return Gem::Result::InvalidArg;
        }

        pParent = static_cast<CSceneNode *>(pParentNode);
        CWorldObject *pParentObject = pParent->GetWorldObjectImpl();
        if (!pParentObject || pParentObject->GetWorld() != this)
        {
            Canvas::LogError(m_pEngine->GetLogger(), "XWorldObject::Attach: the parent node is in another world");
            return Gem::Result::InvalidArg;
        }
    }

    // The new parent must be outside the root node's subtree
    for (CSceneNode *pNode = pParent; pNode; pNode = pNode->GetParentNode())
    {
        if (pNode == pObjectRoot)
        {
            Canvas::LogError(m_pEngine->GetLogger(),
                "XWorldObject::Attach: the parent node is in the world object's root node's subtree");
            return Gem::Result::InvalidArg;
        }
    }

    try
    {
        if (keepWorldTransform)
            Gem::ThrowGemError(ReparentKeepingWorld(pObjectRoot, pParent, pObjectRoot->GetGlobalMatrix()));
        else
            Gem::ThrowGemError(pObjectRoot->MoveUnder(pParent));
    }
    catch (const Gem::GemError &e)
    {
        return e.Result();
    }

    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CWorld::RemoveWorldObject(XWorldObject *pObject)
{
    CWorldObject *pImpl = FindObject(pObject);
    if (!pImpl)
        return Gem::Result::NotFound;

    try
    {
        // Find the world objects attached to the removed world object's nodes, which are its root
        // node and the nodes below it down to other root nodes.  Their world matrices are taken
        // before any node moves.
        struct Attached { Gem::TGemPtr<CWorldObject> pObject; Math::FloatMatrix4x4 world; bool wasPending; };
        std::vector<Attached> attached;
        std::vector<XSceneNode *> stack;

        stack.push_back(pImpl->GetRoot());
        while (!stack.empty())
        {
            XSceneNode *pNode = stack.back();
            stack.pop_back();
            for (XSceneNode *pChild = pNode->GetFirstChild(); pChild; pChild = pNode->GetNextChild(pChild))
            {
                CSceneNode *pChildNode = static_cast<CSceneNode *>(pChild);
                CWorldObject *pAttached = pChildNode->IsObjectRoot() ? pChildNode->GetWorldObjectImpl() : nullptr;
                if (pAttached && pAttached->GetWorld() == this)
                    attached.push_back({ pAttached, pChild->GetGlobalMatrix(), pAttached->IsRemovalPending() });
                else
                    stack.push_back(pChild);
            }
        }

        // Take the removed world object's root node out of the graph, then attach each attached
        // world object to the node the removal detached from, due for removal.  Moving its root
        // node clears the flag, so it is set after the move.  A world object already due for
        // removal has its event queued already.
        CSceneNode *pObjectRoot = pImpl->GetRoot();
        CSceneNode *pDetachedFrom = pObjectRoot->GetParentNode();
        if (!pDetachedFrom)
            pDetachedFrom = m_pRoot;
        pObjectRoot->Unlink();

        for (Attached &entry : attached)
        {
            Gem::ThrowGemError(ReparentKeepingWorld(entry.pObject->GetRoot(), pDetachedFrom, entry.world));
            entry.pObject->SetRemovalPending(true);
            if (!entry.wasPending)
                m_PendingEvents.push_back({ PendingEventType::ParentRemoved, entry.pObject });
        }

        EraseObject(pImpl->GetWorldIndex());
    }
    catch (const Gem::GemError &e)
    {
        return e.Result();
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }

    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
// Erases pObject's unique-name entry, if it has one, and clears its pointer to the entry's string.
void CWorld::ReleaseUniqueName(CWorldObject *pObject)
{
    if (!FindObject(pObject))
    {
        Canvas::LogError(m_pEngine->GetLogger(),
            "CWorld::ReleaseUniqueName: the world object is not one of this world's world objects");
        return;
    }

    const std::string *pName = pObject->GetUniqueNamePtr();
    if (!pName)
        return;

    auto it = m_UniqueNames.find(std::string_view(*pName));
    if (it == m_UniqueNames.end() || it->second != pObject)
    {
        Canvas::LogError(m_pEngine->GetLogger(),
            "CWorld::ReleaseUniqueName: unique name '%s' is not this world object's entry", pName->c_str());
        return;
    }

    m_UniqueNames.erase(it);
    pObject->SetUniqueNamePtr(nullptr);
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CWorld::SetUniqueName(XWorldObject *pObject, const char *uniqueName)
{
    CWorldObject *pImpl = FindObject(pObject);
    if (!pImpl)
        return Gem::Result::NotFound;
    if (uniqueName && !*uniqueName)
        return Gem::Result::InvalidArg;

    const std::string *pCurrent = pImpl->GetUniqueNamePtr();
    if (uniqueName && pCurrent && *pCurrent == uniqueName)
        return Gem::Result::Success;

    // Claiming the new unique name is the only step that can fail, so it comes before the
    // current one is released
    const std::string *pNew = nullptr;
    if (uniqueName)
    {
        if (m_UniqueNames.find(std::string_view(uniqueName)) != m_UniqueNames.end())
        {
            const char *name = pObject->GetName();
            Canvas::LogError(m_pEngine->GetLogger(),
                "XWorld::SetUniqueName: '%s' is already the unique name of another world object; "
                "world object '%s' keeps its unique name", uniqueName, name ? name : "");
            return Gem::Result::AlreadyExists;
        }

        try
        {
            pNew = &m_UniqueNames.emplace(uniqueName, pImpl).first->first;
        }
        catch (const std::bad_alloc &)
        {
            return Gem::Result::OutOfMemory;
        }
    }

    ReleaseUniqueName(pImpl);
    pImpl->SetUniqueNamePtr(pNew);

    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(XWorldObject *) CWorld::FindObject(const char *uniqueName)
{
    if (!uniqueName)
        return nullptr;
    auto it = m_UniqueNames.find(std::string_view(uniqueName));
    return it != m_UniqueNames.end() ? it->second : nullptr;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CWorld::EmplaceUIGraph(XUIGraph **ppGraph)
{
    if (ppGraph)
        *ppGraph = nullptr;

    try
    {
        Gem::TGemPtr<XUIGraph> pGraph;
        Gem::ThrowGemError(static_cast<CEngine *>(m_pEngine)->CreateObject<CUIGraph>(&pGraph, "UIGraph", m_pDevice.Get()));
        static_cast<CUIGraph *>(pGraph.Get())->SetCallbackThread(m_CallbackThread);
        m_UIGraphs.push_back(pGraph);
        if (ppGraph)
            *ppGraph = pGraph.Detach();
    }
    catch (const Gem::GemError &e)
    {
        return e.Result();
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }

    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CWorld::RemoveUIGraph(XUIGraph *pGraph)
{
    auto it = std::find_if(m_UIGraphs.begin(), m_UIGraphs.end(),
        [pGraph](const Gem::TGemPtr<XUIGraph> &p) { return p.Get() == pGraph; });
    if (!pGraph || it == m_UIGraphs.end())
        return Gem::Result::NotFound;

    m_UIGraphs.erase(it);
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
// Raises each pending event, in order.  Events that handlers cause are queued behind the rest
// and raised in the same pass.  A world object due for removal that is no longer in this world
// has no event, and one still due for removal after its handlers return is removed.
Gem::Result CWorld::RaiseEvents()
{
    const CEngine::EventTypeIds &ids = static_cast<CEngine *>(m_pEngine)->GetEventTypeIds();
    Gem::Result result = Gem::Result::Success;
    for (size_t e = 0; Gem::Succeeded(result) && e < m_PendingEvents.size(); ++e)
    {
        PendingEvent event = m_PendingEvents[e];  // A copy, since handlers may queue events
        switch (event.type)
        {
        case PendingEventType::ParentRemoved:
        {
            if (!FindObject(event.pObject.Get()))
                continue;
            Value object = {};
            object.Type = ValueType::ObjectReference;
            object.pObject = event.pObject.Get();
            result = m_EventSource.Raise(ids.ParentRemoved, 1, &object);
            break;
        }
        }
        if (Gem::Failed(result))
            break;

        // A world object the handlers did not move, and that is still in this world,
        // is removed, and the world objects attached to it are due for removal in turn
        if (event.type == PendingEventType::ParentRemoved && event.pObject->IsRemovalPending() &&
            FindObject(event.pObject.Get()))
        {
            result = RemoveWorldObject(event.pObject.Get());
            if (Gem::Failed(result))
                break;
        }
    }
    m_PendingEvents.clear();
    return result;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CWorld::Update(float dtime)
{
    if (std::this_thread::get_id() != m_CallbackThread)
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XWorld::Update: called from a thread other than the world's callback thread");
        return Gem::Result::WrongThread;
    }

    if (m_Updating)
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XWorld::Update: called from inside XWorld::Update");
        return Gem::Result::Unavailable;
    }

    // Held for the update, since a handler may release the world's last reference
    Gem::TGemPtr<XWorld> pThis = this;
    m_Updating = true;
    Gem::Result result = UpdateContents(dtime);
    m_Updating = false;
    return result;
}

//------------------------------------------------------------------------------------------------
Gem::Result CWorld::UpdateContents(float dtime)
{
    Gem::Result result = RaiseEvents();
    if (Gem::Failed(result))
        return result;

    // Releasing expired handlers runs app code, so it waits until the walks are done
    CExpiredHandlerRelease release;
    for (size_t i = 0; Gem::Succeeded(result) && i < m_ActiveObjectCount; ++i)
    {
        m_WorldObjects[i]->GetEventSource().CollectExpiredHandlers(release);
        result = m_WorldObjects[i]->Update(dtime);
    }
    for (size_t i = 0; Gem::Succeeded(result) && i < m_UIGraphs.size(); ++i)
        result = static_cast<CUIGraph *>(m_UIGraphs[i].Get())->UpdateNodes(release);
    m_EventSource.CollectExpiredHandlers(release);

    release.Release();
    return result;
}

}