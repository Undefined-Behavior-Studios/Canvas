//================================================================================================
// UIElement - UI node implementation
//
// CUINodeImpl: XUINode implementation - tree structure and screen-space position
//================================================================================================

#pragma once
#include "Engine.h"
#include "Object.h"
#include "EventSource.h"

namespace Canvas
{

//================================================================================================
// CUINodeImpl - XUINode implementation
//================================================================================================

class CUINodeImpl : public TObject<XUINode>
{
public:
    struct ChildNode
    {
        Gem::TGemPtr<XUINode> pNode;
        ChildNode* pPrev = nullptr;
        ChildNode* pNext = nullptr;
    };

protected:
    CUINodeImpl* m_pParent = nullptr;
    ChildNode* m_pFirstChild = nullptr;
    ChildNode* m_pLastChild = nullptr;
    ChildNode* m_pMyEntry = nullptr;

    Math::FloatVector2 m_LocalPosition = {};

    std::vector<Gem::TGemPtr<XUIElement>> m_Elements;

    // The callback thread of the UI graph whose tree the node is in, or was last in.
    std::thread::id m_CallbackThread = std::this_thread::get_id();

    Gem::TAggregate<TEventSource<CUINodeImpl>, CUINodeImpl> m_EventSource;

public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XUINode)
        GEM_INTERFACE_ENTRY(XObject)
        GEM_INTERFACE_ENTRY_AGGREGATE(XEventSource, &m_EventSource)
    END_GEM_INTERFACE_MAP()

    CUINodeImpl(XEngine* pEngine) : TObject(pEngine), m_EventSource(this, this, pEngine) {}
    ~CUINodeImpl();

    void Initialize() {}
    void Uninitialize() { m_EventSource.ClearHandlers(); }

    // The node's event source, and what it asks of the node.
    TEventSource<CUINodeImpl> &GetEventSource() { return m_EventSource; }
    bool HasCallbackThread() const { return true; }
    bool CanRaiseEvents() const { return true; }
    bool IsOnCallbackThread() const { return std::this_thread::get_id() == m_CallbackThread; }

    CUINodeImpl *GetParentImpl() { return m_pParent; }

    // Gives the node and its subtree a UI graph's callback thread.
    void SetCallbackThread(std::thread::id callbackThread);

    // XUINode interface
    GEMMETHOD(AddChild)(_In_ XUINode* pChild) final;
    GEMMETHOD(RemoveChild)(_In_ XUINode* pChild) final;
    GEMMETHOD_(XUINode*, GetParent)() final { return m_pParent; }
    GEMMETHOD_(XUINode*, GetFirstChild)() final;
    GEMMETHOD_(XUINode*, GetNextSibling)() final;

    GEMMETHOD_(const Math::FloatVector2&, GetLocalPosition)() const final { return m_LocalPosition; }
    GEMMETHOD_(void, SetLocalPosition)(const Math::FloatVector2& position) final;
    GEMMETHOD_(Math::FloatVector2, GetGlobalPosition)() final;

    GEMMETHOD(BindElement)(_In_ XUIElement* pElement) final;
    GEMMETHOD(UnbindElement)(_In_ XUIElement* pElement) final;
    GEMMETHOD_(uint32_t, GetBoundElementCount)() final { return static_cast<uint32_t>(m_Elements.size()); }
    GEMMETHOD_(XUIElement*, GetBoundElement)(uint32_t index) final { return m_Elements[index].Get(); }

private:
    static CUINodeImpl* GetImpl(XUINode* pNode);
    // Takes the child that pEntry holds out of this node's children and deletes pEntry.
    void UnlinkChild(ChildNode* pEntry);
};

} // namespace Canvas

