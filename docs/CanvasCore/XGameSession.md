# XGameSession

One run of a game: its worlds and its own UI graphs, which use the engine's [graphics device](XEngine.md#getgfxdevice-getrenderer). A session retains each of them until it removes it, or until the session itself is destroyed. The [Game Sessions](../../src/CanvasCore/README.md#game-sessions) section of the spec describes game sessions.

Inherits [`XObject`](XObject.md). Made in an engine by [`XEngine::EmplaceGameSession`](XEngine.md#emplacegamesession-removegamesession), and updated by [`XEngine::Update`](XEngine.md#update) while it is in the engine.

## Methods

### EmplaceWorld, RemoveWorld

```cpp
Gem::Result EmplaceWorld(const char *name, _Out_opt_ XWorld **ppWorld);
Gem::Result RemoveWorld(XWorld *pWorld);
```

`EmplaceWorld` makes a [world](XWorld.md) in the session, named `name`, with a root node and no world objects. The session retains it until `RemoveWorld` or the session's destruction. `ppWorld`, which may be `nullptr`, receives a strong reference to it. `RemoveWorld` takes a world out of the session, which releases its strong reference and cancels a pending activation of it; removing the active world leaves the session with no active world.

| Result        | When                                                         |
|---------------|--------------------------------------------------------------|
| `BadPointer`  | `RemoveWorld`: `pWorld` is `nullptr`                         |
| `NotFound`    | `RemoveWorld`: `pWorld` is not one of the session's worlds   |
| `Unavailable` | `EmplaceWorld`: the engine was created with no graphics backend, and has no graphics device |

On failure, `*ppWorld` is `nullptr` when `ppWorld` is not `nullptr`.

### ActivateWorld, GetActiveWorld

```cpp
Gem::Result ActivateWorld(XWorld *pWorld);
XWorld *GetActiveWorld();
```

`ActivateWorld` makes one of the session's worlds its active world at the session's next update, which [`XEngine::Update`](XEngine.md#update) runs; a later call before then replaces it. The session's update updates its active world, and leaves its other worlds as they are. `GetActiveWorld` returns a weak pointer to the active world, or `nullptr` before the first activation.

| Result       | When                                                    |
|--------------|---------------------------------------------------------|
| `BadPointer` | `pWorld` is `nullptr`                                   |
| `NotFound`   | `pWorld` is not one of the session's worlds                |

### EmplaceUIGraph, RemoveUIGraph

```cpp
Gem::Result EmplaceUIGraph(_Out_opt_ XUIGraph **ppGraph);
Gem::Result RemoveUIGraph(XUIGraph *pGraph);
```

`EmplaceUIGraph` makes one of the session's own [UI graphs](XUIGraph.md), shown independently of every world, such as a console or a tool window's panel. The session's update updates its own UI graphs after its active world, in the order they were emplaced. The session retains each until `RemoveUIGraph` or the session's destruction. `ppGraph`, which may be `nullptr`, receives a strong reference to it. A world's UI graphs are created by [`XWorld::CreateUIGraph`](XWorld.md#createuigraph-removeuigraph).

| Result       | When                                                         |
|--------------|--------------------------------------------------------------|
| `BadPointer` | `RemoveUIGraph`: `pGraph` is `nullptr`                       |
| `NotFound`   | `RemoveUIGraph`: `pGraph` is not one of the session's own UI graphs |
| `Unavailable` | `EmplaceUIGraph`: the engine was created with no graphics backend, and has no graphics device |

On failure, `*ppGraph` is `nullptr` when `ppGraph` is not `nullptr`.
