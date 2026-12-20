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

// A node named name: the last child of parent, or, when parent is null, a node of world that is
// out of its scene graph, the root of a graph of its own.
Gem::TGemPtr<XSceneNode> MakeNamedChild(XWorld* world, XSceneNode* parent, const char* name)
{
    Gem::TGemPtr<XSceneNode> pNode;
    if (parent)
        EXPECT_TRUE(Succeeded(parent->EmplaceChildNode(name, &pNode)));
    else
        EXPECT_TRUE(Succeeded(MakeNodeOutOfGraph(world, name, &pNode)));
    return pNode;
}

Gem::TGemPtr<XSceneNode> MakeChild(XWorld* world, XSceneNode* parent)
{
    return MakeNamedChild(world, parent, nullptr);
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
    Gem::TGemPtr<XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld)));

    auto pTracked = MakeChild(pWorld, nullptr);
    auto pUntracked = MakeChild(pWorld, nullptr);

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
    Gem::TGemPtr<XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld)));

    auto pGrandparent = MakeChild(pWorld, nullptr);
    auto pParent = MakeChild(pWorld, pGrandparent);
    auto pChild = MakeChild(pWorld, pParent);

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
    Gem::TGemPtr<XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld)));

    auto pNode = MakeChild(pWorld, nullptr);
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
    Gem::TGemPtr<XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld)));

    auto pNode = MakeChild(pWorld, nullptr);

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

using Calls = std::vector<std::string>;

// A graph's listener hears of subtrees joining and leaving it, naming the subtree's top node,
// and of elements bound and unbound anywhere in it.  Moves and reorders within the graph, and
// changes to other graphs, it does not hear of.
TEST(SceneStructureListenerTest, ReportsStructureChanges)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    Gem::TGemPtr<XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld)));

    auto pRoot = MakeNamedChild(pWorld, nullptr, "Root");
    auto pBranch = MakeNamedChild(pWorld, pRoot, "Branch");
    auto pLeafA = MakeNamedChild(pWorld, pBranch, "LeafA");
    auto pLeafB = MakeNamedChild(pWorld, pBranch, "LeafB");

    // A separate graph, built up before it joins the listened-to one
    auto pSubtree = MakeNamedChild(pWorld, nullptr, "Subtree");
    auto pSubtreeChild = MakeNamedChild(pWorld, pSubtree, "SubtreeChild");

    RecordingListener listener;
    static_cast<CSceneNode*>(pRoot.Get())->SetStructureListener(&listener);

    Gem::TGemPtr<XLight> pLight;
    EXPECT_TRUE(Succeeded(pEngine->CreateLight(LightType::Point, &pLight)));
    EXPECT_TRUE(Succeeded(pSubtreeChild->BindElement(pLight)));
    pLeafA->SetLocalTranslation(kOffset);
    EXPECT_TRUE(Succeeded(pLeafB->Move(pLeafA->GetParent(), pLeafA)));
    EXPECT_EQ(listener.Take(), Calls{}) << "Another graph, a move, and a reorder";

    EXPECT_TRUE(Succeeded(pSubtree->Move(pLeafA)));
    EXPECT_EQ(listener.Take(), Calls{ "Added Subtree" });

    Gem::TGemPtr<XMeshInstance> pMesh;
    EXPECT_TRUE(Succeeded(pEngine->CreateMeshInstance(&pMesh)));
    EXPECT_TRUE(Succeeded(pSubtreeChild->BindElement(pMesh)));
    EXPECT_EQ(listener.Take(), Calls{ "Bound to SubtreeChild" });

    EXPECT_TRUE(Succeeded(pLeafB->BindElement(pMesh)));
    EXPECT_EQ(listener.Take(), (Calls{ "Unbinding from SubtreeChild", "Bound to LeafB" })) << "Rebinding";

    EXPECT_TRUE(Succeeded(pMesh->Detach()));
    EXPECT_EQ(listener.Take(), Calls{ "Unbinding from LeafB" });

    EXPECT_TRUE(Succeeded(pSubtreeChild->Move(pLeafB)));
    EXPECT_EQ(listener.Take(), Calls{}) << "Reparenting within the graph";

    EXPECT_TRUE(Succeeded(pLeafA->Move(nullptr)));
    EXPECT_EQ(listener.Take(), Calls{ "Removing LeafA" });

    EXPECT_TRUE(Succeeded(pLeafA->EmplaceChildNode("Orphan", nullptr)));
    EXPECT_EQ(listener.Take(), Calls{}) << "Under a node removed from the graph";

    // Moving a node from another graph into this one, and back out
    EXPECT_TRUE(Succeeded(pLeafA->Move(pBranch)));
    EXPECT_EQ(listener.Take(), Calls{ "Added LeafA" });
    auto pElsewhere = MakeNamedChild(pWorld, nullptr, "Elsewhere");
    EXPECT_TRUE(Succeeded(pLeafA->Move(pElsewhere)));
    EXPECT_EQ(listener.Take(), Calls{ "Removing LeafA" });

    static_cast<CSceneNode*>(pRoot.Get())->SetStructureListener(nullptr);
}

} // namespace CanvasUnitTest
