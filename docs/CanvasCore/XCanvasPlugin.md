# XCanvasPlugin

The entry point of a plugin module, such as the graphics backend `CanvasGfx12.dll`. The plugin creates the objects its module implements, each identified by a type ID. A module exports a factory named `CreateCanvasPlugin`, of type `FnCreateCanvasPlugin`, which [`XCanvas::LoadPlugin`](XCanvas.md#loadplugin) calls, as the [plugin architecture](../../src/CanvasCore/README.md#plugin-architecture) describes.

```cpp
using FnCreateCanvasPlugin = Gem::Result (*)(Canvas::XCanvasPlugin **ppPlugin);
```

Inherits `Gem::XGeneric`. Implemented by a plugin module, and returned by `XCanvas::LoadPlugin`.

## Type IDs

```cpp
enum class TypeId : uint32_t
{
    Undefined = 0,
    GfxDevice = 1,
};
```

A type ID names a kind of object a plugin may create. Canvas reserves a type ID for each Canvas type that a plugin may provide, and each value is permanent: a new type takes the next value, and no value is reused. `TypeId::Undefined` names no type. A graphics plugin creates an `XGfxDevice` for `TypeId::GfxDevice`.

A type ID names the kind of object, and an interface ID names which of the object's interfaces the caller receives, so a plugin that implements a newer interface of a type, such as a later version of `XGfxDevice`, creates the same type for either interface ID.

## Methods

### CreateCanvasElement

```cpp
Gem::Result CreateCanvasElement(XCanvas *pCanvas, TypeId typeId, const char *name, Gem::InterfaceId iid, void **ppElement);
```

Creates an object of the kind `typeId` names, registered with `pCanvas` and named `name`. `*ppElement` receives the object's interface `iid`, such as `XGfxDevice::IId`.

| Result        | When                                               |
|---------------|----------------------------------------------------|
| `BadPointer`  | `ppElement` is `nullptr`                           |
| `NotFound`    | The plugin creates no object of the kind `typeId` names |
| `NoInterface` | The object has no interface `iid`                  |
| `OutOfMemory` | The object cannot be created                       |

It also returns the failure from creating the object.
