//================================================================================================
// UIElement - Implementation
//================================================================================================

#include "pch.h"
#include "UIElement.h"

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
    for (BoundElement &bound : m_Elements)
    {
        if (bound.pInternal->GetNode() == this)
            bound.pInternal->SetNode(nullptr);
    }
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
    Gem::Result result = CreateAndRegister(&pNode, m_pEngine, name, m_pScope);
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
    if ((pNewParent && pNewParent->GetEngine() != m_pEngine) || (pBefore && pBefore->GetEngine() != m_pEngine))
    {
        Canvas::LogError(m_pEngine->GetLogger(), "XUINode::Move: the new parent or pBefore was created by another engine");
        return Gem::Result::InvalidArg;
    }
    CUINodeImpl* pParent = GetImpl(pNewParent);
    CUINodeImpl* pBeforeImpl = GetImpl(pBefore);
    if (pBeforeImpl && (!pParent || pBeforeImpl->m_pParent != pParent))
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

    if (!pParent)
    {
        if (m_pParent)
        {
            // The parent may hold the last reference to this node
            Gem::TGemPtr<XUINode> pKeepAlive(this);
            m_pParent->UnlinkChild(m_pMyEntry);
        }
        return Gem::Result::Success;
    }

    if (pParent->m_pScope != m_pScope)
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

    return pParent->LinkChild(this, pBeforeImpl ? pBeforeImpl->m_pMyEntry : nullptr);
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

GEMMETHODIMP CUINodeImpl::BindElement(_In_ XUIElement* pElement)
{
    if (!pElement)
        return Gem::Result::BadPointer;

    // Only CanvasCore's elements have an XUIElementInternal.  The element holds it, so the node
    // keeps a weak pointer to it beside its strong pointer to the element.
    Gem::TGemPtr<XUIElementInternal> pInternal;
    if (Gem::Failed(pElement->QueryInterface(&pInternal)))
    {
        Canvas::LogError(GetEngine()->GetLogger(), "XUINode::BindElement: the element was not created by XEngine");
        return Gem::Result::InvalidArg;
    }

    XUINode* pCurrentNode = pInternal->GetNode();
    if (pCurrentNode == this)
        return Gem::Result::Success;

    // This node takes its reference before the previous node releases its own, which may be
    // the last.
    try
    {
        m_Elements.push_back({ pElement, pInternal.Get() });
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }

    if (pCurrentNode)
        pCurrentNode->UnbindElement(pElement);

    pInternal->SetNode(this);
    return Gem::Result::Success;
}

GEMMETHODIMP CUINodeImpl::UnbindElement(_In_ XUIElement* pElement)
{
    if (!pElement)
        return Gem::Result::BadPointer;

    auto it = std::find_if(m_Elements.begin(), m_Elements.end(),
        [pElement](const BoundElement &bound) { return bound.pElement.Get() == pElement; });
    if (it == m_Elements.end())
        return Gem::Result::InvalidArg;

    // Releasing this node's reference may destroy the element, so its node is cleared first.
    it->pInternal->SetNode(nullptr);
    m_Elements.erase(it);
    return Gem::Result::Success;
}

} // namespace Canvas
