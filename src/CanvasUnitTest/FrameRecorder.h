//================================================================================================
// FrameRecorder - A render queue that records the frame descriptions it receives and draws
// nothing, and a device that hands it out as its render queue
//
// RecordingDevice forwards everything else to a CanvasGfx12 device, so renderers, worlds, and UI
// graphs created with it build real GPU resources while no GPU work is dispatched.
// RendererFixture holds an engine, both devices, and a renderer of the recording device.
//================================================================================================

#pragma once

namespace CanvasUnitTest
{

// A frame description, copied
struct RecordedView
{
    Canvas::GfxViewDesc View;
    std::vector<Canvas::GfxViewContent> Contents;
};

struct RecordedWorld
{
    Canvas::GfxWorldDesc Desc;
    std::vector<Canvas::GfxMeshItem> MeshItems;
    std::vector<Canvas::GfxLightItem> LightItems;
    std::vector<uint32_t> ShadowCasters;
};

struct RecordedDrawList
{
    Canvas::XGfxSurface *pTarget = nullptr;
    std::vector<Canvas::GfxUIPrimitive> Primitives;
    std::vector<Canvas::GfxUIBox> Boxes;
    std::vector<Canvas::GfxUIGlyphRun> GlyphRuns;
    std::vector<Canvas::GfxUIGlyph> Glyphs;
    std::vector<Canvas::GfxUISurfaceWrite> SurfaceWrites;
};

struct RecordedFrame
{
    std::vector<RecordedView> Views;
    std::vector<RecordedWorld> Worlds;
    std::vector<RecordedDrawList> DrawLists;
};

// A render queue that records the frame descriptions it receives and draws nothing.  Each
// ExecuteFrame returns FrameResult.
class FrameRecorder : public Gem::TGeneric<Canvas::XGfxRenderQueue>
{
public:
    std::vector<RecordedFrame> Frames;
    Gem::Result FrameResult = Gem::Result::Success;

    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(Canvas::XGfxRenderQueue)
        GEM_INTERFACE_ENTRY(Canvas::XObject)
    END_GEM_INTERFACE_MAP()

    void Initialize() {}

    GEMMETHOD_(const char *, GetName)() final { return "FrameRecorder"; }
    GEMMETHOD_(void, SetName)(const char *) final {}
    GEMMETHOD_(Canvas::XEngine *, GetEngine)() final { return nullptr; }
    GEMMETHOD_(const char *, GetTypeName)() final { return "FrameRecorder"; }
    GEMMETHOD(Register)(Canvas::XEngine *) final { return Gem::Result::NotImplemented; }
    GEMMETHOD(Unregister)() final { return Gem::Result::NotImplemented; }

    GEMMETHOD(ExecuteFrame)(const Canvas::GfxFrameDesc &frame) final
    {
        RecordedFrame recorded;
        for (uint32_t i = 0; i < frame.ViewCount; ++i)
        {
            const Canvas::GfxFrameView &view = frame.pViews[i];
            recorded.Views.push_back({ view.View, { view.pContents, view.pContents + view.ContentCount } });
        }
        for (uint32_t i = 0; i < frame.WorldCount; ++i)
        {
            const Canvas::GfxWorldDesc &world = frame.pWorlds[i];
            RecordedWorld copy;
            copy.Desc = world;
            copy.MeshItems.assign(world.pMeshItems, world.pMeshItems + world.MeshItemCount);
            copy.LightItems.assign(world.pLightItems, world.pLightItems + world.LightItemCount);
            copy.ShadowCasters.assign(world.pShadowCasters, world.pShadowCasters + world.ShadowCasterCount);
            recorded.Worlds.push_back(std::move(copy));
        }
        for (uint32_t i = 0; i < frame.UIDrawListCount; ++i)
        {
            const Canvas::GfxUIDrawList &drawList = frame.pUIDrawLists[i];
            RecordedDrawList copy;
            copy.pTarget = drawList.pTarget;
            copy.Primitives.assign(drawList.pPrimitives, drawList.pPrimitives + drawList.PrimitiveCount);
            copy.Boxes.assign(drawList.pBoxes, drawList.pBoxes + drawList.BoxCount);
            copy.GlyphRuns.assign(drawList.pGlyphRuns, drawList.pGlyphRuns + drawList.GlyphRunCount);
            copy.Glyphs.assign(drawList.pGlyphs, drawList.pGlyphs + drawList.GlyphCount);
            copy.SurfaceWrites.assign(drawList.pSurfaceWrites, drawList.pSurfaceWrites + drawList.SurfaceWriteCount);
            recorded.DrawLists.push_back(std::move(copy));
        }
        Frames.push_back(std::move(recorded));
        return FrameResult;
    }
    GEMMETHOD(Present)(Canvas::XGfxSwapChain *) final { return Gem::Result::Success; }

    GEMMETHOD(FlushAndPresent)(Canvas::XGfxSwapChain *) final { return Gem::Result::NotImplemented; }
    GEMMETHOD(BeginFrame)(Canvas::XGfxSwapChain *) final { return Gem::Result::NotImplemented; }
    GEMMETHOD(EndFrame)() final { return Gem::Result::NotImplemented; }
    GEMMETHOD(SubmitForRender)(Canvas::XSceneNode *) final { return Gem::Result::NotImplemented; }
    GEMMETHOD(SubmitUIDrawList)(const Canvas::GfxUIDrawList &) final { return Gem::Result::NotImplemented; }
    GEMMETHOD_(void, SetActiveCamera)(Canvas::XCamera *) final {}
    GEMMETHOD(SetVisibleLights)(Canvas::XLight *const *, size_t) final { return Gem::Result::NotImplemented; }
    GEMMETHOD_(void, SetBackground)(const Canvas::GfxBackgroundDesc *) final {}
    GEMMETHOD_(void, SetGeometryWireframe)(bool) final {}
    GEMMETHOD_(bool, GetGeometryWireframe)() const final { return false; }
    GEMMETHOD(FinalizeUploadAsShaderResource)(Canvas::XGfxSurface *) final { return Gem::Result::NotImplemented; }
};

// A device that forwards to a CanvasGfx12 device, with a frame recorder as its render queue
class RecordingDevice : public Gem::TGeneric<Canvas::XGfxDevice>
{
public:
    Gem::TGemPtr<Canvas::XGfxDevice> pInner;
    Gem::TGemPtr<FrameRecorder> pRecorder;

    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(Canvas::XGfxDevice)
        GEM_INTERFACE_ENTRY(Canvas::XObject)
    END_GEM_INTERFACE_MAP()

