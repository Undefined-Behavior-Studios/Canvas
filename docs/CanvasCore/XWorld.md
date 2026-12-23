# XWorld

A world: its [scene graph](XSceneGraph.md), which holds its [world objects](../../src/CanvasCore/README.md#worlds-and-world-objects) and its background, and the UI graphs of its screen-space UI. The world creates its scene graph with itself and holds it, and its UI graphs, for its whole life or until they are removed.

Inherits `XObject`. Made in a game session by [`XGameSession::EmplaceWorld`](XGameSession.md#emplaceworld-removeworld), and renders with its engine's graphics device.

## Device

### GetDevice

```cpp
XGfxDevice *GetDevice();
```

Returns a weak pointer to the graphics device the world was created with, its engine's graphics device.

## Scene Graph

### GetSceneGraph

```cpp
XSceneGraph *GetSceneGraph();
```

Returns a weak pointer to the world's [scene graph](XSceneGraph.md), which the world creates with itself and holds for its whole life; never `nullptr`.

## UI Graphs

### EmplaceUIGraph, RemoveUIGraph

```cpp
Gem::Result EmplaceUIGraph(XUIGraph **ppGraph);
Gem::Result RemoveUIGraph(XUIGraph *pGraph);
```

`EmplaceUIGraph` makes a UI graph for the world's screen-space UI, such as its HUD and menus, which the world retains until `RemoveUIGraph` or the world's destruction. `ppGraph`, which may be `nullptr`, receives a strong reference to it. The world updates its UI graphs after its scene graph, in the order they were emplaced; [`XRenderer::RenderUIGraph`](XRenderer.md#renderuigraph) renders each into a view. A UI graph shown independently of every world is made with [`XGameSession::EmplaceUIGraph`](XGameSession.md#emplaceuigraph-removeuigraph).

| Result        | When                                                     |
|---------------|----------------------------------------------------------|
| `OutOfMemory` | `EmplaceUIGraph`: the UI graph cannot be made; `*ppGraph`, when given, is `nullptr` |
| `NotFound`    | `RemoveUIGraph`: `pGraph` is not one of this world's UI graphs |

## Frame

### Update

```cpp
Gem::Result Update(float dtime);
```

Advances the world by `dtime` seconds:

1. Deletes the world objects in its scene graph's deletion queue, at the deletion point that [`XSceneGraph::RemoveWorldObject`](XSceneGraph.md#removeworldobject) describes, which raises the scene graph's [events](XSceneGraph.md#events), then the nodes in its UI graphs' deletion queues, as [`XUINode::Remove`](XUINode.md#remove) describes.
2. Updates each active world object of its scene graph that is not queued, wherever it is in the graph, by updating each of its nodes: the node's [animation controller](XAnimationController.md), if it holds one, then the elements on the node, such as its skeleton instances, which move their sockets.
3. Updates the world's UI graphs.

`Update` also releases the expired handlers of the scene graph and of each world object and UI node it updates, as [Handlers](../Events.md#handlers) describes.

Returns the first failure, and updates nothing after it.

| Result        | When                                    |
|---------------|-----------------------------------------|
| `Unavailable` | `Update` is called from inside `Update`, such as from a handler of the scene graph's events |
| `WrongThread` | `Update` is called from a thread other than the engine's [update thread](../../src/CanvasCore/README.md#the-update-thread); it changes nothing |
