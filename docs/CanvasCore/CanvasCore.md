# CanvasCore

The reference for [`CanvasCore.h`](../../src/Inc/CanvasCore.h), part of the [Canvas API reference](../CanvasReference.md), which gives the conventions every page follows. Each interface has its own page, and the functions are described below. The [CanvasCore spec](../../src/CanvasCore/README.md) describes the concepts the API works with, such as worlds, world objects, and threads, and each page links to it rather than repeating it.

Every interface follows the CanvasCore [thread rules](../../src/CanvasCore/README.md#threads).

## Interfaces

| Interface                                         | Description                                |
|---------------------------------------------------|--------------------------------------------|
| [`XAnimationController`](XAnimationController.md) | The playback of a template instance's clips |
| [`XAssetLibrary`](XAssetLibrary.md)               | Creates the engine's assets                |
| [`XCamera`](XCamera.md)                           | A perspective camera                       |
| [`XEngine`](XEngine.md)                           | Holds an app's device, renderer, session   |
| [`XEventHandler`](XEventHandler.md)               | Code that runs when an event is raised     |
| [`XEventSource`](XEventSource.md)                 | An object that raises events               |
| [`XFont`](XFont.md)                               | A TrueType font                            |
| [`XGameSession`](XGameSession.md)                 | One run of a game: its worlds and UI graphs |
| [`XLight`](XLight.md)                             | A light                                    |
| [`XLogger`](XLogger.md)                           | The log sink the app implements            |
| [`XMeshInstance`](XMeshInstance.md)               | A mesh placed in a world                   |
| [`XObject`](XObject.md)                           | An object registered with an engine        |
| [`XPlugin`](XPlugin.md)                           | The entry point of a plugin module         |
| [`XRenderer`](XRenderer.md)                       | Draws frames of views                      |
| [`XSceneElement`](XSceneElement.md)               | A leaf on a node of a world object         |
| [`XSceneGraph`](XSceneGraph.md)                   | A world's world objects and background     |
| [`XSceneNode`](XSceneNode.md)                     | A node of a world object, as an object     |
| [`XSkeletonInstance`](XSkeletonInstance.md)       | The pose of a skeleton in an instance      |
| [`XUIElement`](XUIElement.md)                     | Something a UI node draws                  |
| [`XUIGraph`](XUIGraph.md)                         | A tree of screen-space UI                  |
| [`XUINode`](XUINode.md)                           | A node in a UI graph                       |
| [`XUITextElement`](XUITextElement.md)             | Text in a UI graph                         |
| [`XWorld`](XWorld.md)                             | A scene graph and its UI graphs            |
| [`XWorldObject`](XWorldObject.md)                 | A world object                             |
| [`XWorldObjectTemplate`](XWorldObjectTemplate.md) | A template for world objects               |

## Functions

### CreateEngine

```cpp
Gem::Result CreateEngine(const EngineDesc &desc, XEngine **ppEngine);

struct EngineDesc
{
    XLogger        *pLogger = nullptr;
    XGfxBackend    *pGraphicsBackend = nullptr;                 // nullptr for an engine with no graphics
    GfxValidation   GraphicsValidation = GfxValidation::Off;    // the validation of the engine's graphics device
};
```

Creates an [engine](XEngine.md), the object that holds an app's graphics device, renderer, and game session. The engine holds `desc.pLogger`, which may be `nullptr`, and logs to it from any thread, as the [thread rules](../../src/CanvasCore/README.md#threads) describe. With `desc.pGraphicsBackend`, the engine holds the backend, creates its graphics device with it, with `desc.GraphicsValidation`, and creates its renderer on that device; [`XEngine::GetGfxDevice`](XEngine.md#getgfxdevice-getrenderer) and `GetRenderer` return them. `*ppEngine` receives the engine.

| Result       | When                                                              |
|--------------|-------------------------------------------------------------------|
| `BadPointer` | `ppEngine` is `nullptr`                                           |
| Other        | The backend's failure to create the device, such as `InvalidArg` for a `GraphicsValidation` that is not a `GfxValidation` value, or `Unavailable` for one the backend cannot provide; or the renderer's failure |

On failure, `*ppEngine` is `nullptr`.

### LoadPluginLibrary

```cpp
Gem::Result LoadPluginLibrary(const char *path, XPlugin **ppPlugin);
```

Loads the plugin library at `path`, such as `CanvasGfx12.dll`, and calls its `CreateCanvasPlugin` factory. `*ppPlugin` receives the library's [plugin](XPlugin.md), whose family interface, such as `XGfxBackend`, creates the objects the library implements. A loaded library stays loaded until the process exits. `LoadPluginLibrary` may be called from any thread.

| Result               | When                                                  |
|----------------------|-------------------------------------------------------|
| `BadPointer`         | `path` or `ppPlugin` is `nullptr`                     |
| `PluginLoadFailed`   | The library does not load                            |
| `PluginProcNotFound` | The library has no `CreateCanvasPlugin` export        |
| Other                | The factory's failure, or `OutOfMemory`               |

On failure, `*ppPlugin` is `nullptr`.

### Log Functions

```cpp
void LogTrace(XLogger *pLogger, const char *format, ...);
void LogDebug(XLogger *pLogger, const char *format, ...);
void LogInfo(XLogger *pLogger, const char *format, ...);
void LogWarn(XLogger *pLogger, const char *format, ...);
void LogError(XLogger *pLogger, const char *format, ...);
void LogCritical(XLogger *pLogger, const char *format, ...);
```

Each passes a `printf`-style message to `pLogger->Log` at the `LogLevel` it names, and does nothing when `pLogger` is `nullptr`.

## Events

The [events](../Events.md) spec describes event types, sources, handlers, delivery, and routing. A value, such as an event argument, is a `Value`, and a node reference in one is a `NodeReference`, a world object, held weakly, and the index of one of its nodes:

```cpp
struct NodeReference
{
    XWorldObject   *pObject;
    uint32_t        Index;
};

struct Value
{
    ValueType Type;
    union
    {
        bool                Bool;
        int32_t             Int;
        float               Float;
        float               Vector[4];  // Vector2, Vector3, Vector4, Color
        const char         *Text;       // String, AssetPath, and Enum, by value name
        NodeReference       Node;       // NodeReference
        XBehaviorBinding   *pBinding;   // BindingReference
        XObject            *pObject;   // ObjectReference
    };
};
```

The functions below handle and raise the events of a type that a struct declares with a static `Describe` function. `Describe` names the type with `EventTypeBuilder::Name`, makes it bubble with `Bubbles`, and declares each argument with `Arg`, with the member that holds its value:

| Member type | Argument type |
|---|---|
| `bool`, `int32_t`, `float` | `Bool`, `Int`, `Float` |
| `float[2]`, `float[3]` | `Vector2`, `Vector3` |
| `float[4]` | `Vector4`, or the `Color` that `Arg` names |
| `const char *` | `String`, or the `AssetPath` that `Arg` names; text a handler receives is valid during the handler's call |
| An enum type | `Enum`, with the value names `Arg` lists in the order of the enum's values |
| `NodeReference`, `XBehaviorBinding *`, `XObject *` | `NodeReference`, `BindingReference`, `ObjectReference` |

```cpp
struct DoorOpenedEvent
{
    float Speed = 0.0f;

    static void Describe(Canvas::EventTypeBuilder<DoorOpenedEvent> &type)
    {
        type.Name("Opened")
            .Arg("Speed", &DoorOpenedEvent::Speed);
    }
};
```

Canvas declares its own event types this way, such as the [scene graph event](XSceneGraph.md#events) `ParentRemovedEvent`.

### RegisterEventType

```cpp
template <class TEvent>
Gem::Result RegisterEventType(XEngine *pEngine, EventTypeId *pId = nullptr);
```

Registers the event type `TEvent::Describe` declares with `pEngine`, as [`XEngine::RegisterEventType`](XEngine.md#registereventtype-findeventtype) does, and returns its results. Returns `BadPointer` when `pEngine` is `nullptr`.

### AddHandler

```cpp
template <class TEvent, class F>
Gem::Result AddHandler(Gem::XGeneric *pSource, F &&handler,
    XEventHandler **ppHandler = nullptr, EventPhase phase = EventPhase::Bubble);
```

Adds a handler for `TEvent`'s event type to `pSource`, any Canvas object that is an [event source](XEventSource.md), which calls `handler(const Event &, EventState &, const TEvent &)` with the event's arguments copied into a `TEvent`'s members. The handler is built in the caller's module, so `handler` is copied, called, and destroyed there, and it never expires. `*ppHandler` receives the handler, for a caller that removes it with [`XEventSource::RemoveHandler`](XEventSource.md#addhandler-removehandler).

| Result        | When                                                                |
|---------------|---------------------------------------------------------------------|
| `BadPointer`  | `pSource` is `nullptr`                                              |
| `NoInterface` | `pSource` is not an event source                                    |
| `NotFound`    | `TEvent`'s type is not registered with the source's engine          |
| `OutOfMemory` | The handler cannot be built                                         |

It also returns the results of `XEventSource::AddHandler`.

### RaiseEvent

```cpp
template <class TEvent>
Gem::Result RaiseEvent(Gem::XGeneric *pSource, const TEvent &args);
```

Raises `TEvent`'s event type from `pSource`, with the members of `args` as the arguments, as [`XEventSource::RaiseEvent`](XEventSource.md#raiseevent) does. Returns `BadPointer`, `NoInterface`, and `NotFound` as `AddHandler` does, and the results of `XEventSource::RaiseEvent`.
