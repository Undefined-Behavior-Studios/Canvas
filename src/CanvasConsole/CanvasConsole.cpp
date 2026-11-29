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
    Gem::TGemPtr<Canvas::XCanvas> pCanvas;
    Gem::Result result = Canvas::CreateCanvas(nullptr, &pCanvas);

    Gem::TGemPtr<Canvas::XCanvasPlugin> pPlugin;
    result = pCanvas->LoadPlugin("CanvasGfx12.dll", &pPlugin);

    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    result = pPlugin->CreateCanvasElement(
        pCanvas, Canvas::TypeId::GfxDevice, "ConsoleDevice",
        Canvas::XGfxDevice::IId, reinterpret_cast<void**>(&pDevice));

    Gem::TGemPtr<Canvas::XWorld> pWorld;
    result = pCanvas->CreateWorld(pDevice, &pWorld);

    DumpNode(pWorld->GetRootNode(), "");
}

