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
    Gem::TGemPtr<XGfxDevice> m_pDevice;             // The device of the model it instantiates, if any
    bool m_RemovalPending = false;
    Gem::TAggregate<TEventSource<CWorldObject>, CWorldObject> m_EventSource;

public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XObject)
        GEM_INTERFACE_ENTRY(XWorldObject)
        GEM_INTERFACE_ENTRY_AGGREGATE(XEventSource, &m_EventSource)
    END_GEM_INTERFACE_MAP()

    explicit CWorldObject(XEngine *pEngine);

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

    // The instance of a model the object is created as: its root node, and the device that holds
    // the model's GPU resources.
    void SetInstance(CSceneNode *pRootNode, XGfxDevice *pDevice);

    // The device whose GPU resources the object's nodes draw with, or nullptr when it is not an
    // instance of a model.
    XGfxDevice *GetDevice() const { return m_pDevice.Get(); }

    // Updates the object's nodes: each node's animation controller, then its bound elements.
    // Called by the world for each of its active world objects.
    Gem::Result Update(float dtime);

public: // XWorldObject methods
    GEMMETHOD_(XWorld *, GetWorld)() final;
    GEMMETHOD_(XSceneNode *, GetRootNode)() final { return m_pRootNode.Get(); }
    GEMMETHOD(SetRootNode)(_In_opt_ XSceneNode *pNode) final;
    GEMMETHOD_(XSceneNode *, FindNode)(_In_opt_z_ const char *name) final;
    GEMMETHOD(Attach)(_In_ XSceneNode *pParent, bool keepWorldTransform) final;
    GEMMETHOD(Detach)() final;
    GEMMETHOD_(const char *, GetUniqueName)() final { return m_pUniqueName ? m_pUniqueName->c_str() : nullptr; }

    // The root node as its implementation type, or nullptr when there is none.
    CSceneNode *GetRoot() const { return m_pRootNode.Get(); }
};

}
