# Behaviors

Behaviors give content what it does. A **behavior type** names something a thing in a world or a UI can do, such as `Door`, `Spawner`, or `ProgressBar`, and declares its parameters. Content declares which behaviors a thing has and their parameter values; code, native or scripted, implements each type. A creator gives a bundle a `Door` behavior and sets its `OpenAngle` to 90, and the door opens with no change to code.

## Concepts

| Concept | What it is |
|---|---|
| **Behavior type** | A name, such as `Door`, and a schema |
| **Schema** | A behavior type's parameters, each with a name, a type, and a default |
| **Behavior** | One use of a behavior type by a behavior host, with a value for each parameter |
| **Behavior host** | What behaviors are bound to: a world object or a UI graph node |
| **Behavior implementation** | The code that carries out a behavior type: its lifecycle callbacks and runtime state |
| **Implementation factory** | What code registers for a behavior type, to create an implementation for each behavior of that type |

## Behavior Hosts

A behavior is bound to a **behavior host**, which holds any number of behaviors, such as a door that is both a `Door` and `Lockable`. The behavior hosts are world objects and UI graph nodes. Each exposes the `XBehaviorHost` interface, which `QueryInterface` returns, for adding, listing, and finding its behaviors.

Each host's spec specifies how the host's lifecycle drives its behaviors: the CanvasCore spec for world objects, and the CanvasUI spec for UI graph nodes.

## Behavior and Implementation

A behavior is two objects:

| Object | Implemented by | Holds |
|---|---|---|
| `XBehavior`, an `XCanvasElement` that Canvas creates | Canvas | Its type name, its parameter values, its behavior host, its enabled state, the events it raises, and lookup of other behaviors by type |
| The behavior implementation | The app or a script runtime | The lifecycle callbacks and runtime state, such as how far a door is open |

Code registers an implementation factory for each behavior type it implements. When Canvas creates an `XBehavior`, it creates the implementation with the factory of the behavior's type and attaches it to the `XBehavior`. Native code and a script runtime register factories the same way, so an `XBehavior` is the same whichever implements it.

A tool such as an editor creates `XBehavior`s with no implementation, to show and edit their parameters without game code.

## Where Each Part Is Specified

| Spec | Specifies |
|---|---|
| CanvasProject | The behavior schema files a project manifest lists, and their format |
| CanvasPkg | The `Behavior` asset type: a behavior's type name and its parameter values, declared by a bundle and held by the world object created from each instance of the bundle |
| CanvasCore | `XBehavior`, `XBehaviorHost`, registering implementation factories, creating behaviors with world objects, lifecycle, update order, events, and threads |
| CanvasUI | `XUIGraphNode` as a behavior host, and how a UI graph node's lifecycle drives its behaviors |

**Validation.** A project build validates each behavior against its type's schema: an unknown type, an unknown parameter, or a value of the wrong type fails the build. Loading a world checks that each behavior type its content uses has a registered implementation factory.

**Editing.** An editor reads the schemas to show each behavior's parameters, with no game code loaded.

## Parameters

| Type | Examples |
|---|---|
| Bool, Int, Float | `Locked`, `Health`, `OpenAngle` |
| Vector2, Vector3, Vector4, Color | `Offset`, `Tint` |
| String | `DisplayName` |
| Enum | One of the values the schema lists, such as `Inward` or `Outward` |
| Asset path | An `Image`, or a bundle to spawn |
| Node reference | A node of the same bundle, by asset index, such as a door's hinge; an import node reaches an export of a placed bundle |
| Behavior reference | Another behavior of the same bundle, such as the switch that opens a door |
| Array | Values of any one of the types above, such as waypoints or a spawn list |

Parameter values are template data, shared by every instance of a bundle. A behavior's runtime state belongs to its implementation.

## Lifecycle

Canvas calls a behavior implementation on its host's [callback thread](../src/CanvasCore/README.md#threads):

1. **Create**, once every node and behavior of its host exists, so its references resolve.
2. **Activate** and **Deactivate**, when its host becomes active or inactive.
3. **Update**, with the elapsed time, during its host's update while its host is active.
4. **Event**, for each event delivered to the behavior (see [Communication](#communication)).
5. **Destroy**, when its host is released. Teardown delivers no other callback.

Each host's spec specifies when its host becomes active and inactive, when it updates, and when it is released.

## Communication

- **Lookup.** A behavior finds the behaviors of its host by type.
- **References.** Node reference and behavior reference parameters link the parts of a bundle directly.
- **Events.** A behavior raises named events with data, which are delivered to the behaviors that listen for them through the world's callback delivery, such as a switch raising `Toggled` to its door.
- **Actions.** Named actions connect input and UI to behaviors, such as a button raising `StartGame`.

## Implementations in Any Language

Behaviors are independent of the language that implements them:

- A behavior type is a name and a schema, and any code that registers a factory implements it.
- Schemas are data, so a language that declares parameters in its source generates schema files with a tool, and project builds and editors read them the same way.
- A behavior starts from its parameter values alone, so reloading code recreates behaviors from their parameters.
- The implementation interface is one a binding layer wraps for another language.
- Every callback is on the callback thread, which suits single-threaded script runtimes.

## Open Issues

1. **Implementation interface form.** An app-implemented GEM interface, like `XLogger`, or a plain struct of virtual methods, like `WorldListener`? A GEM interface gives reference-counted lifetimes and `QueryInterface` for script bindings.
2. **Per-placement overrides.** May a placement override parameter values for its nested instance, such as one door that starts locked?
3. **Update order.** Order of behaviors within a world object and across world objects; schema-declared phases, such as before and after animation; interleaving with animation controllers.
4. **Missing implementations.** A world that uses a type with no registered implementation: does its request fail, and how do tools that load content without game code opt out? May a type have no implementation at all, such as a `Faction` tag other behaviors read?
5. **Type names.** Flat names, or namespaced, such as `Game.Door` and `Canvas.Button`, to keep Canvas types apart from project types?
6. **Schema files.** One file per type or per project; format, such as JSON like the project manifest.
7. **Events.** Routing: to the world object, to every listener in the world, or along references? Delivered in the same `XWorld::Update` or queued to the next?
8. **Schema evolution.** Parameter values stored by name or by index; what content does when a schema drops or renames a parameter.
9. **Runtime-spawned content.** A behavior that spawns a bundle by asset path: through the project runtime's request API, with the same callbacks?
10. **Behaviors added at runtime.** May code add and remove behaviors on a world object after it is created, including on world objects the app builds without a package?
