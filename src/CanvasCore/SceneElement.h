//================================================================================================
// SceneElement
//
// The implementation shared by the scene elements: the node of a world object each is on.
//================================================================================================

#pragma once

#include "pch.h"
#include "Engine.h"
#include "Object.h"

namespace Canvas
{

class CWorldObject;

//------------------------------------------------------------------------------------------------
// The node a scene element is on: a node of the world object that made it, set by that world
// object, until the world object takes it off or is deleted.
class CSceneElementLink
{
protected:
    CWorldObject *m_pWorldObject = nullptr; // Weak pointer
    uint32_t m_Node = InvalidIndex;

public:
    // Called by the world object as it puts the element on node node, and as it takes it off.
    void Link(CWorldObject *pWorldObject, uint32_t node) { m_pWorldObject = pWorldObject; m_Node = node; }
    void Unlink() { m_pWorldObject = nullptr; m_Node = InvalidIndex; }

    CWorldObject *GetWorldObjectImpl() const { return m_pWorldObject; }
    uint32_t GetNodeIndex() const { return m_Node; }
    XWorldObject *GetWorldObjectInterface() const;

    // The global matrix of the element's node, or the identity when it is on no node.
    Math::FloatMatrix4x4 GetNodeGlobalMatrix() const;

protected:
    // Reports to the change tracker of the element's node, if it has one, that the element's
    // bounds changed.  Elements call this from every setter that changes GetLocalBounds or what a
    // consumer derives a world-space extent from (e.g. a light's range).
    void NotifyBoundsChanged();
};

//------------------------------------------------------------------------------------------------
template<class _Base>
class TSceneElement :
    public TObject<_Base>,
    public CSceneElementLink
{
public:
    TSceneElement(XEngine *pEngine) :
        TObject<_Base>(pEngine) {}

public:
    GEMMETHOD_(XWorldObject *, GetWorldObject)() final { return GetWorldObjectInterface(); }
    GEMMETHOD_(uint32_t, GetNode)() final { return m_Node; }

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

}
