//================================================================================================
// Renderer - turns frame sequences into frame descriptions for a device's render queue
//================================================================================================

#pragma once

#include "Engine.h"
#include "UIDrawList.h"

namespace Canvas
{

//------------------------------------------------------------------------------------------------
class CRenderer :
    public TObject<XRenderer>
{
public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XRenderer)
        GEM_INTERFACE_ENTRY(XObject)
    END_GEM_INTERFACE_MAP()

    CRenderer(XEngine *pEngine, XGfxDevice *pDevice);

    void Initialize() {}
    void Uninitialize() {}

    GEMMETHOD_(XGfxDevice *, GetDevice)() final { return m_pDevice.Get(); }
    GEMMETHOD(BeginFrame)() final;
    GEMMETHOD(BeginView)(const GfxViewDesc &view) final;
    GEMMETHOD(RenderSceneGraph)(XCamera *pCamera) final;
    GEMMETHOD(RenderUIGraph)(XUIGraph *pGraph) final;
    GEMMETHOD(EndView)() final;
    GEMMETHOD(EndFrame)() final;
    GEMMETHOD(Present)(XGfxSwapChain *pSwapChain) final;
    GEMMETHOD_(bool, GetGeometryWireframe)() final { return m_GeometryWireframe; }
    GEMMETHOD_(void, SetGeometryWireframe)(bool wireframe) final { m_GeometryWireframe = wireframe; }

private:
    // A world description of the frame and the arrays it points into.  A skinned item's palette
    // is at its offset in Palettes, or SIZE_MAX for an unskinned item.
    struct WorldData
    {
        GfxWorldDesc Desc;
        std::vector<GfxMeshItem> MeshItems;
        std::vector<size_t> PaletteOffsets;
        std::vector<Math::FloatMatrix4x4> Palettes;
        std::vector<GfxLightItem> LightItems;
        std::vector<uint32_t> ShadowCasters;

        void Clear();
    };

    // A draw list of the frame: its copy, the target of the view it was rendered into, and the
    // surface writes ExecuteFrame receives
    struct UIData
    {
        CUIDrawListCopy Copy;
        XGfxSurface *pTarget = nullptr;
        std::vector<GfxUISurfaceWrite> Writes;
    };

    // A view of the frame: its contents are m_Contents[FirstContent, FirstContent + ContentCount)
    struct ViewData
    {
        GfxViewDesc View;
        uint32_t Width = 0;
        uint32_t Height = 0;
        size_t FirstContent = 0;
        uint32_t ContentCount = 0;
    };

    // Adds to data a mesh item for each material group of pMesh's mesh data, with flags.
    // Returns the index of the first, and the count, which is 0 for a mesh with no mesh data.
    std::pair<uint32_t, uint32_t> AddMeshItems(WorldData &data, XMeshInstance *pMesh, GfxMeshItemFlags flags);

    // Ends the frame, releasing what it holds, whether or not it was executed
    void ResetFrame();

    // Writes of a frame that failed, kept with their pixels for the next frame to write, since
    // the UI graphs no longer hold them as pending
    void RetainWrites(const std::vector<CUISurfaceWrite> &writes, const std::vector<uint8_t> &pixels);

    Gem::TGemPtr<XGfxDevice> m_pDevice;
    XGfxRenderQueue *m_pRenderQueue = nullptr; // Weak pointer: the device holds it

    bool m_InFrame = false;
    bool m_InView = false;
    bool m_GeometryWireframe = false;

    // The frame's views, contents, world descriptions, and draw lists.  The world and draw list
    // slots last between frames to keep their arrays; the counts say how many the frame uses.
    std::vector<ViewData> m_Views;
    std::vector<GfxViewContent> m_Contents;
    std::vector<WorldData> m_Worlds;
    uint32_t m_WorldCount = 0;
    std::vector<UIData> m_DrawLists;
    uint32_t m_DrawListCount = 0;

    // The device resources and surfaces the frame refers to, held until it ends
    std::vector<Gem::TGemPtr<Gem::XGeneric>> m_Held;

    // Writes that no frame has written yet, with their pixels
    std::vector<CUISurfaceWrite> m_RetainedWrites;
    std::vector<uint8_t> m_RetainedPixels;

    // Reused across calls to avoid allocation
    std::vector<XMeshInstance *> m_VisibleMeshes;
    std::vector<XLight *> m_VisibleLights;
    std::vector<XMeshInstance *> m_Casters;
    std::unordered_map<XMeshInstance *, std::pair<uint32_t, uint32_t>> m_MeshItemRanges;
    std::vector<GfxFrameView> m_FrameViews;
    std::vector<GfxWorldDesc> m_FrameWorlds;
    std::vector<GfxUIDrawList> m_FrameDrawLists;
};

}
