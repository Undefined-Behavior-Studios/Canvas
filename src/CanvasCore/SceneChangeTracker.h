//================================================================================================
// SceneChangeTracker
//
// Collects the nodes whose world-space extent may have changed: a node's global matrix changed,
// an element was put on it, or one of its elements changed its bounds (e.g. a mesh instance
// given new mesh data, a light given a new range).  Only tracked nodes are collected, so a
// consumer that caches per-node world-space data (the world culler) tracks the nodes it caches
// and updates just the ones reported, rather than rereading every node every frame.  A node's
// global matrix is reported when its world object composes its transforms (see
// CWorldObject::ComposeTransforms), so a consumer composes the scene graph's transforms before
// it reads the changes.
//
// SceneStructureListener receives the structure changes of a scene graph as they happen: world
// objects joining and leaving it, and elements put on and taken off their nodes.
//================================================================================================

#pragma once

#include "pch.h"

namespace Canvas
{

class CWorldObject;
class SceneChangeTracker;
struct XSceneElement;

//------------------------------------------------------------------------------------------------
// One node of one world object
struct SceneNodeKey
{
    CWorldObject *pObject = nullptr; // Weak pointer
    uint32_t Node = 0;

    bool operator==(const SceneNodeKey &other) const { return pObject == other.pObject && Node == other.Node; }
};

struct SceneNodeKeyHash
{
    size_t operator()(const SceneNodeKey &key) const noexcept
    {
        return std::hash<const void *>{}(key.pObject) ^ (std::hash<uint32_t>{}(key.Node) * 0x9E3779B97F4A7C15ull);
    }
};

//------------------------------------------------------------------------------------------------
// The state a world object keeps for each of its nodes for the tracker that tracks it
struct SceneNodeTracking
{
    static constexpr uint32_t kNotChanged = UINT32_MAX;

    SceneChangeTracker *pTracker = nullptr; // Weak pointer
    uint32_t TrackCount = 0;
    uint32_t ChangedIndex = kNotChanged;
};

//------------------------------------------------------------------------------------------------
class SceneChangeTracker
{
public:
    SceneChangeTracker() = default;
    SceneChangeTracker(const SceneChangeTracker&) = delete;
    SceneChangeTracker& operator=(const SceneChangeTracker&) = delete;
    CANVAS_API ~SceneChangeTracker();

    // Start or stop collecting the changes of node `node` of pObject, nesting: the node is
    // collected until every Track has been matched by an Untrack.  A node is tracked by at most
    // one tracker.  The changed list holds each tracked node at most once, so Track reserves room
    // in it for every tracked node, and NotifyChanged adds a node without allocating.  Track
    // throws std::bad_alloc, and tracks nothing new, when that room cannot be reserved.
    CANVAS_API void Track(CWorldObject *pObject, uint32_t node);
    CANVAS_API void Untrack(CWorldObject *pObject, uint32_t node);

    // The tracked nodes that changed since the last ClearChanges, each once, in no particular
    // order.
    const std::vector<SceneNodeKey>& GetChangedNodes() const { return m_ChangedNodes; }

    // Empties the changed list.
    CANVAS_API void ClearChanges();

    // Called by a world object when one of its tracked nodes changes.
    void NotifyChanged(CWorldObject *pObject, uint32_t node);

private:
    void RemoveChanged(SceneNodeTracking &tracking);

    std::vector<SceneNodeKey> m_ChangedNodes;
    size_t m_TrackedNodeCount = 0;
};

//------------------------------------------------------------------------------------------------
// Receives the structure changes of a scene graph, as they happen (see
// CSceneGraph::SetStructureListener).  Moving a world object within the graph is no structure
// change.  A world object or element that leaves the graph is reported while it is still in it,
// so the listener can read it before it may be destroyed.  The calls are noexcept: the change
// they report has already been made, or is certain to be.
class SceneStructureListener
{
public:
    // pObject, with the elements on its nodes, joined the graph.
    virtual void OnObjectAdded(CWorldObject *pObject) noexcept = 0;

    // pObject, with the elements on its nodes, is about to leave the graph.
    virtual void OnObjectRemoving(CWorldObject *pObject) noexcept = 0;

    // pElement was put on node `node` of pObject, a world object in the graph.
    virtual void OnElementAdded(CWorldObject *pObject, uint32_t node, XSceneElement *pElement) noexcept = 0;

    // pElement is about to be taken off node `node` of pObject, a world object in the graph.
    virtual void OnElementRemoving(CWorldObject *pObject, uint32_t node, XSceneElement *pElement) noexcept = 0;

protected:
    ~SceneStructureListener() = default;
};

} // namespace Canvas
