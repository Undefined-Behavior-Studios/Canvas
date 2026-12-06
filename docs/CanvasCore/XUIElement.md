# XUIElement

Something a [UI graph node](XUIGraphNode.md) draws, such as text or a rectangle. An element draws at its node's global position plus its own local offset, in pixels of the render target. A node holds the elements bound to it, and an element refers to its node weakly. [CanvasUI](../../src/CanvasUI/README.md) describes how UI graphs, nodes, and elements fit together.

Inherits [`XObject`](XObject.md). The UI elements are [`XUITextElement`](XUITextElement.md) and [`XUIRectElement`](XUIRectElement.md), which the graphics device creates with `XGfxDevice::CreateTextElement` and `CreateRectElement`. [`XUIGraphNode::BindElement`](XUIGraphNode.md#bindelement) binds an element to a node.

## Type and Visibility

### GetType

```cpp
enum class UIElementType : uint32_t
{
    Root = 0,
    Text,
    Rect,
};

UIElementType GetType() const;
```

Returns `Text` for a text element and `Rect` for a rectangle element.

### IsVisible, SetVisible

```cpp
bool IsVisible() const;
void SetVisible(bool visible);
```

Get and set whether the element is visible. An element starts visible. A hidden element is neither updated nor drawn.

### HasContent

```cpp
bool HasContent() const;
```

Returns whether the element has something to draw: a text element whose glyphs `Update` has laid out, or a rectangle whose width and height are both greater than 0.

## Node

### GetAttachedNode

```cpp
XUIGraphNode *GetAttachedNode();
```

Returns a weak pointer to the node the element is bound to, or `nullptr` when it is bound to none.

### Detach

```cpp
Gem::Result Detach();
```

Unbinds the element from its node, as [`XUIGraphNode::UnbindElement`](XUIGraphNode.md#unbindelement) does, which releases its reference. Detaching an element bound to no node changes nothing.

### NotifyNodeContextChanged

```cpp
Gem::Result NotifyNodeContextChanged(XUIGraphNode *pNode);
```

A node calls it with itself when it binds the element, and with `nullptr` when it unbinds the element. The app calls `BindElement` and `Detach` instead.

### GetLocalOffset, SetLocalOffset

```cpp
const Math::FloatVector2 &GetLocalOffset() const;
void SetLocalOffset(const Math::FloatVector2 &offset);
```

Get and set the element's offset from its node's global position, in pixels. The offset starts at (0, 0).

## Update

### Update

```cpp
Gem::Result Update();
```

Brings the element's drawing data up to date with its properties. [`XUIGraph::Update`](XUIGraph.md#update) calls it for each visible element of the graph. A text element lays out its glyphs when its text, font, or layout has changed; a rectangle changes nothing.
