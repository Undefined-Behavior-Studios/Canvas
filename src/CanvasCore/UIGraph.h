//================================================================================================
// CUIGraph - UI graph with dirty-tracked update and render submission
//================================================================================================

#pragma once
#include "UIElement.h"

namespace Canvas
{

class CUIGraph : public TObject<XUIGraph>
{
    Gem::TGemPtr<CUINodeImpl> m_pRootNode;
    Gem::TGemPtr<XGfxDevice> m_pDevice;

    // The thread Update is bound to: the creating thread, or the callback thread of the world
    // that holds the graph.
    std::thread::id m_CallbackThread = std::this_thread::get_id();

public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XUIGraph)
        GEM_INTERFACE_ENTRY(XObject)
    END_GEM_INTERFACE_MAP()

    CUIGraph() = default;
    CUIGraph(XEngine* pEngine, XGfxDevice* pDevice) : TObject(pEngine), m_pDevice(pDevice) {}

    void Initialize();
    void Uninitialize() {}

    void SetCallbackThread(std::thread::id callbackThread)
    {
        m_CallbackThread = callbackThread;
        m_pRootNode->SetCallbackThread(callbackThread);
    }

    GEMMETHOD_(XGfxDevice*, GetDevice)() override { return m_pDevice.Get(); }
    GEMMETHOD(RemoveElement)(XUIElement* pElement) override;
    GEMMETHOD(CreateNode)(XUINode* pParent, XUINode** ppNode) override;
    GEMMETHOD_(XUINode*, GetRootNode)() override { return m_pRootNode.Get(); }
    GEMMETHOD(Update)() override;
    GEMMETHOD(SubmitRenderables)(XGfxRenderQueue* pRenderQueue) override;

    // Updates the nodes' bound elements, which runs no app code, and adds the nodes' handlers to
    // release.  Called by Update, and by the Update of the world that holds the graph.
    Gem::Result UpdateNodes(CExpiredHandlerRelease &release);

private:
    Gem::Result UpdateNode(CUINodeImpl* pNode, CExpiredHandlerRelease &release);
    Gem::Result SubmitNode(XUINode* pNode, XGfxRenderQueue* pRenderQueue);
};

} // namespace Canvas
