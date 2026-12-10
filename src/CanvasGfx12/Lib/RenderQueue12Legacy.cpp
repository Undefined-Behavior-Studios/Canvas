//================================================================================================
// RenderQueue12Legacy - BeginFrame through EndFrame and FlushAndPresent
//
// These calls build one frame description from scene nodes and per-frame setters: one view of
// the whole back buffer of BeginFrame's swap chain, drawing the submitted nodes' world and then
// the submitted UI draw lists.  EndFrame records it as ExecuteFrame records a view.
//================================================================================================

#include "pch.h"

#include "RenderQueue12.h"
#include "Surface12.h"
#include "SwapChain12.h"

namespace
{
    // A light's unit forward axis: row 0 of its node's world matrix, which scale above the node
    // leaves off unit length.  A degenerate axis falls back to +X.
    Canvas::Math::FloatVector4 LightAxis(const Canvas::Math::FloatMatrix4x4 &world)
    {
        const Canvas::Math::FloatVector4 axis = Canvas::Math::FloatVector4(world[0][0], world[0][1], world[0][2], 0.0f).Normalize();
        return axis.IsZero() ? Canvas::Math::FloatVector4(1.0f, 0.0f, 0.0f, 0.0f) : axis;
    }

    // A light item for a light, placed by the node it is attached to
    Canvas::GfxLightItem MakeLightItem(Canvas::XLight *pLight)
    {
        Canvas::GfxLightItem item;
        item.Type = pLight->GetType();
        item.Flags = pLight->GetFlags();
        item.Color = pLight->GetColor();
        item.Intensity = pLight->GetIntensity();
        item.Range = pLight->GetRange();
        pLight->GetAttenuation(&item.AttenuationConstant, &item.AttenuationLinear, &item.AttenuationQuadratic);
        pLight->GetSpotAngles(&item.SpotInnerAngle, &item.SpotOuterAngle);
        item.ShadowResolution = pLight->GetShadowResolution();
        pLight->GetShadowDepthBias(&item.ShadowConstantBias, &item.ShadowSlopeScaleBias, &item.ShadowNormalOffset);

        if (Canvas::XSceneNode *pNode = pLight->GetAttachedNode())
        {
            const Canvas::Math::FloatMatrix4x4 world = pNode->GetGlobalMatrix();
            item.Position = Canvas::Math::FloatVector4(world[3][0], world[3][1], world[3][2], 1.0f);
            item.Direction = LightAxis(world);
        }
        else
        {
            // A light without a node shines along +Y from the origin, and casts no shadows
            item.Direction = Canvas::Math::FloatVector4(0.0f, 1.0f, 0.0f, 0.0f);
            item.Flags = item.Flags & ~Canvas::LightFlags::CastsShadows;
        }
        return item;
    }
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CRenderQueue12::BeginFrame(Canvas::XGfxSwapChain *pSwapChain)
{
    if (!pSwapChain)
        return Gem::Result::BadPointer;

    try
    {
        // Draw lists submitted during the frame record their surface writes on the frame graph
        EnsureTaskGraphActive();
        m_pCurrentSwapChain = static_cast<CSwapChain12*>(pSwapChain);
        m_pCurrentSwapChain->m_BackBufferModified = true;
    }
    catch (...)
    {
        return ResultFromCurrentException();
    }
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CRenderQueue12::SubmitForRender(Canvas::XSceneNode *pNode)
{
    if (!pNode)
        return Gem::Result::InvalidArg;

    try
    {
        // Collect the node's enabled lights that pass the visible-light filter, and accumulate
        // every spatial element's world AABB into the shadow bounds
        const uint32_t elementCount = pNode->GetBoundElementCount();
        if (elementCount > 0)
        {
            const Canvas::Math::FloatMatrix4x4 nodeWorld = pNode->GetGlobalMatrix();
            for (uint32_t i = 0; i < elementCount; ++i)
            {
                Canvas::XSceneElement* pElement = pNode->GetBoundElement(i);

                Gem::TGemPtr<Canvas::XLight> pLight;
                if (SUCCEEDED(pElement->QueryInterface(&pLight)) &&
                    Canvas::HasAnyFlag(pLight->GetFlags(), Canvas::LightFlags::Enabled) &&
                    (!m_HasVisibleLightFilter || m_VisibleLightFilter.count(pLight.Get())))
                    m_LegacyLights.push_back(pLight.Get());

                const Canvas::Math::AABB localBounds = pElement->GetLocalBounds();
                if (!localBounds.IsEmpty())
                    m_FrameWorldBounds.ExpandToInclude(localBounds.Transform(nodeWorld));
            }
        }

        m_RenderableQueue.push_back(pNode);
    }
    catch (...)
    {
        return ResultFromCurrentException();
    }
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CRenderQueue12::SubmitUIDrawList(const Canvas::GfxUIDrawList &drawList)
{
    Canvas::XGfxSurface *pBackBuffer = m_pCurrentSwapChain ? m_pCurrentSwapChain->m_pSurface.Get() : nullptr;
    const Gem::Result result = ValidateUIDrawList(drawList, pBackBuffer);
    if (Gem::Failed(result))
        return result;
    return AddUIDrawList(drawList);
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(void) CRenderQueue12::SetActiveCamera(Canvas::XCamera *pCamera)
{
    m_pActiveCamera = pCamera;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CRenderQueue12::SetVisibleLights(Canvas::XLight* const* ppLights, size_t count)
{
    // The filter is installed by every call, including one with no lights, which drops every
    // light this frame.  EndFrame removes it.
    m_VisibleLightFilter.clear();
    m_HasVisibleLightFilter = true;

    if (ppLights == nullptr || count == 0)
        return Gem::Result::Success;

    try
    {
        m_VisibleLightFilter.reserve(count);
        for (size_t i = 0; i < count; ++i)
        {
            if (ppLights[i])
                m_VisibleLightFilter.insert(ppLights[i]);
        }
    }
    catch (...)
    {
        // An empty filter drops every light, so no light outside the view gets through.
        m_VisibleLightFilter.clear();
        return ResultFromCurrentException();
    }
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(void) CRenderQueue12::SetBackground(const Canvas::GfxBackgroundDesc *pDesc)
{
    if (pDesc)
    {
        m_Background    = *pDesc;
        m_pSkyCubeA     = pDesc->pSkyboxCubemapA;
        m_pSkyCubeB     = pDesc->pSkyboxCubemapB;
        m_pStarsCube    = pDesc->pStarsCubemap;
        m_pMoonTexture  = pDesc->pMoonTexture;
    }
    else
    {
        m_Background    = {};
        m_pSkyCubeA     = nullptr;
        m_pSkyCubeB     = nullptr;
        m_pStarsCube    = nullptr;
        m_pMoonTexture  = nullptr;
    }
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(void) CRenderQueue12::SetGeometryWireframe(bool wireframe)
{
    m_LegacyWireframe = wireframe;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(bool) CRenderQueue12::GetGeometryWireframe() const
{
    return m_LegacyWireframe;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CRenderQueue12::EndFrame()
{
    if (!m_pCurrentSwapChain)
        return Gem::Result::Unavailable;

    Gem::Result result = Gem::Result::Success;
    try
    {
        // A mesh item for each material group of each submitted mesh instance with mesh data,
        // with the instance's skin palette, computed once for all its groups
        std::vector<Canvas::GfxMeshItem> meshItems;
        std::vector<Canvas::Math::FloatMatrix4x4> palettes;
        std::vector<size_t> paletteOffsets;
        for (Canvas::XSceneNode *pNode : m_RenderableQueue)
        {
            const Canvas::Math::FloatMatrix4x4 global = pNode->GetGlobalMatrix();
            const uint32_t elementCount = pNode->GetBoundElementCount();
            for (uint32_t i = 0; i < elementCount; ++i)
            {
                Gem::TGemPtr<Canvas::XMeshInstance> pMeshInstance;
                if (FAILED(pNode->GetBoundElement(i)->QueryInterface(&pMeshInstance)))
                    continue;
                Canvas::XGfxMeshData *pMeshData = pMeshInstance->GetMeshData();
                if (!pMeshData)
                    continue;

                const uint32_t boneCount = pMeshInstance->GetSkinBoneCount();
                size_t paletteOffset = SIZE_MAX;
                if (boneCount > 0)
                {
                    paletteOffset = palettes.size();
                    palettes.resize(paletteOffset + boneCount);
                    Gem::ThrowGemError(pMeshInstance->ComputeSkinMatrices(&palettes[paletteOffset], boneCount));
                }

                Canvas::GfxMeshItem item;
                item.pMeshData = pMeshData;
                item.World = global;
                item.Bounds = pMeshInstance->GetLocalBounds().Transform(global);
                item.SkinBoneCount = boneCount;
                for (uint32_t g = 0; g < pMeshData->GetNumMaterialGroups(); ++g)
                {
                    item.MaterialGroup = g;
                    meshItems.push_back(item);
                    paletteOffsets.push_back(paletteOffset);
                }
            }
        }
        for (size_t i = 0; i < meshItems.size(); ++i)
        {
            if (paletteOffsets[i] != SIZE_MAX)
                meshItems[i].pSkinPalette = &palettes[paletteOffsets[i]];
        }

        // A light item for each submitted light.  A shadow-casting directional light casts the
        // shadows of every mesh item.
        std::vector<Canvas::GfxLightItem> lightItems;
        std::vector<uint32_t> shadowCasters;
        for (Canvas::XLight *pLight : m_LegacyLights)
        {
            Canvas::GfxLightItem item = MakeLightItem(pLight);
            if (Canvas::HasAnyFlag(item.Flags, Canvas::LightFlags::CastsShadows) &&
                item.Type == Canvas::LightType::Directional)
            {
                item.FirstShadowCaster = static_cast<uint32_t>(shadowCasters.size());
                item.ShadowCasterCount = static_cast<uint32_t>(meshItems.size());
                for (uint32_t m = 0; m < meshItems.size(); ++m)
                    shadowCasters.push_back(m);
            }
            lightItems.push_back(item);
        }

        Canvas::GfxWorldDesc world;
        if (m_pActiveCamera)
        {
            world.View = m_pActiveCamera->GetViewMatrix();
            world.Projection = m_pActiveCamera->GetProjectionMatrix();
            world.FovAngle = m_pActiveCamera->GetFovAngle();
            world.ExposureStops = m_pActiveCamera->GetExposureStops();
        }
        world.Background = m_Background;
        world.Flags = m_LegacyWireframe ? Canvas::GfxWorldFlags::Wireframe : Canvas::GfxWorldFlags::None;
        world.pMeshItems = meshItems.data();
        world.MeshItemCount = static_cast<uint32_t>(meshItems.size());
        world.pLightItems = lightItems.data();
        world.LightItemCount = static_cast<uint32_t>(lightItems.size());
        world.pShadowCasters = shadowCasters.data();
        world.ShadowCasterCount = static_cast<uint32_t>(shadowCasters.size());
        world.ShadowBounds = m_FrameWorldBounds;

        for (const Canvas::GfxMeshItem &item : meshItems)
            Gem::ThrowGemError(ValidateMeshItem(item));

        const ViewTarget view = BeginView({ m_pCurrentSwapChain->m_pSurface.Get(), {} });
        PrepareWorldTargets(view.Width, view.Height);
        RecordWorld(world, view);
        DrawUI(view);
    }
    catch (...)
    {
        result = ResultFromCurrentException();
        ResetWorldState();
        try
        {
            // The frame graph may hold surface writes to the held surfaces
            ReleaseUIDrawLists();
        }
        catch (...)
        {
            // ReleaseUIDrawLists cleared the primitives and kept the surfaces held
        }
    }

    m_RenderableQueue.clear();
    m_LegacyLights.clear();
    m_FrameWorldBounds.Reset();
    m_VisibleLightFilter.clear();
    m_HasVisibleLightFilter = false;
    m_pCurrentSwapChain = nullptr;
    m_pActiveCamera = nullptr;
    return result;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CRenderQueue12::FlushAndPresent(Canvas::XGfxSwapChain *pSwapChain)
{
    try
    {
        Flush();
        PresentBackBuffer(static_cast<CSwapChain12*>(pSwapChain));
    }
    catch (...)
    {
        return ResultFromCurrentException();
    }
    return Gem::Result::Success;
}
