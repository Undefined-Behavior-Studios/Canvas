//================================================================================================
// WorldObject
//================================================================================================

#pragma once

#include "Engine.h"
#include "EventSource.h"
#include "SceneGraph.h"

namespace Canvas
{

class CWorld;

//------------------------------------------------------------------------------------------------
class CWorldObject :
    public TObject<XWorldObject>
{
    CWorld *m_pWorld = nullptr;                     // Weak pointer; set and cleared by the world
    Gem::TGemPtr<CSceneNode> m_pRootNode;           // The root node refers back to this object weakly
    size_t m_WorldIndex = 0;
    const std::string *m_pUniqueName = nullptr;     // Points at its world's copy, in the world's unique-name map
    bool m_RemovalPending = false;
    Gem::TAggregate<TEventSource<CWorldObject>, CWorldObject> m_EventSource;

public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XObject)
        GEM_INTERFACE_ENTRY(XWorldObject)
        GEM_INTERFACE_ENTRY_AGGREGATE(XEventSource, &m_EventSource)
    END_GEM_INTERFACE_MAP()

    // Makes the object with its root node: a node in pScope, the scope of its world's nodes,
    // named rootName, with no parent, no children, and no elements, which it keeps for its whole life.
    CWorldObject(XEngine *pEngine, const std::shared_ptr<NodeScope> &pScope, _In_opt_z_ const char *rootName);

    void Initialize() {}
    void Uninitialize();

    // The object's event source, and what it asks of the object.  A world object in a world has
    // its world's callback thread, and raises events while it is active.
    TEventSource<CWorldObject> &GetEventSource() { return m_EventSource; }
    bool HasCallbackThread() const { return m_pWorld != nullptr; }
    bool IsOnCallbackThread() const;
    bool CanRaiseEvents() const;

    // Set by the world that makes the object, and cleared when it leaves that world, by
    // RemoveWorldObject or the world's destruction.
    void SetWorld(CWorld *pWorld) { m_pWorld = pWorld; }
    void ClearWorld() { m_pWorld = nullptr; m_pUniqueName = nullptr; m_RemovalPending = false; }

    // Whether the object is due for removal: the world object it was attached to was removed,
    // and its world removes it at its next Update unless the object is moved or detached first.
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
    GEMMETHOD(Detach)() final;
    GEMMETHOD_(const char *, GetUniqueName)() final { return m_pUniqueName ? m_pUniqueName->c_str() : nullptr; }

    // The root node as its implementation type.
    CSceneNode *GetRoot() const { return m_pRootNode.Get(); }
};

}
