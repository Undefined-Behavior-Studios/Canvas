# CanvasCore

The reference for [`CanvasCore.h`](../../src/Inc/CanvasCore.h), part of the [Canvas API reference](../CanvasReference.md), which gives the conventions every page follows. Each interface has its own page, and the functions are described below. The [CanvasCore spec](../../src/CanvasCore/README.md) describes the concepts the API works with, such as worlds, world objects, and threads, and each page links to it rather than repeating it.

Every interface follows the CanvasCore [thread rules](../../src/CanvasCore/README.md#threads).

## Interfaces

| Interface                                         | Description                                   |
|---------------------------------------------------|-----------------------------------------------|
| [`XAnimationController`](XAnimationController.md) | The playback of a model instance's clips      |
| [`XCanvas`](XCanvas.md)                           | The object that creates every other object    |
| [`XModel`](XModel.md)                             | A template for world objects                  |
| [`XSceneNode`](XSceneNode.md)                     | A node in a scene graph                       |
| [`XUIGraphNode`](XUIGraphNode.md)                 | A node in a UI graph                          |
| [`XWorld`](XWorld.md)                             | A world and its world objects                 |
| [`XWorldObject`](XWorldObject.md)                 | A world object                                |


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
