# Behaviors

Behaviors are the game's own logic on things in worlds and UI. Canvas's elements do their own work, such as a mesh instance drawing its mesh and a button raising its clicks as events; behaviors add what the game itself does. A **behavior type** names something the game adds, such as `Door`, `Spawner`, or `Pickup`, and declares its parameters. A **behavior binding** binds a behavior type to a world object or a UI graph node, with values for its parameters, and the game's code, native or scripted, carries out each type. An app binds `Door` to a door's world object with an `OpenAngle` of 90, and the game's `Door` behavior opens the door to that angle.

## Concepts

| Concept | What it is |
|---|---|
| **Behavior type** | A name, such as `Door`, and a schema, registered with a canvas |
| **Schema** | A behavior type's parameters, each with a name, a parameter type, and a default |
| **Behavior binding** | One use of a behavior type by a behavior host, with a value for each parameter (`XBehaviorBinding`) |
| **Behavior host** | What behavior bindings are bound to: a world object or a UI graph node (`XBehaviorHost`) |
| **Behavior** | The game's code that carries out a behavior type for one binding: its lifecycle callbacks and runtime state (`XBehavior`) |
| **Behavior factory** | Creates the behavior for each binding of its behavior type (`XBehaviorFactory`) |

## Behavior Hosts

A behavior binding is bound to a **behavior host**, which holds any number of bindings, including several of one type. Each binding is an instance of `XBehaviorBinding` with a behavior type, such as a door's world object holding one binding of type `Door` and one of type `Lockable`. World objects and UI graph nodes are behavior hosts, and each exposes the `XBehaviorHost` interface, which `QueryInterface` returns. A UI graph node's bindings act on the elements it holds, such as a node holding a `Slider` element and a `VolumeSlider` binding that sets the game's volume from the slider's value.

