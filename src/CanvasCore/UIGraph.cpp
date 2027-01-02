//================================================================================================
// CUIGraph - Implementation
//================================================================================================

#include "pch.h"
#include "UIGraph.h"

namespace Canvas
{

namespace
{

// The id of the next UI graph's glyph cache.  Ids start at 1, so a text element's layout cache
// id of 0 matches no graph.
std::atomic<uint64_t> s_NextGlyphCacheId = 1;

// Moves every rectangle of drawList by (dx, dy) pixels
void OffsetDrawList(CUIDrawList &drawList, float dx, float dy)
{
    if (dx == 0.0f && dy == 0.0f)
        return;
    auto Offset = [dx, dy](GfxUIRect &rect)
    {
        rect.Left += dx;
        rect.Top += dy;
        rect.Right += dx;
        rect.Bottom += dy;
    };
    for (GfxUIPrimitive &primitive : drawList.Primitives)
        Offset(primitive.ClipRect);
    for (GfxUIBox &box : drawList.Boxes)
        Offset(box.Rect);
    for (GfxUIGlyph &glyph : drawList.Glyphs)
        Offset(glyph.Rect);
}

// A coordinate in UI units, scale pixels each, rounded to the nearest pixel edge
float ToPixelEdge(float units, float scale)
{
    return std::floor(units * scale + 0.5f);
}

// The border box of a node at position, in UI units, in pixels from the graph's origin, with each
// edge rounded to a whole pixel
GfxUIRect PixelBorderBox(const XUINode &node, const Math::FloatVector2 &position, float scale)
{
    const Math::FloatVector2 &size = node.GetSize();
    return { ToPixelEdge(position.X, scale), ToPixelEdge(position.Y, scale),
             ToPixelEdge(position.X + size.X, scale), ToPixelEdge(position.Y + size.Y, scale) };
}

// Whether rect has no area
bool IsEmpty(const GfxUIRect &rect)
{
    return !(rect.Right > rect.Left && rect.Bottom > rect.Top);
}

// The part of a that lies in b
GfxUIRect Intersect(const GfxUIRect &a, const GfxUIRect &b)
{
    return { std::max(a.Left, b.Left), std::max(a.Top, b.Top),
             std::min(a.Right, b.Right), std::min(a.Bottom, b.Bottom) };
}

// The width in pixels of each edge of the border of node, whose border box is rect in pixels from
// the graph's origin and at position in UI units.  Each border's inner edge, an edge of the
// padding box, is rounded to a whole pixel, so each border is a whole number of pixels.
UIEdges PixelBorderWidths(const XUINode &node, const GfxUIRect &rect, const Math::FloatVector2 &position, float scale)
{
    const Math::FloatVector2 &size = node.GetSize();
    const UIEdges &units = node.GetBorderWidths();
    UIEdges widths;
    widths.Left = std::max(0.0f, ToPixelEdge(position.X + units.Left, scale) - rect.Left);
    widths.Top = std::max(0.0f, ToPixelEdge(position.Y + units.Top, scale) - rect.Top);
    widths.Right = std::max(0.0f, rect.Right - ToPixelEdge(position.X + size.X - units.Right, scale));
    widths.Bottom = std::max(0.0f, rect.Bottom - ToPixelEdge(position.Y + size.Y - units.Bottom, scale));
    return widths;
}

// The padding box of node, whose border box is rect in pixels from the graph's origin and at
// position in UI units: the border box inside its border, which may leave no area
GfxUIRect PixelPaddingBox(const XUINode &node, const GfxUIRect &rect, const Math::FloatVector2 &position, float scale)
{
    const UIEdges widths = PixelBorderWidths(node, rect, position, scale);
    return { rect.Left + widths.Left, rect.Top + widths.Top, rect.Right - widths.Right, rect.Bottom - widths.Bottom };
}

// Adds the box of node, whose border box is rect in pixels from the graph's origin and at position
// in UI units, unless it draws nothing: a box with no area, or with a transparent background and
// no border edge that has both a width and an opaque part.
Gem::Result AddNodeBox(CUIDrawBuilder &builder, XUINode &node, const GfxUIRect &rect, const Math::FloatVector2 &position)
{
    if (IsEmpty(rect))
        return Gem::Result::Success;

    const float scale = builder.GetScale();
    const UIEdges widths = PixelBorderWidths(node, rect, position, scale);

    const UIBorderColors &colors = node.GetBorderColors();
    const UIColor &background = node.GetBackgroundColor();
    auto Shows = [](float width, const UIColor &color) { return width > 0.0f && color.RGBA[3] > 0.0f; };
    if (!(background.RGBA[3] > 0.0f) && !Shows(widths.Left, colors.Left) && !Shows(widths.Top, colors.Top) &&
        !Shows(widths.Right, colors.Right) && !Shows(widths.Bottom, colors.Bottom))
        return Gem::Result::Success;

    const UICornerRadii &radii = node.GetCornerRadii();
    GfxUIBox box;
    box.Rect = rect;
    box.FillColor = background;
    box.LeftBorder = { widths.Left, colors.Left };
    box.TopBorder = { widths.Top, colors.Top };
    box.RightBorder = { widths.Right, colors.Right };
    box.BottomBorder = { widths.Bottom, colors.Bottom };
    box.CornerRadii = { radii.TopLeft * scale, radii.TopRight * scale, radii.BottomRight * scale, radii.BottomLeft * scale };
    return builder.AddBox(box);
}

#ifndef NDEBUG
// Logs each node of pTop's subtree that a reference other than its parent's, or, for pTop,
// other than one, still retains as its UI graph deletes it.
void LogRetainedNodes(XLogger *pLogger, CUINodeImpl *pTop)
{
    std::vector<CUINodeImpl *> stack;
    stack.push_back(pTop); // throw(std::bad_alloc)
    while (!stack.empty())
    {
        CUINodeImpl *pNode = stack.back();
        stack.pop_back();
        if (const unsigned long others = OtherReferences(pNode, 1))
            Canvas::LogWarn(pLogger, "XUIGraph: UI node '%s' is deleted while %lu other references retain it; using it is undefined",
                pNode->GetName() ? pNode->GetName() : "", others);
        for (XUINode *pChild = pNode->GetFirstChild(); pChild; pChild = pChild->GetNextSibling())
            stack.push_back(static_cast<CUINodeImpl *>(pChild)); // throw(std::bad_alloc)
    }
}
#endif

} // anonymous namespace

//------------------------------------------------------------------------------------------------
Gem::Result CUIGlyphAtlas::EnsurePage(XGfxDevice *pDevice)
{
    if (pPage)
        return Gem::Result::Success;

    const uint32_t atlasSize = Cache.GetAtlasSize();
    GfxTextureDesc desc = GfxTextureDesc::TextureDesc2D(
        GfxFormat::R8_UNorm, atlasSize, atlasSize, GfxTextureFlags::ShaderResource, 1);
    return pDevice->CreateTexture(desc, "GlyphAtlasPage", &pPage);
}

//------------------------------------------------------------------------------------------------
Gem::Result CUIDrawBuilder::AddBox(const GfxUIBox &box)
{
    try
    {
        m_DrawList.Primitives.push_back({ GfxUIPrimitiveType::Box,
            static_cast<uint32_t>(m_DrawList.Boxes.size()), m_ClipRect, m_Opacity });
        m_DrawList.Boxes.push_back(box);
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
Gem::Result CUIDrawBuilder::AddGlyphRun(uint32_t glyphCount, GfxUIGlyph **ppGlyphs)
{
    *ppGlyphs = nullptr;

    Gem::Result result = m_GlyphAtlas.EnsurePage(m_pDevice);
    if (Gem::Failed(result))
        return result;

    try
    {
        GfxUIGlyphRun run;
        run.pAtlasPage = m_GlyphAtlas.pPage.Get();
        run.FirstGlyph = static_cast<uint32_t>(m_DrawList.Glyphs.size());
        run.GlyphCount = glyphCount;
        m_DrawList.Primitives.push_back({ GfxUIPrimitiveType::GlyphRun,
            static_cast<uint32_t>(m_DrawList.GlyphRuns.size()), m_ClipRect, m_Opacity });
        m_DrawList.GlyphRuns.push_back(run);
        m_DrawList.Glyphs.resize(m_DrawList.Glyphs.size() + glyphCount);
        *ppGlyphs = m_DrawList.Glyphs.data() + run.FirstGlyph;
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
void CUIGraph::Initialize()
{
    Gem::ThrowGemError(CreateAndRegister(&m_pRootNode, m_pEngine, "UIRoot", this)); // throw(Gem::GemError, std::bad_alloc)
    m_pRootNode->SetGraphRoot();
    m_GlyphAtlas.CacheId = s_NextGlyphCacheId++;
}

//------------------------------------------------------------------------------------------------
// Teardown deletes the graph's nodes and raises no events
void CUIGraph::Uninitialize()
{
    m_DeletionQueue.clear();
    if (!m_pRootNode)
        return;
#ifndef NDEBUG
    try
    {
        LogRetainedNodes(m_pEngine->GetLogger(), m_pRootNode);
    }
    catch (const std::bad_alloc &)
    {
    }
#endif
    m_pRootNode->ClearGraph();
    m_pRootNode = nullptr;
}

//------------------------------------------------------------------------------------------------
Gem::Result CUIGraph::QueueNode(CUINodeImpl *pNode)
{
    try
    {
        m_DeletionQueue.push_back(pNode);
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }
    pNode->SetQueued();
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
Gem::Result CUIGraph::DeleteQueuedNodes()
{
    if (m_DeletionQueue.empty())
        return Gem::Result::Success;

    Gem::TGemPtr<XUIGraph> pThis = this;
    const EventTypeId removed = static_cast<CEngine *>(m_pEngine)->GetEventTypeIds().Removed;
    m_Deleting = true;
    Gem::Result result = Gem::Result::Success;
    for (size_t announced = 0; Gem::Succeeded(result) && announced < m_DeletionQueue.size(); ++announced)
    {
        // A node in another queued node's subtree goes with it, and that node's announcement
        // names it
        Gem::TGemPtr<CUINodeImpl> pNode = m_DeletionQueue[announced];
        CUINodeImpl *pParent = pNode->GetParentImpl();
        if (!pParent || !pParent->IsQueued())
            result = pNode->GetEventSource().Raise(removed, 0, nullptr);
    }
    m_Deleting = false;
    if (Gem::Failed(result))
        return result;

    // Each queued node leaves its parent first, so that the queue holds the last of the graph's
    // references to it, then the queue releases them
    std::vector<Gem::TGemPtr<CUINodeImpl>> queue;
    queue.swap(m_DeletionQueue);
    for (const Gem::TGemPtr<CUINodeImpl> &pNode : queue)
        pNode->Unlink();
#ifndef NDEBUG
    try
    {
        for (const Gem::TGemPtr<CUINodeImpl> &pNode : queue)
            LogRetainedNodes(m_pEngine->GetLogger(), pNode);
    }
    catch (const std::bad_alloc &)
    {
    }
#endif
    for (const Gem::TGemPtr<CUINodeImpl> &pNode : queue)
        pNode->ClearGraph();
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
Gem::Result CUIGraph::SetBounds(const UIPixelRect &bounds)
{
    if (bounds.Right < bounds.Left || bounds.Bottom < bounds.Top)
        return Gem::Result::InvalidArg;

    m_Bounds = bounds;
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
Gem::Result CUIGraph::SetScale(float scale)
{
    if (!(scale > 0.0f && scale <= FLT_MAX))
        return Gem::Result::InvalidArg;

    m_Scale = scale;
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
Gem::Result CUIGraph::Update()
{
    if (std::this_thread::get_id() != m_CallbackThread)
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XUIGraph::Update: called from a thread other than the UI graph's callback thread");
        return Gem::Result::WrongThread;
    }
    if (m_Deleting)
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XUIGraph::Update: called from inside the UI graph's update");
        return Gem::Result::Unavailable;
    }

    Gem::Result result = DeleteQueuedNodes();
    if (Gem::Failed(result))
        return result;

    // Releasing expired handlers runs app code, so it waits until the walk is done
    CExpiredHandlerRelease release;
    result = UpdateNodes(release);
    release.Release();
    return result;
}

//------------------------------------------------------------------------------------------------
Gem::Result CUIGraph::UpdateNodes(CExpiredHandlerRelease &release)
{
    m_NextDrawList.Clear();
    CUIDrawBuilder builder(m_NextDrawList, m_GlyphAtlas, m_pDevice.Get(), m_Scale);

    // The root node fills the bounds
    m_pRootNode->SetLocalPosition(Math::FloatVector2(0.0f, 0.0f));
    m_pRootNode->SetSize(Math::FloatVector2(
        static_cast<float>(int64_t(m_Bounds.Right) - m_Bounds.Left) / m_Scale,
        static_cast<float>(int64_t(m_Bounds.Bottom) - m_Bounds.Top) / m_Scale));

    try
    {
        // Pre-order: a node's box, then its elements, then its children in draw order, so a later
        // node draws over an earlier one.  The walk takes no native stack per level; path holds an
        // entry for each node on the path from the root, and m_DrawOrderChildren, at the node's
        // depth, holds the node's children in draw order.
        struct PathEntry
        {
            Math::FloatVector2 Position;    // The node's global position
            float Opacity;                  // The product of the node's and its ancestors' opacities
            GfxUIRect ContentClip;          // What clips the node's elements and descendants
            bool ContentDraws;              // Whether the node's elements and descendants draw
            size_t NextChild;               // The next of the node's children to walk
        };
        std::vector<PathEntry> path;

        // Draws pVisited, a child of the node of path.back() unless path is empty, gathers its
        // children in draw order, and adds its entry to path
        auto Visit = [&](CUINodeImpl *pVisited)
        {
            pVisited->GetEventSource().CollectExpiredHandlers(release);

            const Math::FloatVector2 &local = pVisited->GetLocalPosition();
            PathEntry entry = { local, pVisited->GetOpacity(), CUIDrawBuilder::NoClip, pVisited->IsVisible(), 0 };
            if (!path.empty())
            {
                const PathEntry &parent = path.back();
                entry.Position = Math::FloatVector2(parent.Position.X + local.X, parent.Position.Y + local.Y);
                entry.Opacity *= parent.Opacity;
                entry.ContentClip = parent.ContentClip;
                entry.ContentDraws = entry.ContentDraws && parent.ContentDraws;
            }

            // A hidden node, a node with no opacity, and a node clipped to no area draw nothing,
            // nor does their subtree.  The walk still visits the subtree for its expired handlers.
            const bool draws = entry.ContentDraws && m_pDevice && entry.Opacity > 0.0f && !IsEmpty(entry.ContentClip);
            entry.ContentDraws = draws;
            if (draws)
            {
                builder.SetOpacity(entry.Opacity);
                builder.SetClipRect(entry.ContentClip);

                // The node's elements draw from its border box's rounded top-left corner
                const GfxUIRect rect = PixelBorderBox(*pVisited, entry.Position, m_Scale);
                Gem::Result result = AddNodeBox(builder, *pVisited, rect, entry.Position);
                if (Gem::Failed(result))
                    return result;

                // A node that clips its contents clips its elements and descendants, but not its
                // own box, to its padding box
                if (pVisited->GetClipsContents())
                {
                    entry.ContentClip = Intersect(entry.ContentClip, PixelPaddingBox(*pVisited, rect, entry.Position, m_Scale));
                    entry.ContentDraws = !IsEmpty(entry.ContentClip);
                    builder.SetClipRect(entry.ContentClip);
                }

                for (uint32_t i = 0; entry.ContentDraws && i < pVisited->GetElementCount(); ++i)
                {
                    if (!pVisited->GetElement(i)->IsVisible())
                        continue;

                    result = pVisited->GetElementInternal(i)->AddToDrawList(builder,
                        Math::FloatVector2(rect.Left, rect.Top));
                    if (Gem::Failed(result))
                        return result;
                }
            }

            // Siblings draw in increasing layer, and in child order within a layer
            const size_t depth = path.size();
            if (m_DrawOrderChildren.size() <= depth)
                m_DrawOrderChildren.resize(depth + 1);
            std::vector<CUINodeImpl*> &children = m_DrawOrderChildren[depth];
            children.clear();
            for (XUINode *pChild = pVisited->GetFirstChild(); pChild; pChild = pChild->GetNextSibling())
            {
                // A queued node and its subtree are not updated or drawn
                CUINodeImpl *pChildImpl = static_cast<CUINodeImpl*>(pChild);
                if (!pChildImpl->IsQueueEntry())
                    children.push_back(pChildImpl);
            }
            auto ByLayer = [](const CUINodeImpl *pA, const CUINodeImpl *pB) { return pA->GetLayer() < pB->GetLayer(); };
            if (!std::is_sorted(children.begin(), children.end(), ByLayer))
                std::stable_sort(children.begin(), children.end(), ByLayer);

            path.push_back(entry);
            return Gem::Result::Success;
        };

        Gem::Result result = Visit(m_pRootNode.Get());
        if (Gem::Failed(result))
            return result;
        while (!path.empty())
        {
            PathEntry &entry = path.back();
            const std::vector<CUINodeImpl*> &children = m_DrawOrderChildren[path.size() - 1];
            if (entry.NextChild == children.size())
            {
                path.pop_back();
                continue;
            }

            result = Visit(children[entry.NextChild++]);
            if (Gem::Failed(result))
                return result;
        }
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }

    // The graph lays out from its own origin; the draw list is in the view's pixels, which put
    // that origin at the bounds' top-left corner, a whole-pixel move that keeps box edges on
    // pixels
    OffsetDrawList(m_NextDrawList, static_cast<float>(m_Bounds.Left), static_cast<float>(m_Bounds.Top));

    std::swap(m_DrawList, m_NextDrawList);
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
Gem::Result CUIGraph::CopyDrawList(CUIDrawListCopy &copy)
{
    copy.Clear();

    // An update that failed may have added glyphs before it created the page
    const std::vector<PendingGlyphUpload> &uploads = m_GlyphAtlas.Cache.GetPendingUploads();
    if (!uploads.empty())
    {
        Gem::Result result = m_GlyphAtlas.EnsurePage(m_pDevice);
        if (Gem::Failed(result))
            return result;
    }

    try
    {
        copy.pAtlasPage = m_GlyphAtlas.pPage;
        copy.Primitives = m_DrawList.Primitives;
        copy.Boxes = m_DrawList.Boxes;
        copy.GlyphRuns = m_DrawList.GlyphRuns;
        copy.Glyphs = m_DrawList.Glyphs;

        const uint8_t *pStaging = m_GlyphAtlas.Cache.GetStagingData();
        copy.Writes.reserve(uploads.size());
        for (const PendingGlyphUpload &upload : uploads)
        {
            CUITextureWrite write;
            write.pTexture = m_GlyphAtlas.pPage;
            write.X = upload.AtlasX;
            write.Y = upload.AtlasY;
            write.Width = upload.Width;
            write.Height = upload.Height;
            write.RowPitch = upload.Width * upload.BytesPerPixel;
            write.PixelOffset = copy.Pixels.size();
            copy.Pixels.insert(copy.Pixels.end(), pStaging + upload.PixelOffset, pStaging + upload.PixelOffset + upload.PixelSize);
            copy.Writes.push_back(std::move(write));
        }
    }
    catch (const std::bad_alloc &)
    {
        copy.Clear();
        return Gem::Result::OutOfMemory;
    }

    m_GlyphAtlas.Cache.ClearPendingUploads();
    return Gem::Result::Success;
}

} // namespace Canvas

