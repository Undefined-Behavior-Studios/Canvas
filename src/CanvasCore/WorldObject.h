//================================================================================================
// WorldObject
//================================================================================================

#pragma once

#include "Engine.h"
#include "EventSource.h"
#include "SceneGraph.h"

namespace Canvas
{

class CSceneGraph;

//------------------------------------------------------------------------------------------------
class CWorldObject :
    public TObject<XWorldObject>
{
    CSceneGraph *m_pSceneGraph = nullptr;           // Weak pointer; set by the scene graph, cleared by Delete
    Gem::TGemPtr<CSceneNode> m_pRootNode;           // The root node refers back to this object weakly
    size_t m_WorldIndex = 0;
    const std::string *m_pUniqueName = nullptr;     // Points at its scene graph's copy, in its unique-name map
    bool m_RemovalPending = false;
    bool m_Queued = false;
    Gem::TAggregate<TEventSource<CWorldObject>, CWorldObject> m_EventSource;

public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XObject)
        GEM_INTERFACE_ENTRY(XWorldObject)
        GEM_INTERFACE_ENTRY_AGGREGATE(XEventSource, &m_EventSource)
    END_GEM_INTERFACE_MAP()

    // Makes the object with its root node, which it keeps for its whole life: a node named
    // rootName, with no parent, no children, and no elements, that belongs to the object.
    CWorldObject(XEngine *pEngine, _In_opt_z_ const char *rootName);

    void Initialize() {}
    void Uninitialize();

    // The object's event source, and what it asks of the object.  A world object has its scene
    // graph's callback thread, and raises events while it is active.
    TEventSource<CWorldObject> &GetEventSource() { return m_EventSource; }
    bool HasCallbackThread() const { return m_pSceneGraph != nullptr; }
    bool IsOnCallbackThread() const;
    bool CanRaiseEvents() const;

    // Set by the scene graph that makes the object.
    void SetSceneGraph(CSceneGraph *pSceneGraph) { m_pSceneGraph = pSceneGraph; }
    CSceneGraph *GetSceneGraphImpl() const { return m_pSceneGraph; }

    // Deletes the object's contents, for its scene graph's deletion point or its world's
    // destruction: releases its root node, and with it the object's nodes, and drops its scene
    // graph and unique name.  Using the object afterward is undefined.
    void Delete();

    // Whether the object is active in its world: active, and not queued for deletion.  An
    // inactive object is not updated, not drawn, and raises no events.
    bool IsActive() const;

    // Whether the object is in its world's deletion queue.  Set by the world, and never cleared.
    bool IsQueued() const { return m_Queued; }
    void SetQueued() { m_Queued = true; }

    // Whether the object is due for removal: the world object it was attached to was removed,
    // and its world removes it at its next Update unless the object is moved first.
    // Set by the world, and cleared by any move of the object's root node.
    bool IsRemovalPending() const { return m_RemovalPending; }
    void SetRemovalPending(bool pending) { m_RemovalPending = pending; }

    // The unique name, which its world stores and sets; nullptr when the object has none.
    const std::string *GetUniqueNamePtr() const { return m_pUniqueName; }
    void SetUniqueNamePtr(const std::string *pName) { m_pUniqueName = pName; }

    // The object's position in its world's collection, kept by the world.
    size_t GetWorldIndex() const { return m_WorldIndex; }
    void SetWorldIndex(size_t index) { m_WorldIndex = index; }

    // Updates the object's nodes: each node's animation controller, then the elements on it.
    // Called by the world for each of its active world objects.
    Gem::Result Update(float dtime);

public: // XWorldObject methods
    GEMMETHOD_(XWorld *, GetWorld)() final;
    GEMMETHOD_(XSceneNode *, GetRootNode)() final { return m_pRootNode.Get(); }
    GEMMETHOD_(XSceneNode *, FindNode)(_In_opt_z_ const char *name) final;
    GEMMETHOD(Attach)(_In_ XSceneNode *pParent, bool keepWorldTransform) final;
    GEMMETHOD(AttachToWorld)(bool keepWorldTransform) final;
    GEMMETHOD_(const char *, GetUniqueName)() final { return m_pUniqueName ? m_pUniqueName->c_str() : nullptr; }

    // The root node as its implementation type.
    CSceneNode *GetRoot() const { return m_pRootNode.Get(); }
};

}
