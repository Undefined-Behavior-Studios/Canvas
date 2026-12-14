//================================================================================================
// UIDrawList - a UI graph's draw list, its glyph atlas, and what elements draw with
//
// CUIDrawList: the primitives that draw a UI graph, in draw order
// CUIDrawListCopy: a copy of a UI graph's draw list for a frame, with the glyph pixels it writes
// CUIGlyphAtlas: a UI graph's glyphs, in one atlas page of its graphics device
// CUIDrawBuilder: what a UI element adds its primitives to
//================================================================================================

#pragma once
#include "CanvasGfx.h"
#include "GlyphAtlas.h"

namespace Canvas
{

// The primitives that draw a UI graph, in draw order, with what they refer to
struct CUIDrawList
{
    std::vector<GfxUIPrimitive> Primitives;
    std::vector<GfxUIBox> Boxes;
    std::vector<GfxUIGlyphRun> GlyphRuns;
    std::vector<GfxUIGlyph> Glyphs;

    void Clear()
    {
        Primitives.clear();
        Boxes.clear();
        GlyphRuns.clear();
        Glyphs.clear();
    }
};

// Pixels written to a rectangle of a surface, at PixelOffset in the pixels that go with it.  Holds
// the surface.
struct CUISurfaceWrite
{
    Gem::TGemPtr<XGfxSurface> pSurface;
    uint32_t X = 0;
    uint32_t Y = 0;
    uint32_t Width = 0;
    uint32_t Height = 0;
    uint32_t RowPitch = 0;
    size_t PixelOffset = 0;
};

// A copy of a UI graph's draw list for a frame, and the writes, with their pixels, that add to
// its atlas page the glyphs no earlier copy wrote.  Holds the atlas page its glyph runs read.
struct CUIDrawListCopy
{
    Gem::TGemPtr<XGfxSurface> pAtlasPage;
    std::vector<GfxUIPrimitive> Primitives;
    std::vector<GfxUIBox> Boxes;
    std::vector<GfxUIGlyphRun> GlyphRuns;
    std::vector<GfxUIGlyph> Glyphs;
    std::vector<CUISurfaceWrite> Writes;
    std::vector<uint8_t> Pixels;

    void Clear()
    {
        pAtlasPage = nullptr;
        Primitives.clear();
        Boxes.clear();
        GlyphRuns.clear();
        Glyphs.clear();
        Writes.clear();
        Pixels.clear();
    }
};

// A UI graph's glyphs, in one atlas page.  CacheId tells text elements, which may move between
// graphs, which glyph cache they were laid out in.  The cache's pending uploads are the glyphs no
// draw list copied for a frame has written to the page yet.
struct CUIGlyphAtlas
{
    CGlyphCache Cache;
    uint64_t CacheId = 0;
    Gem::TGemPtr<XGfxSurface> pPage;

    // Creates the atlas page on pDevice unless it exists.
    Gem::Result EnsurePage(XGfxDevice *pDevice);
};

// What a UI element adds the primitives that draw it to: a UI graph's next draw list, and the
// graph's glyph atlas, which text is laid out against.  Each primitive added takes the builder's
// opacity, which the graph sets to the product of the opacities of the node being drawn and its
// ancestors, and the builder's clip rectangle, which the graph sets to what clips that node's
// box or elements.  Primitives are in pixels from the graph's origin, at the builder's scale of
// pixels to a UI unit.
class CUIDrawBuilder
{
public:
    // The clip rectangle of a primitive that nothing clips
    static constexpr GfxUIRect NoClip = { -FLT_MAX, -FLT_MAX, FLT_MAX, FLT_MAX };

private:
    CUIDrawList &m_DrawList;
    CUIGlyphAtlas &m_GlyphAtlas;
    XGfxDevice *m_pDevice;
    float m_Scale;
    float m_Opacity = 1.0f;
    GfxUIRect m_ClipRect = NoClip;

public:
    CUIDrawBuilder(CUIDrawList &drawList, CUIGlyphAtlas &glyphAtlas, XGfxDevice *pDevice, float scale) :
        m_DrawList(drawList), m_GlyphAtlas(glyphAtlas), m_pDevice(pDevice), m_Scale(scale) {}

    CGlyphCache &GetGlyphCache() { return m_GlyphAtlas.Cache; }
    uint64_t GetGlyphCacheId() const { return m_GlyphAtlas.CacheId; }

    // The pixels in one UI unit
    float GetScale() const { return m_Scale; }

    void SetOpacity(float opacity) { m_Opacity = opacity; }
    void SetClipRect(const GfxUIRect &clipRect) { m_ClipRect = clipRect; }

    // Adds box.
    Gem::Result AddBox(const GfxUIBox &box);

    // Adds a glyph run of glyphCount glyphs drawn from the graph's atlas page, creating the page
    // unless it exists, and returns the run's glyphs in *ppGlyphs for the caller to fill.  They
    // stay valid until the next primitive is added.
    Gem::Result AddGlyphRun(uint32_t glyphCount, GfxUIGlyph **ppGlyphs);
};

} // namespace Canvas
