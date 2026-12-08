//================================================================================================
// CUITextElement - XUITextElement implementation: UTF-8 text laid out as glyph quads
//================================================================================================

#pragma once
#include "UIElement.h"
#include "UIDrawList.h"

namespace Canvas
{

// One glyph quad of laid-out text: its rectangle relative to the element, in pixels, and the
// rectangle of the atlas page it samples, in texture coordinates
struct UILaidOutGlyph
{
    float Left, Top, Right, Bottom;
    float AtlasLeft, AtlasTop, AtlasRight, AtlasBottom;
};

class CUITextElement : public TUIElement<XUITextElement>
{
    std::string m_Text;
    Gem::TGemPtr<XFont> m_pFont;
    TextLayoutConfig m_Config;

    // The text laid out in the glyph cache whose id is m_LayoutCacheId, valid while
    // m_LayoutValid is true
    std::vector<UILaidOutGlyph> m_Glyphs;
    uint64_t m_LayoutCacheId = 0;
    bool m_LayoutValid = false;

public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XUIElement)
        GEM_INTERFACE_ENTRY(XUITextElement)
        GEM_INTERFACE_ENTRY(XObject)
        GEM_INTERFACE_ENTRY_AGGREGATE(XUIElementInternal, GetInternal())
    END_GEM_INTERFACE_MAP()

    CUITextElement(XEngine* pEngine) : TUIElement(pEngine) {}

    void Initialize() {}
    void Uninitialize() {}

    // XUIElement
    GEMMETHOD_(UIElementType, GetType)() const final { return UIElementType::Text; }

    // XUITextElement
    GEMMETHOD_(void, SetText)(const char * utf8Text) final;
    GEMMETHOD_(const char *, GetText)() const final { return m_Text.c_str(); }
    GEMMETHOD_(void, SetFont)(XFont* pFont) final;
    GEMMETHOD_(void, SetLayoutConfig)(const TextLayoutConfig& config) final;
    GEMMETHOD_(const TextLayoutConfig&, GetLayoutConfig)() const final { return m_Config; }

protected:
    // Lays out the text against the builder's glyph atlas, and adds a glyph run of its visible
    // glyphs.  Text with no visible glyph draws nothing.
    Gem::Result AddToDrawList(CUIDrawBuilder &builder, const Math::FloatVector2 &position) final;

private:
    // Lays out the text in glyphCache, whose id is cacheId, into m_Glyphs, unless it is laid out
    // there already.  Returns BadPointer when the element has text and no font, and NotFound when
    // the font lacks a glyph or the cache's atlas is full.  A failure leaves the previous layout
    // in place.
    Gem::Result Layout(CGlyphCache &glyphCache, uint64_t cacheId);
};

} // namespace Canvas
