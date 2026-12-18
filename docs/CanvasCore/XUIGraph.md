# XUIGraph

A tree of [UI nodes](XUINode.md) and the [UI elements](XUIElement.md) bound to them, drawn in screen space over a [world](XWorld.md), such as a HUD or a menu, or on its own, such as a console. The graph holds its root node, and each node holds its children. [CanvasUI](../CanvasUI.md) describes how UI graphs, nodes, and elements fit together.

Inherits [`XObject`](XObject.md). A world's UI graphs are created by [`XWorld::CreateUIGraph`](XWorld.md#createuigraph-removeuigraph), which the world updates; a UI graph shown on its own is made by [`XGameSession::EmplaceUIGraph`](XGameSession.md#emplaceuigraph-removeuigraph), which the game session updates. Either is drawn into a view with [`XRenderer::RenderUIGraph`](XRenderer.md#renderuigraph).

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

## Bounds and Scale

### GetBounds, SetBounds

```cpp
UIPixelRect GetBounds();
Gem::Result SetBounds(const UIPixelRect &bounds);
```

The graph's bounds: a rectangle in whole pixels of the view the graph is rendered into (see [Rendering](../Rendering.md#coordinates)), empty by default. From the next [`Update`](#update), the root node fills the bounds, and the draw list is in the view's pixels with the graph's origin at the bounds' top-left corner. The bounds may extend past the view's rectangle, which clips what lies outside it. Whatever sets a view's rectangle sets the bounds of the UI graphs rendered into it, such as a HUD's bounds when its window resizes.

| Result       | When                                                                                   |
|--------------|----------------------------------------------------------------------------------------|
| `InvalidArg` | `bounds.Right` is less than `bounds.Left`, or `bounds.Bottom` less than `bounds.Top`; the graph keeps its bounds |

### GetScale, SetScale

```cpp
float GetScale();
Gem::Result SetScale(float scale);
```

The pixels of the view in one UI unit, 1 by default. Every UI length, such as a node's position and size, a box's border widths and corner radii, and a text element's size, is in UI units. The scale applies from the next [`Update`](#update).

| Result       | When                                                                   |
|--------------|------------------------------------------------------------------------|
| `InvalidArg` | `scale` is not finite and greater than 0; the graph keeps its scale    |

## Frame

### Update

```cpp
Gem::Result Update();
```

Builds the graph's **draw list**, the primitives that draw its visible elements, and releases each node's expired [handlers](../Events.md#handlers). The draw list holds each node's elements in binding order, a node's before its children's, and the children in order, so a later sibling and its subtree draw over an earlier sibling and its subtree. `Update` first sizes the root node to fill the graph's [bounds](#getbounds-setbounds): their width and height divided by the [scale](#getscale-setscale). The draw list is in pixels of the view, with the graph's origin at the bounds' top-left corner: each UI length is multiplied by the scale, and a node's box edges are rounded to the nearest whole pixel, so its border widths are whole pixels. An element draws at its node's rounded global position plus its local offset times the scale, as each stands when `Update` is called. A [text element](XUITextElement.md#layout-and-drawing) is laid out against the graph's glyph atlas, and the glyphs it adds are written to the atlas by the next frame that renders the graph.

Stops at the first element that cannot be laid out, and returns its result; the graph keeps the draw list of its last successful update.

| Result        | When |
|---------------|------|
| `WrongThread` | `Update` is called from a thread other than the UI graph's [callback thread](../../src/CanvasCore/README.md#callback-threads): the world's callback thread for a world's UI graph, and otherwise the thread that created it; it changes nothing |
| `OutOfMemory` | The draw list cannot be built |
| Other         | A [text element's layout](XUITextElement.md#layout-and-drawing) fails, or the graph's glyph atlas cannot be created on its graphics device |

### GetDevice

```cpp
XGfxDevice *GetDevice();
```

Returns a weak pointer to the graphics device the graph renders with.
