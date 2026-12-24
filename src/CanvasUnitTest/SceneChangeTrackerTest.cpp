//================================================================================================
// SceneChangeTrackerTest -- a tracker reports each tracked node whose world-space extent may
// have changed, once per ClearChanges, and nothing else.
//================================================================================================

#include "pch.h"
#include "SceneChangeTracker.h"
#include "SceneGraph.h"
#include "World.h"
#include "WorldObject.h"

#include <algorithm>

using namespace Canvas;
using namespace Canvas::Math;

namespace CanvasUnitTest
{

namespace
{

// A node named name, appended under parent, a node of the same world object.
NodeReference MakeNamedChild(const NodeReference& parent, const char* name)
{
    return NodeReference{ parent.pObject, AppendTestNode(parent.pObject, parent.Index, name) };
}

NodeReference MakeChild(const NodeReference& parent)
{
    return MakeNamedChild(parent, nullptr);
}

// The scene node that holds node, which a tracker tracks.
XSceneNode* SceneNode(const NodeReference& node)
{
    return static_cast<CWorldObject*>(node.pObject)->GetNodeImpl(node.Index, "SceneNode");
}

size_t ReportCount(const SceneChangeTracker& tracker, const NodeReference& node)
{
    const auto& changed = tracker.GetChangedNodes();
    XSceneNode* pNode = SceneNode(node);
    return static_cast<size_t>(std::count_if(changed.begin(), changed.end(),
        [pNode](XSceneNode* p) { return p == pNode; }));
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
    const NodeReference scene{ EmplaceScene(pWorld), 0 };

    auto tracked = MakeChild(scene);
    auto untracked = MakeChild(scene);

    SceneChangeTracker tracker;
    tracker.Track(SceneNode(tracked));
    EXPECT_TRUE(tracker.GetChangedNodes().empty());

    SetNodeTranslation(tracked.pObject, tracked.Index, kOffset);
    SetNodeScale(tracked.pObject, tracked.Index, FloatVector4(2.0f, 2.0f, 2.0f, 0.0f));
    SetNodeTranslation(untracked.pObject, untracked.Index, kOffset);
    EXPECT_EQ(size_t(1), ReportCount(tracker, tracked));
    EXPECT_EQ(size_t(0), ReportCount(tracker, untracked));

    tracker.ClearChanges();
    EXPECT_TRUE(tracker.GetChangedNodes().empty());

    SetNodeTranslation(tracked.pObject, tracked.Index, kOffset);
    EXPECT_EQ(size_t(1), ReportCount(tracker, tracked));

    tracker.Untrack(SceneNode(tracked));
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
    const NodeReference scene{ EmplaceScene(pWorld), 0 };

    auto grandparent = MakeChild(scene);
    auto parent = MakeChild(grandparent);
    auto child = MakeChild(parent);

    SceneChangeTracker tracker;
    child.pObject->GetNodeGlobalMatrix(child.Index);
    tracker.Track(SceneNode(child));

    SetNodeTranslation(parent.pObject, parent.Index, kOffset);
    EXPECT_EQ(size_t(1), ReportCount(tracker, child));
    tracker.ClearChanges();

    SetNodeTranslation(grandparent.pObject, grandparent.Index, kOffset);
    EXPECT_EQ(size_t(1), ReportCount(tracker, child));
    tracker.ClearChanges();

    SetNodeTranslation(grandparent.pObject, grandparent.Index, FloatVector4(0.0f, 0.0f, 0.0f, 1.0f));
    SetNodeTranslation(parent.pObject, parent.Index, FloatVector4(0.0f, 0.0f, 0.0f, 1.0f));
    EXPECT_EQ(size_t(1), ReportCount(tracker, child));

    tracker.Untrack(SceneNode(child));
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
    const NodeReference scene{ EmplaceScene(pWorld), 0 };

    auto node = MakeChild(scene);
    Gem::TGemPtr<XLight> pLight;
    Gem::TGemPtr<XMeshInstance> pMesh;

    SceneChangeTracker& tracker = static_cast<CSceneGraph*>(pWorld->GetSceneGraph())->GetCuller().GetChangeTracker();
    node.pObject->GetNodeGlobalMatrix(node.Index);

    EXPECT_TRUE(Succeeded(node.pObject->EmplaceLight(LightDesc{ LightType::Spot }, node.Index, nullptr, &pLight)));
    tracker.ClearChanges();

    pLight->SetRange(5.0f);
    EXPECT_EQ(size_t(1), ReportCount(tracker, node)) << "SetRange";
    tracker.ClearChanges();

    pLight->SetSpotAngles(0.2f, 0.4f);
    EXPECT_EQ(size_t(1), ReportCount(tracker, node)) << "SetSpotAngles";
    tracker.ClearChanges();

    pLight->SetIntensity(3.0f);
    EXPECT_EQ(size_t(0), ReportCount(tracker, node)) << "SetIntensity changes no extent";

    EXPECT_TRUE(Succeeded(node.pObject->EmplaceMeshInstance(nullptr, node.Index, nullptr, &pMesh)));
    tracker.ClearChanges();
    pMesh->SetMeshData(nullptr);
    EXPECT_EQ(size_t(1), ReportCount(tracker, node)) << "SetMeshData";

}

// Track and Untrack nest: a node stays tracked until every Track is matched.
TEST(SceneChangeTrackerTest, TrackNests)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    Gem::TGemPtr<XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld)));
    const NodeReference scene{ EmplaceScene(pWorld), 0 };

    auto node = MakeChild(scene);

    SceneChangeTracker tracker;
    node.pObject->GetNodeGlobalMatrix(node.Index);
    tracker.Track(SceneNode(node));
    tracker.Track(SceneNode(node));

    tracker.Untrack(SceneNode(node));
    SetNodeTranslation(node.pObject, node.Index, kOffset);
    EXPECT_EQ(size_t(1), ReportCount(tracker, node));

    tracker.Untrack(SceneNode(node));
    EXPECT_TRUE(tracker.GetChangedNodes().empty());
    SetNodeTranslation(node.pObject, node.Index, FloatVector4(0.0f, 0.0f, 0.0f, 1.0f));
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

    auto branch = MakeNamedChild(NodeReference{ pObject, 0 }, "Branch");
    auto leafA = MakeNamedChild(branch, "LeafA");
    auto leafB = MakeNamedChild(branch, "LeafB");
    EXPECT_EQ(listener.Take(), (Calls{ "Added Branch", "Added LeafA", "Added LeafB" }));

    Gem::TGemPtr<XLight> pLight;
    EXPECT_TRUE(Succeeded(leafA.pObject->EmplaceLight(LightDesc{ LightType::Point }, leafA.Index, nullptr, &pLight)));
    EXPECT_EQ(listener.Take(), Calls{ "Bound to LeafA" });

    SetNodeTranslation(leafA.pObject, leafA.Index, kOffset);
    EXPECT_EQ(listener.Take(), Calls{}) << "A transform change";

    Gem::TGemPtr<XMeshInstance> pMesh;
    EXPECT_TRUE(Succeeded(leafB.pObject->EmplaceMeshInstance(nullptr, leafB.Index, nullptr, &pMesh)));
    EXPECT_EQ(listener.Take(), Calls{ "Bound to LeafB" });

    EXPECT_TRUE(Succeeded(leafB.pObject->RemoveSceneElement(pMesh)));
    EXPECT_EQ(listener.Take(), Calls{ "Unbinding from LeafB" });

    // A world object leaves the graph when the world deletes it, at its next update
    EXPECT_TRUE(Succeeded(pWorld->GetSceneGraph()->RemoveWorldObject(pObject)));
    EXPECT_EQ(listener.Take(), Calls{});
    pObject = nullptr;
    EXPECT_TRUE(Succeeded(pWorld->Update(0.0f)));
    EXPECT_EQ(listener.Take(), Calls{ "Removing Object" });

    pWorldRoot->SetStructureListener(nullptr);
}

} // namespace CanvasUnitTest
