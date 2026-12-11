//================================================================================================
// RendererTest -- XRenderer checks a frame sequence and turns it into the frame description its
// device's render queue receives.
//
// Renderers draw with a device that forwards to the CanvasGfx12 device but hands out a render
// queue that records each frame description and draws nothing.  No GPU work is dispatched.
//================================================================================================

#include "pch.h"

#include <fstream>
#include <iterator>

using namespace Canvas;
using namespace Canvas::Math;

namespace CanvasUnitTest
{

namespace
{

// A frame description, copied
struct RecordedView
{
    GfxViewDesc View;
    std::vector<GfxViewContent> Contents;
};

struct RecordedWorld
{
    GfxWorldDesc Desc;
    std::vector<GfxMeshItem> MeshItems;
    std::vector<GfxLightItem> LightItems;
    std::vector<uint32_t> ShadowCasters;
};

struct RecordedDrawList
{
    XGfxSurface *pTarget = nullptr;
    std::vector<GfxUIBox> Boxes;
    std::vector<GfxUIGlyphRun> GlyphRuns;
    std::vector<GfxUISurfaceWrite> SurfaceWrites;
};

struct RecordedFrame
{
    std::vector<RecordedView> Views;
    std::vector<RecordedWorld> Worlds;
    std::vector<RecordedDrawList> DrawLists;
};

// A render queue that records the frame descriptions it receives and draws nothing.  Each
// ExecuteFrame returns FrameResult.
class FrameRecorder : public Gem::TGeneric<XGfxRenderQueue>
{
public:
    std::vector<RecordedFrame> Frames;
    Gem::Result FrameResult = Gem::Result::Success;

    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XGfxRenderQueue)
        GEM_INTERFACE_ENTRY(XObject)
    END_GEM_INTERFACE_MAP()

    void Initialize() {}

    GEMMETHOD_(const char *, GetName)() final { return "FrameRecorder"; }
    GEMMETHOD_(void, SetName)(const char *) final {}
    GEMMETHOD_(XEngine *, GetEngine)() final { return nullptr; }
    GEMMETHOD_(const char *, GetTypeName)() final { return "FrameRecorder"; }
    GEMMETHOD(Register)(XEngine *) final { return Gem::Result::NotImplemented; }
    GEMMETHOD(Unregister)() final { return Gem::Result::NotImplemented; }

    GEMMETHOD(ExecuteFrame)(const GfxFrameDesc &frame) final
    {
        RecordedFrame recorded;
        for (uint32_t i = 0; i < frame.ViewCount; ++i)
        {
            const GfxFrameView &view = frame.pViews[i];
            recorded.Views.push_back({ view.View, { view.pContents, view.pContents + view.ContentCount } });
        }
        for (uint32_t i = 0; i < frame.WorldCount; ++i)
        {
            const GfxWorldDesc &world = frame.pWorlds[i];
            RecordedWorld copy;
            copy.Desc = world;
            copy.MeshItems.assign(world.pMeshItems, world.pMeshItems + world.MeshItemCount);
            copy.LightItems.assign(world.pLightItems, world.pLightItems + world.LightItemCount);
            copy.ShadowCasters.assign(world.pShadowCasters, world.pShadowCasters + world.ShadowCasterCount);
            recorded.Worlds.push_back(std::move(copy));
        }
        for (uint32_t i = 0; i < frame.UIDrawListCount; ++i)
        {
            const GfxUIDrawList &drawList = frame.pUIDrawLists[i];
            RecordedDrawList copy;
            copy.pTarget = drawList.pTarget;
            copy.Boxes.assign(drawList.pBoxes, drawList.pBoxes + drawList.BoxCount);
            copy.GlyphRuns.assign(drawList.pGlyphRuns, drawList.pGlyphRuns + drawList.GlyphRunCount);
            copy.SurfaceWrites.assign(drawList.pSurfaceWrites, drawList.pSurfaceWrites + drawList.SurfaceWriteCount);
            recorded.DrawLists.push_back(std::move(copy));
        }
        Frames.push_back(std::move(recorded));
        return FrameResult;
    }
    GEMMETHOD(Present)(XGfxSwapChain *) final { return Gem::Result::Success; }

