//================================================================================================
// GameSession
//================================================================================================

#include "pch.h"

#include "GameSession.h"
#include "World.h"
#include "UIGraph.h"

namespace Canvas
{

namespace
{

//------------------------------------------------------------------------------------------------
// Creates a _Type on pEngine with the engine's graphics device in list, which retains
// it; *ppObject, when ppObject is not nullptr, receives a strong reference.  Returns
// Gem::Result::Unavailable for an engine created with no graphics backend, which has no device.
template<class _Type>
Gem::Result EmplaceInto(XEngine *pEngine, std::vector<Gem::TGemPtr<typename _Type::BaseType>> &list,
    typename _Type::BaseType **ppObject, const char *name, const char *method)
{
    if (ppObject)
        *ppObject = nullptr;

    CEngine *pEngineImpl = static_cast<CEngine *>(pEngine);
    XGfxDevice *pDevice = pEngineImpl->GetGfxDevice();
    if (!pDevice)
    {
        Canvas::LogError(pEngine->GetLogger(), "%s: the engine was created with no graphics backend, and has no graphics device", method);
        return Gem::Result::Unavailable;
    }

    try
    {
        Gem::TGemPtr<typename _Type::BaseType> pObject;
        Gem::ThrowGemError(pEngineImpl->CreateObject<_Type>(&pObject, name, pDevice));
        list.push_back(pObject);
        if (ppObject)
            *ppObject = pObject.Detach();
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
// Takes pObject out of list, releasing list's reference.  Returns Gem::Result::NotFound when list
// does not hold it.
template<class _Interface>
Gem::Result RemoveFrom(std::vector<Gem::TGemPtr<_Interface>> &list, _Interface *pObject)
{
    if (!pObject)
        return Gem::Result::BadPointer;
    auto it = std::find_if(list.begin(), list.end(),
        [pObject](const Gem::TGemPtr<_Interface> &p) { return p.Get() == pObject; });
    if (it == list.end())
        return Gem::Result::NotFound;
    list.erase(it);
    return Gem::Result::Success;
}

}

//------------------------------------------------------------------------------------------------
void CGameSession::ReleaseContents()
{
    m_pActiveWorld = nullptr;
    m_pPendingWorld = nullptr;
    m_UIGraphs.clear();
    m_Worlds.clear();
}

//------------------------------------------------------------------------------------------------
Gem::Result CGameSession::Update(float dtime)
{
    if (m_pPendingWorld)
    {
        m_pActiveWorld = m_pPendingWorld;
        m_pPendingWorld = nullptr;
    }

    // A world or UI graph removed during its own update stays alive until the update returns, and
    // a UI graph emplaced or removed during the update changes the list, so it is walked by index
    if (m_pActiveWorld)
    {
        Gem::TGemPtr<XWorld> pWorld = m_pActiveWorld;
        Gem::Result result = pWorld->Update(dtime);
        if (Gem::Failed(result))
            return result;
    }

    for (size_t i = 0; i < m_UIGraphs.size(); ++i)
    {
        Gem::TGemPtr<XUIGraph> pGraph = m_UIGraphs[i];
        Gem::Result result = pGraph->Update();
        if (Gem::Failed(result))
            return result;
    }
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CGameSession::EmplaceWorld(const char *name, XWorld **ppWorld)
{
    CFunctionSentinel sentinel("XGameSession::EmplaceWorld", m_pEngine->GetLogger());

    return EmplaceInto<CWorld>(m_pEngine, m_Worlds, ppWorld, name, "XGameSession::EmplaceWorld");
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CGameSession::RemoveWorld(XWorld *pWorld)
{
    Gem::Result result = RemoveFrom(m_Worlds, pWorld);
    if (Gem::Succeeded(result))
    {
        if (pWorld == m_pActiveWorld)
            m_pActiveWorld = nullptr;
        if (pWorld == m_pPendingWorld)
            m_pPendingWorld = nullptr;
    }
    return result;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CGameSession::ActivateWorld(XWorld *pWorld)
{
    if (!pWorld)
        return Gem::Result::BadPointer;
    auto it = std::find_if(m_Worlds.begin(), m_Worlds.end(),
        [pWorld](const Gem::TGemPtr<XWorld> &p) { return p.Get() == pWorld; });
    if (it == m_Worlds.end())
        return Gem::Result::NotFound;

    m_pPendingWorld = pWorld;
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CGameSession::EmplaceUIGraph(XUIGraph **ppGraph)
{
    return EmplaceInto<CUIGraph>(m_pEngine, m_UIGraphs, ppGraph, "UIGraph", "XGameSession::EmplaceUIGraph");
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CGameSession::RemoveUIGraph(XUIGraph *pGraph)
{
    return RemoveFrom(m_UIGraphs, pGraph);
}

}
