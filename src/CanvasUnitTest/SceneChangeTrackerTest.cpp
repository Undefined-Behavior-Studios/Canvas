//================================================================================================
// SceneChangeTrackerTest -- a tracker reports each tracked node whose world-space extent may
// have changed, once per ClearChanges, and nothing else.
//================================================================================================

#include "pch.h"
#include "SceneChangeTracker.h"
#include "SceneGraph.h"

#include <algorithm>

using namespace Canvas;
using namespace Canvas::Math;

namespace CanvasUnitTest
{

namespace
{

Gem::TGemPtr<XSceneNode> MakeChild(XEngine* engine, XSceneNode* parent)
{
    Gem::TGemPtr<XSceneNode> pNode;
    EXPECT_TRUE(Succeeded(engine->CreateSceneNode(&pNode)));
    if (parent)
        EXPECT_TRUE(Succeeded(parent->AddChild(pNode)));
    return pNode;
}

size_t ReportCount(const SceneChangeTracker& tracker, XSceneNode* node)
{
    const auto& changed = tracker.GetChangedNodes();
    return static_cast<size_t>(std::count_if(changed.begin(), changed.end(),
        [node](XSceneNode* p) { return p == node; }));
}

const FloatVector4 kOffset(1.0f, 2.0f, 3.0f, 1.0f);

} // anonymous namespace

// A tracked node is reported once however often it moves before ClearChanges, and an untracked
// node is never reported.
TEST(SceneChangeTrackerTest, ReportsTrackedNodesOnce)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    auto pTracked = MakeChild(pEngine, nullptr);
    auto pUntracked = MakeChild(pEngine, nullptr);

    SceneChangeTracker tracker;
    tracker.Track(pTracked);
    EXPECT_TRUE(tracker.GetChangedNodes().empty());

    pTracked->SetLocalTranslation(kOffset);
    pTracked->SetLocalScale(FloatVector4(2.0f, 2.0f, 2.0f, 0.0f));
    pUntracked->SetLocalTranslation(kOffset);
    EXPECT_EQ(size_t(1), ReportCount(tracker, pTracked));
    EXPECT_EQ(size_t(0), ReportCount(tracker, pUntracked));

    tracker.ClearChanges();
    EXPECT_TRUE(tracker.GetChangedNodes().empty());

    pTracked->SetLocalTranslation(kOffset);
    EXPECT_EQ(size_t(1), ReportCount(tracker, pTracked));

    tracker.Untrack(pTracked);
    EXPECT_TRUE(tracker.GetChangedNodes().empty());
}

// Moving an ancestor reports tracked descendants, including after a ClearChanges that followed
// an earlier ancestor move nobody read the descendants' matrices for.
TEST(SceneChangeTrackerTest, ReportsDescendantsOfMovedAncestors)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    auto pGrandparent = MakeChild(pEngine, nullptr);
    auto pParent = MakeChild(pEngine, pGrandparent);
    auto pChild = MakeChild(pEngine, pParent);

    SceneChangeTracker tracker;
    pChild->GetGlobalMatrix();
    tracker.Track(pChild);

    pParent->SetLocalTranslation(kOffset);
    EXPECT_EQ(size_t(1), ReportCount(tracker, pChild));
    tracker.ClearChanges();

    pGrandparent->SetLocalTranslation(kOffset);
    EXPECT_EQ(size_t(1), ReportCount(tracker, pChild));
    tracker.ClearChanges();

    pGrandparent->SetLocalTranslation(FloatVector4(0.0f, 0.0f, 0.0f, 1.0f));
    pParent->SetLocalTranslation(FloatVector4(0.0f, 0.0f, 0.0f, 1.0f));
    EXPECT_EQ(size_t(1), ReportCount(tracker, pChild));

    tracker.Untrack(pChild);
}

// Binding an element to a tracked node, and changing an element's bounds, report the node.
TEST(SceneChangeTrackerTest, ReportsElementChanges)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    auto pNode = MakeChild(pEngine, nullptr);
    Gem::TGemPtr<XLight> pLight;
    EXPECT_TRUE(Succeeded(pEngine->CreateLight(LightType::Spot, &pLight)));
    Gem::TGemPtr<XMeshInstance> pMesh;
    EXPECT_TRUE(Succeeded(pEngine->CreateMeshInstance(&pMesh)));

    SceneChangeTracker tracker;
    pNode->GetGlobalMatrix();
    tracker.Track(pNode);

    EXPECT_TRUE(Succeeded(pNode->BindElement(pLight)));
    EXPECT_EQ(size_t(1), ReportCount(tracker, pNode)) << "BindElement";
    tracker.ClearChanges();

    pLight->SetRange(5.0f);
    EXPECT_EQ(size_t(1), ReportCount(tracker, pNode)) << "SetRange";
    tracker.ClearChanges();

    pLight->SetSpotAngles(0.2f, 0.4f);
    EXPECT_EQ(size_t(1), ReportCount(tracker, pNode)) << "SetSpotAngles";
    tracker.ClearChanges();

    pLight->SetIntensity(3.0f);
    EXPECT_EQ(size_t(0), ReportCount(tracker, pNode)) << "SetIntensity changes no extent";

    EXPECT_TRUE(Succeeded(pNode->BindElement(pMesh)));
    tracker.ClearChanges();
    pMesh->SetMeshData(nullptr);
    EXPECT_EQ(size_t(1), ReportCount(tracker, pNode)) << "SetMeshData";

    tracker.Untrack(pNode);
}