    GEMMETHOD(FlushAndPresent)(XGfxSwapChain *) final { return Gem::Result::NotImplemented; }
    GEMMETHOD(BeginFrame)(XGfxSwapChain *) final { return Gem::Result::NotImplemented; }
    GEMMETHOD(EndFrame)() final { return Gem::Result::NotImplemented; }
    GEMMETHOD(SubmitForRender)(XSceneNode *) final { return Gem::Result::NotImplemented; }
    GEMMETHOD(SubmitUIDrawList)(const GfxUIDrawList &) final { return Gem::Result::NotImplemented; }
    GEMMETHOD_(void, SetActiveCamera)(XCamera *) final {}
    GEMMETHOD(SetVisibleLights)(XLight *const *, size_t) final { return Gem::Result::NotImplemented; }
    GEMMETHOD_(void, SetBackground)(const GfxBackgroundDesc *) final {}
    GEMMETHOD_(void, SetGeometryWireframe)(bool) final {}
    GEMMETHOD_(bool, GetGeometryWireframe)() const final { return false; }
    GEMMETHOD(FinalizeUploadAsShaderResource)(XGfxSurface *) final { return Gem::Result::NotImplemented; }
};

// A device that forwards to a CanvasGfx12 device, with a frame recorder as its render queue
class RecordingDevice : public Gem::TGeneric<XGfxDevice>
{
public:
    Gem::TGemPtr<XGfxDevice> pInner;
    Gem::TGemPtr<FrameRecorder> pRecorder;

    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XGfxDevice)
        GEM_INTERFACE_ENTRY(XObject)
    END_GEM_INTERFACE_MAP()

    explicit RecordingDevice(XGfxDevice *pDevice) : pInner(pDevice)
    {
        Gem::ThrowGemError(Gem::TGenericImpl<FrameRecorder>::Create(&pRecorder));
    }
    void Initialize() {}

    GEMMETHOD_(const char *, GetName)() final { return "RecordingDevice"; }
    GEMMETHOD_(void, SetName)(const char *) final {}
    GEMMETHOD_(XEngine *, GetEngine)() final { return pInner->GetEngine(); }
    GEMMETHOD_(const char *, GetTypeName)() final { return "RecordingDevice"; }
    GEMMETHOD(Register)(XEngine *) final { return Gem::Result::NotImplemented; }
    GEMMETHOD(Unregister)() final { return Gem::Result::NotImplemented; }

    GEMMETHOD_(XGfxRenderQueue *, GetRenderQueue)() final { return pRecorder.Get(); }
    GEMMETHOD(CreateSwapChain)(const NativeWindow &, bool, XGfxSwapChain **, GfxFormat, uint32_t) final { return Gem::Result::NotImplemented; }
    GEMMETHOD(CreateMaterial)(XGfxMaterial **ppMaterial) final { return pInner->CreateMaterial(ppMaterial); }
    GEMMETHOD(CreateSurface)(const GfxSurfaceDesc &desc, XGfxSurface **ppSurface) final { return pInner->CreateSurface(desc, ppSurface); }
    GEMMETHOD(CreateBuffer)(uint64_t size, GfxMemoryUsage usage, XGfxBuffer **ppBuffer) final { return pInner->CreateBuffer(size, usage, ppBuffer); }
    GEMMETHOD(CreateMeshData)(const MeshDataDesc &desc, XGfxMeshData **ppMesh) final { return pInner->CreateMeshData(desc, ppMesh); }
    GEMMETHOD(CreateDebugMeshData)(uint32_t vertexCount, const FloatVector4 *positions, const FloatVector4 *normals, XGfxMeshData **ppMesh, const char *name) final
    {
        return pInner->CreateDebugMeshData(vertexCount, positions, normals, ppMesh, name);
    }
    GEMMETHOD(AllocateStructuredBuffer)(uint32_t count, uint32_t stride, const void *pData, XGfxRenderQueue *pRQ, GfxResourceAllocation &inOut) final
    {
        return pInner->AllocateStructuredBuffer(count, stride, pData, pRQ, inOut);
    }
    GEMMETHOD(FlushUploads)() final { return pInner->FlushUploads(); }
    GEMMETHOD(UploadTextureRegion)(XGfxSurface *pDst, uint32_t subresource, uint32_t x, uint32_t y, uint32_t width, uint32_t height, const void *pData, uint32_t rowPitch) final
    {
        return pInner->UploadTextureRegion(pDst, subresource, x, y, width, height, pData, rowPitch);
    }
    GEMMETHOD_(void, SetDebugMessageSeverity)(GfxDebugSeverity severity) final { pInner->SetDebugMessageSeverity(severity); }
    GEMMETHOD_(uint64_t, GetMeshBoundsGeneration)() const final { return pInner->GetMeshBoundsGeneration(); }
};

