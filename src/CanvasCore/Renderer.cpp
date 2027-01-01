//================================================================================================
// Renderer
//================================================================================================

#include "pch.h"

#include "Renderer.h"
#include "SceneElement.h"
#include "UIGraph.h"
#include "SceneGraph.h"

namespace Canvas
{

namespace
{
    // A light's unit forward axis: row 0 of its node's world matrix, which scale above the node
    // leaves off unit length.  A degenerate axis falls back to +X.
    Math::FloatVector4 LightAxis(const Math::FloatMatrix4x4 &world)
    {
        const Math::FloatVector4 axis = Math::FloatVector4(world[0][0], world[0][1], world[0][2], 0.0f).Normalize();
        return axis.IsZero() ? Math::FloatVector4(1.0f, 0.0f, 0.0f, 0.0f) : axis;
    }

    // A light item for a light, placed by its node
    GfxLightItem MakeLightItem(XLight *pLight, const Math::FloatMatrix4x4 &world)
    {
        GfxLightItem item;
        item.Type = pLight->GetType();
        item.Flags = pLight->GetFlags();
        item.Color = pLight->GetColor();
        item.Intensity = pLight->GetIntensity();
        item.Range = pLight->GetRange();
        pLight->GetAttenuation(&item.AttenuationConstant, &item.AttenuationLinear, &item.AttenuationQuadratic);
        pLight->GetSpotAngles(&item.SpotInnerAngle, &item.SpotOuterAngle);
        item.ShadowResolution = pLight->GetShadowResolution();
        pLight->GetShadowDepthBias(&item.ShadowConstantBias, &item.ShadowSlopeScaleBias, &item.ShadowNormalOffset);
        item.Position = Math::FloatVector4(world[3][0], world[3][1], world[3][2], 1.0f);
        item.Direction = LightAxis(world);
        return item;
    }

