# XUIGraph

A tree of [UI nodes](XUINode.md) and the [UI elements](XUIElement.md) bound to them, drawn in screen space over a [world](XWorld.md), such as a HUD or a menu, or on its own, such as a console. The graph holds its root node, and each node holds its children. [CanvasUI](../CanvasUI.md) describes how UI graphs, nodes, and elements fit together.

Inherits [`XObject`](XObject.md). A world's UI graphs are created by [`XWorld::CreateUIGraph`](XWorld.md#createuigraph-removeuigraph), which the world updates and draws; a UI graph shown on its own is created by [`XEngine::CreateUIGraph`](XEngine.md#createuigraph), which the app updates and draws.

## Nodes

### GetRootNode

```cpp
XUINode *GetRootNode();
```

Returns a weak pointer to the graph's root node, named `UIRoot`, at position (0, 0).

### CreateNode

```cpp
Gem::Result CreateNode(XUINode *pParent, XUINode **ppNode);
```

Creates a node named `UINode` at position (0, 0), and makes it the last child of `pParent`, or of the root node when `pParent` is `nullptr`. `*ppNode` receives the node.

| Result        | When                                |
|---------------|-------------------------------------|
| `BadPointer`  | `ppNode` is `nullptr`               |
| `OutOfMemory` | The node cannot be created or added |

### RemoveElement

```cpp
Gem::Result RemoveElement(XUIElement *pElement);
```

Unbinds `pElement` from its node, as [`XUIElement::Detach`](XUIElement.md#detach) does.

| Result       | When                     |
|--------------|--------------------------|
| `BadPointer` | `pElement` is `nullptr`  |

## Bounds, Surface, and Scale

### GetBounds, SetBounds

```cpp
UIPixelRect GetBounds();
Gem::Result SetBounds(const UIPixelRect &bounds);
```

The graph's bounds: a rectangle in whole pixels of the view the graph is rendered into (see [Rendering](../Rendering.md#coordinates)), empty by default. From the next [`Update`](#update), the root node fills the bounds, and the draw list is in the view's pixels with the graph's origin at the bounds' top-left corner. The bounds may extend past the view's rectangle, which clips what lies outside it. Whatever sets a view's rectangle sets the bounds of the UI graphs rendered into it, such as a HUD's bounds when its window resizes.

| Result       | When                                                                                   |
|--------------|----------------------------------------------------------------------------------------|
| `InvalidArg` | `bounds.Right` is less than `bounds.Left`, or `bounds.Bottom` less than `bounds.Top`; the graph keeps its bounds |

### GetSurface, SetSurface

```cpp
XGfxSurface *GetSurface();
void SetSurface(XGfxSurface *pSurface);
```

The surface the graph draws into, such as a swap chain's surface, or `nullptr`, the default, when the graph draws nowhere. `GetSurface` returns a weak pointer; the graph holds a strong pointer to the surface it is given. Each [`Update`](#update) of a graph with empty bounds sizes the root node to fill the surface. The graphics backend determines which surfaces its render queue draws into: [CanvasGfx12](../../src/CanvasGfx12/README.md#ui-drawing) draws only into the back buffer of the frame's swap chain.

Setting a different surface discards the draw list of the last update, so the graph submits nothing until its next `Update`.

### GetScale, SetScale

```cpp
float GetScale();
Gem::Result SetScale(float scale);
```

The pixels of the graph's surface in one UI unit, 1 by default. Every UI length, such as a node's position and size, a box's border widths and corner radii, and a text element's size, is in UI units. The scale applies from the next [`Update`](#update).

| Result       | When                                                                   |
|--------------|------------------------------------------------------------------------|
| `InvalidArg` | `scale` is not finite and greater than 0; the graph keeps its scale    |

## Frame

### Update

```cpp
Gem::Result Update();
```

Builds the graph's **draw list**, the primitives that draw its visible elements, and releases each node's expired [handlers](../Events.md#handlers). The draw list holds each node's elements in binding order, a node's before its children's, and the children in order, so a later sibling and its subtree draw over an earlier sibling and its subtree. `Update` first sizes the root node to fill the graph's [bounds](#getbounds-setbounds), or the surface of a graph with empty bounds: their width and height divided by the [scale](#getscale-setscale). The draw list is in pixels of the view, with the graph's origin at the top-left corner of bounds that hold pixels: each UI length is multiplied by the scale, and a node's box edges are rounded to the nearest whole pixel, so its border widths are whole pixels. An element draws at its node's rounded global position plus its local offset times the scale, as each stands when `Update` is called. A [text element](XUITextElement.md#layout-and-drawing) is laid out against the graph's glyph atlas, and the glyphs it adds are written to the atlas by the next draw list submitted.

Stops at the first element that cannot be laid out, and returns its result; the graph keeps the draw list of its last successful update.

| Result        | When |
|---------------|------|
| `WrongThread` | `Update` is called from a thread other than the UI graph's [callback thread](../../src/CanvasCore/README.md#callback-threads): the world's callback thread for a world's UI graph, and otherwise the thread that created it; it changes nothing |
| `OutOfMemory` | The draw list cannot be built |
| Other         | A [text element's layout](XUITextElement.md#layout-and-drawing) fails, or the graph's glyph atlas cannot be created on its graphics device |

### SubmitRenderables

```cpp
Gem::Result SubmitRenderables(XGfxRenderQueue *pRenderQueue);
```

Submits the draw list of the graph's last successful [`Update`](#update) to `pRenderQueue`, which draws it over what the queue has drawn before, with the glyphs added to the graph's glyph atlas since a draw list was last submitted. The draw list draws into the surface the graph had at that update. A graph that has not been updated since it was created or given a different surface, or that has no surface, submits nothing. A graph's draw lists go to one render queue: a draw list submitted to another queue carries none of the glyphs a submission to the first queue has written.

| Result        | When                                    |
|---------------|-----------------------------------------|
| `BadPointer`  | `pRenderQueue` is `nullptr`             |
| `OutOfMemory` | The graph or the render queue cannot store the draw list |

### GetDevice

```cpp
XGfxDevice *GetDevice();
```

Returns a weak pointer to the graphics device the graph renders with.
