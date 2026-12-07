#include "pch.h"
#include "CanvasGfx.h"
#include "Window.h"
#include "RawInput.h"
#include <chrono>

namespace Canvas::Platform {

namespace {

// Casement allows one display per process, which every window shares. It closes when the last
// window that uses it is released.
std::shared_ptr<Casement::CDisplay> AcquireDisplay()
{
    static std::weak_ptr<Casement::CDisplay> s_Display;
    std::shared_ptr<Casement::CDisplay> pDisplay = s_Display.lock();
    if (!pDisplay)
    {
        pDisplay = Casement::CDisplay::Create();
        s_Display = pDisplay;
    }
    return pDisplay;
}

// The index of a modifier key in CWindow::m_ModifierDown, or -1 for any other key.
int ModifierIndex(Key key)
{
    switch (key)
    {
    case Key::LeftShift:    return 0;
    case Key::RightShift:   return 1;
    case Key::LeftCtrl:     return 2;
    case Key::RightCtrl:    return 3;
    case Key::LeftAlt:      return 4;
    case Key::RightAlt:     return 5;
    default:                return -1;
    }
}

uint64_t NowMilliseconds()
{
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}

} // namespace

//---------------------------------------------------------------------------------------------
// CWindow
//---------------------------------------------------------------------------------------------

CWindow::CWindow(const WindowDesc& desc, CRawInput* pRawInput)
    : m_Desc(desc), m_pRawInput(pRawInput)
{}

void CWindow::Initialize()
{
    Casement::WindowDesc desc;
    desc.title  = m_Desc.Title ? m_Desc.Title : "";
    desc.width  = m_Desc.Width;
    desc.height = m_Desc.Height;

    // Creation catches a GemError and returns its result.
    try
    {
        m_pDisplay = AcquireDisplay();
        m_pWindow  = m_pDisplay->OpenWindow(desc, this);
    }
    catch (const Casement::Error&)
    {
        throw Gem::GemError(Gem::Result::Fail);
    }
}

GEMMETHODIMP_(void) CWindow::Show()
{
    m_pWindow->Show();
}

GEMMETHODIMP_(Canvas::NativeWindow) CWindow::GetNativeWindow()
{
    Canvas::NativeWindow window{};
    window.Kind = Canvas::NativeWindowKind::Win32;
    window.Win32.hWnd = m_pWindow ? m_pWindow->GetNativeWindow().win32.hWnd : nullptr;
    return window;
}

GEMMETHODIMP_(bool) CWindow::HasFocus()
{
    return m_pWindow && m_pWindow->HasFocus();
}

GEMMETHODIMP_(bool) CWindow::PumpMessages()
{
    if (!m_pWindow)
        return false;

    m_pDisplay->PumpEvents();

    m_LatchedMessages.swap(m_Messages);
    m_Messages.clear();

    if (m_pRawInput)
        m_pRawInput->Update();

    return !m_CloseRequested;
}

GEMMETHODIMP_(void) CWindow::GetInputMessages(const InputMessage** ppMessages, uint32_t* pCount)
{
    if (ppMessages)
        *ppMessages = m_LatchedMessages.data();
    if (pCount)
        *pCount = static_cast<uint32_t>(m_LatchedMessages.size());
}

GEMMETHODIMP_(void) CWindow::SetMouseCaptured(bool captured)
{
    if (!m_pWindow)
        return;

    // The pointer stops moving over the client area while captured.
    const bool begins = captured && !m_pWindow->IsMouseCaptured();
    if (m_pWindow->SetMouseCaptured(captured) && begins)
    {
        InputMessage message{};
        message.Type = InputMessageType::PointerLeave;
        Record(message);
    }
}

GEMMETHODIMP_(bool) CWindow::IsMouseCaptured()
{
    return m_pWindow && m_pWindow->IsMouseCaptured();
}

GEMMETHODIMP_(void) CWindow::SetWindowSize(int width, int height)
{
    if (m_pWindow && width > 0 && height > 0)
        m_pWindow->SetClientSize(width, height);
}

GEMMETHODIMP_(void) CWindow::GetClientSize(int& width, int& height)
{
    width = 0;
    height = 0;
    if (m_pWindow)
        m_pWindow->GetClientSize(width, height);
}

GEMMETHODIMP_(void) CWindow::SetFullscreen(bool fullscreen)
{
    if (m_pWindow)
        m_pWindow->SetFullscreen(fullscreen);
}

GEMMETHODIMP_(bool) CWindow::IsFullscreen()
{
    return m_pWindow && m_pWindow->IsFullscreen();
}

//---------------------------------------------------------------------------------------------
// Casement::IWindowEvents
//---------------------------------------------------------------------------------------------

void CWindow::OnCloseRequested(Casement::CWindow&)
{
    m_CloseRequested = true;
}

void CWindow::OnFocusChanged(Casement::CWindow& window, bool focused)
{
    // Casement pauses capture while the window lacks focus. Canvas releases it instead, so the
    // application decides when to capture again and the click that returns focus is an ordinary
    // click. Held keys and buttons are dropped, since their releases go to the other window.
    InputMessage message{};
    message.Type = focused ? InputMessageType::FocusGained : InputMessageType::FocusLost;
    Record(message);

    if (!focused)
    {
        window.SetMouseCaptured(false);
        if (m_pRawInput)
            m_pRawInput->ClearState();
        for (bool& down : m_ModifierDown)
            down = false;
    }
}

void CWindow::OnKey(Casement::CWindow&, Casement::Key key, bool pressed, bool repeat)
{
    if (m_pRawInput)
        m_pRawInput->OnKey(key, pressed);

    if (key == Casement::Key::Unknown)
        return;

    // Canvas and Casement list keys in the same order (see RawInput.cpp).
    const Key canvasKey = static_cast<Key>(key);
    const int modifier = ModifierIndex(canvasKey);
    if (modifier >= 0)
        m_ModifierDown[modifier] = pressed;

    InputMessage message{};
    message.Type = pressed ? InputMessageType::KeyDown : InputMessageType::KeyUp;
    message.Key = canvasKey;
    message.Repeat = repeat;
    Record(message);
}

void CWindow::OnMouseMove(Casement::CWindow&, double x, double y)
{
    m_PointerX = static_cast<float>(x);
    m_PointerY = static_cast<float>(y);

    InputMessage message{};
    message.Type = InputMessageType::PointerMove;
    message.X = m_PointerX;
    message.Y = m_PointerY;
    Record(message);
}

void CWindow::OnMouseDelta(Casement::CWindow&, double dx, double dy)
{
    if (m_pRawInput)
        m_pRawInput->OnMouseDelta(dx, dy);
}

void CWindow::OnMouseButton(Casement::CWindow&, Casement::MouseButton button, bool pressed)
{
    if (m_pRawInput)
        m_pRawInput->OnMouseButton(button, pressed);

    InputMessage message{};
    message.Type = pressed ? InputMessageType::ButtonDown : InputMessageType::ButtonUp;
    message.X = m_PointerX;
    message.Y = m_PointerY;
    message.Button = static_cast<MouseButton>(button);
    Record(message);
}

void CWindow::OnMouseWheel(Casement::CWindow&, double dx, double dy)
{
    if (m_pRawInput)
        m_pRawInput->OnMouseWheel(dy);

    InputMessage message{};
    message.Type = InputMessageType::Wheel;
    message.X = m_PointerX;
    message.Y = m_PointerY;
    message.DeltaX = static_cast<float>(dx);
    message.DeltaY = static_cast<float>(dy);
    Record(message);
}

void CWindow::Record(InputMessage message)
{
    message.Modifiers = HeldModifiers();
    message.Time = NowMilliseconds();

    // Called from the window procedure, which an exception must not cross. Out of memory, the
    // message is dropped.
    try
    {
        m_Messages.push_back(message);
    }
    catch (const std::bad_alloc&)
    {
    }
}

ModifierKeys CWindow::HeldModifiers() const
{
    ModifierKeys modifiers = ModifierKeys::None;
    if (m_ModifierDown[0] || m_ModifierDown[1])
        modifiers |= ModifierKeys::Shift;
    if (m_ModifierDown[2] || m_ModifierDown[3])
        modifiers |= ModifierKeys::Ctrl;
    if (m_ModifierDown[4] || m_ModifierDown[5])
        modifiers |= ModifierKeys::Alt;
    return modifiers;
}

//---------------------------------------------------------------------------------------------
// Factories
//---------------------------------------------------------------------------------------------

Gem::Result CreatePlatformWindow(const WindowDesc& desc, XWindow** ppWindow, XRawInput** ppInput)
{
    if (ppInput)
        *ppInput = nullptr;
    if (!ppWindow)
        return Gem::Result::BadPointer;
    *ppWindow = nullptr;

    Gem::TGemPtr<CRawInput> pRawInput;
    if (ppInput)
    {
        Gem::Result result = Gem::TGenericImpl<CRawInput>::Create(&pRawInput);
        if (Gem::Failed(result))
            return result;
    }

    Gem::TGemPtr<CWindow> pWindow;
    Gem::Result result = Gem::TGenericImpl<CWindow>::Create(&pWindow, desc, pRawInput.Get());
    if (Gem::Failed(result))
        return result;

    *ppWindow = pWindow.Detach();
    if (ppInput)
        *ppInput = pRawInput.Detach();
    return Gem::Result::Success;
}

} // namespace Canvas::Platform
