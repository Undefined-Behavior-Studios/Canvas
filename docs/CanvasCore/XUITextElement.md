# XUITextElement

A [UI element](XUIElement.md) that draws a string of text in one font, size, and color. The text is laid out from the element's position: each line starts at its left edge, and each line is below the one before.

Inherits [`XUIElement`](XUIElement.md). Created by [`XEngine::CreateUITextElement`](XEngine.md#createuitextelement-createuirectelement), with no text and no font.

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

Makes `pFont` the [font](XFont.md) the text draws in. The element holds the font.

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

Set and get the element's layout. Each takes effect at the next [`XUIGraph::Update`](XUIGraph.md#update).

## Layout and Drawing

The [`XUIGraph::Update`](XUIGraph.md#update) of the graph whose node the element is bound to lays out the text's glyphs when the text, the font, or the layout's size or line height has changed since the last layout, or when the element was last laid out by another graph. The graph adds each glyph not yet in its glyph atlas to it. Text with no visible glyph draws nothing.

When the layout fails, `XUIGraph::Update` returns one of these results:

| Result       | When                                                              |
|--------------|-------------------------------------------------------------------|
| `BadPointer` | The text is not empty and the element has no font                 |
| `NotFound`   | A glyph of the text cannot be read from the font or has no room in the graph's glyph atlas |
| `InvalidArg` | The text is not valid UTF-8                                       |