// Track and Untrack nest: a node stays tracked until every Track is matched.
TEST(SceneChangeTrackerTest, TrackNests)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    auto pNode = MakeChild(pEngine, nullptr);

    SceneChangeTracker tracker;
    pNode->GetGlobalMatrix();
    tracker.Track(pNode);
    tracker.Track(pNode);

    tracker.Untrack(pNode);
    pNode->SetLocalTranslation(kOffset);
    EXPECT_EQ(size_t(1), ReportCount(tracker, pNode));

    tracker.Untrack(pNode);
    EXPECT_TRUE(tracker.GetChangedNodes().empty());
    pNode->SetLocalTranslation(FloatVector4(0.0f, 0.0f, 0.0f, 1.0f));
    EXPECT_TRUE(tracker.GetChangedNodes().empty());
}

// Records the structure changes a SceneStructureListener receives
class RecordingListener : public SceneStructureListener
{
public:
    std::vector<std::string> Calls;

    void OnSubtreeAdded(XSceneNode* pNode) noexcept override { Calls.push_back(std::string("Added ") + pNode->GetName()); }
    void OnSubtreeRemoving(XSceneNode* pNode) noexcept override { Calls.push_back(std::string("Removing ") + pNode->GetName()); }
    void OnElementBound(XSceneNode* pNode, XSceneElement*) noexcept override { Calls.push_back(std::string("Bound to ") + pNode->GetName()); }
    void OnElementUnbinding(XSceneNode* pNode, XSceneElement*) noexcept override { Calls.push_back(std::string("Unbinding from ") + pNode->GetName()); }

    std::vector<std::string> Take() { return std::exchange(Calls, {}); }
};

Gem::TGemPtr<XSceneNode> MakeNamedChild(XEngine* engine, XSceneNode* parent, const char* name)
{
    Gem::TGemPtr<XSceneNode> pNode;
    EXPECT_TRUE(Succeeded(engine->CreateSceneNode(&pNode, name)));
    if (parent)
        EXPECT_TRUE(Succeeded(parent->AddChild(pNode)));
    return pNode;
}

using Calls = std::vector<std::string>;

// A graph's listener hears of subtrees joining and leaving it, naming the subtree's top node,
// and of elements bound and unbound anywhere in it.  Moves and reorders within the graph, and
// changes to other graphs, it does not hear of.
TEST(SceneStructureListenerTest, ReportsStructureChanges)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    auto pRoot = MakeNamedChild(pEngine, nullptr, "Root");
    auto pBranch = MakeNamedChild(pEngine, pRoot, "Branch");
    auto pLeafA = MakeNamedChild(pEngine, pBranch, "LeafA");
    auto pLeafB = MakeNamedChild(pEngine, pBranch, "LeafB");

    // A separate graph, built up before it joins the listened-to one
    auto pSubtree = MakeNamedChild(pEngine, nullptr, "Subtree");
    auto pSubtreeChild = MakeNamedChild(pEngine, pSubtree, "SubtreeChild");

    RecordingListener listener;
    static_cast<CSceneNode*>(pRoot.Get())->SetStructureListener(&listener);

    Gem::TGemPtr<XLight> pLight;
    EXPECT_TRUE(Succeeded(pEngine->CreateLight(LightType::Point, &pLight)));
    EXPECT_TRUE(Succeeded(pSubtreeChild->BindElement(pLight)));
    pLeafA->SetLocalTranslation(kOffset);
    EXPECT_TRUE(Succeeded(pBranch->InsertChildBefore(pLeafB, pLeafA)));
    EXPECT_EQ(listener.Take(), Calls{}) << "Another graph, a move, and a reorder";

    EXPECT_TRUE(Succeeded(pLeafA->AddChild(pSubtree)));
    EXPECT_EQ(listener.Take(), Calls{ "Added Subtree" });

    Gem::TGemPtr<XMeshInstance> pMesh;
    EXPECT_TRUE(Succeeded(pEngine->CreateMeshInstance(&pMesh)));
    EXPECT_TRUE(Succeeded(pSubtreeChild->BindElement(pMesh)));
    EXPECT_EQ(listener.Take(), Calls{ "Bound to SubtreeChild" });

    EXPECT_TRUE(Succeeded(pLeafB->BindElement(pMesh)));
    EXPECT_EQ(listener.Take(), (Calls{ "Unbinding from SubtreeChild", "Bound to LeafB" })) << "Rebinding";

    EXPECT_TRUE(Succeeded(pMesh->Detach()));
    EXPECT_EQ(listener.Take(), Calls{ "Unbinding from LeafB" });

    EXPECT_TRUE(Succeeded(pLeafB->AddChild(pSubtreeChild)));
    EXPECT_EQ(listener.Take(), Calls{}) << "Reparenting within the graph";

    EXPECT_TRUE(Succeeded(pBranch->RemoveChild(pLeafA)));
    EXPECT_EQ(listener.Take(), Calls{ "Removing LeafA" });

    EXPECT_TRUE(Succeeded(pLeafA->AddChild(MakeNamedChild(pEngine, nullptr, "Orphan"))));
    EXPECT_EQ(listener.Take(), Calls{}) << "Under a node removed from the graph";

    // Moving a node from another graph into this one, and back out
    EXPECT_TRUE(Succeeded(pBranch->AddChild(pLeafA)));
    EXPECT_EQ(listener.Take(), Calls{ "Added LeafA" });
    auto pElsewhere = MakeNamedChild(pEngine, nullptr, "Elsewhere");
    EXPECT_TRUE(Succeeded(pElsewhere->AddChild(pLeafA)));
    EXPECT_EQ(listener.Take(), Calls{ "Removing LeafA" });

    static_cast<CSceneNode*>(pRoot.Get())->SetStructureListener(nullptr);
}

} // namespace CanvasUnitTest
