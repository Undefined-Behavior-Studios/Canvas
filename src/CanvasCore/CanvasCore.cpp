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

namespace Canvas
{

//------------------------------------------------------------------------------------------------
void CEngine::Initialize()
{
    Gem::ThrowGemError(Canvas::RegisterEventType<ParentReleasedEvent>(this, &m_EventTypeIds.ParentReleased)); // throw(Gem::GemError)
    Gem::ThrowGemError(Canvas::RegisterEventType<ActiveCameraLostEvent>(this, &m_EventTypeIds.ActiveCameraLost)); // throw(Gem::GemError)
}

//------------------------------------------------------------------------------------------------
void CEngine::Uninitialize()
{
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
GEMMETHODIMP CEngine::CreateWorld(XGfxDevice *pDevice, XWorld **ppWorld, const char * name)
{
    CFunctionSentinel sentinel("XEngine::CreateWorld", m_pLogger);

    return CreateObject<CWorld>(ppWorld, name, pDevice);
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
GEMMETHODIMP CEngine::CreateUIGraph(XGfxDevice* pDevice, XUIGraph** ppGraph)
{
    CFunctionSentinel sentinel("XEngine::CreateUIGraph", m_pLogger);

    if (!pDevice || !ppGraph)
        return Gem::Result::BadPointer;

    return CreateObject<CUIGraph>(ppGraph, "UIGraph", pDevice);
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CEngine::CreateRenderer(XGfxDevice *pDevice, XRenderer **ppRenderer)
{
    CFunctionSentinel sentinel("XEngine::CreateRenderer", m_pLogger);

    if (!ppRenderer)
        return Gem::Result::BadPointer;
    *ppRenderer = nullptr;
    if (!pDevice)
        return Gem::Result::BadPointer;

    return CreateObject<CRenderer>(ppRenderer, "Renderer", pDevice);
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
Gem::Result CANVAS_API CreateEngine(XLogger *pLogger, XEngine **ppEngine)
{
    CFunctionSentinel sentinel("CreateEngine", pLogger);
    
    *ppEngine = nullptr;

    try
    {
        Canvas::LogInfo(pLogger, "CANVAS: CreateEngine: Creating engine object...");
        
        Gem::TGemPtr<CEngine> pEngine;
        Gem::ThrowGemError(Gem::TGenericImpl<CEngine>::Create(&pEngine, pLogger)); // throw(Gem::GemError)
        *ppEngine = pEngine.Detach();

        return Gem::Result::Success;
    }
    catch (const Gem::GemError &e)
    {
        Canvas::LogError(pLogger, "CANVAS: FAILURE in CreateEngine");
        return e.Result();
    }
}

GEMMETHODIMP CEngine::LoadPlugin(const char * path, XCanvasPlugin **ppPlugin)
{
    CFunctionSentinel sentinel("XEngine::LoadPlugin", m_pLogger);

    try
    {
        // The library loads outside the lock; the lock guards only the list of modules.
        auto pModule = std::make_unique<CCanvasPluginModule>(path);
        CCanvasPluginModule *pLoaded = pModule.get();
        {
            std::lock_guard<std::mutex> lock(m_Mutex);
            m_PluginModules.push_back(std::move(pModule));
        }
        Gem::ThrowGemError(pLoaded->LoadPlugin(ppPlugin));
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }
    catch (const Gem::GemError &e)
    {
        return e.Result();
    }

    return Gem::Result::Success;
}

} // namespace Canvas