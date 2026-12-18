//================================================================================================
// GameSession - one run of a game: its worlds and its own UI graphs
//================================================================================================

#pragma once

#include "Engine.h"

namespace Canvas
{

//------------------------------------------------------------------------------------------------
class CGameSession :
    public TObject<XGameSession>
{
    // Each list retains its objects, in the order they were emplaced.
    std::vector<Gem::TGemPtr<XWorld>> m_Worlds;
    std::vector<Gem::TGemPtr<XUIGraph>> m_UIGraphs;

    // Weak pointers into m_Worlds: the active world, and the world ActivateWorld named for the
    // next update.
    XWorld *m_pActiveWorld = nullptr;
    XWorld *m_pPendingWorld = nullptr;

public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XGameSession)
        GEM_INTERFACE_ENTRY(XObject)
    END_GEM_INTERFACE_MAP()

    CGameSession(XEngine *pEngine) :
        TObject(pEngine)
    {
    }

    void Initialize() {}
    void Uninitialize() {}

    // Releases the session's references to its worlds and UI graphs; called when the engine is
    // destroyed, so the engine's leak report lists only what the app still references.
    void ReleaseContents();

    // The session's update, which XEngine::Update runs: its pending world activation, its active
    // world, then its own UI graphs.
    Gem::Result Update(float dtime);

    // XGameSession methods
    GEMMETHOD(EmplaceWorld)(const char *name, XWorld **ppWorld) final;
    GEMMETHOD(RemoveWorld)(XWorld *pWorld) final;
    GEMMETHOD(ActivateWorld)(XWorld *pWorld) final;
    GEMMETHOD_(XWorld *, GetActiveWorld)() final { return m_pActiveWorld; }
    GEMMETHOD(EmplaceUIGraph)(XUIGraph **ppGraph) final;
    GEMMETHOD(RemoveUIGraph)(XUIGraph *pGraph) final;
};

}