// An engine, a CanvasGfx12 device, a recording device over it, and a renderer of the recording
// device
struct RendererFixture
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<XGfxDevice> pGfxDevice;
    Gem::TGemPtr<RecordingDevice> pDevice;
    Gem::TGemPtr<XRenderer> pRenderer;

    FrameRecorder &Recorder() { return *pDevice->pRecorder; }

    void Create()
    {
        CreateTestEngineAndDevice(pEngine, pGfxDevice);
        ASSERT_TRUE(Succeeded(Gem::TGenericImpl<RecordingDevice>::Create(&pDevice, pGfxDevice.Get())));
        ASSERT_TRUE(Succeeded(pEngine->CreateRenderer(pDevice, &pRenderer)));
    }

    Gem::TGemPtr<XGfxSurface> MakeTarget(uint32_t width, uint32_t height, GfxSurfaceFlags flags = GfxSurfaceFlags::RenderTarget)
    {
        Gem::TGemPtr<XGfxSurface> pSurface;
        EXPECT_TRUE(Succeeded(pDevice->CreateSurface(
            GfxSurfaceDesc::SurfaceDesc2D(GfxFormat::R8G8B8A8_UNorm, width, height, flags), &pSurface)));
        return pSurface;
    }
};

// A mesh instance with a one-unit triangle of debug mesh data, on a node at position under parent
Gem::TGemPtr<XMeshInstance> AddTriangle(RendererFixture &f, XSceneNode *pParent, const FloatVector4 &position)
{
    const FloatVector4 positions[] = {
        FloatVector4(0.0f, 0.0f, 0.0f, 1.0f), FloatVector4(0.0f, 1.0f, 0.0f, 1.0f), FloatVector4(0.0f, 0.0f, 1.0f, 1.0f) };
    const FloatVector4 normals[] = {
        FloatVector4(-1.0f, 0.0f, 0.0f, 0.0f), FloatVector4(-1.0f, 0.0f, 0.0f, 0.0f), FloatVector4(-1.0f, 0.0f, 0.0f, 0.0f) };
    Gem::TGemPtr<XGfxMeshData> pMeshData;
    EXPECT_TRUE(Succeeded(f.pDevice->CreateDebugMeshData(3, positions, normals, &pMeshData, "Triangle")));
    Gem::TGemPtr<XMeshInstance> pMesh;
    EXPECT_TRUE(Succeeded(f.pEngine->CreateMeshInstance(&pMesh)));
    pMesh->SetMeshData(pMeshData);
    Gem::TGemPtr<XSceneNode> pNode;
    EXPECT_TRUE(Succeeded(f.pEngine->CreateSceneNode(&pNode)));
    pNode->SetLocalTranslation(position);
    EXPECT_TRUE(Succeeded(pNode->BindElement(pMesh)));
    EXPECT_TRUE(Succeeded(pParent->AddChild(pNode)));
    return pMesh;
}

// A camera at the origin of a node under parent, looking along +X, with a 60 degree field of
// view from 0.1 to 100.  outNode receives the node.
Gem::TGemPtr<XCamera> AddCamera(RendererFixture &f, XSceneNode *pParent, Gem::TGemPtr<XSceneNode> &outNode)
{
    Gem::TGemPtr<XCamera> pCamera;
    EXPECT_TRUE(Succeeded(f.pEngine->CreateCamera(&pCamera, "Camera")));
    pCamera->SetFovAngle(PiF / 3.0f);
    pCamera->SetNearClip(0.1f);
    pCamera->SetFarClip(100.0f);
    Gem::TGemPtr<XSceneNode> pNode;
    EXPECT_TRUE(Succeeded(f.pEngine->CreateSceneNode(&pNode)));
    EXPECT_TRUE(Succeeded(pNode->BindElement(pCamera)));
    EXPECT_TRUE(Succeeded(pParent->AddChild(pNode)));
    outNode = pNode;
    return pCamera;
}

Gem::TGemPtr<XCamera> AddCamera(RendererFixture &f, XSceneNode *pParent)
{
    Gem::TGemPtr<XSceneNode> pNode;
    return AddCamera(f, pParent, pNode);
}

std::vector<uint8_t> LoadInter()
{
    std::ifstream file(CANVAS_FONT_INTER, std::ios::binary);
    EXPECT_TRUE(file.is_open()) << CANVAS_FONT_INTER;
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
}

} // namespace

//------------------------------------------------------------------------------------------------
TEST(RendererTest, CreateRenderer)
{
    RendererFixture f;
    f.Create();
    EXPECT_EQ(static_cast<XGfxDevice *>(f.pDevice.Get()), f.pRenderer->GetDevice());
    EXPECT_FALSE(f.pRenderer->GetGeometryWireframe());

    Gem::TGemPtr<XRenderer> pRenderer;
    EXPECT_EQ(Gem::Result::BadPointer, f.pEngine->CreateRenderer(f.pDevice, nullptr));
    XRenderer *pOut = reinterpret_cast<XRenderer *>(uintptr_t(1));
    EXPECT_EQ(Gem::Result::BadPointer, f.pEngine->CreateRenderer(nullptr, &pOut));
    EXPECT_EQ(nullptr, pOut);
}

