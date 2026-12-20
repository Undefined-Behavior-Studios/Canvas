// pch.h : include file for standard system include files,
// or project specific include files that are used frequently, but
// are changed infrequently
//

#pragma once

#include "targetver.h"

#include <windows.h>
#include <d3d12.h>
#include <d3dx12/d3dx12.h>
#include <atlbase.h>
#include <comdef.h>

// GoogleTest framework
#include <gtest/gtest.h>

#include <Gem.hpp>
#include "CanvasMath.hpp"
#include "CanvasCore.h"
#include "CanvasGfx.h"

using namespace Canvas;
using namespace Gem;

#include <deque>
#include <new>
#include <vector>
#include <map>
#include <string>
#include <thread>

// Shared helper: load CanvasGfx12.dll and get its graphics backend.  Tests run from the runtime
// image directory so CanvasGfx12.dll is loadable.
inline void GetTestGfxBackend(Gem::TGemPtr<Canvas::XGfxBackend>& pBackend)
{
    Gem::TGemPtr<Canvas::XPlugin> pPlugin;
    ASSERT_TRUE(Succeeded(Canvas::LoadPluginLibrary("CanvasGfx12.dll", &pPlugin)));
    ASSERT_TRUE(Succeeded(pPlugin->QueryInterface(&pBackend)));
}

// Shared helper: create a CanvasGfx12 device registered with pEngine, with default settings,
// beside the engine's own graphics device, for tests of objects of another device.
inline void CreateTestDevice(
    Canvas::XEngine *pEngine,
    const char *name,
    Gem::TGemPtr<Canvas::XGfxDevice>& pDevice)
{
    Gem::TGemPtr<Canvas::XGfxBackend> pBackend;
    GetTestGfxBackend(pBackend);
    ASSERT_NE(nullptr, pBackend.Get());
    ASSERT_TRUE(Succeeded(pBackend->CreateDevice(pEngine, Canvas::GfxDeviceDesc{}, name, &pDevice)));
}

// Shared helper: create an engine with the CanvasGfx12 backend, which creates the engine's
// graphics device and renderer; pDevice receives the engine's graphics device.
inline void CreateTestEngineAndDevice(
    Gem::TGemPtr<Canvas::XEngine>& pEngine,
    Gem::TGemPtr<Canvas::XGfxDevice>& pDevice)
{
    Gem::TGemPtr<Canvas::XGfxBackend> pBackend;
    GetTestGfxBackend(pBackend);
    ASSERT_NE(nullptr, pBackend.Get());
    Canvas::EngineDesc desc;
    desc.pGraphicsBackend = pBackend;
    ASSERT_TRUE(Succeeded(Canvas::CreateEngine(desc, &pEngine)));
    pDevice = pEngine->GetGfxDevice();
}

// Shared helpers: emplace a game session in pEngine, which retains it, and a world or UI graph
// in it.  Tests of a world or UI graph that need no other part of its session use these.
// ppSessionOut, when given, receives the world's session, which a test that removes the world
// uses.
inline Gem::Result CreateTestWorld(Canvas::XEngine *pEngine, Canvas::XWorld **ppWorld,
    const char *name = nullptr, Canvas::XGameSession **ppSessionOut = nullptr)
{
    Gem::TGemPtr<Canvas::XGameSession> pSession;
    Gem::Result result = pEngine->EmplaceGameSession("TestGame", &pSession);
    if (Gem::Failed(result))
        return result;
    result = pSession->EmplaceWorld(name, ppWorld);
    if (Gem::Succeeded(result) && ppSessionOut)
        *ppSessionOut = pSession.Detach();
    return result;
}

// Shared helper: makes a node of pWorld that is out of its scene graph, which *ppNode retains:
// the node is made under the world's root node and moved out of the graph.  Tests use one as a
// node to give a world object, or as the root of a graph of the world's nodes outside its scene
// graph.
inline Gem::Result MakeNodeOutOfGraph(Canvas::XWorld *pWorld, const char *name, Canvas::XSceneNode **ppNode)
{
    Gem::Result result = pWorld->GetRootNode()->EmplaceChildNode(name, ppNode);
    return Gem::Succeeded(result) ? (*ppNode)->Move(nullptr) : result;
}

inline Gem::Result CreateTestUIGraph(Canvas::XEngine *pEngine, Canvas::XUIGraph **ppGraph)
{
    Gem::TGemPtr<Canvas::XGameSession> pSession;
    Gem::Result result = pEngine->EmplaceGameSession("TestGame", &pSession);
    return Gem::Succeeded(result) ? pSession->EmplaceUIGraph(ppGraph) : result;
}
