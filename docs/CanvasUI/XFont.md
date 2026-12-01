# XFont

A TrueType font, which [text elements](XUITextElement.md) draw with. A font holds a copy of its font data. Its glyphs are rendered and cached by the graphics device of each text element that uses it.

Inherits [`XCanvasElement`](../CanvasCore/XCanvasElement.md). Created by [`XCanvas::CreateFont`](../CanvasCore/XCanvas.md#createfont), and registered with no canvas: `GetCanvas` returns `nullptr`, and `Register` and `Unregister` change nothing. `GetTypeName` returns `"XFont"`.

## Metrics

The vertical metrics are in ems, the font's design units divided by its units per em, so a metric times a font size in pixels is a distance in pixels.

### GetAscender, GetDescender, GetLineGap

```cpp
float GetAscender();
float GetDescender();
float GetLineGap();
```

`GetAscender` returns the distance from the baseline up to the top of the font's tallest glyphs. `GetDescender` returns the distance from the baseline to the bottom of its lowest glyphs, negative below the baseline. `GetLineGap` returns the extra space the font puts between lines. A line of text is `GetAscender() - GetDescender() + GetLineGap()` ems tall.

### GetUnitsPerEm

```cpp
uint16_t GetUnitsPerEm();
```

Returns the number of the font's design units in one em.
