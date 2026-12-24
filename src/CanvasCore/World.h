//================================================================================================
// World
//================================================================================================

#pragma once

#include "Engine.h"
#include "SceneGraph.h"

namespace Canvas
{

//------------------------------------------------------------------------------------------------
class CWorld :
    public TObject<XWorld>
{
private:
    Gem::TGemPtr<XGfxDevice> m_pDevice;

    // The world's scene graph, which it creates with itself and holds for its whole life
    Gem::TGemPtr<CSceneGraph> m_pSceneGraph;

    // The world's UI graphs, in creation order, which is their draw order.
    std::vector<Gem::TGemPtr<XUIGraph>> m_UIGraphs;

    // Deletes the scene graph's queued world objects and the UI graphs' queued nodes, then
    // updates the world objects and UI graphs.
    Gem::Result UpdateContents(float dtime);

    // Whether Update is running, which a handler or other code Update calls may not call again.
    bool m_Updating = false;

    // The thread that created the world.  Update is bound to it, and so are the world's scene
    // graph and UI graphs.
    std::thread::id m_CallbackThread = std::this_thread::get_id();

public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XObject)
        GEM_INTERFACE_ENTRY(XWorld)
    END_GEM_INTERFACE_MAP()

    CWorld(XEngine *pEngine, XGfxDevice *pDevice);

    void Initialize();
    void Uninitialize();

    CSceneGraph *GetSceneGraphImpl() const { return m_pSceneGraph.Get(); }

public: // XWorld methods
    GEMMETHOD_(XGfxDevice *, GetDevice)() final
    {
        return m_pDevice.Get();
    }

    GEMMETHOD_(XSceneGraph *, GetSceneGraph)() final
    {
        return m_pSceneGraph.Get();
    }

    GEMMETHOD(EmplaceUIGraph)(_Out_opt_ XUIGraph **ppGraph) final;
    GEMMETHOD(RemoveUIGraph)(XUIGraph *pGraph) final;

    GEMMETHOD(Update)(float dtime) final;
};

}
