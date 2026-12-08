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
Gem::Result CUIDrawBuilder::AddBox(const GfxUIRect &rect, const Math::FloatVector4 &fillColor)
{
    try
    {
        m_DrawList.Primitives.push_back({ GfxUIPrimitiveType::Box,
            static_cast<uint32_t>(m_DrawList.Boxes.size()), kNoClip, 1.0f });
        m_DrawList.Boxes.push_back({ rect, fillColor });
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
            static_cast<uint32_t>(m_DrawList.GlyphRuns.size()), kNoClip, 1.0f });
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
        // Pre-order along the node links: a node before its children, the children in order, so
        // a later node draws over an earlier one.  The walk takes no native stack per level;
        // positions holds the global position of each node on the path from the root.
        std::vector<Math::FloatVector2> positions;
        CUINodeImpl* pRoot = m_pRootNode.Get();
        CUINodeImpl* pNode = pRoot;
        positions.push_back(pRoot->GetLocalPosition());
        while (pNode)
        {
            pNode->GetEventSource().CollectExpiredHandlers(release);

            if (m_pDevice)
            {
                for (uint32_t i = 0; i < pNode->GetBoundElementCount(); ++i)
                {
                    if (!pNode->GetBoundElement(i)->IsVisible())
                        continue;

                    Gem::Result result = pNode->GetBoundElementInternal(i)->AddToDrawList(builder, positions.back());
                    if (Gem::Failed(result))
                        return result;
                }
            }

            if (XUINode* pChild = pNode->GetFirstChild())
            {
                const Math::FloatVector2 &parentPosition = positions.back();
                const Math::FloatVector2 &local = pChild->GetLocalPosition();
                positions.push_back(Math::FloatVector2(parentPosition.X + local.X, parentPosition.Y + local.Y));
                pNode = static_cast<CUINodeImpl*>(pChild);
                continue;
            }
            while (pNode != pRoot && !pNode->GetNextSibling())
            {
                pNode = pNode->GetParentImpl();
                positions.pop_back();
            }
            if (pNode == pRoot)
                break;

            positions.pop_back();
            pNode = static_cast<CUINodeImpl*>(pNode->GetNextSibling());
            const Math::FloatVector2 &parentPosition = positions.back();
            const Math::FloatVector2 &local = pNode->GetLocalPosition();
            positions.push_back(Math::FloatVector2(parentPosition.X + local.X, parentPosition.Y + local.Y));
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