    explicit RecordingDevice(Canvas::XGfxDevice *pDevice) : pInner(pDevice)
    {
        Gem::ThrowGemError(Gem::TGenericImpl<FrameRecorder>::Create(&pRecorder));
    }
    void Initialize() {}

    GEMMETHOD_(const char *, GetName)() final { return "RecordingDevice"; }
    GEMMETHOD_(void, SetName)(const char *) final {}
    GEMMETHOD_(Canvas::XEngine *, GetEngine)() final { return pInner->GetEngine(); }
    GEMMETHOD_(const char *, GetTypeName)() final { return "RecordingDevice"; }
    GEMMETHOD(Register)(Canvas::XEngine *) final { return Gem::Result::NotImplemented; }
    GEMMETHOD(Unregister)() final { return Gem::Result::NotImplemented; }

    GEMMETHOD_(Canvas::XGfxRenderQueue *, GetRenderQueue)() final { return pRecorder.Get(); }
    GEMMETHOD(CreateSwapChain)(const Canvas::NativeWindow &, bool, Canvas::XGfxSwapChain **, Canvas::GfxFormat, uint32_t) final { return Gem::Result::NotImplemented; }
    GEMMETHOD(CreateMaterial)(Canvas::XGfxMaterial **ppMaterial) final { return pInner->CreateMaterial(ppMaterial); }
    GEMMETHOD(CreateSurface)(const Canvas::GfxSurfaceDesc &desc, Canvas::XGfxSurface **ppSurface) final { return pInner->CreateSurface(desc, ppSurface); }
    GEMMETHOD(CreateBuffer)(uint64_t size, Canvas::GfxMemoryUsage usage, Canvas::XGfxBuffer **ppBuffer) final { return pInner->CreateBuffer(size, usage, ppBuffer); }
    GEMMETHOD(CreateMeshData)(const Canvas::MeshDataDesc &desc, Canvas::XGfxMeshData **ppMesh) final { return pInner->CreateMeshData(desc, ppMesh); }
    GEMMETHOD(CreateDebugMeshData)(uint32_t vertexCount, const Canvas::Math::FloatVector4 *positions, const Canvas::Math::FloatVector4 *normals, Canvas::XGfxMeshData **ppMesh, const char *name) final
    {
        return pInner->CreateDebugMeshData(vertexCount, positions, normals, ppMesh, name);
    }
    GEMMETHOD(AllocateStructuredBuffer)(uint32_t count, uint32_t stride, const void *pData, Canvas::XGfxRenderQueue *pRQ, Canvas::GfxResourceAllocation &inOut) final
    {
        return pInner->AllocateStructuredBuffer(count, stride, pData, pRQ, inOut);
    }
    GEMMETHOD(FlushUploads)() final { return pInner->FlushUploads(); }
    GEMMETHOD(UploadTextureRegion)(Canvas::XGfxSurface *pDst, uint32_t subresource, uint32_t x, uint32_t y, uint32_t width, uint32_t height, const void *pData, uint32_t rowPitch) final
    {
        return pInner->UploadTextureRegion(pDst, subresource, x, y, width, height, pData, rowPitch);
    }
    GEMMETHOD_(void, SetDebugMessageSeverity)(Canvas::GfxDebugSeverity severity) final { pInner->SetDebugMessageSeverity(severity); }
    GEMMETHOD_(uint64_t, GetMeshBoundsGeneration)() const final { return pInner->GetMeshBoundsGeneration(); }
};

// An engine, a CanvasGfx12 device, a recording device over it, and a renderer of the recording
// device
struct RendererFixture
{
    Gem::TGemPtr<Canvas::XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pGfxDevice;
    Gem::TGemPtr<RecordingDevice> pDevice;
    Gem::TGemPtr<Canvas::XRenderer> pRenderer;

    FrameRecorder &Recorder() { return *pDevice->pRecorder; }

    void Create()
    {
        CreateTestEngineAndDevice(pEngine, pGfxDevice);
        ASSERT_TRUE(Succeeded(Gem::TGenericImpl<RecordingDevice>::Create(&pDevice, pGfxDevice.Get())));
        ASSERT_TRUE(Succeeded(pEngine->CreateRenderer(pDevice, &pRenderer)));
    }

    Gem::TGemPtr<Canvas::XGfxSurface> MakeTarget(uint32_t width, uint32_t height, Canvas::GfxSurfaceFlags flags = Canvas::GfxSurfaceFlags::RenderTarget)
    {
        Gem::TGemPtr<Canvas::XGfxSurface> pSurface;
        EXPECT_TRUE(Succeeded(pDevice->CreateSurface(
            Canvas::GfxSurfaceDesc::SurfaceDesc2D(Canvas::GfxFormat::R8G8B8A8_UNorm, width, height, flags), &pSurface)));
        return pSurface;
    }
};

} // namespace CanvasUnitTest
