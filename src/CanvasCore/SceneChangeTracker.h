//================================================================================================
// SceneChangeTracker
//
// Collects the scene nodes whose world-space extent may have changed: a node's global matrix
// changed, an element was bound to it, or one of its bound elements changed its bounds (e.g. a
// mesh instance given new mesh data, a light given a new range).  Only tracked nodes are
// collected, so a consumer that caches per-node world-space data (the world culler) tracks the
// nodes it caches and updates just the ones reported, rather than rereading every node every
// frame.
//
// SceneStructureListener receives the structure changes of a graph as they happen: subtrees
// joining and leaving it, and elements bound and unbound.
//================================================================================================

#pragma once

#include "pch.h"

namespace Canvas
{

class CSceneNode;
struct XSceneElement;
struct XSceneNode;

class SceneChangeTracker
{
public:
    SceneChangeTracker() = default;
    SceneChangeTracker(const SceneChangeTracker&) = delete;
    SceneChangeTracker& operator=(const SceneChangeTracker&) = delete;
    CANVAS_API ~SceneChangeTracker();

    // Start or stop collecting `node`'s changes, nesting: the node is collected until every
    // Track has been matched by an Untrack.  A node is tracked by at most one tracker.  The
    // changed list holds each tracked node at most once, so Track reserves room in it for every
    // tracked node, and NotifyChanged adds a node without allocating.  Track throws
    // std::bad_alloc, and tracks nothing new, when that room cannot be reserved.
    CANVAS_API void Track(XSceneNode* node);
    CANVAS_API void Untrack(XSceneNode* node);

    // The tracked nodes that changed since the last ClearChanges, each once, in no particular
    // order.
    const std::vector<XSceneNode*>& GetChangedNodes() const { return m_ChangedNodes; }

    // Empties the changed list.  Brings each listed node's global matrix up to date first, so
    // its next transform change reaches it again: a node whose global matrix is already stale
    // does not pass a change on to its subtree, whose matrices are stale too and which are
    // still listed.
    CANVAS_API void ClearChanges();

    // Called by a tracked node when it changes.
    void NotifyChanged(CSceneNode* node);

private:
    void RemoveChanged(CSceneNode* node);

    std::vector<XSceneNode*> m_ChangedNodes;
    size_t m_TrackedNodeCount = 0;
};

//------------------------------------------------------------------------------------------------
// Receives the structure changes of the graph under a root node, as they happen (see
// CSceneNode::SetStructureListener).  Moving a node within the graph, or reordering children,
// is no structure change.  A node or element that leaves the graph is reported while it is still
// in it, so the listener can read it before it may be destroyed.  The calls are noexcept: the
// change they report has already been made, or is certain to be.
class SceneStructureListener
{
public:
    // `pNode` and its subtree joined the graph.
    virtual void OnSubtreeAdded(XSceneNode* pNode) noexcept = 0;

    // `pNode` and its subtree are about to leave the graph.
    virtual void OnSubtreeRemoving(XSceneNode* pNode) noexcept = 0;

    // `pElement` was bound to `pNode`, a node of the graph.
    virtual void OnElementBound(XSceneNode* pNode, XSceneElement* pElement) noexcept = 0;

    // `pElement` is about to be unbound from `pNode`, a node of the graph.
    virtual void OnElementUnbinding(XSceneNode* pNode, XSceneElement* pElement) noexcept = 0;

protected:
    ~SceneStructureListener() = default;
};

} // namespace Canvas
