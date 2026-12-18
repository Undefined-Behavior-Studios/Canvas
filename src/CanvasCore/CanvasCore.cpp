//================================================================================================
// CanvasCore
//================================================================================================

#include "pch.h"

#include "Engine.h"
#include "Object.h"
#include "Camera.h"
#include "Light.h"
#include "Mesh.h"
#include "Model.h"
#include "World.h"
#include "CanvasGfx.h"
#include "FontImpl.h"
#include "UIGraph.h"
#include "Renderer.h"
#include "UITextElement.h"
#include "GameSession.h"

namespace Canvas
{

//------------------------------------------------------------------------------------------------
void CEngine::Initialize()
{
    Gem::ThrowGemError(Canvas::RegisterEventType<ParentReleasedEvent>(this, &m_EventTypeIds.ParentReleased)); // throw(Gem::GemError)
}

//------------------------------------------------------------------------------------------------
void CEngine::Uninitialize()
{
    // Releasing the game sessions' contents and the sessions, then the renderer and its device, releases everything the
    // engine holds before the leak report
    for (const Gem::TGemPtr<XGameSession> &pSession : m_Sessions)
        static_cast<CGameSession *>(pSession.Get())->ReleaseContents();
    m_Sessions.clear();
    m_pRenderer = nullptr;
    m_pDevice = nullptr;
    m_pBackend = nullptr;

    // Iterate still active XObject objects and report them as leaks
    for(XObject *pObject : m_ActiveEngineObjects)
    {
        const char * pszName = pObject->GetName();
        if(pszName)
        {
            Canvas::LogError(GetLogger(), "%s leaked, Name: %s", pObject->GetTypeName(), pszName);
        }
        else
        {
            Canvas::LogError(GetLogger(), "%s leaked", pObject->GetTypeName());
        }
    }
}

//------------------------------------------------------------------------------------------------
CEngine::~CEngine()
{
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CEngine::RegisterObject(XObject *pObject)
{
    if (!pObject)
        return Gem::Result::BadPointer;

    std::lock_guard<std::mutex> lock(m_Mutex);

    const char * pszName = pObject->GetName();

    if (m_ActiveEngineObjects.find(pObject) != m_ActiveEngineObjects.end())
    {
        if (GetLogger())
        {
            if (pszName)
            {
                Canvas::LogWarn(GetLogger(), "Object already registered: %s (Name: %s)",
                               pObject->GetTypeName(), pszName);
            }
            else
            {
                Canvas::LogWarn(GetLogger(), "Object already registered: %s", pObject->GetTypeName());
            }
        }
        return Gem::Result::InvalidArg;
    }

    try
    {
        m_ActiveEngineObjects.emplace(pObject);
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }

    if(GetLogger())
    {
        if (pszName)
        {
            Canvas::LogInfo(GetLogger(), "Registered object: %s (Name: %s)",
                           pObject->GetTypeName(), pszName);
        }
        else
        {
            // A world object's name is an optional label
            Gem::TGemPtr<XWorldObject> pWorldObject;
            if (Gem::Succeeded(pObject->QueryInterface(&pWorldObject)))
                Canvas::LogInfo(GetLogger(), "Registered object: %s", pObject->GetTypeName());
            else
                Canvas::LogError(GetLogger(), "Registered unnamed object: %s", pObject->GetTypeName());
        }
    }
    
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CEngine::UnregisterObject(XObject *pObject)
{
    if (!pObject)
        return Gem::Result::BadPointer;

    std::lock_guard<std::mutex> lock(m_Mutex);

    const char * pszName = pObject->GetName();

    auto it = m_ActiveEngineObjects.find(pObject);
    if (it == m_ActiveEngineObjects.end())
    {
        if (GetLogger())
        {
            if (pszName)
            {
                Canvas::LogError(GetLogger(), "Attempted to unregister object that was not registered: %s (Name: %s)",
                                pObject->GetTypeName(), pszName);
            }
            else
            {
                Canvas::LogError(GetLogger(), "Attempted to unregister object that was not registered: %s",
                                pObject->GetTypeName());
            }
        }
        return Gem::Result::NotFound;
    }

    if(GetLogger())
    {
        if (pszName)
        {
            Canvas::LogInfo(GetLogger(), "Unregistering object: %s (Name: %s)",
                           pObject->GetTypeName(), pszName);
        }
        else
        {
            Canvas::LogInfo(GetLogger(), "Unregistering object type: %s", pObject->GetTypeName());
        }
    }

    m_ActiveEngineObjects.erase(it);
    
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
Gem::Result CEngine::CreateGraphics(XGfxBackend *pBackend, GfxValidation validation)
{
    GfxDeviceDesc deviceDesc;
    deviceDesc.Validation = validation;
    Gem::TGemPtr<XGfxDevice> pDevice;
    Gem::Result result = pBackend->CreateDevice(this, deviceDesc, "GraphicsDevice", &pDevice);
    if (Gem::Failed(result))
    {
        Canvas::LogError(m_pLogger, "CreateEngine: the graphics backend failed to create the engine's graphics device");
        return result;
    }

    Gem::TGemPtr<XRenderer> pRenderer;
    result = CreateObject<CRenderer>(&pRenderer, "Renderer", pDevice.Get());
    if (Gem::Failed(result))
    {
        Canvas::LogError(m_pLogger, "CreateEngine: failed to create the engine's renderer");
        return result;
    }

    m_pBackend = pBackend;
    m_pDevice = pDevice;
    m_pRenderer = pRenderer;
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CEngine::EmplaceGameSession(const char *name, XGameSession **ppSession)
{
    CFunctionSentinel sentinel("XEngine::EmplaceGameSession", m_pLogger);

    if (ppSession)
        *ppSession = nullptr;

    try
    {
        Gem::TGemPtr<XGameSession> pSession;
        Gem::ThrowGemError(CreateObject<CGameSession>(&pSession, name ? name : "GameSession"));
        m_Sessions.push_back(pSession);
        if (ppSession)
            *ppSession = pSession.Detach();
    }
    catch (const Gem::GemError &e)
    {
        return e.Result();
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CEngine::RemoveGameSession(XGameSession *pSession)
{
    if (!pSession)
        return Gem::Result::BadPointer;
    auto it = std::find_if(m_Sessions.begin(), m_Sessions.end(),
        [pSession](const Gem::TGemPtr<XGameSession> &p) { return p.Get() == pSession; });
    if (it == m_Sessions.end())
        return Gem::Result::NotFound;

    m_Sessions.erase(it);
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CEngine::Update(float dtime)
{
    if (m_Updating)
    {
        Canvas::LogError(m_pLogger, "XEngine::Update: called from inside XEngine::Update");
        return Gem::Result::Unavailable;
    }

    m_Updating = true;
    Gem::Result result = Gem::Result::Success;
    // A game session emplaced or removed during the update changes the list, so it is walked by index,
    // and each session is referenced while it updates
    for (size_t i = 0; i < m_Sessions.size(); ++i)
    {
        Gem::TGemPtr<XGameSession> pSession = m_Sessions[i];
        result = static_cast<CGameSession *>(pSession.Get())->Update(dtime);
        if (Gem::Failed(result))
            break;
    }
    m_Updating = false;
    return result;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CEngine::CreateSceneNode(XSceneNode **ppNode, const char * name)
{
    CFunctionSentinel sentinel("XEngine::CreateSceneNode", m_pLogger);

    return CreateObject<CSceneNode>(ppNode, name);
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CEngine::CreateWorldObject(XModel *pModel, XWorldObject **ppObject, const char * name)
{
    CFunctionSentinel sentinel("XEngine::CreateWorldObject", m_pLogger);

    if (!ppObject)
        return Gem::Result::BadPointer;
    *ppObject = nullptr;

    if (pModel && pModel->GetEngine() != this)
    {
        Canvas::LogError(m_pLogger, "XEngine::CreateWorldObject: the model was created by another engine");
        return Gem::Result::InvalidArg;
    }

    // A world object is named after the model it instantiates unless a name is given
    if (!name && pModel)
        name = pModel->GetName();

    Gem::TGemPtr<CWorldObject> pObject;
    Gem::Result result = TObject<XWorldObject>::CreateAndRegister(&pObject, this, name);
    if (Gem::Failed(result))
        return result;

    if (pModel)
    {
        Gem::TGemPtr<XSceneNode> pInstanceRoot;
        result = static_cast<CModel *>(pModel)->CreateInstance(&pInstanceRoot);
        if (Gem::Failed(result))
            return result;
        pObject->SetInstance(static_cast<CSceneNode *>(pInstanceRoot.Get()), pModel->GetDevice());
    }

    *ppObject = pObject.Detach();
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CEngine::CreateCamera(XCamera **ppCamera, const char * name)
{
    CFunctionSentinel sentinel("XEngine::CreateCamera", m_pLogger);

    return CreateObject<CCamera>(ppCamera, name);
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CEngine::CreateLight(LightType type, XLight **ppLight, const char * name)
{
    CFunctionSentinel sentinel("XEngine::CreateLight", m_pLogger);

    // Create using the standard CreateObject pattern to ensure proper registration
    Gem::Result result = CreateObject<CLight>(ppLight, name, type);
    
    return result;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CEngine::CreateMeshInstance(XMeshInstance **ppMeshInstance, const char * name)
{
    CFunctionSentinel sentinel("XEngine::CreateMeshInstance", m_pLogger);

    return CreateObject<CMeshInstance>(ppMeshInstance, name);
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CEngine::CreateModelBuilder(XGfxDevice *pDevice, XModelBuilder **ppBuilder, const char * name)
{
    CFunctionSentinel sentinel("XEngine::CreateModelBuilder", m_pLogger);

    if (!pDevice)
        return Gem::Result::BadPointer;

    return CreateObject<CModelBuilder>(ppBuilder, name, pDevice);
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CEngine::CreateFont(const uint8_t* pTTFData, size_t dataSize, const char * name, XFont** ppFont)
{
    CFunctionSentinel sentinel("XEngine::CreateFont", m_pLogger);

    if (!ppFont)
        return Gem::Result::BadPointer;
    *ppFont = nullptr;
    if (!pTTFData)
        return Gem::Result::BadPointer;

    Gem::TGemPtr<XFont> pFont;
    Gem::Result result = CreateObject<CFont>(&pFont, name);
    if (Gem::Failed(result))
        return result;

    result = static_cast<CFont *>(pFont.Get())->LoadFromBuffer(pTTFData, dataSize);
    if (Gem::Failed(result))
        return result;

    *ppFont = pFont.Detach();
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CEngine::CreateUITextElement(XUITextElement **ppElement, const char * name)
{
    CFunctionSentinel sentinel("XEngine::CreateUITextElement", m_pLogger);

    if (!ppElement)
        return Gem::Result::BadPointer;
    *ppElement = nullptr;

    return CreateObject<CUITextElement>(ppElement, name ? name : "UITextElement");
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CEngine::RegisterEventType(const EventTypeDesc &desc, EventTypeId *pId)
{
    return m_EventTypes.Register(desc, pId, m_pLogger);
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CEngine::FindEventType(const char *name, EventTypeId *pId)
{
    return m_EventTypes.Find(name, pId);
}

//------------------------------------------------------------------------------------------------
Gem::Result CANVAS_API CreateEngine(const EngineDesc &desc, XEngine **ppEngine)
{
    CFunctionSentinel sentinel("CreateEngine", desc.pLogger);

    if (!ppEngine)
        return Gem::Result::BadPointer;
    *ppEngine = nullptr;

    try
    {
        Canvas::LogInfo(desc.pLogger, "CANVAS: CreateEngine: Creating engine object...");

        Gem::TGemPtr<CEngine> pEngine;
        Gem::ThrowGemError(Gem::TGenericImpl<CEngine>::Create(&pEngine, desc.pLogger)); // throw(Gem::GemError)
        if (desc.pGraphicsBackend)
            Gem::ThrowGemError(pEngine->CreateGraphics(desc.pGraphicsBackend, desc.GraphicsValidation)); // throw(Gem::GemError)
        *ppEngine = pEngine.Detach();

        return Gem::Result::Success;
    }
    catch (const Gem::GemError &e)
    {
        Canvas::LogError(desc.pLogger, "CANVAS: FAILURE in CreateEngine");
        return e.Result();
    }
}

//------------------------------------------------------------------------------------------------
// The library's handle is never freed, so the library stays loaded until the process exits.
Gem::Result CANVAS_API LoadPluginLibrary(const char *path, XPlugin **ppPlugin)
{
    if (!ppPlugin)
        return Gem::Result::BadPointer;
    *ppPlugin = nullptr;
    if (!path)
        return Gem::Result::BadPointer;

#if defined(_WIN32)
    HMODULE hModule = LoadLibraryA(path);
    if (!hModule)
        return Gem::Result::PluginLoadFailed;
    auto pfnCreatePlugin = reinterpret_cast<FnCreateCanvasPlugin>(GetProcAddress(hModule, "CreateCanvasPlugin"));
#else
    void *hModule = dlopen(path, RTLD_LAZY | RTLD_LOCAL);
    if (!hModule)
        return Gem::Result::PluginLoadFailed;
    auto pfnCreatePlugin = reinterpret_cast<FnCreateCanvasPlugin>(dlsym(hModule, "CreateCanvasPlugin"));
#endif
    if (!pfnCreatePlugin)
        return Gem::Result::PluginProcNotFound;

    Gem::TGemPtr<XPlugin> pPlugin;
    Gem::Result result = pfnCreatePlugin(&pPlugin);
    if (Gem::Failed(result))
        return result;
    *ppPlugin = pPlugin.Detach();
    return Gem::Result::Success;
}

} // namespace Canvas