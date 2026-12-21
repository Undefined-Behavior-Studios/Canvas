# XWorld

A world: a scene graph, the [world objects](../../src/CanvasCore/README.md#worlds-and-world-objects) in it, and the world-wide state they share: the background and the world's UI graphs. A world holds its root node, its world objects, its UI graphs, and the handlers added to it.

Inherits `XObject`. Made in a game session by [`XGameSession::EmplaceWorld`](XGameSession.md#emplaceworld-removeworld), and renders with its engine's graphics device. A world is an [event source](XEventSource.md), which `QueryInterface` returns.

## Scene Graph

### GetRootNode

```cpp
XSceneNode *GetRootNode();
```

Returns a weak pointer to the world's root node. The world's scene graph is the root node and its subtree, and the root node belongs to no world object.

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

Makes a [world object](XWorldObject.md) in this world, which retains it until [`RemoveWorldObject`](#removeworldobject), with a new root node with no parent, named after the world object. When `pTemplate` is not `nullptr`, the world object is an [instance](../../src/CanvasCore/README.md#instantiation) of the [template](XWorldObjectTemplate.md): its root node is the instance root, under which the instance has one scene node per template node with its elements, and the instance root holds the instance's [animation controller](XAnimationController.md) when the template has animation clips. When `pTemplate` is `nullptr`, its root node has no children and no elements, and the app builds under it. The world object is named `name`, or takes `pTemplate`'s name when `name` is `nullptr`. It starts active and not [placed](../../src/CanvasCore/README.md#worlds-and-world-objects), and is in this world until it is removed. `ppObject`, which may be `nullptr`, receives a strong reference to it.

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

Takes `pObject` out of this world. Its root node's subtree leaves the graph, and each world object attached to one of `pObject`'s nodes is [due for removal](../../src/CanvasCore/README.md#worlds-and-world-objects): it is attached to the node the removal detached from, keeping its world transform, the next `Update` raises [`ParentRemoved`](#events) for it, and then removes it unless it was moved or detached first. The world frees `pObject`'s unique name, then releases its strong reference to `pObject`, which destroys it unless another strong reference retains it. A world object the app retains keeps its root node, its `GetWorld` returns `nullptr`, and it joins no other world.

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

A world raises one event, `ParentRemoved`, from inside `Update`, on its callback thread. The [World Events](../../src/CanvasCore/README.md#world-events) section of the spec describes it. Canvas declares it as a struct for [`AddHandler`](CanvasCore.md#addhandler):

| Event type | Struct | Arguments | Raised when |
|---|---|---|---|
| `ParentRemoved` | `ParentRemovedEvent` | `Object`: the world object | A world object is due for removal. After the event's handlers return, the world removes the world object unless a handler moved or detached it, with [`XWorldObject::Attach`](XWorldObject.md#attach-detach), [`XWorldObject::Detach`](XWorldObject.md#attach-detach), or a node operation that moves its root node. A world object removed before its event is due has none. |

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

1. Raises the world's [events](#events) since the previous `Update`.
2. Updates each active world object, placed or not, by updating each of its nodes: the node's [animation controller](XAnimationController.md), if it holds one, then the elements on the node, such as its skeleton instances, which move their sockets. The elements on nodes that belong to no world object are not updated.
3. Updates the world's UI graphs.

`Update` also releases the expired handlers of the world and of each world object and UI node it updates, as [Handlers](../Events.md#handlers) describes.

Returns the first failure, and updates nothing after it.

| Result        | When                                    |
|---------------|-----------------------------------------|
| `Unavailable` | `Update` is called from inside `Update`, such as from a handler of the world's events |
| `WrongThread` | `Update` is called from a thread other than the world's [callback thread](../../src/CanvasCore/README.md#callback-threads); it changes nothing |

