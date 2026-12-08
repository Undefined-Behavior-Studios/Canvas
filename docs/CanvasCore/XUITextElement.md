# XUITextElement

A [UI element](XUIElement.md) that draws a string of text in one font, size, and color. The text is laid out from the element's position: each line starts at its left edge, and each line is below the one before.

Inherits [`XUIElement`](XUIElement.md). Created by `XGfxDevice::CreateUITextElement`, with no text and no font.

## Text

### SetText, GetText

```cpp
void SetText(const char *utf8Text);
const char *GetText() const;
```

`SetText` copies `utf8Text`, UTF-8, as the element's text, or makes it empty when `utf8Text` is `nullptr`. In the text, a newline starts a new line, a tab advances four spaces' width, and every other character below U+0020 takes no space. `GetText` returns the text, valid until it changes.

### SetFont

```cpp
void SetFont(XFont *pFont);
```

Makes `pFont` the [font](XFont.md) the text draws in. The element refers to the font weakly, and the app keeps it alive while the element uses it.

## Layout

```cpp
struct TextLayoutConfig
{
    Math::FloatVector4 Color;    // (1, 1, 1, 1)
    float FontSize;              // 16
    float LineHeight;            // 1
    bool DisableKerning;         // false
};
```

| Field            | Description                                                                             |
|------------------|-----------------------------------------------------------------------------------------|
| `Color`          | The text color, RGBA, each channel from 0 to 1                                          |
| `FontSize`       | The size of one em, in pixels                                                           |
| `LineHeight`     | A multiplier on the distance between lines, which is the font's [line height](XFont.md#getascender-getdescender-getlinegap) at `FontSize` |
| `DisableKerning` | Reserved for kerning; the layout applies no kerning, so the field changes nothing      |

A `TextLayoutConfig` starts with the values in its comments.

### SetLayoutConfig, GetLayoutConfig

```cpp
void SetLayoutConfig(const TextLayoutConfig &config);
const TextLayoutConfig &GetLayoutConfig() const;
```

Set and get the element's layout. A new color takes effect at once, and a new size or line height at the next `Update`.

## Update

[`XUIElement::Update`](XUIElement.md#update) lays out the text's glyphs when the text, the font, or the layout has changed since the last layout, and renders any glyph not yet cached on the element's graphics device. The element [has content](XUIElement.md#hascontent) once its text is laid out with at least one visible glyph.

| Result       | When                                                              |
|--------------|-------------------------------------------------------------------|
| `BadPointer` | The text is not empty and the element has no font                 |
| `NotFound`   | A glyph of the text cannot be read from the font or has no room in the device's glyph cache |
| `InvalidArg` | The text is not valid UTF-8                                       |