//------------------------------------------------------------------------------------------------
TEST(RendererTest, FrameSequenceErrors)
{
    RendererFixture f;
    f.Create();
    XRenderer *r = f.pRenderer;
    auto pTarget = f.MakeTarget(64, 32);

    Gem::TGemPtr<XWorld> pWorld;
    ASSERT_TRUE(Succeeded(f.pEngine->CreateWorld(f.pDevice, &pWorld, "World")));
    auto pCamera = AddCamera(f, pWorld->GetRootNode());
    Gem::TGemPtr<XUIGraph> pGraph;
    ASSERT_TRUE(Succeeded(f.pEngine->CreateUIGraph(f.pDevice, &pGraph)));

    // Outside a frame
    EXPECT_EQ(Gem::Result::Unavailable, r->BeginView({ pTarget, {} }));
    EXPECT_EQ(Gem::Result::Unavailable, r->RenderSceneGraph(pCamera));
    EXPECT_EQ(Gem::Result::Unavailable, r->RenderUIGraph(pGraph));
    EXPECT_EQ(Gem::Result::Unavailable, r->EndView());
    EXPECT_EQ(Gem::Result::Unavailable, r->EndFrame());

    // In a frame, between views
    ASSERT_TRUE(Succeeded(r->BeginFrame()));
    EXPECT_EQ(Gem::Result::Unavailable, r->BeginFrame());
    EXPECT_EQ(Gem::Result::Unavailable, r->RenderSceneGraph(pCamera));
    EXPECT_EQ(Gem::Result::Unavailable, r->RenderUIGraph(pGraph));
    EXPECT_EQ(Gem::Result::Unavailable, r->EndView());

    // Targets and rectangles BeginView rejects, leaving the frame unchanged
    EXPECT_EQ(Gem::Result::BadPointer, r->BeginView({ nullptr, {} }));
    auto pTexture = f.MakeTarget(64, 32, GfxSurfaceFlags::ShaderResource);
    EXPECT_EQ(Gem::Result::InvalidArg, r->BeginView({ pTexture, {} })) << "not a render target";
    EXPECT_EQ(Gem::Result::InvalidArg, r->BeginView({ pTarget, { 10, 0, 10, 32 } })) << "no pixels";
    EXPECT_EQ(Gem::Result::InvalidArg, r->BeginView({ pTarget, { 0, 0, 65, 32 } })) << "past the target";
    EXPECT_EQ(Gem::Result::InvalidArg, r->BeginView({ pTarget, { 0, 0, 64, 33 } })) << "past the target";

    // In a view
    ASSERT_TRUE(Succeeded(r->BeginView({ pTarget, { 0, 0, 64, 32 } })));
    EXPECT_EQ(Gem::Result::Unavailable, r->BeginView({ pTarget, {} }));
    EXPECT_EQ(Gem::Result::Unavailable, r->EndFrame());
    EXPECT_EQ(Gem::Result::BadPointer, r->RenderSceneGraph(nullptr));
    EXPECT_EQ(Gem::Result::BadPointer, r->RenderUIGraph(nullptr));
    ASSERT_TRUE(Succeeded(r->EndView()));
    ASSERT_TRUE(Succeeded(r->EndFrame()));

    // The rejected calls left one empty view
    ASSERT_EQ(1u, f.Recorder().Frames.size());
    ASSERT_EQ(1u, f.Recorder().Frames[0].Views.size());
    EXPECT_EQ(pTarget.Get(), f.Recorder().Frames[0].Views[0].View.pTarget);
    EXPECT_TRUE(f.Recorder().Frames[0].Views[0].Contents.empty());
    EXPECT_EQ(64u, f.Recorder().Frames[0].Views[0].View.Rect.Right);

    // A frame with no view
    ASSERT_TRUE(Succeeded(r->BeginFrame()));
    ASSERT_TRUE(Succeeded(r->EndFrame()));
    ASSERT_EQ(2u, f.Recorder().Frames.size());
    EXPECT_TRUE(f.Recorder().Frames[1].Views.empty());
}

