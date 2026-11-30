#include "pch.h"
#include "RawInput.h"
#include <array>
#include <cstring>

namespace Canvas::Platform::Win32 {

namespace {

// Indexed by MouseButton.
const struct { USHORT downFlag; USHORT upFlag; } kBtnFlags[] =
{
    { RI_MOUSE_BUTTON_1_DOWN, RI_MOUSE_BUTTON_1_UP },
    { RI_MOUSE_BUTTON_2_DOWN, RI_MOUSE_BUTTON_2_UP },
    { RI_MOUSE_BUTTON_3_DOWN, RI_MOUSE_BUTTON_3_UP },
    { RI_MOUSE_BUTTON_4_DOWN, RI_MOUSE_BUTTON_4_UP },
    { RI_MOUSE_BUTTON_5_DOWN, RI_MOUSE_BUTTON_5_UP },
};
static_assert(std::size(kBtnFlags) == static_cast<size_t>(MouseButton::Count));

// Scan code set 1 without the E0 prefix.
constexpr std::array<Key, 0x59> kBaseScanCodes =
{
    Key::Unknown,       Key::Escape,        Key::Num1,          Key::Num2,          // 0x00
    Key::Num3,          Key::Num4,          Key::Num5,          Key::Num6,
    Key::Num7,          Key::Num8,          Key::Num9,          Key::Num0,          // 0x08
    Key::Minus,         Key::Equal,         Key::Backspace,     Key::Tab,
    Key::Q,             Key::W,             Key::E,             Key::R,             // 0x10
    Key::T,             Key::Y,             Key::U,             Key::I,
    Key::O,             Key::P,             Key::LeftBracket,   Key::RightBracket,  // 0x18
    Key::Enter,         Key::LeftCtrl,      Key::A,             Key::S,
    Key::D,             Key::F,             Key::G,             Key::H,             // 0x20
    Key::J,             Key::K,             Key::L,             Key::Semicolon,
    Key::Apostrophe,    Key::Grave,         Key::LeftShift,     Key::Backslash,     // 0x28
    Key::Z,             Key::X,             Key::C,             Key::V,
    Key::B,             Key::N,             Key::M,             Key::Comma,         // 0x30
    Key::Period,        Key::Slash,         Key::RightShift,    Key::KeypadMultiply,
    Key::LeftAlt,       Key::Space,         Key::CapsLock,      Key::F1,            // 0x38
    Key::F2,            Key::F3,            Key::F4,            Key::F5,
    Key::F6,            Key::F7,            Key::F8,            Key::F9,            // 0x40
    Key::F10,           Key::NumLock,       Key::ScrollLock,    Key::Keypad7,
    Key::Keypad8,       Key::Keypad9,       Key::KeypadSubtract,Key::Keypad4,       // 0x48
    Key::Keypad5,       Key::Keypad6,       Key::KeypadAdd,     Key::Keypad1,
    Key::Keypad2,       Key::Keypad3,       Key::Keypad0,       Key::KeypadDecimal, // 0x50
    Key::Unknown,       Key::Unknown,       Key::Unknown,       Key::F11,
    Key::F12,                                                                       // 0x58
};

// Scan code set 1 with the E0 prefix.
Key KeyFromExtendedScanCode(USHORT scanCode)
{
    switch (scanCode)
    {
    case 0x1C: return Key::KeypadEnter;
    case 0x1D: return Key::RightCtrl;
    case 0x35: return Key::KeypadDivide;
    case 0x37: return Key::PrintScreen;
    case 0x38: return Key::RightAlt;
    case 0x47: return Key::Home;
    case 0x48: return Key::Up;
    case 0x49: return Key::PageUp;
    case 0x4B: return Key::Left;
    case 0x4D: return Key::Right;
    case 0x4F: return Key::End;
    case 0x50: return Key::Down;
    case 0x51: return Key::PageDown;
    case 0x52: return Key::Insert;
    case 0x53: return Key::Delete;
    case 0x5B: return Key::LeftSuper;
    case 0x5C: return Key::RightSuper;
    case 0x5D: return Key::Menu;
    default:   return Key::Unknown;
    }
}

Key KeyFromRawKeyboard(const RAWKEYBOARD& kb)
{
    // 0xFF marks the fake Shift presses Windows inserts around extended keys while NumLock is on.
    if (kb.VKey == 0xFF || kb.MakeCode == KEYBOARD_OVERRUN_MAKE_CODE)
        return Key::Unknown;

    // Pause arrives as an E1 sequence that starts with the Ctrl scan code, and NumLock shares
    // Pause's 0x45, so the virtual key identifies both.
    if (kb.VKey == VK_PAUSE)
        return Key::Pause;
    if (kb.VKey == VK_NUMLOCK)
        return Key::NumLock;

    if (kb.Flags & RI_KEY_E0)
        return KeyFromExtendedScanCode(kb.MakeCode);
    return kb.MakeCode < kBaseScanCodes.size() ? kBaseScanCodes[kb.MakeCode] : Key::Unknown;
}

bool InRange(Key key)
{
    return static_cast<size_t>(key) < static_cast<size_t>(Key::Count);
}

bool InRange(MouseButton button)
{
    return static_cast<size_t>(button) < static_cast<size_t>(MouseButton::Count);
}

} // namespace

GEMMETHODIMP_(void) CRawInput::Update()
{
    memcpy(m_KeyPrev, m_KeyCurrent, sizeof(m_KeyCurrent));
    memcpy(m_BtnPrev, m_BtnCurrent, sizeof(m_BtnCurrent));
    m_MouseDX       = 0.0f;
    m_MouseDY       = 0.0f;
    m_HasLastAbsPos = false;  // reset per-frame baseline for the local absolute (tablet) path

    // Track RDP connect/disconnect so the absolute path can switch strategies.
    m_IsRemoteSession = ::GetSystemMetrics(SM_REMOTESESSION) != 0;
}

GEMMETHODIMP_(void) CRawInput::ClearState()
{
    memset(m_KeyCurrent, 0, sizeof(m_KeyCurrent));
    memset(m_KeyPrev,    0, sizeof(m_KeyPrev));
    memset(m_BtnCurrent, 0, sizeof(m_BtnCurrent));
    memset(m_BtnPrev,    0, sizeof(m_BtnPrev));
    m_MouseDX       = 0.0f;
    m_MouseDY       = 0.0f;
    m_HasLastAbsPos = false;
    m_HasRawPos     = false;
    m_ScrollDelta   = 0;
}

void CRawInput::WarpToWindowCentre(HWND hwnd)
{
    RECT rc;
    if (!::GetClientRect(hwnd, &rc))
        return;

    // Alternate the target X by a pixel each warp.  RDP coalesces SetCursorPos
    // calls and ignores a warp whose target equals the previous one, so the
    // target must keep changing.
    POINT c{ (rc.left + rc.right) / 2 + m_Wobble, (rc.top + rc.bottom) / 2 };
    ::ClientToScreen(hwnd, &c);

    // Triple-call with a 1px jog for the same anti-coalescing reason.
    ::SetCursorPos(c.x, c.y);
    ::SetCursorPos(c.x + 1, c.y);
    ::SetCursorPos(c.x, c.y);

    m_Wobble = (m_Wobble == 0) ? 1 : 0;
}

void CRawInput::ProcessRawInput(HWND hwnd, WPARAM /*wParam*/, LPARAM lParam)
{
    UINT dwSize = sizeof(RAWINPUT);
    alignas(RAWINPUT) BYTE buffer[sizeof(RAWINPUT)];
    HRAWINPUT hRaw = reinterpret_cast<HRAWINPUT>(lParam);
    if (::GetRawInputData(hRaw, RID_INPUT, buffer, &dwSize, sizeof(RAWINPUTHEADER)) == UINT(-1))
        return;

    const auto* raw = reinterpret_cast<const RAWINPUT*>(buffer);

    if (raw->header.dwType == RIM_TYPEMOUSE)
    {
        const RAWMOUSE& mouse = raw->data.mouse;

        if (mouse.usFlags & MOUSE_MOVE_ABSOLUTE)
        {
            const bool virtualDesktop = (mouse.usFlags & MOUSE_VIRTUAL_DESKTOP) != 0;
            const int  screenW = ::GetSystemMetrics(virtualDesktop ? SM_CXVIRTUALSCREEN : SM_CXSCREEN);
            const int  screenH = ::GetSystemMetrics(virtualDesktop ? SM_CYVIRTUALSCREEN : SM_CYSCREEN);

            if (m_IsRemoteSession && hwnd)
            {
                // Over RDP the mouse arrives as an absolute virtual-desktop
                // position rather than a relative delta, so a plain centre-warp
                // is fought by the OS: it clamps the cursor to the desktop edge
                // and (because the captured cursor is hidden) the warp may be a
                // no-op.  Mirror SDL's relative-mode-over-RDP handling: difference
                // against a persistent baseline, and when the cursor nears a
                // screen edge recentre it instead of emitting motion.  See
                // README.md "Remote Desktop" section.
                const int x = static_cast<int>((mouse.lLastX / 65535.0f) * screenW);
                const int y = static_cast<int>((mouse.lLastY / 65535.0f) * screenH);

                if (!m_HasRawPos)
                {
                    m_LastRawX  = x;
                    m_LastRawY  = y;
                    m_HasRawPos = true;
                }

                const int relX = x - m_LastRawX;
                const int relY = y - m_LastRawY;

                const float fx = (screenW > 0) ? static_cast<float>(x) / screenW : 0.5f;
                const float fy = (screenH > 0) ? static_cast<float>(y) / screenH : 0.5f;

                // Recentre when the cursor approaches any screen edge.  y < 32
                // also catches the RDP connection/title bar strip at the top of
                // the remote desktop.
                const bool nearEdge =
                    fx <= 0.01f || fx >= 0.99f ||
                    fy <= 0.01f || fy >= 0.99f ||
                    y < 32;

                if (nearEdge)
                {
                    WarpToWindowCentre(hwnd);
                }
                else
                {
                    // Reject the large jump produced by a warp (the next sample
                    // lands far from the pre-warp edge position).  Genuine motion
                    // is always far below this threshold.
                    const int maxMotion = (screenH > 0) ? screenH / 6 : 256;
                    if (relX > -maxMotion && relX < maxMotion &&
                        relY > -maxMotion && relY < maxMotion)
                    {
                        m_MouseDX += static_cast<float>(relX);
                        m_MouseDY += static_cast<float>(relY);
                    }
                }

                m_LastRawX = x;
                m_LastRawY = y;
            }
            else
            {
                // Local absolute device (e.g. tablet/touch digitizer): difference
                // within the frame against the per-frame baseline.
                const float absX = (mouse.lLastX / 65535.0f) * screenW;
                const float absY = (mouse.lLastY / 65535.0f) * screenH;
                if (m_HasLastAbsPos)
                {
                    m_MouseDX += absX - m_LastAbsX;
                    m_MouseDY += absY - m_LastAbsY;
                }
                m_LastAbsX      = absX;
                m_LastAbsY      = absY;
                m_HasLastAbsPos = true;
            }
        }
        else
        {
            m_MouseDX += static_cast<float>(mouse.lLastX);
            m_MouseDY += static_cast<float>(mouse.lLastY);
        }

        for (size_t i = 0; i < ButtonCount; ++i)
        {
            if (mouse.usButtonFlags & kBtnFlags[i].downFlag) m_BtnCurrent[i] = true;
            if (mouse.usButtonFlags & kBtnFlags[i].upFlag)   m_BtnCurrent[i] = false;
        }

        if (mouse.usButtonFlags & RI_MOUSE_WHEEL)
            m_ScrollDelta += static_cast<SHORT>(mouse.usButtonData) / WHEEL_DELTA;
    }
    else if (raw->header.dwType == RIM_TYPEKEYBOARD)
    {
        const RAWKEYBOARD& kb = raw->data.keyboard;
        const Key key = KeyFromRawKeyboard(kb);
        if (key != Key::Unknown)
            m_KeyCurrent[static_cast<size_t>(key)] = !(kb.Flags & RI_KEY_BREAK);
    }
}

GEMMETHODIMP_(bool) CRawInput::IsKeyDown(Key key)
{
    const size_t i = static_cast<size_t>(key);
    return InRange(key) && m_KeyCurrent[i];
}

GEMMETHODIMP_(bool) CRawInput::IsKeyPressed(Key key)
{
    const size_t i = static_cast<size_t>(key);
    return InRange(key) && m_KeyCurrent[i] && !m_KeyPrev[i];
}

GEMMETHODIMP_(bool) CRawInput::IsKeyReleased(Key key)
{
    const size_t i = static_cast<size_t>(key);
    return InRange(key) && !m_KeyCurrent[i] && m_KeyPrev[i];
}

GEMMETHODIMP_(void) CRawInput::GetMouseDelta(float& dx, float& dy)
{
    dx = m_MouseDX;
    dy = m_MouseDY;
}

GEMMETHODIMP_(bool) CRawInput::IsMouseButtonDown(MouseButton button)
{
    const size_t i = static_cast<size_t>(button);
    return InRange(button) && m_BtnCurrent[i];
}

GEMMETHODIMP_(bool) CRawInput::IsMouseButtonPressed(MouseButton button)
{
    const size_t i = static_cast<size_t>(button);
    return InRange(button) && m_BtnCurrent[i] && !m_BtnPrev[i];
}

GEMMETHODIMP_(bool) CRawInput::IsMouseButtonReleased(MouseButton button)
{
    const size_t i = static_cast<size_t>(button);
    return InRange(button) && !m_BtnCurrent[i] && m_BtnPrev[i];
}

GEMMETHODIMP_(int) CRawInput::ConsumeScrollDelta()
{
    int v = m_ScrollDelta;
    m_ScrollDelta = 0;
    return v;
}

} // namespace Canvas::Platform::Win32
