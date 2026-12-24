//================================================================================================
// SceneChangeTracker implementation.
//================================================================================================

#include "pch.h"
#include "SceneChangeTracker.h"
#include "WorldObject.h"

#include <cassert>

namespace Canvas
{

SceneChangeTracker::~SceneChangeTracker()
{
    // Consumers untrack their nodes before the tracker goes away; a node still pointing here
    // would notify a destroyed tracker.
    assert(m_TrackedNodeCount == 0);
}

void SceneChangeTracker::Track(CWorldObject *pObject, uint32_t node)
{
    SceneNodeTracking &tracking = pObject->GetNodeTracking(node);
    assert(!tracking.pTracker || tracking.pTracker == this);
    if (tracking.TrackCount == 0 && m_ChangedNodes.capacity() <= m_TrackedNodeCount)
        m_ChangedNodes.reserve(std::max<size_t>(16, 2 * m_TrackedNodeCount)); // throw(std::bad_alloc)

    tracking.pTracker = this;
    if (tracking.TrackCount++ == 0)
        ++m_TrackedNodeCount;
}

void SceneChangeTracker::Untrack(CWorldObject *pObject, uint32_t node)
{
    SceneNodeTracking &tracking = pObject->GetNodeTracking(node);
    assert(tracking.pTracker == this && tracking.TrackCount > 0);
    if (--tracking.TrackCount > 0)
        return;

    RemoveChanged(tracking);
    tracking.pTracker = nullptr;
    --m_TrackedNodeCount;
}

void SceneChangeTracker::NotifyChanged(CWorldObject *pObject, uint32_t node)
{
    SceneNodeTracking &tracking = pObject->GetNodeTracking(node);
    if (tracking.ChangedIndex != SceneNodeTracking::kNotChanged)
        return;
    tracking.ChangedIndex = static_cast<uint32_t>(m_ChangedNodes.size());
    m_ChangedNodes.push_back(SceneNodeKey{ pObject, node });
}

void SceneChangeTracker::ClearChanges()
{
    for (const SceneNodeKey &key : m_ChangedNodes)
        key.pObject->GetNodeTracking(key.Node).ChangedIndex = SceneNodeTracking::kNotChanged;
    m_ChangedNodes.clear();
}

void SceneChangeTracker::RemoveChanged(SceneNodeTracking &tracking)
{
    const uint32_t index = tracking.ChangedIndex;
    if (index == SceneNodeTracking::kNotChanged)
        return;

    const SceneNodeKey last = m_ChangedNodes.back();
    m_ChangedNodes[index] = last;
    last.pObject->GetNodeTracking(last.Node).ChangedIndex = index;
    m_ChangedNodes.pop_back();
    tracking.ChangedIndex = SceneNodeTracking::kNotChanged;
}

} // namespace Canvas
