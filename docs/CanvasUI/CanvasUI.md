# CanvasUI

The reference for [`CanvasUI.h`](../../src/Inc/CanvasUI.h), part of the [Canvas API reference](../CanvasReference.md), which gives the conventions every page follows. Each interface has its own page. The [CanvasUI spec](../../src/CanvasUI/README.md) describes the concepts the API works with, such as UI graphs, nodes, and elements, and each page links to it rather than repeating it.

Every interface follows the CanvasCore [thread rules](../../src/CanvasCore/README.md#threads), as the CanvasUI spec's [Threads](../../src/CanvasUI/README.md#threads) section describes.

## Interfaces

| Interface                                         | Description                                |
|---------------------------------------------------|--------------------------------------------|
| [`XFont`](XFont.md)                               | A TrueType font                            |
| [`XUIElement`](XUIElement.md)                     | Something a UI graph node draws            |
| [`XUIGraph`](XUIGraph.md)                         | A tree of screen-space UI                  |
| [`XUIGraphNode`](XUIGraphNode.md)                 | A node in a UI graph                       |
| [`XUIRectElement`](XUIRectElement.md)             | A filled rectangle in a UI graph           |
| [`XUITextElement`](XUITextElement.md)             | Text in a UI graph                         |
