//================================================================================================
// UIElement - Implementation
//================================================================================================

#include "pch.h"
#include "UIElement.h"
#include "UITextElement.h"
#include "UIGraph.h"

namespace Canvas
{

//================================================================================================
// CUINodeImpl
//================================================================================================

CUINodeImpl* CUINodeImpl::GetImpl(XUINode* pNode)
{
    return static_cast<CUINodeImpl*>(pNode);
}

CUINodeImpl::~CUINodeImpl()
{
    ChildNode* pChild = m_pFirstChild;
    while (pChild)
    {
        CUINodeImpl* pImpl = GetImpl(pChild->pNode);
        if (pImpl)
        {
            pImpl->m_pParent = nullptr;
            pImpl->m_pMyEntry = nullptr;
        }
        ChildNode* pNext = pChild->pNext;
        delete pChild;
        pChild = pNext;
    }
    m_pFirstChild = nullptr;
    m_pLastChild = nullptr;

    // An element held elsewhere outlives this node, so its pointer to this node is cleared
    for (ElementEntry &entry : m_Elements)
        entry.pInternal->SetNode(nullptr);
}

bool CUINodeImpl::IsQueued() const
{
    for (const CUINodeImpl* pNode = this; pNode; pNode = pNode->m_pParent)
    {
        if (pNode->m_Queued)
            return true;
    }
    return false;
}

void CUINodeImpl::Unlink()
{
    if (m_pParent)
        m_pParent->UnlinkChild(m_pMyEntry);
}

void CUINodeImpl::ClearGraph()
{
    m_pGraph = nullptr;
    for (ChildNode* pChild = m_pFirstChild; pChild; pChild = pChild->pNext)
        GetImpl(pChild->pNode)->ClearGraph();
}

void CUINodeImpl::SetCallbackThread(std::thread::id callbackThread)
{
    m_CallbackThread = callbackThread;
    for (ChildNode* pChild = m_pFirstChild; pChild; pChild = pChild->pNext)
        GetImpl(pChild->pNode)->SetCallbackThread(callbackThread);
}

void CUINodeImpl::UnlinkChild(ChildNode* pEntry)
{
    CUINodeImpl* pImpl = GetImpl(pEntry->pNode);
    pImpl->m_pParent = nullptr;
    pImpl->m_pMyEntry = nullptr;

    if (pEntry->pPrev)
        pEntry->pPrev->pNext = pEntry->pNext;
    else
        m_pFirstChild = pEntry->pNext;

    if (pEntry->pNext)
        pEntry->pNext->pPrev = pEntry->pPrev;
    else
        m_pLastChild = pEntry->pPrev;

    delete pEntry;
}

Gem::Result CUINodeImpl::LinkChild(CUINodeImpl* pChild, ChildNode* pBefore)
{
    // The new entry holds the child before its old entry releases it
    ChildNode* pEntry = new (std::nothrow) ChildNode();
    if (!pEntry)
        return Gem::Result::OutOfMemory;
    pEntry->pNode = pChild;

    if (pChild->m_pParent)
        pChild->m_pParent->UnlinkChild(pChild->m_pMyEntry);

    pEntry->pNext = pBefore;
    pEntry->pPrev = pBefore ? pBefore->pPrev : m_pLastChild;
    if (pEntry->pPrev)
        pEntry->pPrev->pNext = pEntry;
    else
        m_pFirstChild = pEntry;
    if (pBefore)
        pBefore->pPrev = pEntry;
    else
        m_pLastChild = pEntry;

    pChild->m_pParent = this;
    pChild->m_pMyEntry = pEntry;
    pChild->SetCallbackThread(m_CallbackThread);
    return Gem::Result::Success;
}

GEMMETHODIMP CUINodeImpl::EmplaceChildNode(const char* name, XUINode** ppNode)
{
    if (ppNode)
        *ppNode = nullptr;

    Gem::TGemPtr<CUINodeImpl> pNode;
    Gem::Result result = CreateAndRegister(&pNode, m_pEngine, name, m_pGraph);
    if (Gem::Succeeded(result))
        result = LinkChild(pNode, nullptr);
    if (Gem::Failed(result))
        return result;

    if (ppNode)
        *ppNode = pNode.Detach();
    return Gem::Result::Success;
}

GEMMETHODIMP CUINodeImpl::Move(XUINode* pNewParent, XUINode* pBefore)
{
    if (!pNewParent)
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XUINode::Move: the new parent is nullptr");
        return Gem::Result::InvalidArg;
    }
    if (pNewParent->GetEngine() != m_pEngine || (pBefore && pBefore->GetEngine() != m_pEngine))
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XUINode::Move: the new parent or pBefore was created by another engine");
        return Gem::Result::InvalidArg;
    }
    CUINodeImpl* pParent = GetImpl(pNewParent);
    CUINodeImpl* pBeforeImpl = GetImpl(pBefore);
    if (pBeforeImpl && pBeforeImpl->m_pParent != pParent)
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XUINode::Move: pBefore is not a child of the new parent");
        return Gem::Result::InvalidArg;
    }

    // A node placed before itself is already in place
    if (pBeforeImpl == this)
        return Gem::Result::Success;

    if (m_IsGraphRoot)
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XUINode::Move: a UI graph's root node does not move");
        return Gem::Result::InvalidArg;
    }

    if (pParent->m_pGraph != m_pGraph)
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XUINode::Move: the new parent is in another UI graph");
        return Gem::Result::InvalidArg;
    }

    // A node is never its own ancestor
    for (CUINodeImpl* pAncestor = pParent; pAncestor; pAncestor = pAncestor->m_pParent)
    {
        if (pAncestor == this)
        {
            Canvas::LogError(m_pEngine->GetLogger(), "XUINode::Move: the new parent is in this node's subtree");
            return Gem::Result::InvalidArg;
        }
    }

    // A node in a queued subtree that leaves it stays queued, as an entry of its own
    if (!m_Queued && IsQueued() && !pParent->IsQueued())
    {
        Gem::Result result = m_pGraph->QueueNode(this);
        if (Gem::Failed(result))
            return result;
    }

    return pParent->LinkChild(this, pBeforeImpl ? pBeforeImpl->m_pMyEntry : nullptr);
}

