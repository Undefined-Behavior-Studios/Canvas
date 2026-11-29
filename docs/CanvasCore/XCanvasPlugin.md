# XCanvasPlugin

The entry point of a plugin module, such as the graphics backend `CanvasGfx12.dll`. The plugin creates the objects its module implements, each identified by a type ID. A module exports a factory named `CreateCanvasPlugin`, of type `FnCreateCanvasPlugin`, which [`XCanvas::LoadPlugin`](XCanvas.md#loadplugin) calls, as the [plugin architecture](../../src/CanvasCore/README.md#plugin-architecture) describes.

```cpp
using FnCreateCanvasPlugin = Gem::Result (*)(Canvas::XCanvasPlugin **ppPlugin);
```

Inherits `Gem::XGeneric`. Implemented by a plugin module, and returned by `XCanvas::LoadPlugin`.

## Type IDs

```cpp
enum TypeId : uint64_t
{
    TypeId_GfxDevice  = 0xB3E4D6F1C4A7E5D2,
    TypeId_GfxBuffer  = 0xD4F1A2B3C4D5E6F7,
    TypeId_GfxSurface = 0xE5F6A7B8C9D0E1F2,
};
```

A type ID names a kind of object a plugin may create. A graphics plugin creates an `XGfxDevice` for `TypeId_GfxDevice`.

## Methods

### CreateCanvasElement

```cpp
Gem::Result CreateCanvasElement(XCanvas *pCanvas, uint64_t typeId, const char *name, Gem::InterfaceId iid, void **ppElement);
```

Creates an object of the kind `typeId` names, registered with `pCanvas` and named `name`. `*ppElement` receives the object's interface `iid`, such as `XGfxDevice::IId`. Returns `OutOfMemory` when the object cannot be created, the failure from creating it, or `NoInterface` when it has no interface `iid`.
