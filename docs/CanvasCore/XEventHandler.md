# XEventHandler

Code that runs when an [event](../Events.md) reaches a source it was added to. The app, the game, or a script runtime implements `XEventHandler`, and each [event source](XEventSource.md) it is added to holds it. [`AddHandler`](CanvasCore.md#addhandler) builds one from a function.

Inherits `Gem::XGeneric`. Implemented outside Canvas.

## Methods

### Invoke

```cpp
void Invoke(const Event &event, EventState &state);
```

Called for each event of a type and phase the handler is added for, on the source's [callback thread](../../src/CanvasCore/README.md#callback-threads), from inside the `RaiseEvent` that delivers it.

```cpp
struct Event
{
    EventTypeId     Type;
    XEventSource   *pSource;        // weak pointer: the source that raised it
    uint32_t        ArgCount;
    const Value    *pArgs;          // in the order the type declares them
};

struct EventState
{
    XEventSource   *pCurrent;       // weak pointer: the source whose handlers are being called
    EventPhase      Phase;
    bool            Handled;        // set by a handler to stop routing
};
```

Every handler on the event's route receives the same `event`. Each receives its own `state`, with `Handled` as the handlers before it left it, and Canvas reads `Handled` back when `Invoke` returns. The event's source and reference arguments, and the state's current source, are weak pointers, valid during `Invoke`. A handler may call any method of the source's [exclusion group](../../src/CanvasCore/README.md#exclusion-groups) except an `Update`.

### IsExpired

```cpp
bool IsExpired();
```

Returns `true` once the handler will never run again, such as a handler whose behavior was destroyed, and from then on. A source releases an expired handler instead of calling it, and releases the expired handlers it holds at the `Update` that updates it once it holds twice the handlers it held after it last released them. Canvas calls `IsExpired` on the source's callback thread, from inside `RaiseEvent` and `Update`.
