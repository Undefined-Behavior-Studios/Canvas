# XWorldObject

The identity and state of something in a world, such as an instance of a [world object template](XWorldObjectTemplate.md). A world object holds its own [nodes](../../src/CanvasCore/README.md#worlds-and-world-objects): each a name, a local transform, and a parent node, in an array ordered parents first and addressed by index. Node 0 is its root node, whose transform is the world object's, and whose parent is a node of another world object, or none at the top level. Nodes are never removed or reparented, so an index stays valid for the world object's whole life. The scene elements on its nodes, its cameras, lights, mesh instances, and skeleton instances, belong to it for their whole lives. Its scene graph retains it, and it retains its scene elements.

Inherits `XObject`. Made in a world's scene graph by [`XSceneGraph::EmplaceWorldObject`](XSceneGraph.md#emplaceworldobject), and in that scene graph until it deletes it, after [`XSceneGraph::RemoveWorldObject`](XSceneGraph.md#removeworldobject) or when its world is destroyed. A world object moves itself, and its scene graph activates, names, and removes it. A world object is an [event source](XEventSource.md), which `QueryInterface` returns; its callback thread is its world's. A world object raises events only while it is active and not queued for deletion, and holds the handlers added to it at any time.

## World

### GetWorld

```cpp
XWorld *GetWorld();
```

Returns a weak pointer to the world the world object is in.

### Move

```cpp
Gem::Result Move(XWorldObject *pObject, uint32_t node, bool keepWorldTransform);
```

[Attaches](../../src/CanvasCore/README.md#worlds-and-world-objects) the world object to node `node` of `pObject`, a world object in the same scene graph: its root node's parent becomes that node. `Move(nullptr, 0, keepWorldTransform)` returns it to the top level, where its root node has no parent. When `keepWorldTransform` is true, the root node's local transform changes so that its global matrix stays the same, except for any shear, which a `Transform` cannot hold; otherwise its local transform stays the same. Neither world object's nodes change, and the world objects attached to the world object's nodes move with it. Activation is unchanged. A world object due for removal that `Move` moves, such as from a handler of its [`ParentRemoved`](XSceneGraph.md#events) event, is not queued, and a queued world object that `Move` moves stays queued.

| Result        | When                                                                                                     |
|---------------|----------------------------------------------------------------------------------------------------------|
| `InvalidArg`  | `pObject` is `nullptr` and `node` is not 0; `pObject` was created by another engine or is in another scene graph; `node` is not one of `pObject`'s nodes; or `pObject` is this world object or attached to it, directly or in turn |

### GetParent

```cpp
void GetParent(XWorldObject **ppObject, uint32_t *pNode);
```

Gives where the world object is attached: `*ppObject` receives a weak pointer to the world object it is attached to, and `*pNode` the index of that world object's node, its root node's parent. A top-level world object gives `nullptr` and 0, as [`Move`](#move) takes them. Either pointer may be `nullptr`. To walk up from a node, follow [`GetNodeParent`](#getnodecount-getnodename-getnodeparent) to node 0, then `GetParent` to the world object it is attached to, until `GetParent` gives `nullptr`.

## Nodes

### GetRootSceneNode

```cpp
XSceneNode *GetRootSceneNode();
```

Returns a weak pointer to the [scene node](XSceneNode.md) of the world object's root node, node 0, which [`XSceneGraph::EmplaceWorldObject`](XSceneGraph.md#emplaceworldobject) made with the world object and named after it: a template's instance root, or a node with no children and no elements.

### GetNodeCount, GetNodeName, GetNodeParent

```cpp
uint32_t GetNodeCount();
const char *GetNodeName(uint32_t node);
uint32_t GetNodeParent(uint32_t node);
```

`GetNodeCount` returns the number of the world object's nodes. `GetNodeName` returns the name of node `node`, valid while the world object is. `GetNodeParent` returns the index of node `node`'s parent, which is lower than `node`, or `InvalidIndex` for node 0, whose parent is outside the world object. For a `node` that is not one of the world object's nodes, they return `nullptr` and `InvalidIndex`, and log an error.

### FindNode

```cpp
uint32_t FindNode(const char *name);
```

Returns the index of the first of the world object's nodes whose name is `name`, compared exactly, or `InvalidIndex` when there is none or `name` is `nullptr`. The nodes of world objects attached to the world object's nodes are their own, and are left out. Node names are usually unique within a world object, but some authoring tools allow repeats, and then the lowest index is returned.

### GetNodeTransform, SetNodeTransform, GetNodeGlobalMatrix

```cpp
const Transform &GetNodeTransform(uint32_t node);
void SetNodeTransform(uint32_t node, const Transform &transform);
const Math::FloatMatrix4x4 GetNodeGlobalMatrix(uint32_t node);
```

`GetNodeTransform` returns node `node`'s local transform, relative to its parent, and `SetNodeTransform` sets it. `GetNodeGlobalMatrix` returns its global matrix: its local matrix times its parent's global matrix (row vectors), where node 0's parent is the node the world object is attached to. For a `node` that is not one of the world object's nodes, the getters return the identity, `SetNodeTransform` changes nothing, and each logs an error.

### AppendNode

```cpp
Gem::Result AppendNode(uint32_t parent, const char *name, const Transform &transform, uint32_t *pNode);
```

Appends a node named `name`, with `transform` as its local transform, whose parent is node `parent` of the world object, such as a camera boom on a player. The new node takes the next index, `GetNodeCount` before the call. `*pNode`, when `pNode` is not `nullptr`, receives its index.

| Result        | When                                               |
|---------------|----------------------------------------------------|
| `InvalidArg`  | `parent` is not one of the world object's nodes    |
| `OutOfMemory` | The node cannot be appended                        |

On failure, `*pNode` is `InvalidIndex` when `pNode` is not `nullptr`.

## Scene Elements

### EmplaceCamera, EmplaceLight, EmplaceMeshInstance

```cpp
Gem::Result EmplaceCamera(const CameraDesc &desc, uint32_t node, const char *name, XCamera **ppCamera);
Gem::Result EmplaceLight(const LightDesc &desc, uint32_t node, const char *name, XLight **ppLight);
Gem::Result EmplaceMeshInstance(XGfxMeshData *pMeshData, uint32_t node, const char *name, XMeshInstance **ppMeshInstance);
```

Each makes a scene element on node `node`, after the elements already made: a [camera](XCamera.md) or a [light](XLight.md) from `desc`, or a [mesh instance](XMeshInstance.md) that draws `pMeshData`, which may be `nullptr`. The element sits at its node, with no transform of its own, and belongs to the world object for its whole life. The world object retains it until [`RemoveSceneElement`](#removesceneelement). The out pointer, which may be `nullptr`, receives a strong reference to it.

| Result        | When                                              |
|---------------|---------------------------------------------------|
| `InvalidArg`  | `node` is not one of the world object's nodes     |
| `OutOfMemory` | The element cannot be made                        |

On failure, the out pointer, when it is not `nullptr`, is `nullptr`.

### RemoveSceneElement

```cpp
Gem::Result RemoveSceneElement(XSceneElement *pElement);
```

Takes `pElement` off its node and releases the world object's reference to it, which destroys it unless another strong reference retains it. The element then has no world object.

| Result       | When                                                           |
|--------------|----------------------------------------------------------------|
| `InvalidArg` | `pElement` is `nullptr` or is not on one of the world object's nodes |

### GetElementCount, GetElement

```cpp
uint32_t GetElementCount();
XSceneElement *GetElement(uint32_t index);
```

The scene elements on the world object's nodes, in the order they were made. `GetElement` returns a weak pointer to element `index`, or `nullptr` when `index` is not less than `GetElementCount`.

## Animation

### GetAnimationController

```cpp
XAnimationController *GetAnimationController();
```

Returns a weak pointer to the world object's [animation controller](XAnimationController.md), which instantiation makes for an instance of a template that has animation clips, or `nullptr`.

## Names

### GetUniqueName

```cpp
const char *GetUniqueName();
```

Returns the world object's [unique name](../../src/CanvasCore/README.md#worlds-and-world-objects), or `nullptr` when it has none. A world object keeps its unique name while it is queued for deletion, and deleting it frees the name. The string is valid until the world object's unique name changes or is freed.
