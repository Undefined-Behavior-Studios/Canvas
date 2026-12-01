#include "pch.h"
#include "CanvasGfx.h"
#include "AppWindow.h"
#include "RawInput.h"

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

} // namespace

//---------------------------------------------------------------------------------------------
// CAppWindow
//---------------------------------------------------------------------------------------------

CAppWindow::CAppWindow(const AppWindowDesc& desc, CRawInput* pRawInput)
    : m_Desc(desc), m_pRawInput(pRawInput)
{}

void CAppWindow::Initialize()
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

GEMMETHODIMP_(void) CAppWindow::Show()
{
    m_pWindow->Show();
}

GEMMETHODIMP_(Canvas::NativeWindow) CAppWindow::GetNativeWindow()
{
    Canvas::NativeWindow window{};
    window.Kind = Canvas::NativeWindowKind::Win32;
    window.Win32.hWnd = m_pWindow ? m_pWindow->GetNativeWindow().win32.hWnd : nullptr;
    return window;
}

GEMMETHODIMP_(bool) CAppWindow::HasFocus()
{
    return m_pWindow && m_pWindow->HasFocus();
}

GEMMETHODIMP_(bool) CAppWindow::PumpMessages()
{
    if (!m_pWindow)
        return false;

    m_pDisplay->PumpEvents();

    if (m_pRawInput)
        m_pRawInput->Update();

    return !m_CloseRequested;
}

GEMMETHODIMP_(void) CAppWindow::SetMouseCaptured(bool captured)
{
    if (m_pWindow)
        m_pWindow->SetMouseCaptured(captured);
}

GEMMETHODIMP_(bool) CAppWindow::IsMouseCaptured()
{
    return m_pWindow && m_pWindow->IsMouseCaptured();
}

GEMMETHODIMP_(void) CAppWindow::SetWindowSize(int width, int height)
{
    if (m_pWindow && width > 0 && height > 0)
        m_pWindow->SetClientSize(width, height);
}

GEMMETHODIMP_(void) CAppWindow::GetClientSize(int& width, int& height)
{
    width = 0;
    height = 0;
    if (m_pWindow)
        m_pWindow->GetClientSize(width, height);
}

GEMMETHODIMP_(void) CAppWindow::SetFullscreen(bool fullscreen)
{
    if (m_pWindow)
        m_pWindow->SetFullscreen(fullscreen);
}

GEMMETHODIMP_(bool) CAppWindow::IsFullscreen()
{
    return m_pWindow && m_pWindow->IsFullscreen();
}

//---------------------------------------------------------------------------------------------
// Casement::IWindowEvents
//---------------------------------------------------------------------------------------------

void CAppWindow::OnCloseRequested(Casement::CWindow&)
{
    m_CloseRequested = true;
}

void CAppWindow::OnFocusChanged(Casement::CWindow& window, bool focused)
{
    // Casement pauses capture while the window lacks focus. Canvas releases it instead, so the
    // application decides when to capture again and the click that returns focus is an ordinary
    // click. Held keys and buttons are dropped, since their releases go to the other window.
    if (!focused)
    {
        window.SetMouseCaptured(false);
        if (m_pRawInput)
            m_pRawInput->ClearState();
    }
}

void CAppWindow::OnKey(Casement::CWindow&, Casement::Key key, bool pressed, bool /*repeat*/)
{
    if (m_pRawInput)
        m_pRawInput->OnKey(key, pressed);
}

void CAppWindow::OnMouseDelta(Casement::CWindow&, double dx, double dy)
{
    if (m_pRawInput)
        m_pRawInput->OnMouseDelta(dx, dy);
}

void CAppWindow::OnMouseButton(Casement::CWindow&, Casement::MouseButton button, bool pressed)
{
    if (m_pRawInput)
        m_pRawInput->OnMouseButton(button, pressed);
}

void CAppWindow::OnMouseWheel(Casement::CWindow&, double /*dx*/, double dy)
{
    if (m_pRawInput)
        m_pRawInput->OnMouseWheel(dy);
}

//---------------------------------------------------------------------------------------------
// Factories
//---------------------------------------------------------------------------------------------

Gem::Result CreatePlatformWindow(const AppWindowDesc& desc, XAppWindow** ppWindow, XRawInput** ppInput)
{
    if (!ppWindow || !ppInput) return Gem::Result::BadPointer;

    Gem::TGemPtr<CRawInput> pRawInput;
    Gem::Result hr = Gem::TGenericImpl<CRawInput>::Create(&pRawInput);
    if (Gem::Failed(hr)) return hr;

    Gem::TGemPtr<CAppWindow> pWindow;
    hr = Gem::TGenericImpl<CAppWindow>::Create(&pWindow, desc, pRawInput.Get());
    if (Gem::Failed(hr)) return hr;

    hr = pWindow->QueryInterface(ppWindow);
    if (Gem::Failed(hr)) return hr;

    return pRawInput->QueryInterface(ppInput);
}

Gem::Result CreateAppWindow(const AppWindowDesc& desc, XAppWindow** ppWindow)
{
    if (!ppWindow) return Gem::Result::BadPointer;
    Gem::TGemPtr<CAppWindow> pImpl;
    Gem::Result hr = Gem::TGenericImpl<CAppWindow>::Create(&pImpl, desc);
    if (Gem::Failed(hr)) return hr;
    return pImpl->QueryInterface(ppWindow);
}

} // namespace Canvas::Platform
