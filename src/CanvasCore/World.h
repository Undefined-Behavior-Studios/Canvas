//================================================================================================
// World
//================================================================================================

#pragma once

#include "Engine.h"
#include "EventSource.h"
#include "SceneGraph.h"
#include "WorldCuller.h"
#include "WorldObject.h"

namespace Canvas
{

//------------------------------------------------------------------------------------------------
class CWorld :
    public TObject<XWorld>
{
private:
    Gem::TGemPtr<XGfxDevice> m_pDevice;
    Gem::TGemPtr<XSceneNode> m_pRoot;
    Gem::TGemPtr<XCamera> m_pActiveCamera;
    std::vector<XSceneNode*> m_TraversalStack;  // Reused across frames to avoid allocation

    // Render visibility for the scene graph.  Non-renderable elements (lights, cameras) honor
    // the empty-bounds contract, so their nodes pass through SubmitRenderables unculled.
    CWorldCuller m_Culler;

    // The culler's results for the active camera, and the nodes of its mesh instances, reused
    // across frames to avoid allocation
    std::vector<XMeshInstance*> m_VisibleMeshesScratch;
    std::vector<XLight*> m_VisibleLightsScratch;
    std::unordered_set<XSceneNode*> m_VisibleNodeScratch;

    // Background storage.  Every world has a background; default-constructed
    // GfxBackgroundDesc is opaque black with no cubemap.  The weak surface
    // pointers in m_Background are kept alive by the strong pointers below,
    // which the setter sets with them.
    GfxBackgroundDesc                 m_Background;
    Gem::TGemPtr<XGfxSurface>         m_pSkyboxCubemapA;
    Gem::TGemPtr<XGfxSurface>         m_pSkyboxCubemapB;
    Gem::TGemPtr<XGfxSurface>         m_pStarsCubemap;
    Gem::TGemPtr<XGfxSurface>         m_pMoonTexture;

    // The world's UI graphs, in creation order, which is their draw order.
    std::vector<Gem::TGemPtr<XUIGraph>> m_UIGraphs;

    // The world's world objects, active ones first: [0, m_ActiveObjectCount) are active and the
    // rest inactive.  Each object stores its index here, so activating or deactivating one is a
    // swap across the boundary.  Each refers back to the world weakly, cleared in Uninitialize.
    std::vector<Gem::TGemPtr<CWorldObject>> m_WorldObjects;
    size_t m_ActiveObjectCount = 0;

    // The world objects that have unique names, by unique name.  The map stores each unique
    // name, and each object points at its entry's string, which stays in place until the entry
    // is erased, since rehashing moves no element.  The hash is transparent, so a lookup by
    // const char * builds no string.
    struct UniqueNameHash
    {
        using is_transparent = void;
        size_t operator()(std::string_view name) const noexcept { return std::hash<std::string_view>{}(name); }
    };
    std::unordered_map<std::string, CWorldObject *, UniqueNameHash, std::equal_to<>> m_UniqueNames;
    void ReleaseUniqueName(CWorldObject *pObject);

    // Finds pObject among this world's world objects, or returns nullptr.
    CWorldObject *FindObject(XWorldObject *pObject) const;
    void SwapObjects(size_t a, size_t b);
    void EraseObject(size_t index);

    // Clears the active camera, and queues its event, when it is not in this world's scene graph.
    Gem::Result CheckActiveCamera();

    // The events for the next Update to raise, in the order they happened.
    enum class PendingEventType
    {
        ParentReleased,     // pObject is the world object due for release
        ActiveCameraLost,   // pObject is nullptr
    };
    struct PendingEvent
    {
        PendingEventType type;
        Gem::TGemPtr<CWorldObject> pObject;
    };
    std::vector<PendingEvent> m_PendingEvents;
    Gem::Result RaiseEvents();

    // Raises the pending events, then updates the world objects and UI graphs.
    Gem::Result UpdateContents(float dtime);

    // Whether Update is running, which a handler or other code Update calls may not call again.
    bool m_Updating = false;

    // The thread that created the world.  Update is bound to it, and so are the world's UI graphs.
    std::thread::id m_CallbackThread = std::this_thread::get_id();

    Gem::TAggregate<TEventSource<CWorld>, CWorld> m_EventSource;

public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XObject)
        GEM_INTERFACE_ENTRY(XWorld)
        GEM_INTERFACE_ENTRY_AGGREGATE(XEventSource, &m_EventSource)
    END_GEM_INTERFACE_MAP()

