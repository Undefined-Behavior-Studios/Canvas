# XWorldObject

The identity and state of something in a world, such as an instance of a [world object template](XWorldObjectTemplate.md). A world object has a scene node as its root node for its whole life, the top of the nodes that [belong to](../../src/CanvasCore/README.md#worlds-and-world-objects) it. The app builds under the root node with [`XSceneNode::EmplaceChildNode`](XSceneNode.md) and the element kinds' `Emplace` methods. The world it is in retains it, and it retains its root node; the root node refers back to it weakly.

Inherits `XObject`. Made in a world by [`XWorld::EmplaceWorldObject`](XWorld.md#emplaceworldobject), and in that world until [`XWorld::RemoveWorldObject`](XWorld.md#removeworldobject). A world object attaches and detaches itself, and its world activates, names, and removes it. A world object is an [event source](XEventSource.md), which `QueryInterface` returns; its callback thread is its world's. A world object raises events only while it is active in a world, and holds the handlers added to it at any time.

## Methods

### GetWorld

```cpp
XWorld *GetWorld();
```

Returns a weak pointer to the world the world object is in, or `nullptr` when it is in none.

### GetRootNode

```cpp
XSceneNode *GetRootNode();
```

Returns a weak pointer to the world object's root node, which [`XWorld::EmplaceWorldObject`](XWorld.md#emplaceworldobject) made with the world object and named after it: a template's instance root, or a node with no children and no elements.

### Attach, Detach

```cpp
Gem::Result Attach(XSceneNode *pParent, bool keepWorldTransform);
Gem::Result Detach();
```

`Attach` places the world object by [attaching](../../src/CanvasCore/README.md#worlds-and-world-objects) it to `pParent`: its root node, with the root node's subtree, becomes the last child of `pParent`, in one step. When `keepWorldTransform` is true, the root node's local transform changes so that its global matrix stays the same, except for any shear, which a `Transform` cannot hold; otherwise its local transform stays the same. The world objects attached to the world object's nodes move with it. Activation is unchanged.

`Detach` takes the world object's root node, with the root node's subtree, out of its parent, keeping its local transform. The world objects attached to its nodes are detached with it. The world object stays in its world, and its activation is unchanged. Detaching a world object that is not placed changes nothing, except that a world object due for removal stays in its world.

| Result        | When                                                                                                     |
|---------------|----------------------------------------------------------------------------------------------------------|
| `InvalidArg`  | `Attach`: `pParent` is `nullptr`, `pParent` was created by another engine or is a node of another world, or `pParent` is in the root node's subtree |
| `Unavailable` | The world object is in no world                                                                          |

### FindNode

```cpp
XSceneNode *FindNode(const char *name);
```

Returns a weak pointer to the first of the world object's nodes whose name is `name`, compared exactly, or `nullptr` when there is none or `name` is `nullptr`. The nodes are searched in pre-order from the root node: each node, then its children in order. The search leaves out the nodes of world objects attached to the world object's nodes, since those nodes belong to the attached world objects. Node names are usually unique within a world object, but some authoring tools allow repeats, and then the first match is returned.

### GetUniqueName

```cpp
const char *GetUniqueName();
```

Returns the world object's [unique name](../../src/CanvasCore/README.md#worlds-and-world-objects), or `nullptr` when it has none. A world object has no unique name once it is removed from its world or the world is destroyed. The string is valid until the world object's unique name changes or is freed.
