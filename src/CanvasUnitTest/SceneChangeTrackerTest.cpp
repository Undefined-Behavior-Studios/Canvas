//================================================================================================
// SceneChangeTrackerTest -- a tracker reports each tracked node whose world-space extent may
// have changed, once per ClearChanges, and nothing else.
//================================================================================================

#include "pch.h"
#include "SceneChangeTracker.h"
#include "SceneGraph.h"
#include "World.h"

#include <algorithm>

using namespace Canvas;
using namespace Canvas::Math;

namespace CanvasUnitTest
{

namespace
{

// A node named name, the last child of parent.
Gem::TGemPtr<XSceneNode> MakeNamedChild(XSceneNode* parent, const char* name)
{
    Gem::TGemPtr<XSceneNode> pNode;
    EXPECT_TRUE(Succeeded(parent->EmplaceChildNode(name, &pNode)));
    return pNode;
}

Gem::TGemPtr<XSceneNode> MakeChild(XSceneNode* parent)
{
    return MakeNamedChild(parent, nullptr);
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
    XSceneNode* pScene = EmplaceSceneRoot(pWorld);

    auto pTracked = MakeChild(pScene);
    auto pUntracked = MakeChild(pScene);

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
    XSceneNode* pScene = EmplaceSceneRoot(pWorld);

    auto pGrandparent = MakeChild(pScene);
    auto pParent = MakeChild(pGrandparent);
    auto pChild = MakeChild(pParent);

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

// Changing an element's bounds reports its node to the tracker of its world's culler, which
// tracks every node with elements.
TEST(SceneChangeTrackerTest, ReportsElementChanges)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    Gem::TGemPtr<XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld)));
    XSceneNode* pScene = EmplaceSceneRoot(pWorld);

    auto pNode = MakeChild(pScene);
    Gem::TGemPtr<XLight> pLight;
    Gem::TGemPtr<XMeshInstance> pMesh;

    SceneChangeTracker& tracker = static_cast<CSceneGraph*>(pWorld->GetSceneGraph())->GetCuller().GetChangeTracker();
    pNode->GetGlobalMatrix();

    EXPECT_TRUE(Succeeded(pNode->EmplaceLight(LightDesc{ LightType::Spot }, nullptr, &pLight)));
    tracker.ClearChanges();

    pLight->SetRange(5.0f);
    EXPECT_EQ(size_t(1), ReportCount(tracker, pNode)) << "SetRange";
    tracker.ClearChanges();

    pLight->SetSpotAngles(0.2f, 0.4f);
    EXPECT_EQ(size_t(1), ReportCount(tracker, pNode)) << "SetSpotAngles";
    tracker.ClearChanges();

    pLight->SetIntensity(3.0f);
    EXPECT_EQ(size_t(0), ReportCount(tracker, pNode)) << "SetIntensity changes no extent";

    EXPECT_TRUE(Succeeded(pNode->EmplaceMeshInstance(nullptr, nullptr, &pMesh)));
    tracker.ClearChanges();
    pMesh->SetMeshData(nullptr);
    EXPECT_EQ(size_t(1), ReportCount(tracker, pNode)) << "SetMeshData";

}

// Track and Untrack nest: a node stays tracked until every Track is matched.
TEST(SceneChangeTrackerTest, TrackNests)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    Gem::TGemPtr<XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld)));
    XSceneNode* pScene = EmplaceSceneRoot(pWorld);

    auto pNode = MakeChild(pScene);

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
// and of elements bound and unbound anywhere in it.  Transform changes, moves, and reorders
// within the graph it does not hear of.  The test's listener takes the place of the world's
// culler, the listener of the world's graph, for the rest of the world's life.
TEST(SceneStructureListenerTest, ReportsStructureChanges)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    Gem::TGemPtr<XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld)));

    CSceneNode* pWorldRoot = static_cast<CSceneGraph*>(pWorld->GetSceneGraph())->GetWorldRoot();
    RecordingListener listener;
    pWorldRoot->SetStructureListener(&listener);

    Gem::TGemPtr<XWorldObject> pObject;
    EXPECT_TRUE(Succeeded(pWorld->GetSceneGraph()->EmplaceWorldObject(nullptr, "Object", &pObject)));
    EXPECT_EQ(listener.Take(), Calls{ "Added Object" });

    auto pBranch = MakeNamedChild(pObject->GetRootNode(), "Branch");
    auto pLeafA = MakeNamedChild(pBranch, "LeafA");
    auto pLeafB = MakeNamedChild(pBranch, "LeafB");
    EXPECT_EQ(listener.Take(), (Calls{ "Added Branch", "Added LeafA", "Added LeafB" }));

    Gem::TGemPtr<XLight> pLight;
    EXPECT_TRUE(Succeeded(pLeafA->EmplaceLight(LightDesc{ LightType::Point }, nullptr, &pLight)));
    EXPECT_EQ(listener.Take(), Calls{ "Bound to LeafA" });

    pLeafA->SetLocalTranslation(kOffset);
    EXPECT_TRUE(Succeeded(pLeafB->Move(pBranch, pLeafA)));
    EXPECT_TRUE(Succeeded(pLeafA->Move(pLeafB)));
    EXPECT_EQ(listener.Take(), Calls{}) << "A transform change, a reorder, and a move";

    Gem::TGemPtr<XMeshInstance> pMesh;
    EXPECT_TRUE(Succeeded(pLeafB->EmplaceMeshInstance(nullptr, nullptr, &pMesh)));
    EXPECT_EQ(listener.Take(), Calls{ "Bound to LeafB" });

    EXPECT_TRUE(Succeeded(pLeafB->RemoveSceneElement(pMesh)));
    EXPECT_EQ(listener.Take(), Calls{ "Unbinding from LeafB" });

    // A world object leaves the graph when the world deletes it, at its next update
    EXPECT_TRUE(Succeeded(pWorld->GetSceneGraph()->RemoveWorldObject(pObject)));
    EXPECT_EQ(listener.Take(), Calls{});
    pObject = nullptr;
    pBranch = pLeafA = pLeafB = nullptr;
    EXPECT_TRUE(Succeeded(pWorld->Update(0.0f)));
    EXPECT_EQ(listener.Take(), Calls{ "Removing Object" });

    pWorldRoot->SetStructureListener(nullptr);
}

} // namespace CanvasUnitTest
