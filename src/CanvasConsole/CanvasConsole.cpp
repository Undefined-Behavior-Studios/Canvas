// CanvasConsole.cpp : This file contains the 'main' function. Program execution begins and ends there.
//

#include "pch.h"
#include <iostream>

// D3D12 Agility SDK exports: the D3D12 runtime loads D3D12Core.dll from D3D12SDKPath when its
// SDK version matches D3D12SDKVersion.
extern "C" { __declspec(dllexport) extern const UINT D3D12SDKVersion = CANVAS_D3D12_SDK_VERSION; }
extern "C" { __declspec(dllexport) extern const char* D3D12SDKPath = ".\\D3D12\\"; }

float DoVectorThing(float v[2])
{
    return v[0] + v[1];
}

// Writes the world object's nodes, each indented under its parent.  Nodes are listed parents
// first, so a node's depth is one more than its parent's.
void DumpNodes(Canvas::XWorldObject *pObject)
{
    std::vector<size_t> depths(pObject->GetNodeCount(), 0);
    for (uint32_t node = 0; node < pObject->GetNodeCount(); ++node)
    {
        const uint32_t parent = pObject->GetNodeParent(node);
        if (parent != Canvas::InvalidIndex)
            depths[node] = depths[parent] + 1;
        const char *szName = pObject->GetNodeName(node);
        std::cout << std::string(depths[node] * 2, ' ') << (szName ? szName : "<unnamed node>") << std::endl;
    }
}

int main()
{
    Gem::TGemPtr<Canvas::XPlugin> pPlugin;
    Gem::Result result = Canvas::LoadPluginLibrary("CanvasGfx12.dll", &pPlugin);

    Gem::TGemPtr<Canvas::XGfxBackend> pBackend;
    result = pPlugin->QueryInterface(&pBackend);

    Canvas::EngineDesc engineDesc;
    engineDesc.pGraphicsBackend = pBackend;
    Gem::TGemPtr<Canvas::XEngine> pEngine;
    result = Canvas::CreateEngine(engineDesc, &pEngine);

    Gem::TGemPtr<Canvas::XGameSession> pSession;
    result = pEngine->EmplaceGameSession("Console", &pSession);

    Gem::TGemPtr<Canvas::XWorld> pWorld;
    result = pSession->EmplaceWorld(nullptr, &pWorld);

    Gem::TGemPtr<Canvas::XWorldObject> pObject;
    result = pWorld->GetSceneGraph()->EmplaceWorldObject(nullptr, "Console", &pObject);

    DumpNodes(pObject);
}

