//================================================================================================
// UIElement - UI node and element implementation
//
// CUINodeImpl: XUINode implementation - tree structure and screen-space position
// XUIElementInternal: what a UI node and graph ask of a UI element
// TUIElement: what every UI element implements - its node, visibility, and local offset
//================================================================================================

#pragma once
#include "Engine.h"
#include "Object.h"
#include "EventSource.h"
#include "UIDrawList.h"

namespace Canvas
{

//================================================================================================
// TUIElement - the XUIElement methods every UI element shares
//================================================================================================

// What a UI node and graph ask of a UI element.  CanvasCore's UI elements contain it as an
// aggregate, so only they answer QueryInterface for it.
struct XUIElementInternal : public Gem::XGeneric
{
    GEM_INTERFACE_DECLARE(XUIElementInternal, 0xC3DB00C50A517B00);

    // The node the element is bound to, kept by XUINode::BindElement and UnbindElement
    GEMMETHOD_(XUINode*, GetNode)() = 0;
    GEMMETHOD_(void, SetNode)(XUINode* pNode) = 0;

    // Adds the primitives that draw the element, bound to a node at nodePosition, in pixels from
    // the graph's origin, to builder.
    GEMMETHOD(AddToDrawList)(CUIDrawBuilder &builder, const Math::FloatVector2 &nodePosition) = 0;
};

template<class TInterface>
class TUIElement : public TObject<TInterface>
{
    // The element's XUIElementInternal, which calls back into the element
    class CInternal : public XUIElementInternal
    {
        TUIElement *m_pElement;

    public:
        CInternal(TUIElement *pElement) : m_pElement(pElement) {}

        GEMMETHOD_(XUINode*, GetNode)() final { return m_pElement->m_pNode; }
        GEMMETHOD_(void, SetNode)(XUINode* pNode) final { m_pElement->m_pNode = pNode; }
        GEMMETHOD(AddToDrawList)(CUIDrawBuilder &builder, const Math::FloatVector2 &nodePosition) final
        {
            const Math::FloatVector2 &offset = m_pElement->m_LocalOffset;
            const float scale = builder.GetScale();
            return m_pElement->AddToDrawList(builder,
                Math::FloatVector2(nodePosition.X + offset.X * scale, nodePosition.Y + offset.Y * scale));
        }
    };

    Gem::TAggregate<CInternal, TUIElement> m_Internal;
    XUINode* m_pNode = nullptr;
    Math::FloatVector2 m_LocalOffset = {};
    bool m_Visible = true;

protected:
    XUIElementInternal *GetInternal() { return &m_Internal; }

    // Adds the primitives that draw the element at position, its node's global position plus
    // its local offset, in pixels from the graph's origin, to builder.  The element's own
    // lengths are UI units, builder.GetScale() pixels each.
    virtual Gem::Result AddToDrawList(CUIDrawBuilder &builder, const Math::FloatVector2 &position) = 0;

public:
    TUIElement(XEngine* pEngine) : TObject<TInterface>(pEngine), m_Internal(this, this) {}

    GEMMETHOD_(bool, IsVisible)() const final { return m_Visible; }
    GEMMETHOD_(void, SetVisible)(bool visible) final { m_Visible = visible; }
    GEMMETHOD_(XUINode*, GetAttachedNode)() final { return m_pNode; }
    GEMMETHOD(Detach)() final
    {
        if (!m_pNode)
            return Gem::Result::Success;
        // The node may hold the last reference to this element.
        Gem::TGemPtr<XUIElement> pKeepAlive(this);
        return m_pNode->UnbindElement(this);
    }
    GEMMETHOD_(const Math::FloatVector2&, GetLocalOffset)() const final { return m_LocalOffset; }
    GEMMETHOD_(void, SetLocalOffset)(const Math::FloatVector2& offset) final { m_LocalOffset = offset; }
};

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
    std::shared_ptr<NodeScope> m_pScope;
    bool m_IsGraphRoot = false;
    ChildNode* m_pFirstChild = nullptr;
    ChildNode* m_pLastChild = nullptr;
    ChildNode* m_pMyEntry = nullptr;

    Math::FloatVector2 m_LocalPosition = {};

    // Box properties
    Math::FloatVector2 m_Size = {};
    UIColor m_BackgroundColor;
    UIEdges m_BorderWidths;
    UIBorderColors m_BorderColors;
    UICornerRadii m_CornerRadii;
    float m_Opacity = 1.0f;

    bool m_Visible = true;
    bool m_ClipsContents = false;
    bool m_HitTestable = true;
    int32_t m_Layer = 0;

    // A bound element, and its XUIElementInternal, which the element holds
    struct BoundElement
    {
        Gem::TGemPtr<XUIElement> pElement;
        XUIElementInternal *pInternal;
    };
    std::vector<BoundElement> m_Elements;

    // The callback thread of the UI graph whose tree the node is in, or was last in.
    std::thread::id m_CallbackThread = std::this_thread::get_id();

