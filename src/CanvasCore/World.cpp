//================================================================================================
// World
//================================================================================================

#include "pch.h"

#include "World.h"
#include "UIGraph.h"

namespace Canvas
{

//------------------------------------------------------------------------------------------------
CWorld::CWorld(XEngine *pEngine, XGfxDevice *pDevice) :
    TObject(pEngine),
    m_pDevice(pDevice)
{
}

//------------------------------------------------------------------------------------------------
void CWorld::Initialize()
{
    Gem::ThrowGemError(TObject<XSceneGraph>::CreateAndRegister(&m_pSceneGraph, m_pEngine, "SceneGraph", m_pDevice.Get())); // throw(Gem::GemError)
    m_pSceneGraph->SetWorld(this);
}

//------------------------------------------------------------------------------------------------
void CWorld::Uninitialize()
{
    // Teardown deletes the scene graph's contents and raises no events.  A scene graph the app
    // still holds reaches no world.
    if (m_pSceneGraph)
    {
        m_pSceneGraph->DeleteContents();
        m_pSceneGraph->SetWorld(nullptr);
    }
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CWorld::EmplaceUIGraph(XUIGraph **ppGraph)
{
    if (ppGraph)
        *ppGraph = nullptr;

    try
    {
        Gem::TGemPtr<XUIGraph> pGraph;
        Gem::ThrowGemError(static_cast<CEngine *>(m_pEngine)->CreateObject<CUIGraph>(&pGraph, "UIGraph", m_pDevice.Get()));
        static_cast<CUIGraph *>(pGraph.Get())->SetCallbackThread(m_CallbackThread);
        m_UIGraphs.push_back(pGraph);
        if (ppGraph)
            *ppGraph = pGraph.Detach();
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
GEMMETHODIMP CWorld::RemoveUIGraph(XUIGraph *pGraph)
{
    auto it = std::find_if(m_UIGraphs.begin(), m_UIGraphs.end(),
        [pGraph](const Gem::TGemPtr<XUIGraph> &p) { return p.Get() == pGraph; });
    if (!pGraph || it == m_UIGraphs.end())
        return Gem::Result::NotFound;

    m_UIGraphs.erase(it);
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CWorld::Update(float dtime)
{
    if (std::this_thread::get_id() != m_CallbackThread)
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XWorld::Update: called from a thread other than the world's callback thread");
        return Gem::Result::WrongThread;
    }

    if (m_Updating)
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XWorld::Update: called from inside XWorld::Update");
        return Gem::Result::Unavailable;
    }

    // Held for the update, since a handler may release the world's last reference
    Gem::TGemPtr<XWorld> pThis = this;
    m_Updating = true;
    Gem::Result result = UpdateContents(dtime);
    m_Updating = false;
    return result;
}

//------------------------------------------------------------------------------------------------
Gem::Result CWorld::UpdateContents(float dtime)
{
    // The deletion points of the scene graph and of the UI graphs
    Gem::Result result = m_pSceneGraph->DeleteQueuedObjects();
    for (size_t i = 0; Gem::Succeeded(result) && i < m_UIGraphs.size(); ++i)
        result = static_cast<CUIGraph *>(m_UIGraphs[i].Get())->DeleteQueuedNodes();
    if (Gem::Failed(result))
        return result;

    // Releasing expired handlers runs app code, so it waits until the walks are done.
    CExpiredHandlerRelease release;
    result = m_pSceneGraph->UpdateObjects(dtime, release);
    for (size_t i = 0; Gem::Succeeded(result) && i < m_UIGraphs.size(); ++i)
        result = static_cast<CUIGraph *>(m_UIGraphs[i].Get())->UpdateNodes(release);

    release.Release();
    return result;
}

}