//------------------------------------------------------------------------------------------------
TEST(RendererTest, SceneGraphFollowsTheView)
{
    RendererFixture f;
    f.Create();
    XRenderer *r = f.pRenderer;
    auto pTarget = f.MakeTarget(400, 100);

    Gem::TGemPtr<XWorld> pWorld;
    ASSERT_TRUE(Succeeded(f.pEngine->CreateWorld(f.pDevice, &pWorld, "World")));
    XSceneNode *pRoot = pWorld->GetRootNode();
    Gem::TGemPtr<XSceneNode> pCameraNode;
    auto pCamera = AddCamera(f, pRoot, pCameraNode);
    auto pAhead = AddTriangle(f, pRoot, FloatVector4(10.0f, 0.0f, 0.0f, 1.0f));
    auto pBehind = AddTriangle(f, pRoot, FloatVector4(-20.0f, 0.0f, 0.0f, 1.0f));
    Gem::TGemPtr<XLight> pPoint;
    ASSERT_TRUE(Succeeded(f.pEngine->CreateLight(LightType::Point, &pPoint)));
    pPoint->SetRange(5.0f);
    Gem::TGemPtr<XSceneNode> pLightNode;
    ASSERT_TRUE(Succeeded(f.pEngine->CreateSceneNode(&pLightNode)));
    pLightNode->SetLocalTranslation(FloatVector4(10.0f, 0.0f, 2.0f, 1.0f));
    ASSERT_TRUE(Succeeded(pLightNode->BindElement(pPoint)));
    ASSERT_TRUE(Succeeded(pRoot->AddChild(pLightNode)));

    // Two views of different aspect ratios, one camera
    r->SetGeometryWireframe(true);
    ASSERT_TRUE(Succeeded(r->BeginFrame()));
    ASSERT_TRUE(Succeeded(r->BeginView({ pTarget, { 0, 0, 200, 100 } })));
    ASSERT_TRUE(Succeeded(r->RenderSceneGraph(pCamera)));
    ASSERT_TRUE(Succeeded(r->EndView()));
    ASSERT_TRUE(Succeeded(r->BeginView({ pTarget, { 200, 0, 250, 100 } })));
    ASSERT_TRUE(Succeeded(r->RenderSceneGraph(pCamera)));
    ASSERT_TRUE(Succeeded(r->EndView()));
    ASSERT_TRUE(Succeeded(r->EndFrame()));

    ASSERT_EQ(1u, f.Recorder().Frames.size());
    const RecordedFrame &frame = f.Recorder().Frames[0];
    ASSERT_EQ(2u, frame.Views.size());
    ASSERT_EQ(2u, frame.Worlds.size());
    ASSERT_EQ(1u, frame.Views[0].Contents.size());
    EXPECT_EQ(GfxViewContentType::World, frame.Views[0].Contents[0].Type);
    EXPECT_EQ(0u, frame.Views[0].Contents[0].Index);
    EXPECT_EQ(1u, frame.Views[1].Contents[0].Index);

    // The projection's aspect ratio is the view's: 2 for the first, 0.5 for the second
    const FloatMatrix4x4 &wide = frame.Worlds[0].Desc.Projection;
    const FloatMatrix4x4 &tall = frame.Worlds[1].Desc.Projection;
    EXPECT_NEAR(2.0f, wide[1][1] / wide[0][0], 1e-5f);
    EXPECT_NEAR(0.5f, tall[1][1] / tall[0][0], 1e-5f);

    // The mesh ahead draws; the one behind, with no light casting its shadow, is left out
    const RecordedWorld &world = frame.Worlds[0];
    ASSERT_EQ(1u, world.MeshItems.size());
    EXPECT_EQ(pAhead->GetMeshData(), world.MeshItems[0].pMeshData);
    EXPECT_EQ(GfxMeshItemFlags::None, world.MeshItems[0].Flags);
    ASSERT_EQ(1u, world.LightItems.size());
    EXPECT_EQ(LightType::Point, world.LightItems[0].Type);
    EXPECT_EQ(10.0f, world.LightItems[0].Position[0]);
    EXPECT_EQ(GfxWorldFlags::Wireframe, world.Desc.Flags);
    EXPECT_FALSE(world.Desc.ShadowBounds.IsEmpty());

    // A disabled light is left out
    pPoint->SetFlags(LightFlags::None);
    ASSERT_TRUE(Succeeded(r->BeginFrame()));
    ASSERT_TRUE(Succeeded(r->BeginView({ pTarget, {} })));
    ASSERT_TRUE(Succeeded(r->RenderSceneGraph(pCamera)));
    ASSERT_TRUE(Succeeded(r->EndView()));
    ASSERT_TRUE(Succeeded(r->EndFrame()));
    EXPECT_TRUE(f.Recorder().Frames[1].Worlds[0].LightItems.empty());

    // A camera whose node has left the scene graph, or that has no node, renders nothing
    ASSERT_TRUE(Succeeded(r->BeginFrame()));
    ASSERT_TRUE(Succeeded(r->BeginView({ pTarget, {} })));
    ASSERT_TRUE(Succeeded(pRoot->RemoveChild(pCameraNode)));
    EXPECT_EQ(Gem::Result::Unavailable, r->RenderSceneGraph(pCamera));
    Gem::TGemPtr<XCamera> pLoose;
    ASSERT_TRUE(Succeeded(f.pEngine->CreateCamera(&pLoose, "Loose")));
    EXPECT_EQ(Gem::Result::Unavailable, r->RenderSceneGraph(pLoose));

    // A world of another device
    Gem::TGemPtr<XWorld> pOther;
    ASSERT_TRUE(Succeeded(f.pEngine->CreateWorld(f.pGfxDevice, &pOther, "Other")));
    auto pOtherCamera = AddCamera(f, pOther->GetRootNode());
    EXPECT_EQ(Gem::Result::InvalidArg, r->RenderSceneGraph(pOtherCamera));
    ASSERT_TRUE(Succeeded(r->EndView()));
    ASSERT_TRUE(Succeeded(r->EndFrame()));
    EXPECT_TRUE(f.Recorder().Frames[2].Views[0].Contents.empty());
    EXPECT_TRUE(f.Recorder().Frames[2].Worlds.empty());
}