The app adds and removes bindings through `XBehaviorHost` (see [Adding Bindings](#adding-bindings)). Instantiating a bundle adds the bindings the bundle declares to the world objects and UI graph nodes it creates.

## Elements and Behaviors

Elements and behaviors work at different levels:

- **Elements** are what a thing is, provided by Canvas: a mesh instance draws a mesh, and a light lights the scene.
- **Behaviors** are what a thing does, provided by the game: a door swings open when the player approaches.

A door is a world object whose nodes hold its frame, its hinge, and their mesh instances, with a `Door` binding:

```
[FrontDoor]          world object: a behavior host
  (Frame)            node, with a mesh instance
   +-- (Hinge)       node, with a mesh instance for the door panel
  binding:           Door { OpenAngle = 90, Hinge = (Hinge) }
```

The `Door` behavior turns the `Hinge` node, which its `Hinge` parameter names, and the mesh instances draw the frame and panel wherever the nodes are. Elements are bound to nodes; behavior bindings are bound to world objects and UI graph nodes.

## Parameters

A schema's parameters each have one of the [value types](Events.md#values) events use, except `Int64` and `ObjectReference`, and two reference types are scoped to the binding's world object:

| Value type | In a parameter | Examples |
|---|---|---|
| `Bool`, `Int`, `Float`, `Vector2`, `Vector3`, `Vector4`, `Color`, `String`, `Enum`, `AssetPath` | A value of the type | `Locked`, `OpenAngle`, `Tint`, `DisplayName` |
| `NodeReference` | A scene node of the binding's world object | A door's hinge |
| `BindingReference` | Another binding of the binding's world object, or of a world object its instantiation created | The switch that opens a door |

A parameter is a single value or an **array** of values of its parameter type, as its schema declares, such as waypoints or a spawn list.

A binding's parameter values are set when it is created, and the bindings created from one bundle share them. A behavior's runtime state belongs to the behavior.

**Enums.** A schema lists an enum parameter's values by name, in order. A binding holds one of them, and `XBehaviorBinding::GetEnumParam` returns its index in that order, and `GetEnumParamName` its name. A behavior converts the index to an enum type of its own whose values are in the same order, such as with the template `Canvas::GetEnumParam`, which the game instantiates for its own enum type:

```cpp
FruitFlavor flavor;
Canvas::GetEnumParam(pBinding, "Flavor", 0, &flavor);    // the schema lists Grape, Cherry, Lime
```

## Behavior Types and Factories

A behavior type is registered with a canvas, with the factory that creates its behaviors when the type has one:

```cpp
struct BehaviorParamDesc
{
    const char         *Name;
    ValueType           Type;
    bool                IsArray;
    Value               Default;        // the default of a single value; an array's default is empty
    uint32_t            EnumValueCount; // for an Enum parameter
    const char *const  *pEnumValues;    // for an Enum parameter, in order
};

struct BehaviorTypeDesc
{
    const char               *Name;
    uint32_t                  ParamCount;
    const BehaviorParamDesc  *pParams;
};

Gem::Result XCanvas::RegisterBehaviorType(const BehaviorTypeDesc &desc, XBehaviorFactory *pFactory = nullptr);
```

`BehaviorTypeDesc` and `BehaviorParamDesc` hold the schema as plain data, which `RegisterBehaviorType` copies. A parameter's default and its values are each a [`Value`](Events.md#values).

A `NodeReference` value the app passes names a node of the binding's world object, and a `BindingReference` value names a binding of the same world object; `AddBinding` fails with `Gem::Result::InvalidArg` for one that names anything else.

`RegisterBehaviorType` registers the behavior type that `desc` names, with the schema `desc` gives:

- **With `pFactory`**, it also registers the factory, which creates the behavior for each binding of the type.
- **With no `pFactory`**, it registers the type alone. A binding of the type takes a behavior the app passes to `AddBinding`, or has none.

A **behavior factory** is a GEM interface that the game or a script runtime implements, and that the canvas holds:

```cpp
struct XBehaviorFactory : public Gem::XGeneric
{
    // Creates the behavior for pBinding, a binding of a type this factory serves.
    GEMMETHOD(CreateBehavior)(XBehaviorBinding *pBinding, XBehavior **ppBehavior) = 0;
};
```

A type has at most one factory, and one factory may serve several types: a factory learns the type of each behavior it creates from the binding. A factory comes from one of two places:

| Behavior type | Has a factory | Who writes the factory |
|---|---|---|
| A C++ class, such as `DoorBehavior` for the type `Door` | Yes | Canvas: `Canvas::RegisterBehavior` provides it |
| A script class, run by a script runtime | Yes | The script runtime |
| Data, such as `Faction`, whose bindings other behaviors read | No | |

**Registering a type again.** A type may be registered more than once, such as by the game and by content that binds it:

- Each registration gives the same schema; a registration whose schema differs fails with `Gem::Result::InvalidArg`.
- A registration with a factory adds the factory to a type that has none, and a second factory for a type fails with `Gem::Result::AlreadyExists`.
- When a factory is added to a type, each existing binding of the type that has no behavior and was added with none receives one from the factory, at its world's next `XWorld::Update`.

## Behavior Bindings

`XBehaviorBinding` gives access to a binding's type, host, behavior, parameter values, and enabled state:

```cpp
struct XBehaviorBinding : public XCanvasElement
{
    GEMMETHOD_(const char *, GetBehaviorTypeName)() = 0;
    GEMMETHOD_(XBehaviorHost *, GetHost)() = 0;          // weak pointer
    GEMMETHOD_(XBehavior *, GetBehavior)() = 0;          // nullptr until its OnCreate succeeds, and from its OnDestroy on

    // Parameter values.  index selects a value of an array parameter, and is 0 for a single value.
    GEMMETHOD(GetParamValueCount)(const char *name, uint32_t *pCount) = 0;
    GEMMETHOD(GetBoolParam)(const char *name, uint32_t index, bool *pValue) = 0;
    GEMMETHOD(GetIntParam)(const char *name, uint32_t index, int32_t *pValue) = 0;
    GEMMETHOD(GetFloatParam)(const char *name, uint32_t index, float *pValue) = 0;
    GEMMETHOD(GetVectorParam)(const char *name, uint32_t index, Math::FloatVector4 *pValue) = 0;
    GEMMETHOD(GetStringParam)(const char *name, uint32_t index, const char **ppValue) = 0;
    GEMMETHOD(GetEnumParam)(const char *name, uint32_t index, uint32_t *pValueIndex) = 0;
    GEMMETHOD(GetEnumParamName)(const char *name, uint32_t index, const char **ppValue) = 0;
    GEMMETHOD(GetAssetPathParam)(const char *name, uint32_t index, const char **ppPath) = 0;
    GEMMETHOD(GetNodeParam)(const char *name, uint32_t index, XSceneNode **ppNode) = 0;              // weak pointer
    GEMMETHOD(GetBindingParam)(const char *name, uint32_t index, XBehaviorBinding **ppBinding) = 0;  // weak pointer

    GEMMETHOD_(bool, IsEnabled)() = 0;
    GEMMETHOD_(void, SetEnabled)(bool enabled) = 0;
};
```

Each getter reads one parameter type, and `GetVectorParam` reads `Vector2`, `Vector3`, `Vector4`, and `Color` parameters. A getter returns `Gem::Result::NotFound` for a name the type's schema does not have, `Gem::Result::InvalidArg` for a parameter of a type the getter does not read, and `Gem::Result::OutOfRange` for an index at or past the parameter's value count. `GetParamValueCount` returns 1 for a single value. A string or asset path a getter returns is valid while the binding exists.

`GetNodeParam` and `GetBindingParam` return `nullptr` with `Gem::Result::Success` when the node or binding a reference names no longer exists, or is no longer part of the binding's world object, such as a node a root node swap took out of the tree.

A binding is used by:

- **Its behavior**, which reads its parameter values, such as a `DoorBehavior` reading `OpenAngle`.
- **Other behaviors**, which find a binding on their host by type and reach its behavior, such as a `Lockable` behavior finding its host's `Door` binding.
- **Readers of a binding with no behavior**, such as behaviors reading the `Team` of a `Faction` binding.
- **Tools**, such as an editor showing a world object's bindings and their parameter values with no game code loaded.
- **The app**, which removes a binding, enables or disables it, or reaches its behavior.

A binding starts enabled unless its desc or content says otherwise, and `SetEnabled` delivers no callback.

A binding is an [event source](Events.md#event-sources), and exposes `XEventSource`, which `QueryInterface` returns: its behavior raises the binding's events, and other code adds handlers to it.

## Adding Bindings

`XBehaviorHost` adds, removes, lists, and finds a host's bindings:

```cpp
struct BehaviorParamValue
{
    const char           *Name;
    uint32_t              ValueCount;   // 1 for a single value
    const Value          *pValues;
};

struct BehaviorBindingDesc
{
    const char                *TypeName;
    uint32_t                   ParamCount;   // parameters the desc leaves out take their defaults
    const BehaviorParamValue  *pParams;
    bool                       Enabled = true;
};

struct XBehaviorHost : public Gem::XGeneric
{
    GEMMETHOD(AddBinding)(const BehaviorBindingDesc &desc, _In_opt_ XBehavior *pBehavior,
                          _Out_opt_ XBehaviorBinding **ppBinding) = 0;
    GEMMETHOD(RemoveBinding)(XBehaviorBinding *pBinding) = 0;

    GEMMETHOD_(uint32_t, GetBindingCount)() = 0;
    GEMMETHOD_(XBehaviorBinding *, GetBinding)(uint32_t index) = 0;                       // weak pointer
    // The first binding of the type after pAfter in the host's order, or from the first when
    // pAfter is nullptr; nullptr when there is none.
    GEMMETHOD_(XBehaviorBinding *, FindBinding)(const char *typeName, _In_opt_ XBehaviorBinding *pAfter) = 0;  // weak pointer
};
```

`XBehaviorHost` derives from `Gem::XGeneric` alone, and `QueryInterface` reaches it from the world object or UI graph node and the world object or UI graph node from it. A host lists its bindings in the order they were added. `ppBinding` receives the binding, for the uses [Behavior Bindings](#behavior-bindings) lists.

**Where a binding's behavior comes from.** Each binding's behavior comes from the first of these that applies:

1. **The behavior the app passes** in `pBehavior`. The app creates the behavior itself, with whatever it needs, and the binding holds it. The type's factory, when it has one, creates no behavior for this binding.
2. **The type's factory.** At the binding's world's next `XWorld::Update`, Canvas calls `XBehaviorFactory::CreateBehavior`, and the binding holds the behavior it creates.
3. **None.** A binding of a type with no factory, added with no behavior, is data: it holds its parameter values and has no behavior.

Bindings that instantiating a bundle adds take their behaviors from the type's factory, or have none.

| Case | Example |
|---|---|
| The app passes a behavior | A `PlayerController` binding on the player's world object, whose behavior the app creates with its input system and save data |
| The type's factory creates it | Every `Door` binding, whose `DoorBehavior` the factory creates, such as for each door a bundle places |
| No behavior | A `Faction` binding with `Team = "Red"`, which other behaviors read |

**Adding a binding.** `AddBinding` checks the desc's parameter values against the type's schema and creates the binding, which holds the behavior the app passes; a behavior from the type's factory is created at the binding's world's next `XWorld::Update`. `GetBehavior` returns a binding's behavior only once the behavior's OnCreate succeeds, so no other behavior reaches it before then. Instantiating a bundle creates its bindings the same way. `AddBinding` fails with `Gem::Result::NotFound` for a type that is not registered, and `Gem::Result::InvalidArg` for a parameter the schema does not have, a value of another parameter type, or a behavior that another binding holds. The behavior's callbacks begin at its world's next `XWorld::Update` (see [Lifecycle](#lifecycle)).

**Removing a binding.** `RemoveBinding` takes the binding off its host. Its world holds the binding, with its behavior, until its next `XWorld::Update`, which delivers the behavior's OnDestroy; the binding then releases the behavior, and the world releases the binding.

## Behaviors

A behavior is a GEM interface that the game or a script runtime implements, and that its binding holds:

```cpp
struct XBehavior : public Gem::XGeneric
{
    GEMMETHOD(OnCreate)(XBehaviorBinding *pBinding) = 0;
    GEMMETHOD_(void, OnActivate)() = 0;
    GEMMETHOD_(void, OnDeactivate)() = 0;
    GEMMETHOD_(void, OnUpdate)(float dtime) = 0;
    GEMMETHOD_(void, OnDestroy)() = 0;
};
```

`XBehavior` and `XBehaviorFactory` are implemented outside Canvas, by the game or by a script runtime, and passed to Canvas, which holds them.

### Lifecycle

Canvas calls a behavior's lifecycle callbacks on its world's [callback thread](../src/CanvasCore/README.md#threads), from inside `XWorld::Update`, and its event handlers from inside `RaiseEvent` (see Handlers below). OnCreate, OnActivate, OnDeactivate, and OnDestroy are delivered after the world's events and before it updates its world objects, including for the world objects the events' handlers release; OnUpdate is delivered during the update of its world object (see Open Issue 2):

1. **OnCreate**, with the behavior's binding, once the binding's world object is in a world and the instantiation that created the world object, including the world objects of its nested instances, is complete. For a binding whose behavior comes from its type's factory, Canvas calls `CreateBehavior` immediately before OnCreate. A factory whose `CreateBehavior` fails, or a behavior whose `OnCreate` fails, has its failure logged, and the binding has no behavior and receives no further callback.
2. **OnActivate**, after OnCreate when its world object is active, and when its world object becomes active; **OnDeactivate** when its world object becomes inactive.
3. **OnUpdate**, with the elapsed time, while its world object is active and its binding is enabled.
4. **OnDestroy**, when its binding is removed, or its world object is released from its world with `XWorld::ReleaseWorldObject` or as a world object due for release. A behavior whose world object is active receives OnDeactivate first. The binding then releases the behavior.

A disabled binding's behavior receives OnActivate and OnDeactivate like any other, and no OnUpdate.

**Pending release.** A world holds a released world object that has bindings until its next `XWorld::Update`, which delivers its behaviors' OnDeactivate, if it is active, and OnDestroy, and then releases it. A host is therefore whole, with its nodes and bindings, during its behaviors' OnDestroy, and a world object a behavior releases from its own callback, including its own world object, stays whole until that callback returns. A released world object the app adds back to its world before that `XWorld::Update` leaves the world's hold: its pending OnDeactivate and OnDestroy are cancelled, and its behaviors continue with no callback.

**Teardown.** Releasing the last reference to a world object or a binding, from any thread, delivers no callback, as for every Canvas object: a behavior frees its resources in its destructor. Releasing the last reference to a world delivers no callback to the behaviors of the hosts it holds, including those pending release.

**Calls from a callback.** A behavior's callback may call any method of the objects in its world's [exclusion group](../src/CanvasCore/README.md#exclusion-groups), such as its world, its world objects, their hosts, and their bindings, except `XGame::Update`, `XWorld::Update`, and `XUIGraph::Update`. A binding it adds or removes, including its own, and a world object it releases, including its own, receive their callbacks at the next `XWorld::Update`. A behavior whose binding is removed during the current `XWorld::Update` receives no further OnUpdate in it, and a behavior whose binding is removed, or whose world object is released, receives no further call from the handlers `BehaviorBase::Listen` added.

**Handlers.** A behavior's event handlers run on its world's callback thread, inside the `RaiseEvent` that delivers each event: inside `XWorld::Update` for the events of a behavior's callback or of the world, and outside it for an event the game raises between updates. A handler runs nested inside the callback or handler that raised its event, which may be a callback of the same behavior. A handler may call what a behavior's callback may call.

### UI Graph Nodes

A binding on a UI graph node follows the rules this spec gives for a binding on a world object, with these meanings:

| For a binding on a world object | For a binding on a UI graph node |
|---|---|
| Its world object | Its UI graph node |
| Its world, and `XWorld::Update` | The world that holds its UI graph, and `XWorld::Update`; for a UI graph created with `XCanvas::CreateUIGraph`, the UI graph, and `XUIGraph::Update` |
| The world's callback thread | The world's callback thread; for a UI graph created on its own, the UI graph's callback thread |
| The elapsed time | The `dtime` of `XWorld::Update`; for a UI graph created on its own, the `dtime` of `XUIGraph::Update(float dtime)` |
| Active | In its UI graph's tree, under the root node, while the UI graph is in a world or created on its own |
| In a world, once its instantiation is complete | In the tree of a UI graph that is in a world or created on its own, once the instantiation that created the node, if any, is complete |
| Released from its world | Released with `XUIGraph::ReleaseNode`, with its subtree, or its UI graph removed from its world with `XWorld::RemoveUIGraph` |
| Held by its world until the next `XWorld::Update` | Held by its world, or by its UI graph created on its own, until the next update |
| Another binding of a world object its instantiation created | Another binding of a UI graph node its instantiation created |

`XUIGraph::ReleaseNode` releases a node and its subtree, as `XWorld::ReleaseWorldObject` releases a world object. `XUIGraphNode::RemoveChild` takes a node out of the tree, as `XWorld::DetachObject` takes a world object out of the graph, so that the app may add it back: the node's behaviors receive OnDeactivate at the next update, and the graph holds a removed node whose subtree has behaviors until then. Adding the node back before then cancels the OnDeactivate. A node released with `ReleaseNode` that the app adds back before the next update likewise has its pending OnDeactivate and OnDestroy cancelled. Releasing the last reference to a UI graph created on its own delivers no callback to the behaviors of its nodes, including those pending release. A binding on a UI graph node has no `NodeReference` parameter: `AddBinding`, and instantiating a bundle, fail with `Gem::Result::InvalidArg` for a binding on a UI graph node whose type has one. A UI graph node becomes inactive when it or an ancestor is removed from the tree, and active again when it is added back. A world delivers the OnUpdate of its UI graphs' bindings during its UI graphs' update, after its world objects' update.

### Threads

- **One thread per world.** Every call Canvas makes to game or script code for a world, `XBehaviorFactory::CreateBehavior` and each `XBehavior` callback, is made on the world's callback thread, from inside `XWorld::Update`, and each event handler from inside `RaiseEvent` on that thread. Canvas worker threads, such as those that load content, create bindings and make no such calls.
- **No concurrency within a world.** Every call for a world is made on one thread, so calls for a world never overlap except by nesting: a handler runs inside the callback or handler that raised its event.
- **Destructors.** A behavior's destructor runs on the thread that releases its last reference, which may be any thread. A destructor frees the behavior's own resources, and calls neither Canvas nor other behaviors.
- **Registration.** `XCanvas::RegisterBehaviorType` may be called from any thread, and the canvas carries out registrations one at a time. A world uses a registration from its next `XWorld::Update` on.
- **Several worlds.** Worlds with different callback threads make their calls on their own threads, so a factory that serves bindings in several such worlds may be called on more than one thread at once.

## Communication

- **Lookup.** A behavior finds the bindings of its host by type, with `XBehaviorHost::FindBinding`, and through each binding its behavior, such as a `Lockable` behavior finding its host's `Door` binding.
- **Typed interfaces.** A behavior queries another behavior for an interface that behavior offers, such as a switch calling `XDoor::Open` on its door.
- **References.** Node reference and binding reference parameters link the parts of a world object directly.
- **Events.** A behavior raises [events](Events.md) through its binding, such as a lever raising `Toggled`, and handles the events of other sources, such as a door handling its lever's `Toggled`.

## References and Ownership

| Holder | Holds | Reference |
|---|---|---|
| World object | Its bindings | Strong |
| Binding | Its behavior | Strong |
| Binding | Its host | Weak |
| Behavior | Its binding | Weak, valid from OnCreate until OnDestroy returns |
| Canvas | Each registered factory | Strong, until the canvas is released |

A behavior keeps no pointer to another binding, node, or behavior beyond the callback that found it. A binding, node, or behavior that a lookup or a reference parameter returns is a weak pointer, valid until the behavior removes that binding, releases the world object or UI graph node that holds it, removes that UI graph node, or an ancestor, from its tree, or removes its UI graph from its world; a behavior finds them again, with `XBehaviorHost::FindBinding` or `XBehaviorBinding::GetNodeParam` and `GetBindingParam`, in each callback that uses them. Its own binding stays valid from OnCreate until OnDestroy returns.

## Writing Behaviors

**In C++.** A behavior type the game carries out in C++ takes a class and its registration:

1. **The class** derives from `Canvas::BehaviorBase<T>`, where `T` is the class itself. `BehaviorBase` implements `XBehavior`, with reference counting, an interface map, and an empty default for each lifecycle callback, and the class overrides the callbacks it needs. `BehaviorBase` implements `XBehavior::OnCreate` itself, as `final`: it copies the binding's parameter values into the class's members, then calls `OnStart`, which the class overrides to do its own creation, and returns the `Gem::Result` that `OnStart` returns, so a failing `OnStart` fails OnCreate. `BehaviorBase` lists further interfaces the class offers after `T`, such as `BehaviorBase<DoorBehavior, XDoor>`. A static `Describe` function names the type and declares each parameter with the member that holds its value and the parameter's default. A `std::vector` member, such as a `std::vector<float>`, declares an array parameter of its element's type, with no default, and receives each of the binding's values in order.
2. **The registration** registers the type `Describe` declares:
   - `Canvas::RegisterBehavior<T>(pCanvas)` registers it with a factory that creates a `T` for each binding of the type. `T` has a default constructor.
   - `Canvas::RegisterBehaviorType<T>(pCanvas)` registers it with no factory, for a type whose behaviors the app creates and passes to `AddBinding`.

```cpp
class DoorBehavior : public Canvas::BehaviorBase<DoorBehavior, XDoor>
{
public:
    enum class Swing { Inward, Outward };

    float m_OpenAngle = 0.0f;
    Swing m_Swing = Swing::Inward;

    static void Describe(Canvas::BehaviorTypeBuilder<DoorBehavior> &type)
    {
        type.Name("Door")
            .Param("OpenAngle", &DoorBehavior::m_OpenAngle, 90.0f)
            .Param("Swing", &DoorBehavior::m_Swing, Swing::Inward, { "Inward", "Outward" })
            .NodeParam("Hinge")
            .BindingParam("Lever");
    }

    void OnUpdate(float dtime) override
    {
        XSceneNode *pHinge = nullptr;
        GetBinding()->GetNodeParam("Hinge", 0, &pHinge);
        // Turns pHinge toward m_OpenAngle
    }

    GEMMETHOD_(void, Open)() override;      // XDoor
};

// At startup, once per behavior type
Canvas::RegisterBehavior<DoorBehavior>(pCanvas);
```

`Describe` gives each enum parameter's value names in the order of its member's enum type, so the schema and the type list them alike. In its OnCreate, `BehaviorBase` copies each of the binding's parameter values into the member `Describe` names for it, for a behavior a factory creates and for one the app passes alike, so the behavior's code reads its parameters as members. A node or binding reference parameter, declared with `NodeParam` or `BindingParam`, has no member: the behavior reads it with `GetNodeParam` or `GetBindingParam` in each callback that uses it.

**Handling events.** `BehaviorBase::Listen` adds a handler to an [event source](Events.md#event-sources) that calls a member function with the event's arguments. The handler calls it only while the behavior's binding is enabled, its world object is active, and the binding is neither removed nor pending release. When the behavior receives OnDestroy, its handlers [expire](Events.md#handlers), and each source releases them; `Listen` keeps no pointer to the source. `Listen` takes any Canvas object that is an event source, as `Canvas::AddHandler` does:

```cpp
Gem::Result OnStart() override
{
    XBehaviorBinding *pLever = nullptr;
    Gem::Result result = GetBinding()->GetBindingParam("Lever", 0, &pLever);
    if (Gem::Failed(result) || !pLever)
        return result;      // a door with no lever opens only when called
    return Listen<LeverToggledEvent>(pLever, &DoorBehavior::OnLeverToggled);
}

void OnLeverToggled(const Canvas::Event &, Canvas::EventState &, const LeverToggledEvent &toggled)
{
    if (toggled.On) Open();
}
```

Each binding of type `Door` then has its own `DoorBehavior` object: one for each door a bundle places, and one for each binding the app adds with no behavior of its own:

```cpp
const Canvas::BehaviorBindingDesc door = { "Door" };     // every parameter takes its default
pDoorHost->AddBinding(door, nullptr, nullptr);
```

A behavior the app passes to `AddBinding` derives from `BehaviorBase` the same way, and its class may take constructor arguments. `Canvas::CreateBehavior` creates one:

```cpp
Canvas::RegisterBehaviorType<PlayerControllerBehavior>(pCanvas);     // at startup

Gem::TGemPtr<PlayerControllerBehavior> pController;
Canvas::CreateBehavior(&pController, input, saveData);
pPlayerHost->AddBinding({ "PlayerController" }, pController, nullptr);
```

**In a script runtime.** A script runtime implements `XBehaviorFactory` and passes it to `RegisterBehaviorType` for each type its scripts carry out. The factory holds what it needs to create a behavior, such as the script runtime and the script class.

## Behaviors in Content

Packages carry behavior bindings for the world objects and UI graph nodes they describe:

- A bundle declares bindings, each with a type name, parameter values, and whether it starts enabled, and instantiating the bundle adds them to the world object or UI graph node it creates.
- Content registers the behavior types its bindings use, with no factory; the game or a script runtime registers the same types with their factories.
- The content pipeline reads behavior schema files and validates each binding in package source against its type's schema: an unknown type, an unknown parameter, or a value of the wrong type fails the build.
- An editor reads the schemas to show and edit each binding's parameters, with no game code loaded.

## Where Each Part Is Specified

| Spec | Specifies |
|---|---|
| CanvasCore | `XBehaviorBinding`, `XBehaviorHost`, `XBehavior`, `XBehaviorFactory`, `RegisterBehaviorType`, the desc and value types, `BehaviorBase`, `BehaviorTypeBuilder`, `RegisterBehavior`, `CreateBehavior`, `GetEnumParam`, `BehaviorBase::Listen`, bindings on world objects and UI graph nodes and as event sources, `XUIGraph::Update(float dtime)`, lifecycle, update order, and threads; and the app-implemented interfaces Canvas holds, `XBehavior` and `XBehaviorFactory` |
| CanvasPkg | The `BehaviorBinding` asset type: a binding's type name, its parameter values, and whether it starts enabled, declared by a bundle; and how a package carries the behavior types its bindings use |
| CanvasProject | The behavior schema files a project lists, their format, and validating bindings when a project builds |

## Behaviors in Any Language

Behaviors are independent of the language that implements them:

- A behavior type is a name and a schema, and any code that registers a behavior factory for it, or passes behaviors to `AddBinding`, carries it out.
- Schemas are data, so a language that declares parameters in its source generates schema files with a tool, and content builds and editors read them the same way.
- `XBehavior` and `XBehaviorFactory` are GEM interfaces, which a binding layer wraps for another language.
- Every callback for one world is on its callback thread.

## Open Issues

1. **Per-placement overrides.** May a placement override parameter values for its nested instance, such as one door that starts locked?
2. **Update order.** Order of behaviors within a host and across hosts; schema-declared phases, such as before and after animation; interleaving with animation controllers and node elements in a world object's update.
3. **Missing factories.** Content that binds a type the game carries out, loaded before the game registers the type's factory: does loading fail, and how do tools that load content without game code opt out?
4. **Schema files.** One file per type or per project; format, such as JSON like the project manifest.
5. **Schema evolution.** Parameter values stored by name or by index; what content does when a schema drops or renames a parameter.
6. **Runtime-spawned content.** A behavior that spawns a bundle by asset path: through the game runtime's request API, with the same callbacks?
7. **Script code in packages.** May a package carry script source or bytecode as assets, which a script runtime loads to register factories for the types its scripts carry out?
8. **Services.** How a behavior reaches what lies outside its world, such as the game runtime to request a world, or app systems such as input.
9. **Actions.** Actions a behavior type declares, such as a door's `Open`, that input and the connections content declares run (see [Events](Events.md#future-directions)).
10. **Factories across threads.** A factory serving bindings in worlds with different callback threads may be called on more than one thread at once: whether a factory serves the worlds of one thread, or every factory is thread-safe.
11. **Reloading code.** Replacing a type's factory, and recreating the behaviors of its bindings from their parameter values.
12. **World objects that change worlds.** A world object released from one world and added to another: whether its bindings receive new behaviors from their factories, and what becomes of behaviors the app passed.
13. **Bindings in model templates.** How a model template carries the bindings of the world objects created from it, and the binding row of CanvasCore's instantiation table.
14. **Lasting references.** A reference a behavior may keep across callbacks: a **weak handle**, a 64-bit value holding a slot index and a generation in a canvas-wide table grown from the canvas's element registry, which resolves to its object, or to null once the object is released (a world object after its pending release, a UI graph node after `XUIGraph::ReleaseNode`, a binding once it is removed) or freed. Resolving is bound to the object's callback thread. Open: whether a detached world object's handle resolves, such as a pooled projectile's. Observers that hold handles check them when they run, so world objects and UI graph nodes raise no lifecycle events for their release.
