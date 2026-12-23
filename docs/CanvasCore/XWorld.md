# XWorld

A world: a scene graph, the [world objects](../../src/CanvasCore/README.md#worlds-and-world-objects) in it, and the world-wide state they share: the background and the world's UI graphs. A world holds its world objects, its UI graphs, and the handlers added to it. The root of its scene graph is internal to the world: the root nodes of its top-level world objects are its children.

Inherits `XObject`. Made in a game session by [`XGameSession::EmplaceWorld`](XGameSession.md#emplaceworld-removeworld), and renders with its engine's graphics device. A world is an [event source](XEventSource.md), which `QueryInterface` returns.

## Device

### GetDevice

```cpp
XGfxDevice *GetDevice();
```

Returns a weak pointer to the graphics device the world was created with, its engine's graphics device.

## World Objects

### EmplaceWorldObject

```cpp
Gem::Result EmplaceWorldObject(XWorldObjectTemplate *pTemplate, const char *name, XWorldObject **ppObject);
```

Makes a [world object](XWorldObject.md) in this world, which retains it until it deletes it, with a new root node at the top level of the world's scene graph, named after the world object. When `pTemplate` is not `nullptr`, the world object is an [instance](../../src/CanvasCore/README.md#instantiation) of the [template](XWorldObjectTemplate.md): its root node is the instance root, under which the instance has one scene node per template node with its elements, and the instance root holds the instance's [animation controller](XAnimationController.md) when the template has animation clips. When `pTemplate` is `nullptr`, its root node has no children and no elements, and the app builds under it. The world object is named `name`, or takes `pTemplate`'s name when `name` is `nullptr`. It starts active and [top-level](../../src/CanvasCore/README.md#worlds-and-world-objects), and is in this world until the world deletes it. `ppObject`, which may be `nullptr`, receives a strong reference to it.

| Result        | When                                                                                       |
|---------------|--------------------------------------------------------------------------------------------|
| `InvalidArg`  | `pTemplate` was created by another engine                                                  |
| `OutOfMemory` | The world object cannot be made                                                            |

On failure, `*ppObject` is `nullptr` when `ppObject` is not `nullptr`.

### ActivateObject, DeactivateObject

```cpp
Gem::Result ActivateObject(XWorldObject *pObject);
Gem::Result DeactivateObject(XWorldObject *pObject);
```

Make `pObject` active or inactive. `Update` updates the active world objects and leaves the inactive ones as they are. Activating an active world object, or deactivating an inactive one, changes nothing. An inactive world object raises no [events](XEventSource.md#raiseevent). A change made from a handler of one of the world's [events](#events) applies to the `Update` that raises the event, which updates its world objects after it raises its events.

| Result     | When                                               |
|------------|----------------------------------------------------|
| `NotFound` | `pObject` is not one of this world's world objects |

### RemoveWorldObject

```cpp
Gem::Result RemoveWorldObject(XWorldObject *pObject);
```

Puts `pObject` in this world's [deletion queue](../../src/CanvasCore/README.md#worlds-and-world-objects). `pObject` stays in its place, with its unique name, and is not updated or drawn and raises no events, and every reference to it and its nodes stays valid until the world deletes it. Removing a queued world object again changes nothing, and nothing takes it out of the queue.

The world deletes it at its next [`Update`](#update), at the deletion point:

1. Each world object attached to one of `pObject`'s nodes is due for removal: the world raises [`ParentRemoved`](#events) for it, and queues it unless a handler moved it, which makes the world objects attached to its nodes due in turn.
2. The world raises [`ObjectRemoved`](#events) for `pObject` and each other queued world object, in the order they were queued.
3. The world deletes them, which frees their unique names and releases their nodes.

What a handler queues during these steps goes through them at the same deletion point. Using a world object or node after the world deletes it is undefined; a debug build logs a warning for each one that a strong reference still retains when it is deleted.

| Result     | When                                               |
|------------|----------------------------------------------------|
| `NotFound` | `pObject` is not one of this world's world objects |

### SetUniqueName

```cpp
Gem::Result SetUniqueName(XWorldObject *pObject, const char *uniqueName);
```

Gives `pObject` the [unique name](../../src/CanvasCore/README.md#worlds-and-world-objects) `uniqueName`, which no other world object in this world has, and releases its previous unique name. `nullptr` clears its unique name. Unique names are compared exactly, so they are case-sensitive. Giving `pObject` the unique name it has changes nothing.

| Result          | When                                                     |
|-----------------|----------------------------------------------------------|
| `NotFound`      | `pObject` is not one of this world's world objects       |
| `InvalidArg`    | `uniqueName` is empty                                    |
| `AlreadyExists` | Another world object in this world has `uniqueName`      |
| `OutOfMemory`   | The unique name cannot be stored; `pObject` is unchanged |

### FindObject

```cpp
XWorldObject *FindObject(const char *uniqueName);
```

Returns a weak pointer to the world object in this world whose unique name is `uniqueName`, or `nullptr` when there is none or `uniqueName` is `nullptr`.

## Events

A world raises its removal events from inside `Update`, at the deletion point, on its callback thread. The [Scene Graph Events](../../src/CanvasCore/README.md#scene-graph-events) section of the spec describes them. Canvas declares each as a struct for [`AddHandler`](CanvasCore.md#addhandler):

| Event type | Struct | Arguments | Raised when |
|---|---|---|---|
| `ParentRemoved` | `ParentRemovedEvent` | `Object`: the world object | A world object is due for removal: it is attached to a node of a queued world object. After the event's handlers return, the world queues the world object unless a handler moved it, with [`XWorldObject::Attach` or `AttachToWorld`](XWorldObject.md#attach-attachtoworld). A world object queued before its event is due has none. |
| `ObjectRemoved` | `ObjectRemovedEvent` | `Object`: the world object | A queued world object is about to be deleted. Its handlers drop their references to it and its nodes, and may still read it, such as its final position. |

## Background

### SetBackground, GetBackground

```cpp
void SetBackground(const GfxBackgroundDesc *pDesc);
const GfxBackgroundDesc *GetBackground() const;
```

`SetBackground` copies `*pDesc` as the world's background, which fills the pixels that no geometry covers, and holds the surfaces it refers to: the skybox, stars, and moon textures. `nullptr` sets the default background, opaque black with no skybox. `GetBackground` returns the world's background, never `nullptr`.

## UI Graphs

### EmplaceUIGraph, RemoveUIGraph

```cpp
Gem::Result EmplaceUIGraph(XUIGraph **ppGraph);
Gem::Result RemoveUIGraph(XUIGraph *pGraph);
```

`EmplaceUIGraph` makes a UI graph for the world's screen-space UI, such as its HUD and menus, which the world retains until `RemoveUIGraph` or the world's destruction. `ppGraph`, which may be `nullptr`, receives a strong reference to it. The world updates its UI graphs after its scene content, in the order they were emplaced; [`XRenderer::RenderUIGraph`](XRenderer.md#renderuigraph) renders each into a view. A UI graph shown independently of every world is made with [`XGameSession::EmplaceUIGraph`](XGameSession.md#emplaceuigraph-removeuigraph).

| Result        | When                                                     |
|---------------|----------------------------------------------------------|
| `OutOfMemory` | `EmplaceUIGraph`: the UI graph cannot be made; `*ppGraph`, when given, is `nullptr` |
| `NotFound`    | `RemoveUIGraph`: `pGraph` is not one of this world's UI graphs |

## Frame

### Update

```cpp
Gem::Result Update(float dtime);
```

Advances the world by `dtime` seconds:

1. Deletes the world objects in its deletion queue, at the deletion point that [`RemoveWorldObject`](#removeworldobject) describes, which raises the world's [events](#events), then the nodes in its UI graphs' deletion queues, as [`XUINode::Remove`](XUINode.md#remove) describes.
2. Updates each active world object that is not queued, wherever it is in the graph, by updating each of its nodes: the node's [animation controller](XAnimationController.md), if it holds one, then the elements on the node, such as its skeleton instances, which move their sockets.
3. Updates the world's UI graphs.

`Update` also releases the expired handlers of the world and of each world object and UI node it updates, as [Handlers](../Events.md#handlers) describes.

Returns the first failure, and updates nothing after it.

| Result        | When                                    |
|---------------|-----------------------------------------|
| `Unavailable` | `Update` is called from inside `Update`, such as from a handler of the world's events |
| `WrongThread` | `Update` is called from a thread other than the world's [callback thread](../../src/CanvasCore/README.md#callback-threads); it changes nothing |

