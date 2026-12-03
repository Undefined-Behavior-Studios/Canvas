# CanvasPlatform

The platform layer for Canvas. CanvasPlatform is a static library that wraps the window lifecycle, message pump, exclusive mouse capture, raw keyboard / mouse / scroll input, and WIC-based image decoding, so the rest of the Canvas codebase never needs to include `<windows.h>` or talk to `HWND`s, `IWICImagingFactory`s, etc. directly.

This document describes the current state of the module. CanvasPlatform is still being developed; the surface described here may be extended as new platform needs arise.

## Overview

CanvasPlatform publishes two interfaces from `CanvasPlatform.h` in the `Canvas::Platform` namespace:

- **`XAppWindow`** - owns a top-level window. Provides `Show`, `GetNativeWindow` (the window as a `Canvas::NativeWindow` for `XGfxRenderQueue::CreateSwapChain`), `HasFocus`, `PumpMessages`, `SetMouseCaptured` / `IsMouseCaptured` for exclusive mouse capture, and `SetWindowSize` / `GetClientSize` / `SetFullscreen` / `IsFullscreen` for window sizing and borderless-fullscreen control (see [Window Sizing & Fullscreen](#window-sizing--fullscreen)).
- **`XRawInput`** - accumulates keyboard, mouse-delta, mouse-button, and scroll-wheel state from the window's input messages. Exposes both level queries (`IsKeyDown`, `IsMouseButtonDown`) and one-frame edge queries (`IsKeyPressed`, `IsKeyReleased`, `IsMouseButtonPressed`, `IsMouseButtonReleased`), plus `GetMouseDelta` and `ConsumeScrollDelta`.

It also exposes a free-function image-loading API in the same namespace:

- **`LoadImageData`** - decodes an image from a file path or in-memory buffer into a tightly-packed `XImage` of a caller-chosen `Canvas::GfxFormat`. Implemented on top of the Windows Imaging Component (WIC).

Both GEM interfaces derive from `Gem::XGeneric`. GEM is the lightweight COM-style object model used throughout Canvas; it provides reference counting (`AddRef`/`Release`), interface discovery (`QueryInterface`), and 64-bit interface IDs. Smart pointers (`Gem::TGemPtr<T>`) automate lifetime management. See the [GEM repository](../../deps/GEM) for details.

The window implementation is built on top of [Casement](../../deps/Casement), a cross-platform window library. The image-loading implementation uses WIC (`windowscodecs.dll`) and ATL `CComPtr` for COM lifetime management.

## Factories

Two creation entry points are exported:

```cpp
Gem::Result CreatePlatformWindow(const AppWindowDesc& desc,
                                 XAppWindow**          ppWindow,
                                 XRawInput**           ppInput);

Gem::Result CreateAppWindow(const AppWindowDesc& desc,
                            XAppWindow**          ppWindow);
```

- **`CreatePlatformWindow`** atomically creates a window and a raw-input object that are privately wired to each other at the implementation level. Neither public interface exposes a pointer to the other, but the window forwards its input messages into the raw-input object, and `PumpMessages` drives `XRawInput::Update` once per frame. Both objects must remain alive simultaneously; releasing one while the other is still in use is a bug.
- **`CreateAppWindow`** creates a window with no raw-input binding - appropriate for UI-only tools that do not need keyboard / mouse polling and only need a window to present to.

`AppWindowDesc` carries the basic window parameters. The window is a standard resizable top-level window whose icon is the executable's first icon resource (the one Explorer shows for the file), or Windows' default application icon when it has none. It is created hidden; `Show` displays it:

| Field        | Default              | Notes                                                              |
|--------------|----------------------|--------------------------------------------------------------------|
| `Title`      | `"Canvas"`           | Window caption.                                                    |
| `Width`      | `1280`               | Initial client-area width; the frame is added around it.           |
| `Height`     | `720`                | Initial client-area height.                                        |

## Message Loop

`XAppWindow::PumpMessages` is the per-frame entry point:

1. Dispatch every pending window message. Input messages update the raw-input object's live state.
2. If a raw-input object is bound, call `XRawInput::Update` - this latches the live key/button state and the accumulated mouse delta into the state the queries read, keeping the previous frame's state for edge detection.

All windows share one display, so pumping any window dispatches every window's messages. Latching in `Update` keeps each window's frame correct whichever window pumps first.
3. Return `false` once the user has asked to close the window (the close button, Alt+F4), otherwise `true`. The window stays open until it is released.

The intent is that callers drive the application from a single `while (pWindow->PumpMessages()) { /* simulate + render */ }` loop without writing any platform plumbing themselves.

## Exclusive Mouse Capture

`SetMouseCaptured(true)` enables an exclusive (relative) capture mode suitable for any interaction that wants unbounded mouse motion without the cursor visibly leaving the window - first-person cameras, orbit / pan cameras, modal drag operations, painting tools, etc. The mechanism itself is policy-free; what the deltas mean is up to the caller.

The cursor is hidden and kept inside the client area, and motion is reported as unbounded deltas through `XRawInput::GetMouseDelta`. Casement provides the mechanism, including Remote Desktop and absolute pointing devices; see its README.

`SetMouseCaptured(false)` restores the cursor. Capture is also released when the window loses focus, and `XRawInput::ClearState` runs then so no key or button appears stuck down when focus returns. The application decides when to capture again, and the click that returns focus to the window arrives as an ordinary click.

## Window Sizing & Fullscreen

`XAppWindow` exposes four methods for runtime window sizing and a borderless-fullscreen toggle:

```cpp
void SetWindowSize(int width, int height);   // resize the client area (windowed mode)
void GetClientSize(int& width, int& height); // current client-area size in pixels
void SetFullscreen(bool fullscreen);         // enter / leave borderless fullscreen
bool IsFullscreen();                         // current mode
```

- **`SetWindowSize`** sizes the *client area* to the requested dimensions. The required outer window rect is computed with `AdjustWindowRectEx` so the drawable area matches the request regardless of border / caption thickness. While fullscreen, the size applies when the window leaves fullscreen.
- **`GetClientSize`** returns the live `GetClientRect` dimensions. A caller polls this each frame to detect user-driven resizes (border drag, maximize) and to drive swap-chain back-buffer resizing.
- **`SetFullscreen(true)`** switches to **borderless fullscreen** (not exclusive DXGI fullscreen), covering the monitor the window is on.
- **`SetFullscreen(false)`** returns the window to its previous size and position.

When the mouse is captured, the cursor clip rect is recomputed after any size or fullscreen change so the hidden cursor stays clipped to the new client bounds.

Deciding *what* an Alt-key chord does is the responsibility of the consuming application, not the platform layer - Alt combinations are reported through the normal raw-input state (the Alt keys as `Key::LeftAlt` and `Key::RightAlt`), so a caller detects a chord such as Alt+Enter the same way it reads any other key. The window keeps Alt and F10 from opening the system menu and suppresses the beep an unhandled Alt chord would make; Alt+F4 still closes and Alt+Space still opens the system menu.

Changing the window size - whether via `SetWindowSize`, entering or leaving fullscreen, or a user-driven border drag / maximize - updates the window and its client area but does **not** itself resize the swap-chain back buffers; that remains the consuming application's responsibility. `GetClientSize` exposes the current client dimensions so a caller can detect the change (typically by polling each frame) and resize its swap chain to match, keeping the rendered resolution equal to the client/monitor resolution.

## Raw Input Semantics

Keys are identified by `Key`, a physical key position named for a US layout: `Key::W` is the key above `S` on every keyboard layout. It comes from the key's scan code, so left and right modifiers are distinct keys. Mouse buttons are identified by `MouseButton` (`Left`, `Right`, `Middle`, `X1`, `X2`).

`XRawInput` keeps two parallel state arrays for keys and buttons - current and previous - so that edge queries are exact for one frame:

| Query                       | Meaning                                                          |
|-----------------------------|------------------------------------------------------------------|
| `IsKeyDown(key)`            | Key is currently held.                                           |
| `IsKeyPressed(key)`         | Key transitioned up -> down since the previous `Update`.         |
| `IsKeyReleased(key)`        | Key transitioned down -> up since the previous `Update`.         |
| `IsMouseButtonDown(b)`      | Button is currently held.                                        |
| `IsMouseButtonPressed(b)`   | Button transitioned up -> down since the previous `Update`.      |
| `IsMouseButtonReleased(b)`  | Button transitioned down -> up since the previous `Update`.      |
| `GetMouseDelta(dx, dy)`     | Accumulated mouse motion in pixels since the previous `Update`.  |
| `ConsumeScrollDelta()`      | Whole wheel notches since the last call; fractions carry over.   |

`Update` is called for you by `XAppWindow::PumpMessages` when both objects were created via `CreatePlatformWindow`. Call it yourself only when driving a custom message loop. `ClearState` exists for callers that need to drop all held-key / held-button state explicitly - for example, after a modal dialog or some other focus excursion.

## Image Loading

`LoadImageData` decodes an image into a CPU-side pixel buffer suitable for handing to `XGfxDevice::UploadTextureRegion` or any other consumer that wants raw pixels. The decoded image is returned as an `XImage` GEM object; the pixel storage lives entirely inside the implementation, so no STL container crosses the DLL boundary. Two overloads are provided:

```cpp
struct XImage : public Gem::XGeneric
{
    GEMMETHOD_(uint32_t, GetWidth)() = 0;
    GEMMETHOD_(uint32_t, GetHeight)() = 0;
    GEMMETHOD_(Canvas::GfxFormat, GetFormat)() = 0;
    GEMMETHOD_(uint32_t, GetBytesPerPixel)() = 0;
    GEMMETHOD_(const uint8_t*, GetPixels)() = 0;       // tightly packed, row pitch = Width * GetBytesPerPixel()
    GEMMETHOD_(size_t, GetPixelByteCount)() = 0;
    GEMMETHOD_(bool, IsEmpty)() = 0;
};

Gem::Result LoadImageData(const wchar_t*    path,
                          Canvas::GfxFormat format,
                          XImage**          ppImage,
                          Canvas::XLogger*  pLogger);

Gem::Result LoadImageData(const uint8_t*    data,
                          size_t            byteCount,
                          Canvas::GfxFormat format,
                          XImage**          ppImage,
                          Canvas::XLogger*  pLogger);
```

The path overload opens the file directly via `IWICImagingFactory::CreateDecoderFromFilename`; the memory overload copies the bytes into an `HGLOBAL`-backed `IStream` and decodes via `CreateDecoderFromStream`. Both paths funnel through the same WIC `IWICFormatConverter` step, so the output is always tightly packed in the requested `GfxFormat` regardless of the source pixel layout.

Supported target formats:

| `GfxFormat`            | WIC pixel format                    | Bytes / pixel |
|------------------------|-------------------------------------|---------------|
| `R8G8B8A8_UNorm`       | `GUID_WICPixelFormat32bppRGBA`      | 4             |
| `R16G16B16A16_Float`   | `GUID_WICPixelFormat64bppRGBAHalf`  | 8             |
| `R8_UNorm`             | `GUID_WICPixelFormat8bppGray`       | 1             |
| `R16_UNorm`            | `GUID_WICPixelFormat16bppGray`      | 2             |

Any other `GfxFormat` value is rejected with an `XLogger` error and a failing `Gem::Result`; if you need a new format, extend the switch in `ImageLoader.cpp`.

Both overloads return a failing `Gem::Result` on any failure (null/empty input, unsupported format, file-open error, decoder error, format-converter error, `CopyPixels` error) and leave `*ppImage` null. On failure they log an error through the supplied `XLogger`; on success they log an info line with the decoded dimensions and source. A null `XLogger` is allowed - log calls are routed through the standard `LogError` / `LogInfo` helpers, which no-op when the logger is null.

**COM apartment.** WIC requires COM to be initialized on the calling thread. CanvasPlatform does **not** call `CoInitializeEx` for you; consumers that decode images off the main thread are responsible for initializing COM on those threads themselves.

## Build

CanvasPlatform is a CMake static library target built as part of the top-level Canvas build:

- Sources: `AppWindow.{h,cpp}`, `RawInput.{h,cpp}`, `ImageLoader.cpp`, `pch.h`, plus the public header `../Inc/CanvasPlatform.h`.
- C++ standard: C++20.
- Compile definitions: `NOMINMAX`, `_WINDOWS`.
- Public dependencies: `GEM`, `windowscodecs` (the WIC import library - public so consumers that statically link this target also get WIC).
- Private dependencies: `Casement`, `kernel32`.
- Uses `pch.h` as a precompiled header (pulls in `<windows.h>`, `<wincodec.h>`, `<atlbase.h>`, and the public header).

The static library is installed to `${CANVAS_INSTALL_DEST}/lib` and the public header to `include/`.

## Usage

```cpp
#include "CanvasPlatform.h"

using namespace Canvas::Platform;

AppWindowDesc desc;
desc.Title  = "My Canvas App";
desc.Width  = 1920;
desc.Height = 1080;

Gem::TGemPtr<XAppWindow> pWindow;
Gem::TGemPtr<XRawInput>  pInput;
if (Gem::Failed(CreatePlatformWindow(desc, &pWindow, &pInput)))
    return -1;

pWindow->Show();
pWindow->SetMouseCaptured(true);

while (pWindow->PumpMessages())
{
    float dx, dy;
    pInput->GetMouseDelta(dx, dy);

    if (pInput->IsKeyPressed(Key::Escape))
        pWindow->SetMouseCaptured(false);

    // ... simulate, render, present ...
}

// Decode a texture from disk into a tightly-packed RGBA8 pixel block.
Gem::TGemPtr<XImage> img;
if (Gem::Succeeded(LoadImageData(L"assets/diffuse.png",
                  Canvas::GfxFormat::R8G8B8A8_UNorm, &img, pLogger)))
{
    // img->GetWidth() / img->GetHeight() / img->GetPixels() ready to hand to
    // XGfxDevice::UploadTextureRegion.
}
```

Consumers in this repository include [`CanvasModelViewer`](../CanvasModelViewer) and [`CanvasTerrainViewer`](../CanvasTerrainViewer).

