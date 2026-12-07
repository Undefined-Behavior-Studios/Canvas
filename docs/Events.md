# Events

Events are how one part of a game tells others that something happened: a button was clicked, a door opened, a world became active. One event system serves UI graph nodes, world objects, behavior bindings, worlds, and games. Code raises events and handles them, and each event's arguments are [values](#values) that content and scripts read as well as C++.

## Concepts

| Concept | Interface | What it is |
|---|---|---|
| **Event type** | `EventTypeDesc`, `EventTypeId` | A name, registered with Canvas, and the arguments its events carry, such as `Clicked` or `ValueChanged` with a `Float` argument `Value` |
| **Event** | `Event` | One occurrence of an event type: its source and its argument values, which no handler changes |
| **Event state** | `EventState` | Where an event's delivery is: the source whose handlers are being called, the phase, and whether a handler has handled it |
| **Event source** | `XEventSource` | An object that raises events and holds the handlers added to it |
| **Handler** | `XEventHandler` | Code that runs when an event of one type reaches a source |
| **Value** | `Value`, `ValueType` | One typed value: an event argument, or a [behavior parameter](Behaviors.md#parameters) value |

The Canvas specs use three terms for communication:

- An **event** is an event of a registered event type, raised by an event source and delivered to its handlers.
- A **callback** is a call Canvas makes to code the app supplies, which runs before the call returns, such as a behavior's OnDestroy or a handler's `Invoke`. Each handler of an event is called by a callback.
- A **message** is queued communication into Canvas from outside a game's code, such as a message the operating system queues for a window or input the app passes to a UI graph. Canvas processes it later and raises events for what it causes, which may share its name: a UI graph node raises the `KeyDown` event for the `KeyDown` input message that targets it.

A button's node raises `Clicked` when the button is clicked, and the menu's code runs its handler:

```cpp
Canvas::AddHandler<Canvas::ClickedEvent>(pPlayButton,
    [this](const Canvas::Event &, Canvas::EventState &, const Canvas::ClickedEvent &) { StartGame(); });
```

## Values

A value has one of these value types:

| Value type | Value | Examples |
|---|---|---|
| `Bool`, `Int`, `Float` | A `bool`, an `int32_t`, a `float` | `Locked`, `Health`, `OpenAngle` |
| `Int64` | An `int64_t` | The id of a list's item |
| `Vector2`, `Vector3`, `Vector4`, `Color` | Four floats; a `Vector2` or `Vector3` has 0 in its unused components, and a `Color` is linear RGBA | `Offset`, `Tint` |
| `String` | UTF-8 text | `DisplayName` |
| `Enum` | One of the value names its declaration lists, in order | `Inward` or `Outward` |
| `AssetPath` | An asset path, as UTF-8 text | An `Image`, or a bundle to spawn |
| `NodeReference` | A scene node | A door's hinge |
| `BindingReference` | A behavior binding | The switch that opens a door |
| `ObjectReference` | A Canvas object, such as a world object, a world, or a world request, which its user queries for the interface it needs | The world object a world released |

```cpp
struct Value
{
    ValueType Type;
    union
    {
        bool                Bool;
        int32_t             Int;
        int64_t             Int64;
        float               Float;
        float               Vector[4];  // Vector2, Vector3, Vector4, Color
        const char         *Text;       // String, AssetPath, and Enum, by value name
        XSceneNode         *pNode;      // NodeReference
        XBehaviorBinding   *pBinding;   // BindingReference
        XObject      *pObject;    // ObjectReference
    };
};
```

A reference value is a weak pointer. Event arguments take every value type; behavior parameters take the value types their [table](Behaviors.md#parameters) lists.

## Event Types

An event type is registered with Canvas, which assigns it an `EventTypeId`:

```cpp
struct EventArgDesc
{
    const char         *Name;
    ValueType           Type;
    uint32_t            EnumValueCount;     // for an Enum argument
    const char *const  *pEnumValues;        // for an Enum argument, in order
};

struct EventTypeDesc
{
    const char          *Name;
    bool                 Bubbles;           // see Routing
    uint32_t             ArgCount;
    const EventArgDesc  *pArgs;
};

Gem::Result XEngine::RegisterEventType(const EventTypeDesc &desc, EventTypeId *pId);
Gem::Result XEngine::FindEventType(const char *name, EventTypeId *pId);
```

Canvas's event types and the game's share the names of one engine, such as `Clicked` and `Opened`.

`RegisterEventType` copies `desc`. Registering a name again with the same desc returns the same id, and a desc that differs fails with `Gem::Result::InvalidArg`, so the game, a script runtime, and content may each register the types they use. `FindEventType` returns `Gem::Result::NotFound` for a name no one has registered.

Canvas registers its own event types when the engine is created: the [input events and control events](../src/CanvasUI/README.md#events) of UI graph nodes, which the CanvasUI spec defines, and the events of worlds and games, which the CanvasCore spec defines in [World Events](../src/CanvasCore/README.md#world-events) and [Game Events](../src/CanvasCore/README.md#game-events). The game registers its own, such as a door's `Opened`.

**In C++.** A struct declares an event type with a static `Describe` function, which names the type and declares each argument with the member that holds its value, as a behavior class [declares its parameters](Behaviors.md#writing-behaviors):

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

Canvas::RegisterEventType<DoorOpenedEvent>(pEngine);     // at startup
```

Canvas's own event types are declared this way in its headers, such as `Canvas::ClickedEvent`.

## Event Sources

UI graph nodes, world objects, behavior bindings, worlds, and games are event sources, and each exposes the `XEventSource` interface, which `QueryInterface` returns:

```cpp
struct XEventSource : public Gem::XGeneric
{
    GEMMETHOD_(XEngine *, GetEngine)() = 0;

    GEMMETHOD(AddHandler)(EventTypeId type, XEventHandler *pHandler, EventPhase phase = EventPhase::Bubble) = 0;
    GEMMETHOD(RemoveHandler)(EventTypeId type, XEventHandler *pHandler, EventPhase phase = EventPhase::Bubble) = 0;
    GEMMETHOD(RaiseEvent)(EventTypeId type, uint32_t argCount, const Value *pArgs) = 0;
};
```

- **`AddHandler`** adds a handler for one event type, for the `Preview` or `Bubble` phase (see [Routing](#routing)). A handler added for several types, or to several sources, is called for each. Adding a handler again for the same type and phase fails with `Gem::Result::AlreadyExists`, an id Canvas did not assign fails with `Gem::Result::NotFound`, and `EventPhase::Target` fails with `Gem::Result::InvalidArg`.
- **`RemoveHandler`** removes it, and returns `Gem::Result::NotFound` for a handler that was not added.
- **`RaiseEvent`** raises an event of `type` with the arguments in the order the type declares them, and fails with `Gem::Result::InvalidArg` for arguments that do not match. Canvas raises its own event types from the sources they belong to, and the game raises any event type from any source.

Each source's spec lists the event types it raises. A control raises its events from the node it is bound to, so a button's `Clicked` has the button's node as its source.

## Delivery

`RaiseEvent` delivers the event before it returns, to the handlers of each source its [route](#routing) reaches, and to each source's handlers in the order they were added. A handler added during delivery receives the next event; a handler removed during delivery, or that expires during it, is not called again, including for the event being delivered.

A handler may raise events. Each is delivered before its `RaiseEvent` returns, inside the delivery of the event that raised it.

## Handlers

A handler is a GEM interface that the app, the game, or a script runtime implements, and that the sources it is added to hold:

```cpp
struct XEventHandler : public Gem::XGeneric
{
    GEMMETHOD_(void, Invoke)(const Event &event, EventState &state) = 0;
    GEMMETHOD_(bool, IsExpired)() = 0;
};

enum class EventPhase { Preview, Target, Bubble };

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

`Event` describes what happened, and every handler on the route receives the same `Event`, unchanged. `EventState` describes where delivery is: Canvas passes each handler its own state, with the source whose handlers are being called and the phase, and with `Handled` as the handlers before it on the route left it. Canvas reads `Handled` back when the handler returns, and nothing else a handler writes to its state changes delivery. For a button in a panel, the panel's handler of the button's `Clicked` receives the button as the event's `pSource` and the panel as its state's `pCurrent`. For an event that does not bubble, `pCurrent` is always the event's source.

**Expired handlers.** A handler is **expired** once it will never run again, such as a handler whose behavior was destroyed, and `IsExpired` returns `true` from then on. The handler decides when it expires, so a handler that cannot reach the sources it was added to, which may already be released, retires without them. A source releases an expired handler instead of calling it, as it delivers an event to it. A source that holds twice the handlers it held after it last released its expired handlers releases each of them at the next `Update` that updates it. Canvas calls `IsExpired` on the source's [callback thread](#threads), from inside `RaiseEvent` and `Update`. A source therefore holds, at each `Update`, at most about twice the handlers that have not expired, and adding a handler costs constant time.

**In C++.** `Canvas::AddHandler` adds a function, such as a lambda, as a handler for the event type a struct declares, and calls it with the event, its state, and its arguments copied into the struct's members:

```cpp
template <class TEvent, class F>
Gem::Result Canvas::AddHandler(Gem::XGeneric *pSource, F &&handler,
    XEventHandler **ppHandler = nullptr, EventPhase phase = EventPhase::Bubble);
```

`AddHandler` takes any Canvas object, such as a UI graph node or a binding, and queries it for `XEventSource`, returning `Gem::Result::NoInterface` for an object that is not an event source. It builds the handler object in the caller's module, so the function is created, called, and destroyed there, and only `XEventHandler` crosses the library boundary. It returns `Gem::Result::NotFound` when the struct's event type is not registered with the source's engine. `ppHandler` receives the handler, for a caller that removes it later; a handler that lives as long as its source needs no removal. A handler `AddHandler` builds never expires.

`Canvas::RaiseEvent(Gem::XGeneric *pSource, const TEvent &args)` raises the event a struct declares from any event source, with its members as the arguments.

## Routing

An event is delivered to the handlers of its source. An event type that **bubbles**, as its desc declares, is also delivered to the ancestors of a UI graph node that raises it:

1. **Preview**: to each ancestor, from the root down, calling the handlers added for the `Preview` phase.
2. **Target**: to the source, calling its `Preview` handlers and then its `Bubble` handlers.
3. **Bubble**: to each ancestor, from the source's parent up, calling the handlers added for the `Bubble` phase.

A handler that sets `Handled` stops the route after the source whose handlers are being called. An event of a type that does not bubble, and every event of a world object, binding, world, or game, has only the target phase.

A panel therefore handles the clicks of every button beneath it with one handler, and a scroll view's preview handler takes a drag that starts on one of its items, setting `Handled` so that the item does not receive it. CanvasUI defines which of its event types bubble, and how a control's own handling of input orders with the handlers of its node.

## Lifetime and References

| Holder | Holds | Reference |
|---|---|---|
| Source | Each handler added to it | Strong, until it is removed, the source releases it once it expires, or the source is released |
| Event and event state | The event's source and reference arguments, and the state's current source | Weak, valid for the duration of the `Invoke` that receives them |
| Engine | Each registered event type | Until the engine is released |

A handler that holds a strong pointer to its own source, or to an ancestor of it, keeps the source alive, since the source holds the handler. A handler holds weak pointers to the nodes, world objects, and bindings it uses, and finds them again when it runs.

## Threads

Every source has a [callback thread](../src/CanvasCore/README.md#threads):

| Source | Callback thread |
|---|---|
| A world, and its world objects and their bindings | The world's callback thread |
| A UI graph node, and its bindings | Its world's callback thread; for a UI graph created on its own, the UI graph's callback thread |
| A game | The game's callback thread |

`RaiseEvent` is bound to the source's callback thread, and every handler is called on it. Called from another thread, it changes nothing and returns `Gem::Result::WrongThread`. A world object raises events only while it is active in a world: `RaiseEvent` on an inactive world object or one of its bindings, or on a world object in no world, such as one being built or one released from its world, changes nothing and returns `Gem::Result::Unavailable`. `AddHandler` and `RemoveHandler` are calls on the source's [exclusion group](../src/CanvasCore/README.md#exclusion-groups).

## Events and Behaviors

A [behavior binding](Behaviors.md#behavior-bindings) is an event source: a behavior raises its events through its binding, such as a lever's `Toggled`, and handles events by adding handlers, such as a door adding a handler for its lever's `Toggled`. A behavior class adds a handler with `BehaviorBase::Listen`, which calls a member function only while the behavior's binding is enabled and neither removed nor pending release, and which [expires](#handlers) at OnDestroy (see [Writing Behaviors](Behaviors.md#writing-behaviors)).

## Where Each Part Is Specified

| Spec | Specifies |
|---|---|
| This document | Values, event types, sources, delivery, handlers, routing, lifetime, and threads |
| CanvasCore | `XEventSource`, `XEventHandler`, `XEngine::RegisterEventType`, and the events worlds and games raise |
| CanvasUI | The input and control event types, which bubble, and how controls handle input with the handlers of their node |
| Behaviors | Bindings as sources, and `BehaviorBase::Listen` |

## Future Directions

These are aspirational goals, not part of the spec:

- **Connections in content.** A bundle will list connections, each a source, an event type, a target, and an action, such as a lever's `Toggled` opening a door, so that designers wire a level with no code. Tools will author them and the content pipeline will import them.
- **Actions.** A connection's target will run an action that a behavior type declares, such as a door's `Open`, with arguments from the event or from the connection.
- **Script handlers.** A script runtime will add handlers through `XEventHandler`, and read event arguments as values.

## Open Issues

1. **World-wide handlers.** Whether a handler may receive an event type from every source of a world, such as every door's `Opened`, or only from the sources it is added to.
2. **Deferred delivery.** Whether a handler may ask to receive an event at its source's next update, as an option of the event system.
