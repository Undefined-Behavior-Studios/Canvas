# CanvasPlatform

The platform layer for Canvas. CanvasPlatform is a static library that wraps windows, the message pump, input, and WIC-based image decoding, so the rest of the Canvas codebase works without `<windows.h>`, `HWND`s, or `IWICImagingFactory`s.

CanvasPlatform builds for Windows. Its interfaces carry no platform types: windows and input are built on Casement, and `NativeWindow` names the window by its platform's kind. Image decoding uses WIC, the one part of the implementation that is Windows-only.

## Overview

CanvasPlatform publishes two interfaces from `CanvasPlatform.h` in the `Canvas::Platform` namespace:

- **`XWindow`** - owns a top-level window. Provides `Show`, `GetNativeWindow` (the window as a `Canvas::NativeWindow` for `XGfxRenderQueue::CreateSwapChain`), `HasFocus`, `PumpMessages`, `GetInputMessages` for the [input messages](#input-messages) the window received, `SetMouseCaptured` / `IsMouseCaptured` for exclusive mouse capture, `SetCompositionRect` for input-method composition, and `SetWindowSize` / `GetClientSize` / `SetFullscreen` / `IsFullscreen` for window sizing and borderless-fullscreen control (see [Window Sizing & Fullscreen](#window-sizing--fullscreen)).
- **`XRawInput`** - accumulates keyboard, mouse-delta, mouse-button, and scroll-wheel state from the window's input. Exposes both level queries (`IsKeyDown`, `IsMouseButtonDown`) and one-frame edge queries (`IsKeyPressed`, `IsKeyReleased`, `IsMouseButtonPressed`, `IsMouseButtonReleased`), plus `GetMouseDelta` and `ConsumeScrollDelta`.

A window offers its input two ways. **Input messages** keep every input in the order it arrived, with the pointer's position and the text typed: what UI needs, such as a press and release within one frame, key repeat, and text composed by an input method. **Raw input** is the state of the keys, buttons, and mouse motion at the latest frame: what gameplay polls, such as whether `W` is held. An app uses either or both.

It also exposes a free-function image-loading API in the same namespace:

- **`LoadImageData`** - decodes an image from a file path or in-memory buffer into a tightly-packed `XImage` of a caller-chosen `Canvas::GfxFormat`. Implemented on top of the Windows Imaging Component (WIC).

The GEM interfaces derive from `Gem::XGeneric`. GEM is the lightweight COM-style object model used throughout Canvas; it provides reference counting (`AddRef`/`Release`), interface discovery (`QueryInterface`), and 64-bit interface IDs. Smart pointers (`Gem::TGemPtr<T>`) automate lifetime management. See the [GEM repository](../../deps/GEM) for details.

The window implementation is built on top of [Casement](../../deps/Casement), a cross-platform window library. The image-loading implementation uses WIC (`windowscodecs.dll`) and ATL `CComPtr` for COM lifetime management.

## Windows

`CreatePlatformWindow` creates a window, and optionally a raw-input object bound to it:

```cpp
Gem::Result CreatePlatformWindow(const WindowDesc& desc,
                                 XWindow**         ppWindow,
                                 XRawInput**       ppInput = nullptr);
```

With `ppInput`, the window and the raw-input object are created together and privately wired to each other. Neither public interface exposes a pointer to the other, but the window forwards its input into the raw-input object, and `PumpMessages` drives `XRawInput::Update` once per frame. Both objects must remain alive simultaneously; releasing one while the other is still in use is a bug. Without `ppInput`, the window has no raw input, as suits a tool whose input is all UI.

An app opens as many windows as it needs, such as an editor's main window and the panels torn off from it, with a `CreatePlatformWindow` call for each. Regions inside a window, such as panels, frames, and 3D views, are UI graph nodes, not windows.

`WindowDesc` carries the basic window parameters. The window is a standard resizable top-level window whose icon is the executable's first icon resource (the one Explorer shows for the file), or Windows' default application icon when it has none. It is created hidden; `Show` displays it:

| Field        | Default              | Notes                                                              |
|--------------|----------------------|--------------------------------------------------------------------|
| `Title`      | `"Canvas"`           | Window caption.                                                    |
| `Width`      | `1280`               | Initial client-area width; the frame is added around it.           |
| `Height`     | `720`                | Initial client-area height.                                        |

## Message Loop

`XWindow::PumpMessages` is the per-frame entry point:

1. Dispatch every pending window message. Each window queues the input messages it receives, and input updates the live state of the window's raw-input object.
2. Latch the window's queued input messages as the ones `GetInputMessages` returns, replacing those of the previous `PumpMessages`.
3. If a raw-input object is bound, call `XRawInput::Update` - this latches the live key/button state and the accumulated mouse delta into the state the queries read, keeping the previous frame's state for edge detection.
4. Return `false` once the user has asked to close the window (the close button, Alt+F4), otherwise `true`. The window stays open until it is released.

All windows share one display, so pumping any window dispatches every window's messages, and each message reaches the window it belongs to. An app with several windows calls `PumpMessages` on every open window once per frame, since a window keeps the messages it receives until its own `PumpMessages`; each call latches only its own window's state, so each window's frame holds every message it received, whichever window pumps first.

The intent is that callers drive the application from a single `while (pWindow->PumpMessages()) { /* simulate + render */ }` loop without writing any platform plumbing themselves.

## Input Messages

`GetInputMessages` returns the input messages the window received during the last `PumpMessages`, in the order they arrived:

```cpp
void GetInputMessages(const InputMessage** ppMessages, uint32_t* pCount);
```

The array, and the text the messages point to, are valid until the next `PumpMessages`; a reader that keeps a message longer copies it and its text. Reading the messages consumes nothing, so a UI graph and the game can each read the same frame's messages.

```cpp
enum class InputMessageType : uint8_t
{
    PointerMove,        // Position
    PointerLeave,       // The pointer left the client area
    ButtonDown,         // Position, Button
    ButtonUp,           // Position, Button
    Wheel,              // Position, DeltaX, DeltaY
    KeyDown,            // Key, Repeat
    KeyUp,              // Key
    Text,               // Text
    Composition,        // Text, Caret
    FocusGained,
    FocusLost,
};

enum class ModifierKeys : uint8_t
{
    None  = 0,
    Shift = 1,
    Ctrl  = 2,
    Alt   = 4,
};

struct InputMessage
{
    InputMessageType Type;
    ModifierKeys     Modifiers;  // Modifier keys held when the message arrived
    uint64_t         Time;       // Milliseconds on a steady clock
    float            X, Y;       // Pointer position, in client-area pixels
    float            DeltaX;     // Wheel notches, positive to the right
    float            DeltaY;     // Wheel notches, positive away from the user
    MouseButton      Button;
    Platform::Key    Key;
    bool             Repeat;     // The key is repeating while held
    const char*      Text;       // UTF-8, null-terminated
    uint32_t         Caret;      // Byte offset of the caret in Text
};
```

Each message sets the fields its type lists, and `Type`, `Modifiers`, and `Time` on every message.

- **Pointer.** Positions are in client-area pixels, with the origin at the top left and y down. `ButtonDown`, `ButtonUp`, and `Wheel` carry the pointer's position when they arrived. While a button is held the window keeps receiving the pointer outside its client area, so a drag reports positions beyond the client area and ends with a `ButtonUp` wherever the button is released. `PointerLeave` arrives when the pointer leaves the client area with no button held, and after a `ButtonUp` outside the client area.
- **Keys.** `KeyDown` and `KeyUp` name the physical key, as [Raw Input Semantics](#raw-input-semantics) describes. A key held down sends `KeyDown` with `Repeat` at the system's repeat rate.
- **Modifiers.** `ModifierKeys` is a set of flags, with the bitwise operators of `CanvasEnumFlags.h`. `Shift`, `Ctrl`, and `Alt` are set when either key of the modifier is held.
- **Text.** `Text` carries the printable characters typed, after the keyboard layout and any input method, such as `"A"` for Shift+A, `"@"` for AltGr+Q on a German layout, or a character an input method composed. A key that types a character sends `KeyDown` and then `Text`. Keys and chords that type no printable character send `KeyDown` alone: the arrows, Enter, Tab, Backspace, Delete, Escape, and Ctrl chords such as Ctrl+A. A character typed with AltGr arrives with `Ctrl` and `Alt` set, as the system reports AltGr.
- **Composition.** An input method that composes text, such as one that builds a character from several keystrokes, sends `Composition` with the text being composed and the caret's position in it each time that text changes, and `Composition` with empty `Text` when composition ends; the result arrives as `Text`. Keys the input method consumes while composing, such as the Enter that confirms the composition, send no `KeyDown` or `KeyUp`. `SetCompositionRect` places the input method's candidate window, in client-area pixels, typically at the caret of the text being edited:

  ```cpp
  void SetCompositionRect(int x, int y, int width, int height);
  ```

- **Focus.** `FocusGained` and `FocusLost` arrive when the window gains and loses keyboard focus. A window that loses focus receives no `KeyUp` for keys still held, so a reader treats `FocusLost` as the release of every key and button.
- **Time.** `Time` orders messages and measures the time between them, such as for a double click. Its origin is unspecified.

While the mouse is [captured](#exclusive-mouse-capture), the window records no `PointerMove`, `PointerLeave`, or position: capture sends `PointerLeave` when it begins, button messages carry the position the pointer had then, and motion reaches `XRawInput::GetMouseDelta` only, so a window that captures the mouse is created with a raw-input object. After capture ends, the next `PointerMove` arrives when the pointer moves.

## Exclusive Mouse Capture

`SetMouseCaptured(true)` enables an exclusive (relative) capture mode suitable for any interaction that wants unbounded mouse motion without the cursor visibly leaving the window - first-person cameras, orbit / pan cameras, modal drag operations, painting tools, etc. The mechanism itself is policy-free; what the deltas mean is up to the caller.

The cursor is hidden and kept inside the client area, and motion is reported as unbounded deltas through `XRawInput::GetMouseDelta`. Casement provides the mechanism, including Remote Desktop and absolute pointing devices; see its README.

`SetMouseCaptured(false)` restores the cursor. Capture is also released when the window loses focus, and `XRawInput::ClearState` runs then so no key or button appears stuck down when focus returns. The application decides when to capture again, and the click that returns focus to the window arrives as an ordinary click.

## Window Sizing & Fullscreen

`XWindow` exposes four methods for runtime window sizing and a borderless-fullscreen toggle:

```cpp
void SetWindowSize(int width, int height);   // resize the client area (windowed mode)
void GetClientSize(int& width, int& height); // current client-area size in pixels
void SetFullscreen(bool fullscreen);         // enter / leave borderless fullscreen
bool IsFullscreen();                         // current mode
```

- **`SetWindowSize`** sizes the *client area* to the requested dimensions. The frame is added around it, so the drawable area matches the request whatever the border and caption thickness. While fullscreen, the size applies when the window leaves fullscreen.
- **`GetClientSize`** returns the current client-area dimensions. A caller polls this each frame to detect user-driven resizes (border drag, maximize) and to drive swap-chain back-buffer resizing.
- **`SetFullscreen(true)`** switches to **borderless fullscreen** (not exclusive DXGI fullscreen), covering the monitor the window is on.
- **`SetFullscreen(false)`** returns the window to its previous size and position.

When the mouse is captured, the cursor clip rect is recomputed after any size or fullscreen change so the hidden cursor stays clipped to the new client bounds.

Deciding *what* an Alt-key chord does is the responsibility of the consuming application, not the platform layer - Alt combinations are reported through the normal raw-input state (the Alt keys as `Key::LeftAlt` and `Key::RightAlt`), so a caller detects a chord such as Alt+Enter the same way it reads any other key. The window keeps Alt and F10 from opening the system menu and suppresses the beep an unhandled Alt chord would make; Alt+F4 still closes and Alt+Space still opens the system menu.

The Super key - the Windows key on Windows, Command on macOS, and the logo key on Linux desktops - belongs to the system. The window neither suppresses nor remaps it, so the system's own uses of it work as usual, such as opening the Start menu or Win+L on Windows, Cmd+Tab on macOS, and the activities overview on GNOME. Its presses arrive as any other key's, as `Key::LeftSuper` and `Key::RightSuper`, and `ModifierKeys` has no flag for it. A chord that takes focus from the window ends with `FocusLost`, as [Input Messages](#input-messages) describes.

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

`Update` is called for you by `XWindow::PumpMessages` when the raw-input object was created with the window. Call it yourself only when driving a custom message loop. `ClearState` exists for callers that need to drop all held-key / held-button state explicitly - for example, after a modal dialog or some other focus excursion.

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

Gem::Result LoadImageData(const char*       path,     // UTF-8
                          Canvas::GfxFormat format,
                          XImage**          ppImage,
                          Canvas::XLogger*  pLogger);

Gem::Result LoadImageData(const uint8_t*    data,
                          size_t            byteCount,
                          Canvas::GfxFormat format,
                          XImage**          ppImage,
                          Canvas::XLogger*  pLogger);
```

An app decodes a texture it names, such as one a material refers to, and uploads the pixels:

```cpp
bool LoadTexture(const char* pathUtf8, Canvas::XLogger* pLogger, Gem::TGemPtr<XImage>& img)
{
    if (Gem::Failed(LoadImageData(pathUtf8, Canvas::GfxFormat::R8G8B8A8_UNorm, &img, pLogger)))
        return false;

    // img->GetWidth(), GetHeight(), and GetPixels() are ready for XGfxDevice::UploadTextureRegion.
    return true;
}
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

- Sources: `Window.{h,cpp}`, `RawInput.{h,cpp}`, `ImageLoader.cpp`, `pch.h`, plus the public header `../Inc/CanvasPlatform.h`.
- C++ standard: C++20.
- Compile definitions: `NOMINMAX`, `_WINDOWS`.
- Public dependencies: `GEM`, `windowscodecs` (the WIC import library - public so consumers that statically link this target also get WIC).
- Private dependencies: `Casement`, `kernel32`.
- Uses `pch.h` as a precompiled header (pulls in `<windows.h>`, `<wincodec.h>`, `<atlbase.h>`, and the public header).

The static library is installed to `${CANVAS_INSTALL_DEST}/lib` and the public header to `include/`.

## Threads

Every window of an app is created on one thread, the app's **window thread**, which calls the windows' `XWindow` methods, `PumpMessages` among them. The raw-input queries and `GetInputMessages` read state the window latched in `PumpMessages`, so the app calls them from any thread, serialized with that window's `PumpMessages`, as the [exclusion group](../CanvasCore/README.md#threads) rules describe. `LoadImageData` runs on any thread that has initialized COM.

## Open Issues

1. **Pixel density.** How a window reports its pixel density, and a change of density when it moves to another monitor, so the app can set a UI graph's scale.

## Usage

```cpp
#include "CanvasPlatform.h"

using namespace Canvas::Platform;

WindowDesc desc;
desc.Title  = "My Canvas App";
desc.Width  = 1920;
desc.Height = 1080;

Gem::TGemPtr<XWindow>   pWindow;
Gem::TGemPtr<XRawInput> pInput;
if (Gem::Failed(CreatePlatformWindow(desc, &pWindow, &pInput)))
    return -1;

pWindow->Show();

while (pWindow->PumpMessages())
{
    // UI: pass each input message to the UI graph, in order.
    const InputMessage* pMessages;
    uint32_t count;
    pWindow->GetInputMessages(&pMessages, &count);
    for (uint32_t i = 0; i < count; ++i)
        pUIGraph->SendInput(pMessages[i]);

    // Gameplay: poll the latched state.
    if (pInput->IsKeyPressed(Key::Escape))
        pWindow->SetMouseCaptured(!pWindow->IsMouseCaptured());

    float dx, dy;
    pInput->GetMouseDelta(dx, dy);

    // ... simulate, render, present ...
}
```

Consumers in this repository include [`CanvasModelViewer`](../CanvasModelViewer) and [`CanvasTerrainViewer`](../CanvasTerrainViewer).