//------------------------------------------------------------------------------------------------
TEST(RendererTest, ShadowCastersOutsideTheView)
{
    RendererFixture f;
    f.Create();
    XRenderer *r = f.pRenderer;
    auto pTarget = f.MakeTarget(100, 100);

    Gem::TGemPtr<XWorld> pWorld;
    ASSERT_TRUE(Succeeded(f.pEngine->CreateWorld(f.pDevice, &pWorld, "World")));
    XSceneNode *pRoot = pWorld->GetRootNode();
    auto pCamera = AddCamera(f, pRoot);
    auto pAhead = AddTriangle(f, pRoot, FloatVector4(10.0f, 0.0f, 0.0f, 1.0f));
    auto pBehind = AddTriangle(f, pRoot, FloatVector4(-20.0f, 0.0f, 0.0f, 1.0f));

    // A directional light shining along +X, the camera's view direction, carries the shadow of
    // the mesh behind the camera into the view
    Gem::TGemPtr<XLight> pSun;
    ASSERT_TRUE(Succeeded(f.pEngine->CreateLight(LightType::Directional, &pSun)));
    pSun->SetFlags(LightFlags::Enabled | LightFlags::CastsShadows);
    Gem::TGemPtr<XSceneNode> pSunNode;
    ASSERT_TRUE(Succeeded(f.pEngine->CreateSceneNode(&pSunNode)));
    ASSERT_TRUE(Succeeded(pSunNode->BindElement(pSun)));
    ASSERT_TRUE(Succeeded(pRoot->AddChild(pSunNode)));

    ASSERT_TRUE(Succeeded(r->BeginFrame()));
    ASSERT_TRUE(Succeeded(r->BeginView({ pTarget, {} })));
    ASSERT_TRUE(Succeeded(r->RenderSceneGraph(pCamera)));
    ASSERT_TRUE(Succeeded(r->EndView()));
    ASSERT_TRUE(Succeeded(r->EndFrame()));

    const RecordedWorld &world = f.Recorder().Frames[0].Worlds[0];
    ASSERT_EQ(2u, world.MeshItems.size());
    EXPECT_EQ(pAhead->GetMeshData(), world.MeshItems[0].pMeshData);
    EXPECT_EQ(GfxMeshItemFlags::None, world.MeshItems[0].Flags);
    EXPECT_EQ(pBehind->GetMeshData(), world.MeshItems[1].pMeshData);
    EXPECT_EQ(GfxMeshItemFlags::ShadowsOnly, world.MeshItems[1].Flags);

    ASSERT_EQ(1u, world.LightItems.size());
    const GfxLightItem &sun = world.LightItems[0];
    EXPECT_EQ(1.0f, sun.Direction[0]);
    ASSERT_EQ(2u, sun.ShadowCasterCount);
    std::vector<uint32_t> casters(world.ShadowCasters.begin() + sun.FirstShadowCaster,
        world.ShadowCasters.begin() + sun.FirstShadowCaster + sun.ShadowCasterCount);
    std::sort(casters.begin(), casters.end());
    EXPECT_EQ(0u, casters[0]);
    EXPECT_EQ(1u, casters[1]);

    // The shadow bounds hold both meshes
    EXPECT_GE(-20.0f, world.Desc.ShadowBounds.Min[0]);
    EXPECT_LE(10.0f, world.Desc.ShadowBounds.Max[0]);
}

