# XSceneGraph

A world's scene graph: the [world objects](../../src/CanvasCore/README.md#worlds-and-world-objects) in it and its background. A scene graph holds its world objects and the handlers added to it. Its root is internal to the scene graph: the root nodes of its top-level world objects are its children.

Inherits `XObject`. The [world](XWorld.md) creates its scene graph with itself and holds it for its whole life; [`XWorld::GetSceneGraph`](XWorld.md#getscenegraph) returns it, and the world's [`Update`](XWorld.md#update) drives it. A scene graph is an [event source](XEventSource.md), which `QueryInterface` returns.

## World

### GetWorld

```cpp
XWorld *GetWorld();
```

Returns a weak pointer to the world that created the scene graph.

## World Objects

### EmplaceWorldObject

```cpp
Gem::Result EmplaceWorldObject(XWorldObjectTemplate *pTemplate, const char *name, XWorldObject **ppObject);
```

Makes a [world object](XWorldObject.md) in this scene graph, which retains it until it deletes it, with a root node, node 0, at the top level, named after the world object. When `pTemplate` is not `nullptr`, the world object is an [instance](../../src/CanvasCore/README.md#instantiation) of the [template](XWorldObjectTemplate.md): its root node is the instance root, its node `i + 1` is template node `i`, with the template's elements on its nodes, and it holds the instance's [animation controller](XAnimationController.md) when the template has animation clips. When `pTemplate` is `nullptr`, it has its root node alone, to which the app [appends nodes](XWorldObject.md#appendnode). The world object is named `name`, or takes `pTemplate`'s name when `name` is `nullptr`. It starts active and [top-level](../../src/CanvasCore/README.md#worlds-and-world-objects), and is in this scene graph until the scene graph deletes it. `ppObject`, which may be `nullptr`, receives a strong reference to it.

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

Make `pObject` active or inactive. [`XWorld::Update`](XWorld.md#update) updates the active world objects and leaves the inactive ones as they are. Activating an active world object, or deactivating an inactive one, changes nothing. An inactive world object raises no [events](XEventSource.md#raiseevent). A change made from a handler of one of the scene graph's [events](#events) applies to the `XWorld::Update` that raises the event, which updates the world objects after it raises the events.

| Result     | When                                                     |
|------------|----------------------------------------------------------|
| `NotFound` | `pObject` is not one of this scene graph's world objects |

### RemoveWorldObject

```cpp
Gem::Result RemoveWorldObject(XWorldObject *pObject);
```

Puts `pObject` in this scene graph's [deletion queue](../../src/CanvasCore/README.md#worlds-and-world-objects). `pObject` stays in its place, with its unique name, and is not updated or drawn and raises no events, and every reference to it and its nodes stays valid until the scene graph deletes it. Removing a queued world object again changes nothing, and nothing takes it out of the queue.

The scene graph deletes it at its world's next [`XWorld::Update`](XWorld.md#update), at the deletion point:

1. Each world object attached to one of `pObject`'s nodes is due for removal: the scene graph raises [`ParentRemoved`](#events) for it, and queues it unless a handler attached it elsewhere or detached it, which makes the world objects attached to its nodes due in turn.
2. The scene graph raises [`ObjectRemoved`](#events) for `pObject` and each other queued world object, in the order they were queued.
3. The scene graph deletes them, which frees their unique names and releases their nodes.

What a handler queues during these steps goes through them at the same deletion point. Using a world object or node after the scene graph deletes it is undefined; a debug build logs a warning for each one that a strong reference still retains when it is deleted.

| Result     | When                                                     |
|------------|----------------------------------------------------------|
| `NotFound` | `pObject` is not one of this scene graph's world objects |

### SetUniqueName

```cpp
Gem::Result SetUniqueName(XWorldObject *pObject, const char *uniqueName);
```

Gives `pObject` the [unique name](../../src/CanvasCore/README.md#worlds-and-world-objects) `uniqueName`, which no other world object in this scene graph has, and releases its previous unique name. `nullptr` clears its unique name. Unique names are compared exactly, so they are case-sensitive. Giving `pObject` the unique name it has changes nothing.

| Result          | When                                                       |
|-----------------|------------------------------------------------------------|
| `NotFound`      | `pObject` is not one of this scene graph's world objects   |
| `InvalidArg`    | `uniqueName` is empty                                      |
| `AlreadyExists` | Another world object in this scene graph has `uniqueName`  |
| `OutOfMemory`   | The unique name cannot be stored; `pObject` is unchanged   |

### FindObject

```cpp
XWorldObject *FindObject(const char *uniqueName);
```

Returns a weak pointer to the world object in this scene graph whose unique name is `uniqueName`, or `nullptr` when there is none or `uniqueName` is `nullptr`.

## Events

A scene graph raises its removal events from inside its world's `XWorld::Update`, at the deletion point, on the engine's update thread. The [Scene Graph Events](../../src/CanvasCore/README.md#scene-graph-events) section of the spec describes them. Canvas declares each as a struct for [`AddHandler`](CanvasCore.md#addhandler):

| Event type | Struct | Arguments | Raised when |
|---|---|---|---|
| `ParentRemoved` | `ParentRemovedEvent` | `Object`: the world object | A world object is due for removal: it is attached to a node of a queued world object. After the event's handlers return, the scene graph queues the world object unless a handler attached it elsewhere or detached it, with [`XWorldObject::Attach` or `Detach`](XWorldObject.md#attach-detach). A world object queued before its event is due has none. |
| `ObjectRemoved` | `ObjectRemovedEvent` | `Object`: the world object | A queued world object is about to be deleted. Its handlers drop their references to it and its nodes, and may still read it, such as its final position. |

## Background

### SetBackground, GetBackground

```cpp
void SetBackground(const GfxBackgroundDesc *pDesc);
const GfxBackgroundDesc *GetBackground() const;
```

`SetBackground` copies `*pDesc` as the scene graph's background, which fills the pixels that no geometry covers, and holds the surfaces it refers to: the skybox, stars, and moon textures. `nullptr` sets the default background, opaque black with no skybox. `GetBackground` returns the scene graph's background, never `nullptr`.