GEMMETHODIMP CUINodeImpl::Remove()
{
    if (m_IsGraphRoot)
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XUINode::Remove: a UI graph's root node is not removed");
        return Gem::Result::InvalidArg;
    }
    if (IsQueued())
        return Gem::Result::Success;
    return m_pGraph->QueueNode(this);
}

GEMMETHODIMP_(XUINode*) CUINodeImpl::GetFirstChild()
{
    return m_pFirstChild ? m_pFirstChild->pNode.Get() : nullptr;
}

GEMMETHODIMP_(XUINode*) CUINodeImpl::GetNextSibling()
{
    if (!m_pMyEntry || !m_pMyEntry->pNext)
        return nullptr;
    return m_pMyEntry->pNext->pNode.Get();
}

void CUINodeImpl::SetLocalPosition(const Math::FloatVector2& position)
{
    if (m_LocalPosition.X == position.X && m_LocalPosition.Y == position.Y)
        return;

    m_LocalPosition = position;
}

// Opacity outside [0, 1], or NaN, is clamped, so a draw never scales colors up or by NaN
GEMMETHODIMP_(void) CUINodeImpl::SetOpacity(float opacity)
{
    m_Opacity = opacity >= 0.0f ? std::min(opacity, 1.0f) : 0.0f;
}

GEMMETHODIMP_(Math::FloatVector2) CUINodeImpl::GetGlobalPosition()
{
    if (m_pParent)
    {
        Math::FloatVector2 parentGlobal = m_pParent->GetGlobalPosition();
        return Math::FloatVector2(parentGlobal.X + m_LocalPosition.X,
                                  parentGlobal.Y + m_LocalPosition.Y);
    }
    return m_LocalPosition;
}

GEMMETHODIMP CUINodeImpl::EmplaceUITextElement(const char* name, XUITextElement** ppElement)
{
    CFunctionSentinel sentinel("XUINode::EmplaceUITextElement", m_pEngine->GetLogger());

    if (ppElement)
        *ppElement = nullptr;

    Gem::TGemPtr<CUITextElement> pElement;
    Gem::Result result = CreateAndRegister(&pElement, m_pEngine, name);
    if (Gem::Failed(result))
        return result;

    // The element holds its XUIElementInternal, so the node keeps a weak pointer to it beside
    // its strong pointer to the element.
    try
    {
        m_Elements.push_back({ pElement.Get(), pElement->GetInternal() });
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }
    pElement->GetInternal()->SetNode(this);

    if (ppElement)
        *ppElement = pElement.Detach();
    return Gem::Result::Success;
}

GEMMETHODIMP CUINodeImpl::RemoveUIElement(_In_ XUIElement* pElement)
{
    auto it = std::find_if(m_Elements.begin(), m_Elements.end(),
        [pElement](const ElementEntry &entry) { return entry.pElement.Get() == pElement; });
    if (!pElement || it == m_Elements.end())
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XUINode::RemoveUIElement: the element is not on this node");
        return Gem::Result::InvalidArg;
    }

    // Releasing this node's reference may destroy the element, so its node is cleared first.
    it->pInternal->SetNode(nullptr);
    m_Elements.erase(it);
    return Gem::Result::Success;
}

} // namespace Canvas
