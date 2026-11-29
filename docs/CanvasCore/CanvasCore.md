# CanvasCore

The reference for [`CanvasCore.h`](../../src/Inc/CanvasCore.h), part of the [Canvas API reference](../CanvasReference.md), which gives the conventions every page follows. Each interface has its own page, and the functions are described below. The [CanvasCore spec](../../src/CanvasCore/README.md) describes the concepts the API works with, such as worlds, world objects, and threads, and each page links to it rather than repeating it.

Every interface follows the CanvasCore [thread rules](../../src/CanvasCore/README.md#threads).

## Interfaces

| Interface                                         | Description                                |
|---------------------------------------------------|--------------------------------------------|
| [`XAnimationController`](XAnimationController.md) | The playback of a model instance's clips   |
| [`XCamera`](XCamera.md)                           | A perspective camera                       |
| [`XCanvas`](XCanvas.md)                           | The object that creates every other object |
| [`XCanvasElement`](XCanvasElement.md)             | An object registered with a canvas         |
| [`XCanvasPlugin`](XCanvasPlugin.md)               | The entry point of a plugin module         |
| [`XFont`](XFont.md)                               | A TrueType font                            |
| [`XLight`](XLight.md)                             | A light                                    |
| [`XLogger`](XLogger.md)                           | The log sink the app implements            |
| [`XMeshInstance`](XMeshInstance.md)               | A mesh placed in a world                   |
| [`XModel`](XModel.md)                             | A template for world objects               |
| [`XModelBuilder`](XModelBuilder.md)               | Builds models                              |
| [`XNamedElement`](XNamedElement.md)               | An object with a name                      |
| [`XSceneElement`](XSceneElement.md)               | Something a scene node places in a world   |
| [`XSceneNode`](XSceneNode.md)                     | A node in a scene graph                    |
| [`XSkeletonInstance`](XSkeletonInstance.md)       | The pose of a skeleton in a model instance |
| [`XUIElement`](XUIElement.md)                     | Something a UI graph node draws            |
| [`XUIGraph`](XUIGraph.md)                         | A tree of screen-space UI                  |
| [`XUIGraphNode`](XUIGraphNode.md)                 | A node in a UI graph                       |
| [`XUIRectElement`](XUIRectElement.md)             | A filled rectangle in a UI graph           |
| [`XUITextElement`](XUITextElement.md)             | Text in a UI graph                         |
| [`XWorld`](XWorld.md)                             | A world and its world objects              |
| [`XWorldObject`](XWorldObject.md)                 | A world object                             |
| [`WorldListener`](WorldListener.md)               | The callbacks a world delivers to the app  |

## Functions

### CreateCanvas

```cpp
Gem::Result CreateCanvas(XLogger *pLogger, XCanvas **ppCanvas);
```

Creates a [canvas](XCanvas.md), the object that creates every other CanvasCore object and loads graphics plugins. The canvas holds `pLogger`, which may be `nullptr`, and logs to it from any thread, as the [thread rules](../../src/CanvasCore/README.md#threads) describe. `*ppCanvas` receives the canvas.

### Log Functions

```cpp
void LogTrace(XLogger *pLogger, const char *format, ...);
void LogDebug(XLogger *pLogger, const char *format, ...);
void LogInfo(XLogger *pLogger, const char *format, ...);
void LogWarn(XLogger *pLogger, const char *format, ...);
void LogError(XLogger *pLogger, const char *format, ...);
void LogCritical(XLogger *pLogger, const char *format, ...);
```

Each passes a `printf`-style message to `pLogger->Log` at the `LogLevel` it names, and does nothing when `pLogger` is `nullptr`.
