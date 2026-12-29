//================================================================================================
// SceneChangeTrackerTest -- a tracker reports each tracked node whose world-space extent may
// have changed, once per ClearChanges, and nothing else.  Transform changes are reported when
// the scene graph composes its transforms.
//================================================================================================

#include "pch.h"
#include "SceneChangeTracker.h"
#include "SceneGraph.h"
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

CWorldObject* ObjectOf(const NodeReference& node)
{
    return static_cast<CWorldObject*>(node.pObject);
}

void Track(SceneChangeTracker& tracker, const NodeReference& node)
{
    tracker.Track(ObjectOf(node), node.Index);
}

void Untrack(SceneChangeTracker& tracker, const NodeReference& node)
{
    tracker.Untrack(ObjectOf(node), node.Index);
}

// Composes the transforms of the world's scene graph, which reports the changed matrices.
void Compose(XWorld* pWorld)
{
    static_cast<CSceneGraph*>(pWorld->GetSceneGraph())->ComposeTransforms();
}

size_t ReportCount(const SceneChangeTracker& tracker, const NodeReference& node)
{
    const auto& changed = tracker.GetChangedNodes();
    const SceneNodeKey key{ ObjectOf(node), node.Index };
    return static_cast<size_t>(std::count(changed.begin(), changed.end(), key));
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
    Track(tracker, tracked);
    EXPECT_TRUE(tracker.GetChangedNodes().empty());

    SetNodeTranslation(tracked.pObject, tracked.Index, kOffset);
    SetNodeScale(tracked.pObject, tracked.Index, FloatVector4(2.0f, 2.0f, 2.0f, 0.0f));
    SetNodeTranslation(untracked.pObject, untracked.Index, kOffset);
    EXPECT_TRUE(tracker.GetChangedNodes().empty()) << "Reported when composed";
    Compose(pWorld);
    EXPECT_EQ(size_t(1), ReportCount(tracker, tracked));
    EXPECT_EQ(size_t(0), ReportCount(tracker, untracked));

    tracker.ClearChanges();
    EXPECT_TRUE(tracker.GetChangedNodes().empty());

    SetNodeTranslation(tracked.pObject, tracked.Index, kOffset);
    Compose(pWorld);
    EXPECT_EQ(size_t(1), ReportCount(tracker, tracked));

    Untrack(tracker, tracked);
    EXPECT_TRUE(tracker.GetChangedNodes().empty());
}

// Moving an ancestor reports tracked descendants once, and so does moving the node a world
// object is attached to.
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

    Gem::TGemPtr<XWorldObject> pPassenger;
    EXPECT_TRUE(Succeeded(pWorld->GetSceneGraph()->EmplaceWorldObject(nullptr, "Passenger", &pPassenger)));
    EXPECT_TRUE(Succeeded(pPassenger->Attach(parent.pObject, parent.Index, false)));
    const NodeReference passenger{ pPassenger, 0 };

    SceneChangeTracker tracker;
    Compose(pWorld);
    Track(tracker, child);
    Track(tracker, passenger);

    SetNodeTranslation(parent.pObject, parent.Index, kOffset);
    Compose(pWorld);
    EXPECT_EQ(size_t(1), ReportCount(tracker, child));
    EXPECT_EQ(size_t(1), ReportCount(tracker, passenger)) << "Attached to the moved node";
    tracker.ClearChanges();

    SetNodeTranslation(grandparent.pObject, grandparent.Index, kOffset);
    SetNodeTranslation(parent.pObject, parent.Index, FloatVector4(0.0f, 0.0f, 0.0f, 1.0f));
    Compose(pWorld);
    EXPECT_EQ(size_t(1), ReportCount(tracker, child));
    EXPECT_EQ(size_t(1), ReportCount(tracker, passenger));
    tracker.ClearChanges();

    SetNodeTranslation(child.pObject, child.Index, kOffset);
    Compose(pWorld);
    EXPECT_EQ(size_t(1), ReportCount(tracker, child));
    EXPECT_EQ(size_t(0), ReportCount(tracker, passenger)) << "On a node the move does not reach";

    Untrack(tracker, child);
    Untrack(tracker, passenger);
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
    Track(tracker, node);
    Track(tracker, node);

    Untrack(tracker, node);
    SetNodeTranslation(node.pObject, node.Index, kOffset);
    Compose(pWorld);
    EXPECT_EQ(size_t(1), ReportCount(tracker, node));

    Untrack(tracker, node);
    EXPECT_TRUE(tracker.GetChangedNodes().empty());
    SetNodeTranslation(node.pObject, node.Index, FloatVector4(0.0f, 0.0f, 0.0f, 1.0f));
    Compose(pWorld);
    EXPECT_TRUE(tracker.GetChangedNodes().empty());
}