//------------------------------------------------------------------------------------------------
TEST(RendererTest, UIGraphDrawsAtItsBoundsInTheView)
{
    RendererFixture f;
    f.Create();
    XRenderer *r = f.pRenderer;
    auto pTarget = f.MakeTarget(640, 480);

    Gem::TGemPtr<XUIGraph> pGraph;
    ASSERT_TRUE(Succeeded(f.pEngine->CreateUIGraph(f.pDevice, &pGraph)));
    ASSERT_TRUE(Succeeded(pGraph->SetBounds({ 100, 50, 300, 150 })));
    Gem::TGemPtr<XUINode> pNode;
    ASSERT_TRUE(Succeeded(pGraph->CreateNode(nullptr, &pNode)));
    pNode->SetLocalPosition(FloatVector2(10.0f, 20.0f));
    pNode->SetSize(FloatVector2(15.0f, 5.0f));
    pNode->SetBackgroundColor(UIColor{ 1.0f, 1.0f, 1.0f, 1.0f });
    ASSERT_TRUE(Succeeded(pGraph->Update()));

    ASSERT_TRUE(Succeeded(r->BeginFrame()));
    ASSERT_TRUE(Succeeded(r->BeginView({ pTarget, { 0, 0, 320, 240 } })));
    ASSERT_TRUE(Succeeded(r->RenderUIGraph(pGraph)));
    ASSERT_TRUE(Succeeded(r->EndView()));
    ASSERT_TRUE(Succeeded(r->EndFrame()));

    const RecordedFrame &frame = f.Recorder().Frames[0];
    ASSERT_EQ(1u, frame.DrawLists.size());
    ASSERT_EQ(1u, frame.Views[0].Contents.size());
    EXPECT_EQ(GfxViewContentType::UIDrawList, frame.Views[0].Contents[0].Type);
    const RecordedDrawList &drawList = frame.DrawLists[0];
    EXPECT_EQ(pTarget.Get(), drawList.pTarget) << "the view's target";
    ASSERT_EQ(1u, drawList.Boxes.size());
    EXPECT_EQ(110.0f, drawList.Boxes[0].Rect.Left);
    EXPECT_EQ(70.0f, drawList.Boxes[0].Rect.Top);
    EXPECT_EQ(125.0f, drawList.Boxes[0].Rect.Right);
    EXPECT_EQ(75.0f, drawList.Boxes[0].Rect.Bottom);

    // A graph of another device
    Gem::TGemPtr<XUIGraph> pOther;
    ASSERT_TRUE(Succeeded(f.pEngine->CreateUIGraph(f.pGfxDevice, &pOther)));
    ASSERT_TRUE(Succeeded(r->BeginFrame()));
    ASSERT_TRUE(Succeeded(r->BeginView({ pTarget, {} })));
    EXPECT_EQ(Gem::Result::InvalidArg, r->RenderUIGraph(pOther));
    ASSERT_TRUE(Succeeded(r->EndView()));
    ASSERT_TRUE(Succeeded(r->EndFrame()));
    EXPECT_TRUE(f.Recorder().Frames[1].DrawLists.empty());
}

//------------------------------------------------------------------------------------------------
TEST(RendererTest, DrawsThroughTheDeviceQueue)
{
    // The CanvasGfx12 device's render queue accepts what the renderer describes: a world with a
    // mesh that only casts a shadow, and text over it
    RendererFixture f;
    f.Create();
    Gem::TGemPtr<XRenderer> pRenderer;
    ASSERT_TRUE(Succeeded(f.pEngine->CreateRenderer(f.pGfxDevice, &pRenderer)));
    Gem::TGemPtr<XGfxSurface> pTarget;
    ASSERT_TRUE(Succeeded(f.pGfxDevice->CreateSurface(GfxSurfaceDesc::SurfaceDesc2D(
        GfxFormat::R8G8B8A8_UNorm, 128, 64, GfxSurfaceFlags::RenderTarget | GfxSurfaceFlags::ShaderResource), &pTarget)));

    Gem::TGemPtr<XWorld> pWorld;
    ASSERT_TRUE(Succeeded(f.pEngine->CreateWorld(f.pGfxDevice, &pWorld, "World")));
    XSceneNode *pRoot = pWorld->GetRootNode();
    auto pCamera = AddCamera(f, pRoot);
    AddTriangle(f, pRoot, FloatVector4(10.0f, 0.0f, 0.0f, 1.0f));
    AddTriangle(f, pRoot, FloatVector4(-20.0f, 0.0f, 0.0f, 1.0f));
    Gem::TGemPtr<XLight> pSun;
    ASSERT_TRUE(Succeeded(f.pEngine->CreateLight(LightType::Directional, &pSun)));
    pSun->SetFlags(LightFlags::Enabled | LightFlags::CastsShadows);
    Gem::TGemPtr<XSceneNode> pSunNode;
    ASSERT_TRUE(Succeeded(f.pEngine->CreateSceneNode(&pSunNode)));
    ASSERT_TRUE(Succeeded(pSunNode->BindElement(pSun)));
    ASSERT_TRUE(Succeeded(pRoot->AddChild(pSunNode)));

    const std::vector<uint8_t> fontData = LoadInter();
    Gem::TGemPtr<XFont> pFont;
    ASSERT_TRUE(Succeeded(f.pEngine->CreateFont(fontData.data(), fontData.size(), "Inter", &pFont)));
    Gem::TGemPtr<XUIGraph> pGraph;
    ASSERT_TRUE(Succeeded(pWorld->CreateUIGraph(&pGraph)));
    ASSERT_TRUE(Succeeded(pGraph->SetBounds({ 64, 0, 128, 64 })));
    Gem::TGemPtr<XUITextElement> pText;
    ASSERT_TRUE(Succeeded(f.pEngine->CreateUITextElement(&pText)));
    pText->SetFont(pFont);
    pText->SetText("Hi");
    ASSERT_TRUE(Succeeded(pGraph->GetRootNode()->BindElement(pText)));
    ASSERT_TRUE(Succeeded(pWorld->Update(0.0f)));

    for (int frame = 0; frame < 4; ++frame)
    {
        ASSERT_TRUE(Succeeded(pRenderer->BeginFrame()));
        ASSERT_TRUE(Succeeded(pRenderer->BeginView({ pTarget, { 0, 0, 64, 64 } })));
        ASSERT_TRUE(Succeeded(pRenderer->RenderSceneGraph(pCamera)));
        ASSERT_TRUE(Succeeded(pRenderer->EndView()));
        ASSERT_TRUE(Succeeded(pRenderer->BeginView({ pTarget, {} })));
        ASSERT_TRUE(Succeeded(pRenderer->RenderUIGraph(pGraph)));
        ASSERT_TRUE(Succeeded(pRenderer->EndView()));
        EXPECT_EQ(Gem::Result::Success, pRenderer->EndFrame()) << "frame " << frame;
    }
}

