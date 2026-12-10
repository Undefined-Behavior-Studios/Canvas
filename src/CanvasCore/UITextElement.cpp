//================================================================================================
// CUITextElement - Implementation
//================================================================================================

#include "pch.h"
#include "UITextElement.h"
#include "FontImpl.h"
#include "TextLayout.h"

namespace Canvas
{

//------------------------------------------------------------------------------------------------
void CUITextElement::SetText(const char * utf8Text)
{
    if (!utf8Text)
        utf8Text = "";

    if (m_Text == utf8Text)
        return;

    m_Text = utf8Text;
    m_LayoutValid = false;
}

//------------------------------------------------------------------------------------------------
void CUITextElement::SetFont(XFont* pFont)
{
    if (m_pFont.Get() == pFont)
        return;

    m_pFont = pFont;
    m_LayoutValid = false;
}

//------------------------------------------------------------------------------------------------
void CUITextElement::SetLayoutConfig(const TextLayoutConfig& config)
{
    bool geometryChanged = m_Config.FontSize != config.FontSize ||
                           m_Config.LineHeight != config.LineHeight ||
                           m_Config.DisableKerning != config.DisableKerning;

    m_Config = config;

    if (geometryChanged)
        m_LayoutValid = false;
}

//------------------------------------------------------------------------------------------------
Gem::Result CUITextElement::AddToDrawList(CUIDrawBuilder &builder, const Math::FloatVector2 &position)
{
    Gem::Result result = Layout(builder.GetGlyphCache(), builder.GetGlyphCacheId());
    if (Gem::Failed(result) || m_Glyphs.empty())
        return result;

    GfxUIGlyph *pGlyphs = nullptr;
    result = builder.AddGlyphRun(static_cast<uint32_t>(m_Glyphs.size()), &pGlyphs);
    if (Gem::Failed(result))
        return result;

    // The layout is in UI units; signed distance field glyphs stay sharp when scaled
    const float scale = builder.GetScale();
    for (const UILaidOutGlyph &laidOut : m_Glyphs)
    {
        GfxUIGlyph &glyph = *pGlyphs++;
        glyph.Rect = { position.X + laidOut.Left * scale, position.Y + laidOut.Top * scale,
                       position.X + laidOut.Right * scale, position.Y + laidOut.Bottom * scale };
        glyph.AtlasRect = { laidOut.AtlasLeft, laidOut.AtlasTop, laidOut.AtlasRight, laidOut.AtlasBottom };
        glyph.Color = m_Config.Color;
    }
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
Gem::Result CUITextElement::Layout(CGlyphCache &glyphCache, uint64_t cacheId)
{
    if (m_LayoutValid && m_LayoutCacheId == cacheId)
        return Gem::Result::Success;

    if (m_Text.empty())
    {
        m_Glyphs.clear();
        m_LayoutCacheId = cacheId;
        m_LayoutValid = true;
        return Gem::Result::Success;
    }

    if (!m_pFont)
        return Gem::Result::BadPointer;

    CTrueTypeFont* pFontData = static_cast<CFont*>(m_pFont.Get())->GetFontData();
    if (!pFontData)
        return Gem::Result::BadPointer;

    try
    {
        std::vector<uint32_t> codepoints;
        Gem::Result result = CTextLayout::DecodeUtf8(m_Text.c_str(), codepoints);
        if (Gem::Failed(result))
            return result;

        const CTrueTypeFont::FontMetrics& metrics = pFontData->GetMetrics();
        float lineHeightUnits = (metrics.Ascender - metrics.Descender + metrics.LineGap);
        float lineHeightPixels = lineHeightUnits * (m_Config.FontSize / pFontData->GetUnitsPerEm());

        // Laid out into a local array, which replaces m_Glyphs only on success
        std::vector<UILaidOutGlyph> laidOut;
        laidOut.reserve(codepoints.size());
        float cursorX = 0.0f;
        float cursorY = 0.0f;

        for (uint32_t codepoint : codepoints)
        {
            if (codepoint == '\n')
            {
                cursorX = 0.0f;
                cursorY += lineHeightPixels * m_Config.LineHeight;
                continue;
            }

            if (codepoint == '\t')
            {
                GlyphAtlasEntry spaceEntry = {};
                if (!glyphCache.CacheGlyphForFont(' ', *pFontData, spaceEntry))
                    return Gem::Result::NotFound;
                cursorX += spaceEntry.AdvanceWidth * m_Config.FontSize * 4.0f;
                continue;
            }

            if (codepoint < 32)
                continue;

            GlyphAtlasEntry entry = {};
            if (!glyphCache.CacheGlyphForFont(codepoint, *pFontData, entry))
                return Gem::Result::NotFound;

            float glyphWidth  = entry.BitmapWidth  * m_Config.FontSize;
            float glyphHeight = entry.BitmapHeight * m_Config.FontSize;

            if (glyphWidth > 0.0f && glyphHeight > 0.0f)
            {
                UILaidOutGlyph glyph;
                glyph.Left = cursorX + entry.LeftBearing * m_Config.FontSize;
                glyph.Top = cursorY + entry.TopBearing * m_Config.FontSize;
                glyph.Right = glyph.Left + glyphWidth;
                glyph.Bottom = glyph.Top + glyphHeight;
                glyph.AtlasLeft = entry.AtlasU0;
                glyph.AtlasTop = entry.AtlasV0;
                glyph.AtlasRight = entry.AtlasU1;
                glyph.AtlasBottom = entry.AtlasV1;
                laidOut.push_back(glyph);
            }

            cursorX += entry.AdvanceWidth * m_Config.FontSize;
        }

        m_Glyphs.swap(laidOut);
        m_LayoutCacheId = cacheId;
        m_LayoutValid = true;
        return Gem::Result::Success;
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }
}

} // namespace Canvas
