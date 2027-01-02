# Rendering

Rendering is how Canvas draws scene graphs and UI graphs into textures. Everything is drawn into a **view**, a rectangle of a texture. A frame is a sequence of views, and each view shows the graphs rendered into it, in order: a scene graph as one of its cameras sees it, UI graphs over it, or both. Each view's pixels feed forward, through the views that sample them, until they reach a window's back buffer, which is presented. Apps render through `XRenderer`, in `src/Inc/CanvasCore.h`; the graphics backend's render queue and the data it receives are in `src/Inc/CanvasGfx.h`.

Rendering is split by responsibility:

| Part | Responsibility |
|---|---|
| **World** | Content: its scene graph, which holds its world objects and its background, and its UI graphs, kept up to date by `XWorld::Update` |
| **Frame sequence** | Composition: the views of a frame, in order, and the graphs rendered into each. Written by an app, or by a game session from its content. |
| **Renderer** | What to draw: CanvasCore's `XRenderer` checks the frame sequence, culls each scene graph for its camera, and turns the graphs into plain data describing the frame |
| **Culler** | Visibility: for each world, the bounds of the renderable elements and lights of its scene graph, and the ones a camera or light can reach. Internal to CanvasCore. |
| **Render queue** | How to draw: the graphics backend's `XGfxRenderQueue` records a frame from its description, with the backend's passes, resources, and barriers, and presents swap chains |

## Concepts

