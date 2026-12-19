//================================================================================================
// SceneGraph
//
// A node's global matrix is its local matrix times its parent's global matrix (row vectors).
//================================================================================================

#pragma once

#include "pch.h"
#include "Engine.h"
#include "Object.h"
#include "SceneChangeTracker.h"

namespace Canvas
{

class CWorldObject;
class CWorld;

//------------------------------------------------------------------------------------------------
// The scope a scene node moves in: one world's nodes, or the nodes of a graph outside any world.
// Each node shares its scope with the nodes it moves among, and a node moves only under a node
// of its own scope.  Shared, so a scope outlives its world while the app holds its nodes.
struct SceneNodeScope
{
};

//------------------------------------------------------------------------------------------------
template<class _Base>
class TSceneElement :
    public TObject<_Base>
{
    XSceneNode *m_pNode = nullptr;

public:
    TSceneElement(XEngine *pEngine) :
        TObject<_Base>(pEngine) {}

public:
    GEMMETHOD(Detach)() final;
    GEMMETHOD_(XSceneNode *, GetAttachedNode)() final;
    GEMMETHOD(NotifyNodeContextChanged)(_In_ XSceneNode *pNode)
    {
        m_pNode = pNode;
        return Gem::Result::Success;
    }

protected:
    // Reports to the attached node's change tracker that this element's bounds changed.
    // Elements call this from every setter that changes GetLocalBounds or what a consumer
    // derives a world-space extent from (e.g. a light's range).
    void NotifyBoundsChanged();

public:
    // Default returns an empty AABB.  Renderable elements (CMeshInstance, ...)
    // override with their node-local vertex envelope.
    // Non-renderable elements -- lights, cameras, ambient -- inherit
    // this default so they contribute nothing to renderable aggregates.
    GEMMETHOD_(Math::AABB, GetLocalBounds)() const
    {
        return Math::AABB{};
    }

    // Default returns an empty AABB.  Elements that affect a bounded
    // region of space (finite-range XLight, XCamera) override with
    // their node-local influence volume.  Infinite-influence elements
    // (directional / ambient lights) and pure-renderable elements
    // (XMeshInstance) inherit this default.
    GEMMETHOD_(Math::AABB, GetLocalInfluenceBounds)() const
    {
        return Math::AABB{};
    }
};

//------------------------------------------------------------------------------------------------
// Which of a scene node's cached transforms are stale.
enum class TransformDirtyFlags : uint32_t
{
    None              = 0,
    LocalMatrix       = 1 << 0,
    GlobalMatrix      = 1 << 1,
    GlobalRotation    = 1 << 2,
    All               = LocalMatrix | GlobalMatrix | GlobalRotation,
};
CANVAS_ENUM_FLAG_OPERATORS(TransformDirtyFlags)

//------------------------------------------------------------------------------------------------
class 
CSceneNode :
    public TObject<XSceneNode>
{
    // Internal wrapper node for intrusive doubly-linked list of children
    struct ChildNode
    {
        Gem::TGemPtr<XSceneNode> m_pNode;
        ChildNode* m_pPrev = nullptr;
        ChildNode* m_pNext = nullptr;
    };

protected:
    CSceneNode *m_pParent = nullptr; // Weak pointer
    ChildNode* m_pFirstChild = nullptr;   // Intrusive doubly-linked list for O(1) insertion anywhere
    ChildNode* m_pLastChild = nullptr;    // Tail pointer for O(1) appending
    std::unordered_map<XSceneNode*, ChildNode*> m_ChildMap;  // For O(1) lookup of wrapper given child pointer
    Transform m_LocalTransform;

    TransformDirtyFlags m_DirtyFlags = TransformDirtyFlags::All;

    Math::FloatMatrix4x4 m_LocalMatrix;
    Math::FloatQuaternion m_GlobalRotation;
    Math::FloatMatrix4x4 m_GlobalMatrix;

    std::vector<Gem::TGemPtr<XSceneElement>> m_Elements;
    Gem::TGemPtr<XAnimationController> m_pAnimationController;

public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XObject)
        GEM_INTERFACE_ENTRY(XSceneNode)
    END_GEM_INTERFACE_MAP()

