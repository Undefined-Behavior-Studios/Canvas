//================================================================================================
// UIElement - UI graph node implementation
//
// CUIGraphNodeImpl: XUIGraphNode implementation - tree structure and screen-space position
//================================================================================================

#pragma once
#include "Engine.h"
#include "Object.h"
#include "EventSource.h"

namespace Canvas
{

//================================================================================================
// CUIGraphNodeImpl - XUIGraphNode implementation
//================================================================================================

class CUIGraphNodeImpl : public TObject<XUIGraphNode>
{
public:
    struct ChildNode
    {
        Gem::TGemPtr<XUIGraphNode> pNode;
        ChildNode* pPrev = nullptr;
        ChildNode* pNext = nullptr;
    };

protected:
    CUIGraphNodeImpl* m_pParent = nullptr;
    ChildNode* m_pFirstChild = nullptr;
    ChildNode* m_pLastChild = nullptr;
    ChildNode* m_pMyEntry = nullptr;

    Math::FloatVector2 m_LocalPosition = {};

    std::vector<Gem::TGemPtr<XUIElement>> m_Elements;

    // The callback thread of the UI graph whose tree the node is in, or was last in.
    std::thread::id m_CallbackThread = std::this_thread::get_id();

    Gem::TAggregate<TEventSource<CUIGraphNodeImpl>, CUIGraphNodeImpl> m_EventSource;

public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XUIGraphNode)
        GEM_INTERFACE_ENTRY(XObject)
        GEM_INTERFACE_ENTRY_AGGREGATE(XEventSource, &m_EventSource)
    END_GEM_INTERFACE_MAP()

    CUIGraphNodeImpl(XEngine* pEngine) : TObject(pEngine), m_EventSource(this, this, pEngine) {}
    ~CUIGraphNodeImpl();

    void Initialize() {}
    void Uninitialize() { m_EventSource.ClearHandlers(); }

    // The node's event source, and what it asks of the node.
    TEventSource<CUIGraphNodeImpl> &GetEventSource() { return m_EventSource; }
    bool HasCallbackThread() const { return true; }
    bool CanRaiseEvents() const { return true; }
    bool IsOnCallbackThread() const { return std::this_thread::get_id() == m_CallbackThread; }

    CUIGraphNodeImpl *GetParentImpl() { return m_pParent; }

    // Gives the node and its subtree a UI graph's callback thread.
    void SetCallbackThread(std::thread::id callbackThread);

    // XUIGraphNode interface
    GEMMETHOD(AddChild)(_In_ XUIGraphNode* pChild) final;
    GEMMETHOD(RemoveChild)(_In_ XUIGraphNode* pChild) final;
    GEMMETHOD_(XUIGraphNode*, GetParent)() final { return m_pParent; }
    GEMMETHOD_(XUIGraphNode*, GetFirstChild)() final;
    GEMMETHOD_(XUIGraphNode*, GetNextSibling)() final;

    GEMMETHOD_(const Math::FloatVector2&, GetLocalPosition)() const final { return m_LocalPosition; }
    GEMMETHOD_(void, SetLocalPosition)(const Math::FloatVector2& position) final;
    GEMMETHOD_(Math::FloatVector2, GetGlobalPosition)() final;

    GEMMETHOD(BindElement)(_In_ XUIElement* pElement) final;
    GEMMETHOD(UnbindElement)(_In_ XUIElement* pElement) final;
    GEMMETHOD_(uint32_t, GetBoundElementCount)() final { return static_cast<uint32_t>(m_Elements.size()); }
    GEMMETHOD_(XUIElement*, GetBoundElement)(uint32_t index) final { return m_Elements[index].Get(); }

private:
    static CUIGraphNodeImpl* GetImpl(XUIGraphNode* pNode);
    // Takes the child that pEntry holds out of this node's children and deletes pEntry.
    void UnlinkChild(ChildNode* pEntry);
};

} // namespace Canvas

