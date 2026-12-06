//================================================================================================
// CUIGraph - Implementation
//================================================================================================

#include "pch.h"
#include "UIGraph.h"

namespace Canvas
{

//------------------------------------------------------------------------------------------------
void CUIGraph::Initialize()
{
    Gem::ThrowGemError(CreateAndRegister(&m_pRootNode, m_pEngine, "UIRoot")); // throw(Gem::GemError)
}

//------------------------------------------------------------------------------------------------
Gem::Result CUIGraph::CreateNode(XUIGraphNode* pParent, XUIGraphNode** ppNode)
{
    if (!ppNode)
        return Gem::Result::BadPointer;

    *ppNode = nullptr;

    XUIGraphNode* pParentNode = pParent ? pParent : m_pRootNode.Get();

    Gem::TGemPtr<CUIGraphNodeImpl> pNode;
    Gem::Result result = CreateAndRegister(&pNode, m_pEngine, "UINode");
    if (Gem::Failed(result))
        return result;
    pNode->SetCallbackThread(m_CallbackThread);
    result = pParentNode->AddChild(pNode.Get());
    if (Gem::Failed(result))
        return result;

    *ppNode = pNode.Detach();
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
Gem::Result CUIGraph::RemoveElement(XUIElement* pElement)
{
    if (!pElement)
        return Gem::Result::BadPointer;

    // Unbind from node - vertex allocation stays with the element
    return pElement->Detach();
}

//------------------------------------------------------------------------------------------------
Gem::Result CUIGraph::Update()
{
    if (std::this_thread::get_id() != m_CallbackThread)
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XUIGraph::Update: called from a thread other than the UI graph's callback thread");
        return Gem::Result::WrongThread;
    }

    // Releasing expired handlers runs app code, so it waits until the walk is done
    CExpiredHandlerRelease release;
    Gem::Result result = UpdateNodes(release);
    release.Release();
    return result;
}

//------------------------------------------------------------------------------------------------
Gem::Result CUIGraph::UpdateNodes(CExpiredHandlerRelease &release)
{
    return UpdateNode(m_pRootNode.Get(), release);
}

//------------------------------------------------------------------------------------------------
Gem::Result CUIGraph::UpdateNode(CUIGraphNodeImpl* pNode, CExpiredHandlerRelease &release)
{
    pNode->GetEventSource().CollectExpiredHandlers(release);

    for (uint32_t i = 0; i < pNode->GetBoundElementCount(); ++i)
    {
        XUIElement* pElem = pNode->GetBoundElement(i);
        if (!pElem->IsVisible())
            continue;

        Gem::Result result = pElem->Update();
        if (Gem::Failed(result))
            return result;
    }

    // Recurse to child nodes
    XUIGraphNode* pChild = pNode->GetFirstChild();
    while (pChild)
    {
        Gem::Result result = UpdateNode(static_cast<CUIGraphNodeImpl*>(pChild), release);
        if (Gem::Failed(result))
            return result;
        pChild = pChild->GetNextSibling();
    }

    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
Gem::Result CUIGraph::SubmitRenderables(XGfxRenderQueue* pRenderQueue)
{
    if (!m_pDevice)
        return Gem::Result::Success;
    if (!pRenderQueue)
        return Gem::Result::BadPointer;

    try
    {
        // Walk node tree: submit nodes with visible content
        std::vector<XUIGraphNode*> stack;
        stack.push_back(m_pRootNode.Get());
        while (!stack.empty())
        {
            XUIGraphNode* pNode = stack.back();
            stack.pop_back();

            bool hasVisibleElements = false;
            uint32_t elemCount = pNode->GetBoundElementCount();
            for (uint32_t i = 0; i < elemCount; ++i)
            {
                XUIElement* pElem = pNode->GetBoundElement(i);
                if (!pElem->IsVisible() || !pElem->HasContent())
                    continue;

                hasVisibleElements = true;
            }

            if (hasVisibleElements)
            {
                Gem::Result result = pRenderQueue->SubmitForUIRender(pNode);
                if (Gem::Failed(result))
                    return result;
            }

            for (XUIGraphNode* pChild = pNode->GetFirstChild(); pChild; pChild = pChild->GetNextSibling())
                stack.push_back(pChild);
        }
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }

    return Gem::Result::Success;
}

} // namespace Canvas