    CSceneNode(XEngine *pEngine, std::shared_ptr<SceneNodeScope> pScope);

    // Makes a node with no parent in pScope, or, when pScope is null, in a new scope of its own,
    // as the root node of a graph outside any world.  Sets *ppNode to nullptr on failure.
    static Gem::Result Create(XEngine *pEngine, std::shared_ptr<SceneNodeScope> pScope, _In_opt_z_ const char *name, CSceneNode **ppNode);

    void Initialize();
    void Uninitialize();    

public: // XSceneNode methods
    GEMMETHOD(EmplaceChildNode)(_In_opt_z_ const char *name, _Out_opt_ XSceneNode **ppNode) final;
    GEMMETHOD(Move)(_In_opt_ XSceneNode *pNewParent) final;
    GEMMETHOD(MoveBefore)(_In_ XSceneNode *pSibling) final;
    GEMMETHOD(MoveAfter)(_In_ XSceneNode *pSibling) final;
    GEMMETHOD(BindElement)(_In_ XSceneElement *pElement) final;
    GEMMETHOD_(XSceneNode *, GetParent)() final;
    GEMMETHOD_(XSceneNode *, GetFirstChild)() final;
    GEMMETHOD_(XSceneNode *, GetNextChild)(_In_ XSceneNode* pCurrent) final;
    GEMMETHOD_(XSceneNode *, GetPrevChild)(_In_ XSceneNode* pCurrent) final;
    GEMMETHOD_(XSceneNode *, FindChild)(_In_opt_z_ const char *name) final;

    GEMMETHOD_(uint32_t, GetBoundElementCount)() final { return static_cast<uint32_t>(m_Elements.size()); }
    GEMMETHOD_(XSceneElement *, GetBoundElement)(uint32_t index) final { return m_Elements[index].Get(); }
    GEMMETHOD_(XAnimationController *, GetAnimationController)() final { return m_pAnimationController.Get(); }

    GEMMETHOD_(const Transform &, GetLocalTransform)() const final
    {
        return m_LocalTransform;
    }

    GEMMETHOD_(void, SetLocalTransform)(const Transform &transform) final
    {
        m_LocalTransform = transform;
        InvalidateTransforms(TransformDirtyFlags::LocalMatrix | TransformDirtyFlags::GlobalMatrix | TransformDirtyFlags::GlobalRotation);
    }

    GEMMETHOD_(const Math::FloatQuaternion &, GetLocalRotation)() const final
    {
        return m_LocalTransform.Rotation;
    }

    GEMMETHOD_(const Math::FloatVector4 &, GetLocalTranslation)() const final
    {
        return m_LocalTransform.Translation;
    }

    GEMMETHOD_(const Math::FloatVector4 &, GetLocalScale)() const final
    {
        return m_LocalTransform.Scale;
    }

    GEMMETHOD_(void, SetLocalRotation)(const Math::FloatQuaternion &rotation) final
    {
        m_LocalTransform.Rotation = rotation;
        // Rotation affects this node's local matrix and all global transforms
        // Children's global rotation and matrix are affected (but not their local matrices)
        InvalidateTransforms(TransformDirtyFlags::LocalMatrix | TransformDirtyFlags::GlobalMatrix | TransformDirtyFlags::GlobalRotation);
    }

    GEMMETHOD_(void, SetLocalTranslation)(_In_ const Math::FloatVector4 &translation) final
    {
        m_LocalTransform.Translation = translation;
        // Translation affects this node's local matrix and global matrix
        // Children's global matrices are affected (but not rotation or their local matrices)
        InvalidateTransforms(TransformDirtyFlags::LocalMatrix | TransformDirtyFlags::GlobalMatrix);
    }

