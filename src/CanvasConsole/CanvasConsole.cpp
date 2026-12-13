// CanvasConsole.cpp : This file contains the 'main' function. Program execution begins and ends there.
//

#include "pch.h"
#include <iostream>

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

