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

GEMMETHODIMP CUINodeImpl::AddChild(_In_ XUINode* pChild)
{
    if (!pChild)
        return Gem::Result::BadPointer;

    CUINodeImpl* pImpl = GetImpl(pChild);
    if (pImpl->m_pParent == this)
        return Gem::Result::Success;

    // A node is never added to its own subtree
    for (CUINodeImpl* pAncestor = this; pAncestor; pAncestor = pAncestor->m_pParent)
    {
        if (pAncestor == pImpl)
            return Gem::Result::InvalidArg;
    }

    ChildNode* pEntry = new (std::nothrow) ChildNode();
    if (!pEntry)
        return Gem::Result::OutOfMemory;
    pEntry->pNode = pChild;

    if (pImpl->m_pParent)
        pImpl->m_pParent->UnlinkChild(pImpl->m_pMyEntry);

    pImpl->m_pParent = this;
    pImpl->m_pMyEntry = pEntry;
    pImpl->SetCallbackThread(m_CallbackThread);

    if (!m_pFirstChild)
    {
        m_pFirstChild = pEntry;
        m_pLastChild = pEntry;
    }
    else
    {
        pEntry->pPrev = m_pLastChild;
        m_pLastChild->pNext = pEntry;
        m_pLastChild = pEntry;
    }

    return Gem::Result::Success;
}

GEMMETHODIMP CUINodeImpl::RemoveChild(_In_ XUINode* pChild)
{
    if (!pChild)
        return Gem::Result::BadPointer;

    CUINodeImpl* pImpl = GetImpl(pChild);
    if (pImpl->m_pParent != this)
        return Gem::Result::InvalidArg;

    UnlinkChild(pImpl->m_pMyEntry);
    return Gem::Result::Success;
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
