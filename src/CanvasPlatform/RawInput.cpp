#include "pch.h"
#include "RawInput.h"
#include <cmath>
#include <cstring>

namespace Canvas::Platform {

namespace {

// Canvas and Casement list keys and buttons in the same order.
static_assert(static_cast<size_t>(Key::Count) == static_cast<size_t>(Casement::Key::Count));
static_assert(static_cast<size_t>(Key::KeypadEnter) == static_cast<size_t>(Casement::Key::KeypadEnter));
static_assert(static_cast<size_t>(MouseButton::X2) == static_cast<size_t>(Casement::MouseButton::X2));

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
    memcpy(m_KeyCurrent, m_KeyLive, sizeof(m_KeyLive));
    memcpy(m_BtnCurrent, m_BtnLive, sizeof(m_BtnLive));
    m_MouseDX = static_cast<float>(m_PendingDX);
    m_MouseDY = static_cast<float>(m_PendingDY);
    m_PendingDX = 0.0;
    m_PendingDY = 0.0;
}

GEMMETHODIMP_(void) CRawInput::ClearState()
{
    memset(m_KeyCurrent, 0, sizeof(m_KeyCurrent));
    memset(m_KeyPrev,    0, sizeof(m_KeyPrev));
    memset(m_BtnCurrent, 0, sizeof(m_BtnCurrent));
    memset(m_BtnPrev,    0, sizeof(m_BtnPrev));
    memset(m_KeyLive,    0, sizeof(m_KeyLive));
    memset(m_BtnLive,    0, sizeof(m_BtnLive));
    m_PendingDX = 0.0;
    m_PendingDY = 0.0;
    m_MouseDX   = 0.0f;
    m_MouseDY   = 0.0f;
    m_Scroll    = 0.0;
}

void CRawInput::OnKey(Casement::Key key, bool pressed)
{
    const size_t i = static_cast<size_t>(key);
    if (key != Casement::Key::Unknown && i < KeyCount)
        m_KeyLive[i] = pressed;
}

void CRawInput::OnMouseButton(Casement::MouseButton button, bool pressed)
{
    const size_t i = static_cast<size_t>(button);
    if (i < ButtonCount)
        m_BtnLive[i] = pressed;
}

void CRawInput::OnMouseDelta(double dx, double dy)
{
    m_PendingDX += dx;
    m_PendingDY += dy;
}

void CRawInput::OnMouseWheel(double dy)
{
    m_Scroll += dy;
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
    const double whole = std::trunc(m_Scroll);
    m_Scroll -= whole;
    return static_cast<int>(whole);
}

} // namespace Canvas::Platform
