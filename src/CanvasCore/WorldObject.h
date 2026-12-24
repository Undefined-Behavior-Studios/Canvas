//================================================================================================
// WorldObject
//
// A world object keeps its nodes' names, parents, local transforms, and global matrices in
// arrays, parents first.  A node's global matrix is its local matrix times its parent's global
// matrix (row vectors), and node 0's parent is the node the world object is attached to.
// ComposeTransforms brings the global matrices up to date in one pass, parents first, composing
// the world object it is attached to first.
//================================================================================================

#pragma once

#include "Engine.h"
#include "EventSource.h"
#include "SceneChangeTracker.h"
#include "SceneElement.h"

namespace Canvas
{

class CSceneGraph;
class CSkeletonInstance;

//------------------------------------------------------------------------------------------------
class CWorldObject :
    public TObject<XWorldObject>
{
    // An element on one of the object's nodes, which the object retains
    struct ElementEntry
    {
        Gem::TGemPtr<XSceneElement> pElement;
        CSceneElementLink *pLink = nullptr; // Weak pointer: the element, as its link
    };

    CSceneGraph *m_pSceneGraph = nullptr;           // Weak pointer; set by the scene graph, cleared by Delete

    // The nodes, parents first; node 0 is the root node.  A node's composed state is its global
    // matrix and the compose pass that last changed it, which the world objects attached to it
    // compare against.  Dirty nodes have a local transform, or an ancestor's in the object,
    // that changed since its global matrix was composed; m_FirstDirty is the first of them, or
    // InvalidIndex when none is.  Names are in a deque, which keeps each in place as nodes are
    // appended.
    std::deque<std::optional<std::string>> m_NodeNames;
    std::vector<uint32_t> m_NodeParents;            // InvalidIndex for node 0
    std::vector<Transform> m_NodeTransforms;
    std::vector<Math::FloatMatrix4x4> m_NodeGlobals;
    std::vector<uint64_t> m_NodeComposedAt;
    std::vector<uint8_t> m_NodeDirty;
    std::vector<SceneNodeTracking> m_NodeTracking;
    uint32_t m_FirstDirty = 0;
    uint64_t m_ComposeCount = 0;

    // The world object this one is attached to, the node it is attached to, and the compose pass
    // that changed that node when this one last composed; and the world objects attached to this
    // one's nodes, in the order they were attached.  All weak: the scene graph retains them.
    CWorldObject *m_pParentObject = nullptr;
    uint32_t m_ParentNode = 0;
    uint64_t m_ParentComposedAt = UINT64_MAX;
    std::vector<CWorldObject *> m_AttachedObjects;

    std::vector<ElementEntry> m_Elements;           // In the order made
    Gem::TGemPtr<XAnimationController> m_pAnimationController;
    size_t m_WorldIndex = 0;
    const std::string *m_pUniqueName = nullptr;     // Points at its scene graph's copy, in its unique-name map
    bool m_RemovalPending = false;
    bool m_Queued = false;
    Gem::TAggregate<TEventSource<CWorldObject>, CWorldObject> m_EventSource;

    void MarkDirty(uint32_t node)
    {
        m_NodeDirty[node] = 1;
        if (m_FirstDirty == InvalidIndex || node < m_FirstDirty)
            m_FirstDirty = node;
    }

    // The entry of pElement, or m_Elements.end().
    std::vector<ElementEntry>::iterator FindElement(XSceneElement *pElement);

    // Puts pElement, an element on no node, on node node, which must be one of the object's
    // nodes.  The object retains it.
    Gem::Result AddElement(XSceneElement *pElement, CSceneElementLink *pLink, uint32_t node);

public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XObject)
        GEM_INTERFACE_ENTRY(XWorldObject)
        GEM_INTERFACE_ENTRY_AGGREGATE(XEventSource, &m_EventSource)
    END_GEM_INTERFACE_MAP()

    // Makes the object with its root node, node 0, which it keeps for its whole life: a node
    // named rootName, with the identity transform and no elements.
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
    // destruction: takes its elements off its nodes and releases them, releases its animation
    // controller, detaches it from the world object it is attached to and the world objects
    // attached to it from it, and drops its nodes, its scene graph, and its unique name.  Using
    // the object afterward is undefined.
    void Delete();

