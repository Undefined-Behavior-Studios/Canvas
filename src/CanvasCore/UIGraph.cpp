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

// The clip rectangle of a primitive with no clipping ancestor
constexpr GfxUIRect kNoClip = { -FLT_MAX, -FLT_MAX, FLT_MAX, FLT_MAX };

// Adds the box of node, at its global position, unless it draws nothing: a box with no area, or
// with a transparent background and no border edge that has both a width and an opaque part.
Gem::Result AddNodeBox(CUIDrawBuilder &builder, XUINode &node, const Math::FloatVector2 &position)
{
    const Math::FloatVector2 &size = node.GetSize();
    if (!(size.X > 0.0f && size.Y > 0.0f))
        return Gem::Result::Success;

    const UIEdges &widths = node.GetBorderWidths();
    const UIBorderColors &colors = node.GetBorderColors();
    const UIColor &background = node.GetBackgroundColor();
    auto Shows = [](float width, const UIColor &color) { return width > 0.0f && color.RGBA[3] > 0.0f; };
    if (!(background.RGBA[3] > 0.0f) && !Shows(widths.Left, colors.Left) && !Shows(widths.Top, colors.Top) &&
        !Shows(widths.Right, colors.Right) && !Shows(widths.Bottom, colors.Bottom))
        return Gem::Result::Success;

    const UICornerRadii &radii = node.GetCornerRadii();
    GfxUIBox box;
    box.Rect = { position.X, position.Y, position.X + size.X, position.Y + size.Y };
    box.FillColor = background;
    box.LeftBorder = { widths.Left, colors.Left };
    box.TopBorder = { widths.Top, colors.Top };
    box.RightBorder = { widths.Right, colors.Right };
    box.BottomBorder = { widths.Bottom, colors.Bottom };
    box.CornerRadii = { radii.TopLeft, radii.TopRight, radii.BottomRight, radii.BottomLeft };
    return builder.AddBox(box);
}

} // anonymous namespace

//------------------------------------------------------------------------------------------------
Gem::Result CUIGlyphAtlas::EnsurePage(XGfxDevice *pDevice)
{
    if (pPage)
        return Gem::Result::Success;

    const uint32_t atlasSize = Cache.GetAtlasSize();
    GfxSurfaceDesc desc = GfxSurfaceDesc::SurfaceDesc2D(
        GfxFormat::R8_UNorm, atlasSize, atlasSize, GfxSurfaceFlags::ShaderResource, 1);
    return pDevice->CreateSurface(desc, &pPage);
}

//------------------------------------------------------------------------------------------------
Gem::Result CUIDrawBuilder::AddBox(const GfxUIBox &box)
{
    try
    {
        m_DrawList.Primitives.push_back({ GfxUIPrimitiveType::Box,
            static_cast<uint32_t>(m_DrawList.Boxes.size()), kNoClip, m_Opacity });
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
            static_cast<uint32_t>(m_DrawList.GlyphRuns.size()), kNoClip, m_Opacity });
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
    Gem::ThrowGemError(CreateAndRegister(&m_pRootNode, m_pEngine, "UIRoot")); // throw(Gem::GemError)
    m_GlyphAtlas.CacheId = s_NextGlyphCacheId++;
}

//------------------------------------------------------------------------------------------------
Gem::Result CUIGraph::CreateNode(XUINode* pParent, XUINode** ppNode)
{
    if (!ppNode)
        return Gem::Result::BadPointer;

    *ppNode = nullptr;

    XUINode* pParentNode = pParent ? pParent : m_pRootNode.Get();

    Gem::TGemPtr<CUINodeImpl> pNode;
    Gem::Result result = CreateAndRegister(&pNode, m_pEngine, "UINode");
    if (Gem::Failed(result))
        return result;
    pNode->SetCallbackThread(m_CallbackThread);
    result = pParentNode->AddChild(pNode.Get());
    if (Gem::Failed(result))
        return result;

    *ppNode = pNode.Detach();
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
Gem::Result CUIGraph::RemoveElement(XUIElement* pElement)
{
    if (!pElement)
        return Gem::Result::BadPointer;

    // Unbind from node - vertex allocation stays with the element
    return pElement->Detach();
}

//------------------------------------------------------------------------------------------------
Gem::Result CUIGraph::Update()
{
    if (std::this_thread::get_id() != m_CallbackThread)
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XUIGraph::Update: called from a thread other than the UI graph's callback thread");
        return Gem::Result::WrongThread;
    }

    // Releasing expired handlers runs app code, so it waits until the walk is done
    CExpiredHandlerRelease release;
    Gem::Result result = UpdateNodes(release);
    release.Release();
    return result;
}

