# CanvasCore

The reference for [`CanvasCore.h`](../../src/Inc/CanvasCore.h), part of the [Canvas API reference](../CanvasReference.md), which gives the conventions every page follows. Each interface has its own page, and the functions are described below. The [CanvasCore spec](../../src/CanvasCore/README.md) describes the concepts the API works with, such as worlds, world objects, and threads, and each page links to it rather than repeating it.

Every interface follows the CanvasCore [thread rules](../../src/CanvasCore/README.md#threads).

## Interfaces

| Interface                                         | Description                                |
|---------------------------------------------------|--------------------------------------------|
| [`XAnimationController`](XAnimationController.md) | The playback of a model instance's clips   |
| [`XCamera`](XCamera.md)                           | A perspective camera                       |
| [`XCanvas`](XCanvas.md)                           | The object that creates every other object |
| [`XCanvasElement`](XCanvasElement.md)             | An object registered with a canvas         |
| [`XCanvasPlugin`](XCanvasPlugin.md)               | The entry point of a plugin module         |
| [`XEventHandler`](XEventHandler.md)               | Code that runs when an event is raised     |
| [`XEventSource`](XEventSource.md)                 | An object that raises events               |
| [`XFont`](XFont.md)                               | A TrueType font                            |
| [`XLight`](XLight.md)                             | A light                                    |
| [`XLogger`](XLogger.md)                           | The log sink the app implements            |
| [`XMeshInstance`](XMeshInstance.md)               | A mesh placed in a world                   |
| [`XModel`](XModel.md)                             | A template for world objects               |
| [`XModelBuilder`](XModelBuilder.md)               | Builds models                              |
| [`XNamedElement`](XNamedElement.md)               | An object with a name                      |
| [`XSceneElement`](XSceneElement.md)               | Something a scene node places in a world   |
| [`XSceneNode`](XSceneNode.md)                     | A node in a scene graph                    |
| [`XSkeletonInstance`](XSkeletonInstance.md)       | The pose of a skeleton in a model instance |
| [`XUIElement`](XUIElement.md)                     | Something a UI graph node draws            |
| [`XUIGraph`](XUIGraph.md)                         | A tree of screen-space UI                  |
| [`XUIGraphNode`](XUIGraphNode.md)                 | A node in a UI graph                       |
| [`XUIRectElement`](XUIRectElement.md)             | A filled rectangle in a UI graph           |
| [`XUITextElement`](XUITextElement.md)             | Text in a UI graph                         |
| [`XWorld`](XWorld.md)                             | A world and its world objects              |
| [`XWorldObject`](XWorldObject.md)                 | A world object                             |

## Functions

### CreateCanvas

```cpp
Gem::Result CreateCanvas(XLogger *pLogger, XCanvas **ppCanvas);
```

Creates a [canvas](XCanvas.md), the object that creates every other CanvasCore object and loads graphics plugins. The canvas holds `pLogger`, which may be `nullptr`, and logs to it from any thread, as the [thread rules](../../src/CanvasCore/README.md#threads) describe. `*ppCanvas` receives the canvas.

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

The [events](../Events.md) spec describes event types, sources, handlers, delivery, and routing. A value, such as an event argument, is a `Value`:

```cpp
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
        XSceneNode         *pNode;      // NodeReference
        XBehaviorBinding   *pBinding;   // BindingReference
        XCanvasElement     *pObject;    // ObjectReference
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
| `XSceneNode *`, `XBehaviorBinding *`, `XCanvasElement *` | `NodeReference`, `BindingReference`, `ObjectReference` |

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

Canvas declares its own event types this way, such as the [world events](XWorld.md#events) `ParentReleasedEvent` and `ActiveCameraLostEvent`.

### RegisterEventType

```cpp
template <class TEvent>
Gem::Result RegisterEventType(XCanvas *pCanvas, EventTypeId *pId = nullptr);
```

Registers the event type `TEvent::Describe` declares with `pCanvas`, as [`XCanvas::RegisterEventType`](XCanvas.md#registereventtype-findeventtype) does, and returns its results. Returns `BadPointer` when `pCanvas` is `nullptr`.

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
| `NotFound`    | `TEvent`'s type is not registered with the source's canvas          |
| `OutOfMemory` | The handler cannot be built                                         |

It also returns the results of `XEventSource::AddHandler`.

### RaiseEvent

```cpp
template <class TEvent>
Gem::Result RaiseEvent(Gem::XGeneric *pSource, const TEvent &args);
```

Raises `TEvent`'s event type from `pSource`, with the members of `args` as the arguments, as [`XEventSource::RaiseEvent`](XEventSource.md#raiseevent) does. Returns `BadPointer`, `NoInterface`, and `NotFound` as `AddHandler` does, and the results of `XEventSource::RaiseEvent`.
