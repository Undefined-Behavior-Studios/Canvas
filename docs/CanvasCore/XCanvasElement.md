# XCanvasElement

An object created by a [canvas](XCanvas.md), or by a plugin the canvas loaded, and registered with it. The canvas keeps a registry of its elements, and logs each element still registered when the canvas is destroyed as leaked. An element refers to its canvas weakly.

Inherits [`XNamedElement`](XNamedElement.md). Every CanvasCore object but `XCanvas`, `XLogger`, and `XCanvasPlugin` is an `XCanvasElement`.

## Methods

### GetCanvas

```cpp
XCanvas *GetCanvas();
```

Returns a weak pointer to the canvas the element is registered with, or `nullptr` when it is registered with none. A [font](../CanvasUI/XFont.md) is registered with no canvas.

### GetTypeName

```cpp
const char *GetTypeName();
```

Returns the name of the element's interface, such as `"XSceneNode"`, for logs. The string is valid while the program runs.

### Register, Unregister

```cpp
Gem::Result Register(XCanvas *pCanvas);
Gem::Result Unregister();
```

`Register` unregisters the element from the canvas it is registered with, if any, and registers it with `pCanvas`. `Unregister` takes the element out of its canvas's registry; an element registered with no canvas is unchanged. An element unregisters itself when it is destroyed. Each object a canvas creates is registered with it already, so an app calls these only to move an element between canvases. Each calls [`XCanvas::RegisterElement`](XCanvas.md#registerelement-unregisterelement) or `UnregisterElement`.

| Result       | When                                                        |
|--------------|-------------------------------------------------------------|
| `BadPointer` | `Register`: `pCanvas` is `nullptr`                          |