    // Whether the object is active in its world: active, and not queued for deletion.  An
    // inactive object is not updated, not drawn, and raises no events.
    bool IsActive() const;

    // Whether the object is in its world's deletion queue.  Set by the world, and never cleared.
    bool IsQueued() const { return m_Queued; }
    void SetQueued() { m_Queued = true; }

    // Whether the object is due for removal: the world object it was attached to was removed,
    // and its world removes it at its next Update unless the object is moved first.
    // Set by the world, and cleared by any move of the object.
    bool IsRemovalPending() const { return m_RemovalPending; }
    void SetRemovalPending(bool pending) { m_RemovalPending = pending; }

    // The unique name, which its world stores and sets; nullptr when the object has none.
    const std::string *GetUniqueNamePtr() const { return m_pUniqueName; }
    void SetUniqueNamePtr(const std::string *pName) { m_pUniqueName = pName; }

    // The object's position in its world's collection, kept by the world.
    size_t GetWorldIndex() const { return m_WorldIndex; }
    void SetWorldIndex(size_t index) { m_WorldIndex = index; }

    // Updates the object: its animation controller, then the elements on its nodes, in the
    // order they were made.  Called by the scene graph for each of its active world objects.
    Gem::Result Update(float dtime);

    // The world object this one is attached to and the node it is attached to: nullptr and 0 at
    // the top level.  The world objects attached to this one's nodes.
    CWorldObject *GetParentObject() const { return m_pParentObject; }
    uint32_t GetParentNode() const { return m_ParentNode; }
    const std::vector<CWorldObject *> &GetAttachedObjects() const { return m_AttachedObjects; }

    // Attaches the object to node node of pParent, or to the top level when pParent is nullptr,
    // for the scene graph, which checks the move first.  Throws std::bad_alloc, and changes
    // nothing, when pParent cannot list the object.
    void AttachTo(CWorldObject *pParent, uint32_t node);

    // Brings the global matrices of the object's nodes up to date, first those of the world
    // objects it is attached to, and reports each tracked node whose global matrix it changes to
    // its change tracker.
    void ComposeTransforms();

    // The composed global matrix of node node, which must be one of the object's nodes.
    const Math::FloatMatrix4x4 &GetComposedGlobalMatrix(uint32_t node)
    {
        ComposeTransforms();
        return m_NodeGlobals[node];
    }

    // The change tracking state of node node, which must be one of the object's nodes, for its
    // change tracker.
    SceneNodeTracking &GetNodeTracking(uint32_t node) { return m_NodeTracking[node]; }

    // Reports node node, which must be one of the object's nodes, to its change tracker, if it
    // has one.  Called when an element is put on it, and by its elements when their bounds
    // change.
    void NotifyNodeChanged(uint32_t node)
    {
        if (SceneChangeTracker *pTracker = m_NodeTracking[node].pTracker)
            pTracker->NotifyChanged(this, node);
    }

    // The elements on the object's nodes, for its scene graph's structure listener.
    uint32_t GetElementCountImpl() const { return static_cast<uint32_t>(m_Elements.size()); }
    XSceneElement *GetElementImpl(uint32_t index) const { return m_Elements[index].pElement.Get(); }
    uint32_t GetElementNode(uint32_t index) const { return m_Elements[index].pLink->GetNodeIndex(); }

    // Puts pSkeleton on node node, for template instantiation.
    Gem::Result AddSkeletonInstance(CSkeletonInstance *pSkeleton, uint32_t node);

    // The controller that instantiation makes for an instance of a template with clips.
    void SetAnimationController(XAnimationController *pController) { m_pAnimationController = pController; }

    // Whether node is one of the object's nodes.  When it is not, logs an error naming method.
    bool CheckNode(uint32_t node, const char *method) const;

public: // XWorldObject methods
    GEMMETHOD_(XSceneGraph *, GetSceneGraph)() final;
    GEMMETHOD_(uint32_t, GetNodeCount)() final { return static_cast<uint32_t>(m_NodeParents.size()); }
    GEMMETHOD_(uint32_t, FindNode)(_In_opt_z_ const char *name) final;
    GEMMETHOD_(const char *, GetNodeName)(uint32_t node) final;
    GEMMETHOD_(uint32_t, GetNodeParent)(uint32_t node) final;
    GEMMETHOD_(Transform, GetNodeTransform)(uint32_t node) final;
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
};

}
