# XUINode

A node in a UI graph, the screen-space UI drawn over a [world](../../src/CanvasCore/README.md#worlds-and-world-objects) or shown on its own. A node has a position, a [box](#box), an ordered list of children, and the UI elements on it, such as text. A node retains its children and the elements on it, and refers to its parent weakly. A node is in the UI graph that made it for its whole life, until the graph deletes it. [CanvasUI](../CanvasUI.md) describes how UI graphs, nodes, and elements fit together.

Inherits `XObject`. Made in a UI graph by [`EmplaceChildNode`](#emplacechildnode) of a node of that graph; each UI graph makes its own root node. A node is an [event source](XEventSource.md), which `QueryInterface` returns. An event of a type that bubbles reaches its ancestors, as [Routing](../Events.md#routing) describes. A node queued for deletion raises no events, except the `Removed` event its UI graph raises on it (see [Remove](#remove)).

## Positions

Positions are in [UI units](../CanvasUI.md#coordinates-and-units), with the origin at the graph's origin, the top-left corner of its [bounds](XUIGraph.md#getbounds-setbounds), and y increasing downward. A node's global position is its local position plus its parent's global position, or its local position when it has no parent. An element draws at its node's global position plus its own local offset (`XUIElement::GetLocalOffset`).

### GetLocalPosition, SetLocalPosition

```cpp
const Math::FloatVector2 &GetLocalPosition() const;
void SetLocalPosition(const Math::FloatVector2 &position);
```

Get or set this node's position relative to its parent.

### GetGlobalPosition

```cpp
Math::FloatVector2 GetGlobalPosition();
```

Returns this node's position in the graph.

## Box

A node's box is a rectangle at its global position, of its size, which draws before the node's elements and its children: a background color, a border with a width and color per edge, and a radius per corner, anti-aliased. The background fills the whole box, rounded at its corners, and the border draws over it, inside the box. A rounded corner between edges of different widths tapers from one width to the other. Around a rounded corner, the border's color blends from one edge's color to the other's, across the whole arc when the radius is at least the wider edge's width and over less of it as the radius shrinks. A square corner divides between its edges' colors along the line from its outer to its inner corner. An edge with no width gives a corner none of its color. A node whose width or height is 0 or less draws no box.

Lengths are in UI units, colors are [UI colors](XUIElement.md#colors), and each property's default draws nothing: a size of 0, transparent colors, and widths and radii of 0. A negative, infinite, or NaN width or radius counts as 0, and when the radii of the two corners of a side add up to more than the side, every radius is scaled down by the same factor until they fit.

### GetSize, SetSize

```cpp
const Math::FloatVector2 &GetSize() const;
void SetSize(const Math::FloatVector2 &size);
```

Get or set the width and height of this node's box.

### GetBackgroundColor, SetBackgroundColor

```cpp
const UIColor &GetBackgroundColor() const;
void SetBackgroundColor(const UIColor &color);
```

Get or set the color that fills this node's box.

### GetBorderWidths, SetBorderWidths

```cpp
const UIEdges &GetBorderWidths() const;
void SetBorderWidths(const UIEdges &widths);
```

Get or set the width of each edge of this node's border.

### GetBorderColors, SetBorderColors

```cpp
const UIBorderColors &GetBorderColors() const;
void SetBorderColors(const UIBorderColors &colors);
```

Get or set the color of each edge of this node's border.

### SetBorderColor

```cpp
void SetBorderColor(const UIColor &color);
```

Sets the color of every edge of this node's border to `color`.

### GetCornerRadii, SetCornerRadii

```cpp
const UICornerRadii &GetCornerRadii() const;
void SetCornerRadii(const UICornerRadii &radii);
```

Get or set the radius of each corner of this node's box.

### GetOpacity, SetOpacity

```cpp
float GetOpacity() const;
void SetOpacity(float opacity);
```

Get or set this node's opacity, from 0, transparent, to 1, opaque, the default. It multiplies the alpha of everything the node and its subtree draw: a primitive draws at the product of its node's opacity and its ancestors'. A node whose opacity, or an ancestor's, is 0 draws nothing. `SetOpacity` clamps a value below 0, or NaN, to 0, and a value above 1 to 1.

## Visibility, Clipping, and Draw Order

A node draws its box, then its elements in the order they were made, then its children in draw order. [CanvasUI](../CanvasUI.md#nodes) describes how each of these properties affects drawing, layout, and input.

### IsVisible, SetVisible

```cpp
bool IsVisible() const;
void SetVisible(bool visible);
```

Get or set whether this node is visible. A node starts visible. A hidden node, with its subtree, draws nothing, takes no space in layout, and receives no input.

### GetClipsContents, SetClipsContents

```cpp
bool GetClipsContents() const;
void SetClipsContents(bool clipsContents);
```

Get or set whether this node clips its contents. A node starts with clipping off. A node that clips its contents draws its elements and its descendants only inside its padding box: its box inside its border. Its own box draws whole. Clipping nests: a node's contents are clipped to the padding box of every clipping ancestor too.

### IsHitTestable, SetHitTestable

```cpp
bool IsHitTestable() const;
void SetHitTestable(bool hitTestable);
```

Get or set whether hit testing considers this node. A node starts hit-testable. A node that is not hit-testable is skipped by hit testing, and its children are still tested, so a decorative label over a button lets the button receive the click.

### GetLayer, SetLayer

```cpp
int32_t GetLayer() const;
void SetLayer(int32_t layer);
```

Get or set this node's layer, a signed integer that orders it among its siblings for drawing, 0 by default. Siblings draw in increasing layer, and in child order within a layer, so a later sibling draws over an earlier one. A layer changes only draw order: the order `GetFirstChild` and `GetNextSibling` give is unchanged.

## Children

### EmplaceChildNode

```cpp
Gem::Result EmplaceChildNode(const char *name, XUINode **ppNode);
```

Makes a node in this node's UI graph, at position (0, 0), with no children and no elements, as this node's last child, which retains it. The node's name is `name`. When `ppNode` is not `nullptr`, `*ppNode` receives a strong reference to the node.

| Result        | When                                                               |
|---------------|--------------------------------------------------------------------|
| `OutOfMemory` | The node cannot be made; `*ppNode`, when given, is `nullptr`       |

### Move

```cpp
Gem::Result Move(XUINode *pNewParent, XUINode *pBefore = nullptr);
```

Moves this node, with its subtree, in one step, and transfers its [retention](../../src/CanvasCore/README.md#live-objects) from its parent to its new parent; other strong references to it stay as they are. It becomes a child of `pNewParent`, just before `pBefore`, which is one of `pNewParent`'s children, or last when `pBefore` is `nullptr`; it may move among its own siblings. A node placed before itself stays where it is. A node keeps its local position when it moves.

A node moves only under a node of its own UI graph, and never into its own subtree. A UI graph's root node has no parent and does not move. A queued node stays queued: a node that leaves a queued node's subtree is queued itself, and a node moved into a queued node's subtree is deleted with it.

| Result        | When                                                                                                                       |
|---------------|----------------------------------------------------------------------------------------------------------------------------|
| `InvalidArg`  | `pNewParent` is `nullptr`; this node is its UI graph's root node; the new parent was created by another engine, is in another UI graph, or is in this node's subtree; or `pBefore` was created by another engine, or is not a child of `pNewParent`. The node is unchanged |
| `OutOfMemory` | The new parent's child list cannot grow, or the node cannot be queued; the node is not moved                                |

### Remove

```cpp
Gem::Result Remove();
```

Puts this node, with its subtree, in its UI graph's [deletion queue](../CanvasUI.md#removal). The node stays in its place, is not drawn, and raises no events, and every reference to it and its subtree stays valid until the graph deletes it. Removing a queued node, or a node in a queued node's subtree, changes nothing, and nothing takes a node out of the queue.

At the start of its next [`Update`](XUIGraph.md#update), the UI graph raises `Removed` on each queued node that is the top of what is deleted, in the order they were queued. The event bubbles, so a handler on any ancestor, such as the root node, hears every removal below it. Then the graph deletes the queued nodes, which releases their subtrees. What a handler queues is deleted by the same update. Using a node after its deletion is undefined; a debug build logs a warning for each node that a strong reference still retains when it is deleted. Canvas declares the event as a struct for [`AddHandler`](CanvasCore.md#addhandler):

| Event type | Struct | Bubbles | Arguments | Raised when |
|---|---|---|---|---|
| `Removed` | `RemovedEvent` | Yes | | The node, queued by `Remove`, is about to be deleted |

| Result        | When                                         |
|---------------|----------------------------------------------|
| `InvalidArg`  | This node is its UI graph's root node        |
| `OutOfMemory` | The node cannot be queued; it is unchanged   |

### GetParent

```cpp
XUINode *GetParent();
```

Returns a weak pointer to this node's parent, or `nullptr` when it has none.

### GetFirstChild, GetNextSibling

```cpp
XUINode *GetFirstChild();
XUINode *GetNextSibling();
```

`GetFirstChild` returns a weak pointer to this node's first child. `GetNextSibling` returns a weak pointer to the child after this node in its parent's children. Each returns `nullptr` when there is no such node.

## Elements

An element is on the node that made it, which its `XUIElement::GetAttachedNode` returns, until `RemoveUIElement` takes it off. When a node is deleted, the elements on it that another strong reference retains are on no node.

### EmplaceUITextElement

```cpp
Gem::Result EmplaceUITextElement(const char *name, XUITextElement **ppElement);
```

Makes a [text element](XUITextElement.md) on this node, with no text and no font, after the elements already on it, which this node retains until [`RemoveUIElement`](#removeuielement). The element's name is `name`. When `ppElement` is not `nullptr`, it receives a strong reference to the element.

| Result        | When                                                                   |
|---------------|------------------------------------------------------------------------|
| `OutOfMemory` | The element cannot be made; `*ppElement`, when given, is `nullptr`     |

### RemoveUIElement

```cpp
Gem::Result RemoveUIElement(XUIElement *pElement);
```

Takes `pElement` off this node and releases this node's reference to it, which destroys it unless another strong reference retains it. The element then has no attached node.

| Result       | When                                                     |
|--------------|----------------------------------------------------------|
| `InvalidArg` | `pElement` is `nullptr` or is not on this node            |

### GetElementCount, GetElement

```cpp
uint32_t GetElementCount();
XUIElement *GetElement(uint32_t index);
```

`GetElementCount` returns the number of elements on this node. `GetElement` returns a weak pointer to the element at `index`, in the order they were made, where `index` is less than `GetElementCount()`.
