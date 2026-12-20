# XWorldObject

The identity and state of something in a world, such as an instance of a [world object template](XWorldObjectTemplate.md). A world object has a scene node as its root node, the top of the nodes that [belong to](../../src/CanvasCore/README.md#worlds-and-world-objects) it, or has no root node and no nodes. The world it is in retains it, and it retains its root node; the root node refers back to it weakly.

Inherits `XObject`. Made in a world by [`XWorld::EmplaceWorldObject`](XWorld.md#emplaceworldobject), and in that world until [`XWorld::RemoveWorldObject`](XWorld.md#removeworldobject). A world object attaches and detaches itself, and its world activates, names, and removes it. A world object is an [event source](XEventSource.md), which `QueryInterface` returns; its callback thread is its world's. A world object raises events only while it is active in a world, and holds the handlers added to it at any time.

## Methods

### GetWorld

```cpp
XWorld *GetWorld();
```

Returns a weak pointer to the world the world object is in, or `nullptr` when it is in none.

### GetRootNode, SetRootNode

```cpp
XSceneNode *GetRootNode();
Gem::Result SetRootNode(XSceneNode *pNode);
```

`GetRootNode` returns a weak pointer to the world object's root node, or `nullptr` when it has none.

`SetRootNode` makes `pNode` the world object's root node, and holds it, or clears the root node when `pNode` is `nullptr`, and releases the previous root node. When the previous root node has a parent, `pNode` takes its place among its siblings, and the previous root node leaves the graph with its subtree. The world objects whose root nodes are in the previous root node's subtree stay in it. Replacing or clearing a root node is logged. Setting the root node the world object has changes nothing.

| Result       | When                                                                                                         |
|--------------|--------------------------------------------------------------------------------------------------------------|
| `InvalidArg` | `pNode` has a parent, is another world object's root node, is a world's root node, is a node of another world than the world object's, or was created by another engine |

### Attach, Detach

```cpp
Gem::Result Attach(XSceneNode *pParent, bool keepWorldTransform);
Gem::Result Detach();
```

`Attach` places the world object by [attaching](../../src/CanvasCore/README.md#worlds-and-world-objects) it to `pParent`: its root node, with the root node's subtree, becomes the last child of `pParent`, in one step. When `keepWorldTransform` is true, the root node's local transform changes so that its global matrix stays the same, except for any shear, which a `Transform` cannot hold; otherwise its local transform stays the same. The world objects attached to the world object's nodes move with it. Activation is unchanged.

`Detach` takes the world object's root node, with the root node's subtree, out of its parent, keeping its local transform. The world objects attached to its nodes are detached with it. The world object stays in its world, and its activation is unchanged. Detaching a world object that is not placed changes nothing, except that a world object due for removal stays in its world.

| Result        | When                                                                                                     |
|---------------|----------------------------------------------------------------------------------------------------------|
| `InvalidArg`  | `Attach`: the world object has no root node, `pParent` is `nullptr`, `pParent` was created by another engine or is a node of another world, or `pParent` is in the root node's subtree |
| `Unavailable` | The world object is in no world                                                                          |

### FindNode

```cpp
XSceneNode *FindNode(const char *name);
```

Returns a weak pointer to the first of the world object's nodes whose name is `name`, compared exactly, or `nullptr` when there is none, `name` is `nullptr`, or the world object has no root node. The nodes are searched in pre-order from the root node: each node, then its children in order. The search leaves out the nodes of world objects attached to the world object's nodes, since those nodes belong to the attached world objects. Node names are usually unique within a world object, but some authoring tools allow repeats, and then the first match is returned.

### GetUniqueName

```cpp
const char *GetUniqueName();
```

Returns the world object's [unique name](../../src/CanvasCore/README.md#worlds-and-world-objects), or `nullptr` when it has none. A world object has no unique name once it is removed from its world or the world is destroyed. The string is valid until the world object's unique name changes or is freed.