    // The global matrix of the node pElement is on
    Math::FloatMatrix4x4 ElementGlobalMatrix(XSceneElement *pElement)
    {
        XWorldObject *pObject = pElement->GetWorldObject();
        return static_cast<CWorldObject *>(pObject)->GetComposedGlobalMatrix(pElement->GetNode());
    }
}

//------------------------------------------------------------------------------------------------
void CRenderer::WorldData::Clear()
{
    Desc = {};
    MeshItems.clear();
    PaletteOffsets.clear();
    Palettes.clear();
    LightItems.clear();
    ShadowCasters.clear();
}

//------------------------------------------------------------------------------------------------
CRenderer::CRenderer(XEngine *pEngine, XGfxDevice *pDevice) :
    TObject(pEngine),
    m_pDevice(pDevice),
    m_pRenderQueue(pDevice->GetRenderQueue())
{
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CRenderer::BeginFrame()
{
    if (m_InFrame)
        return Gem::Result::Unavailable;
    m_InFrame = true;
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CRenderer::BeginView(const GfxViewDesc &view)
{
    if (!m_InFrame || m_InView)
        return Gem::Result::Unavailable;
    if (!view.pTarget)
        return Gem::Result::BadPointer;

    // The default rectangle is the whole target; any other holds pixels and lies within it
    const GfxTextureDesc desc = view.pTarget->GetDesc();
    if (!HasAnyFlag(desc.Flags, GfxTextureFlags::RenderTarget) || view.pTarget->IsSealed())
        return Gem::Result::InvalidArg;
    const GfxRect &rect = view.Rect;
    const bool wholeTarget = rect.Left == 0 && rect.Top == 0 && rect.Right == 0 && rect.Bottom == 0;
    if (!wholeTarget &&
        (rect.Right <= rect.Left || rect.Bottom <= rect.Top || rect.Right > desc.Width || rect.Bottom > desc.Height))
        return Gem::Result::InvalidArg;

    try
    {
        m_Held.emplace_back(view.pTarget);
        ViewData data;
        data.View = view;
        data.Width = wholeTarget ? desc.Width : rect.Right - rect.Left;
        data.Height = wholeTarget ? desc.Height : rect.Bottom - rect.Top;
        data.FirstContent = m_Contents.size();
        m_Views.push_back(data);
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }
    m_InView = true;
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
std::pair<uint32_t, uint32_t> CRenderer::AddMeshItems(WorldData &data, XMeshInstance *pMesh, GfxMeshItemFlags flags)
{
    const uint32_t first = static_cast<uint32_t>(data.MeshItems.size());
    XGfxMeshData *pMeshData = pMesh->GetMeshData();
    if (!pMeshData)
        return { first, 0 };
    m_Held.emplace_back(pMeshData);

    // The instance's skin palette, computed once for all its groups
    const Math::FloatMatrix4x4 global = ElementGlobalMatrix(pMesh);
    const uint32_t boneCount = pMesh->GetSkinBoneCount();
    size_t paletteOffset = SIZE_MAX;
    if (boneCount > 0)
    {
        paletteOffset = data.Palettes.size();
        data.Palettes.resize(paletteOffset + boneCount);
        Gem::ThrowGemError(pMesh->ComputeSkinMatrices(&data.Palettes[paletteOffset], boneCount));
    }

    GfxMeshItem item;
    item.pMeshData = pMeshData;
    item.Flags = flags;
    item.World = global;
    item.Bounds = pMesh->GetLocalBounds().Transform(global);
    item.SkinBoneCount = boneCount;
    const uint32_t groupCount = pMeshData->GetNumMaterialGroups();
    for (uint32_t g = 0; g < groupCount; ++g)
    {
        item.MaterialGroup = g;
        item.pMaterial = pMesh->GetMaterial(g);
        if (item.pMaterial)
            m_Held.emplace_back(item.pMaterial);
        data.MeshItems.push_back(item);
        data.PaletteOffsets.push_back(paletteOffset);
    }
    return { first, groupCount };
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CRenderer::RenderSceneGraph(XCamera *pCamera)
{
    if (!m_InView)
        return Gem::Result::Unavailable;
    if (!pCamera)
        return Gem::Result::BadPointer;
    XWorldObject *pCameraObject = pCamera->GetWorldObject();
    CSceneGraph *pSceneGraph = pCameraObject ? static_cast<CWorldObject *>(pCameraObject)->GetSceneGraphImpl() : nullptr;
    if (!pSceneGraph)
        return Gem::Result::Unavailable;
    if (pSceneGraph->GetDevice() != m_pDevice.Get())
        return Gem::Result::InvalidArg;

    try
    {
        // The world's slot is the frame's once the view lists it
        if (m_WorldCount == m_Worlds.size())
            m_Worlds.emplace_back();
        WorldData &data = m_Worlds[m_WorldCount];
        data.Clear();

        // The camera's projection, with the aspect ratio of the view's rectangle
        const ViewData &view = m_Views.back();
        const float aspect = static_cast<float>(view.Width) / static_cast<float>(view.Height);
        const Math::FloatMatrix4x4 viewMatrix = pCamera->GetViewMatrix();
        const Math::FloatMatrix4x4 projection = Math::PerspectiveReverseZ(
            pCamera->GetFovAngle(), aspect, pCamera->GetNearClip(), pCamera->GetFarClip());
        const Math::Frustum frustum = Math::Frustum::FromViewProjection(viewMatrix * projection, /*reverseZ*/ true);

        CWorldCuller &culler = pSceneGraph->GetCuller();
        culler.QueryFrustum(frustum, m_VisibleMeshes, m_VisibleLights);

        // The mesh instances the frustum reaches draw in the view
        m_MeshItemRanges.clear();
        for (XMeshInstance *pMesh : m_VisibleMeshes)
            m_MeshItemRanges.emplace(pMesh, AddMeshItems(data, pMesh, GfxMeshItemFlags::None));

        // The enabled lights the frustum reaches.  A shadow-casting directional light casts the
        // shadows of the mesh instances it carries into the frustum, and those outside the view
        // only cast shadows.
        for (XLight *pLight : m_VisibleLights)
        {
            if (!HasAnyFlag(pLight->GetFlags(), LightFlags::Enabled))
                continue;
            GfxLightItem item = MakeLightItem(pLight, ElementGlobalMatrix(pLight));
            if (item.Type == LightType::Directional && HasAnyFlag(item.Flags, LightFlags::CastsShadows))
            {
                culler.QueryDirectionalCasters(frustum, item.Direction, m_Casters);
                item.FirstShadowCaster = static_cast<uint32_t>(data.ShadowCasters.size());
                for (XMeshInstance *pCaster : m_Casters)
                {
                    auto it = m_MeshItemRanges.find(pCaster);
                    if (it == m_MeshItemRanges.end())
                        it = m_MeshItemRanges.emplace(pCaster, AddMeshItems(data, pCaster, GfxMeshItemFlags::ShadowsOnly)).first;
                    for (uint32_t i = 0; i < it->second.second; ++i)
                        data.ShadowCasters.push_back(it->second.first + i);
                }
                item.ShadowCasterCount = static_cast<uint32_t>(data.ShadowCasters.size()) - item.FirstShadowCaster;
            }
            data.LightItems.push_back(item);
        }

        // The shadow bounds hold the view's mesh items and the shadow casters
        Math::AABB shadowBounds;
        for (size_t i = 0; i < data.MeshItems.size(); ++i)
        {
            GfxMeshItem &item = data.MeshItems[i];
            if (data.PaletteOffsets[i] != SIZE_MAX)
                item.pSkinPalette = &data.Palettes[data.PaletteOffsets[i]];
            shadowBounds.ExpandToInclude(item.Bounds);
        }

        const GfxBackgroundDesc &background = *pSceneGraph->GetBackground();
        for (XGfxTexture *pTexture : { background.pSkyboxCubemapA, background.pSkyboxCubemapB, background.pStarsCubemap, background.pMoonTexture })
        {
            if (pTexture)
                m_Held.emplace_back(pTexture);
        }

        GfxWorldDesc &desc = data.Desc;
        desc.View = viewMatrix;
        desc.Projection = projection;
        desc.FovAngle = pCamera->GetFovAngle();
        desc.ExposureStops = pCamera->GetExposureStops();
        desc.Background = background;
        desc.Flags = m_GeometryWireframe ? GfxWorldFlags::Wireframe : GfxWorldFlags::None;
        desc.pMeshItems = data.MeshItems.data();
        desc.MeshItemCount = static_cast<uint32_t>(data.MeshItems.size());
        desc.pLightItems = data.LightItems.data();
        desc.LightItemCount = static_cast<uint32_t>(data.LightItems.size());
        desc.pShadowCasters = data.ShadowCasters.data();
        desc.ShadowCasterCount = static_cast<uint32_t>(data.ShadowCasters.size());
        desc.ShadowBounds = shadowBounds;

        m_Contents.push_back({ GfxViewContentType::World, m_WorldCount });
    }
    catch (const Gem::GemError &e)
    {
        return e.Result();
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }

    ++m_Views.back().ContentCount;
    ++m_WorldCount;
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CRenderer::RenderUIGraph(XUIGraph *pGraph)
{
    if (!m_InView)
        return Gem::Result::Unavailable;
    if (!pGraph)
        return Gem::Result::BadPointer;
    if (pGraph->GetDevice() != m_pDevice.Get())
        return Gem::Result::InvalidArg;

    try
    {
        // The draw list's slot is the frame's once the view lists it
        if (m_DrawListCount == m_DrawLists.size())
            m_DrawLists.emplace_back();
        UIData &data = m_DrawLists[m_DrawListCount];
        data.Writes.clear();
        data.pTarget = m_Views.back().View.pTarget;

        // The contents entry goes in first, so copying the glyph writes, which the graph then
        // stops holding as pending, is the last thing that can fail
        m_Contents.push_back({ GfxViewContentType::UIDrawList, m_DrawListCount });
        Gem::Result result = static_cast<CUIGraph *>(pGraph)->CopyDrawList(data.Copy);
        if (Gem::Failed(result))
        {
            m_Contents.pop_back();
            return result;
        }
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }

    ++m_Views.back().ContentCount;
    ++m_DrawListCount;
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CRenderer::EndView()
{
    if (!m_InView)
        return Gem::Result::Unavailable;
    m_InView = false;
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
void CRenderer::RetainWrites(const std::vector<CUITextureWrite> &writes, const std::vector<uint8_t> &pixels)
{
    const size_t pixelBase = m_RetainedPixels.size();
    m_RetainedPixels.insert(m_RetainedPixels.end(), pixels.begin(), pixels.end());
    for (CUITextureWrite write : writes)
    {
        write.PixelOffset += pixelBase;
        m_RetainedWrites.push_back(std::move(write));
    }
}

//------------------------------------------------------------------------------------------------
void CRenderer::ResetFrame()
{
    m_Views.clear();
    m_Contents.clear();
    m_WorldCount = 0;
    for (uint32_t i = 0; i < m_DrawListCount; ++i)
    {
        m_DrawLists[i].Copy.Clear();
        m_DrawLists[i].Writes.clear();
    }
    m_DrawListCount = 0;
    m_Held.clear();
    m_InFrame = false;
    m_InView = false;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CRenderer::EndFrame()
{
    if (!m_InFrame || m_InView)
        return Gem::Result::Unavailable;

    Gem::Result result = Gem::Result::Success;
    bool retainedWritten = false;
    try
    {
        m_FrameViews.clear();
        for (const ViewData &view : m_Views)
            m_FrameViews.push_back({ view.View, m_Contents.data() + view.FirstContent, view.ContentCount });

        m_FrameWorlds.clear();
        for (uint32_t i = 0; i < m_WorldCount; ++i)
            m_FrameWorlds.push_back(m_Worlds[i].Desc);

        // The writes kept from failed frames go first, with the frame's first draw list, ahead
        // of every draw that reads them
        m_FrameDrawLists.clear();
        for (uint32_t i = 0; i < m_DrawListCount; ++i)
        {
            UIData &data = m_DrawLists[i];
            auto AddWrites = [&data](const std::vector<CUITextureWrite> &writes, const std::vector<uint8_t> &pixels)
            {
                for (const CUITextureWrite &write : writes)
                {
                    data.Writes.push_back({ write.pTexture.Get(), write.X, write.Y, write.Width, write.Height,
                        write.RowPitch, pixels.data() + write.PixelOffset });
                }
            };
            data.Writes.clear();
            if (i == 0)
            {
                AddWrites(m_RetainedWrites, m_RetainedPixels);
                retainedWritten = true;
            }
            AddWrites(data.Copy.Writes, data.Copy.Pixels);

            const CUIDrawListCopy &copy = data.Copy;
            GfxUIDrawList drawList;
            drawList.pTarget = data.pTarget;
            drawList.pPrimitives = copy.Primitives.data();
            drawList.PrimitiveCount = static_cast<uint32_t>(copy.Primitives.size());
            drawList.pBoxes = copy.Boxes.data();
            drawList.BoxCount = static_cast<uint32_t>(copy.Boxes.size());
            drawList.pGlyphRuns = copy.GlyphRuns.data();
            drawList.GlyphRunCount = static_cast<uint32_t>(copy.GlyphRuns.size());
            drawList.pGlyphs = copy.Glyphs.data();
            drawList.GlyphCount = static_cast<uint32_t>(copy.Glyphs.size());
            drawList.pTextureWrites = data.Writes.data();
            drawList.TextureWriteCount = static_cast<uint32_t>(data.Writes.size());
            m_FrameDrawLists.push_back(drawList);
        }

        GfxFrameDesc frame;
        frame.pViews = m_FrameViews.data();
        frame.ViewCount = static_cast<uint32_t>(m_FrameViews.size());
        frame.pWorlds = m_FrameWorlds.data();
        frame.WorldCount = static_cast<uint32_t>(m_FrameWorlds.size());
        frame.pUIDrawLists = m_FrameDrawLists.data();
        frame.UIDrawListCount = static_cast<uint32_t>(m_FrameDrawLists.size());
        result = m_pRenderQueue->ExecuteFrame(frame);
    }
    catch (const std::bad_alloc &)
    {
        result = Gem::Result::OutOfMemory;
    }

    if (Gem::Succeeded(result))
    {
        if (retainedWritten)
        {
            m_RetainedWrites.clear();
            m_RetainedPixels.clear();
        }
    }
    else
    {
        // A failed frame writes nothing, so its glyph writes go to the next frame
        try
        {
            for (uint32_t i = 0; i < m_DrawListCount; ++i)
                RetainWrites(m_DrawLists[i].Copy.Writes, m_DrawLists[i].Copy.Pixels);
        }
        catch (const std::bad_alloc &)
        {
            Canvas::LogError(m_pEngine->GetLogger(),
                "XRenderer::EndFrame: the glyph writes of a failed frame could not be kept; text may draw with missing glyphs");
        }
    }

    ResetFrame();
    return result;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CRenderer::Present(XGfxSwapChain *pSwapChain)
{
    return m_pRenderQueue->Present(pSwapChain);
}

}
