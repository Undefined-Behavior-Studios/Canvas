//================================================================================================
// CUIGraph - UI graph: update, draw list, and render submission
//================================================================================================

#pragma once
#include "UIElement.h"
#include "UIDrawList.h"

namespace Canvas
{

class CUIGraph : public TObject<XUIGraph>
{
    Gem::TGemPtr<CUINodeImpl> m_pRootNode;
    Gem::TGemPtr<XGfxDevice> m_pDevice;

    // The thread Update is bound to: the creating thread, or the callback thread of the world
    // that holds the graph.
    std::thread::id m_CallbackThread = std::this_thread::get_id();

    CUIGlyphAtlas m_GlyphAtlas;

    float m_Scale = 1.0f;
    UIPixelRect m_Bounds;

    // The draw list of the last successful update, and the one an update builds
    CUIDrawList m_DrawList;
    CUIDrawList m_NextDrawList;

    // The nodes XUINode::Remove queued, in the order they were queued, which the start of the next
    // update announces and deletes
    std::vector<Gem::TGemPtr<CUINodeImpl>> m_DeletionQueue;

    // Whether the graph is announcing its queued nodes, when its Update is not called again
    bool m_Deleting = false;

    // For each depth of an update's walk, the children of the node being walked at that depth,
    // in draw order.  Kept between updates so a walk reuses their storage.
    std::vector<std::vector<CUINodeImpl*>> m_DrawOrderChildren;

public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XUIGraph)
        GEM_INTERFACE_ENTRY(XObject)
    END_GEM_INTERFACE_MAP()

    CUIGraph() = default;
    CUIGraph(XEngine* pEngine, XGfxDevice* pDevice) : TObject(pEngine), m_pDevice(pDevice) {}

    void Initialize();
    void Uninitialize();

    void SetCallbackThread(std::thread::id callbackThread)
    {
        m_CallbackThread = callbackThread;
        m_pRootNode->SetCallbackThread(callbackThread);
    }

    GEMMETHOD_(XGfxDevice*, GetDevice)() override { return m_pDevice.Get(); }
    GEMMETHOD_(XUINode*, GetRootNode)() override { return m_pRootNode.Get(); }
    GEMMETHOD_(UIPixelRect, GetBounds)() override { return m_Bounds; }
    GEMMETHOD(SetBounds)(const UIPixelRect &bounds) override;
    GEMMETHOD_(float, GetScale)() override { return m_Scale; }
    GEMMETHOD(SetScale)(float scale) override;
    GEMMETHOD(Update)() override;

    // Puts pNode, with its subtree, in the deletion queue.
    Gem::Result QueueNode(CUINodeImpl *pNode);

    // The deletion point, at the start of an update: raises RemovedEvent on each queued node
    // that is the top of what is deleted, in the order they were queued, then deletes the
    // queued nodes.  What the event's handlers queue is deleted the same way, once nothing more
    // is queued.  Called by Update, and by the Update of the world that holds the graph.
    Gem::Result DeleteQueuedNodes();

    // Builds the graph's draw list, which runs no app code, and adds the nodes' expired handlers
    // to release.  Called by Update, and by the Update of the world that holds the graph.
    Gem::Result UpdateNodes(CExpiredHandlerRelease &release);

    // Copies the draw list of the last update into copy, which is cleared first, with the writes
    // of the glyphs no earlier copy wrote to the atlas page, which then stop being
    // pending.  On failure the glyphs stay pending.
    Gem::Result CopyDrawList(CUIDrawListCopy &copy);
};

} // namespace Canvas