// Records the structure changes a SceneStructureListener receives
class RecordingListener : public SceneStructureListener
{
public:
    std::vector<std::string> Calls;

    void OnObjectAdded(CWorldObject* pObject) noexcept override { Calls.push_back(std::string("Added ") + pObject->GetName()); }
    void OnObjectRemoving(CWorldObject* pObject) noexcept override { Calls.push_back(std::string("Removing ") + pObject->GetName()); }
    void OnElementAdded(CWorldObject* pObject, uint32_t node, XSceneElement*) noexcept override { Calls.push_back(std::string("Added to ") + static_cast<XWorldObject*>(pObject)->GetNodeName(node)); }
    void OnElementRemoving(CWorldObject* pObject, uint32_t node, XSceneElement*) noexcept override { Calls.push_back(std::string("Removing from ") + static_cast<XWorldObject*>(pObject)->GetNodeName(node)); }

    std::vector<std::string> Take() { return std::exchange(Calls, {}); }
};

using Calls = std::vector<std::string>;

// A scene graph's listener hears of world objects joining and leaving it, and of elements put on
// and taken off their nodes.  Nodes appended, transform changes, and moves it does not hear of.
// The test's listener takes the place of the world's culler, the listener of the world's scene
// graph, for the rest of the world's life.
TEST(SceneStructureListenerTest, ReportsStructureChanges)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    Gem::TGemPtr<XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld)));

    CSceneGraph* pSceneGraph = static_cast<CSceneGraph*>(pWorld->GetSceneGraph());
    RecordingListener listener;
    pSceneGraph->SetStructureListener(&listener);

    Gem::TGemPtr<XWorldObject> pObject;
    EXPECT_TRUE(Succeeded(pWorld->GetSceneGraph()->EmplaceWorldObject(nullptr, "Object", &pObject)));
    EXPECT_EQ(listener.Take(), Calls{ "Added Object" });

    auto branch = MakeNamedChild(NodeReference{ pObject, 0 }, "Branch");
    auto leafA = MakeNamedChild(branch, "LeafA");
    auto leafB = MakeNamedChild(branch, "LeafB");
    EXPECT_EQ(listener.Take(), Calls{}) << "Nodes appended";

    Gem::TGemPtr<XLight> pLight;
    EXPECT_TRUE(Succeeded(leafA.pObject->EmplaceLight(LightDesc{ LightType::Point }, leafA.Index, nullptr, &pLight)));
    EXPECT_EQ(listener.Take(), Calls{ "Added to LeafA" });

    SetNodeTranslation(leafA.pObject, leafA.Index, kOffset);
    EXPECT_EQ(listener.Take(), Calls{}) << "A transform change";

    Gem::TGemPtr<XWorldObject> pOther;
    EXPECT_TRUE(Succeeded(pWorld->GetSceneGraph()->EmplaceWorldObject(nullptr, "Other", &pOther)));
    EXPECT_EQ(listener.Take(), Calls{ "Added Other" });
    EXPECT_TRUE(Succeeded(pOther->Attach(pObject, leafB.Index, false)));
    EXPECT_EQ(listener.Take(), Calls{}) << "A move";

    Gem::TGemPtr<XMeshInstance> pMesh;
    EXPECT_TRUE(Succeeded(leafB.pObject->EmplaceMeshInstance(nullptr, leafB.Index, nullptr, &pMesh)));
    EXPECT_EQ(listener.Take(), Calls{ "Added to LeafB" });

    EXPECT_TRUE(Succeeded(leafB.pObject->RemoveSceneElement(pMesh)));
    EXPECT_EQ(listener.Take(), Calls{ "Removing from LeafB" });

    // A world object leaves the graph when the world deletes it, at its next update
    EXPECT_TRUE(Succeeded(pWorld->GetSceneGraph()->RemoveWorldObject(pOther)));
    EXPECT_TRUE(Succeeded(pWorld->GetSceneGraph()->RemoveWorldObject(pObject)));
    EXPECT_EQ(listener.Take(), Calls{});
    pObject = nullptr;
    pOther = nullptr;
    EXPECT_TRUE(Succeeded(pWorld->Update(0.0f)));
    EXPECT_EQ(listener.Take(), (Calls{ "Removing Other", "Removing Object" }));

    pSceneGraph->SetStructureListener(nullptr);
}

} // namespace CanvasUnitTest