    Gem::TAggregate<TEventSource<CUINodeImpl>, CUINodeImpl> m_EventSource;

public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XUINode)
        GEM_INTERFACE_ENTRY(XObject)
        GEM_INTERFACE_ENTRY_AGGREGATE(XEventSource, &m_EventSource)
    END_GEM_INTERFACE_MAP()

    CUINodeImpl(XEngine* pEngine, std::shared_ptr<NodeScope> pScope) :
        TObject(pEngine), m_pScope(std::move(pScope)), m_EventSource(this, this, pEngine) {}
    ~CUINodeImpl();

    void Initialize() {}
    void Uninitialize() { m_EventSource.ClearHandlers(); }

    // The node's event source, and what it asks of the node.
    TEventSource<CUINodeImpl> &GetEventSource() { return m_EventSource; }
    bool HasCallbackThread() const { return true; }
    bool CanRaiseEvents() const { return true; }
    bool IsOnCallbackThread() const { return std::this_thread::get_id() == m_CallbackThread; }

    CUINodeImpl *GetParentImpl() { return m_pParent; }

    // The scope this node moves in, which it shares with the nodes of its UI graph.
    const std::shared_ptr<NodeScope> &GetScope() const { return m_pScope; }

    // Makes this node its UI graph's root node, which does not move.  Set by the graph that
    // creates it.
    void SetGraphRoot() { m_IsGraphRoot = true; }

    // Gives the node and its subtree a UI graph's callback thread.
    void SetCallbackThread(std::thread::id callbackThread);

    // XUINode interface
    GEMMETHOD(EmplaceChildNode)(_In_opt_z_ const char* name, _Out_opt_ XUINode** ppNode) final;
    GEMMETHOD(Move)(_In_opt_ XUINode* pNewParent, _In_opt_ XUINode* pBefore = nullptr) final;
    GEMMETHOD_(XUINode*, GetParent)() final { return m_pParent; }
    GEMMETHOD_(XUINode*, GetFirstChild)() final;
    GEMMETHOD_(XUINode*, GetNextSibling)() final;

    GEMMETHOD_(const Math::FloatVector2&, GetLocalPosition)() const final { return m_LocalPosition; }
    GEMMETHOD_(void, SetLocalPosition)(const Math::FloatVector2& position) final;
    GEMMETHOD_(Math::FloatVector2, GetGlobalPosition)() final;

    GEMMETHOD_(const Math::FloatVector2&, GetSize)() const final { return m_Size; }
    GEMMETHOD_(void, SetSize)(const Math::FloatVector2& size) final { m_Size = size; }
    GEMMETHOD_(const UIColor&, GetBackgroundColor)() const final { return m_BackgroundColor; }
    GEMMETHOD_(void, SetBackgroundColor)(const UIColor& color) final { m_BackgroundColor = color; }
    GEMMETHOD_(const UIEdges&, GetBorderWidths)() const final { return m_BorderWidths; }
    GEMMETHOD_(void, SetBorderWidths)(const UIEdges& widths) final { m_BorderWidths = widths; }
    GEMMETHOD_(const UIBorderColors&, GetBorderColors)() const final { return m_BorderColors; }
    GEMMETHOD_(void, SetBorderColors)(const UIBorderColors& colors) final { m_BorderColors = colors; }
    GEMMETHOD_(void, SetBorderColor)(const UIColor& color) final { m_BorderColors = { color, color, color, color }; }
    GEMMETHOD_(const UICornerRadii&, GetCornerRadii)() const final { return m_CornerRadii; }
    GEMMETHOD_(void, SetCornerRadii)(const UICornerRadii& radii) final { m_CornerRadii = radii; }
    GEMMETHOD_(float, GetOpacity)() const final { return m_Opacity; }
    GEMMETHOD_(void, SetOpacity)(float opacity) final;

    GEMMETHOD_(bool, IsVisible)() const final { return m_Visible; }
    GEMMETHOD_(void, SetVisible)(bool visible) final { m_Visible = visible; }
    GEMMETHOD_(bool, GetClipsContents)() const final { return m_ClipsContents; }
    GEMMETHOD_(void, SetClipsContents)(bool clipsContents) final { m_ClipsContents = clipsContents; }
    GEMMETHOD_(bool, IsHitTestable)() const final { return m_HitTestable; }
    GEMMETHOD_(void, SetHitTestable)(bool hitTestable) final { m_HitTestable = hitTestable; }
    GEMMETHOD_(int32_t, GetLayer)() const final { return m_Layer; }
    GEMMETHOD_(void, SetLayer)(int32_t layer) final { m_Layer = layer; }

    GEMMETHOD(BindElement)(_In_ XUIElement* pElement) final;
    GEMMETHOD(UnbindElement)(_In_ XUIElement* pElement) final;
    GEMMETHOD_(uint32_t, GetBoundElementCount)() final { return static_cast<uint32_t>(m_Elements.size()); }
    GEMMETHOD_(XUIElement*, GetBoundElement)(uint32_t index) final { return m_Elements[index].pElement.Get(); }

    // The XUIElementInternal of the element at index
    XUIElementInternal *GetBoundElementInternal(uint32_t index) { return m_Elements[index].pInternal; }

private:
    static CUINodeImpl* GetImpl(XUINode* pNode);
    // Takes the child that pEntry holds out of this node's children and deletes pEntry.
    void UnlinkChild(ChildNode* pEntry);

    // Makes pChild a child of this node, before pBefore, one of this node's child entries, or
    // last when pBefore is nullptr.  pChild moves from its parent in one step.
    Gem::Result LinkChild(CUINodeImpl* pChild, ChildNode* pBefore);
};

} // namespace Canvas