    CWorld(XEngine *pEngine, XGfxDevice *pDevice);

    void Initialize();
    void Uninitialize();

    // The world's event source, and what it asks of the world.
    TEventSource<CWorld> &GetEventSource() { return m_EventSource; }
    bool HasCallbackThread() const { return true; }
    bool CanRaiseEvents() const { return true; }
    bool IsOnCallbackThread() const { return std::this_thread::get_id() == m_CallbackThread; }

    // Whether pObject, one of this world's world objects, is active.
    bool IsObjectActive(const CWorldObject *pObject) const { return pObject->GetWorldIndex() < m_ActiveObjectCount; }

    // The culler of the world's scene graph, which renderers query
    CWorldCuller &GetCuller() { return m_Culler; }
    
public: // XWorld methods
    GEMMETHOD_(XGfxDevice *, GetDevice)() final
    {
        return m_pDevice.Get();
    }

    GEMMETHOD_(XSceneNode *, GetRootNode)();

    GEMMETHOD(AddWorldObject)(_In_ XWorldObject *pObject) final;
    GEMMETHOD(ActivateObject)(_In_ XWorldObject *pObject) final;
    GEMMETHOD(DeactivateObject)(_In_ XWorldObject *pObject) final;
    GEMMETHOD(PlaceObject)(_In_ XWorldObject *pObject, _In_ XSceneNode *pParent, bool keepWorldTransform) final;
    GEMMETHOD(DetachObject)(_In_ XWorldObject *pObject) final;
    GEMMETHOD(ReleaseWorldObject)(_In_ XWorldObject *pObject) final;
    GEMMETHOD(SetUniqueName)(_In_ XWorldObject *pObject, _In_opt_z_ const char *uniqueName) final;
    GEMMETHOD_(XWorldObject *, FindObject)(_In_opt_z_ const char *uniqueName) final;

    GEMMETHOD_(void, SetActiveCamera)(XCamera *pCamera) final
    {
        m_pActiveCamera = pCamera;
    }

    GEMMETHOD_(XCamera *, GetActiveCamera)() const final
    {
        return m_pActiveCamera.Get();
    }

    GEMMETHOD_(void, SetBackground)(const GfxBackgroundDesc *pDesc) final
    {
        if (pDesc)
        {
            m_Background      = *pDesc;
            m_pSkyboxCubemapA = pDesc->pSkyboxCubemapA;
            m_pSkyboxCubemapB = pDesc->pSkyboxCubemapB;
            m_pStarsCubemap   = pDesc->pStarsCubemap;
            m_pMoonTexture    = pDesc->pMoonTexture;
        }
        else
        {
            m_Background      = {};
            m_pSkyboxCubemapA = nullptr;
            m_pSkyboxCubemapB = nullptr;
            m_pStarsCubemap   = nullptr;
            m_pMoonTexture    = nullptr;
        }
    }

    GEMMETHOD_(const GfxBackgroundDesc *, GetBackground)() const final
    {
        return &m_Background;
    }

    GEMMETHOD(CreateUIGraph)(XUIGraph **ppGraph) final;
    GEMMETHOD(RemoveUIGraph)(XUIGraph *pGraph) final;

    GEMMETHOD(Update)(float dtime) final;

    GEMMETHOD(SubmitRenderables)(XGfxRenderQueue *pRenderQueue) final;
};

}