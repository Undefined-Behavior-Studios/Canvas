#pragma once
#include "CanvasPlatform.h"
#include "RawInput.h"
#include <Casement/Casement.h>
#include <memory>

namespace Canvas::Platform {

class CAppWindow : public XAppWindow, private Casement::IWindowEvents
{
public:
    explicit CAppWindow(const AppWindowDesc& desc, CRawInput* pRawInput = nullptr);

    void Initialize();
    void Uninitialize() {}

    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XAppWindow)
    END_GEM_INTERFACE_MAP()

    GEMMETHOD_(void, Show)() final;
    GEMMETHOD_(Canvas::NativeWindow, GetNativeWindow)() final;
    GEMMETHOD_(bool, HasFocus)() final;
    GEMMETHOD_(bool, PumpMessages)() final;
    GEMMETHOD_(void, SetMouseCaptured)(bool captured) final;
    GEMMETHOD_(bool, IsMouseCaptured)() final;
    GEMMETHOD_(void, SetWindowSize)(int width, int height) final;
    GEMMETHOD_(void, GetClientSize)(int& width, int& height) final;
    GEMMETHOD_(void, SetFullscreen)(bool fullscreen) final;
    GEMMETHOD_(bool, IsFullscreen)() final;

private:
    // Casement::IWindowEvents
    void OnCloseRequested(Casement::CWindow&) override;
    void OnFocusChanged(Casement::CWindow&, bool focused) override;
    void OnKey(Casement::CWindow&, Casement::Key key, bool pressed, bool repeat) override;
    void OnMouseDelta(Casement::CWindow&, double dx, double dy) override;
    void OnMouseButton(Casement::CWindow&, Casement::MouseButton button, bool pressed) override;
    void OnMouseWheel(Casement::CWindow&, double dx, double dy) override;

    AppWindowDesc                       m_Desc;
    Gem::TGemPtr<CRawInput>             m_pRawInput;
    std::shared_ptr<Casement::CDisplay> m_pDisplay;     // Shared by every window in the process
    std::unique_ptr<Casement::CWindow>  m_pWindow;      // Declared after m_pDisplay, which must outlive it
    bool                                m_CloseRequested = false;
};

} // namespace Canvas::Platform