    GEMMETHOD_(void, SetLocalScale)(_In_ const Math::FloatVector4 &scale) final
    {
        m_LocalTransform.Scale = scale;
        // Scale affects this node's local matrix and global matrix
        // Children's global matrices are affected (but not rotation or their local matrices)
        InvalidateTransforms(TransformDirtyFlags::LocalMatrix | TransformDirtyFlags::GlobalMatrix);
    }

    // Composed rotation of this node and its ancestors, ignoring scale. It matches the
    // rotation in GetGlobalMatrix when every ancestor's scale is uniform; non-uniform
    // ancestor scale under a rotated child shears the matrix, which no rotation describes.
    GEMMETHOD_(const Math::FloatQuaternion, GetGlobalRotation)() final
    {
        if (HasAnyFlag(m_DirtyFlags, TransformDirtyFlags::GlobalRotation))
        {
            if(m_pParent)
            {
                m_GlobalRotation = m_pParent->GetGlobalRotation() * m_LocalTransform.Rotation;
            }
            else
            {
                m_GlobalRotation = m_LocalTransform.Rotation;
            }
            m_DirtyFlags &= ~TransformDirtyFlags::GlobalRotation;
        }
        return m_GlobalRotation;
    }

    GEMMETHOD_(const Math::FloatVector4, GetGlobalTranslation)() final
    {
        // Row 3 of the global matrix, so ancestor rotation and scale apply exactly as
        // they do for rendering.
        return GetGlobalMatrix()[3];
    }

    GEMMETHOD_(const Math::FloatMatrix4x4, GetGlobalMatrix)() final
    {
        if (HasAnyFlag(m_DirtyFlags, TransformDirtyFlags::GlobalMatrix))
        {
            // Get local matrix from rotation and translation
            Math::FloatMatrix4x4 localMatrix = GetLocalMatrix();

            if(m_pParent)
            {
                m_GlobalMatrix = localMatrix * m_pParent->GetGlobalMatrix();
            }
            else
            {
                m_GlobalMatrix = localMatrix;
            }
            m_DirtyFlags &= ~TransformDirtyFlags::GlobalMatrix;
        }
        return m_GlobalMatrix;
    }

    GEMMETHOD_(const Math::FloatMatrix4x4, GetLocalMatrix)() final
    {
        if (HasAnyFlag(m_DirtyFlags, TransformDirtyFlags::LocalMatrix))
        {
            m_LocalMatrix = m_LocalTransform.ToMatrix();
            m_DirtyFlags &= ~TransformDirtyFlags::LocalMatrix;
        }

        return m_LocalMatrix;
    }


    // Updates this node's animation controller, then the elements bound to this node, in binding
    // order, then each child in order, leaving out the children that are world objects' root
    // nodes and their subtrees: the nodes that belong to the same world object as this node, when
    // this node is a world object's root node.  Returns the first failure, and updates nothing
    // after it.
    Gem::Result UpdateObjectNodes(float dtime);

    // The controller that instantiation puts on an instance root.
    void SetAnimationController(XAnimationController *pController) { m_pAnimationController = pController; }

    GEMMETHOD_(XWorldObject *, GetWorldObject)() final;

    // The world object whose root node this node is, or nullptr when it is none's.  Set by the
    // world object, which clears it when the node stops being its root node.
    CWorldObject *GetRootedObject() const { return m_pRootedObject; }
    void SetRootedObject(CWorldObject *pObject) { m_pRootedObject = pObject; }

    CSceneNode *GetParentNode() const { return m_pParent; }

    // The scope this node moves in, which it shares with the nodes of its world.
    const std::shared_ptr<SceneNodeScope> &GetScope() const { return m_pScope; }

    // Whether this node is a world's root node.  Set by the world that creates it.
    bool IsWorldRoot() const { return m_IsWorldRoot; }
    void SetWorldRoot(CWorld *pWorld) { m_IsWorldRoot = true; m_pRootWorld = pWorld; }

