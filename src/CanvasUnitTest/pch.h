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

#include <new>
#include <vector>
#include <map>
#include <string>
#include <thread>

// Shared helper: create a real GFX device, with default settings, for tests that need to
// construct scene-graphs or other objects whose APIs require an XGfxDevice.  Tests run from the
// runtime image directory so CanvasGfx12.dll is loadable.
inline void CreateTestDevice(
    Canvas::XEngine *pEngine,
    const char *name,
    Gem::TGemPtr<Canvas::XGfxDevice>& pDevice)
{
    Gem::TGemPtr<Canvas::XPlugin> pPlugin;
    ASSERT_TRUE(Succeeded(pEngine->LoadPlugin("CanvasGfx12.dll", &pPlugin)));
    Gem::TGemPtr<Canvas::XGfxBackend> pBackend;
    ASSERT_TRUE(Succeeded(pPlugin->QueryInterface(&pBackend)));
    ASSERT_TRUE(Succeeded(pBackend->CreateDevice(pEngine, Canvas::GfxDeviceDesc{}, name, &pDevice)));
}

// Shared helper: create an engine and a device of it (see CreateTestDevice).
inline void CreateTestEngineAndDevice(
    Gem::TGemPtr<Canvas::XEngine>& pEngine,
    Gem::TGemPtr<Canvas::XGfxDevice>& pDevice)
{
    ASSERT_TRUE(Succeeded(Canvas::CreateEngine(nullptr, &pEngine)));
    CreateTestDevice(pEngine, "TestDevice", pDevice);
}
