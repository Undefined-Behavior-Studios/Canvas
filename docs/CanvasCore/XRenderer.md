# XRenderer

Draws frames with a graphics device's render queue. Between `BeginFrame` and `EndFrame`, each view of the frame begins, has scene graphs and UI graphs rendered into it in draw order, and ends; `EndFrame` hands the frame's description to the render queue. [Rendering](../Rendering.md) describes views, frame sequences, and what the renderer does with them.

Inherits [`XObject`](XObject.md). Created by [`CreateEngine`](CanvasCore.md#createengine), one for each engine with a graphics backend, which [`XEngine::GetRenderer`](XEngine.md#getgfxdevice-getrenderer) returns, and draws with the engine's graphics device. A renderer is called from one thread at a time.

```cpp
pRenderer->BeginFrame();
pRenderer->BeginView({ pBackBuffer, {} });   // the whole back buffer
pRenderer->RenderSceneGraph(pCamera);
pRenderer->RenderUIGraph(pHud);
pRenderer->EndView();
pRenderer->EndFrame();
pRenderer->Present(pSwapChain);
```

## Frames

### BeginFrame

```cpp
Gem::Result BeginFrame();
```

Begins a frame.

| Result        | When                                     |
|---------------|------------------------------------------|
| `Unavailable` | A frame has begun and has yet to end     |

### EndFrame

```cpp
Gem::Result EndFrame();
```

Ends the frame and hands its description to the render queue, which records it and submits it to the GPU. The frame's views draw in the order they began. A frame with no views draws nothing. When the render queue fails, the frame still ends, and the glyphs its UI graphs added to their atlas pages are written by the next frame that renders a UI graph.

| Result        | When                                                      |
|---------------|-----------------------------------------------------------|
| `Unavailable` | Called outside a frame, or a view has begun and has yet to end |
| Other         | The render queue's failure                                |

### Present

```cpp
Gem::Result Present(XGfxSwapChain *pSwapChain);
```

Presents the swap chain, showing what the frames drew into its back buffer. Returns the render queue's result.

## Views

### BeginView

```cpp
Gem::Result BeginView(const GfxViewDesc &view);
```

Begins a view of the frame: `view.pTarget`, an unsealed texture created with `GfxTextureFlags::RenderTarget`, and `view.Rect`, the rectangle of it the view draws into. The default rectangle, all zeros, is the whole target. Graphs rendered until `EndView` draw into the view.

| Result        | When                                                                                         |
|---------------|----------------------------------------------------------------------------------------------|
| `Unavailable` | Called outside a frame, or a view has begun and has yet to end                               |
| `BadPointer`  | `view.pTarget` is `nullptr`                                                                  |
| `InvalidArg`  | The target was created without `GfxTextureFlags::RenderTarget` or is sealed, or the rectangle holds no pixels or extends past the target; the frame is unchanged |

### EndView

```cpp
Gem::Result EndView();
```

Ends the view.

| Result        | When                 |
|---------------|----------------------|
| `Unavailable` | Called between views |

## Rendering Graphs

### RenderSceneGraph

```cpp
Gem::Result RenderSceneGraph(XCamera *pCamera);
```

Renders the scene graph of the camera's world into the view, as the camera sees it, with its aspect ratio taken from the view's rectangle. Adds to the view the world's background and the mesh instances and enabled lights the camera's frustum reaches, and the shadows that shadow-casting directional lights carry into the frustum, including those of mesh instances outside it. The scene graph is rendered as it stands. Called on the engine's [update thread](../../src/CanvasCore/README.md#the-update-thread).

The first call for a world builds the bounding volume hierarchies that find what a camera can see, over the renderable elements and lights in its scene graph, so it takes longer than later calls. Later calls keep them current: they rebuild them after nodes have been added to or removed from the scene graph, elements made or removed, or meshes given their first mesh data or left with none, since the previous call, and otherwise update the bounds of the nodes that moved and the elements whose bounds changed, such as a light given a new range.

| Result        | When                                                                       |
|---------------|----------------------------------------------------------------------------|
| `Unavailable` | Called between views, or the camera's node is outside its world's scene graph; the view is unchanged |
| `BadPointer`  | `pCamera` is `nullptr`                                                     |
| `InvalidArg`  | The world belongs to another engine, and so another device; the view is unchanged |

### RenderUIGraph

```cpp
Gem::Result RenderUIGraph(XUIGraph *pGraph);
```

Renders the draw list of the UI graph's last update into the view, over what the view has drawn. The draw list is in the view's pixels, placed by the graph's [bounds](XUIGraph.md#bounds-and-scale). Called on the engine's [update thread](../../src/CanvasCore/README.md#the-update-thread).

| Result        | When                                                              |
|---------------|-------------------------------------------------------------------|
| `Unavailable` | Called between views; the view is unchanged                       |
| `BadPointer`  | `pGraph` is `nullptr`                                             |
| `InvalidArg`  | The graph belongs to another engine, and so another device; the view is unchanged |

## Options

### SetGeometryWireframe, GetGeometryWireframe

```cpp
void SetGeometryWireframe(bool wireframe);
bool GetGeometryWireframe();
```

Whether scene graphs draw their geometry as wireframe, from the next `RenderSceneGraph`. False by default.

### GetDevice

```cpp
XGfxDevice *GetDevice();
```

Returns a weak pointer to the device whose render queue the renderer draws with.
