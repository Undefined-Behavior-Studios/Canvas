# XUIRectElement

A [UI element](XUIElement.md) that draws a filled, axis-aligned rectangle. The rectangle's top-left corner is at the element's position, and it extends right and down by its size.

Inherits [`XUIElement`](XUIElement.md). Created by [`XEngine::CreateUIRectElement`](XEngine.md#createuitextelement-createuirectelement), with size (0, 0) and fill color (1, 1, 1, 1).

## Methods

### SetSize, GetSize

```cpp
void SetSize(const Math::FloatVector2 &size);
const Math::FloatVector2 &GetSize() const;
```

Set and get the rectangle's width and height, in pixels. A rectangle draws only when both are greater than 0.

### SetFillColor, GetFillColor

```cpp
void SetFillColor(const Math::FloatVector4 &color);
const Math::FloatVector4 &GetFillColor() const;
```

Set and get the fill color, RGBA, each channel from 0 to 1.
