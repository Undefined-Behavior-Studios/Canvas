//================================================================================================
// World
//================================================================================================

#pragma once

#include "Canvas.h"
#include "EventSource.h"
#include "SceneGraph.h"
#include "WorldBVH.h"
#include "LightBVH.h"
#include "WorldObject.h"

namespace Canvas
{

//------------------------------------------------------------------------------------------------
class CWorld :
    public TCanvasElement<XWorld>
{
private:
    Gem::TGemPtr<XGfxDevice> m_pDevice;
    Gem::TGemPtr<XSceneNode> m_pRoot;
    Gem::TGemPtr<XCamera> m_pActiveCamera;
    std::vector<XSceneNode*> m_TraversalStack;  // Reused across frames to avoid allocation

    // Reports the scene nodes the BVHs track that moved or had an
    // element change its bounds, so SubmitRenderables refits only those,
    // and watches m_pRoot for nodes added or removed or elements bound,
    // after which SubmitRenderables rebuilds.  Declared before the BVHs,
    // which untrack their nodes as they are destroyed.
    SceneChangeTracker m_ChangeTracker;

    // BVH over the world-space AABB of every renderable scene element
    // bound to a node in the scene graph.  Non-renderable elements
    // (lights, cameras) honor the empty-AABB contract and contribute
    // no primitives; they continue to flow through SubmitRenderables
    // unfiltered.  Built by the first SubmitRenderables.  Every later
    // SubmitRenderables rebuilds it after a structure change, and
    // otherwise refits it to the nodes m_ChangeTracker reports.  See
    // WorldBVH for the current scope and capabilities.
    WorldBVH m_WorldBVH{ m_ChangeTracker };

    // m_pDevice->GetMeshBoundsGeneration() when m_WorldBVH last brought its
    // bounds up to date; a different value means mesh bounds changed in a
    // way no node reports.
    uint64_t m_MeshBoundsGeneration = 0;
    mutable std::unordered_set<XSceneNode*> m_VisibleNodeScratch; // reused per frame

    // BVH over per-light influence volumes.  Built alongside the
    // WorldBVH (same lifecycle rules); consumed by SubmitRenderables
    // to compute a frustum-culled visible-light list that gets pushed
    // to the render queue via SetVisibleLights.  See LightBVH for
    // tracked vs untracked light handling and the per-light
    // influence-AABB derivation.
    LightBVH m_LightBVH{ m_ChangeTracker };
    mutable std::vector<XLight*> m_VisibleTrackedLightsScratch;
    mutable std::vector<XLight*> m_VisibleLightsScratch;

    // Background storage.  Every world has a background; default-constructed
    // GfxBackgroundDesc is opaque black with no cubemap.  pSkyboxCubemapA/B
    // raw observer pointers in m_Background are kept alive by the strong
    // refs m_pSkyboxCubemapA/B; setter populates both together.
    GfxBackgroundDesc                 m_Background;
    Gem::TGemPtr<XGfxSurface>         m_pSkyboxCubemapA;
    Gem::TGemPtr<XGfxSurface>         m_pSkyboxCubemapB;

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

    // The events for the next Update to deliver, in the order they happened.  Each event type
    // matches a WorldListener callback, and its payload holds that callback's arguments.
    enum class EventType
    {
        ParentReleased,     // pObject is the world object due for release
        ActiveCameraLost,   // no payload
    };
    struct Event
    {
        EventType type;
        Gem::TGemPtr<CWorldObject> pObject;
    };
    std::vector<Event> m_Events;

    // Registered listeners.  A listener unregistered while callbacks are being delivered is set
    // to nullptr, and the list is compacted after delivery.
    std::vector<WorldListener *> m_Listeners;
    bool m_Delivering = false;
    Gem::Result DeliverEvents();

    // The thread that created the world.  Update is bound to it, and so are the world's UI graphs.
    std::thread::id m_CallbackThread = std::this_thread::get_id();

    Gem::TAggregate<TEventSource<CWorld>, CWorld> m_EventSource;

public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XNamedElement)
        GEM_INTERFACE_ENTRY(XCanvasElement)
        GEM_INTERFACE_ENTRY(XWorld)
        GEM_INTERFACE_ENTRY_AGGREGATE(XEventSource, &m_EventSource)
    END_GEM_INTERFACE_MAP()

    CWorld(XCanvas *pCanvas, XGfxDevice *pDevice);

    void Initialize();
    void Uninitialize();

    // The world's event source, and what it asks of the world.
    TEventSource<CWorld> &GetEventSource() { return m_EventSource; }
    bool HasCallbackThread() const { return true; }
    bool CanRaiseEvents() const { return true; }
    bool IsOnCallbackThread() const { return std::this_thread::get_id() == m_CallbackThread; }

    // Whether pObject, one of this world's world objects, is active.
    bool IsObjectActive(const CWorldObject *pObject) const { return pObject->GetWorldIndex() < m_ActiveObjectCount; }
    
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
    GEMMETHOD(RegisterListener)(_In_ WorldListener *pListener) final;
    GEMMETHOD(UnregisterListener)(_In_ WorldListener *pListener) final;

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
        }
        else
        {
            m_Background      = {};
            m_pSkyboxCubemapA = nullptr;
            m_pSkyboxCubemapB = nullptr;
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