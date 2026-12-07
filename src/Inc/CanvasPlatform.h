#pragma once
#include <Gem.hpp>
#include "CanvasFormat.h"
#include "CanvasEnumFlags.h"
#include <cstdint>

namespace Canvas { struct XLogger; struct NativeWindow; }

namespace Canvas::Platform {

//------------------------------------------------------------------------------------------------
// XImage - a decoded image returned by LoadImageData. The pixel storage lives entirely inside
// the implementation, so no STL container crosses the DLL boundary. Pixels are row-major; the
// row stride is GetWidth() * GetBytesPerPixel() bytes.
//------------------------------------------------------------------------------------------------
struct XImage : public Gem::XGeneric
{
    GEM_INTERFACE_DECLARE(XImage, 0x7A1C39E6D2840FB5);

    GEMMETHOD_(uint32_t, GetWidth)() = 0;
    GEMMETHOD_(uint32_t, GetHeight)() = 0;
    GEMMETHOD_(Canvas::GfxFormat, GetFormat)() = 0;
    GEMMETHOD_(uint32_t, GetBytesPerPixel)() = 0;

    // Pointer to the row-major pixel bytes, valid for the lifetime of this object.
    // Returns nullptr when the image is empty.
    GEMMETHOD_(const uint8_t*, GetPixels)() = 0;

    // Total size of the pixel buffer in bytes (Height * GetWidth() * GetBytesPerPixel()).
    GEMMETHOD_(size_t, GetPixelByteCount)() = 0;

    // True when no pixels are present (zero dimensions or an empty buffer).
    GEMMETHOD_(bool, IsEmpty)() = 0;
};

//------------------------------------------------------------------------------------------------
// Image loading - decodes the first frame of an encoded image into tightly packed pixels of
// the requested format: R8G8B8A8_UNorm, R16G16B16A16_Float, R8_UNorm, or R16_UNorm. Other
// formats fail.
//
// On success *ppImage receives a new XImage (the caller owns the reference); on failure
// *ppImage is set to null and an error is logged via pLogger (if non-null).
//------------------------------------------------------------------------------------------------
Gem::Result LoadImageData(
    const char*        path,        // UTF-8
    Canvas::GfxFormat  format,
    XImage**           ppImage,
    Canvas::XLogger*   pLogger = nullptr);

// Memory-based overload: decode from raw image bytes (e.g. an embedded FBX texture).
Gem::Result LoadImageData(
    const uint8_t*     data,
    size_t             byteCount,
    Canvas::GfxFormat  format,
    XImage**           ppImage,
    Canvas::XLogger*   pLogger = nullptr);

struct WindowDesc
{
    const char *       Title     = "Canvas";
    int                Width     = 1280;        // Initial client area size, in pixels
    int                Height    = 720;
};

//------------------------------------------------------------------------------------------------
// Physical key positions, named for a US layout. Independent of the active keyboard layout:
// Key::W is the key above S whatever character it types.
//------------------------------------------------------------------------------------------------
enum class Key : uint16_t
{
    Unknown,

    A, B, C, D, E, F, G, H, I, J, K, L, M, N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
    Num0, Num1, Num2, Num3, Num4, Num5, Num6, Num7, Num8, Num9,
    F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,

    Escape, Enter, Tab, Backspace, Space,
    Minus, Equal, LeftBracket, RightBracket, Backslash,
    Semicolon, Apostrophe, Grave, Comma, Period, Slash,

    CapsLock, LeftShift, RightShift, LeftCtrl, RightCtrl,
    LeftAlt, RightAlt, LeftSuper, RightSuper, Menu,

    Insert, Delete, Home, End, PageUp, PageDown,
    Left, Right, Up, Down,
    PrintScreen, ScrollLock, Pause, NumLock,

    Keypad0, Keypad1, Keypad2, Keypad3, Keypad4,
    Keypad5, Keypad6, Keypad7, Keypad8, Keypad9,
    KeypadDecimal, KeypadDivide, KeypadMultiply, KeypadSubtract, KeypadAdd, KeypadEnter,

    Count
};

enum class MouseButton : uint8_t
{
    Left,
    Right,
    Middle,
    X1,
    X2,

    Count
};

//------------------------------------------------------------------------------------------------
// Input messages - what a window received, in order, for UI and text input. Each message sets
// the fields its type lists, and Type, Modifiers, and Time on every message.
//------------------------------------------------------------------------------------------------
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
CANVAS_ENUM_FLAG_OPERATORS(ModifierKeys)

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

//------------------------------------------------------------------------------------------------
// Raw input interface - keyboard, mouse delta, buttons, and scroll.
// CreatePlatformWindow creates it bound to a window. Neither interface holds a public
// reference to the other.
//------------------------------------------------------------------------------------------------
struct XRawInput : public Gem::XGeneric
{
    GEM_INTERFACE_DECLARE(XRawInput, 0x229889BC75D1B115);

