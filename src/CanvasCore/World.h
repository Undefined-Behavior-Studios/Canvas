//================================================================================================
// World
//================================================================================================

#pragma once

#include "Engine.h"
#include "EventSource.h"
#include "WorldCuller.h"
#include "WorldObject.h"

namespace Canvas
{

class CWorld;

//------------------------------------------------------------------------------------------------
// A world's scene graph: its world objects and its background.  The world creates it with itself
// and holds it for its whole life; the world's Update drives it.
class CSceneGraph :
    public TObject<XSceneGraph>
{
private:
    CWorld *m_pWorld = nullptr;           // Weak pointer; cleared when the world is torn down
    Gem::TGemPtr<XGfxDevice> m_pDevice;
    // Render visibility for the scene graph, which XRenderer::RenderSceneGraph queries
    CWorldCuller m_Culler;

    // The listener receiving the scene graph's structure changes: its culler, unless a test
    // replaces it (see SetStructureListener)
    SceneStructureListener *m_pStructureListener = nullptr; // Weak pointer

    // Background storage.  Every scene graph has a background; default-constructed
    // GfxBackgroundDesc is opaque black with no cubemap.  The weak surface
    // pointers in m_Background are kept alive by the strong pointers below,
    // which the setter sets with them.
    GfxBackgroundDesc                 m_Background;
    Gem::TGemPtr<XGfxSurface>         m_pSkyboxCubemapA;
    Gem::TGemPtr<XGfxSurface>         m_pSkyboxCubemapB;
    Gem::TGemPtr<XGfxSurface>         m_pStarsCubemap;
    Gem::TGemPtr<XGfxSurface>         m_pMoonTexture;

    // The scene graph's world objects, active ones first: [0, m_ActiveObjectCount) are active and
    // the rest inactive.  Each object stores its index here, so activating or deactivating one is
    // a swap across the boundary.  Each refers back to the scene graph weakly until it is deleted.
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

    // Finds pObject among this scene graph's world objects, or returns nullptr.
    CWorldObject *FindObject(XWorldObject *pObject) const;
    void SwapObjects(size_t a, size_t b);
    void EraseObject(size_t index);

    // The world objects queued for deletion, in the order they were queued.  Each stays in
    // m_WorldObjects until the deletion point deletes it.
    std::vector<Gem::TGemPtr<CWorldObject>> m_DeletionQueue;

    // Deletes pObject, which has left the scene graph: erases it from the scene graph, which
    // frees its unique name, and deletes its contents.  pObject is the last strong reference the
    // scene graph holds besides its own collection.
    void DeleteObject(Gem::TGemPtr<CWorldObject> pObject);

    // The thread that created the scene graph, its world's callback thread.
    std::thread::id m_CallbackThread = std::this_thread::get_id();

    Gem::TAggregate<TEventSource<CSceneGraph>, CSceneGraph> m_EventSource;

public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XObject)
        GEM_INTERFACE_ENTRY(XSceneGraph)
        GEM_INTERFACE_ENTRY_AGGREGATE(XEventSource, &m_EventSource)
    END_GEM_INTERFACE_MAP()

    CSceneGraph(XEngine *pEngine, XGfxDevice *pDevice);

    void Initialize();
    void Uninitialize();

    // Called by the world that creates the scene graph, and when it is torn down.
    void SetWorld(CWorld *pWorld) { m_pWorld = pWorld; }

    // Deletes the scene graph's contents and raises no events, for teardown.
    void DeleteContents();

    // The scene graph's event source, and what it asks of the scene graph.
    TEventSource<CSceneGraph> &GetEventSource() { return m_EventSource; }
    bool HasCallbackThread() const { return true; }
    bool CanRaiseEvents() const { return true; }
    bool IsOnCallbackThread() const { return std::this_thread::get_id() == m_CallbackThread; }

    XGfxDevice *GetDevice() const { return m_pDevice.Get(); }

    // Attaches one of this scene graph's world objects to node node of pParent, or to the top
    // level when pParent is nullptr and node is 0, for XWorldObject::Move.
    Gem::Result AttachObject(CWorldObject *pObject, CWorldObject *pParent, uint32_t node, bool keepWorldTransform);

    // Whether pObject, one of this scene graph's world objects, is active and not queued for deletion.
    bool IsObjectActive(const CWorldObject *pObject) const
    {
        return pObject->GetWorldIndex() < m_ActiveObjectCount && !pObject->IsQueued();
    }

    // The scene graph's world objects, active ones first, for its culler
    size_t GetObjectCount() const { return m_WorldObjects.size(); }
    CWorldObject *GetObjectImpl(size_t index) const { return m_WorldObjects[index].Get(); }

    // The culler of the scene graph, which renderers query
    CWorldCuller &GetCuller() { return m_Culler; }

    // Makes pListener, or nobody when it is null, receive the scene graph's structure changes.
    // A scene graph has at most one listener.
    void SetStructureListener(SceneStructureListener *pListener) { m_pStructureListener = pListener; }
    SceneStructureListener *GetStructureListener() const { return m_pStructureListener; }

    // Brings the global matrices of every world object's nodes up to date (see
    // CWorldObject::ComposeTransforms).
    CANVAS_API void ComposeTransforms();

    // Empties the deletion queue at the deletion point, the start of the world's Update: raises
    // ParentRemoved for each world object attached to a queued one and queues each one its
    // handlers leave, raises ObjectRemoved for each queued world object, and, once nothing more
    // is queued, deletes them.
    Gem::Result DeleteQueuedObjects();

    // Updates the active world objects that are not queued, and collects the expired handlers of
    // the scene graph and of the world objects it updates into release.
    Gem::Result UpdateObjects(float dtime, CExpiredHandlerRelease &release);

public: // XSceneGraph methods
    GEMMETHOD_(XWorld *, GetWorld)() final;

    GEMMETHOD(EmplaceWorldObject)(_In_opt_ XWorldObjectTemplate *pTemplate, _In_opt_z_ const char *name, _Out_opt_ XWorldObject **ppObject) final;
    GEMMETHOD(ActivateObject)(_In_ XWorldObject *pObject) final;
    GEMMETHOD(DeactivateObject)(_In_ XWorldObject *pObject) final;
    GEMMETHOD(RemoveWorldObject)(_In_ XWorldObject *pObject) final;
    GEMMETHOD(SetUniqueName)(_In_ XWorldObject *pObject, _In_opt_z_ const char *uniqueName) final;
    GEMMETHOD_(XWorldObject *, FindObject)(_In_opt_z_ const char *uniqueName) final;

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
};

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
