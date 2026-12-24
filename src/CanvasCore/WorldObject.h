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
    std::vector<CSceneNode *> m_Nodes;              // Weak pointers, parents first; node 0 is the root node
    std::vector<Gem::TGemPtr<XSceneElement>> m_Elements;   // The elements on its nodes, in the order made
    Gem::TGemPtr<XAnimationController> m_pAnimationController;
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

    // Makes the object with its root node, node 0, which it keeps for its whole life: a node
    // named rootName, with no parent, no children, and no elements, that belongs to the object.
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
    // destruction: releases its elements, its animation controller, and its root node, and with
    // it the object's nodes, and drops its scene graph and unique name.  Using the object
    // afterward is undefined.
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

    // Updates the object: its animation controller, then the elements on its nodes, node by
    // node.  Called by the scene graph for each of its active world objects.
    Gem::Result Update(float dtime);

    // Appending a node, for the node that makes it: ReserveNode makes room, which may fail, and
    // AppendReservedNode, which cannot, gives pNode the next index.
    Gem::Result ReserveNode();
    void AppendReservedNode(CSceneNode *pNode);

    // The object's list of the elements on its nodes, for the nodes: ReserveElement makes room,
    // throwing std::bad_alloc, AppendReservedElement adds pElement, and EraseElement takes it out.
    void ReserveElement() { m_Elements.reserve(m_Elements.size() + 1); } // throw(std::bad_alloc)
    void AppendReservedElement(XSceneElement *pElement) { m_Elements.push_back(pElement); }
    void EraseElement(XSceneElement *pElement);

    // The controller that instantiation makes for an instance of a template with clips.
    void SetAnimationController(XAnimationController *pController) { m_pAnimationController = pController; }

public: // XWorldObject methods
    GEMMETHOD_(XWorld *, GetWorld)() final;
    GEMMETHOD_(XSceneNode *, GetRootSceneNode)() final { return m_pRootNode.Get(); }
    GEMMETHOD_(uint32_t, GetNodeCount)() final { return static_cast<uint32_t>(m_Nodes.size()); }
    GEMMETHOD_(uint32_t, FindNode)(_In_opt_z_ const char *name) final;
    GEMMETHOD_(const char *, GetNodeName)(uint32_t node) final;
    GEMMETHOD_(uint32_t, GetNodeParent)(uint32_t node) final;
    GEMMETHOD_(const Transform &, GetNodeTransform)(uint32_t node) final;
    GEMMETHOD_(void, SetNodeTransform)(uint32_t node, const Transform &transform) final;
    GEMMETHOD_(const Math::FloatMatrix4x4, GetNodeGlobalMatrix)(uint32_t node) final;
    GEMMETHOD(AppendNode)(uint32_t parent, _In_opt_z_ const char *name, const Transform &transform, _Out_opt_ uint32_t *pNode) final;
    GEMMETHOD(EmplaceCamera)(const CameraDesc &desc, uint32_t node, _In_opt_z_ const char *name, _Out_opt_ XCamera **ppCamera) final;
    GEMMETHOD(EmplaceLight)(const LightDesc &desc, uint32_t node, _In_opt_z_ const char *name, _Out_opt_ XLight **ppLight) final;
    GEMMETHOD(EmplaceMeshInstance)(_In_opt_ XGfxMeshData *pMeshData, uint32_t node, _In_opt_z_ const char *name, _Out_opt_ XMeshInstance **ppMeshInstance) final;
    GEMMETHOD(RemoveSceneElement)(_In_ XSceneElement *pElement) final;
    GEMMETHOD_(uint32_t, GetElementCount)() final { return static_cast<uint32_t>(m_Elements.size()); }
    GEMMETHOD_(XSceneElement *, GetElement)(uint32_t index) final;
    GEMMETHOD_(XAnimationController *, GetAnimationController)() final { return m_pAnimationController.Get(); }
    GEMMETHOD(Move)(_In_opt_ XWorldObject *pObject, uint32_t node, bool keepWorldTransform) final;
    GEMMETHOD_(void, GetParent)(_Out_opt_ XWorldObject **ppObject, _Out_opt_ uint32_t *pNode) final;
    GEMMETHOD_(const char *, GetUniqueName)() final { return m_pUniqueName ? m_pUniqueName->c_str() : nullptr; }

    // The root node as its implementation type.
    CSceneNode *GetRoot() const { return m_pRootNode.Get(); }

    // Node node, or nullptr, after logging an error naming method, when node is not one of the
    // object's nodes.
    CANVAS_API CSceneNode *GetNodeImpl(uint32_t node, const char *method) const;

private:
    // Node node for an element Emplace method, or nullptr after logging; clears *ppElement.
    template<class TElement>
    CSceneNode *GetEmplaceNode(uint32_t node, const char *method, TElement **ppElement)
    {
        if (ppElement)
            *ppElement = nullptr;
        return GetNodeImpl(node, method);
    }
};

}
