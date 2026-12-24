# XSceneElement

A leaf on a node of a [world object](XWorldObject.md), such as a mesh, a light, or a camera. An element sits at its node, with no transform of its own, and takes its position and orientation from the node's global matrix. It belongs to its world object for its whole life. Its world object and its node retain it, and it refers to its node weakly.

Inherits [`XObject`](XObject.md). The scene elements are [`XCamera`](XCamera.md), [`XLight`](XLight.md), [`XMeshInstance`](XMeshInstance.md), and [`XSkeletonInstance`](XSkeletonInstance.md). A world object makes each element on its nodes with its `Emplace` methods, such as [`XWorldObject::EmplaceCamera`](XWorldObject.md#emplacecamera-emplacelight-emplacemeshinstance), and [`XWorldObject::RemoveSceneElement`](XWorldObject.md#removesceneelement) takes one off; a [scene node](XSceneNode.md)'s `Emplace` methods and `RemoveSceneElement` do the same on that node.

## Node

### GetAttachedNode

```cpp
XSceneNode *GetAttachedNode();
```

Returns a weak pointer to the node the element is on, or `nullptr` once it is off its node: after `RemoveSceneElement` takes it off, or once its node is destroyed. An element off its node stays off it.

### GetWorldObject, GetNode

```cpp
XWorldObject *GetWorldObject();
uint32_t GetNode();
```

`GetWorldObject` returns a weak pointer to the world object the element is on, and `GetNode` the index of its node in that world object's nodes. Once `RemoveSceneElement` takes the element off, they return `nullptr` and `InvalidIndex`.

### NotifyNodeContextChanged

```cpp
Gem::Result NotifyNodeContextChanged(XSceneNode *pNode);
```

A node calls it on each element on it when it makes the element, when the node's global matrix changes, and, with `nullptr`, when the element comes off it.

## Update

### Update

```cpp
Gem::Result Update(float dtime);
```

Brings the element up to date for `dtime` seconds since the last update. [`XWorld::Update`](XWorld.md#update) calls it for each element on a node of an active world object, after that node's [animation controller](XAnimationController.md), so the element sees the animated values. A skeleton instance updates its pose and sockets; the other elements change nothing. `XWorld::Update` stops at the first element whose `Update` fails, and returns that element's result.

## Bounds

### GetLocalBounds

```cpp
Math::AABB GetLocalBounds() const;
```

Returns the axis-aligned box the element occupies when drawn, in its node's space: a mesh instance's mesh data bounds. An element that draws nothing, such as a camera or a light, returns an empty box. A node is drawn and culled by the bounds of its elements, transformed by its global matrix, and a node whose elements all return an empty box draws nothing.

### GetLocalInfluenceBounds

```cpp
Math::AABB GetLocalInfluenceBounds() const;
```

Returns the axis-aligned box, in its node's space, in which the element affects the rendering of other content without being drawn itself, such as a light's reach. Every CanvasCore element returns an empty box.
