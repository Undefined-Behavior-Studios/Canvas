//================================================================================================
// SceneGraph
//================================================================================================

#include "pch.h"

#include "World.h"
#include "WorldObjectTemplate.h"

namespace Canvas
{

namespace
{

// The scale, rotation, and translation of an affine matrix (row vectors).  A matrix sheared by
// non-uniform scale under rotation has no exact decomposition; the shear is lost.
Transform TransformFromMatrix(const Math::FloatMatrix4x4 &m)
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

// Adds to attached the world objects attached to pObject's nodes.
void CollectAttachedObjects(CWorldObject *pObject, std::vector<Gem::TGemPtr<CWorldObject>> &attached)
{
    for (CWorldObject *pAttached : pObject->GetAttachedObjects())
        attached.push_back(pAttached); // throw(std::bad_alloc)
}

} // namespace

//------------------------------------------------------------------------------------------------
CSceneGraph::CSceneGraph(XEngine *pEngine, XGfxDevice *pDevice) :
    TObject(pEngine),
    m_pDevice(pDevice),
    m_Culler(pDevice),
    m_EventSource(this, this, pEngine)
{
}

//------------------------------------------------------------------------------------------------
void CSceneGraph::Initialize()
{
    m_Culler.Initialize(this);
}

//------------------------------------------------------------------------------------------------
void CSceneGraph::Uninitialize()
{
    DeleteContents();
}

//------------------------------------------------------------------------------------------------
void CSceneGraph::DeleteContents()
{
    // Teardown deletes the world's contents and raises no events
    m_DeletionQueue.clear();
    m_EventSource.ClearHandlers();
    while (!m_WorldObjects.empty())
    {
        Gem::TGemPtr<CWorldObject> pObject = m_WorldObjects.back();
        if (m_pStructureListener)
            m_pStructureListener->OnObjectRemoving(pObject);
        DeleteObject(std::move(pObject));
    }
    m_UniqueNames.clear();
    m_ActiveObjectCount = 0;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(XWorld *) CSceneGraph::GetWorld()
{
    return m_pWorld;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CSceneGraph::EmplaceWorldObject(XWorldObjectTemplate *pTemplate, const char *name, XWorldObject **ppObject)
{
    CFunctionSentinel sentinel("XSceneGraph::EmplaceWorldObject", m_pEngine->GetLogger());

    if (ppObject)
        *ppObject = nullptr;

    if (pTemplate && pTemplate->GetEngine() != m_pEngine)
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XSceneGraph::EmplaceWorldObject: the template was created by another engine");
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
            Gem::ThrowGemError(static_cast<CWorldObjectTemplate *>(pTemplate)->Instantiate(pObject));

        // A world object starts at the top level, and active.  Nothing fails once it is in the
        // scene graph.
        m_WorldObjects.reserve(m_WorldObjects.size() + 1); // throw(std::bad_alloc)
        const size_t index = m_WorldObjects.size();
        m_WorldObjects.push_back(pObject);
        pObject->SetWorldIndex(index);
        pObject->SetSceneGraph(this);
        SwapObjects(index, m_ActiveObjectCount);
        ++m_ActiveObjectCount;
        if (m_pStructureListener)
            m_pStructureListener->OnObjectAdded(pObject);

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
CWorldObject *CSceneGraph::FindObject(XWorldObject *pObject) const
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
void CSceneGraph::SwapObjects(size_t a, size_t b)
{
    if (a == b)
        return;
    std::swap(m_WorldObjects[a], m_WorldObjects[b]);
    m_WorldObjects[a]->SetWorldIndex(a);
    m_WorldObjects[b]->SetWorldIndex(b);
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CSceneGraph::ActivateObject(XWorldObject *pObject)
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
GEMMETHODIMP CSceneGraph::DeactivateObject(XWorldObject *pObject)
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
void CSceneGraph::EraseObject(size_t index)
{
    // Keep the active range contiguous, then move the object to the end and drop it
    if (index < m_ActiveObjectCount)
    {
        SwapObjects(index, m_ActiveObjectCount - 1);
        index = --m_ActiveObjectCount;
    }
    SwapObjects(index, m_WorldObjects.size() - 1);
    ReleaseUniqueName(m_WorldObjects.back());
    m_WorldObjects.pop_back();
}

//------------------------------------------------------------------------------------------------
Gem::Result CSceneGraph::AttachObject(CWorldObject *pObject, CWorldObject *pParentObject, uint32_t node, bool keepWorldTransform)
{
    if (pParentObject->GetSceneGraphImpl() != this)
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XWorldObject::Attach: the world object is in another scene graph");
        return Gem::Result::InvalidArg;
    }
    if (!pParentObject->CheckNode(node, "Attach"))
        return Gem::Result::InvalidArg;

    // The new parent is neither the world object nor a world object attached to it
    for (CWorldObject *pAbove = pParentObject; pAbove; pAbove = pAbove->GetParentObject())
    {
        if (pAbove == pObject)
        {
            Canvas::LogError(m_pEngine->GetLogger(),
                "XWorldObject::Attach: the world object is this one or attached to it");
            return Gem::Result::InvalidArg;
        }
    }

    // The local transform that keeps the root node's world matrix
    Transform local = pObject->GetNodeTransform(0);
    if (keepWorldTransform)
    {
        const Math::FloatMatrix4x4 parentGlobal = pParentObject->GetComposedGlobalMatrix(node);
        local = TransformFromMatrix(pObject->GetComposedGlobalMatrix(0) * Math::AffineInverse(parentGlobal));
    }

    try
    {
        pObject->AttachTo(pParentObject, node); // throw(std::bad_alloc)
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }
    pObject->SetRemovalPending(false);
    if (keepWorldTransform)
        pObject->SetNodeTransform(0, local);
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
void CSceneGraph::DetachObject(CWorldObject *pObject, bool keepWorldTransform)
{
    // The local transform that keeps the root node's world matrix
    const Transform local = keepWorldTransform
        ? TransformFromMatrix(pObject->GetComposedGlobalMatrix(0))
        : pObject->GetNodeTransform(0);

    pObject->AttachTo(nullptr, 0); // allocates only to attach to a world object
    pObject->SetRemovalPending(false);
    if (keepWorldTransform)
        pObject->SetNodeTransform(0, local);
}

//------------------------------------------------------------------------------------------------
void CSceneGraph::ComposeTransforms()
{
    for (const Gem::TGemPtr<CWorldObject> &pObject : m_WorldObjects)
        pObject->ComposeTransforms();
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CSceneGraph::RemoveWorldObject(XWorldObject *pObject)
{
    CWorldObject *pImpl = FindObject(pObject);
    if (!pImpl)
        return Gem::Result::NotFound;
    if (pImpl->IsQueued())
        return Gem::Result::Success;

    try
    {
        m_DeletionQueue.push_back(pImpl);
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }
    pImpl->SetQueued();
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
void CSceneGraph::DeleteObject(Gem::TGemPtr<CWorldObject> pObject)
{
    EraseObject(pObject->GetWorldIndex());

#ifndef NDEBUG
    if (const unsigned long others = OtherReferences(pObject, 1))
        Canvas::LogWarn(m_pEngine->GetLogger(), "XSceneGraph: world object '%s' is deleted while %lu other references retain it; using it is undefined",
            pObject->GetName() ? pObject->GetName() : "", others);
#endif

    pObject->Delete();
}

//------------------------------------------------------------------------------------------------
// Erases pObject's unique-name entry, if it has one, and clears its pointer to the entry's string.
void CSceneGraph::ReleaseUniqueName(CWorldObject *pObject)
{
    if (!FindObject(pObject))
    {
        Canvas::LogError(m_pEngine->GetLogger(),
            "CSceneGraph::ReleaseUniqueName: the world object is not one of this scene graph's world objects");
        return;
    }

    const std::string *pName = pObject->GetUniqueNamePtr();
    if (!pName)
        return;

    auto it = m_UniqueNames.find(std::string_view(*pName));
    if (it == m_UniqueNames.end() || it->second != pObject)
    {
        Canvas::LogError(m_pEngine->GetLogger(),
            "CSceneGraph::ReleaseUniqueName: unique name '%s' is not this world object's entry", pName->c_str());
        return;
    }

    m_UniqueNames.erase(it);
    pObject->SetUniqueNamePtr(nullptr);
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CSceneGraph::SetUniqueName(XWorldObject *pObject, const char *uniqueName)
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
                "XSceneGraph::SetUniqueName: '%s' is already the unique name of another world object; "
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
GEMMETHODIMP_(XWorldObject *) CSceneGraph::FindObject(const char *uniqueName)
{
    if (!uniqueName)
        return nullptr;
    auto it = m_UniqueNames.find(std::string_view(uniqueName));
    return it != m_UniqueNames.end() ? it->second : nullptr;
}

//------------------------------------------------------------------------------------------------
Gem::Result CSceneGraph::DeleteQueuedObjects()
{
    if (m_DeletionQueue.empty())
        return Gem::Result::Success;

    const CEngine::EventTypeIds &ids = static_cast<CEngine *>(m_pEngine)->GetEventTypeIds();
    auto raise = [&](EventTypeId type, CWorldObject *pObject)
    {
        Value object = {};
        object.Type = ValueType::ObjectReference;
        object.pObject = pObject;
        return m_EventSource.Raise(type, 1, &object);
    };

    try
    {
        // What the handlers queue goes through the same steps, so the steps repeat until a pass
        // finds nothing new.  due holds the world objects ParentRemoved was raised for.
        std::vector<Gem::TGemPtr<CWorldObject>> due;
        size_t announced = 0;
        for (;;)
        {
            // 1. Attachment.  A world object attached to a queued one is due for removal, and
            // one its handlers leave attached to a queued one is queued, which makes the world
            // objects attached to it due in turn.
            bool attaching = false;
            for (;;)
            {
                std::vector<Gem::TGemPtr<CWorldObject>> attached;
                for (size_t q = 0; q < m_DeletionQueue.size(); ++q)
                    CollectAttachedObjects(m_DeletionQueue[q], attached);

                std::vector<Gem::TGemPtr<CWorldObject>> newlyDue;
                bool queuedLeftover = false;
                for (const Gem::TGemPtr<CWorldObject> &pAttached : attached)
                {
                    if (pAttached->IsQueued())
                        continue;
                    if (std::find(due.begin(), due.end(), pAttached) != due.end())
                    {
                        Gem::ThrowGemError(RemoveWorldObject(pAttached));
                        queuedLeftover = true;
                    }
                    else if (std::find(newlyDue.begin(), newlyDue.end(), pAttached) == newlyDue.end())
                        newlyDue.push_back(pAttached);
                }
                if (newlyDue.empty() && !queuedLeftover)
                    break;
                attaching = true;

                due.reserve(due.size() + newlyDue.size());
                for (const Gem::TGemPtr<CWorldObject> &pDue : newlyDue)
                {
                    pDue->SetRemovalPending(true);
                    due.push_back(pDue);
                }
                for (const Gem::TGemPtr<CWorldObject> &pDue : newlyDue)
                {
                    if (pDue->IsQueued())
                        continue;
                    Gem::ThrowGemError(raise(ids.ParentRemoved, pDue));

                    // Moving it clears the flag
                    if (pDue->IsRemovalPending() && !pDue->IsQueued())
                        Gem::ThrowGemError(RemoveWorldObject(pDue));
                }
            }

            // 2. Announcement, in the order the world objects were queued.  What its handlers
            // queue goes through attachment first.
            if (!attaching && announced == m_DeletionQueue.size())
                break;
            const size_t queued = m_DeletionQueue.size();
            while (announced < queued)
            {
                Gem::TGemPtr<CWorldObject> pQueued = m_DeletionQueue[announced++];
                Gem::ThrowGemError(raise(ids.ObjectRemoved, pQueued));
            }
        }

        // 3. Deletion.  Each world object leaves the graph first, so that its listener reads
        // none of them deleted.  The world objects due that were moved stay.
        std::vector<Gem::TGemPtr<CWorldObject>> queue;
        queue.swap(m_DeletionQueue);
        if (m_pStructureListener)
        {
            for (const Gem::TGemPtr<CWorldObject> &pQueued : queue)
                m_pStructureListener->OnObjectRemoving(pQueued);
        }
        for (Gem::TGemPtr<CWorldObject> &pQueued : queue)
            DeleteObject(std::move(pQueued));
        for (const Gem::TGemPtr<CWorldObject> &pDue : due)
            pDue->SetRemovalPending(false);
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
Gem::Result CSceneGraph::UpdateObjects(float dtime, CExpiredHandlerRelease &release)
{
    // A world object queued during the update is left as it is
    Gem::Result result = Gem::Result::Success;
    for (size_t i = 0; Gem::Succeeded(result) && i < m_ActiveObjectCount; ++i)
    {
        if (m_WorldObjects[i]->IsQueued())
            continue;
        m_WorldObjects[i]->GetEventSource().CollectExpiredHandlers(release);
        result = m_WorldObjects[i]->Update(dtime);
    }
    m_EventSource.CollectExpiredHandlers(release);
    return result;
}

}
