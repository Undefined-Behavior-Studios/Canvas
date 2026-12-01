#pragma once
#include "CanvasPlatform.h"
#include <Casement/Casement.h>

namespace Canvas::Platform {

//---------------------------------------------------------------------------------------------
// CRawInput - per-frame input state built from a Casement window's events. Events update the
// live state, and Update latches it into the frame state the queries read. Every window shares
// one display, so another window's pump can deliver this window's events; latching makes the
// frame independent of which window pumps first.
//---------------------------------------------------------------------------------------------
class CRawInput : public XRawInput
{
public:
    CRawInput() = default;

    void Initialize() {}
    void Uninitialize() {}

    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XRawInput)
    END_GEM_INTERFACE_MAP()

    GEMMETHOD_(void, Update)() final;
    GEMMETHOD_(void, ClearState)() final;
    GEMMETHOD_(bool, IsKeyDown)(Key key) final;
    GEMMETHOD_(bool, IsKeyPressed)(Key key) final;
    GEMMETHOD_(bool, IsKeyReleased)(Key key) final;
    GEMMETHOD_(void, GetMouseDelta)(float& dx, float& dy) final;
    GEMMETHOD_(bool, IsMouseButtonDown)(MouseButton button) final;
    GEMMETHOD_(bool, IsMouseButtonPressed)(MouseButton button) final;
    GEMMETHOD_(bool, IsMouseButtonReleased)(MouseButton button) final;
    GEMMETHOD_(int, ConsumeScrollDelta)() final;

    void OnKey(Casement::Key key, bool pressed);
    void OnMouseButton(Casement::MouseButton button, bool pressed);
    void OnMouseDelta(double dx, double dy);
    void OnMouseWheel(double dy);

private:
    static constexpr size_t KeyCount = static_cast<size_t>(Key::Count);
    static constexpr size_t ButtonCount = static_cast<size_t>(MouseButton::Count);

    // Live state, updated by events.
    double m_PendingDX = 0.0;
    double m_PendingDY = 0.0;
    bool   m_KeyLive[KeyCount]{};
    bool   m_BtnLive[ButtonCount]{};

    // Frame state, latched by Update.
    float  m_MouseDX = 0.0f;
    float  m_MouseDY = 0.0f;
    bool   m_KeyCurrent[KeyCount]{};
    bool   m_KeyPrev[KeyCount]{};
    bool   m_BtnCurrent[ButtonCount]{};
    bool   m_BtnPrev[ButtonCount]{};

    double m_Scroll  = 0.0;     // Notches; fractions carry over for high-resolution wheels
};

} // namespace Canvas::Platform
