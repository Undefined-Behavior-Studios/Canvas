# XSceneElement

Something a [scene node](XSceneNode.md) places in a world, such as a mesh, a light, or a camera. An element on a node takes its position and orientation from the node's global matrix. A node retains the elements on it, and an element refers to its node weakly.

Inherits [`XObject`](XObject.md). The scene elements are [`XCamera`](XCamera.md), [`XLight`](XLight.md), [`XMeshInstance`](XMeshInstance.md), and [`XSkeletonInstance`](XSkeletonInstance.md). A node makes each element on it with its `Emplace` methods, such as [`XSceneNode::EmplaceCamera`](XSceneNode.md#emplacecamera-emplacelight-emplacemeshinstance), and [`XSceneNode::RemoveSceneElement`](XSceneNode.md#removesceneelement) takes one off.

## Node

### GetAttachedNode

```cpp
XSceneNode *GetAttachedNode();
```

Returns a weak pointer to the node the element is on, or `nullptr` once it is off its node: after `RemoveSceneElement` takes it off, or once its node is destroyed. An element off its node stays off it.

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

Brings the element up to date for `dtime` seconds since the last update. [`XWorld::Update`](XWorld.md#update) calls it for each element bound to a node of an active world object, after that node's [animation controller](XAnimationController.md), so the element sees the animated values. A skeleton instance updates its pose and sockets; the other elements change nothing. `XWorld::Update` stops at the first element whose `Update` fails, and returns that element's result.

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
