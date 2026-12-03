//================================================================================================
// UIElement - UI graph node implementation
//
// CUIGraphNodeImpl: XUINode implementation - tree structure and screen-space position
//================================================================================================

#pragma once
#include "Canvas.h"
#include "CanvasElement.h"

namespace Canvas
{

//================================================================================================
// CUIGraphNodeImpl - XUINode implementation
//================================================================================================

class CUIGraphNodeImpl : public TCanvasElement<XUINode>
{
public:
    struct ChildNode
    {
        Gem::TGemPtr<XUINode> pNode;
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

public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XUINode)
        GEM_INTERFACE_ENTRY(XCanvasElement)
        GEM_INTERFACE_ENTRY(XNamedElement)
    END_GEM_INTERFACE_MAP()

    CUIGraphNodeImpl() = default;
    CUIGraphNodeImpl(XCanvas* pCanvas) : TCanvasElement(pCanvas) {}
    ~CUIGraphNodeImpl();

    void Initialize() {}
    void Uninitialize() {}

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
    static CUIGraphNodeImpl* GetImpl(XUINode* pNode);
    ChildNode* FindChildNode(XUINode* pChild);
};

} // namespace Canvas