//------------------------------------------------------------------------------------------------
Gem::Result CUIGraph::UpdateNodes(CExpiredHandlerRelease &release)
{
    m_NextDrawList.Clear();
    CUIDrawBuilder builder(m_NextDrawList, m_GlyphAtlas, m_pDevice.Get());

    try
    {
        // Pre-order along the node links: a node's box, then its elements, then its children in
        // order, so a later node draws over an earlier one.  The walk takes no native stack per
        // level; path holds the global position and opacity of each node on the path from the
        // root, an opacity being the product of the node's and its ancestors'.
        struct PathEntry
        {
            Math::FloatVector2 Position;
            float Opacity;
        };
        std::vector<PathEntry> path;
        auto Enter = [&path](XUINode *pEntered)
        {
            const Math::FloatVector2 &local = pEntered->GetLocalPosition();
            PathEntry entry = { local, pEntered->GetOpacity() };
            if (!path.empty())
            {
                const PathEntry &parent = path.back();
                entry.Position = Math::FloatVector2(parent.Position.X + local.X, parent.Position.Y + local.Y);
                entry.Opacity *= parent.Opacity;
            }
            path.push_back(entry);
        };

        CUINodeImpl* pRoot = m_pRootNode.Get();
        CUINodeImpl* pNode = pRoot;
        Enter(pRoot);
        while (pNode)
        {
            pNode->GetEventSource().CollectExpiredHandlers(release);

            // A node with no opacity draws nothing, nor does its subtree, which inherits it.  The
            // walk still visits the subtree for its expired handlers.
            const PathEntry &entry = path.back();
            if (m_pDevice && entry.Opacity > 0.0f)
            {
                builder.SetOpacity(entry.Opacity);

                Gem::Result result = AddNodeBox(builder, *pNode, entry.Position);
                if (Gem::Failed(result))
                    return result;

                for (uint32_t i = 0; i < pNode->GetBoundElementCount(); ++i)
                {
                    if (!pNode->GetBoundElement(i)->IsVisible())
                        continue;

                    result = pNode->GetBoundElementInternal(i)->AddToDrawList(builder, entry.Position);
                    if (Gem::Failed(result))
                        return result;
                }
            }

            if (XUINode* pChild = pNode->GetFirstChild())
            {
                Enter(pChild);
                pNode = static_cast<CUINodeImpl*>(pChild);
                continue;
            }
            while (pNode != pRoot && !pNode->GetNextSibling())
            {
                pNode = pNode->GetParentImpl();
                path.pop_back();
            }
            if (pNode == pRoot)
                break;

            path.pop_back();
            pNode = static_cast<CUINodeImpl*>(pNode->GetNextSibling());
            Enter(pNode);
        }
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }

    std::swap(m_DrawList, m_NextDrawList);
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
Gem::Result CUIGraph::SubmitRenderables(XGfxRenderQueue* pRenderQueue)
{
    if (!m_pDevice)
        return Gem::Result::Success;
    if (!pRenderQueue)
        return Gem::Result::BadPointer;

    // The glyphs added to the atlas page since a draw list last wrote them.  An update that failed
    // may have added glyphs before it created the page.
    const std::vector<PendingGlyphUpload> &uploads = m_GlyphAtlas.Cache.GetPendingUploads();
    if (!uploads.empty())
    {
        Gem::Result result = m_GlyphAtlas.EnsurePage(m_pDevice);
        if (Gem::Failed(result))
            return result;
    }
    const uint8_t *pStaging = m_GlyphAtlas.Cache.GetStagingData();
    std::vector<GfxUISurfaceWrite> writes;
    try
    {
        writes.reserve(uploads.size());
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }
    for (const PendingGlyphUpload &upload : uploads)
    {
        writes.push_back({ m_GlyphAtlas.pPage.Get(), upload.AtlasX, upload.AtlasY, upload.Width, upload.Height,
            upload.Width * upload.BytesPerPixel, pStaging + upload.PixelOffset });
    }

    GfxUIDrawList drawList;
    drawList.pPrimitives = m_DrawList.Primitives.data();
    drawList.PrimitiveCount = static_cast<uint32_t>(m_DrawList.Primitives.size());
    drawList.pBoxes = m_DrawList.Boxes.data();
    drawList.BoxCount = static_cast<uint32_t>(m_DrawList.Boxes.size());
    drawList.pGlyphRuns = m_DrawList.GlyphRuns.data();
    drawList.GlyphRunCount = static_cast<uint32_t>(m_DrawList.GlyphRuns.size());
    drawList.pGlyphs = m_DrawList.Glyphs.data();
    drawList.GlyphCount = static_cast<uint32_t>(m_DrawList.Glyphs.size());
    drawList.pSurfaceWrites = writes.data();
    drawList.SurfaceWriteCount = static_cast<uint32_t>(writes.size());

    Gem::Result result = pRenderQueue->SubmitUIDrawList(drawList);
    if (Gem::Succeeded(result))
        m_GlyphAtlas.Cache.ClearPendingUploads();
    return result;
}

} // namespace Canvas

