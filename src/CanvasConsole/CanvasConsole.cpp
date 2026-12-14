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

void DumpNode(Canvas::XSceneNode *pNode, const std::string &indent)
{
    const char * szName = pNode->GetName();
    if (szName)
    {
        std::cout << indent << szName << std::endl;
    }
    else
    {
        std::cout << indent << "<unnamed node>" << std::endl;
    }

    // Dump children
    for (Canvas::XSceneNode *pChild = pNode->GetFirstChild(); pChild; pChild = pNode->GetNextChild(pChild))
    {
        DumpNode(pChild, indent + "  ");
    }
}

int main()
{
    Gem::TGemPtr<Canvas::XEngine> pEngine;
    Gem::Result result = Canvas::CreateEngine(nullptr, &pEngine);

    Gem::TGemPtr<Canvas::XPlugin> pPlugin;
    result = pEngine->LoadPlugin("CanvasGfx12.dll", &pPlugin);

    Gem::TGemPtr<Canvas::XGfxBackend> pBackend;
    result = pPlugin->QueryInterface(&pBackend);

    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    result = pBackend->CreateDevice(pEngine, Canvas::GfxDeviceDesc{}, "ConsoleDevice", &pDevice);

    Gem::TGemPtr<Canvas::XWorld> pWorld;
    result = pEngine->CreateWorld(pDevice, &pWorld);

    DumpNode(pWorld->GetRootNode(), "");
}

