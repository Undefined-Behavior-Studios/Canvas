//================================================================================================
// CUIRectElement - XUIRectElement implementation: a filled rectangle
//================================================================================================

#pragma once
#include "UIElement.h"
#include "UIDrawList.h"

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4324) // structure padded due to alignment specifier
#endif

namespace Canvas
{

class CUIRectElement : public TUIElement<XUIRectElement>
{
    UIColor m_FillColor = { 1.0f, 1.0f, 1.0f, 1.0f };
    Math::FloatVector2 m_Size = {};

public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XUIElement)
        GEM_INTERFACE_ENTRY(XUIRectElement)
        GEM_INTERFACE_ENTRY(XObject)
        GEM_INTERFACE_ENTRY_AGGREGATE(XUIElementInternal, GetInternal())
    END_GEM_INTERFACE_MAP()

    CUIRectElement(XEngine* pEngine) : TUIElement(pEngine) {}

    void Initialize() {}
    void Uninitialize() {}

    // XUIElement
    GEMMETHOD_(UIElementType, GetType)() const final { return UIElementType::Rect; }

    // XUIRectElement
    GEMMETHOD_(void, SetSize)(const Math::FloatVector2& size) final { m_Size = size; }
    GEMMETHOD_(const Math::FloatVector2&, GetSize)() const final { return m_Size; }
    GEMMETHOD_(void, SetFillColor)(const UIColor& color) final { m_FillColor = color; }
    GEMMETHOD_(const UIColor&, GetFillColor)() const final { return m_FillColor; }

protected:
    // A rectangle with no area draws nothing
    Gem::Result AddToDrawList(CUIDrawBuilder &builder, const Math::FloatVector2 &position) final
    {
        if (m_Size.X <= 0.0f || m_Size.Y <= 0.0f)
            return Gem::Result::Success;
        GfxUIBox box;
        box.Rect = { position.X, position.Y, position.X + m_Size.X, position.Y + m_Size.Y };
        box.FillColor = m_FillColor;
        return builder.AddBox(box);
    }
};

} // namespace Canvas

#ifdef _MSC_VER
#pragma warning(pop)
#endif