    // Latches the input received since the previous Update into the state the queries read:
    // key and button levels and edges, and the mouse delta. The bound window's
    // XWindow::PumpMessages calls it after it dispatches events.
    GEMMETHOD_(void, Update)() = 0;

    // Clears all key and button state (e.g. after an unexpected focus loss).
    GEMMETHOD_(void, ClearState)() = 0;

    // Keyboard - level query (held) and edge queries (valid for one frame after Update).
    GEMMETHOD_(bool, IsKeyDown)(Key key) = 0;
    GEMMETHOD_(bool, IsKeyPressed)(Key key) = 0;   // went down this frame
    GEMMETHOD_(bool, IsKeyReleased)(Key key) = 0;  // went up this frame

    // Accumulated mouse delta since the last Update call.
    GEMMETHOD_(void, GetMouseDelta)(float& dx, float& dy) = 0;

    // Mouse buttons - level query (held) and edge queries (valid for one frame after Update).
    GEMMETHOD_(bool, IsMouseButtonDown)(MouseButton button) = 0;
    GEMMETHOD_(bool, IsMouseButtonPressed)(MouseButton button) = 0;
    GEMMETHOD_(bool, IsMouseButtonReleased)(MouseButton button) = 0;

    // Scroll wheel - returns accumulated ticks and zeroes the counter.
    GEMMETHOD_(int, ConsumeScrollDelta)() = 0;
};

//------------------------------------------------------------------------------------------------
// Platform window - window lifecycle and exclusive (relative) mouse capture.
//------------------------------------------------------------------------------------------------
struct XWindow : public Gem::XGeneric
{
    GEM_INTERFACE_DECLARE(XWindow, 0x581BE7138440BA20);

    // Windows are created hidden. Show displays the window.
    GEMMETHOD_(void, Show)() = 0;

    // The native window handle, for XGfxRenderQueue::CreateSwapChain.
    GEMMETHOD_(Canvas::NativeWindow, GetNativeWindow)() = 0;

    // Returns true when this window is the foreground window.
    GEMMETHOD_(bool, HasFocus)() = 0;

    // Dispatches pending window events, then latches the input messages this window received
    // since its previous PumpMessages, and, when a raw-input object was bound at creation time,
    // calls XRawInput::Update. Pumping any window dispatches every window's events; each window
    // latches only its own, so an app pumps every open window once per frame.
    // Returns false once the user has asked to close the window.
    GEMMETHOD_(bool, PumpMessages)() = 0;

    // The input messages latched by the last PumpMessages, in the order they arrived. The array
    // is valid until the next PumpMessages. Reading consumes nothing.
    GEMMETHOD_(void, GetInputMessages)(const InputMessage** ppMessages, uint32_t* pCount) = 0;

    // Exclusive (relative) mouse capture: hides the cursor, keeps it inside the window, and
    // reports motion through XRawInput::GetMouseDelta. Suitable for any interaction that wants
    // unbounded mouse motion (first-person cameras, orbit/pan cameras, modal drag, painting
    // tools, etc.) - the mechanism itself is policy-free. Capture is released when the window
    // loses focus.
    GEMMETHOD_(void, SetMouseCaptured)(bool captured) = 0;
    GEMMETHOD_(bool, IsMouseCaptured)() = 0;

    // Resizes the window so its client area matches the requested dimensions. While the
    // window is fullscreen, the size applies when it leaves fullscreen.
    GEMMETHOD_(void, SetWindowSize)(int width, int height) = 0;

    // Returns the current client-area size in pixels.
    GEMMETHOD_(void, GetClientSize)(int& width, int& height) = 0;

    // Toggles borderless-fullscreen mode. Entering fullscreen covers the monitor the window is
    // on; leaving restores the previous size and position.
    GEMMETHOD_(void, SetFullscreen)(bool fullscreen) = 0;
    GEMMETHOD_(bool, IsFullscreen)() = 0;
};

//------------------------------------------------------------------------------------------------
// CreatePlatformWindow - creates a window, and with ppInput a raw-input object bound to it.
// The two are wired privately; neither public interface exposes the other, and both must
// remain alive together. Without ppInput the window has no raw input, as suits a window whose
// input is all UI.
//------------------------------------------------------------------------------------------------
Gem::Result CreatePlatformWindow(const WindowDesc& desc, XWindow** ppWindow, XRawInput** ppInput = nullptr);

} // namespace Canvas::Platform

