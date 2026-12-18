# XEngine

The object that holds an app's graphics device, [renderer](XRenderer.md), and [game session](XGameSession.md), updates the game session, and logs. It makes its game session, and creates the objects its game session does not make. Each object it or its game session makes is registered with it, and holds a weak pointer to it, which `XObject::GetEngine` returns.

Inherits `Gem::XGeneric`. Created by [`CreateEngine`](CanvasCore.md#createengine).

## Graphics

### GetGfxDevice, GetRenderer

```cpp
XGfxDevice *GetGfxDevice();
XRenderer *GetRenderer();
```

`GetGfxDevice` returns a weak pointer to the engine's graphics device, which [`CreateEngine`](CanvasCore.md#createengine) created with the engine's graphics backend, and which the worlds and UI graphs of the engine's game session use. `GetRenderer` returns a weak pointer to the engine's [renderer](XRenderer.md), named `Renderer`, which `CreateEngine` created on that device. Both return `nullptr` for an engine created with no graphics backend. The engine holds both until its release.

## Game Sessions

### EmplaceGameSession, RemoveGameSession

```cpp
Gem::Result EmplaceGameSession(const char *name, _Out_opt_ XGameSession **ppSession);
Gem::Result RemoveGameSession(XGameSession *pSession);
```

`EmplaceGameSession` makes a [game session](XGameSession.md) in the engine, one run of a game, with no worlds, named `name`, or `GameSession` when it is `nullptr`. The engine retains the session, and updates it, until `RemoveGameSession`. `ppSession`, which may be `nullptr`, receives a strong reference to it. `RemoveGameSession` takes the session out of the engine, which no longer updates it and releases its strong reference; the session keeps its worlds and UI graphs, and is destroyed when its last strong reference is released. Releasing the engine's last reference releases the worlds and UI graphs of its sessions, and then the sessions, so a session the app retains beyond its engine exists without them.

An app usually runs one game session. An engine has several when separate runs share its graphics device, renderer, and loaded content, such as an editor's edit session beside a play-in-editor session; the [Game Sessions](../../src/CanvasCore/README.md#game-sessions) section of the spec describes them.

| Result           | When                                                                  |
|------------------|-----------------------------------------------------------------------|
| `BadPointer`     | `RemoveGameSession`: `pSession` is `nullptr` |
| `NotFound`       | `RemoveGameSession`: `pSession` is a game session that doesn't belong to the engine |

On failure, `*ppSession` is `nullptr` when `ppSession` is not `nullptr`.

### Update

```cpp
Gem::Result Update(float dtime);
```

Updates the engine's game session, as [Game Session Update](../../src/CanvasCore/README.md#game-session-update) describes: the session's pending world activation, its active world, as [`XWorld::Update`](XWorld.md#update) does, and then its own UI graphs, as [`XUIGraph::Update`](XUIGraph.md#update) does. An engine with several game sessions updates them in the order they were emplaced. `dtime` is the real time since the previous call, in seconds. The app calls it once per frame.

| Result        | When                                                              |
|---------------|-------------------------------------------------------------------|
| `Unavailable` | `Update` is called from inside `Update`, such as from an event handler; it changes nothing |

`Update` returns the first failure of a game session's update, and updates no game session after it.

## Creating Objects

Each method below creates an object, registers it with the engine, and gives it the name `name`, for logs and debugging. `*ppObject`, or the method's other `X**` parameter, receives the object. Each returns `BadPointer` when that parameter is `nullptr`, and `OutOfMemory` when the object cannot be created.

### CreateSceneNode

```cpp
Gem::Result CreateSceneNode(XSceneNode **ppNode, const char *name = nullptr);
```

Creates a [scene node](XSceneNode.md) with the identity transform, no parent, no children, and no bound elements.

### CreateWorldObject

```cpp
Gem::Result CreateWorldObject(XModel *pModel, XWorldObject **ppObject, const char *name = nullptr);
```

Creates a [world object](XWorldObject.md) in no world, which [`XWorld::AddWorldObject`](XWorld.md#addworldobject) adds to a world. When `pModel` is not `nullptr`, the world object is an [instance](../../src/CanvasCore/README.md#instantiation) of it: its root node is a new instance root with no parent, under which the instance has one scene node per model node with its elements, and the instance root holds the instance's [animation controller](XAnimationController.md) when the model has animation clips. When `name` is `nullptr`, the world object takes `pModel`'s name. When `pModel` is `nullptr`, the world object is empty: it has no root node until [`XWorldObject::SetRootNode`](XWorldObject.md#getrootnode-setrootnode) gives it one.

| Result       | When                                                        |
|--------------|-------------------------------------------------------------|
| `InvalidArg` | `pModel` was created by another engine                      |

### CreateCamera, CreateLight, CreateMeshInstance

```cpp
Gem::Result CreateCamera(XCamera **ppCamera, const char *name = nullptr);
Gem::Result CreateLight(LightType type, XLight **ppLight, const char *name = nullptr);
Gem::Result CreateMeshInstance(XMeshInstance **ppMeshInstance, const char *name = nullptr);
```

Create a camera, a light of type `type`, or a mesh instance, each a scene element bound to no node until [`XSceneNode::BindElement`](XSceneNode.md#bindelement) binds it.

### CreateModelBuilder

```cpp
Gem::Result CreateModelBuilder(XGfxDevice *pDevice, XModelBuilder **ppBuilder, const char *name = nullptr);
```

Creates a builder that produces [models](XModel.md) whose GPU resources are on `pDevice`. Returns `BadPointer` when `pDevice` is `nullptr`.

### CreateFont

```cpp
Gem::Result CreateFont(const uint8_t *pTTFData, size_t dataSize, const char *name, XFont **ppFont);
```

Creates a [font](XFont.md) from the `dataSize` bytes of TrueType data at `pTTFData`, named `name`. Returns `BadPointer` when `pTTFData` or `ppFont` is `nullptr`, and the failure from creating the font or reading its data. On failure, `*ppFont` is `nullptr`.

### CreateUITextElement

```cpp
Gem::Result CreateUITextElement(XUITextElement **ppElement, const char *name = nullptr);
```

Creates a [text element](XUITextElement.md), named `name`, or `UITextElement` when `name` is `nullptr`, bound to no node until [`XUINode::BindElement`](XUINode.md#bindelement) binds it. Returns `BadPointer` when `ppElement` is `nullptr`, and `OutOfMemory` when the element cannot be created. On failure, `*ppElement` is `nullptr`.

## Event Types

### RegisterEventType, FindEventType

```cpp
Gem::Result RegisterEventType(const EventTypeDesc &desc, EventTypeId *pId);
Gem::Result FindEventType(const char *name, EventTypeId *pId);
```

`RegisterEventType` registers the [event type](../Events.md#event-types) `desc` describes, copying it, and `*pId` receives its id, when `pId` is not `nullptr`. Registering a name again with the same desc returns the same id, so the game, a script runtime, and content may each register the types they use. `FindEventType` returns the id of a registered type in `*pId`. Both may be called from any thread. The engine registers the [world events](XWorld.md#events) when it is created. [`Canvas::RegisterEventType`](CanvasCore.md#registereventtype) registers a type declared as a struct.

```cpp
struct EventArgDesc
{
    const char         *Name;
    ValueType           Type;
    uint32_t            EnumValueCount;     // for an Enum argument, and 0 for any other
    const char *const  *pEnumValues;        // for an Enum argument, in order
};

struct EventTypeDesc
{
    const char          *Name;              // such as "Clicked"
    bool                 Bubbles;           // whether a UI node's event reaches its ancestors
    uint32_t             ArgCount;
    const EventArgDesc  *pArgs;
};
```

| Result        | When                                                                                       |
|---------------|--------------------------------------------------------------------------------------------|
| `InvalidArg`  | `RegisterEventType`: `desc` has no name, an argument with no name or the name of another argument, an argument whose type is not a `ValueType`, an `Enum` argument with no value names, an argument of another type with value names, or `ArgCount` arguments and a `nullptr` `pArgs`; or the name is registered with another desc |
| `OutOfMemory` | `RegisterEventType`: the type cannot be registered                                         |
| `BadPointer`  | `FindEventType`: `name` or `pId` is `nullptr`                                              |
| `NotFound`    | `FindEventType`: no type is registered with `name`                                         |

## Registration and Logging

### RegisterObject, UnregisterObject

```cpp
Gem::Result RegisterObject(XObject *pObject);
Gem::Result UnregisterObject(XObject *pObject);
```

Add an object to the engine's registry and take it out. `XObject::Register` and `Unregister` call them; the app calls those instead.

### GetLogger

```cpp
XLogger *GetLogger();
```

Returns a weak pointer to the logger passed to `CreateEngine`, or `nullptr` when there is none.
