#pragma once
#include "CanvasPlatform.h"
#include "RawInput.h"
#include <Casement/Casement.h>
#include <memory>
#include <vector>

namespace Canvas::Platform {

class CWindow : public XWindow, private Casement::IWindowEvents
{
public:
    explicit CWindow(const WindowDesc& desc, CRawInput* pRawInput = nullptr);

    void Initialize();
    void Uninitialize() {}

    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XWindow)
    END_GEM_INTERFACE_MAP()

    GEMMETHOD_(void, Show)() final;
    GEMMETHOD_(Canvas::NativeWindow, GetNativeWindow)() final;
    GEMMETHOD_(bool, HasFocus)() final;
    GEMMETHOD_(bool, PumpMessages)() final;
    GEMMETHOD_(void, GetInputMessages)(const InputMessage** ppMessages, uint32_t* pCount) final;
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
    void OnMouseMove(Casement::CWindow&, double x, double y) override;
    void OnMouseDelta(Casement::CWindow&, double dx, double dy) override;
    void OnMouseButton(Casement::CWindow&, Casement::MouseButton button, bool pressed) override;
    void OnMouseWheel(Casement::CWindow&, double dx, double dy) override;

    // Queues message with the held modifiers and the time.
    void Record(InputMessage message);
    ModifierKeys HeldModifiers() const;

    WindowDesc                          m_Desc;
    Gem::TGemPtr<CRawInput>             m_pRawInput;
    std::shared_ptr<Casement::CDisplay> m_pDisplay;     // Shared by every window in the process
    std::unique_ptr<Casement::CWindow>  m_pWindow;      // Declared after m_pDisplay, which must outlive it
    bool                                m_CloseRequested = false;

    // Input messages received since the last PumpMessages, and those it latched.
    std::vector<InputMessage>           m_Messages;
    std::vector<InputMessage>           m_LatchedMessages;

    float                               m_PointerX = 0.0f;  // Last pointer position
    float                               m_PointerY = 0.0f;
    bool                                m_ModifierDown[6]{};    // Indexed by ModifierIndex
};

} // namespace Canvas::Platform