| Concept | Type | What it is |
|---|---|---|
| **View** | `GfxViewDesc` | A target texture and a rectangle of it, which the graphs rendered after it draw into |
| **Target** | `XGfxTexture` | The texture a view draws into: a swap chain's back buffer or a texture created as a render target |
| **Sealed texture** | `XGfxTexture` | A texture whose contents are final, made so with `XGfxTexture::Seal` |
| **Frame** | `XRenderer` | The work from `BeginFrame` to `EndFrame`: its views, drawn in order |
| **Frame description** | `GfxFrameDesc` | Plain data describing a frame: its views, in order, and what each draws |
| **Render item** | `GfxMeshItem`, `GfxLightItem` | Plain data describing one draw of a mesh, or one light, in a view |
| **Draw list** | `GfxUIDrawList` | The primitives a UI graph draws, in order (see [CanvasUI](CanvasUI.md#rendering)) |

"View" names a target and a rectangle. A camera's **view matrix** and **view space** name the camera's own coordinate frame.

## Views

A view is data: a target and a rectangle of it, in the target's pixels. An empty rectangle is the whole target. A rectangle lies within its target.

Two kinds of graph render into a view, each mapped onto the view's pixels by one thing:

| Graph | Mapped onto the view by | Rendered with |
|---|---|---|
| A world's scene graph | A camera in the scene graph: its position, direction, and lens, with its aspect ratio taken from the view's rectangle | `XRenderer::RenderSceneGraph` |
| A UI graph | Its bounds, a rectangle in the view's pixels | `XRenderer::RenderUIGraph` |

A scene graph draws every pixel of the view's rectangle. A UI graph blends over what is beneath it. Graphs draw in the order they are rendered, and everything a view draws stays within its rectangle. A view with UI graphs alone draws them over what its target already holds.

A camera belongs to one world, so the camera a frame sequence renders with chooses the world: views in one frame can show different worlds, or one world through different cameras. A UI graph renders the same way whether a world holds it or the engine does.

Examples of frame sequences:

- **A game.** One view of the whole back buffer: the player's camera, then the world's HUD.
- **Split screen.** Two views of one back buffer, each a rectangle of it: each player's camera in the same world, then that player's HUD.
- **An editor.** A view of the whole window with the editor's UI, then a view of a 3D panel's rectangle with a camera in the edited world.
- **A material preview.** A view of a panel's rectangle with a camera in a small world of its own, holding a material ball and studio lights.
- **A minimap.** A view of a texture with an overhead camera, before the view that shows the texture.
- **A console.** A view of the whole back buffer with the console's UI graph, after the frame's other views, so it draws over every world.

## Textures

A texture of a format ending `_SRGB`, such as `R8G8B8A8_UNorm_SRGB`, holds sRGB-encoded color, and sampling it gives linear values. A texture of the same format without `_SRGB` holds the same bytes as linear values. Materials light every role's texture as linear values, so an image of sRGB-encoded color, such as an authored albedo or emissive image, is a texture of an `_SRGB` format, and an image of data, such as a normal or roughness map, is not.

Three things write a texture's contents:

- `XGfxDevice::UploadTextureRegion`, which copies CPU data into a region of one subresource of a texture that no frame has used.
- A view that targets it.
- A UI draw list's texture writes.

`XGfxTexture::Seal` makes a texture's contents final for the rest of its life. The texture keeps the contents that the writes before the call gave it, and it refuses later writes. Sealing a sealed texture changes nothing. `XGfxTexture::IsSealed` reports whether a texture is sealed.

Sealed and unsealed textures are sampled the same way. A backend may treat a sealed texture's contents as constant, for example by binding it in a way that lets the GPU preload it, so a texture whose contents are final is sealed.

A texture's contents can arrive in pieces before it is sealed:

- **Loaded content.** A cube map uploaded one face at a time, then sealed.
- **GPU-generated content.** A texture created as a render target, drawn into by a view, such as an impostor or a baked map, then sealed.

## Mesh Data

`XGfxDevice::CreateMeshData` creates mesh data from a `MeshDataDesc`, whose groups each hold vertex streams, optional indices, and a default material:

```cpp
struct MeshDataGroupDesc
{
    uint32_t                        VertexCount  = 0;
    const Math::FloatVector4       *pPositions   = nullptr;
    const Math::FloatVector4       *pNormals     = nullptr;
    const Math::FloatVector2       *pUV0         = nullptr;
    const Math::FloatVector4       *pTangents    = nullptr;
    XGfxMaterial                   *pMaterial    = nullptr;
    const Math::UIntVector4        *pBoneIndices = nullptr;
    const Math::FloatVector4       *pBoneWeights = nullptr;
    const uint32_t                 *pIndices     = nullptr;
    uint32_t                        IndexCount   = 0;
};
```

`MeshDataGroupDesc::PositionsAndNormals(vertexCount, pPositions, pNormals)` makes a group of positions and normals only, and `MeshDataDesc::OneGroup(group)` a desc of one group, which points at `group`.

A group's primitives are formed from its indices, or from its vertices in order when `IndexCount` is 0. Each index names a vertex of the group, and the mesh's `Topology` forms a primitive from each run of indices or vertices: three for a `TriangleList` triangle, four for a `PatchList4CP` patch. Primitives that share an index share its vertex, which the GPU can fetch and shade once for all of them. Indexed groups whose indices keep triangles that share vertices close together, and whose vertices are in the order the indices first use them, draw fastest.

| Result        | When                                                                                  |
|---------------|---------------------------------------------------------------------------------------|
| `BadPointer`  | `IndexCount` is not 0 and `pIndices` is `nullptr`                                     |
| `InvalidArg`  | A group's index count, or its vertex count when it has no indices, is not a multiple of the topology's vertices per primitive |
| `OutOfRange`  | An index is `VertexCount` or more                                                     |

A group's `pMaterial` is its **default material**. A [mesh instance](CanvasCore/XMeshInstance.md#materials) draws each group with a material of its own, or else the group's default, and a `GfxMeshItem`'s `pMaterial` is the material the render queue draws its group with, or `nullptr` for the group's default.

## Coordinates

A view's rectangle is in pixels of its target, with the origin at the target's top-left corner and y increasing downward. Graphs draw in the view's own pixels, with the origin at the rectangle's top-left corner:

- **Scene graph.** The camera's projection maps onto the rectangle.
- **UI graph.** A UI graph's **bounds** are a rectangle in the pixels of the view it is rendered into, set with `XUIGraph::SetBounds`. Its root node fills its bounds, and its draw list is in the view's pixels. Bounds may differ from the view's rectangle: what lies outside the view's rectangle is clipped. Whatever sets a view's rectangle sets the bounds of the UI graphs rendered into it, such as a HUD's bounds when its window resizes.

A view's rectangle has whole-pixel edges, so the edges of UI boxes, which layout rounds to whole pixels, fall on pixels of the target.

## Frame Sequence

A frame sequence renders a frame through a renderer. It begins each view, renders the graphs drawn into it, and ends it:

```cpp
pRenderer->BeginFrame();

pRenderer->BeginView({ pBackBuffer, {} });            // the whole back buffer
pRenderer->RenderSceneGraph(pPlayerCamera);
pRenderer->RenderUIGraph(pHud);
pRenderer->EndView();

pRenderer->BeginView({ pBackBuffer, previewRect });   // a material preview
pRenderer->RenderSceneGraph(pPreviewCamera);          // in the preview's own world
pRenderer->EndView();

pRenderer->EndFrame();
pRenderer->Present(pSwapChain);                       // each swap chain drawn into
```

Graphs are updated before they are rendered, by `XWorld::Update` for a world's scene graph and UI graphs and by `XUIGraph::Update` for a game session's own UI graph, both inside `XEngine::Update`, and are rendered as they stand.

The frame's views draw in the order they began. A view that samples a texture sees what the views before it in the frame drew into that texture, so a minimap's view comes before the view that shows the minimap, in the same frame. After the frame, each texture it drew into is ready to sample. `Present` presents a swap chain, showing what the frame drew into its back buffer.

The same frame sequence describes a frame whether an app makes its calls or a game session makes them from its content (see CanvasCore's [Future Directions](../src/CanvasCore/README.md#future-directions)).

## Renderer

An engine has one renderer, which `CreateEngine` creates with the engine's graphics device, and which draws frames with that device's render queue (see CanvasCore's [Graphics Device and Renderer](../src/CanvasCore/README.md#graphics-device-and-renderer)):

```cpp
XRenderer *XEngine::GetRenderer();
```

Between `BeginFrame` and `EndFrame`, the renderer builds the frame's description:

- `BeginView` starts a view.
- `RenderSceneGraph(pCamera)` queries the culler of the camera's world with the camera's frustum, using the aspect ratio of the current view's rectangle, and adds to the view the world's background, the camera, and render items for the mesh instances and lights the frustum reaches. For each directional light that casts shadows, it queries the culler for the mesh instances whose shadows the light carries into the frustum; a caster the frustum misses gets render items that only cast shadows. The view's shadow bounds hold the view's mesh items and the casters.
- `RenderUIGraph(pUIGraph)` adds to the view the draw list the graph's last update produced.
- `SetGeometryWireframe` makes the scene graphs it renders draw their geometry as wireframe.
- `EndView` ends the view.

`EndFrame` hands the frame's description to the render queue, which records it and submits it to the GPU.

## Culler

Each world has a culler. It keeps the world-space bounds of the renderable elements of the world's scene graph, and of the volume each light reaches, in dynamic bounding volume trees: an element or light enters its tree when it is added to the scene graph and leaves when it is removed, and each holds bounds enlarged slightly beyond its own, so small moves leave the tree as it is. Lights that reach everywhere, such as directional and ambient lights, reach every query.

The scene graph reports its changes to the culler as they happen, as nodes move, world objects and scene elements are added and removed, and meshes and lights change. The culler applies them when it is next queried, so each query sees the scene graph as it stands, including changes made after `XWorld::Update`, such as a camera that follows its target.

A culler answers queries by shape. It keeps its bounds between queries, and hands each query's caller the renderable elements and lights that the shape intersects:

- **A camera's frustum**: the mesh instances and lights a view of the camera draws.
- **A camera's frustum and a directional light's direction**: the mesh instances whose shadows can fall in the frustum, those whose bounds, swept along the light's direction as far as the world's mesh instances reach, intersect it.

## Render Queue

Each graphics device has one render queue, which it creates with itself and holds; swap chains are created by the device and presented through its render queue. The render queue draws a frame from the frame's description, plain data described by CanvasGfx types:

| Data | Describes |
|---|---|
| `GfxFrameDesc` | A frame: its views, in the order they draw, and the world descriptions and draw lists they draw |
| `GfxFrameView` | One view of a frame: its view, and its contents in the order they draw |
| `GfxViewContent` | One of a view's contents: a world description or a draw list, by its index in the frame |
| `GfxViewDesc` | A view: its target and rectangle |
| `GfxRect` | A rectangle of a target, in pixels; an empty rectangle is the whole target |
| `GfxWorldDesc` | A scene graph drawn into a view: the camera's view and projection matrices (a reverse-Z perspective projection with finite clip distances) and lens, the world's background, options such as wireframe geometry, its mesh and light items, the shadow casters of each light, and the view's shadow bounds |
| `GfxMeshItem` | One draw of a mesh: its mesh data, material group, the material it draws the group with, world matrix, bounds, per-instance data such as a skinning palette, and whether it draws in the view or only casts shadows |
| `GfxLightItem` | One light: its kind, color, intensity, position or direction, range, and shadow settings |
| `GfxUIDrawList` | A UI graph's primitives, in the view's pixels |

Each view of a frame description holds its target and rectangle, then what it draws, in order: world descriptions and draw lists. A world description or draw list can be drawn by more than one view.

```cpp
Gem::Result XGfxRenderQueue::ExecuteFrame(const GfxFrameDesc &frame);
Gem::Result XGfxRenderQueue::Present(XGfxSwapChain *pSwapChain);
```

`ExecuteFrame` records the frame and submits it to the GPU. The frame description is valid for the call: the queue copies what it keeps, and holds the device resources it refers to, such as mesh data, materials, and textures, until the GPU has finished with them.

Drawing a view is the same for every view, whatever is drawn into it: the target becomes a render target, and the viewport and scissor are set to the rectangle. Then each of the view's world descriptions and draw lists draws in order: a world's passes write the rectangle, and each draw list blends over it. A world's items belong to its view: their lights light that view, and their shadows fall in it. How a backend draws a world, with which passes and intermediate textures, is described by the backend: [CanvasGfx12](../src/CanvasGfx12/README.md#render-queue).

## Errors

| Call | Result | When |
|---|---|---|
| `XRenderer::BeginFrame` | `Unavailable` | A frame has begun and has yet to end |
| `XRenderer::BeginView` | `BadPointer` | The target is `nullptr` |
| `XRenderer::BeginView` | `InvalidArg` | The target was created without `GfxTextureFlags::RenderTarget` or is sealed, or the rectangle holds no pixels or extends past the target; the frame is unchanged |
| `XRenderer::BeginView` | `Unavailable` | Called outside a frame, or a view has begun and has yet to end |
| `XRenderer::EndView`, `RenderSceneGraph`, `RenderUIGraph` | `Unavailable` | Called between views |
| `XRenderer::RenderSceneGraph`, `RenderUIGraph` | `BadPointer` | The camera or UI graph is `nullptr` |
| `XRenderer::RenderSceneGraph` | `Unavailable` | The camera is off its world object, after `XWorldObject::RemoveSceneElement`; the view is unchanged |
| `XRenderer::RenderSceneGraph`, `RenderUIGraph` | `InvalidArg` | The camera's world or the UI graph belongs to another engine, and so another device; the view is unchanged |
| `XRenderer::EndFrame` | `Unavailable` | Called outside a frame, or a view has begun and has yet to end |
| `XRenderer::EndFrame`, `XRenderer::Present` | Other | The render queue's failure |

## Threads

Rendering follows CanvasCore's [thread rules](../src/CanvasCore/README.md#threads). An engine's renderer is called on the engine's [update thread](../src/CanvasCore/README.md#the-update-thread), so rendering never overlaps the updates of what it renders. The render queue is called by its renderer.

## Where Each Part Is Specified

| Part | Spec |
|---|---|
| Worlds, world objects, cameras, and the scene graph | [CanvasCore](../src/CanvasCore/README.md) |
| UI graphs, their layout, and their draw lists | [CanvasUI](CanvasUI.md) |
| Views, textures, frame sequences, the renderer, the culler, and the frame description | This spec |
| How the D3D12 backend draws a frame | [CanvasGfx12](../src/CanvasGfx12/README.md) |

## Future Directions

Directions the current design leaves room for. None are committed plans:

- **Techniques in CanvasCore.** The renderer owns the passes, such as shadows, the G-buffer, light binning, and the composite, over a thin interface for each graphics API that creates resources and pipelines, places barriers, and records commands. Each new graphics backend then implements that thin interface, and every backend shares one set of techniques.
- **View masks.** Content of one scene graph shown in some views and hidden in others, such as a player's own first-person arms, or editor gizmos drawn in an editor's view of a world and hidden in the game's. Renderable elements and lights carry a mask, `RenderSceneGraph` takes the view's mask, and the culler skips what lies outside it.
- **Culling in the backend.** A graphics backend can keep render items between frames and cull each view itself, on the GPU or on a render thread, in place of the culler. The frame sequence is unchanged.
- **Ordering by dependency.** A frame sequence can order its views by what they sample, in place of listing them in order.
- **Per-view effects.** Post-processing, and effects that keep history between frames, such as temporal anti-aliasing and exposure adaptation, belong to a view, which then needs an identity that lasts between frames, held by the renderer.
- **3D panels.** A UI element can place a view in its node's box, setting the view's rectangle and the bounds of the UI around it from the box.

## API Reference

The [API reference](CanvasCore/CanvasCore.md) describes each public interface and function: what each method does and the results it returns.

## Source Layout

| Path | Description |
|---|---|
| `docs/Rendering.md` | This spec |
| `src/Inc/CanvasCore.h` | The renderer, cameras, and UI graphs |
| `src/Inc/CanvasGfx.h` | The render queue and the frame description |
| `src/CanvasCore/Renderer.*` | The renderer, part of CanvasCore |
| `src/CanvasCore/WorldCuller.*` | The culler, part of CanvasCore |