    // The world whose root node this node is, until the world is uninitialized, or nullptr.
    CWorld *GetRootWorld() const { return m_pRootWorld; }
    void ClearRootWorld() { m_pRootWorld = nullptr; }

    // Reports this node to its change tracker, if it has one.  Called when its global matrix
    // goes stale, when an element is bound to it, and by its elements when their bounds change.
    void NotifyChangeTracker()
    {
        if (m_pChangeTracker)
            m_pChangeTracker->NotifyChanged(this);
    }

    // Makes pListener, or nobody when it is null, receive the structure changes of the graph
    // under this node, which has no parent.  A graph has at most one listener.
    void SetStructureListener(SceneStructureListener *pListener) { m_pStructureListener = pListener; }

    // The listener of the graph this node is in, or nullptr when it has none.
    SceneStructureListener *FindStructureListener() const;

    // Removes pElement from this node's bound elements, releasing this node's reference to it,
    // which may destroy it.  Leaves the element's own node pointer to the caller.  Does nothing
    // when pElement is not bound to this node.
    void UnbindElement(XSceneElement *pElement);

private:
    friend class SceneChangeTracker;
    static constexpr uint32_t kNotChanged = UINT32_MAX;

    std::shared_ptr<SceneNodeScope> m_pScope;
    CWorldObject *m_pRootedObject = nullptr; // Weak pointer
    bool m_IsWorldRoot = false;
    CWorld *m_pRootWorld = nullptr; // Weak pointer

    // Change tracking, maintained by SceneChangeTracker: the tracker this node reports to, how
    // many of its consumers track this node, and this node's index in its changed list, or
    // kNotChanged when it is not listed.
    SceneChangeTracker *m_pChangeTracker = nullptr; // Weak pointer
    uint32_t m_ChangeTrackCount = 0;
    uint32_t m_ChangedIndex = kNotChanged;

    // The listener receiving the structure changes of the graph under this node, when this node
    // is a root (see SetStructureListener).
    SceneStructureListener *m_pStructureListener = nullptr; // Weak pointer

    // Helper to invalidate transforms on this node and propagate to children
    void InvalidateTransforms(TransformDirtyFlags flags);

    void UnlinkWrapper(ChildNode *pWrapper);
    Gem::Result MoveChild(CSceneNode *pChild, ChildNode *pBefore);

    // Moves this node under pParent, before pBefore, one of pParent's child wrappers, or last when
    // pBefore is nullptr, after the checks every move makes.  pMethod names the method for the log.
    Gem::Result MoveUnder(CSceneNode *pParent, ChildNode *pBefore, const char *pMethod);

    // Takes pChild out of this node's children.  pListener, when not null, is told first that
    // pChild's subtree is leaving its graph.
    void ReleaseChild(CSceneNode *pChild, SceneStructureListener *pListener);
};

//------------------------------------------------------------------------------------------------
// Template method implementations
//------------------------------------------------------------------------------------------------
template<class _Base>
GEMMETHODIMP TSceneElement<_Base>::Detach()
{
    if (!m_pNode)
        return Gem::Result::Success;

    // The node may hold the last reference to this element.
    Gem::TGemPtr<XSceneElement> pKeepAlive(this);
    CSceneNode *pNode = static_cast<CSceneNode *>(m_pNode);

    // Through the virtual, so elements that cache node-derived state (e.g. a camera's view
    // matrix) see the change, as they do when their node is destroyed.
    const Gem::Result result = NotifyNodeContextChanged(nullptr);
    pNode->UnbindElement(this);
    return result;
}

template<class _Base>
GEMMETHODIMP_(XSceneNode *) TSceneElement<_Base>::GetAttachedNode()
{
    return m_pNode;
}

template<class _Base>
void TSceneElement<_Base>::NotifyBoundsChanged()
{
    if (m_pNode)
        static_cast<CSceneNode *>(m_pNode)->NotifyChangeTracker();
}

}