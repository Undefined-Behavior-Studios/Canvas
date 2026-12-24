# XSceneNode

A node of a world object, as an object. A node has a local transform, an ordered list of children, and the scene elements on it, such as meshes, lights, and cameras. A node retains its children and its elements, and refers to its parent weakly. A node [belongs to](../../src/CanvasCore/README.md#worlds-and-world-objects) one [world object](XWorldObject.md) for its whole life, and is in the scene graph of that world object's [world](XWorld.md). A node can be a world object's root node. Its index in its world object's nodes is [`GetIndex`](#getindex), and the world object's index methods, such as [`XWorldObject::GetNodeTransform`](XWorldObject.md#getnodetransform-setnodetransform-getnodeglobalmatrix), reach the same node.

Inherits `XObject`. Made in a world object by [`EmplaceChildNode`](#emplacechildnode) of one of its nodes, and by [`XSceneGraph::EmplaceWorldObject`](XSceneGraph.md#emplaceworldobject), which makes the world object's root node and an instance's nodes.

## Transforms

A node's local transform is a `Transform`: a scale, a rotation, and a translation. Its local matrix is scale * rotation * translation. Its global matrix is its local matrix times its parent's global matrix; the global matrix of a top-level world object's root node is its local matrix. A node computes its global matrix and rotation when they are read, and keeps them until its local transform or an ancestor's changes, or its world object moves.

## Children

### EmplaceChildNode

```cpp
Gem::Result EmplaceChildNode(const char *name, XSceneNode **ppNode);
```

Makes a node that belongs to this node's world object, with the identity transform, no children, and no elements, as this node's last child, which retains it, and appends it to the world object's nodes, as [`XWorldObject::AppendNode`](XWorldObject.md#appendnode) does. The node's name is `name`. When `ppNode` is not `nullptr`, `*ppNode` receives a strong reference to the node.

| Result        | When                                                               |
|---------------|--------------------------------------------------------------------|
| `OutOfMemory` | The node cannot be made; `*ppNode`, when given, is `nullptr`       |

### GetParent

```cpp
XSceneNode *GetParent();
```

Returns a weak pointer to this node's parent, or `nullptr` when this node is the root node of a top-level world object.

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

### GetElementCount, GetElement

```cpp
uint32_t GetElementCount();
XSceneElement *GetElement(uint32_t index);
```

`GetElementCount` returns the number of elements on this node. `GetElement` returns a weak pointer to the element at `index`, in the order they were made, where `index` is less than `GetElementCount()`.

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

Returns a weak pointer to the world object this node [belongs to](../../src/CanvasCore/README.md#worlds-and-world-objects). A world object's root node belongs to that world object, and every other node belongs to the world object of the node it was made under.

### GetIndex

```cpp
uint32_t GetIndex();
```

Returns this node's index in its world object's nodes: 0 for its root node.
