# XEventSource

An object that raises [events](../Events.md) and holds the handlers added to them. Worlds, world objects, and UI nodes are event sources, and each returns `XEventSource` from `QueryInterface`. A source holds each handler added to it until the handler is removed, the source releases it once it [expires](../Events.md#handlers), or the source is released.

Inherits `Gem::XGeneric`. Most code adds handlers and raises events with the [`AddHandler`](CanvasCore.md#addhandler) and [`RaiseEvent`](CanvasCore.md#raiseevent) functions, which take an event type declared as a struct; the methods below take an `EventTypeId` and `Value` arguments.

## Methods

### GetEngine

```cpp
XEngine *GetEngine();
```

Returns a weak pointer to the engine whose event types the source raises.

### AddHandler, RemoveHandler

```cpp
Gem::Result AddHandler(EventTypeId type, XEventHandler *pHandler, EventPhase phase = EventPhase::Bubble);
Gem::Result RemoveHandler(EventTypeId type, XEventHandler *pHandler, EventPhase phase = EventPhase::Bubble);
```

`AddHandler` adds `pHandler` for the events of `type` in `phase`, which is `Preview` or `Bubble`, as [Routing](../Events.md#routing) describes, and holds it. A handler added for several types, phases, or sources is called for each. `RemoveHandler` removes it and releases it. A handler added during the delivery of an event receives the next event, and one removed during delivery is not called again, including for the event being delivered. Both are called on the engine's [update thread](../../src/CanvasCore/README.md#the-update-thread).

| Result          | When                                                              |
|-----------------|-------------------------------------------------------------------|
| `BadPointer`    | `AddHandler`: `pHandler` is `nullptr`                             |
| `InvalidArg`    | `AddHandler`: `phase` is `EventPhase::Target`                     |
| `NotFound`      | `AddHandler`: the engine did not assign `type`                    |
| `AlreadyExists` | `AddHandler`: `pHandler` is added for `type` and `phase` already  |
| `OutOfMemory`   | `AddHandler`: the handler cannot be added                         |
| `NotFound`      | `RemoveHandler`: `pHandler` is not added for `type` and `phase`   |

### RaiseEvent

```cpp
Gem::Result RaiseEvent(EventTypeId type, uint32_t argCount, const Value *pArgs);
```

Raises an event of `type` from this source, with the `argCount` values at `pArgs` as its arguments, in the order the type declares them, and delivers it before it returns, as [Delivery](../Events.md#delivery) and [Routing](../Events.md#routing) describe. A handler may raise events, which are delivered inside the delivery of the event that raised them.

`RaiseEvent` is bound to the source's [callback thread](../../src/CanvasCore/README.md#callback-threads): its world's for a world, a world object in a world, or a node of a world's UI graph, and its UI graph's for a node of one of a game session's own UI graphs, made with `XGameSession::EmplaceUIGraph`. A world object raises events only while it is active in a world.

| Result        | When                                                                                   |
|---------------|----------------------------------------------------------------------------------------|
| `NotFound`    | The engine did not assign `type`                                                       |
| `InvalidArg`  | The arguments do not match the type: their count, a value type, an `Enum` value name that the type does not list, or a `String`, `AssetPath`, or `Enum` value with no text |
| `WrongThread` | `RaiseEvent` is called from a thread other than the source's callback thread; it changes nothing |
| `Unavailable` | The source is a world object in no world, or an inactive world object; it changes nothing |
| `OutOfMemory` | The event's route cannot be built                                                      |
