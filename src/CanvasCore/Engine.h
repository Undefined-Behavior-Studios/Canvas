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
class CCanvasPluginModule
{
public:
    CCanvasPluginModule(const char* path)
        : m_path(path)
    {
#if defined(_WIN32)
        m_handle = LoadLibraryA(path);
        if (!m_handle)
        {
            throw Gem::GemError(Gem::Result::PluginLoadFailed);
        }
#else
        m_handle = dlopen(path, RTLD_LAZY | RTLD_LOCAL);
        if (!m_handle)
        {
            throw Gem::GemError(Gem::Result::PluginLoadFailed);
        }
#endif
    }

    ~CCanvasPluginModule()
    {
#if defined(_WIN32)
        if (m_handle) FreeLibrary(m_handle);
#else
        if (m_handle) dlclose(m_handle);
#endif
    }

    template<typename T>
    T GetProc(const char* name) const
    {
#if defined(_WIN32)
        auto* proc = GetProcAddress(m_handle, name);
#else
        auto* proc = dlsym(m_handle, name);
#endif
        return reinterpret_cast<T>(proc);
    }

public:
    Gem::Result LoadPlugin(XCanvasPlugin **ppPlugin)
    {
        if (!ppPlugin)
        {
            return Gem::Result::BadPointer;
        }

        auto pfnCreatePlugin = GetProc<FnCreateCanvasPlugin>("CreateCanvasPlugin");
        if (!pfnCreatePlugin)
        {
            return Gem::Result::PluginProcNotFound;
        }

        try
        {
            Gem::TGemPtr<XCanvasPlugin> pPlugin;
            Gem::ThrowGemError(pfnCreatePlugin(&pPlugin));
            *ppPlugin = pPlugin.Detach();
        }
        catch (const Gem::GemError& e)
        {
            return e.Result();
        }

        return Gem::Result::Success;
    }

protected:
#if defined(_WIN32)
    HMODULE m_handle = nullptr;
#else
    void* m_handle = nullptr;
#endif
    std::string m_path;
};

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

    std::vector<std::unique_ptr<CCanvasPluginModule>> m_PluginModules;

    CEventTypeRegistry m_EventTypes;

public:
    // The ids of the event types Canvas registers when the engine is created.
    struct EventTypeIds
    {
        EventTypeId ParentReleased = 0;
        EventTypeId ActiveCameraLost = 0;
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

    GEMMETHOD(LoadPlugin)(const char * path, XCanvasPlugin **ppPlugin) final;
    GEMMETHOD(CreateWorld)(XGfxDevice *pDevice, XWorld **ppWorld, const char * name = nullptr) final;
    GEMMETHOD(CreateSceneNode)(XSceneNode **ppNode, const char * name = nullptr) final;
    GEMMETHOD(CreateWorldObject)(_In_opt_ XModel *pModel, XWorldObject **ppObject, const char * name = nullptr) final;
    GEMMETHOD(CreateCamera)(XCamera **ppCamera, const char * name = nullptr) final;
    GEMMETHOD(CreateLight)(LightType type, XLight **ppLight, const char * name = nullptr) final;
    GEMMETHOD(CreateMeshInstance)(XMeshInstance **ppMeshInstance, const char * name = nullptr) final;
    GEMMETHOD(CreateModelBuilder)(XGfxDevice *pDevice, XModelBuilder **ppBuilder, const char * name = nullptr) final;

    // Text/UI factory methods
    GEMMETHOD(CreateFont)(const uint8_t* pTTFData, size_t dataSize, const char * name, XFont** ppFont) final;
    GEMMETHOD(CreateUIGraph)(XGfxDevice* pDevice, XUIGraph** ppGraph) final;
    GEMMETHOD(CreateUITextElement)(XUITextElement **ppElement, const char * name) final;
    GEMMETHOD(CreateUIRectElement)(XUIRectElement **ppElement, const char * name) final;

    GEMMETHOD(RegisterEventType)(const EventTypeDesc &desc, EventTypeId *pId) final;
    GEMMETHOD(FindEventType)(const char *name, EventTypeId *pId) final;

    GEMMETHOD_(XLogger *, GetLogger)() final
    {
        return m_pLogger;
    }

public:
    // CEngine methods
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