//------------------------------------------------------------------------------------------------
TEST(RendererTest, GlyphWritesSurviveAFailedFrame)
{
    RendererFixture f;
    f.Create();
    XRenderer *r = f.pRenderer;
    auto pTarget = f.MakeTarget(320, 240);

    const std::vector<uint8_t> fontData = LoadInter();
    Gem::TGemPtr<XFont> pFont;
    ASSERT_TRUE(Succeeded(f.pEngine->CreateFont(fontData.data(), fontData.size(), "Inter", &pFont)));
    Gem::TGemPtr<XUIGraph> pGraph;
    ASSERT_TRUE(Succeeded(f.pEngine->CreateUIGraph(f.pDevice, &pGraph)));
    ASSERT_TRUE(Succeeded(pGraph->SetBounds({ 0, 0, 320, 240 })));
    Gem::TGemPtr<XUITextElement> pText;
    ASSERT_TRUE(Succeeded(f.pEngine->CreateUITextElement(&pText)));
    pText->SetFont(pFont);
    pText->SetText("Hi");
    ASSERT_TRUE(Succeeded(pGraph->GetRootNode()->BindElement(pText)));
    ASSERT_TRUE(Succeeded(pGraph->Update()));

    auto RenderFrame = [&]()
    {
        ASSERT_TRUE(Succeeded(r->BeginFrame()));
        ASSERT_TRUE(Succeeded(r->BeginView({ pTarget, {} })));
        ASSERT_TRUE(Succeeded(r->RenderUIGraph(pGraph)));
        ASSERT_TRUE(Succeeded(r->EndView()));
    };

    // The first frame carries the new glyphs' writes, and fails
    f.Recorder().FrameResult = Gem::Result::OutOfMemory;
    RenderFrame();
    EXPECT_EQ(Gem::Result::OutOfMemory, r->EndFrame());
    ASSERT_EQ(1u, f.Recorder().Frames.size());
    const size_t writeCount = f.Recorder().Frames[0].DrawLists[0].SurfaceWrites.size();
    ASSERT_GT(writeCount, 0u);
    EXPECT_FALSE(f.Recorder().Frames[0].DrawLists[0].GlyphRuns.empty());

    // The next frame writes them again, though the graph no longer holds them as pending
    f.Recorder().FrameResult = Gem::Result::Success;
    RenderFrame();
    ASSERT_TRUE(Succeeded(r->EndFrame()));
    EXPECT_EQ(writeCount, f.Recorder().Frames[1].DrawLists[0].SurfaceWrites.size());

    // Once a frame writes them, they are written no more
    RenderFrame();
    ASSERT_TRUE(Succeeded(r->EndFrame()));
    EXPECT_TRUE(f.Recorder().Frames[2].DrawLists[0].SurfaceWrites.empty());
}

}
