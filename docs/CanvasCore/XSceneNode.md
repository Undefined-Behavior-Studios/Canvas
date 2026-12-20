# XSceneNode

A node in a scene graph. A node has a local transform, an ordered list of children, and the scene elements on it, such as meshes, lights, and cameras. A node retains its children and its elements, and refers to its parent weakly. A node belongs to one [world](XWorld.md), whether it is in the world's scene graph or out of it. A node can be a [world object](XWorldObject.md)'s root node.

Inherits `XObject`. Made in a world by [`EmplaceChildNode`](#emplacechildnode) of a node of that world, and by [`XWorld::EmplaceWorldObject`](XWorld.md#emplaceworldobject), which makes an instance's nodes; each world makes its own root node.

## Transforms

A node's local transform is a `Transform`: a scale, a rotation, and a translation. Its local matrix is scale * rotation * translation. Its global matrix is its local matrix times its parent's global matrix, or its local matrix when it has no parent. A node computes its global matrix and rotation when they are read, and keeps them until its local transform or an ancestor's changes, or it moves to a new parent.

## Children

### EmplaceChildNode

```cpp
Gem::Result EmplaceChildNode(const char *name, XSceneNode **ppNode);
```

Makes a node in this node's world, with the identity transform, no children, and no bound elements, as this node's last child, which retains it. The node's name is `name`. When `ppNode` is not `nullptr`, `*ppNode` receives a strong reference to the node.

| Result        | When                                                               |
|---------------|--------------------------------------------------------------------|
| `OutOfMemory` | The node cannot be made; `*ppNode`, when given, is `nullptr`       |

### Move

```cpp
Gem::Result Move(XSceneNode *pNewParent, XSceneNode *pBefore = nullptr);
```

Moves this node, with its subtree, in one step, and transfers its [retention](../../src/CanvasCore/README.md#live-objects) from its parent to its new parent; other strong references to it stay as they are. It becomes a child of `pNewParent`, just before `pBefore`, which is one of `pNewParent`'s children, or last when `pBefore` is `nullptr`; it may move among its own siblings. A node placed before itself stays where it is. A node keeps its local transform when it moves. Moving a world object's root node attaches the world object to its new parent, as [placing](../../src/CanvasCore/README.md#worlds-and-world-objects) it does.

`Move(nullptr)` takes this node, with its subtree, out of its graph, and releases its parent's reference to it, which destroys it unless another strong reference retains it. The node then has no parent, and its global matrix is its local matrix. The world objects whose root nodes are in the subtree are [detached](../../src/CanvasCore/README.md#worlds-and-world-objects) and stay in their worlds. A node out of the graph stays in its world, and moves back under a node of its world. `Move(nullptr)` on a node with no parent changes nothing.

A node moves only under a node of its own world, and never into its own subtree. A world's root node has no parent and does not move.

| Result        | When                                                                                                                       |
|---------------|----------------------------------------------------------------------------------------------------------------------------|
| `InvalidArg`  | This node is a world's root node; the new parent was created by another engine, is a node of another world, or is in this node's subtree; or `pBefore` was created by another engine, or is not a child of `pNewParent`, including when `pNewParent` is `nullptr`. The node is unchanged |
| `OutOfMemory` | The new parent's child list cannot grow; the node is unchanged                                                              |

### GetParent

```cpp
XSceneNode *GetParent();
```

Returns a weak pointer to this node's parent, or `nullptr` when it has none.

### GetFirstChild, GetNextChild, GetPrevChild

```cpp
XSceneNode *GetFirstChild();
XSceneNode *GetNextChild(XSceneNode *pCurrent);
XSceneNode *GetPrevChild(XSceneNode *pCurrent);
```

Each returns a weak pointer to one of this node's children, in order: the first child, or the child after or before `pCurrent`. Each returns `nullptr` when there is no such child, or when `pCurrent` is not one of this node's children.

### FindChild

```cpp
XSceneNode *FindChild(const char *name);
```

Returns a weak pointer to the first of this node's children whose [name](../../src/CanvasCore/README.md#worlds-and-world-objects) is `name`, compared exactly, or `nullptr` when there is none or `name` is `nullptr`. Only direct children are searched.

## Elements

### EmplaceCamera, EmplaceLight, EmplaceMeshInstance

```cpp
Gem::Result EmplaceCamera(const CameraDesc &desc, const char *name, XCamera **ppCamera);
Gem::Result EmplaceLight(const LightDesc &desc, const char *name, XLight **ppLight);
Gem::Result EmplaceMeshInstance(XGfxMeshData *pMeshData, const char *name, XMeshInstance **ppMeshInstance);
```

Each makes an element on this node, after the elements already on it, which this node retains until [`RemoveSceneElement`](#removesceneelement): a [camera](XCamera.md) with the lens in `desc`, a [light](XLight.md) of the type and with the properties in `desc`, or a [mesh instance](XMeshInstance.md) that draws `pMeshData`, which may be `nullptr`. The element's name is `name`, and its attached node is this node. When the out pointer is not `nullptr`, it receives a strong reference to the element.

| Result        | When                                                                   |
|---------------|------------------------------------------------------------------------|
| `OutOfMemory` | The element cannot be made; the out pointer, when given, is `nullptr`  |

### RemoveSceneElement

```cpp
Gem::Result RemoveSceneElement(XSceneElement *pElement);
```

Takes `pElement` off this node and releases this node's reference to it, which destroys it unless another strong reference retains it. The element then has no attached node.

| Result       | When                                                     |
|--------------|----------------------------------------------------------|
| `InvalidArg` | `pElement` is `nullptr` or is not on this node            |

### GetBoundElementCount, GetBoundElement

```cpp
uint32_t GetBoundElementCount();
XSceneElement *GetBoundElement(uint32_t index);
```

`GetBoundElementCount` returns the number of elements on this node. `GetBoundElement` returns a weak pointer to the element at `index`, in the order they were made, where `index` is less than `GetBoundElementCount()`.

## Animation

### GetAnimationController

```cpp
XAnimationController *GetAnimationController();
```

Returns a weak pointer to the [animation controller](XAnimationController.md) this node holds, or `nullptr` when it holds none. The root node of an instance of a model that has animation clips holds the instance's controller, which animates the nodes of the instance. [`XWorld::Update`](XWorld.md#update) updates a node's controller, before the elements on it, when the node belongs to an active world object.

## Transform Methods

### GetLocalTransform, SetLocalTransform

```cpp
const Transform &GetLocalTransform() const;
void SetLocalTransform(const Transform &transform);
```

Get and set this node's local transform.

### GetLocalRotation, GetLocalTranslation, GetLocalScale, SetLocalRotation, SetLocalTranslation, SetLocalScale

```cpp
const Math::FloatQuaternion &GetLocalRotation() const;
const Math::FloatVector4 &GetLocalTranslation() const;
const Math::FloatVector4 &GetLocalScale() const;
void SetLocalRotation(const Math::FloatQuaternion &rotation);
void SetLocalTranslation(const Math::FloatVector4 &translation);
void SetLocalScale(const Math::FloatVector4 &scale);
```

Get and set one part of this node's local transform.

### GetLocalMatrix, GetGlobalMatrix

```cpp
const Math::FloatMatrix4x4 GetLocalMatrix();
const Math::FloatMatrix4x4 GetGlobalMatrix();
```

Return this node's local matrix and global matrix.

### GetGlobalTranslation

```cpp
const Math::FloatVector4 GetGlobalTranslation();
```

Returns the translation row of this node's global matrix.

### GetGlobalRotation

```cpp
const Math::FloatQuaternion GetGlobalRotation();
```

Returns the rotations of this node and its ancestors composed, without their scales. It matches the rotation in the global matrix when every ancestor's scale is uniform. A non-uniform ancestor scale under a rotated child shears the global matrix, which no rotation describes.

## World Objects

### GetWorldObject

```cpp
XWorldObject *GetWorldObject();
```

Returns a weak pointer to the world object this node [belongs to](../../src/CanvasCore/README.md#worlds-and-world-objects), or `nullptr` when it belongs to none. A world object's root node belongs to that world object, and every other node belongs to the world object of its parent.
