# CanvasCore

CanvasCore is the Canvas engine core: [worlds and world objects](#worlds-and-world-objects), the scene graph, models, cameras, lights, UI graphs, and the **game runtime** that opens a game from its built [project](../CanvasProject/README.md) and runs its [worlds](#game-worlds). It takes no dependency on a graphics API; a graphics backend is loaded at runtime as a [plugin](#plugin-architecture). Its public interface is `src/Inc/CanvasCore.h`.

This spec is the **Canvas engine spec** that the [CanvasPkg](../CanvasPkg/README.md) and [CanvasProject](../CanvasProject/README.md) specs refer to: it defines how the engine opens a built project, activates its worlds, resolves path references, and instantiates package content.

## Layers

CanvasCore's API has two layers:

| Layer | Holds | Used by |
|---|---|---|
| **World API** | `XWorld`, `XWorldObject`, scene nodes and their elements (`XMeshInstance`, `XMeshField`, `XCamera`, `XLight`, ...), `XModel`, `XUIGraph` | An app that builds and renders its own worlds, such as a model viewer, and the game runtime |
| **Game runtime** | `XGame`, `XWorldRequest`, and the [streaming](#streaming) of package content | An app that runs a game's content |

The game runtime is built on the world API: each world it runs is an `XWorld`, and each instance of package content is a world object. The world API holds no reference to the game runtime. An app may use the world API alone, the game runtime, or both.

## GEM Interface Model

Canvas objects expose functionality through **GEM interfaces**, a COM-inspired system that provides reference counting (`AddRef` / `Release`), interface discovery (`QueryInterface`), and 64-bit interface IDs. Smart pointers (`Gem::TGemPtr<T>`) manage lifetimes automatically.

Interfaces are declared with `GEM_INTERFACE_DECLARE` and mapped in concrete classes via `BEGIN_GEM_INTERFACE_MAP` / `GEM_INTERFACE_ENTRY` macros. This gives Canvas a binary-stable ABI boundary and makes the plugin architecture possible. Every call that can fail returns a `Gem::Result`.

Canvas implements its own interfaces, and an app passes to Canvas only objects that Canvas or its graphics backend created. The interfaces an app implements are named as such, such as the `XLogger` it passes to `CreateEngine`, and the `XBehavior` and `XBehaviorFactory` it passes for [behaviors](../../docs/Behaviors.md), which Canvas holds by reference count. The app receives what a Canvas object reports as [events](../../docs/Events.md), through the `XEventHandler` objects it adds to the object, which the object holds by reference count.

## Plugin Architecture

Plugins, such as graphics backends, are shared libraries loaded at runtime. The host calls `XEngine::LoadPlugin(path)`, which loads the library, calls its exported `CreateCanvasPlugin` factory, and returns the module's `XPlugin`. Each family of plugins declares a typed interface that inherits `XPlugin`, and the host gets it with `QueryInterface`. A graphics backend's interface is `XGfxBackend`. A family interface's creation methods take typed descriptions of what they create, such as the validation a graphics device runs with. This keeps CanvasCore free of any graphics-API dependency and leaves room for alternative backends.

## Threads

These rules cover every public CanvasCore interface. A graphics backend states its own rules for its device and resource interfaces.

### The Update Thread

Every **live object** belongs to a game: the game itself, its worlds, their world objects, scene nodes and the nodes' elements, behavior bindings, the game's UI graphs with their nodes, elements, and bindings, and its renderers. The game creates them, with `XGame::CreateWorld`, `CreateWorldObject`, `CreateSceneNode`, `CreateCamera`, `CreateLight`, `CreateMeshInstance`, `CreateUIGraph`, `CreateUITextElement`, and `CreateRenderer`, and they belong to it for their lifetime, in one of its worlds or in none.

Each game has one **update thread**, the thread that creates it with `XEngine::CreateGame` or `XEngine::OpenGame`. Canvas objects are not thread-safe, and a game's live objects are called only on its update thread. A method that returns a `Gem::Result`, called on a live object from another thread, changes nothing and returns `Gem::Result::WrongThread`, and Debug builds log every call on a live object from another thread.

The app runs the game with `XGame::Update`, once per frame on the update thread (see [Games](#games)). It is the one call that advances the game: the updates of the game's worlds and UI graphs, `XWorld::Update` and `XUIGraph::Update`, run inside it.

### Any-Thread Calls

These calls may be made from any thread, concurrently:

- `AddRef`, `Release`, and `QueryInterface`, on every object.
- Every `XEngine` method.
- The methods of an `XModel` that read it. A model is immutable once built, and every game's world objects may instantiate it.

An `XModelBuilder` is called by one thread at a time, which may be any thread, so a worker thread builds a model, and the graphics backend's creation calls build GPU resources on worker threads under the backend's own rules.

**Final release.** Releasing the last reference to an object destroys it on the thread that releases it. A live object destroyed on another thread than its game's update thread races with the game, so an app releases the last reference to a live object on the update thread, and takes care that a reference it releases on another thread is not the last. Debug builds log a live object destroyed on another thread than its game's update thread.

### App Code

Canvas calls app code, such as behaviors, behavior factories, event handlers, and UI item sources, only on the update thread, from inside two calls: `XGame::Update` and `RaiseEvent`. Every other call runs no app code, and the events it causes are raised later, from an `XGame::Update`. The exceptions are the [log sink](#worker-threads) and the destructors of the app objects Canvas holds, which run on the thread that releases their last reference. App code that Canvas calls may call any method of its game's live objects except `XGame::Update`.

### Worker Threads

- **Worker threads call no app code, and report later.** Worker threads, Canvas's own and the app's, build immutable content, such as models and their GPU resources, and the update thread puts it to use. Canvas reports the results of its own work as events raised from a later `XGame::Update`.
- **The update thread waits only for work within a frame.** Canvas may split the work of an update across worker threads and wait for it within that update, such as for culling or animation. Long-running work, such as loading, reports its results at a later update, and the update thread waits for none of it.
- **Teardown delivers no callbacks.** Releasing the last reference to an object cancels its pending work and delivers no callback. Worker threads the object uses stop before it is destroyed.
- **Log sinks are called from any thread.** The `XLogger` an app passes to `CreateEngine` may be called from any thread, concurrently. It is the one app-supplied interface Canvas calls from its own threads.

### Loading on Several Threads

Content is loaded in two steps: worker threads build immutable content, such as models with `XModelBuilder` and their GPU resources, and the update thread instantiates it into the game's worlds. A game loads its packages' content the same way (see [Streaming](#streaming)). An app that saves a world on another thread copies the state it saves on the update thread, and serializes the copy on the other thread.

## Worlds and World Objects

A **world** (`XWorld`) is everything that exists in one place, such as a game level, an entire open world with streaming regions, a main menu, or a loading screen. Several worlds may exist and be shown at once, such as a loading screen shown until the next level is ready, or a character preview drawn over a game in progress. Each world holds its own state, such as its background and its UI graphs. Settings that apply to every world, such as display gamma, upscaling, the frame-rate display, and logging, belong to the engine as a whole.

A world holds a scene graph, a set of **world objects** (`XWorldObject`), and the **UI graphs** of its screen-space UI, such as its HUD and menus, drawn over the rendered world. A UI graph shown independently of every world, such as a console, is one of the game's own UI graphs.

A world object holds the state of something in a world: an instance of a model, with its nodes, skeleton instances, and animation controller, nodes the app builds itself, or state with no nodes at all, such as a computer opponent in a strategy game. A world object has a scene node as its **root node**, the top of the nodes it is made of, or has no root node and no nodes. `XGame::CreateWorldObject` creates a world object in no world: an [instance](#instantiation) of a model, whose root node is the instance root, or an empty world object, which the app gives a root node with `XWorldObject::SetRootNode`. `XWorld::AddWorldObject` adds a world object to a world, and `XWorld::ReleaseWorldObject` takes it out. A world object is in one world at most.

**References.** A world holds a strong reference to each of its world objects, and a world object holds a strong reference to its root node, if it has one. The graph holds every other node, through each node's references to its children. A world object holds a weak reference to the world it is in, and a root node holds a weak reference back to its world object.

In this world, a windmill has an arrow stuck in one of its blades, and an elevator carries a car and its driver:

```
(Scene root)
 +-- (Ground)
 +-- (Windmill) <====================== [Windmill]
 |    +-- (Frame)
 |         +-- (Shaft)
 |              +-- (Blade 1)
 |              +-- (Blade 2)
 |                   +-- (Arrow) <===== [Arrow]
 +-- (Elevator) <====================== [Elevator]
      +-- (Platform)
           +-- (Car) <================= [Car]
                +-- (Seat)
                     +-- (Driver) <==== [Driver]

(node)   a scene node; each node holds its children strongly
[name]   a world object; the world holds every world object strongly
<===     the world object holds its root node strongly, and the
         root node refers back to its world object weakly
```

**World object nodes.** A world object's nodes, its root node included, are ordinary scene nodes. A world object's root node **belongs to** it, and every other node inherits the world object of its parent. The world's root node belongs to no world object, so a node the app adds under it inherits none. In the example, `(Windmill)` through `(Blade 2)` belong to the windmill, and `(Scene root)` and `(Ground)` belong to no world object.

**Placement.** A world object in a world is **placed** when its root node is in its world's scene graph. It is placed by **attaching** it to a node, with `XWorld::PlaceObject`: its root node, with the root node's subtree, becomes the last child of that node, keeping either its local transform or its world transform, as the caller chooses. The world object is then **attached to** that node. In the example, the arrow is attached to `(Blade 2)`, the car to `(Platform)`, and the driver to `(Seat)`. A world object attached to a node that belongs to no world object, such as the windmill or the elevator, is a **top-level** world object. A world object is attached only to a node outside its root node's subtree, and the world objects attached to its nodes, directly or in turn, move with it. Detaching a world object, with `XWorld::DetachObject`, takes its root node's subtree off the node it is attached to and out of the graph, with the world objects attached to its nodes, so that it can be placed again later, as when a pooled projectile waits for its next shot. A world object is not placed when it has no root node, such as a computer opponent in a strategy game, or when its root node is not in its world's scene graph, such as an instance the app has added to the world and not yet placed, or one that is detached. Every world object in a world, placed or not, is held by the world, updated while it is active, and keeps its unique name, and the world draws no nodes of a world object that is not placed. Attachment also says how long a world object stays in its world: releasing a world object releases the world objects attached to its nodes, unless the app moves them first (see Release below).

**Root nodes.** `XWorldObject::SetRootNode` gives a world object a root node, replaces its root node, or clears it. `SetRootNode` accepts only a node that has no parent and is no other world object's root node. When the world object is placed, the new root node takes the old one's place among its siblings, and the old root node leaves the scene graph with its subtree, so an app that keeps several trees for one world object, such as a standing and a fallen statue, can swap them. An animation controller is held by the root node of the tree it was created for, so a tree keeps its animation when it is swapped out, and its animation pauses until it is swapped back in.

**Active world objects.** Each world object is **active** or **inactive**, and starts active. `XWorld::Update` updates the world's active world objects, placed or not, and leaves its inactive ones as they are. Updating a world object updates each of its nodes: the node's animation controller, if it holds one, then the elements bound to the node, such as its skeleton instances, which move their sockets. A world object attached to a node of an inactive world object is updated when it is active itself. The elements bound to nodes that belong to no world object are not updated. `XWorld::DeactivateObject` and `XWorld::ActivateObject` change which world objects are active, such as a pool deactivating the projectiles it holds until their next shot. A change made from a handler of a [world event](#world-events) applies to the `XWorld::Update` that raises the event, which updates the world objects after it raises its events.

**Release.** Releasing a world object, with `XWorld::ReleaseWorldObject`, takes its root node's subtree out of the graph and takes the world object out of its world, which releases its reference to it. A world object the app still holds keeps its root node, and can be added to a world again, such as the world of the next level. Each world object attached to a node of a released world object is **due for release**: it is attached to the node the release detached from, the former parent of the node taken out of the graph, keeping its world transform, and it stays in the world until the next `XWorld::Update`. The world raises `ParentReleased` for each world object due for release (see [World Events](#world-events)), and after its handlers return releases it, which makes the world objects attached to its nodes due for release in turn, so a whole tree of attached world objects is released by one `XWorld::Update`. A world object that is moved or detached before then, with `XWorld::PlaceObject`, `XWorld::DetachObject`, or a node operation that moves its root node, stays in the world. Releasing an elevator releases the car on its platform and the driver in the car. An app that moves the car out first, such as onto the floor the elevator stopped at, keeps the car, with the driver in it. Releasing the world object of a world region releases the content attached to its nodes the same way. A released world object with [behavior bindings](../../docs/Behaviors.md#lifecycle) stays whole, held by its world, until the next `XWorld::Update` delivers its behaviors' callbacks.

**Node operations.** The scene graph's node operations move nodes with their subtrees, and the world objects whose root nodes are in a subtree move with it. Adding or inserting a node that has a parent moves it in one step, whether to a new parent or among its siblings, and a root node moved to a new parent attaches its world object to that parent, as placing the world object does. A node is never added to its own subtree, and a world's root node has no parent, so each node is in at most one world's scene graph. Removing a node from its parent takes its subtree out of the graph, and the world objects whose root nodes are in the subtree are detached, as when a world object is detached, so a node removed and then added elsewhere moves with them. A node with no parent has its local transform as its world transform. A world draws the nodes in its scene graph and updates the world objects it holds, wherever their nodes are, so a node moved into another world's scene graph is drawn by that world, and a world object stays in its world until it is released.

**Names.** A world object's name, like that of any engine object, is for logs and debugging, and any number of world objects may share one. Nodes have names too, usually unique within a world object: `XWorldObject::FindNode` finds the first of a world object's nodes with a name, and `XSceneNode::FindChild` finds a node's first child with a name. A world object that needs to be found by name has a **unique name**, which no other world object in its world has. `XWorld::SetUniqueName` gives a world object in the world a unique name, or clears it, and `XWorld::FindObject` finds the world object that has a unique name. Giving a world object a unique name that another world object has fails. A world object keeps its unique name whether or not it is placed, and releasing the world object, or releasing the world, releases it.

### World Events

A world is an [event source](../../docs/Events.md#event-sources), and raises these events:

| Event type | Arguments | Raised when |
|---|---|---|
| `ParentReleased` | `Object`: the world object | A world object is due for release |

- **Update thread.** A world raises its events on its game's [update thread](#the-update-thread).
- **Delivery.** A world raises its events from inside `XWorld::Update`, before it updates the world's world objects, in the order they happen. A call that causes an event, such as `XWorld::ReleaseWorldObject`, raises no event itself. A world object due for release that is no longer in the world when its event is due has none.
- **Calls from a handler.** A handler may call any method of its game's live objects except `XGame::Update`, as [app code that Canvas calls](#app-code) may. The events its calls cause are raised by the same `XWorld::Update`, before it updates the world's world objects.

## Games

An app opens a **game** from a **built project**, the form of a project manifest that a project build writes (see CanvasProject's [Building a Project](../CanvasProject/README.md#building-a-project)):

```cpp
Gem::Result XEngine::OpenGame(XGfxDevice *pDevice, const char *manifestPath, XGame **ppGame);
```

`OpenGame` reads and validates the manifest, and opens every package it lists with `CCpkgReader`, reading each package's header and name directories and no payload. The packages and their [package names](../CanvasProject/README.md#package-names) are then fixed for the game's lifetime. The thread that calls `OpenGame` is the game's [update thread](#the-update-thread).

**Failure.** `OpenGame` succeeds only when the manifest is a valid built project and every package it lists opens. A missing package file, a file that is not a package, or a manifest entry that is not a `package` fails the open. On failure, `OpenGame` returns the failing `Gem::Result`, writes `*ppGame` as null, and logs each problem it found, naming the manifest entry and file.

**Startup.** When the built project declares a `defaultWorld`, `OpenGame` requests it, as [`RequestWorld`](#requesting-a-world) would, and `XGame::GetWorldRequest` returns that request, so the app can show its progress. A built project without a `defaultWorld` opens a game with no world requested, and its first world is the one the app requests.

**Games built in code.** An app creates a game with no worlds, and builds its content through the game's methods:

```cpp
Gem::Result XEngine::CreateGame(XGfxDevice *pDevice, XGame **ppGame, const char *name = nullptr);
Gem::Result XGame::CreateWorld(XWorld **ppWorld, const char *name = nullptr);
Gem::Result XGame::ReleaseWorld(XWorld *pWorld);
Gem::Result XGame::ActivateWorld(XWorld *pWorld);
```

The game renders with `pDevice`, and the thread that calls `CreateGame` is its update thread. `CreateWorld` creates a world in the game, with a root node and no world objects, which renders with the game's device and which the game holds strongly. `ReleaseWorld` releases the game's reference to a world that is not its active world. `ActivateWorld` makes one of the game's worlds the active world at the next `Update`, and supersedes an outstanding [request](#requesting-a-world).

**Update.** The app calls `XGame::Update` once per frame on the update thread. Every change the app can observe in the game happens inside `Update`: a request's status, the active world, instances that finished loading, and the events that report them. Between two calls to `Update`, everything the app reads from the game is stable. `Update` updates the active world, as `XWorld::Update` does, and then the game's own UI graphs, as `XUIGraph::Update` does.

```cpp
Gem::Result XGame::Update(float dtime);
```

## Game Worlds

A game offers the worlds its built project lists in `worlds`. Each entry is a **world definition**: one [world bundle](../CanvasPkg/README.md#worlds), its always-present content, and its [world regions](../CanvasPkg/README.md#world-regions). Loading a world definition creates an `XWorld`, and the game keeps it supplied while it is loaded, adding and removing the world objects of its regions as they stream.

- **One world is active.** From the first activation on, a game has exactly one **active world**: the world its latest successful request activated. Other worlds may be loaded at the same time, such as the next level loading while a loading screen is active.
- **Menus and HUDs are UI graphs.** A world's menus and HUD are its [UI graphs](#worlds-and-world-objects), drawn over the rendered world. A startup screen is a world whose content is mostly UI, and an in-game options screen can be a UI graph of the current world.
- `XGame::GetActiveWorld` returns the active world, or null before the first activation.

### Requesting a World

Every change of the active world is a request:

```cpp
Gem::Result XGame::RequestWorld(const char *worldPath, XWorldRequest **ppRequest);
```

`worldPath` is one of the built project's `worlds` entries, written `package/bundle` with the package's project name. `RequestWorld` returns an error for a request it can reject at once, such as a world the built project does not list, and otherwise returns a request that the engine carries out over later calls to `Update`: it loads the world, and activates it once it is loaded. The app requests worlds today; content that requests worlds, such as a menu button or a portal, uses the same operation.

- **One request is outstanding.** A new request supersedes the outstanding one, which then reports `Superseded`.
- **A failed request leaves the active world active.** A world that fails to load, such as one with a path reference that does not resolve, is reported as failed, and the active world is unchanged.

An `XWorldRequest` reports its progress. Its status changes only inside `Update`:

| Status | Meaning |
|---|---|
| `Pending` | Requested, not yet loading |
| `Loading` | Loading; `GetProgress` returns the fraction loaded |
| `Activated` | The world is the active world |
| `Failed` | The world did not load; `GetResult` returns the cause, and the log holds the details |
| `Superseded` | A later request replaced this one before it was activated |

### Game Events

A game is an [event source](../../docs/Events.md#event-sources), and raises these events:

| Event type | Arguments | Raised when |
|---|---|---|
| `WorldActivated` | `World`: the world | A world becomes the active world |
| `WorldDeactivated` | `World`: the world | The active world is replaced |
| `WorldRequestFailed` | `Request`: the request | A request fails |

- **Delivery.** A game raises its events on its update thread, from inside `Update`, in the order they happen. A call that causes an event, such as `RequestWorld`, raises no event itself.
- **Calls from a handler.** A handler may call any method of the game's live objects, such as `RequestWorld` or a method of one of its worlds, except `XGame::Update`. A world requested from inside a handler is carried out by later calls to `Update`.

Handling these events is optional: polling an `XWorldRequest` and calling `GetActiveWorld` observe the same changes, since both change only inside `Update`.


## Path Resolution

The engine resolves each [path reference](../CanvasPkg/README.md#paths) in a package through the game's built project: the path's package name resolves by CanvasProject's [package-name rules](../CanvasProject/README.md#package-names), its bundle and asset names resolve through that package's name directories, and the asset it names has the `AssetType` the path's field declares. [Export names](../CanvasPkg/README.md#exports-and-imports) resolve within the placed bundle's `ExportList`.

A path that does not resolve, or resolves to an asset of another type, fails the load of the content that holds it: a world whose content holds one fails its request. A project build validates every path, so such a path means the project's package files differ from the ones the build validated together.

**Bone names** resolve when the engine loads the asset that holds them, within the skeleton that asset references (see CanvasPkg's [Package Data Types](../CanvasPkg/README.md#package-data-types)): a skin's bones and a socket's parent bone become bone indices of that skeleton, as does each bone track's bone. A skin or socket whose bone name does not resolve fails the load of the content that holds it, as a path does. A bone track whose bone name does not resolve is left out of its animation, and the load logs it, so the animation plays on the bones it does resolve. As with paths, a project build validates every bone name.

**Shared assets are loaded once per game.** A shared asset that several instances or worlds use, such as a texture, is loaded once and kept while any loaded content uses it.

## Instantiation

Package content becomes engine objects through `XModel`. A bundle that the engine instantiates loads into an `XModel`, which serves as its **template**: the bundle's local assets become the model's node hierarchy and elements, and the shared assets they reference become the GPU resources the model shares across its instances. Each [instance](../CanvasPkg/README.md#instances) of the bundle is a [world object](#worlds-and-world-objects), created by instantiating the model into a world. The world object's nodes are a clone of the template's hierarchy.

| Package asset | Engine object |
|---|---|
| `TransformNode` | `XSceneNode` |
| `MeshInstance` | `XMeshInstance` on its node, drawing the `MeshData`'s `XGfxMeshData` |
| `Camera`, `Light` | `XCamera`, `XLight` on their nodes |
| `Material`, `Image` | `XGfxMaterial`, `XGfxSurface` |
| `MeshField` | `XMeshField` on its node, drawing the `MeshData`'s `XGfxMeshData` at each of its transforms |
| `Placement` | A world object, a nested instance of the placed bundle's model, attached to the placement's node |
| `SkeletonInstance`, with its `Skeleton` | A model skeleton, and in each instance an `XSkeletonInstance` on its node that holds the instance's pose |
| A socket: a `TransformNode` whose parent is a bone | A model socket: an `XSceneNode` that follows its bone |
| `MeshSkin` | The skin binding of each `XMeshInstance` that draws with it |
| `AnimationClip`, with the `SkeletalAnimation` assets it binds | An animation clip, played through each instance's `XAnimationController` |
| `WorldSettings` | The world's settings: its background and skyboxes, and the camera that first shows it |

`XGame::CreateWorldObject` instantiates the model it is given, creating the instance's world object, whose root node is a new **instance root** node with no parent. The instance root holds the instance's animation controller when the model has animation clips. The app adds the world object to a world and places it there.

An instance root's local transform is the instance's instance transform, and the bundle's nodes and attachments that are relative to the instance transform are on the instance root. A nested instance's world object is attached to its placement's node, with the placement's `Transform`. A world bundle's or world region's root node is a child of the world's root node, with the identity transform, so its world object is top-level.

`XModel` covers a bundle's node hierarchy, meshes, materials, textures, cameras, lights, skeletons with their sockets and skins, and animation clips. A skeleton's bones are not scene nodes: each instance's `XSkeletonInstance` holds their pose. A bundle's other structure extends it:

- **Placements**: nested instances, instantiated with the instance that holds them, each as its own world object.
- **Exports and import nodes**: an import node resolves to the exported node of its placement's nested instance.
- **Mesh fields**: an `XMeshField` groups its transforms into spatial clusters, each with its own bounds, so the world culls a field cluster by cluster and the renderer draws the visible clusters with GPU instancing. Entries beyond the field's cull distance from the camera are not drawn.
- **Mobility**: each node's effective [mobility](../CanvasPkg/README.md#mobility), which the world uses to treat static content as fixed.
- **Shared assets across bundles**: an `XModel` holds the GPU resources of its own bundle, where a shared asset may be referenced from any bundle of any package in the project.

**Runtime instances.** Content requested at runtime, such as a spawned character, is an instance of a bundle with an instance transform and a mobility that the requester supplies. The interface that requests one is defined with the [streaming](#streaming) model, since its bundle may need loading first.

## Streaming

A game's content moves through these states:

| State | Holds |
|---|---|
| **Game open** | Every package's header and name directories |
| **World loaded** | A world bundle's always-present content, and the shared assets it uses |
| **World active** | The loaded world that is the game's active world |
| **Region resident** | A world region's content, loaded while the region's `StreamingBounds` is near a streaming source, as a top-level world object |

Loading runs on worker threads, and its results are applied inside `Update`. Which worlds stay loaded when they are not active, what a streaming source is, the distances at which regions load and unload, and how content requested at runtime is loaded, are open; they are the next part of this spec to define.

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

- **Input**: one input pipeline per game. The app connects its window to its `XGame` once, and the game takes in the window's input messages and passes each through a chain of stages, in order:
  1. The active world's UI graphs, topmost first, through the same processing as `XUIGraph::SendInput`.
  2. The active input context, which maps devices to named actions, such as `Jump`, with each world able to select its context.
  3. Picking: the world object under the pointer.

  A stage that handles an input stops it from reaching the stages after it, so a click on a button does not also reach gameplay. Every stage raises [events](../../docs/Events.md): actions as events that game code and behaviors handle, and pointer events on a picked world object as on a UI graph node. `XUIGraph::SendInput` stays the way to pass input to a UI graph the pipeline does not reach, such as one drawn into a texture on an object in a world, and `XRawInput` stays the way to poll device state.
- **Overlay content**: UI content types in packages, so a world declares its overlays, and an interface for pushing an overlay over the active world.
- **Content-driven requests**: content that requests worlds and instances, such as a menu button bound to a world or a script on a portal, through the same operations the app uses.
- **Game frames**: a game holds the composition of its frames, its [frame sequence](../../docs/Rendering.md#frame-sequence), the views it draws and the graphs rendered into each, built through public `XGame` methods as its worlds are. The app's loop calls the game to update and to render its frames, and the app keeps the message pump and the wall clock.
- **Deferred calls**: a call, made from any thread, that queues work to run on a game's update thread at its next `XGame::Update`, so that a loading thread hands its results to the game through Canvas instead of through a queue of the app's own. It relates to deferred event delivery ([Events Open Issue 2](../../docs/Events.md#open-issues)).
