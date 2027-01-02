# CanvasCore

CanvasCore is the Canvas engine core: the [engine](#the-engine), which runs an app's [game session](#game-sessions), [worlds and world objects](#worlds-and-world-objects), the scene graph, models, cameras, lights, UI graphs, and the **game runtime**, which runs the [worlds](#game-worlds) of a game session, including those of a built [project](../CanvasProject/README.md). It takes no dependency on a graphics API; a graphics backend is loaded at runtime as a [plugin](#plugin-architecture). Its public interface is `src/Inc/CanvasCore.h`.

This spec is the **Canvas engine spec** that the [CanvasPkg](../CanvasPkg/README.md) and [CanvasProject](../CanvasProject/README.md) specs refer to: it defines how a game session activates a built project's worlds, resolves path references, and instantiates package content.

## Layers

CanvasCore's API has three layers:

| Layer | Holds | Used by |
|---|---|---|
| **Engine** | `XEngine`: plugins, type registrations, its [graphics device and renderer](#graphics-device-and-renderer), its [asset library](#assets), its game sessions, their [update](#the-engine), and their [clocks](#clocks) | Every app |
| **Game runtime** | `XGameSession`, `XWorldRequest`, and the [streaming](#streaming) of package content | Every app, to run its worlds |
| **World API** | `XWorld`, `XSceneGraph`, `XWorldObject` and its scene elements (`XMeshInstance`, `XMeshField`, `XCamera`, `XLight`, ...), `XModel`, `XUIGraph` | An app that builds and renders its own worlds, such as a model viewer, and the game runtime |

Every world belongs to a game session, so an app that builds its own worlds creates a game session to run them, and a game session that runs a built project's content holds the worlds its packages define. Each world the game runtime runs is an `XWorld`, and each instance of package content is a world object.

## GEM Interface Model

Canvas objects expose functionality through **GEM interfaces**, a COM-inspired system that provides reference counting (`AddRef` / `Release`), interface discovery (`QueryInterface`), and 64-bit interface IDs. Smart pointers (`Gem::TGemPtr<T>`) manage lifetimes automatically.

Interfaces are declared with `GEM_INTERFACE_DECLARE` and mapped in concrete classes via `BEGIN_GEM_INTERFACE_MAP` / `GEM_INTERFACE_ENTRY` macros. This gives Canvas a binary-stable ABI boundary and makes the plugin architecture possible. Every call that can fail returns a `Gem::Result`.

Canvas implements its own interfaces, and an app passes to Canvas only objects that Canvas or its graphics backend created. The interfaces an app implements are named as such, such as the `XLogger` it passes to `CreateEngine`, the `XGfxBackend` it may pass there in place of a loaded backend (see [Plugin Architecture](#plugin-architecture)), and the `XBehavior` and `XBehaviorFactory` it passes for [behaviors](../../docs/Behaviors.md), which Canvas holds by reference count. The app receives what a Canvas object reports as [events](../../docs/Events.md), through the `XEventHandler` objects it adds to the object, which the object holds by reference count.

### Method Names

Every method that begins something has one opposite, and an interface uses the pair, never a mix:

| Pair | Means |
|---|---|
| `Create`, `Load` / `Release` | The caller receives a strong reference to a new GEM object, such as its `XEngine`, a model, or a font, and retains or releases it (see [Live Objects](#live-objects)) |
| `Create` / `Destroy` | The caller makes something that is not reference counted, and ends it |
| `AddRef` / `Release` | A reference, as GEM counts them |
| `Emplace` / `Remove` | `Emplace` makes an object from a description in a collection, which retains it, such as the engine's game sessions, a scene graph's world objects, a world object's scene elements, or a UI node's children and elements. `Remove` takes it out and releases the collection's strong reference to it, or, for a world object or a UI node, queues it for [deletion](#worlds-and-world-objects) at its world's or UI graph's next update |
| `Add` / `Remove` | `Add` puts an object the caller passes in a collection, which retains it, such as an event source's handlers. `Remove` takes it out and releases the collection's strong reference to it |
| `Set` | A container retains the object set, and releases its strong reference to the object it replaces |
| `Swap` | A container exchanges the object it retains for another, and the caller receives the container's strong reference to the previous object |
| `Move` | A UI node moves, with its subtree, to a new parent: its retention moves from its parent to its new parent, its other strong references staying as they are |
| `Attach` / `Detach` | A world object attaches to a node of another world object, or returns to the top level, and its scene graph retains it wherever it is |
| `Open` / `Close` | A session over an external resource, such as a file |
| `Activate` / `Deactivate`, `Begin` / `End`, `Register` / `Unregister`, `Pin` / `Unpin` | As named |

A `Create` or `Emplace` method fills the caller's `XFoo **` with a strong reference to the object it makes, which the caller retains or releases. An `Emplace` method's `XFoo **` is optional. A `Set` or `Add` method that does not retain its object says so on its reference page.

## Plugin Architecture

Plugins, such as graphics backends, are shared libraries loaded at runtime, independently of any engine:

```cpp
Gem::Result LoadPluginLibrary(const char *path, XPlugin **ppPlugin);
```

`LoadPluginLibrary` loads the library, calls its exported `CreateCanvasPlugin` factory, and returns the module's `XPlugin`. A loaded library stays loaded until the process exits, so every object a plugin creates may outlive the references to its plugin. Each family of plugins declares a typed interface that inherits `XPlugin`, and the host gets it with `QueryInterface`. A graphics backend's interface is `XGfxBackend`, which the app passes to `CreateEngine` (see [The Engine](#the-engine)). A family interface's creation methods take typed descriptions of what they create, such as the validation a graphics device runs with. This keeps CanvasCore free of any graphics-API dependency and leaves room for alternative backends.

A graphics backend holds no engine: the devices it creates belong to the engine that creates them, and several engines share one backend. An app may implement `XGfxBackend` itself, such as a backend linked into the app or one that wraps a loaded backend.

## Live Objects

A **live object** is an object that changes as its game session runs: a game session, its worlds and everything in them, and its own UI graphs and everything in them.

- **An object exists while a strong reference to it does.** An object exists from its construction until its destruction. Each context that holds a strong reference to it, such as a collection, an app's `Gem::TGemPtr`, or a reference the app counts itself, is a **retainer** of it, and releasing its last strong reference destroys it, which releases the references it holds.
- **`Create` returns a strong reference.** The caller of a `Create` method retains or releases the reference it receives.
- **A collection retains each object in it.** An object's `Emplace` and `Add` methods put an object into one of its collections, which retains it until `Remove` or a `Move` takes it out, or the collection's object is destroyed or deleted:

  | Object | Collection | Emplace or Add | Remove |
  |---|---|---|---|
  | `XEngine` | Its game sessions | `EmplaceGameSession` | `RemoveGameSession` |
  | `XGameSession` | Its worlds and its own UI graphs | `EmplaceWorld`, `EmplaceUIGraph` | `RemoveWorld`, `RemoveUIGraph` |
  | `XWorld` | Its UI graphs | `EmplaceUIGraph` | `RemoveUIGraph` |
  | `XSceneGraph` | Its world objects | `EmplaceWorldObject` | `RemoveWorldObject` |
  | `XWorldObject` | The scene elements on its nodes | The scene element kinds' `Emplace` methods, such as `EmplaceCamera` and `EmplaceLight` | `RemoveSceneElement` |
  | `XUINode` | Its children and its elements | `EmplaceChildNode`, a node's `Move` that moves it into the children, and the UI element kinds' `Emplace` methods, such as `EmplaceUITextElement` | A child's `Move` to another parent, the deletion of a child that `Remove` queues, and `RemoveUIElement` |
  | A [behavior host](../../docs/Behaviors.md#behavior-hosts) | Its bindings | `EmplaceBinding` | `RemoveBinding` |

- **`Move` transfers a UI node's retention.** A UI node's `Move` moves its retention from its parent's children to its new parent's, and its other strong references stay as they are. A UI node has a parent for its whole life, other than a UI graph's root node, so no move releases it. A world object's `Attach` and `Detach` change where it is attached, and its scene graph retains it wherever it is.
- **The contents of worlds and UI graphs are deleted at the next update.** A world object and a UI node are in the scene graph or UI graph that made them for their whole lives. Removing one queues it for **deletion**, and its scene graph or UI graph announces it and deletes it at the start of its next update (see [Removal](#worlds-and-world-objects) and CanvasUI's [Removal](../../docs/CanvasUI.md#removal)). Every reference to it stays valid until then. Using one after its deletion, or after its world or UI graph is destroyed, is undefined: a reference the app holds then is an app bug, and Debug builds log each one that a reference still retains when it is deleted. Destroying a world or a UI graph deletes its contents, delivering no callbacks.
- **Validity can depend on other objects.** An object's validity may depend on other objects, so an object retained beyond them exists without being valid, such as a world removed from its game session, which exists, and which no game session updates. What a method does on an invalid object is part of its interface's contract.
- **The engine updates its game sessions,** and a game session its active world and its own UI graphs (see [Game Session Update](#game-session-update)).
- **Device resources go at once.** Destroying an object releases its device resources at once, and the [render queue](../../docs/Rendering.md#render-queue) holds those that frames in flight use until the GPU has finished with them, so the app never synchronizes with the GPU to release an object.
- **Behaviors finish at the next update.** A world object or a UI graph node with behavior bindings that is removed gets its behaviors' callbacks at the start of its world's or UI graph's next update, before it is deleted (see [Worlds and World Objects](#worlds-and-world-objects)).
- **The engine is the root.** The app creates its `XEngine` with `CreateEngine`, and releases its references to live objects before the engine's last reference. Releasing the engine's last reference releases the contents of its game sessions, and then the game sessions, its renderer, and its graphics device, and Debug builds log each of the engine's objects still alive then. A live object the app retains beyond its engine exists without being valid.

Objects that do not change as a game session runs, such as assets, fonts, plugins, the engine's graphics device and renderer, and the graphics backend's resources, are not live objects, and each exists while any strong reference to it does.

## Threads

These rules cover every public CanvasCore interface. A graphics backend states its own rules for its device and resource interfaces.

### The Update Thread

Each engine has one **update thread**, the thread that calls `CreateEngine`. Canvas objects are not thread-safe, and the [live objects](#live-objects) of an engine's game sessions, with the `XEngine` methods that add, remove, or update them, are called only on the engine's update thread. A method that returns a `Gem::Result`, called on one of them from another thread, changes nothing and returns `Gem::Result::WrongThread`, and Debug builds log every call on a live object from another thread.

The app runs the engine with `XEngine::Update`, once per frame on the update thread (see [The Engine](#the-engine)). It is the one call that advances the engine's game sessions: each game session's update, with the updates of its worlds and UI graphs, `XWorld::Update` and `XUIGraph::Update`, runs inside it. An app that runs game sessions on separate threads creates an engine for each, and a process holds any number of engines.

### Any-Thread Calls

These calls may be made from any thread, concurrently:

- `AddRef`, `Release`, and `QueryInterface`, on every object.
- `LoadPluginLibrary`, and the `XEngine` methods that register types, create objects other than live objects, or return the asset library, such as `RegisterEventType`, `RegisterBehaviorType`, `CreateFont`, and `GetAssetLibrary`.
- The methods of the asset library and of its assets (see [Assets](#assets)). An asset is immutable once created, and the world objects of every game session may instantiate a model.

So a worker thread creates a model, and the graphics backend's creation calls build GPU resources on worker threads under the backend's own rules.

**Final release.** Releasing the last reference to an object destroys it on the thread that releases it. A live object destroyed on another thread than its engine's update thread races with the engine, so an app releases the last reference to a live object on the update thread, and takes care that a reference it releases on another thread is not the last. Debug builds log a live object destroyed on another thread than its engine's update thread. The engine's last reference is released on its update thread, since releasing it releases its renderer.

### App Code

Canvas calls app code, such as behaviors, behavior factories, event handlers, and UI item sources, only on the update thread, from inside two calls: `XEngine::Update` and `RaiseEvent`. Every other call runs no app code, and the events it causes are raised later, from an `XEngine::Update`. The exceptions are the [log sink](#worker-threads) and the destructors of the app objects Canvas holds, which run on the thread that releases their last reference. App code that Canvas calls may call any method of its engine's live objects except `XEngine::Update`.

### Worker Threads

- **Worker threads call no app code, and report later.** Worker threads, Canvas's own and the app's, build immutable content, such as models and their GPU resources, and the update thread puts it to use. Canvas reports the results of its own work as events raised from a later `XEngine::Update`.
- **The update thread waits only for work within a frame.** Canvas may split the work of an update across worker threads and wait for it within that update, such as for culling or animation. Long-running work, such as loading, reports its results at a later update, and the update thread waits for none of it.
- **Teardown delivers no callbacks.** Releasing the last reference to an object cancels its pending work and delivers no callback to the behaviors and handlers it holds. Worker threads the object uses stop before it is destroyed.
- **Log sinks are called from any thread.** The `XLogger` an app passes to `CreateEngine` may be called from any thread, concurrently. It and an `XGfxBackend` the app implements, with the devices and resources the backend creates, are the app-supplied interfaces Canvas calls from its own threads; a backend's calls follow the thread rules of the graphics device interfaces.

### Loading on Several Threads

Content is loaded in two steps: worker threads build immutable content, such as models, which the asset library creates, and their GPU resources, and the update thread instantiates it into a game session's worlds. A game session loads its packages' content the same way (see [Streaming](#streaming)). An app that saves a world on another thread copies the state it saves on the update thread, and serializes the copy on the other thread.

## The Engine

The engine holds an app's graphics device and renderer, and updates the app's game session:

```cpp
struct EngineDesc
{
    XLogger        *pLogger = nullptr;
    XGfxBackend    *pGraphicsBackend = nullptr;                 // nullptr for an engine with no graphics
    GfxValidation   GraphicsValidation = GfxValidation::Off;    // the validation of the engine's graphics device
};

Gem::Result CreateEngine(const EngineDesc &desc, XEngine **ppEngine);
Gem::Result XEngine::Update(float dtime);
```

`CreateEngine` creates the engine with everything it renders with: it holds `pGraphicsBackend`, creates the engine's graphics device with it, with `GraphicsValidation`, and creates the engine's renderer on that device. When any of them fails, `CreateEngine` fails with its result, and `*ppEngine` is `nullptr`. The engine logs to `pLogger`, which may be `nullptr`.

The app calls `Update` once per frame on the update thread, with the real time elapsed since its previous call, in seconds. The app's loop keeps its windows' message pump and the wall clock, and paces its frames:

```cpp
while (running)
{
    // Pump window messages
    pEngine->Update(dtime);     // the game session: its clock, its events, its active world, its own UI graphs
    // Render and present
}
```

`Update` advances the engine's clock by `dtime`, then updates the engine's game session (see [Game Session Update](#game-session-update)); an engine with several game sessions updates them in the order they were emplaced. Every change the app can observe in a game session happens inside `Update`, and between two calls everything the app reads from the engine's game sessions is stable.

### Graphics Device and Renderer

An engine has one **graphics device** and one [renderer](../../docs/Rendering.md#renderer), which `CreateEngine` creates and the engine holds for its whole life:

```cpp
XGfxDevice *XEngine::GetGfxDevice();
XRenderer *XEngine::GetRenderer();
```

The worlds and UI graphs of every game session of the engine, and the content they show, use the engine's graphics device, and its renderer draws them with the device's render queue. The app creates its swap chains and other device resources, such as mesh data and textures, with the engine's device. The renderer is called on the engine's [update thread](#the-update-thread).

An engine created with no `pGraphicsBackend` has no graphics device or renderer, and `GetGfxDevice` and `GetRenderer` return `nullptr`. Its game sessions have no worlds or UI graphs: adding one fails with `Gem::Result::Unavailable`.

### Assets

An **asset** is content that does not change once created, such as a model, and that every game session of the engine may use. An engine has one **asset library**, which creates assets from descriptions, and which the engine holds for its whole life:

```cpp
XAssetLibrary *XEngine::GetAssetLibrary();
Gem::Result XAssetLibrary::CreateModel(const ModelDesc &desc, const char *name, XModel **ppModel);
```

- **Descriptions.** Each `Create` method of the asset library creates an asset from a plain description, which it copies, and the caller receives a strong reference to the asset. A description holds tables of entries that refer to one another by index, so an app that writes one in code and a loader that reads one from a package create the same asset.
- **Shared and immutable.** An asset exists while any strong reference to it does. Its methods read it, and may be called from any thread, as the asset library's may.
- **Models.** A **model** is an asset that instantiating turns into live objects. An `XModel` holds a world object's nodes, the bones of its skeletons among them, the elements on them as their descriptions, and its animation clips, and `XSceneGraph::EmplaceWorldObject` instantiates it (see [Instantiation](#instantiation)). A model retains the device resources its description refers to, such as mesh data and materials, which belong to the engine's graphics device.

### Clocks

Time is kept by **clocks**, which form a tree: the engine's clock, each game session's clock under it, and each world's clock under its game session's.

```cpp
Gem::Result XEngine::SetMaxStep(float seconds);
void XGameSession::SetPaused(bool paused);      // likewise XWorld
void XGameSession::SetTimeScale(float scale);   // likewise XWorld
double XGameSession::GetElapsedTime();          // likewise XEngine and XWorld
```

- **Steps.** `Update` gives the engine's clock a step of `dtime`, clamped to the engine's maximum step, 0.25 seconds by default, so a stall or a breakpoint does not lurch the game sessions forward. Each other clock's step is its parent's step times its **time scale**, or zero while it is **paused**.
- **Defaults.** A clock starts unpaused with a time scale of 1, so it follows its parent one to one until its pause or time scale is set. The app and behaviors set a game session's or a world's pause and time scale, and the latest setting holds.
- **Elapsed time.** Each clock accumulates its steps into its elapsed time since its creation.
- **Which clock.** A world's content, its world objects with their behaviors and animation, and its UI graphs, runs on its world's clock, so pausing a game session pauses its worlds. A game session's own UI graph runs on the game session's clock, or on the engine's once `XUIGraph::SetClock(UIClock::Engine)` sets it, so a pause menu animates while its game session is paused.

**Precision.** A step is a `float` in seconds. Elapsed time is a `double` in seconds: a `float` holds elapsed time to 2 ms after 4.5 hours and to 7.8 ms after a day, where a `double` holds it to about 0.1 microseconds after 30 years.

**Local timelines.** An animation clip's time, a particle's age, and a cutscene's position are positions on **local timelines**. A local timeline maps a clock's elapsed time to a position in its own range, through an offset, a scale, and wrapping or clamping. Its consumer computes the mapping in `double`, and the position, bounded by its range, is a `float`.

## Worlds and World Objects

A **world** (`XWorld`) is everything that exists in one place, such as a game level, an entire open world with streaming regions, a main menu, or a loading screen. Several worlds may exist and be shown at once, such as a loading screen shown until the next level is ready, or a character preview drawn over a game in progress. Each world holds its own state, such as its scene graph and its UI graphs. Settings that apply to every world, such as display gamma, upscaling, the frame-rate display, and logging, belong to the engine as a whole.

A world holds one **scene graph** (`XSceneGraph`): the world's **world objects** (`XWorldObject`), whose nodes form one hierarchy, linked within each world object by parent index and between world objects by attachment (see Attachment below), and the world's background. The world also holds the **UI graphs** of its screen-space UI, such as its HUD and menus, drawn over the rendered world. The world creates its scene graph with itself and holds it for its whole life, as the engine holds its renderer: `XWorld::GetSceneGraph` returns it, and `XSceneGraph::GetWorld` returns its world. A UI graph shown independently of every world, such as a console, is one of the game session's own UI graphs.

A world object holds the state of something in a world: an instance of a model, with its nodes, its scene elements, and its animation controller, content the app builds from nodes and scene elements, or state alone, such as a computer opponent in a strategy game. `XSceneGraph::EmplaceWorldObject` makes a world object in the scene graph, at the top level: given a model, an [instance](#instantiation) of it, or, given none, a world object with one node, under which the app appends nodes and makes scene elements. `XSceneGraph::RemoveWorldObject` queues it for deletion (see Removal below). A world object is in the scene graph that made it for its whole life.

**Nodes.** A world object's **nodes** are **packed** into arrays it holds: each node is a name, a local transform, and the index of its parent node, and is addressed by its **index** in them. The nodes are ordered parents first, so a node's parent has a lower index than the node, and node 0 is the world object's **root node**, which every world object has, and whose transform is the world object's. Every other node's parent is a node of the same world object, and node 0's parent is a node of another world object, or none, at the top level. A node's global matrix is its local matrix times its parent's global matrix (row vectors), so a world object composes its nodes' global matrices in one pass in index order, each from its parent's, which that pass has already composed. A world object starts with the nodes its model makes, or with node 0 alone, and `XWorldObject::AppendNode` appends a node to it, such as a camera boom on a player. Each of a skeleton's **bones** has a node, made with the bone's rest transform as its local transform, and a **socket**, such as a hand that holds a sword, is a node whose parent is a bone's node. Nodes are never removed or reparented in their world object, so an index stays valid for the world object's whole life.

**Scene elements.** A **scene element** (`XSceneElement`), a camera, a light, or a mesh instance, is a leaf on one node of a world object, and belongs to that world object for its whole life. It contains nothing and has no transform of its own: it sits at its node, and content placed apart from a node is on a node appended for it. `XWorldObject::EmplaceCamera`, `EmplaceLight`, and `EmplaceMeshInstance` make a scene element on one of the world object's nodes, and `XWorldObject::RemoveSceneElement` takes it off and releases it. A camera or a light that stands alone, such as a spectator camera or the sun, is on node 0 of a world object of its own, which gives it what every world object has: behaviors, animation, a unique name, and removal.

**Skins.** A skinned mesh instance deforms with its **skin**: a list of bones, each a node of its world object and the inverse bind matrix that maps the mesh's geometry into that node's space at bind time. A bone's skinning matrix is its inverse bind matrix times its node's global matrix (row vectors), so the mesh follows its bones wherever animation or game code moves them, and its own node places its bounds. A skin names its bones by their node indices in its world object, as a model's skin names them by model node index, so a skin's bones are nodes of its mesh instance's world object, such as a character's body and cape rigs. A model mesh bound in the pose its model's nodes hold can leave out its inverse bind matrices, and the model derives each one from the mesh node's and the bone node's model-space matrices ([XAssetLibrary](../../docs/CanvasCore/XAssetLibrary.md)).

**References.** A world holds a strong reference to its scene graph, a scene graph to each of its world objects, and a world object to each scene element on its nodes. A world object holds a weak reference to its scene graph, and each of its scene elements a weak reference to it.

In this world, a windmill has an arrow stuck in one of its blades, and an elevator carries a car and its driver:

```
(top level)
 +-- [Ground]
 |    0 Ground          {mesh}
 +-- [Windmill]
 |    0 Windmill
 |    +-- 1 Frame       {mesh}
 |         +-- 2 Shaft
 |              +-- 3 Blade 1  {mesh}
 |              +-- 4 Blade 2  {mesh}
 |                   +-- [Arrow]               attached to (Windmill, 4)
 |                        0 Arrow  {mesh}
 +-- [Elevator]
      0 Elevator
      +-- 1 Platform    {mesh}
           +-- [Car]                           attached to (Elevator, 1)
                0 Car   {mesh}
                +-- 1 Seat
                     +-- [Driver]              attached to (Car, 1)
                          0 Driver  {mesh}

[name]   a world object; the scene graph holds every world object
         strongly
n Name   node n of the world object it is listed under
{...}    a scene element on the node it is listed beside; its world
         object holds it strongly
```

**Attachment.** A world object's place in the scene graph is its root node's parent. A **top-level** world object's root node has no parent, as `XSceneGraph::EmplaceWorldObject` makes it. `XWorldObject::Attach(pObject, node, keepWorldTransform)` attaches a world object to node `node` of the world object `pObject`: its root node's parent becomes that node, keeping either the root node's local transform or its world transform, as the caller chooses. The world object is then **attached to** that node, written (world object, node index). Attachment is the only link between world objects' nodes: node 0's global matrix is composed from the global matrix of the node it is attached to, so a world object composes its nodes after the world object it is attached to has composed its own, and the world objects attached to it compose after it. In the example, the arrow is attached to `(Windmill, 4)`, the car to `(Elevator, 1)`, and the driver to `(Car, 1)`, and the ground, the windmill, and the elevator are top-level. `XWorldObject::Detach(keepWorldTransform)` returns a world object to the top level the same way, and `XWorldObject::GetParent` and `GetParentNode` return the world object and node it is attached to. Attaching or detaching a world object changes only its root node's parent, and the world objects attached to its nodes, directly or in turn, move with it. A world object is attached only to a world object that is not itself and not attached to it, directly or in turn. Attachment also says how long a world object stays in its world: removing a world object removes the world objects attached to its nodes, unless the app attaches them elsewhere or detaches them first (see Removal below).

**Active world objects.** Each world object is **active** or **inactive**, and starts active. `XWorld::Update` updates the world's active world objects and leaves its inactive ones as they are, and the world draws the scene elements of its active world objects only. An inactive world object keeps its place in the graph, its attachments, its nodes, its scene elements, and its unique name, and handles no events; the events outstanding for it, such as worker events waiting for the next update, are dropped. Updating a world object updates its animation controller, if it has one, then its scene elements. A world object attached to a node of an inactive world object is updated and drawn when it is active itself. `XSceneGraph::DeactivateObject` and `XSceneGraph::ActivateObject` change which world objects are active, such as a pool deactivating the projectiles it holds until their next shot, or a game keeping a defeated enemy until it respawns. A change made from a handler of a [scene graph event](#scene-graph-events) applies to the `XWorld::Update` that raises the event, which updates the world objects after it raises its events.

**Removal.** `XSceneGraph::RemoveWorldObject` puts a world object in the scene graph's **deletion queue**. A queued world object stays in its place, is not updated or drawn, handles no events, and stays queued, and every reference to it and its scene elements stays valid until it is deleted. The scene graph empties its deletion queue at the start of its world's next `XWorld::Update`, the **deletion point**, before it raises its other events:

1. **Attachment.** Each world object attached to a node of a queued world object is **due for removal**. The scene graph raises `ParentRemoved` for it, and its handlers may attach it elsewhere, such as the car an app attaches to the floor its elevator stopped at, or detach it. The scene graph queues each one they leave, which makes the world objects attached to its nodes due in turn.
2. **Announcement.** The scene graph raises `ObjectRemoved` for each queued world object, in the order they were queued, so that every context that refers to one, such as a player's targeting, addresses its deletion: it drops its reference, or moves its interest elsewhere, and may still read what it refers to, such as its final position.
3. **Deletion.** The scene graph delivers the [behavior callbacks](../../docs/Behaviors.md#lifecycle) of the queued world objects, then deletes them. Deleting a world object frees its nodes and its unique name, and releases its scene elements.

What a handler queues during these steps goes through them at the same deletion point, and the scene graph deletes once nothing more is queued. Removing an elevator removes the car on its platform and the driver in the car, and an app that detaches the car first keeps the car, with the driver in it. Removing the world object of a world region removes the content attached to its nodes the same way. Nothing takes a world object out of the deletion queue.

**Names.** A world object's name, like that of any engine object, is for logs and debugging, and any number of world objects may share one. Nodes and scene elements have names too, usually unique within a world object: `XWorldObject::FindNode` finds the index of the first of a world object's nodes with a name, and `XWorldObject::FindElement` finds the first of its scene elements with a name. A world object that needs to be found by name has a **unique name**, which no other world object in its scene graph has. `XSceneGraph::SetUniqueName` gives a world object in the scene graph a unique name, or clears it, and `XSceneGraph::FindObject` finds the world object that has a unique name. Giving a world object a unique name that another world object has fails. A world object keeps its unique name while it is inactive or queued, and deleting the world object, or destroying the world, frees the name.

### Scene Graph Events

A scene graph is an [event source](../../docs/Events.md#event-sources), and raises these events:

| Event type | Arguments | Raised when |
|---|---|---|
| `ParentRemoved` | `Object`: the world object | A world object is due for removal |
| `ObjectRemoved` | `Object`: the world object | A queued world object is about to be deleted |

- **Update thread.** A scene graph raises its events on its engine's [update thread](#the-update-thread).
- **Delivery.** A scene graph raises its events from inside its world's `XWorld::Update`, in the order they happen: the removal events at its deletion point, at the start of the update, then its other events, before it updates the world's world objects. A call that causes an event, such as `XSceneGraph::RemoveWorldObject`, raises no event itself.
- **Calls from a handler.** A handler may call any method of its engine's live objects except `XEngine::Update`, as [app code that Canvas calls](#app-code) may. The events its calls cause are raised by the same `XWorld::Update`, before it updates the world's world objects.

## Game Sessions

A **game session** (`XGameSession`) is one run of a game: it has worlds and its own UI graphs, and runs its active world. The engine retains its game sessions:

```cpp
Gem::Result XEngine::EmplaceGameSession(const char *name, _Out_opt_ XGameSession **ppSession);
Gem::Result XEngine::RemoveGameSession(XGameSession *pSession);
```

`EmplaceGameSession` makes a game session with no worlds, which the engine updates until `RemoveGameSession` takes it out. `ppSession`, which may be `nullptr`, receives a strong reference to it, which the caller retains or releases (see [Live Objects](#live-objects)). A removed game session is no longer updated, and is destroyed when its last strong reference is released.

An app usually runs one game session. An engine has several when separate runs share its graphics device, renderer, and loaded content, each with its own worlds, clock, and active world: an editor's edit session beside a play session that tests the game in the editor, or the server session and client sessions of a networked game run in one process.

**Worlds.**

```cpp
Gem::Result XGameSession::EmplaceWorld(const char *name, _Out_opt_ XWorld **ppWorld);
Gem::Result XGameSession::RemoveWorld(XWorld *pWorld);
Gem::Result XGameSession::ActivateWorld(XWorld *pWorld);
```

`EmplaceWorld` makes a world of the game session, with no world objects, which renders with the engine's graphics device, until `RemoveWorld` takes it out. Removing the active world leaves the game session with no active world. `ActivateWorld` makes one of the game session's worlds the active world at the game session's next update, and supersedes an outstanding [request](#requesting-a-world).

### Game Session Update

`XEngine::Update` updates its game session, or each of its game sessions in turn. A game session's update advances its clock, raises its events, updates its active world, as `XWorld::Update` does, and then updates its own UI graphs, as `XUIGraph::Update` does. Every change the app can observe in a game session happens inside its update: a request's status, the active world, instances that finished loading, and the events that report them. The game session's other worlds keep their state, and their clocks hold.

## Game Worlds

A game session that runs a built project's content offers the worlds the built project lists in `worlds`. Each entry is a **world definition**: one [world bundle](../CanvasPkg/README.md#worlds), its always-present content, and its [world regions](../CanvasPkg/README.md#world-regions). Loading a world definition makes an `XWorld`, one of the game session's worlds, which the game session keeps supplied while it is loaded, adding and removing the world objects of its regions as they stream.

- **One world is active.** From the first activation on, a game session has one **active world**: the world its latest successful request activated, until that world is removed. Other worlds may be loaded at the same time, such as the next level loading while a loading screen is active.
- **Menus and HUDs are UI graphs.** A world's menus and HUD are its [UI graphs](#worlds-and-world-objects), drawn over the rendered world. A startup screen is a world whose content is mostly UI, and an in-game options screen can be a UI graph of the current world.
- `XGameSession::GetActiveWorld` returns the active world, or null before the first activation.

### Requesting a World

Every change of the active world is a request:

```cpp
Gem::Result XGameSession::RequestWorld(const char *worldPath, XWorldRequest **ppRequest);
```

`worldPath` is one of the built project's `worlds` entries, written `package/bundle` with the package's project name. `RequestWorld` returns an error for a request it can reject at once, such as a world the built project does not list, and otherwise returns a request that the game session carries out over its later updates: it loads the world, and activates it once it is loaded. The app requests worlds today; content that requests worlds, such as a menu button or a portal, uses the same operation.

- **One request is outstanding.** A new request supersedes the outstanding one, which then reports `Superseded`.
- **A failed request leaves the active world active.** A world that fails to load, such as one with a path reference that does not resolve, is reported as failed, and the active world is unchanged.

An `XWorldRequest` reports its progress. Its status changes only inside the game session's update:

| Status | Meaning |
|---|---|
| `Pending` | Requested, not yet loading |
| `Loading` | Loading; `GetProgress` returns the fraction loaded |
| `Activated` | The world is the active world |
| `Failed` | The world did not load; `GetResult` returns the cause, and the log holds the details |
| `Superseded` | A later request replaced this one before it was activated |

### Game Session Events

A game session is an [event source](../../docs/Events.md#event-sources), and raises these events:

| Event type | Arguments | Raised when |
|---|---|---|
| `WorldActivated` | `World`: the world | A world becomes the active world |
| `WorldDeactivated` | `World`: the world | The active world is replaced |
| `WorldRequestFailed` | `Request`: the request | A request fails |

- **Delivery.** A game session raises its events on its engine's update thread, from inside its update, in the order they happen. A call that causes an event, such as `RequestWorld`, raises no event itself.
- **Calls from a handler.** A handler may call any method of its engine's live objects, such as `RequestWorld` or a method of one of its game session's worlds, except `XEngine::Update`. A world requested from inside a handler is carried out by the game session's later updates.

Handling these events is optional: polling an `XWorldRequest` and calling `GetActiveWorld` observe the same changes, since both change only inside the game session's update.


## Path Resolution

The engine resolves each [path reference](../CanvasPkg/README.md#paths) in a package through the game session's built project: the path's package name resolves by CanvasProject's [package-name rules](../CanvasProject/README.md#package-names), its bundle and asset names resolve through that package's name directories, and the asset it names has the `AssetType` the path's field declares.

A path that does not resolve, or resolves to an asset of another type, fails the load of the content that holds it: a world whose content holds one fails its request. A project build validates every path, so such a path means the project's package files differ from the ones the build validated together.

**Nested node paths** resolve through the nested instances of the instance that holds the placement (see CanvasPkg's [Attaching to Nested Instances](../CanvasPkg/README.md#attaching-to-nested-instances)): each placement name finds the nested instance of that placement within the instance reached so far, and the last name finds the node of that name in the last instance reached. A nested node path that does not resolve fails the load of the content that holds the placement, as a path does. A package build validates the nested node paths that reach only bundles of its own package.

**Bone and track node names** resolve within the bundle that uses the mesh or animation that holds them (see CanvasPkg's [Bones](../CanvasPkg/README.md#nodes)): each names a node of that bundle. A bone whose name does not resolve fails the load of the content that holds the mesh instance, as a path does. An animation track whose node name does not resolve is left out of its clip, and the load logs it, so the clip plays on the nodes it does resolve. A package build validates the names of the meshes and animations in its own package.

**Shared assets are loaded once per engine.** A shared asset that several instances, worlds, or game sessions use, such as a texture, is loaded once, into the engine's [asset library](#assets), and kept while any loaded content uses it.

## Instantiation

Package content becomes engine objects through [models](#assets). A bundle that the engine instantiates loads into an `XModel`, its **model**: the tables of the bundle's [`Model`](../CanvasPkg/README.md#cpkgmodeldata-assettypemodel) asset become the model's tables, entry for entry, so the asset's node `i` is model node `i`, and the shared assets they reference become the GPU resources the model shares across its instances. Each [instance](../CanvasPkg/README.md#instances) of the bundle is a [world object](#worlds-and-world-objects), created by instantiating the model into a world. The world object's nodes are a copy of the model's, under its root node.

| Package content | Engine object |
|---|---|
| A `Nodes` entry | A node of the world object |
| A `MeshInstances` entry | `XMeshInstance` on its node, drawing the `MeshData`'s `XGfxMeshData`, with the entry's `Materials` as its [materials](../../docs/CanvasCore/XMeshInstance.md#materials) |
| A `Cameras` or `Lights` entry | `XCamera` or `XLight` on its node |
| `Material`, `Image` | `XGfxMaterial`, `XGfxTexture` |
| A `MeshFields` entry | `XMeshField` on its node, drawing the `MeshData`'s `XGfxMeshData` at each of its transforms |
| A `Placements` entry | A world object named after the placement, a nested instance of the placed bundle's model, attached to what the placement attaches to |
| A skinned `MeshData`'s `Bones` and `BindPoses` | The skin of each `XMeshInstance` that draws it: the nodes its mesh instance binds its bones to, with their inverse bind matrices |
| A `Clips` entry, with the `Animation` asset it plays | An animation clip, whose bound tracks animate their nodes, played through each instance's `XAnimationController` |
| `WorldSettings` | The world's settings: its background and skyboxes, and the camera that first shows it |

`XSceneGraph::EmplaceWorldObject` instantiates the model it is given, making the instance's world object in the scene graph, at the top level. Its root node, node 0, is the **instance root**, and model node `i` is its node `i + 1`, so the model's top-level nodes are children of the instance root. The world object holds the instance's animation controller when the model has animation clips. The app attaches the world object where it belongs, or leaves it at the top level.

An instance root's local transform is the instance's instance transform, and the bundle's nodes and attachments that are relative to the instance transform are on the instance root. A nested instance's world object is attached, with the placement's `Transform`, to what its placement attaches to: a node of the world object of the instance holding the placement, its instance root, or the node of another nested instance's world object that the placement's nested node path names. A nested instance's world object has its placement's name, and is unnamed when its placement is. A world bundle's or world region's world object is top-level, with the identity transform.

`XModel` covers a bundle's node hierarchy, meshes, materials, textures, cameras, lights, skins, and animation clips. The rest of a bundle's `Model` asset extends it:

- **Placements**: nested instances, instantiated with the instance that holds them, each as its own world object.
- **Mesh fields**: an `XMeshField` groups its transforms into spatial clusters, each with its own bounds, so the world culls a field cluster by cluster and the renderer draws the visible clusters with GPU instancing. Entries beyond the field's cull distance from the camera are not drawn.
- **Mobility**: each node's effective [mobility](../CanvasPkg/README.md#mobility), which the world uses to treat static content as fixed.
- **Shared assets across bundles**: an `XModel` holds the GPU resources of its own bundle, where a shared asset may be referenced from any bundle of any package in the project.

**Runtime instances.** Content requested at runtime, such as a spawned character, is an instance of a bundle with an instance transform and a mobility that the requester supplies. The interface that requests one is defined with the [streaming](#streaming) model, since its bundle may need loading first.

## Streaming

A game session's content moves through these states:

| State | Holds |
|---|---|
| **Built project open** | Every package's header and name directories |
| **World loaded** | A world bundle's always-present content, and the shared assets it uses |
| **World active** | The loaded world that is the game session's active world |
| **Region resident** | A world region's content, loaded while the region's `StreamingBounds` is near a streaming source, as a top-level world object |

Loading runs on worker threads, and its results are applied inside the game session's update. Which worlds stay loaded when they are not active, what a streaming source is, the distances at which regions load and unload, and how content requested at runtime is loaded, are open; they are the next part of this spec to define.

## API Reference

The [API reference](../../docs/CanvasCore/CanvasCore.md) describes each public interface and function: what each method does and the results it returns.

## Source Layout

| Path | Description |
|---|---|
| `src/CanvasCore/README.md` | This spec |
| `src/Inc/CanvasCore.h` | Public header |
| `src/CanvasCore/*.cpp`, `src/CanvasCore/*.h` | Implementation and internal headers |

## Future Directions

Directions the current design leaves room for. None are committed plans:

- **Input**: one input pipeline per game session. The app connects its window to its `XGameSession` once, and the game session takes in the window's input messages and passes each through a chain of stages, in order:
  1. The active world's UI graphs, topmost first, through the same processing as `XUIGraph::SendInput`.
  2. The active input context, which maps devices to named actions, such as `Jump`, with each world able to select its context.
  3. Picking: the world object under the pointer.

  A stage that handles an input stops it from reaching the stages after it, so a click on a button does not also reach gameplay. Every stage raises [events](../../docs/Events.md): actions as events that game code and behaviors handle, and pointer events on a picked world object as on a UI graph node. `XUIGraph::SendInput` stays the way to pass input to a UI graph the pipeline does not reach, such as one drawn into a texture on an object in a world, and `XRawInput` stays the way to poll device state.
- **Overlay content**: UI content types in packages, so a world declares its overlays, and an interface for pushing an overlay over the active world.
- **Content-driven requests**: content that requests worlds and instances, such as a menu button bound to a world or a script on a portal, through the same operations the app uses.
- **Game session frames**: a game session holds the composition of its frames, its [frame sequence](../../docs/Rendering.md#frame-sequence), the views it draws and the graphs rendered into each, built through public `XGameSession` methods as its worlds are. `XEngine::Update` renders each game session's frames with the engine's renderer after updating it, and the app keeps its loop, the message pump, and the wall clock.
- **Assets with GPU resources**: mesh, texture, and material assets, which the asset library creates from descriptions that hold their data, making their GPU resources with the engine's graphics device, so that apps and loaders create content without calling the device.
- **Asset residency**: the asset library indexes each asset it loads by the package asset its path resolves to, and its index retains none of them, so an asset stays loaded while content that uses it does, and unloading a world frees the assets only it used. Residency policy, such as a budget per world or a menu's assets kept loaded between visits, is a layer above the library, which stays one per engine. A game session may mount packages of its own over its built project's, such as a mod's, and resolves its paths through them, so two game sessions that resolve one path differently use different assets. Reloading a changed asset creates new assets for it and for the assets that refer to it, such as models, and swaps them into the live objects that used the old ones, since an asset never changes once created.
- **Worlds without a device**: worlds and their content free of any graphics device, which the renderer makes resident on its device when it draws them, so that a server or a tool runs a game session with no renderer.
- **Counted pauses**: a clock's pause counted per request, so that two pauses, such as a pause menu's and a cutscene's, do not end each other's.
- **Resetting nodes to their model**: a method that sets a world object's nodes back to the local transforms its model gave them, such as a skeleton's rest pose; until then, a game sets them from `XModel::GetNodeTransform`.
- **Splitting a world object**: a method that makes a new world object from some of a world object's nodes, such as a chunk breaking off a destructible wall, for games that need it often; until then, a game makes such a part as a world object of its own.
- **Camera aspect constraints**: an optional aspect ratio on a camera that its view keeps by letterboxing, and a choice of which field of view, vertical or horizontal, stays fixed as a view's aspect ratio changes, for cameras authored with a horizontal field of view.
- **Deferred calls**: a call, made from any thread, that queues work to run on an engine's update thread at its next `XEngine::Update`, so that a loading thread hands its results to a game session through Canvas instead of through a queue of the app's own. It relates to deferred event delivery ([Events Open Issue 2](../../docs/Events.md#open-issues)).
