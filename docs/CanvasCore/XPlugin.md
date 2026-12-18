# XPlugin

The entry point of a plugin module, such as the graphics backend `CanvasGfx12.dll`. A module exports a factory named `CreateCanvasPlugin`, of type `FnCreateCanvasPlugin`, which [`LoadPluginLibrary`](CanvasCore.md#loadpluginlibrary) calls, as the [plugin architecture](../../src/CanvasCore/README.md#plugin-architecture) describes.

```cpp
using FnCreateCanvasPlugin = Gem::Result (*)(Canvas::XPlugin **ppPlugin);
```

Inherits `Gem::XGeneric`. Implemented by a plugin module, and returned by `LoadPluginLibrary`; an app may also implement a plugin itself, such as an `XGfxBackend`.

`XPlugin` has no methods of its own. A plugin also has the interface of its family, which inherits `XPlugin` and declares what the plugin creates, and the app gets that interface with `QueryInterface`. A graphics backend's interface is `XGfxBackend`, declared in `CanvasGfx.h`, which creates graphics devices; the app passes it to [`CreateEngine`](CanvasCore.md#createengine), which creates the engine's graphics device with it.
