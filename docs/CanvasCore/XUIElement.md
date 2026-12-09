# XUIElement

Something a [UI node](XUINode.md) draws, such as text or a rectangle. An element draws at its node's global position plus its own local offset, in pixels of the render target. A node holds the elements bound to it, and an element refers to its node weakly. [CanvasUI](../CanvasUI.md) describes how UI graphs, nodes, and elements fit together.

Inherits [`XObject`](XObject.md). The UI elements are [`XUITextElement`](XUITextElement.md) and [`XUIRectElement`](XUIRectElement.md), which the engine creates with [`XEngine::CreateUITextElement`](XEngine.md#createuitextelement-createuirectelement) and `CreateUIRectElement`. [`XUINode::BindElement`](XUINode.md#bindelement) binds an element to a node. An element belongs to no UI graph or graphics device: [`XUIGraph::Update`](XUIGraph.md#update) draws the elements bound to the graph's nodes.

## Colors

```cpp
struct UIColor
{
    float RGBA[4] = {};
};
```

A UI color, such as a text element's color, is red, green, blue, and alpha, each from 0 to 1, with straight alpha: the color components are not multiplied by alpha. It is four plain floats, as UI colors are stored and passed along, not computed with. The default is transparent black.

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

Get and set whether the element is visible. An element starts visible. A hidden element is neither laid out nor drawn.

## Node

### GetAttachedNode

```cpp
XUINode *GetAttachedNode();
```

Returns a weak pointer to the node the element is bound to, or `nullptr` when it is bound to none.

### Detach

```cpp
Gem::Result Detach();
```

Unbinds the element from its node, as [`XUINode::UnbindElement`](XUINode.md#unbindelement) does, which releases its reference. Detaching an element bound to no node changes nothing.

### GetLocalOffset, SetLocalOffset

```cpp
const Math::FloatVector2 &GetLocalOffset() const;
void SetLocalOffset(const Math::FloatVector2 &offset);
```

Get and set the element's offset from its node's global position, in pixels. The offset starts at (0, 0).
