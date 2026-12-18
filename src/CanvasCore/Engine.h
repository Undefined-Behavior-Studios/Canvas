//================================================================================================
// Engine
//================================================================================================

#pragma once

#include "CanvasCore.h"
#include "CanvasGfx.h"
#include "Object.h"
#include "Events.h"
#include <Gem.hpp>
#include "Timer.h"

namespace Canvas
{

//------------------------------------------------------------------------------------------------
class CEngine :
    public Gem::TGeneric<XEngine>
{
    std::mutex m_Mutex;

    Gem::TGemPtr<XLogger> m_pLogger;
    CTimer m_FrameTimer;
    UINT64 m_FrameEndTimeLast = 0;

    // Database of active XObject objects
    std::unordered_set<XObject *> m_ActiveEngineObjects;

    CEventTypeRegistry m_EventTypes;

    // The engine's graphics backend, its graphics device, created with the backend, and its
    // renderer, created on the device; set once, by CreateEngine, and nullptr for an engine with
    // no graphics backend.
    Gem::TGemPtr<XGfxBackend> m_pBackend;
    Gem::TGemPtr<XGfxDevice> m_pDevice;
    Gem::TGemPtr<XRenderer> m_pRenderer;

    // The engine's game session, or sessions in the order they were emplaced, which it retains
    // until RemoveGameSession or its release.
    std::vector<Gem::TGemPtr<XGameSession>> m_Sessions;

    // Whether Update is running, which code Update calls may not call again.
    bool m_Updating = false;

public:
    // The ids of the event types Canvas registers when the engine is created.
    struct EventTypeIds
    {
        EventTypeId ParentReleased = 0;
    };

private:
    EventTypeIds m_EventTypeIds;

public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XEngine)
    END_GEM_INTERFACE_MAP()

    CEngine(XLogger* pLogger)
        : m_pLogger(pLogger)
    {}

    ~CEngine();

public:
    // XEngine methods
    GEMMETHOD(RegisterObject)(XObject *) final;
    GEMMETHOD(UnregisterObject)(XObject *) final;

    GEMMETHOD_(XGfxDevice *, GetGfxDevice)() final { return m_pDevice.Get(); }
    GEMMETHOD_(XRenderer *, GetRenderer)() final { return m_pRenderer.Get(); }
    GEMMETHOD(EmplaceGameSession)(const char *name, XGameSession **ppSession) final;
    GEMMETHOD(RemoveGameSession)(XGameSession *pSession) final;
    GEMMETHOD(Update)(float dtime) final;
    GEMMETHOD(CreateSceneNode)(XSceneNode **ppNode, const char * name = nullptr) final;
    GEMMETHOD(CreateWorldObject)(_In_opt_ XModel *pModel, XWorldObject **ppObject, const char * name = nullptr) final;
    GEMMETHOD(CreateCamera)(XCamera **ppCamera, const char * name = nullptr) final;
    GEMMETHOD(CreateLight)(LightType type, XLight **ppLight, const char * name = nullptr) final;
    GEMMETHOD(CreateMeshInstance)(XMeshInstance **ppMeshInstance, const char * name = nullptr) final;
    GEMMETHOD(CreateModelBuilder)(XGfxDevice *pDevice, XModelBuilder **ppBuilder, const char * name = nullptr) final;

    // Text/UI factory methods
    GEMMETHOD(CreateFont)(const uint8_t* pTTFData, size_t dataSize, const char * name, XFont** ppFont) final;
    GEMMETHOD(CreateUITextElement)(XUITextElement **ppElement, const char * name) final;

    GEMMETHOD(RegisterEventType)(const EventTypeDesc &desc, EventTypeId *pId) final;
    GEMMETHOD(FindEventType)(const char *name, EventTypeId *pId) final;

    GEMMETHOD_(XLogger *, GetLogger)() final
    {
        return m_pLogger;
    }

public:
    // CEngine methods
    // Holds pBackend, creates the engine's graphics device with it, and creates the engine's
    // renderer on the device; called once, by CreateEngine.
    Gem::Result CreateGraphics(XGfxBackend *pBackend, GfxValidation validation);
    CEventTypeRegistry &GetEventTypes() { return m_EventTypes; }
    const EventTypeIds &GetEventTypeIds() const { return m_EventTypeIds; }

    template<class _Type, typename... Args>
    Gem::Result CreateObject(typename _Type::BaseType **ppObject, const char * name, Args... args)
    {
        if (!ppObject)
        {
            return Gem::Result::BadPointer;
        }

        if (!name || !name[0])
        {
            Canvas::LogWarn(GetLogger(), "CEngine::CreateObject<%s>: unnamed object created", _Type::BaseType::XFaceName);
        }

        try
        {
            Gem::TGemPtr<_Type> pObj;
            Gem::ThrowGemError(TObject<_Type>::CreateAndRegister(&pObj, this, name, args...));
            
            *ppObject = pObj.Detach();
        }
        catch(const Gem::GemError &e)
        {
            return e.Result();
        }

        return Gem::Result::Success;
    }

    void Initialize();
    virtual void Uninitialize() override;
};

}