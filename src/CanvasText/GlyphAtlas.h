#pragma once
//================================================================================================
// GlyphCache - CPU-side glyph caching with SDF generation and rectangle packing
//
// GlyphAtlasEntry: cached glyph's atlas location and metrics
// PendingGlyphUpload: raw pixel data queued for GPU upload by the graphics subsystem
// CGlyphCache: CPU-side SDF generation, rectangle packing, glyph entry cache
//================================================================================================

#include "Font.h"
#include <unordered_map>
#include <memory>
#include <vector>

namespace Canvas
{

//------------------------------------------------------------------------------------------------
// GlyphAtlasEntry - describes a cached glyph in the atlas
//------------------------------------------------------------------------------------------------

struct GlyphAtlasEntry
{
    // Glyph identification
    uint32_t Codepoint;        // Unicode codepoint
    uint16_t GlyphIndex;       // Index in font

    // Atlas location (texture coordinates in [0,1])
    float AtlasU0, AtlasV0;
    float AtlasU1, AtlasV1;

    // Glyph metrics (in normalized space, e.g., 0=baseline, 1=1em height)
    float AdvanceWidth;
    float LeftBearing;
    float TopBearing;          // Distance (em) from line top (ascender) down to glyph ink top; always >= 0
    float BitmapWidth;         // Width of SDF bitmap in atlas pixels
    float BitmapHeight;        // Height of SDF bitmap in atlas pixels

    GlyphAtlasEntry()
        : Codepoint(0), GlyphIndex(0)
        , AtlasU0(0), AtlasV0(0), AtlasU1(0), AtlasV1(0)
        , AdvanceWidth(0), LeftBearing(0), TopBearing(0)
        , BitmapWidth(0), BitmapHeight(0)
    {}
};

//------------------------------------------------------------------------------------------------
// PendingGlyphUpload - raw pixel data queued for GPU upload
//
// Produced by CGlyphCache, consumed by the graphics subsystem (e.g. CanvasGfx12).
// Intentionally free of GPU types.
//------------------------------------------------------------------------------------------------

struct PendingGlyphUpload
{
    uint32_t PixelOffset;       // Offset into CGlyphCache's staging buffer
    uint32_t PixelSize;         // Size in bytes
    uint32_t Width;
    uint32_t Height;
    uint32_t AtlasX;
    uint32_t AtlasY;
    uint32_t BytesPerPixel;
};

//------------------------------------------------------------------------------------------------
// CGlyphCache - CPU-side glyph caching (no GPU dependency)
//------------------------------------------------------------------------------------------------

class CGlyphCache
{
public:
    CGlyphCache(uint32_t atlasSize = 512);
    ~CGlyphCache();

    // A glyph is cached per font: fonts that share a codepoint each get their own entry
    bool GetCachedGlyph(uint32_t codepoint, const CTrueTypeFont &font, GlyphAtlasEntry &outEntry) const;

    size_t GetCachedGlyphCount() const { return m_CachedGlyphs.size(); }
    uint32_t GetAtlasSize() const { return m_AtlasSize; }

    // The glyphs cached since the last ClearPendingUploads, whose pixels lie in the staging data
    // at each upload's PixelOffset
    const std::vector<PendingGlyphUpload>& GetPendingUploads() const { return m_PendingUploads; }
    const uint8_t* GetStagingData() const { return m_StagingBuffer.data(); }
    void ClearPendingUploads() { m_PendingUploads.clear(); m_StagingBuffer.clear(); }

    bool CacheGlyphForFont(uint32_t codepoint, CTrueTypeFont &font, GlyphAtlasEntry &outEntry);

private:
    // A font's glyph, by the font's id and the glyph's index in it
    struct GlyphKey
    {
        uint64_t FontId;
        uint16_t GlyphIndex;
        bool operator==(const GlyphKey &other) const
        {
            return FontId == other.FontId && GlyphIndex == other.GlyphIndex;
        }
    };
    struct GlyphKeyHash
    {
        size_t operator()(const GlyphKey &key) const
        {
            return std::hash<uint64_t>()(key.FontId * 65536 + key.GlyphIndex);
        }
    };

    struct Impl;
    std::unique_ptr<Impl> m_pImpl;
    uint32_t m_AtlasSize;
    std::unordered_map<GlyphKey, GlyphAtlasEntry, GlyphKeyHash> m_CachedGlyphs;
    std::vector<PendingGlyphUpload> m_PendingUploads;
    std::vector<uint8_t> m_StagingBuffer;
};

} // namespace Canvas
