//================================================================================================
// CanvasInterfacesTest
//================================================================================================

#include "pch.h"
#include "FrameRecorder.h"
#include <fstream>
using namespace Canvas;

// D3D12 Agility SDK exports, for every test in CanvasUnitTest: the D3D12 runtime loads
// D3D12Core.dll from D3D12SDKPath when its SDK version matches D3D12SDKVersion.
extern "C" { __declspec(dllexport) extern const UINT D3D12SDKVersion = CANVAS_D3D12_SDK_VERSION; }
extern "C" { __declspec(dllexport) extern const char* D3D12SDKPath = ".\\D3D12\\"; }

namespace CanvasUnitTest
{
namespace {

// Helpers for equality checks

static bool AlmostZero(float n)
{
    return std::abs(n) < FLT_EPSILON;
}

static bool AlmostEqual(const Canvas::Math::FloatVector4 &a, const Canvas::Math::FloatVector4 &b)
{
    auto d = b - a;
    float lensq = Canvas::Math::DotProduct(d, d);
    return AlmostZero(lensq);
}

static bool AlmostEqual(const Canvas::Math::FloatQuaternion &a, const Canvas::Math::FloatQuaternion &b)
{
    auto d = b - a;
    float lensq = Canvas::Math::DotProduct(d, d);
    return AlmostZero(lensq);
}

static bool AlmostEqual(const Canvas::Math::FloatMatrix4x4 &m0, const Canvas::Math::FloatMatrix4x4 &m1)
{
    for (unsigned int row = 0; row < Canvas::Math::FloatMatrix4x4::Rows; ++row)
    {
        auto d = m1[row] - m0[row];
        float lensq = Canvas::Math::DotProduct(d, d);
        if (!AlmostZero(lensq)) return false;
    }
    return true;
}

// Emplaces an instance of pModel in pWorld and attaches it to node of pParent, or leaves it at
// the top level when pParent is nullptr.
Gem::Result InstantiateModel(Canvas::XWorld *pWorld, Canvas::XModel *pModel, Canvas::XWorldObject *pParent,
                                uint32_t node, Canvas::XWorldObject **ppObject)
{
    if (!ppObject)
        return Gem::Result::BadPointer;
    Gem::TGemPtr<Canvas::XWorldObject> pObject;
    Gem::Result result = pWorld->GetSceneGraph()->EmplaceWorldObject(pModel, nullptr, &pObject);
    if (Gem::Succeeded(result) && pParent)
        result = pObject->Attach(pParent, node, false);
    if (Gem::Succeeded(result))
        *ppObject = pObject.Detach();
    return result;
}

// Emplaces a world object with no model in pWorld, named name, and attaches it to node of
// pParent, or leaves it at the top level when pParent is nullptr.
void EmplaceObject(Canvas::XWorld *pWorld, const char *name, Canvas::XWorldObject *pParent, uint32_t node,
                   Gem::TGemPtr<Canvas::XWorldObject> &pObject)
{
    EXPECT_TRUE(Succeeded(pWorld->GetSceneGraph()->EmplaceWorldObject(nullptr, name, &pObject)));
    if (pObject && pParent)
        EXPECT_TRUE(Succeeded(pObject->Attach(pParent, node, false)));
}

// The world-space translation of node, row 3 of its global matrix.
Canvas::Math::FloatVector4 GetNodeGlobalTranslation(Canvas::XWorldObject *pObject, uint32_t node)
{
    return pObject->GetNodeGlobalMatrix(node)[3];
}

// Whether the rotation of matrix, its first three rows with scale removed, is rotation.
bool HasRotation(const Canvas::Math::FloatMatrix4x4 &matrix, const Canvas::Math::FloatQuaternion &rotation)
{
    Canvas::Math::FloatMatrix4x4 rows = matrix;
    for (unsigned row = 0; row < 3; ++row)
        rows[row] = rows[row].Normalize();
    rows[3] = Canvas::Math::FloatVector4(0.0f, 0.0f, 0.0f, 1.0f);
    return AlmostEqual(rows, Canvas::Math::QuaternionToRotationMatrix(rotation));
}

// Renders pGraph alone into a view of the whole of pTarget with f's renderer.  The frame's
// draw list is LastDrawList(f).
Gem::Result RenderUIGraphFrame(RendererFixture &f, Canvas::XUIGraph *pGraph, Canvas::XGfxTexture *pTarget)
{
    Canvas::XRenderer *r = f.pRenderer;
    Gem::Result result = r->BeginFrame();
    if (Succeeded(result))
        result = r->BeginView({ pTarget, {} });
    if (Succeeded(result))
        result = r->RenderUIGraph(pGraph);
    if (Succeeded(result))
        result = r->EndView();
    if (Succeeded(result))
        result = r->EndFrame();
    return result;
}

const RecordedDrawList &LastDrawList(RendererFixture &f)
{
    return f.Recorder().Frames.back().DrawLists.at(0);
}

// A handler of a world's scene graph's removal events that records each event as "parent removed <name>" or
// "object removed <name>", and runs onEvent after recording it.
struct WorldEventRecorder
{
    std::vector<std::string> events;
    std::function<void()> onEvent;
    Gem::TGemPtr<Canvas::XEventHandler> pParentRemoved, pObjectRemoved;

    void Record(const char *what, Canvas::XObject *pArg)
    {
        Gem::TGemPtr<Canvas::XWorldObject> pObject;
        EXPECT_TRUE(Succeeded(pArg->QueryInterface(&pObject)));
        events.push_back(std::string(what) + (pObject ? pObject->GetName() : ""));
        if (onEvent)
            onEvent();
    }

    Gem::Result Listen(Canvas::XWorld *pWorld)
    {
        Gem::Result result = Canvas::AddHandler<Canvas::ParentRemovedEvent>(pWorld->GetSceneGraph(),
            [this](const Canvas::Event &, Canvas::EventState &, const Canvas::ParentRemovedEvent &args)
            {
                Record("parent removed ", args.Object);
            }, &pParentRemoved);
        if (Gem::Succeeded(result))
            result = Canvas::AddHandler<Canvas::ObjectRemovedEvent>(pWorld->GetSceneGraph(),
                [this](const Canvas::Event &, Canvas::EventState &, const Canvas::ObjectRemovedEvent &args)
                {
                    Record("object removed ", args.Object);
                }, &pObjectRemoved);
        return result;
    }
};

} // anonymous namespace

TEST(CanvasInterfacesTest, SimpleInterfaces)
{
    // Create XEngine object
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    // Create XWorld object
    Gem::TGemPtr<Canvas::XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld)));

    // Create an empty XWorldObject
    Gem::TGemPtr<Canvas::XWorldObject> pObject;
    const char szName[] = "NullObject";
    EXPECT_TRUE(Succeeded(pWorld->GetSceneGraph()->EmplaceWorldObject(nullptr, nullptr, &pObject)));
    pObject->SetName(szName);

    // Verify QI for XGeneric
    Gem::TGemPtr<XGeneric> pGeneric;
    EXPECT_TRUE(Succeeded(pObject->QueryInterface(&pGeneric)));

    // Validate the name
    EXPECT_TRUE(0 == strncmp(pObject->GetName(), szName, _countof(szName)));

    // A null name removes the name
    pObject->SetName(nullptr);
    EXPECT_EQ(nullptr, pObject->GetName());
}

TEST(CanvasInterfacesTest, PluginCreationErrors)
{
    // A library that does not load, and a missing pointer
    Canvas::XPlugin *pNoPlugin = reinterpret_cast<Canvas::XPlugin *>(uintptr_t(1));
    EXPECT_EQ(Gem::Result::PluginLoadFailed, Canvas::LoadPluginLibrary("NoSuchPlugin.dll", &pNoPlugin));
    EXPECT_EQ(nullptr, pNoPlugin);
    EXPECT_EQ(Gem::Result::BadPointer, Canvas::LoadPluginLibrary("CanvasGfx12.dll", nullptr));

    Gem::TGemPtr<XEngine> pEngine;
    ASSERT_TRUE(Succeeded(Canvas::CreateEngine(Canvas::EngineDesc{}, &pEngine)));
    Gem::TGemPtr<Canvas::XGfxBackend> pBackend;
    GetTestGfxBackend(pBackend);
    ASSERT_NE(nullptr, pBackend.Get());

    EXPECT_EQ(Gem::Result::BadPointer, pBackend->CreateDevice(
        pEngine, Canvas::GfxDeviceDesc{}, "Device", nullptr));

    // A validation level that is not a GfxValidation value
    Canvas::GfxDeviceDesc desc;
    desc.Validation = static_cast<Canvas::GfxValidation>(99);
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    EXPECT_EQ(Gem::Result::InvalidArg, pBackend->CreateDevice(pEngine, desc, "Device", &pDevice));
    EXPECT_EQ(nullptr, pDevice.Get());
}

TEST(CanvasInterfacesTest, WorldUIGraphs)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    Gem::TGemPtr<Canvas::XWorld> pWorld;
    ASSERT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "UIWorld")));

    // The world makes its UI graphs on its own device, and retains them; the output pointer is
    // optional
    ASSERT_TRUE(Succeeded(pWorld->EmplaceUIGraph(nullptr)));
    Gem::TGemPtr<Canvas::XUIGraph> pHud;
    Gem::TGemPtr<Canvas::XUIGraph> pMenu;
    ASSERT_TRUE(Succeeded(pWorld->EmplaceUIGraph(&pHud)));
    ASSERT_TRUE(Succeeded(pWorld->EmplaceUIGraph(&pMenu)));
    ASSERT_NE(nullptr, pHud.Get());
    ASSERT_NE(nullptr, pMenu.Get());
    EXPECT_NE(pHud.Get(), pMenu.Get());
    EXPECT_EQ(pDevice.Get(), pHud->GetDevice());

    Gem::TGemPtr<Canvas::XUINode> pNode;
    ASSERT_TRUE(Succeeded(pHud->GetRootNode()->EmplaceChildNode(nullptr, &pNode)));
    EXPECT_TRUE(Succeeded(pWorld->Update(0.0f)));

    // A node never moves into its own subtree, or into another UI graph
    Gem::TGemPtr<Canvas::XUINode> pChild;
    ASSERT_TRUE(Succeeded(pHud->GetRootNode()->EmplaceChildNode(nullptr, &pChild)));
    ASSERT_TRUE(Succeeded(pChild->Move(pNode)));
    EXPECT_EQ(Gem::Result::InvalidArg, pNode->Move(pNode));
    EXPECT_EQ(Gem::Result::InvalidArg, pNode->Move(pChild));
    EXPECT_EQ(Gem::Result::InvalidArg, pChild->Move(pMenu->GetRootNode()));
    EXPECT_EQ(pNode.Get(), pChild->GetParent());

    // A UI graph created on its own is not one of the world's
    Gem::TGemPtr<Canvas::XUIGraph> pConsole;
    ASSERT_TRUE(Succeeded(CreateTestUIGraph(pEngine, &pConsole)));
    EXPECT_EQ(Gem::Result::NotFound, pWorld->RemoveUIGraph(pConsole));
    EXPECT_EQ(Gem::Result::NotFound, pWorld->RemoveUIGraph(nullptr));

    EXPECT_TRUE(Succeeded(pWorld->RemoveUIGraph(pMenu)));
    EXPECT_EQ(Gem::Result::NotFound, pWorld->RemoveUIGraph(pMenu));
    EXPECT_TRUE(Succeeded(pWorld->RemoveUIGraph(pHud)));
    EXPECT_TRUE(Succeeded(pWorld->Update(0.0f)));
}

TEST(CanvasInterfacesTest, CallbackThreads)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    // A world's callback thread is the thread that creates it
    Gem::TGemPtr<Canvas::XWorld> pWorld;
    ASSERT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "MainWorld")));

    // A world's UI graph has the world's callback thread, whichever thread creates it, and a
    // UI graph created on its own has the thread that creates it
    Gem::TGemPtr<Canvas::XUIGraph> pHud;
    Gem::TGemPtr<Canvas::XUIGraph> pConsole;
    Gem::TGemPtr<Canvas::XWorld> pWorkerWorld;
    std::thread([&]
    {
        ASSERT_TRUE(Succeeded(pWorld->EmplaceUIGraph(&pHud)));
        ASSERT_TRUE(Succeeded(CreateTestUIGraph(pEngine, &pConsole)));
        ASSERT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorkerWorld, "WorkerWorld")));

        EXPECT_EQ(Gem::Result::WrongThread, pWorld->Update(0.0f));
        EXPECT_EQ(Gem::Result::WrongThread, pHud->Update());
        EXPECT_TRUE(Succeeded(pConsole->Update()));
        EXPECT_TRUE(Succeeded(pWorkerWorld->Update(0.0f)));
    }).join();
    ASSERT_NE(nullptr, pHud.Get());
    ASSERT_NE(nullptr, pConsole.Get());
    ASSERT_NE(nullptr, pWorkerWorld.Get());

    EXPECT_TRUE(Succeeded(pWorld->Update(0.0f)));
    EXPECT_TRUE(Succeeded(pHud->Update()));
    EXPECT_EQ(Gem::Result::WrongThread, pConsole->Update());
    EXPECT_EQ(Gem::Result::WrongThread, pWorkerWorld->Update(0.0f));
}

TEST(CanvasInterfacesTest, WrongThreadUpdateChangesNothing)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    Gem::TGemPtr<Canvas::XWorld> pWorld;
    ASSERT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "ElevatorWorld")));

    // Removing the elevator makes the car attached to it due for removal at the next Update
    Gem::TGemPtr<Canvas::XWorldObject> pElevator;
    Gem::TGemPtr<Canvas::XWorldObject> pCar;
    EmplaceObject(pWorld, "Elevator", nullptr, 0, pElevator);
    EmplaceObject(pWorld, "Car", pElevator, 0, pCar);
    ASSERT_TRUE(Succeeded(pWorld->GetSceneGraph()->RemoveWorldObject(pElevator)));
    ASSERT_EQ(pWorld->GetSceneGraph(), pCar->GetSceneGraph());

    Gem::Result result = Gem::Result::Success;
    std::thread([&] { result = pWorld->Update(0.0f); }).join();
    EXPECT_EQ(Gem::Result::WrongThread, result);
    EXPECT_EQ(pWorld->GetSceneGraph(), pCar->GetSceneGraph());

    EXPECT_TRUE(Succeeded(pWorld->Update(0.0f)));
    EXPECT_EQ(nullptr, pCar->GetSceneGraph());
}

TEST(CanvasInterfacesTest, ConcurrentLoadPluginLibrary)
{
    constexpr int ThreadCount = 8;
    Gem::TGemPtr<Canvas::XPlugin> plugins[ThreadCount];
    Gem::Result results[ThreadCount] = {};
    std::vector<std::thread> threads;
    for (int i = 0; i < ThreadCount; ++i)
        threads.emplace_back([&, i] { results[i] = Canvas::LoadPluginLibrary("CanvasGfx12.dll", &plugins[i]); });
    for (std::thread &thread : threads)
        thread.join();

    for (int i = 0; i < ThreadCount; ++i)
    {
        EXPECT_TRUE(Succeeded(results[i]));
        EXPECT_NE(nullptr, plugins[i].Get());
    }
}

TEST(CanvasInterfacesTest, WorldObjectNodes)
{
    using namespace Canvas::Math;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    Gem::TGemPtr<Canvas::XWorld> pWorld;
    ASSERT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "ObjectWorld")));
    Canvas::XSceneGraph *pScene = pWorld->GetSceneGraph();

    // A world object starts with its root node alone, node 0, named after it
    Gem::TGemPtr<Canvas::XWorldObject> pWindmill, pArrow;
    ASSERT_TRUE(Succeeded(pScene->EmplaceWorldObject(nullptr, "Windmill", &pWindmill)));
    EXPECT_EQ(1u, pWindmill->GetNodeCount());
    EXPECT_STREQ("Windmill", pWindmill->GetNodeName(0));
    EXPECT_EQ(InvalidIndex, pWindmill->GetNodeParent(0));
    EXPECT_EQ(pWorld->GetSceneGraph(), pWindmill->GetSceneGraph());

    // Appended nodes take the next index, after their parents
    Transform up;
    up.Translation = FloatVector4(0.0f, 0.0f, 2.0f, 1.0f);
    uint32_t shaft = InvalidIndex, blade1 = InvalidIndex, blade2 = InvalidIndex;
    ASSERT_TRUE(Succeeded(pWindmill->AppendNode(0, "Shaft", up, &shaft)));
    ASSERT_TRUE(Succeeded(pWindmill->AppendNode(shaft, "Blade1", Transform{}, &blade1)));
    ASSERT_TRUE(Succeeded(pWindmill->AppendNode(shaft, "Blade2", up, &blade2)));
    EXPECT_EQ(1u, shaft);
    EXPECT_EQ(2u, blade1);
    EXPECT_EQ(3u, blade2);
    EXPECT_EQ(4u, pWindmill->GetNodeCount());
    EXPECT_EQ(0u, pWindmill->GetNodeParent(shaft));
    EXPECT_EQ(shaft, pWindmill->GetNodeParent(blade2));
    EXPECT_STREQ("Blade2", pWindmill->GetNodeName(blade2));
    EXPECT_TRUE(AlmostEqual(up.Translation, pWindmill->GetNodeTransform(shaft).Translation));

    // An index that is not one of the world object's nodes gets nothing, and changes nothing
    uint32_t none = 0;
    EXPECT_EQ(Gem::Result::InvalidArg, pWindmill->AppendNode(4, "Tip", Transform{}, &none));
    EXPECT_EQ(InvalidIndex, none);
    EXPECT_EQ(4u, pWindmill->GetNodeCount());
    EXPECT_EQ(nullptr, pWindmill->GetNodeName(4));
    EXPECT_EQ(InvalidIndex, pWindmill->GetNodeParent(4));
    pWindmill->SetNodeTransform(4, up);

    // A node's global matrix composes its local transform with its parents', and node 0's with
    // the node its world object is attached to
    Transform away;
    away.Translation = FloatVector4(10.0f, 0.0f, 0.0f, 1.0f);
    pWindmill->SetNodeTransform(0, away);
    FloatMatrix4x4 blade2Global = pWindmill->GetNodeGlobalMatrix(blade2);
    EXPECT_TRUE(AlmostEqual(FloatVector4(10.0f, 0.0f, 4.0f, 1.0f), blade2Global[3]));

    ASSERT_TRUE(Succeeded(pScene->EmplaceWorldObject(nullptr, nullptr, &pArrow)));  // unnamed
    uint32_t tip = InvalidIndex;
    ASSERT_TRUE(Succeeded(pArrow->AppendNode(0, "Tip", up, &tip)));
    EXPECT_EQ(nullptr, pArrow->GetParent());
    EXPECT_EQ(InvalidIndex, pArrow->GetParentNode());
    ASSERT_TRUE(Succeeded(pArrow->Attach(pWindmill, blade2, false)));
    EXPECT_TRUE(AlmostEqual(FloatVector4(10.0f, 0.0f, 6.0f, 1.0f), pArrow->GetNodeGlobalMatrix(tip)[3]));
    EXPECT_EQ(pWindmill.Get(), pArrow->GetParent());
    EXPECT_EQ(blade2, pArrow->GetParentNode());

    // Walking up from the arrow's tip: its nodes to node 0, then the world object it is attached
    // to, until the top level
    std::vector<std::string> path;
    Canvas::XWorldObject *pAt = pArrow;
    uint32_t at = tip;
    while (pAt)
    {
        const char *name = pAt->GetNodeName(at);
        path.push_back(name ? name : "");
        const uint32_t parent = pAt->GetNodeParent(at);
        if (parent != InvalidIndex)
            at = parent;
        else
        {
            at = pAt->GetParentNode();
            pAt = pAt->GetParent();
        }
    }
    EXPECT_EQ(std::vector<std::string>({ "Tip", "", "Blade2", "Shaft", "Windmill" }), path);

    // Attaching changes neither world object's nodes
    EXPECT_EQ(4u, pWindmill->GetNodeCount());
    EXPECT_EQ(2u, pArrow->GetNodeCount());
}

// FindNode finds the index of the first of a world object's own nodes with a name, leaving out
// the nodes of the world objects attached to them.
TEST(CanvasInterfacesTest, WorldObjectFindNode)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    Gem::TGemPtr<Canvas::XWorld> pWorld;
    ASSERT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "FindWorld")));
    Canvas::XSceneGraph *pScene = pWorld->GetSceneGraph();

    // Windmill > Frame > Shaft > { Blade, Blade > Arrow > Tip }, with a Blade under Frame too
    Gem::TGemPtr<Canvas::XWorldObject> pWindmill, pArrow;
    ASSERT_TRUE(Succeeded(pScene->EmplaceWorldObject(nullptr, "Windmill", &pWindmill)));
    auto append = [&](Canvas::XWorldObject *pObject, uint32_t parent, const char *name)
    {
        uint32_t node = InvalidIndex;
        EXPECT_TRUE(Succeeded(pObject->AppendNode(parent, name, Transform{}, &node)));
        return node;
    };
    const uint32_t frame  = append(pWindmill, 0, "Frame");
    const uint32_t shaft  = append(pWindmill, frame, "Shaft");
    const uint32_t blade1 = append(pWindmill, shaft, "Blade");
    const uint32_t blade2 = append(pWindmill, shaft, "Blade");
    append(pWindmill, frame, "Blade");
    ASSERT_TRUE(Succeeded(pScene->EmplaceWorldObject(nullptr, "Arrow", &pArrow)));
    ASSERT_TRUE(Succeeded(pArrow->Attach(pWindmill, blade2, false)));
    const uint32_t tip = append(pArrow, 0, "Tip");

    // The world object's own nodes, root node included, first by index
    EXPECT_EQ(0u, pWindmill->FindNode("Windmill"));
    EXPECT_EQ(shaft, pWindmill->FindNode("Shaft"));
    EXPECT_EQ(blade1, pWindmill->FindNode("Blade"));
    EXPECT_EQ(InvalidIndex, pWindmill->FindNode("Tip"));
    EXPECT_EQ(InvalidIndex, pWindmill->FindNode("Arrow"));
    EXPECT_EQ(tip, pArrow->FindNode("Tip"));
    EXPECT_EQ(InvalidIndex, pWindmill->FindNode(nullptr));

    Gem::TGemPtr<Canvas::XWorldObject> pRules;
    ASSERT_TRUE(Succeeded(pScene->EmplaceWorldObject(nullptr, "Rules", &pRules)));
    EXPECT_EQ(InvalidIndex, pRules->FindNode("Windmill"));
    EXPECT_EQ(0u, pRules->FindNode("Rules"));
}

TEST(CanvasInterfacesTest, WorldObjectTopLevelAndAttached)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    Gem::TGemPtr<Canvas::XWorld> pWorld;
    ASSERT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "StatesWorld")));

    // A world object made with no model has a root node alone, with no elements, named after
    // it, at the top level: state alone, such as a game's rules
    Gem::TGemPtr<Canvas::XWorldObject> pRules;
    ASSERT_TRUE(Succeeded(pWorld->GetSceneGraph()->EmplaceWorldObject(nullptr, "Rules", &pRules)));
    EXPECT_EQ(1u, pRules->GetNodeCount());
    EXPECT_STREQ("Rules", pRules->GetNodeName(0));
    EXPECT_EQ(0u, pRules->GetElementCount());
    EXPECT_EQ(nullptr, pRules->GetParent());
    EXPECT_EQ(InvalidIndex, pRules->GetParentNode());
    EXPECT_EQ(pWorld->GetSceneGraph(), pRules->GetSceneGraph());

    // The app builds on the nodes of a world object at the top level, and attaches it to a node
    // of another world object
    Gem::TGemPtr<Canvas::XWorldObject> pProjectile;
    EmplaceObject(pWorld, "Projectile", nullptr, 0, pProjectile);
    ASSERT_NE(nullptr, pProjectile.Get());
    const uint32_t trail = AppendTestNode(pProjectile, 0, "Trail");
    EXPECT_EQ(0u, pProjectile->GetNodeParent(trail));
    EXPECT_TRUE(Succeeded(pWorld->Update(0.016f)));

    Gem::TGemPtr<Canvas::XWorldObject> pLauncher;
    EmplaceObject(pWorld, "Launcher", nullptr, 0, pLauncher);
    ASSERT_TRUE(Succeeded(pProjectile->Attach(pLauncher, 0, false)));
    EXPECT_EQ(pLauncher.Get(), pProjectile->GetParent());
    EXPECT_EQ(0u, pProjectile->GetParentNode());
    EXPECT_EQ(2u, pProjectile->GetNodeCount());
    EXPECT_TRUE(Succeeded(pWorld->Update(0.016f)));
}

TEST(CanvasInterfacesTest, WorldObjectEmplaceErrors)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    Gem::TGemPtr<Canvas::XWorld> pWorld, pOtherWorld;
    ASSERT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "World")));
    ASSERT_TRUE(Succeeded(CreateTestWorld(pEngine, &pOtherWorld, "OtherWorld")));

    // An Emplace method's output pointer is optional
    EXPECT_TRUE(Succeeded(pWorld->GetSceneGraph()->EmplaceWorldObject(nullptr, "Unreferenced", nullptr)));

    // A world object with no model is in the world that made it, at the top level
    Gem::TGemPtr<Canvas::XWorldObject> pObject;
    ASSERT_TRUE(Succeeded(pWorld->GetSceneGraph()->EmplaceWorldObject(nullptr, "Object", &pObject)));
    EXPECT_EQ(pWorld->GetSceneGraph(), pObject->GetSceneGraph());
    EXPECT_EQ(nullptr, pObject->GetParent());
    pObject->Detach(false);
    EXPECT_EQ(nullptr, pObject->GetParent());
    EXPECT_EQ(InvalidIndex, pObject->GetParentNode());

    // Another world takes nothing of a world object it did not make
    EXPECT_EQ(Gem::Result::NotFound, pOtherWorld->GetSceneGraph()->RemoveWorldObject(pObject));
    EXPECT_EQ(Gem::Result::NotFound, pOtherWorld->GetSceneGraph()->SetUniqueName(pObject, "Object"));
    EXPECT_EQ(pWorld->GetSceneGraph(), pObject->GetSceneGraph());

    // A world object is attached to a node of its own engine
    Gem::TGemPtr<Canvas::XEngine> pForeignEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pForeignDevice;
    CreateTestEngineAndDevice(pForeignEngine, pForeignDevice);
    Gem::TGemPtr<Canvas::XWorld> pForeignWorld;
    ASSERT_TRUE(Succeeded(CreateTestWorld(pForeignEngine, &pForeignWorld)));
    Gem::TGemPtr<Canvas::XWorldObject> pForeign, pOther, pHolder;
    EmplaceObject(pForeignWorld, "Foreign", nullptr, 0, pForeign);
    EXPECT_EQ(Gem::Result::InvalidArg, pObject->Attach(pForeign, 0, false));

    // A world object is attached to a node of another world object of its own world
    EmplaceObject(pOtherWorld, "Other", nullptr, 0, pOther);
    EXPECT_EQ(Gem::Result::InvalidArg, pObject->Attach(pOther, 0, false));
    EXPECT_EQ(nullptr, pObject->GetParent());
    EXPECT_EQ(Gem::Result::BadPointer, pObject->Attach(nullptr, 0, false));
    EXPECT_EQ(Gem::Result::InvalidArg, pObject->Attach(pObject, 0, false));
    EmplaceObject(pWorld, "Holder", nullptr, 0, pHolder);
    EXPECT_EQ(Gem::Result::InvalidArg, pObject->Attach(pHolder, 1, false));
    EXPECT_EQ(nullptr, pObject->GetParent());
    EXPECT_TRUE(Succeeded(pObject->Attach(pHolder, 0, false)));
    EXPECT_EQ(pHolder.Get(), pObject->GetParent());
    pObject->Detach(false);
    EXPECT_EQ(nullptr, pObject->GetParent());
}

// Destroying a world deletes its world objects, queued or not, and their nodes, and raises no
// events.
TEST(CanvasInterfacesTest, WorldDestructionDeletesContents)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    WorldEventRecorder listener;
    Gem::TGemPtr<Canvas::XLight> pLight, pQueuedLight;
    {
        Gem::TGemPtr<Canvas::XGameSession> pSession;
        Gem::TGemPtr<Canvas::XWorld> pWorld;
        ASSERT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "ShortWorld", &pSession)));
        ASSERT_TRUE(Succeeded(listener.Listen(pWorld)));

        Gem::TGemPtr<Canvas::XWorldObject> pObject, pQueued;
        EmplaceObject(pWorld, "Lamp", nullptr, 0, pObject);
        ASSERT_NE(nullptr, pObject.Get());
        const uint32_t bulb = AppendTestNode(pObject, 0, "Bulb");
        ASSERT_TRUE(Succeeded(pObject->EmplaceLight(Canvas::LightDesc{ Canvas::LightType::Point }, bulb, nullptr, &pLight)));
        EmplaceObject(pWorld, "Queued", nullptr, 0, pQueued);
        ASSERT_NE(nullptr, pQueued.Get());
        ASSERT_TRUE(Succeeded(pQueued->EmplaceLight(Canvas::LightDesc{ Canvas::LightType::Point }, 0, nullptr, &pQueuedLight)));
        ASSERT_TRUE(Succeeded(pWorld->GetSceneGraph()->RemoveWorldObject(pQueued)));

        // The app drops its references before the world goes
        pObject = nullptr;
        pQueued = nullptr;
        ASSERT_TRUE(Succeeded(pSession->RemoveWorld(pWorld)));
    }

    EXPECT_TRUE(listener.events.empty());
    EXPECT_EQ(nullptr, pLight->GetWorldObject());
    EXPECT_EQ(nullptr, pQueuedLight->GetWorldObject());
}

// Removing a world object queues it: it stays in its world and in place, with its unique name,
// and removing it again changes nothing.  The next Update announces it and deletes it, which
// frees its unique name and releases its nodes.
TEST(CanvasInterfacesTest, WorldObjectRemoval)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    Gem::TGemPtr<Canvas::XWorld> pLevel, pNextLevel;
    ASSERT_TRUE(Succeeded(CreateTestWorld(pEngine, &pLevel, "Level")));
    ASSERT_TRUE(Succeeded(CreateTestWorld(pEngine, &pNextLevel, "NextLevel")));
    WorldEventRecorder listener;
    ASSERT_TRUE(Succeeded(listener.Listen(pLevel)));

    // The app keeps weak pointers, valid until the world deletes what they point to
    Gem::TGemPtr<Canvas::XWorldObject> pHeroObject;
    EmplaceObject(pLevel, "Hero", nullptr, 0, pHeroObject);
    ASSERT_NE(nullptr, pHeroObject.Get());
    Canvas::XWorldObject *pHero = pHeroObject;
    pHeroObject = nullptr;
    ASSERT_TRUE(Succeeded(pLevel->GetSceneGraph()->SetUniqueName(pHero, "Hero")));
    Gem::TGemPtr<Canvas::XLight> pLight;
    ASSERT_TRUE(Succeeded(pHero->EmplaceLight(Canvas::LightDesc{ Canvas::LightType::Point }, 0, nullptr, &pLight)));

    ASSERT_TRUE(Succeeded(pLevel->GetSceneGraph()->RemoveWorldObject(pHero)));
    EXPECT_EQ(pLevel->GetSceneGraph(), pHero->GetSceneGraph());
    EXPECT_STREQ("Hero", pHero->GetUniqueName());
    EXPECT_EQ(pHero, pLevel->GetSceneGraph()->FindObject("Hero"));
    EXPECT_EQ(nullptr, pHero->GetParent());
    EXPECT_EQ(pHero, pLight->GetWorldObject());
    EXPECT_TRUE(Succeeded(pLevel->GetSceneGraph()->RemoveWorldObject(pHero)));
    EXPECT_EQ(Gem::Result::NotFound, pNextLevel->GetSceneGraph()->SetUniqueName(pHero, "Hero"));
    EXPECT_TRUE(listener.events.empty());

    ASSERT_TRUE(Succeeded(pLevel->Update(0.0f)));
    EXPECT_EQ(std::vector<std::string>({ "object removed Hero" }), listener.events);
    EXPECT_EQ(nullptr, pLevel->GetSceneGraph()->FindObject("Hero"));
    EXPECT_EQ(nullptr, pLight->GetWorldObject());

    // The freed unique name goes to another world object
    Gem::TGemPtr<Canvas::XWorldObject> pSuccessor;
    ASSERT_TRUE(Succeeded(pLevel->GetSceneGraph()->EmplaceWorldObject(nullptr, "Successor", &pSuccessor)));
    ASSERT_TRUE(Succeeded(pLevel->GetSceneGraph()->SetUniqueName(pSuccessor, "Hero")));
    EXPECT_EQ(pSuccessor.Get(), pLevel->GetSceneGraph()->FindObject("Hero"));
    EXPECT_TRUE(Succeeded(pLevel->Update(0.0f)));
    EXPECT_TRUE(Succeeded(pNextLevel->Update(0.0f)));
    EXPECT_EQ(1u, listener.events.size());
}

namespace
{
// A logger that keeps the warnings it receives.
class WarningRecorder : public Gem::TGeneric<Canvas::XLogger>
{
public:
    std::vector<std::string> Warnings;

    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(Canvas::XLogger)
    END_GEM_INTERFACE_MAP()

    void Initialize() {}

    GEMMETHOD_(void, Log)(Canvas::LogLevel level, const char *format, va_list args) final
    {
        if (level != Canvas::LogLevel::Warn)
            return;
        char text[512];
        vsnprintf(text, sizeof(text), format, args);
        Warnings.push_back(text);
    }
    GEMMETHOD_(void, SetLevel)(Canvas::LogLevel) final {}
    GEMMETHOD_(Canvas::LogLevel, GetLevel)() final { return Canvas::LogLevel::Trace; }
    GEMMETHOD_(void, Flush)() final {}
};
} // anonymous namespace

// A debug build warns of each world object and UI node that a reference retains
// when its world or UI graph deletes it.
TEST(CanvasInterfacesTest, WorldObjectDeletionWarnsOfRetainedReferences)
{
    Gem::TGemPtr<WarningRecorder> pLogger;
    ASSERT_TRUE(Succeeded(Gem::TGenericImpl<WarningRecorder>::Create(&pLogger)));
    Gem::TGemPtr<Canvas::XGfxBackend> pBackend;
    GetTestGfxBackend(pBackend);
    ASSERT_NE(nullptr, pBackend.Get());
    Canvas::EngineDesc desc;
    desc.pLogger = pLogger;
    desc.pGraphicsBackend = pBackend;
    Gem::TGemPtr<XEngine> pEngine;
    ASSERT_TRUE(Succeeded(Canvas::CreateEngine(desc, &pEngine)));
    Gem::TGemPtr<Canvas::XWorld> pWorld;
    ASSERT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "Level")));

    Gem::TGemPtr<Canvas::XWorldObject> pKept, pReleased;
    EmplaceObject(pWorld, "Kept", nullptr, 0, pKept);
    AppendTestNode(pKept, 0, "Branch");
    EmplaceObject(pWorld, "Released", nullptr, 0, pReleased);
    ASSERT_TRUE(Succeeded(pWorld->GetSceneGraph()->RemoveWorldObject(pKept)));
    ASSERT_TRUE(Succeeded(pWorld->GetSceneGraph()->RemoveWorldObject(pReleased)));
    pReleased = nullptr;
    pLogger->Warnings.clear();
    ASSERT_TRUE(Succeeded(pWorld->Update(0.0f)));


    Gem::TGemPtr<Canvas::XUIGraph> pGraph;
    ASSERT_TRUE(Succeeded(CreateTestUIGraph(pEngine, &pGraph)));
    Gem::TGemPtr<Canvas::XUINode> pPanel, pButton;
    ASSERT_TRUE(Succeeded(pGraph->GetRootNode()->EmplaceChildNode("Panel", &pPanel)));
    ASSERT_TRUE(Succeeded(pPanel->EmplaceChildNode("Button", &pButton)));
    ASSERT_TRUE(Succeeded(pPanel->Remove()));
    pPanel = nullptr;
    ASSERT_TRUE(Succeeded(pGraph->Update()));

#ifdef NDEBUG
    EXPECT_TRUE(pLogger->Warnings.empty());
#else
    EXPECT_EQ(std::vector<std::string>({
        "XSceneGraph: world object 'Kept' is deleted while 1 other references retain it; using it is undefined",
        "XUIGraph: UI node 'Button' is deleted while 1 other references retain it; using it is undefined" }),
        pLogger->Warnings);
#endif
}

TEST(CanvasInterfacesTest, SceneNodesTest)
{
    // Create XEngine object
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    // Create XWorld object
    Gem::TGemPtr<XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld)));
    Gem::TGemPtr<XWorldObject> pObject;
    EmplaceObject(pWorld, "Root", nullptr, 0, pObject);

    // Build the following tree
    // Root
    //  - Node0
    //      - Node2
    //      - Node3
    //  - Node1
    //      - Node4
    //          - Node5
    uint32_t nodes[6];
    nodes[0] = AppendTestNode(pObject, 0, "Node0");
    nodes[1] = AppendTestNode(pObject, 0, "Node1");
    nodes[2] = AppendTestNode(pObject, nodes[0], "Node2");
    nodes[3] = AppendTestNode(pObject, nodes[0], "Node3");
    nodes[4] = AppendTestNode(pObject, nodes[1], "Node4");
    nodes[5] = AppendTestNode(pObject, nodes[4], "Node5");

    EXPECT_EQ(7u, pObject->GetNodeCount());
    EXPECT_EQ(nodes[4], pObject->GetNodeParent(nodes[5]));
    EXPECT_EQ(nodes[5], pObject->FindNode("Node5"));
}

TEST(CanvasInterfacesTest, SceneGraphTransforms)
{
    using namespace Canvas::Math;

    // Create Canvas and Scene
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    Gem::TGemPtr<XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld)));
    Gem::TGemPtr<XWorldObject> pObject;
    EmplaceObject(pWorld, "Scene", nullptr, 0, pObject);
    ASSERT_NE(nullptr, pObject.Get());

    // Create a small hierarchy: root -> A -> B
    const uint32_t a = AppendTestNode(pObject, 0);
    uint32_t b = AppendTestNode(pObject, a);

    // Set locals
    // A: rotate 90 deg around Z, translate (1,2,0)
    const float ninety = float(3.14159265358979323846 / 2.0);
    auto qA = FloatQuaternion::FromEulerXYZ(0.0f, 0.0f, ninety);
    SetNodeRotation(pObject, a, qA);
    SetNodeTranslation(pObject, a, FloatVector4(1.0f, 2.0f, 0.0f, 1.0f));

    // B: rotate 90 deg around X, translate (1,0,0)
    auto qB = FloatQuaternion::FromEulerXYZ(ninety, 0.0f, 0.0f);
    SetNodeRotation(pObject, b, qB);
    SetNodeTranslation(pObject, b, FloatVector4(1.0f, 0.0f, 0.0f, 1.0f));

    // Verify A local matrix matches quaternion + translation
    auto mA_local = pObject->GetNodeTransform(a).ToMatrix();
    auto mA_expected = QuaternionToRotationMatrix(qA);
    mA_expected[3][0] = 1.0f; mA_expected[3][1] = 2.0f; mA_expected[3][2] = 0.0f; mA_expected[3][3] = 1.0f;
    EXPECT_TRUE(AlmostEqual(mA_local, mA_expected));

    // Verify B local matrix
    auto mB_local = pObject->GetNodeTransform(b).ToMatrix();
    auto mB_expected = QuaternionToRotationMatrix(qB);
    mB_expected[3][0] = 1.0f; mB_expected[3][1] = 0.0f; mB_expected[3][2] = 0.0f; mB_expected[3][3] = 1.0f;
    EXPECT_TRUE(AlmostEqual(mB_local, mB_expected));

    // Global rotations: Rg(A) = qA, Rg(B) = qA * qB
    auto mA_global = pObject->GetNodeGlobalMatrix(a);
    auto mB_global = pObject->GetNodeGlobalMatrix(b);
    EXPECT_TRUE(HasRotation(mA_global, qA.Normalize()));
    EXPECT_TRUE(HasRotation(mB_global, (qA * qB).Normalize()));

    // Global translations:
    // Tg(A) = rotate(qRoot, (1,2,0)) + Troot = (1,2,0)
    // Tg(B) = Tg(A) + rotate(Rg(A), (1,0,0)) = (1,2,0) + (0,1,0) = (1,3,0)
    EXPECT_TRUE(AlmostEqual(mA_global[3], FloatVector4(1.0f, 2.0f, 0.0f, 1.0f)));
    EXPECT_TRUE(AlmostEqual(mB_global[3], FloatVector4(1.0f, 3.0f, 0.0f, 1.0f)));

    // Global matrices: Mg = Mlocal * Mparent (row vectors)
    auto mRoot = FloatMatrix4x4::Identity();
    auto mA_global_expected = mA_local * mRoot; // root is identity
    auto mB_global_expected = mB_local * mA_global_expected;
    EXPECT_TRUE(AlmostEqual(mA_global, mA_global_expected));
    EXPECT_TRUE(AlmostEqual(mB_global, mB_global_expected));

    // Create a node C under Root
    const uint32_t c = AppendTestNode(pObject, 0);
    auto qC = FloatQuaternion::FromEulerXYZ(0.0f, ninety, 0.0f);  // 90 deg around Y
    SetNodeRotation(pObject, c, qC);
    SetNodeTranslation(pObject, c, FloatVector4(0.0f, 0.0f, 1.0f, 1.0f));

    // Verify C's initial global transforms
    const FloatVector4 tC_g_initial = GetNodeGlobalTranslation(pObject, c);
    EXPECT_TRUE(HasRotation(pObject->GetNodeGlobalMatrix(c), qC.Normalize()));
    EXPECT_TRUE(AlmostEqual(tC_g_initial, FloatVector4(0.0f, 0.0f, 1.0f, 1.0f)));

    // Now put a node with B's local transform under C, in place of B under A, since nodes are
    // never reparented
    // B's local is: rotation 90 deg around X, translation (1,0,0)
    // When B is under C (which has 90 deg Y rotation and translation (0,0,1)):
    //   - B's global rotation should be: qC * qB
    //   - B's global translation should be: tC + rotate(qC, (1,0,0)) = (0,0,1) + (0,0,-1) = (0,0,0)
    b = AppendTestNode(pObject, c, nullptr, pObject->GetNodeTransform(b));

    // Under C, B's global transforms should reflect new parent C
    auto mB_global_moved = pObject->GetNodeGlobalMatrix(b);

    // Expected: qC * qB
    EXPECT_TRUE(HasRotation(mB_global_moved, (qC * qB).Normalize()));

    // Expected translation: C's translation (0,0,1) + rotate(qC, B's local translation (1,0,0))
    // qC rotates (1,0,0) by 90 deg around Y: (1,0,0) -> (0,0,-1)
    const FloatQuaternion vB_local(1.0f, 0.0f, 0.0f, 0.0f);
    const auto qC_conj = Conjugate(qC.Normalize());
    const auto vB_rotated = qC.Normalize() * vB_local * qC_conj;
    FloatVector4 tB_expected_moved = tC_g_initial + FloatVector4(vB_rotated.X, vB_rotated.Y, vB_rotated.Z, 0.0f);
    tB_expected_moved.W = 1.0f;
    EXPECT_TRUE(AlmostEqual(mB_global_moved[3], tB_expected_moved));

    // Expected matrix: B_local * C_global (local-first, row-vector convention)
    auto mC_global = pObject->GetNodeGlobalMatrix(c);
    EXPECT_TRUE(AlmostEqual(mB_global_moved, mB_local * mC_global));

    // Test that changing a parent's transform propagates to descendants
    // B is currently a child of C. If we change C's rotation/translation,
    // B's global transforms should update accordingly.

    // Get B's current global matrix and local matrix (local shouldn't change)
    auto mB_before_parent_change = pObject->GetNodeGlobalMatrix(b);
    auto mB_local_saved = pObject->GetNodeTransform(b).ToMatrix();

    // Change C's local translation
    SetNodeTranslation(pObject, c, FloatVector4(5.0f, 5.0f, 5.0f, 1.0f));

    // B's local matrix should remain unchanged
    EXPECT_TRUE(AlmostEqual(mB_local_saved, pObject->GetNodeTransform(b).ToMatrix()));

    // B's global matrix should now be different (dirty flags propagated)
    auto mB_after_translation = pObject->GetNodeGlobalMatrix(b);
    EXPECT_FALSE(AlmostEqual(mB_before_parent_change, mB_after_translation));

    // Verify the new value is correct: B_local * C_new_global (local-first)
    EXPECT_TRUE(AlmostEqual(mB_after_translation, mB_local_saved * pObject->GetNodeGlobalMatrix(c)));

    // Change C's rotation
    auto qC_new = FloatQuaternion::FromEulerXYZ(ninety, 0.0f, 0.0f);  // 90 deg around X instead of Y
    SetNodeRotation(pObject, c, qC_new);

    // B's global transforms should update again
    auto mB_after_rotation = pObject->GetNodeGlobalMatrix(b);
    EXPECT_FALSE(AlmostEqual(mB_after_translation, mB_after_rotation));

    // Verify correctness after rotation change
    EXPECT_TRUE(AlmostEqual(mB_after_rotation, mB_local_saved * pObject->GetNodeGlobalMatrix(c)));
}

TEST(CanvasInterfacesTest, SceneGraphGlobalTranslationInheritsScale)
{
    using namespace Canvas::Math;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    Gem::TGemPtr<XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld)));

    Gem::TGemPtr<XWorldObject> pObject;
    EmplaceObject(pWorld, "Scene", nullptr, 0, pObject);
    const uint32_t parent = AppendTestNode(pObject, 0);
    const uint32_t child = AppendTestNode(pObject, parent);

    // Parent: non-uniform scale (2,3,1), then +90 deg about Z, then translate (10,0,0).
    const float ninety = float(3.14159265358979323846 / 2.0);
    SetNodeScale(pObject, parent, FloatVector4(2.0f, 3.0f, 1.0f, 0.0f));
    SetNodeRotation(pObject, parent, FloatQuaternion::FromEulerXYZ(0.0f, 0.0f, ninety));
    SetNodeTranslation(pObject, parent, FloatVector4(10.0f, 0.0f, 0.0f, 1.0f));
    SetNodeTranslation(pObject, child, FloatVector4(1.0f, 1.0f, 0.0f, 1.0f));

    // (1,1,0) scaled -> (2,3,0), rotated -> (-3,2,0), translated -> (7,2,0).
    EXPECT_TRUE(AlmostEqual(GetNodeGlobalTranslation(pObject, child), FloatVector4(7.0f, 2.0f, 0.0f, 1.0f)));

    // Changing the parent's scale must refresh the child's global translation.
    // (1,1,0) rotated -> (-1,1,0), translated -> (9,1,0).
    SetNodeScale(pObject, parent, FloatVector4(1.0f, 1.0f, 1.0f, 0.0f));
    EXPECT_TRUE(AlmostEqual(GetNodeGlobalTranslation(pObject, child), FloatVector4(9.0f, 1.0f, 0.0f, 1.0f)));
}

TEST(CanvasInterfacesTest, SceneGraphLocalTransform)
{
    using namespace Canvas::Math;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    Gem::TGemPtr<XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld)));

    Gem::TGemPtr<XWorldObject> pObject;
    EmplaceObject(pWorld, "Scene", nullptr, 0, pObject);
    const uint32_t parent = AppendTestNode(pObject, 0);
    const uint32_t child = AppendTestNode(pObject, parent);
    SetNodeTranslation(pObject, child, FloatVector4(1.0f, 1.0f, 0.0f, 1.0f));

    // A new node's local transform is identity.
    const Transform identity;
    EXPECT_TRUE(AlmostEqual(pObject->GetNodeTransform(parent).Scale, identity.Scale));
    EXPECT_TRUE(AlmostEqual(pObject->GetNodeTransform(parent).Rotation, identity.Rotation));
    EXPECT_TRUE(AlmostEqual(pObject->GetNodeTransform(parent).Translation, identity.Translation));
    EXPECT_TRUE(AlmostEqual(GetNodeGlobalTranslation(pObject, child), FloatVector4(1.0f, 1.0f, 0.0f, 1.0f)));

    // Setting the whole transform sets each component and refreshes descendants.
    const float ninety = float(3.14159265358979323846 / 2.0);
    Transform t;
    t.Scale       = FloatVector4(2.0f, 3.0f, 1.0f, 0.0f);
    t.Rotation    = FloatQuaternion::FromEulerXYZ(0.0f, 0.0f, ninety);
    t.Translation = FloatVector4(10.0f, 0.0f, 0.0f, 1.0f);
    pObject->SetNodeTransform(parent, t);

    EXPECT_TRUE(AlmostEqual(pObject->GetNodeTransform(parent).Scale, t.Scale));
    EXPECT_TRUE(AlmostEqual(pObject->GetNodeTransform(parent).Rotation, t.Rotation));
    EXPECT_TRUE(AlmostEqual(pObject->GetNodeTransform(parent).Translation, t.Translation));

    // Scale rows of the +90 deg Z rotation, translation in row 3.
    const FloatMatrix4x4 expectedLocal({
        {  0.0f, 2.0f, 0.0f, 0.0f },
        { -3.0f, 0.0f, 0.0f, 0.0f },
        {  0.0f, 0.0f, 1.0f, 0.0f },
        { 10.0f, 0.0f, 0.0f, 1.0f },
    });
    EXPECT_TRUE(AlmostEqual(pObject->GetNodeTransform(parent).ToMatrix(), expectedLocal));
    EXPECT_TRUE(AlmostEqual(pObject->GetNodeGlobalMatrix(parent), expectedLocal));

    // (1,1,0) scaled -> (2,3,0), rotated -> (-3,2,0), translated -> (7,2,0).
    EXPECT_TRUE(AlmostEqual(GetNodeGlobalTranslation(pObject, child), FloatVector4(7.0f, 2.0f, 0.0f, 1.0f)));
    EXPECT_TRUE(HasRotation(pObject->GetNodeGlobalMatrix(child), t.Rotation));
}

TEST(CanvasInterfacesTest, CameraTest)
{
    using namespace Canvas::Math;

    // Create Canvas and Scene
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    Gem::TGemPtr<XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld)));
    Gem::TGemPtr<XWorldObject> pObject;
    EmplaceObject(pWorld, "Scene", nullptr, 0, pObject);

    // Create a hierarchy: root -> A -> B -> cameraNode
    const uint32_t a = AppendTestNode(pObject, 0);
    const uint32_t b = AppendTestNode(pObject, a);
    const uint32_t cameraNode = AppendTestNode(pObject, b);


    // Create camera and attach to cameraNode
    Gem::TGemPtr<XCamera> pCamera;
    EXPECT_TRUE(Succeeded(pObject->EmplaceCamera(Canvas::CameraDesc{}, cameraNode, nullptr, &pCamera)));

    // Set initial camera parameters
    const float fov = float(3.14159265358979323846 / 4.0); // 45 degrees
    const float aspect = 16.0f / 9.0f;
    const float nearClip = 0.1f;
    const float farClip = 1000.0f;
    pCamera->SetFovAngle(fov);
    pCamera->SetNearClip(nearClip);
    pCamera->SetFarClip(farClip);

    // Set transforms for the hierarchy
    const float ninety = float(3.14159265358979323846 / 2.0);
    auto qA = FloatQuaternion::FromEulerXYZ(0.0f, 0.0f, ninety);
    SetNodeRotation(pObject, a, qA);
    SetNodeTranslation(pObject, a, FloatVector4(1.0f, 0.0f, 0.0f, 1.0f));

    auto qB = FloatQuaternion::FromEulerXYZ(ninety, 0.0f, 0.0f);
    SetNodeRotation(pObject, b, qB);
    SetNodeTranslation(pObject, b, FloatVector4(0.0f, 1.0f, 0.0f, 1.0f));

    SetNodeTranslation(pObject, cameraNode, FloatVector4(0.0f, 0.0f, 5.0f, 1.0f));

    // Update scene graph and camera (simulates frame update)
    EXPECT_TRUE(Succeeded(pWorld->Update(0.0f)));

    // Get initial matrices, for a view of aspect ratio 16:9
    auto viewMatrix1 = pCamera->GetViewMatrix();
    auto projMatrix1 = pCamera->GetProjectionMatrix(aspect);
    auto viewProjMatrix1 = pCamera->GetViewProjectionMatrix(aspect);

    // Verify matrices are not identity
    auto identity = FloatMatrix4x4::Identity();
    EXPECT_FALSE(AlmostEqual(viewMatrix1, identity)) << "View matrix should not be identity";
    EXPECT_FALSE(AlmostEqual(projMatrix1, identity)) << "Projection matrix should not be identity";

    // Projection now produces standard D3D LHS clip space from a
    // view space where +X=right, +Y=up, +Z=forward. The matrix
    // should look like:
    // Row 0: [ f/aspect, 0,    0,    0 ]  (x_view=right    -> x_clip)
    // Row 1: [    0,     f,    0,    0 ]  (y_view=up       -> y_clip)
    // Row 2: [    0,     0,    A,    1 ]  (z_view=forward  -> z_clip + w_clip)
    // Row 3: [    0,     0,    B,    0 ]  (const           -> z_clip depth bias)

    // Check specific elements to validate the projection matrix structure
    const float tolerance = 1e-5f;
    float f = 1.0f / std::tan(fov * 0.5f);  // approx 2.414

    // Row 0, col 0: f / aspect (right -> x_clip)
    EXPECT_TRUE(std::abs(projMatrix1[0][0] - f / aspect) < 0.01f) << "proj[0][0] should be approximately f/aspect";

    // Row 1, col 1: f (up -> y_clip)
    EXPECT_TRUE(std::abs(projMatrix1[1][1] - f) < 0.01f) << "proj[1][1] should be approximately 2.414 (f)";

    // Row 2, col 3: Should have 1.0 for perspective divide (forward -> w_clip)
    EXPECT_TRUE(std::abs(projMatrix1[2][3] - 1.0f) < tolerance) << "proj[2][3] should be 1.0 for perspective divide";

    // The old shape's hot cells should now be zero.
    EXPECT_TRUE(std::abs(projMatrix1[0][3]) < tolerance) << "proj[0][3] should be 0 in new convention";
    EXPECT_TRUE(std::abs(projMatrix1[1][0]) < tolerance) << "proj[1][0] should be 0 in new convention";
    EXPECT_TRUE(std::abs(projMatrix1[2][1]) < tolerance) << "proj[2][1] should be 0 in new convention";
    EXPECT_TRUE(std::abs(projMatrix1[3][3]) < tolerance) << "proj[3][3] should be 0";

    // Verify view-projection is the product of view and projection
    auto expectedViewProj = viewMatrix1 * projMatrix1;
    EXPECT_TRUE(AlmostEqual(viewProjMatrix1, expectedViewProj));

    // Test 1: Modify camera node's local transform
    // This should invalidate view matrix after Update()
    SetNodeTranslation(pObject, cameraNode, FloatVector4(0.0f, 0.0f, 10.0f, 1.0f));
    EXPECT_TRUE(Succeeded(pWorld->Update(0.0f)));

    auto viewMatrix2 = pCamera->GetViewMatrix();
    EXPECT_FALSE(AlmostEqual(viewMatrix1, viewMatrix2)); // Should be different

    // Projection should remain the same (no parameters changed)
    auto projMatrix2 = pCamera->GetProjectionMatrix(aspect);
    EXPECT_TRUE(AlmostEqual(projMatrix1, projMatrix2));

    // View-projection should be different
    auto viewProjMatrix2 = pCamera->GetViewProjectionMatrix(aspect);
    EXPECT_FALSE(AlmostEqual(viewProjMatrix1, viewProjMatrix2));

    // Test 2: Modify parent node B's transform
    // This should invalidate camera's view matrix (ancestor changed)
    SetNodeTranslation(pObject, b, FloatVector4(0.0f, 2.0f, 0.0f, 1.0f));
    EXPECT_TRUE(Succeeded(pWorld->Update(0.0f)));

    auto viewMatrix3 = pCamera->GetViewMatrix();
    EXPECT_FALSE(AlmostEqual(viewMatrix2, viewMatrix3)); // Should be different from previous

    // Test 3: Modify grandparent node A's transform
    // This should also invalidate camera's view matrix
    SetNodeTranslation(pObject, a, FloatVector4(2.0f, 0.0f, 0.0f, 1.0f));
    EXPECT_TRUE(Succeeded(pWorld->Update(0.0f)));

    auto viewMatrix4 = pCamera->GetViewMatrix();
    EXPECT_FALSE(AlmostEqual(viewMatrix3, viewMatrix4)); // Should be different

    // Test 4: Modify projection parameters
    pCamera->SetFovAngle(float(3.14159265358979323846 / 3.0)); // 60 degrees
    auto projMatrix3 = pCamera->GetProjectionMatrix(aspect);
    EXPECT_FALSE(AlmostEqual(projMatrix2, projMatrix3)); // Should be different

    auto viewProjMatrix3 = pCamera->GetViewProjectionMatrix(aspect);
    EXPECT_FALSE(AlmostEqual(viewProjMatrix2, viewProjMatrix3));

    // Verify new view-projection is correct product
    auto viewMatrixCurrent = pCamera->GetViewMatrix();
    auto projMatrixCurrent = pCamera->GetProjectionMatrix(aspect);
    auto expectedViewProjCurrent = viewMatrixCurrent * projMatrixCurrent;
    EXPECT_TRUE(AlmostEqual(viewProjMatrix3, expectedViewProjCurrent));

    // Test 5: A view of another aspect ratio gets another projection
    auto projMatrix4 = pCamera->GetProjectionMatrix(4.0f / 3.0f);
    EXPECT_FALSE(AlmostEqual(projMatrix3, projMatrix4));

    // Test 6: Modify near/far clip planes
    pCamera->SetNearClip(0.5f);
    auto projMatrix5 = pCamera->GetProjectionMatrix(4.0f / 3.0f);
    EXPECT_FALSE(AlmostEqual(projMatrix4, projMatrix5));

    pCamera->SetFarClip(500.0f);
    auto projMatrix6 = pCamera->GetProjectionMatrix(4.0f / 3.0f);
    EXPECT_FALSE(AlmostEqual(projMatrix5, projMatrix6));
}

TEST(CanvasInterfacesTest, CameraNodeReparenting)
{
    using namespace Canvas::Math;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    Gem::TGemPtr<XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld)));
    Canvas::XSceneGraph *pScene = pWorld->GetSceneGraph();

    // A base world object with two branches, A and B, and a camera on a world object of its own,
    // attached to A
    const float ninety = float(3.14159265358979323846 / 2.0);
    Transform a;
    a.Rotation = FloatQuaternion::FromEulerXYZ(0.0f, 0.0f, ninety);
    a.Translation = FloatVector4(5.0f, 0.0f, 0.0f, 1.0f);
    Transform b;
    b.Rotation = FloatQuaternion::FromEulerXYZ(0.0f, ninety, 0.0f);
    b.Translation = FloatVector4(0.0f, 5.0f, 0.0f, 1.0f);
    Gem::TGemPtr<XWorldObject> pBase, pRig;
    ASSERT_TRUE(Succeeded(pScene->EmplaceWorldObject(nullptr, "Base", &pBase)));
    uint32_t nodeA = InvalidIndex, nodeB = InvalidIndex;
    ASSERT_TRUE(Succeeded(pBase->AppendNode(0, "A", a, &nodeA)));
    ASSERT_TRUE(Succeeded(pBase->AppendNode(0, "B", b, &nodeB)));
    ASSERT_TRUE(Succeeded(pScene->EmplaceWorldObject(nullptr, "Rig", &pRig)));
    Transform offset;
    offset.Translation = FloatVector4(1.0f, 0.0f, 0.0f, 1.0f);
    pRig->SetNodeTransform(0, offset);
    Gem::TGemPtr<XCamera> pCamera;
    ASSERT_TRUE(Succeeded(pRig->EmplaceCamera(Canvas::CameraDesc{}, 0, nullptr, &pCamera)));
    ASSERT_TRUE(Succeeded(pRig->Attach(pBase, nodeA, false)));

    EXPECT_TRUE(Succeeded(pWorld->Update(0.0f)));
    auto viewMatrix1 = pCamera->GetViewMatrix();
    auto viewProjMatrix1 = pCamera->GetViewProjectionMatrix(16.0f / 9.0f);

    // Moving the camera's world object from A to B moves the camera, whose matrices follow
    ASSERT_TRUE(Succeeded(pRig->Attach(pBase, nodeB, false)));
    EXPECT_TRUE(Succeeded(pWorld->Update(0.0f)));
    auto viewMatrix2 = pCamera->GetViewMatrix();
    auto viewProjMatrix2 = pCamera->GetViewProjectionMatrix(16.0f / 9.0f);
    EXPECT_FALSE(AlmostEqual(viewMatrix1, viewMatrix2));
    EXPECT_FALSE(AlmostEqual(viewProjMatrix1, viewProjMatrix2));

    // The view matrix bakes in the world(X-fwd, Y-left, Z-up) ->
    // view(X-right, Y-up, Z-fwd) basis remap, so world * view is no
    // longer identity.  The invariant that does hold is that the
    // camera's world-space position maps to the view-space origin.
    auto cameraWorldMatrix = pRig->GetNodeGlobalMatrix(pCamera->GetNode());
    FloatVector4 cameraWorldPos(
        cameraWorldMatrix[3][0], cameraWorldMatrix[3][1],
        cameraWorldMatrix[3][2], 1.0f);
    FloatVector4 cameraViewPos = cameraWorldPos * viewMatrix2;
    EXPECT_TRUE(std::abs(cameraViewPos.X) < 1e-4f);
    EXPECT_TRUE(std::abs(cameraViewPos.Y) < 1e-4f);
    EXPECT_TRUE(std::abs(cameraViewPos.Z) < 1e-4f);
    EXPECT_TRUE(std::abs(cameraViewPos.W - 1.0f) < 1e-4f);

    // At the top level, the camera's world matrix is its node's local matrix
    pRig->Detach(false);
    EXPECT_TRUE(Succeeded(pWorld->Update(0.0f)));
    auto viewMatrix3 = pCamera->GetViewMatrix();
    EXPECT_FALSE(AlmostEqual(viewMatrix2, viewMatrix3));
    EXPECT_TRUE(AlmostEqual(pRig->GetNodeTransform(0).ToMatrix(), pRig->GetNodeGlobalMatrix(0)));
}

TEST(CanvasInterfacesTest, CameraMatrixConsistency)
{
    using namespace Canvas::Math;

    // Create Canvas and Scene
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    Gem::TGemPtr<XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld)));
    Gem::TGemPtr<XWorldObject> pObject;
    EmplaceObject(pWorld, "Scene", nullptr, 0, pObject);

    // Create camera node
    const uint32_t cameraNode = AppendTestNode(pObject, 0);


    // Create and attach camera
    Gem::TGemPtr<XCamera> pCamera;
    EXPECT_TRUE(Succeeded(pObject->EmplaceCamera(Canvas::CameraDesc{}, cameraNode, nullptr, &pCamera)));

    // Set camera parameters
    pCamera->SetFovAngle(float(3.14159265358979323846 / 4.0));
    const float aspect = 16.0f / 9.0f;
    pCamera->SetNearClip(0.1f);
    pCamera->SetFarClip(1000.0f);

    // Position camera
    const float ninety = float(3.14159265358979323846 / 2.0);
    auto qCamera = FloatQuaternion::FromEulerXYZ(0.0f, ninety, 0.0f);
    SetNodeRotation(pObject, cameraNode, qCamera);
    SetNodeTranslation(pObject, cameraNode, FloatVector4(10.0f, 5.0f, 0.0f, 1.0f));

    EXPECT_TRUE(Succeeded(pWorld->Update(0.0f)));

    // The view-projection matrix is the view matrix times the projection matrix
    auto viewProjMatrix = pCamera->GetViewProjectionMatrix(aspect);

    auto viewMatrix = pCamera->GetViewMatrix();
    auto projMatrix = pCamera->GetProjectionMatrix(aspect);

    // Verify view-projection is the correct product
    auto expectedViewProj = viewMatrix * projMatrix;
    EXPECT_TRUE(AlmostEqual(viewProjMatrix, expectedViewProj));

    // Test: Calling individual getters first, then combined
    SetNodeTranslation(pObject, cameraNode, FloatVector4(20.0f, 10.0f, 0.0f, 1.0f));
    EXPECT_TRUE(Succeeded(pWorld->Update(0.0f)));

    auto viewMatrix2 = pCamera->GetViewMatrix();
    auto projMatrix2 = pCamera->GetProjectionMatrix(aspect);
    auto viewProjMatrix2 = pCamera->GetViewProjectionMatrix(aspect);

    // Verify consistency
    auto expectedViewProj2 = viewMatrix2 * projMatrix2;
    EXPECT_TRUE(AlmostEqual(viewProjMatrix2, expectedViewProj2));

    // Test: Multiple calls without changes should return same matrices
    auto viewMatrix3 = pCamera->GetViewMatrix();
    auto projMatrix3 = pCamera->GetProjectionMatrix(aspect);
    auto viewProjMatrix3 = pCamera->GetViewProjectionMatrix(aspect);

    EXPECT_TRUE(AlmostEqual(viewMatrix2, viewMatrix3));
    EXPECT_TRUE(AlmostEqual(projMatrix2, projMatrix3));
    EXPECT_TRUE(AlmostEqual(viewProjMatrix2, viewProjMatrix3));
}

TEST(CanvasInterfacesTest, LightTest)
{
    using namespace Canvas::Math;

    // Create Canvas and Scene
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    Gem::TGemPtr<XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld)));
    Gem::TGemPtr<XWorldObject> pObject;
    EmplaceObject(pWorld, "Scene", nullptr, 0, pObject);

    // Create a hierarchy: root -> A -> B -> lightNode
    const uint32_t a = AppendTestNode(pObject, 0);
    const uint32_t b = AppendTestNode(pObject, a);
    const uint32_t lightNode = AppendTestNode(pObject, b);


    // Create light and attach to lightNode
    Gem::TGemPtr<XLight> pLight;
    EXPECT_TRUE(Succeeded(pObject->EmplaceLight(LightDesc{ LightType::Point }, lightNode, nullptr, &pLight)));

    // Verify light is attached to correct node
    EXPECT_EQ(pObject.Get(), pLight->GetWorldObject());
    EXPECT_EQ(lightNode, pLight->GetNode());

    // Set transforms for the hierarchy
    // A: rotate 90° around Z, translate (5,0,0)
    const float ninety = float(3.14159265358979323846 / 2.0);
    auto qA = FloatQuaternion::FromEulerXYZ(0.0f, 0.0f, ninety);
    SetNodeRotation(pObject, a, qA);
    SetNodeTranslation(pObject, a, FloatVector4(5.0f, 0.0f, 0.0f, 1.0f));

    // B: rotate 90° around Y, translate (0,3,0)
    auto qB = FloatQuaternion::FromEulerXYZ(0.0f, ninety, 0.0f);
    SetNodeRotation(pObject, b, qB);
    SetNodeTranslation(pObject, b, FloatVector4(0.0f, 3.0f, 0.0f, 1.0f));

    // LightNode: translate (2,0,0)
    SetNodeTranslation(pObject, lightNode, FloatVector4(2.0f, 0.0f, 0.0f, 1.0f));

    // Update scene to compute global transforms
    EXPECT_TRUE(Succeeded(pWorld->Update(0.0f)));

    // Verify light's world transform through its attached node
    auto lightWorldMatrix = pObject->GetNodeGlobalMatrix(lightNode);
    auto lightWorldTranslation = GetNodeGlobalTranslation(pObject, lightNode);

    // Light position should reflect the full hierarchy transform
    // This verifies the light properly inherits ancestor transforms
    EXPECT_TRUE(lightWorldTranslation.W == 1.0f);

    // Change ancestor transform and verify light position updates
    SetNodeTranslation(pObject, a, FloatVector4(10.0f, 0.0f, 0.0f, 1.0f));
    EXPECT_TRUE(Succeeded(pWorld->Update(0.0f)));

    auto lightWorldTranslation2 = GetNodeGlobalTranslation(pObject, lightNode);

    // Light position should have changed due to ancestor change
    EXPECT_FALSE(AlmostEqual(lightWorldTranslation, lightWorldTranslation2));
}

TEST(CanvasInterfacesTest, LightNodeReparenting)
{
    using namespace Canvas::Math;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    Gem::TGemPtr<XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld)));
    Canvas::XSceneGraph *pScene = pWorld->GetSceneGraph();

    // A base world object with two branches, A and B, and a spot light on a world object of its
    // own, attached to A
    const float ninety = float(3.14159265358979323846 / 2.0);
    Transform a;
    a.Rotation = FloatQuaternion::FromEulerXYZ(0.0f, 0.0f, ninety);
    a.Translation = FloatVector4(5.0f, 0.0f, 0.0f, 1.0f);
    Transform b;
    b.Rotation = FloatQuaternion::FromEulerXYZ(0.0f, ninety, 0.0f);
    b.Translation = FloatVector4(0.0f, 5.0f, 0.0f, 1.0f);
    Gem::TGemPtr<XWorldObject> pBase, pLamp;
    ASSERT_TRUE(Succeeded(pScene->EmplaceWorldObject(nullptr, "Base", &pBase)));
    uint32_t nodeA = InvalidIndex, nodeB = InvalidIndex;
    ASSERT_TRUE(Succeeded(pBase->AppendNode(0, "A", a, &nodeA)));
    ASSERT_TRUE(Succeeded(pBase->AppendNode(0, "B", b, &nodeB)));
    ASSERT_TRUE(Succeeded(pScene->EmplaceWorldObject(nullptr, "Lamp", &pLamp)));
    Transform offset;
    offset.Translation = FloatVector4(1.0f, 0.0f, 0.0f, 1.0f);
    pLamp->SetNodeTransform(0, offset);
    Gem::TGemPtr<XLight> pLight;
    ASSERT_TRUE(Succeeded(pLamp->EmplaceLight(LightDesc{ LightType::Spot }, 0, nullptr, &pLight)));
    ASSERT_TRUE(Succeeded(pLamp->Attach(pBase, nodeA, false)));
    EXPECT_EQ(pLamp.Get(), pLight->GetWorldObject());
    EXPECT_EQ(0u, pLight->GetNode());

    EXPECT_TRUE(Succeeded(pWorld->Update(0.0f)));
    const FloatMatrix4x4 underA = pLamp->GetNodeGlobalMatrix(0);

    // Moving the light's world object from A to B moves the light
    ASSERT_TRUE(Succeeded(pLamp->Attach(pBase, nodeB, false)));
    EXPECT_TRUE(Succeeded(pWorld->Update(0.0f)));
    const FloatMatrix4x4 underB = pLamp->GetNodeGlobalMatrix(0);
    EXPECT_FALSE(AlmostEqual(underA, underB));

    // At the top level, the light's world matrix is its node's local matrix
    pLamp->Detach(false);
    EXPECT_TRUE(Succeeded(pWorld->Update(0.0f)));
    EXPECT_TRUE(AlmostEqual(offset.ToMatrix(), pLamp->GetNodeGlobalMatrix(0)));
}

TEST(CanvasInterfacesTest, LightTransformPropagation)
{
    using namespace Canvas::Math;

    // Create Canvas and Scene
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    Gem::TGemPtr<XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld)));
    Gem::TGemPtr<XWorldObject> pObject;
    EmplaceObject(pWorld, "Scene", nullptr, 0, pObject);

    // Create hierarchy: root -> parent -> lightNode
    const uint32_t parent = AppendTestNode(pObject, 0);
    const uint32_t lightNode = AppendTestNode(pObject, parent);


    // Create and attach light
    Gem::TGemPtr<XLight> pLight;
    EXPECT_TRUE(Succeeded(pObject->EmplaceLight(LightDesc{ LightType::Directional }, lightNode, nullptr, &pLight)));

    // Set initial transforms
    const float ninety = float(3.14159265358979323846 / 2.0);
    auto qParent = FloatQuaternion::FromEulerXYZ(0.0f, 0.0f, ninety);
    SetNodeRotation(pObject, parent, qParent);
    SetNodeTranslation(pObject, parent, FloatVector4(5.0f, 5.0f, 0.0f, 1.0f));
    SetNodeTranslation(pObject, lightNode, FloatVector4(2.0f, 0.0f, 0.0f, 1.0f));

    EXPECT_TRUE(Succeeded(pWorld->Update(0.0f)));
    auto lightTranslation1 = GetNodeGlobalTranslation(pObject, lightNode);

    // Change parent's translation - light should update
    SetNodeTranslation(pObject, parent, FloatVector4(10.0f, 10.0f, 0.0f, 1.0f));
    EXPECT_TRUE(Succeeded(pWorld->Update(0.0f)));

    auto lightTranslation2 = GetNodeGlobalTranslation(pObject, lightNode);
    EXPECT_FALSE(AlmostEqual(lightTranslation1, lightTranslation2));

    // Verify the light's world transform is computed correctly
    // Row vectors: world = light_local * parent_global
    auto parentGlobal = pObject->GetNodeGlobalMatrix(parent);
    auto lightLocal = pObject->GetNodeTransform(lightNode).ToMatrix();
    auto expectedLightGlobal = lightLocal * parentGlobal;
    auto actualLightGlobal = pObject->GetNodeGlobalMatrix(lightNode);
    EXPECT_TRUE(AlmostEqual(expectedLightGlobal, actualLightGlobal));

    // Change parent's rotation - light should update
    auto qParentNew = FloatQuaternion::FromEulerXYZ(0.0f, ninety, 0.0f);
    SetNodeRotation(pObject, parent, qParentNew);
    EXPECT_TRUE(Succeeded(pWorld->Update(0.0f)));

    auto lightTranslation3 = GetNodeGlobalTranslation(pObject, lightNode);
    EXPECT_FALSE(AlmostEqual(lightTranslation2, lightTranslation3));

    // Verify correctness again after rotation change
    auto parentGlobal2 = pObject->GetNodeGlobalMatrix(parent);
    auto expectedLightGlobal2 = lightLocal * parentGlobal2;
    auto actualLightGlobal2 = pObject->GetNodeGlobalMatrix(lightNode);
    EXPECT_TRUE(AlmostEqual(expectedLightGlobal2, actualLightGlobal2));
}

TEST(CanvasInterfacesTest, LightProperties)
{
    using namespace Canvas::Math;

    // Create Canvas
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    Gem::TGemPtr<Canvas::XWorld> pWorld;
    ASSERT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "World")));
    Gem::TGemPtr<XWorldObject> pObject;
    EmplaceObject(pWorld, "Scene", nullptr, 0, pObject);

    // Test Point Light
    Gem::TGemPtr<XLight> pPointLight;
    EXPECT_TRUE(Succeeded(pObject->EmplaceLight(LightDesc{ LightType::Point }, 0, nullptr, &pPointLight)));

    // Verify immutable type
    EXPECT_TRUE(pPointLight->GetType() == LightType::Point);

    // Test Color
    FloatVector4 testColor(1.0f, 0.5f, 0.25f, 1.0f);
    pPointLight->SetColor(testColor);
    auto retrievedColor = pPointLight->GetColor();
    EXPECT_TRUE(AlmostEqual(retrievedColor, testColor));

    // Test Intensity
    pPointLight->SetIntensity(2.5f);
    EXPECT_EQ(2.5f, pPointLight->GetIntensity());

    // Test Flags
    pPointLight->SetFlags(LightFlags::CastsShadows | LightFlags::Enabled);
    EXPECT_EQ(LightFlags::CastsShadows | LightFlags::Enabled, pPointLight->GetFlags());

    // Test Range
    pPointLight->SetRange(500.0f);
    EXPECT_EQ(500.0f, pPointLight->GetRange());

    // Test Attenuation
    pPointLight->SetAttenuation(1.0f, 0.09f, 0.032f);
    float constant = 0.0f, linear = 0.0f, quadratic = 0.0f;
    pPointLight->GetAttenuation(&constant, &linear, &quadratic);
    EXPECT_EQ(1.0f, constant);
    EXPECT_EQ(0.09f, linear);
    EXPECT_EQ(0.032f, quadratic);

    // Test Spot Light
    Gem::TGemPtr<XLight> pSpotLight;
    EXPECT_TRUE(Succeeded(pObject->EmplaceLight(LightDesc{ LightType::Spot }, 0, nullptr, &pSpotLight)));

    // Verify type
    EXPECT_TRUE(pSpotLight->GetType() == LightType::Spot);

    // Test Spot Angles
    const float innerAngle = 0.523599f; // 30 degrees
    const float outerAngle = 0.785398f; // 45 degrees
    pSpotLight->SetSpotAngles(innerAngle, outerAngle);
    float retrievedInner = 0.0f, retrievedOuter = 0.0f;
    pSpotLight->GetSpotAngles(&retrievedInner, &retrievedOuter);
    EXPECT_EQ(innerAngle, retrievedInner);
    EXPECT_EQ(outerAngle, retrievedOuter);

    // Test Directional Light
    Gem::TGemPtr<XLight> pDirectionalLight;
    EXPECT_TRUE(Succeeded(pObject->EmplaceLight(LightDesc{ LightType::Directional }, 0, nullptr, &pDirectionalLight)));
    EXPECT_TRUE(pDirectionalLight->GetType() == LightType::Directional);

    // Directional lights can still have color and intensity
    FloatVector4 sunColor(1.0f, 0.95f, 0.8f, 1.0f);
    pDirectionalLight->SetColor(sunColor);
    pDirectionalLight->SetIntensity(1.5f);
    EXPECT_TRUE(AlmostEqual(pDirectionalLight->GetColor(), sunColor));
    EXPECT_EQ(1.5f, pDirectionalLight->GetIntensity());

    // Test Ambient Light
    Gem::TGemPtr<XLight> pAmbientLight;
    EXPECT_TRUE(Succeeded(pObject->EmplaceLight(LightDesc{ LightType::Ambient }, 0, nullptr, &pAmbientLight)));
    EXPECT_TRUE(pAmbientLight->GetType() == LightType::Ambient);

    // Ambient light should support color and intensity
    FloatVector4 ambientColor(0.2f, 0.2f, 0.3f, 1.0f);
    pAmbientLight->SetColor(ambientColor);
    pAmbientLight->SetIntensity(0.5f);
    EXPECT_TRUE(AlmostEqual(pAmbientLight->GetColor(), ambientColor));
    EXPECT_EQ(0.5f, pAmbientLight->GetIntensity());
}

// ============================================================
// XModel Tests
// ============================================================
namespace {

using Canvas::InvalidIndex;

Canvas::Transform Translation(float x, float y, float z)
{
    Canvas::Transform t;
    t.Translation = Canvas::Math::FloatVector4(x, y, z, 1.0f);
    return t;
}

// A track with count keys; pValues holds count packed values of the given type, and
// pInterpolations, when not nullptr, one interpolation per key.
Canvas::AnimationTrackDesc Track(Canvas::AnimationValueType valueType, const float *pTimes, const float *pValues,
    uint32_t count, const Canvas::AnimationInterpolation *pInterpolations = nullptr)
{
    Canvas::AnimationTrackDesc track{};
    track.ValueType       = valueType;
    track.pTimes          = pTimes;
    track.pValues         = pValues;
    track.pInterpolations = pInterpolations;
    track.KeyCount        = count;
    return track;
}

// A clip whose track i drives target pTargets[i].
Canvas::AnimationClipDesc Clip(const char *name, float duration,
    const Canvas::AnimationTrackDesc *pTracks, const uint32_t *pTargets, uint32_t count)
{
    Canvas::AnimationClipDesc clip{};
    clip.Name          = name;
    clip.Duration      = duration;
    clip.pTracks       = pTracks;
    clip.pTrackTargets = pTargets;
    clip.TrackCount    = count;
    return clip;
}

Gem::TGemPtr<Canvas::XGfxMeshData> CreateTriangle(Canvas::XGfxDevice *pDevice, const char *name)
{
    using namespace Canvas::Math;
    FloatVector4 positions[] = { {0, 0, 0, 1}, {1, 0, 0, 1}, {0, 1, 0, 1} };
    FloatVector4 normals[]   = { {0, 0, 1, 0}, {0, 0, 1, 0}, {0, 0, 1, 0} };
    Gem::TGemPtr<Canvas::XGfxMeshData> pMesh;
    const Canvas::MeshDataGroupDesc group = Canvas::MeshDataGroupDesc::PositionsAndNormals(3, positions, normals);
    Canvas::MeshDataDesc desc = Canvas::MeshDataDesc::OneGroup(group);
    EXPECT_TRUE(Succeeded(pDevice->CreateMeshData(desc, name, &pMesh)));
    return pMesh;
}

// The tables of a model, which a test fills entry by entry.  Each Add copies its
// entry, and the arrays and names it points to, and returns the entry's index.  Desc describes
// the tables, which stay valid while the ModelTables does; Create makes a model of them.
class ModelTables
{
    XEngine *m_pEngine;
    std::string m_Name;

    std::deque<std::string>                             m_Strings;
    std::deque<std::vector<uint32_t>>                   m_Indices;
    std::deque<std::vector<Canvas::Math::FloatMatrix4x4>> m_Matrices;
    std::deque<std::vector<float>>                      m_Floats;
    std::deque<std::vector<Canvas::AnimationInterpolation>> m_Interpolations;
    std::deque<std::vector<Canvas::AnimationTrackDesc>> m_Tracks;

    std::vector<Gem::TGemPtr<Canvas::XGfxMeshData>> m_MeshDataRefs;
    std::vector<Gem::TGemPtr<Canvas::XGfxMaterial>> m_MaterialRefs;
    std::vector<Gem::TGemPtr<Canvas::XGfxTexture>>  m_TextureRefs;
    std::vector<Canvas::XGfxMeshData *>             m_MeshData;
    std::vector<Canvas::XGfxMaterial *>             m_Materials;
    std::vector<Canvas::XGfxTexture *>              m_Textures;
    std::vector<Canvas::ModelNodeDesc>           m_Nodes;
    std::vector<Canvas::ModelMeshDesc>           m_Meshes;
    std::vector<Canvas::ModelCameraDesc>         m_Cameras;
    std::vector<Canvas::ModelLightDesc>          m_Lights;
    std::vector<Canvas::AnimationTargetDesc>        m_Targets;
    std::vector<Canvas::AnimationClipDesc>          m_Clips;

    const char *Keep(const char *s) { return s ? m_Strings.emplace_back(s).c_str() : nullptr; }

    template<class T>
    const T *KeepArray(std::deque<std::vector<T>> &storage, const T *p, size_t count)
    {
        return p ? storage.emplace_back(p, p + count).data() : nullptr;
    }

    template<class T>
    static uint32_t Push(std::vector<T> &table, const T &entry)
    {
        table.push_back(entry);
        return static_cast<uint32_t>(table.size() - 1);
    }

public:
    ModelTables(XEngine *pEngine, const char *name) :
        m_pEngine(pEngine),
        m_Name(name)
    {}

    uint32_t AddMeshData(Canvas::XGfxMeshData *pMeshData)
    {
        m_MeshDataRefs.push_back(pMeshData);
        return Push(m_MeshData, pMeshData);
    }

    uint32_t AddMaterial(Canvas::XGfxMaterial *pMaterial)
    {
        m_MaterialRefs.push_back(pMaterial);
        return Push(m_Materials, pMaterial);
    }

    uint32_t AddTexture(Canvas::XGfxTexture *pTexture)
    {
        m_TextureRefs.push_back(pTexture);
        return Push(m_Textures, pTexture);
    }

    uint32_t AddNode(Canvas::ModelNodeDesc desc)
    {
        desc.Name = Keep(desc.Name);
        return Push(m_Nodes, desc);
    }

    uint32_t AddNode(const char *name, uint32_t parent, const Canvas::Transform &transform = {})
    {
        Canvas::ModelNodeDesc desc{};
        desc.Name           = name;
        desc.ParentIndex    = parent;
        desc.LocalTransform = transform;
        return AddNode(desc);
    }

    uint32_t AddMesh(Canvas::ModelMeshDesc desc)
    {
        desc.Name                 = Keep(desc.Name);
        desc.pBoneNodeIndices = KeepArray(m_Indices, desc.pBoneNodeIndices, desc.BoneCount);
        desc.pInvBindPoses    = KeepArray(m_Matrices, desc.pInvBindPoses, desc.BoneCount);
        desc.pMaterialIndices = KeepArray(m_Indices, desc.pMaterialIndices, desc.MaterialCount);
        return Push(m_Meshes, desc);
    }

    uint32_t AddCamera(Canvas::ModelCameraDesc desc)
    {
        desc.Name = Keep(desc.Name);
        return Push(m_Cameras, desc);
    }

    uint32_t AddLight(Canvas::ModelLightDesc desc)
    {
        desc.Name = Keep(desc.Name);
        return Push(m_Lights, desc);
    }

    uint32_t AddAnimationTarget(const Canvas::AnimationTargetDesc &desc)
    {
        return Push(m_Targets, desc);
    }

    // A node animation target of the given type for a model node.
    uint32_t AddNodeTarget(uint32_t node, Canvas::AnimationTargetType type)
    {
        Canvas::AnimationTargetDesc target{};
        target.Type  = type;
        target.Index = node;
        return AddAnimationTarget(target);
    }

    uint32_t AddValueTarget(Canvas::AnimationValueType valueType)
    {
        Canvas::AnimationTargetDesc target{};
        target.Type      = Canvas::AnimationTargetType::Value;
        target.ValueType = valueType;
        return AddAnimationTarget(target);
    }

    uint32_t AddAnimationClip(Canvas::AnimationClipDesc desc)
    {
        desc.Name = Keep(desc.Name);
        std::vector<Canvas::AnimationTrackDesc> &tracks = m_Tracks.emplace_back(desc.pTracks, desc.pTracks + desc.TrackCount);
        for (Canvas::AnimationTrackDesc &track : tracks)
        {
            const size_t n = Canvas::AnimationValueComponents(track.ValueType);
            track.pTimes  = KeepArray(m_Floats, track.pTimes, track.KeyCount);
            track.pValues = KeepArray(m_Floats, track.pValues, track.KeyCount * n);
            track.pInterpolations = KeepArray(m_Interpolations, track.pInterpolations, track.KeyCount);
            track.pTangents       = KeepArray(m_Floats, track.pTangents, 2 * track.KeyCount * n);
        }
        desc.pTracks       = tracks.data();
        desc.pTrackTargets = KeepArray(m_Indices, desc.pTrackTargets, desc.TrackCount);
        return Push(m_Clips, desc);
    }

    Canvas::ModelDesc Desc() const
    {
        Canvas::ModelDesc desc{};
        desc.MeshDataCount        = static_cast<uint32_t>(m_MeshData.size());
        desc.ppMeshData           = m_MeshData.data();
        desc.MaterialCount        = static_cast<uint32_t>(m_Materials.size());
        desc.ppMaterials          = m_Materials.data();
        desc.TextureCount         = static_cast<uint32_t>(m_Textures.size());
        desc.ppTextures           = m_Textures.data();
        desc.NodeCount            = static_cast<uint32_t>(m_Nodes.size());
        desc.pNodes               = m_Nodes.data();
        desc.MeshCount            = static_cast<uint32_t>(m_Meshes.size());
        desc.pMeshes              = m_Meshes.data();
        desc.CameraCount          = static_cast<uint32_t>(m_Cameras.size());
        desc.pCameras             = m_Cameras.data();
        desc.LightCount           = static_cast<uint32_t>(m_Lights.size());
        desc.pLights              = m_Lights.data();
        desc.AnimationTargetCount = static_cast<uint32_t>(m_Targets.size());
        desc.pAnimationTargets    = m_Targets.data();
        desc.AnimationClipCount   = static_cast<uint32_t>(m_Clips.size());
        desc.pAnimationClips      = m_Clips.data();
        return desc;
    }

    Gem::TGemPtr<Canvas::XModel> Create() const
    {
        Gem::TGemPtr<Canvas::XModel> pModel;
        EXPECT_TRUE(Succeeded(m_pEngine->GetAssetLibrary()->CreateModel(Desc(), m_Name.c_str(), &pModel)));
        return pModel;
    }
};

// The result of creating a model of desc, which on failure leaves no model.
Gem::Result TryCreateModel(XEngine *pEngine, const Canvas::ModelDesc &desc)
{
    Gem::TGemPtr<Canvas::XModel> pModel;
    const Gem::Result result = pEngine->GetAssetLibrary()->CreateModel(desc, "Tried", &pModel);
    EXPECT_EQ(Gem::Succeeded(result), pModel.Get() != nullptr);
    return result;
}

// The first element of type T on node of pObject, or null.  The world object keeps it alive.
template<class T>
T *FindElement(Canvas::XWorldObject *pObject, uint32_t node)
{
    for (uint32_t i = 0; i < pObject->GetElementCount(); ++i)
    {
        Gem::TGemPtr<T> p;
        if (pObject->GetElement(i)->GetNode() == node && Succeeded(pObject->GetElement(i)->QueryInterface(&p)))
            return p.Get();
    }
    return nullptr;
}

} // anonymous namespace

TEST(CanvasInterfacesTest, AssetLibraryCreatesModels)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    // The engine holds one asset library for its whole life.
    Canvas::XAssetLibrary *pLibrary = pEngine->GetAssetLibrary();
    ASSERT_NE(pLibrary, nullptr);
    EXPECT_TRUE(pEngine->GetAssetLibrary() == pLibrary);
    EXPECT_TRUE(pLibrary->GetEngine() == pEngine.Get());

    Canvas::ModelNodeDesc nodes[1] = {};
    nodes[0].Name = "Root";
    Canvas::ModelDesc desc{};
    desc.NodeCount = 1;
    desc.pNodes    = nodes;

    EXPECT_EQ(Gem::Result::BadPointer, pLibrary->CreateModel(desc, "First", nullptr));

    Gem::TGemPtr<Canvas::XModel> pModel;
    EXPECT_TRUE(Succeeded(pLibrary->CreateModel(desc, "First", &pModel)));
    ASSERT_NE(pModel.Get(), nullptr);
    EXPECT_STREQ("First", pModel->GetName());
    EXPECT_TRUE(pModel->GetEngine() == pEngine.Get());
    EXPECT_EQ(1u, pModel->GetNodeCount());

    // A model has at least one node, and a failed Create leaves no model.
    desc.NodeCount = 0;
    Gem::TGemPtr<Canvas::XModel> pEmpty;
    EXPECT_EQ(Gem::Result::InvalidArg, pLibrary->CreateModel(desc, "Empty", &pEmpty));
    EXPECT_EQ(pEmpty.Get(), nullptr);

    // A table with a count has entries.
    desc.NodeCount = 1;
    desc.pNodes    = nullptr;
    EXPECT_EQ(Gem::Result::BadPointer, TryCreateModel(pEngine, desc));

    // Create copies the description, so later changes to it leave the model as it was.
    nodes[0].Name = "Changed";
    EXPECT_EQ(1u, pModel->GetNodeCount());
    EXPECT_STREQ("Root", pModel->GetNodeName(0));
}

TEST(CanvasInterfacesTest, ModelResources)
{
    using namespace Canvas::Math;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    ModelTables tables(pEngine, "ResourceModel");

    auto pMesh = CreateTriangle(pDevice, "TriMesh");
    uint32_t meshIndex = InvalidIndex;
    meshIndex = tables.AddMeshData(pMesh);
    EXPECT_EQ(0u, meshIndex);

    Gem::TGemPtr<Canvas::XGfxMaterial> pMaterial;
    EXPECT_TRUE(Succeeded(pDevice->CreateMaterial(nullptr, &pMaterial)));
    tables.AddMaterial(pMaterial);

    // A mesh names mesh data of the model.
    const uint32_t node = tables.AddNode("Node", InvalidIndex, Translation(5.0f, 0.0f, 0.0f));
    Canvas::ModelMeshDesc mesh{};
    mesh.NodeIndex     = node;
    mesh.MeshDataIndex = 1;
    {
        Canvas::ModelDesc desc = tables.Desc();
        desc.MeshCount = 1;
        desc.pMeshes   = &mesh;
        EXPECT_EQ(Gem::Result::OutOfRange, TryCreateModel(pEngine, desc));
    }
    mesh.MeshDataIndex = meshIndex;
    tables.AddMesh(mesh);

    // A resource of a table is not nullptr.
    {
        Canvas::ModelDesc desc = tables.Desc();
        Canvas::XGfxMeshData *const nullMeshData[1] = {};
        desc.ppMeshData = nullMeshData;
        EXPECT_EQ(Gem::Result::BadPointer, TryCreateModel(pEngine, desc));
    }

    auto pModel = tables.Create();
    ASSERT_NE(pModel.Get(), nullptr);
    EXPECT_EQ(1u, pModel->GetMeshDataCount());
    EXPECT_TRUE(pModel->GetMeshData(0) == pMesh.Get());
    EXPECT_EQ(pModel->GetMeshData(1), nullptr); // out of range
    EXPECT_EQ(1u, pModel->GetMaterialCount());
    EXPECT_TRUE(pModel->GetMaterial(0) == pMaterial.Get());
    EXPECT_EQ(0u, pModel->GetTextureCount());
    EXPECT_EQ(0u, pModel->GetCameraCount());
    EXPECT_EQ(0u, pModel->GetAnimationClipCount());

    // Bounds enclose the triangle where its node places it.
    const AABB bounds = pModel->GetBounds();
    EXPECT_FALSE(bounds.IsEmpty());
    EXPECT_NEAR(5.0f, bounds.Min.X, 1e-5f);
    EXPECT_NEAR(6.0f, bounds.Max.X, 1e-5f);
    EXPECT_NEAR(1.0f, bounds.Max.Y, 1e-5f);
}

TEST(CanvasInterfacesTest, ModelValidatesIndices)
{
    using namespace Canvas::Math;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    // A valid model: a root node, two bones under it, a socket on the second bone, and a
    // mesh skinned to the second bone, a camera, and a light.  Each case changes one entry,
    // then restores it.
    Canvas::ModelNodeDesc nodes[4] = {};
    nodes[0].Name        = "Root";
    nodes[1].Name        = "Bone0";
    nodes[1].ParentIndex = 0;
    nodes[2].Name        = "Bone1";
    nodes[2].ParentIndex = 1;
    nodes[3].Name        = "Socket";
    nodes[3].ParentIndex = 2;

    auto pTriangle = CreateTriangle(pDevice, "Tri");
    Canvas::XGfxMeshData *const meshData[1] = { pTriangle.Get() };
    uint32_t skinBone = 2;
    const FloatMatrix4x4 invBind = FloatMatrix4x4::Identity();
    Canvas::ModelMeshDesc mesh{};
    mesh.NodeIndex        = 0;
    mesh.MeshDataIndex    = 0;
    mesh.BoneCount        = 1;
    mesh.pBoneNodeIndices = &skinBone;
    mesh.pInvBindPoses    = &invBind;

    Canvas::ModelCameraDesc camera{};
    camera.NodeIndex = 3;
    Canvas::ModelLightDesc light{};
    light.NodeIndex = 3;

    Canvas::ModelDesc desc{};
    desc.MeshDataCount = 1;
    desc.ppMeshData    = meshData;
    desc.NodeCount     = 4;
    desc.pNodes        = nodes;
    desc.MeshCount     = 1;
    desc.pMeshes       = &mesh;
    desc.CameraCount   = 1;
    desc.pCameras      = &camera;
    desc.LightCount    = 1;
    desc.pLights       = &light;
    EXPECT_TRUE(Succeeded(TryCreateModel(pEngine, desc)));

    // A node's parent is an earlier node.
    nodes[0].ParentIndex = 0;
    EXPECT_EQ(Gem::Result::OutOfRange, TryCreateModel(pEngine, desc));
    nodes[0].ParentIndex = InvalidIndex;
    nodes[1].ParentIndex = 2;
    EXPECT_EQ(Gem::Result::OutOfRange, TryCreateModel(pEngine, desc));
    nodes[1].ParentIndex = 0;

    // A camera and a light are on nodes of the model.
    camera.NodeIndex = 5;
    EXPECT_EQ(Gem::Result::OutOfRange, TryCreateModel(pEngine, desc));
    camera.NodeIndex = 3;
    light.NodeIndex = 5;
    EXPECT_EQ(Gem::Result::OutOfRange, TryCreateModel(pEngine, desc));
    light.NodeIndex = 3;

    // A skinned mesh's bones are nodes of the model, and its bone table is present.
    skinBone = 4;
    EXPECT_EQ(Gem::Result::OutOfRange, TryCreateModel(pEngine, desc));
    skinBone = 2;

    // With no inverse bind poses, the mesh is bound in its nodes' pose, whose bone nodes are
    // invertible; a bone node of zero scale is not, but given poses need no inverse.
    mesh.pInvBindPoses = nullptr;
    EXPECT_TRUE(Succeeded(TryCreateModel(pEngine, desc)));
    nodes[1].LocalTransform.Scale = FloatVector4(1.0f, 0.0f, 1.0f, 0.0f);
    EXPECT_EQ(Gem::Result::InvalidArg, TryCreateModel(pEngine, desc));
    mesh.pInvBindPoses = &invBind;
    EXPECT_TRUE(Succeeded(TryCreateModel(pEngine, desc)));
    nodes[1].LocalTransform.Scale = FloatVector4(1.0f, 1.0f, 1.0f, 0.0f);
    mesh.pBoneNodeIndices = nullptr;
    EXPECT_EQ(Gem::Result::BadPointer, TryCreateModel(pEngine, desc));
    mesh.pBoneNodeIndices = &skinBone;

    EXPECT_TRUE(Succeeded(TryCreateModel(pEngine, desc)));
}

// Mesh data of two groups, the first with pDefault as its default material and the second with
// none
Gem::TGemPtr<Canvas::XGfxMeshData> CreateTwoGroupMesh(Canvas::XGfxDevice *pDevice, Canvas::XGfxMaterial *pDefault)
{
    using namespace Canvas::Math;
    const FloatVector4 positions[] = { {0, 0, 0, 1}, {1, 0, 0, 1}, {0, 1, 0, 1} };
    const FloatVector4 normals[]   = { {0, 0, 1, 0}, {0, 0, 1, 0}, {0, 0, 1, 0} };
    Canvas::MeshDataGroupDesc groups[2];
    for (Canvas::MeshDataGroupDesc &group : groups)
    {
        group.VertexCount = 3;
        group.pPositions  = positions;
        group.pNormals    = normals;
    }
    groups[0].pMaterial = pDefault;
    Canvas::MeshDataDesc desc;
    desc.pGroups    = groups;
    desc.GroupCount = 2;
    Gem::TGemPtr<Canvas::XGfxMeshData> pMesh;
    EXPECT_TRUE(Succeeded(pDevice->CreateMeshData(desc, "TwoGroups", &pMesh)));
    return pMesh;
}

// A mesh instance draws each group with its own material or else the group's default
TEST(CanvasInterfacesTest, MeshInstanceMaterials)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    Gem::TGemPtr<Canvas::XGfxMaterial> pDefault;
    Gem::TGemPtr<Canvas::XGfxMaterial> pOwn;
    ASSERT_TRUE(Succeeded(pDevice->CreateMaterial(nullptr, &pDefault)));
    ASSERT_TRUE(Succeeded(pDevice->CreateMaterial(nullptr, &pOwn)));
    auto pMeshData = CreateTwoGroupMesh(pDevice, pDefault);

    Gem::TGemPtr<Canvas::XWorld> pWorld;
    ASSERT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "World")));
    Canvas::XWorldObject *pScene = EmplaceScene(pWorld);
    Gem::TGemPtr<Canvas::XMeshInstance> pMesh;
    ASSERT_TRUE(Succeeded(pScene->EmplaceMeshInstance(pMeshData, 0, "Mesh", &pMesh)));

    // The groups' defaults
    EXPECT_EQ(pDefault.Get(), pMesh->GetMaterial(0));
    EXPECT_EQ(nullptr, pMesh->GetMaterial(1));
    EXPECT_EQ(nullptr, pMesh->GetMaterial(2));
    EXPECT_EQ(Gem::Result::OutOfRange, pMesh->SetMaterial(2, pOwn));

    // The instance's own, and nullptr returning a group to its default
    EXPECT_EQ(Gem::Result::Success, pMesh->SetMaterial(1, pOwn));
    EXPECT_EQ(pOwn.Get(), pMesh->GetMaterial(1));
    EXPECT_EQ(Gem::Result::Success, pMesh->SetMaterial(0, pOwn));
    EXPECT_EQ(pOwn.Get(), pMesh->GetMaterial(0));
    EXPECT_EQ(Gem::Result::Success, pMesh->SetMaterial(0, nullptr));
    EXPECT_EQ(pDefault.Get(), pMesh->GetMaterial(0));
    EXPECT_EQ(pOwn.Get(), pMesh->GetMaterial(1));

    // Setting the mesh data releases the instance's materials
    pMesh->SetMeshData(pMeshData);
    EXPECT_EQ(nullptr, pMesh->GetMaterial(1));
    pMesh->SetMeshData(nullptr);
    EXPECT_EQ(Gem::Result::OutOfRange, pMesh->SetMaterial(0, pOwn));
    EXPECT_EQ(nullptr, pMesh->GetMaterial(0));
}

// A model's mesh gives its instances' mesh instances materials of the model
TEST(CanvasInterfacesTest, ModelMeshMaterials)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    Gem::TGemPtr<Canvas::XGfxMaterial> pDefault;
    Gem::TGemPtr<Canvas::XGfxMaterial> pOwn;
    ASSERT_TRUE(Succeeded(pDevice->CreateMaterial(nullptr, &pDefault)));
    ASSERT_TRUE(Succeeded(pDevice->CreateMaterial(nullptr, &pOwn)));

    ModelTables tables(pEngine, "Materials");
    const uint32_t meshData = tables.AddMeshData(CreateTwoGroupMesh(pDevice, pDefault));
    tables.AddMaterial(pDefault);
    const uint32_t own = tables.AddMaterial(pOwn);
    const uint32_t node = tables.AddNode("Node", Canvas::InvalidIndex, Canvas::Transform{});

    uint32_t materials[3] = { Canvas::InvalidIndex, own, own };
    Canvas::ModelMeshDesc mesh{};
    mesh.Name             = "Mesh";
    mesh.NodeIndex        = node;
    mesh.MeshDataIndex    = meshData;
    mesh.MaterialCount    = 2;
    mesh.pMaterialIndices = materials;

    // The material table names materials of the model, one at most per group
    {
        Canvas::ModelDesc desc = tables.Desc();
        desc.MeshCount = 1;
        desc.pMeshes   = &mesh;
        mesh.MaterialCount = 3;
        EXPECT_EQ(Gem::Result::OutOfRange, TryCreateModel(pEngine, desc));
        mesh.MaterialCount = 2;
        materials[1] = 2;
        EXPECT_EQ(Gem::Result::OutOfRange, TryCreateModel(pEngine, desc));
        materials[1] = own;
        mesh.pMaterialIndices = nullptr;
        EXPECT_EQ(Gem::Result::BadPointer, TryCreateModel(pEngine, desc));
        mesh.pMaterialIndices = materials;
    }
    tables.AddMesh(mesh);
    auto pModel = tables.Create();
    ASSERT_NE(nullptr, pModel.Get());

    Gem::TGemPtr<Canvas::XWorld> pWorld;
    ASSERT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "World")));
    Gem::TGemPtr<Canvas::XWorldObject> pInstance;
    ASSERT_TRUE(Succeeded(InstantiateModel(pWorld, pModel, nullptr, 0, &pInstance)));
    Canvas::XMeshInstance *pMesh = FindElement<Canvas::XMeshInstance>(pInstance, node + 1);
    ASSERT_NE(nullptr, pMesh);
    EXPECT_EQ(pDefault.Get(), pMesh->GetMaterial(0));
    EXPECT_EQ(pOwn.Get(), pMesh->GetMaterial(1));
}

TEST(CanvasInterfacesTest, ModelAuthoringAndInstantiation)
{
    using namespace Canvas::Math;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    // A model with a simple hierarchy:
    //   - NodeA (mesh)
    //   - NodeB
    //       - NodeC (mesh)
    ModelTables tables(pEngine, "TestModel");

    auto pMesh = CreateTriangle(pDevice, "SharedMesh");
    uint32_t meshIndex = InvalidIndex;
    meshIndex = tables.AddMeshData(pMesh);

    const uint32_t nodeA = tables.AddNode("NodeA", InvalidIndex, Translation(1.0f, 0.0f, 0.0f));
    const uint32_t nodeB = tables.AddNode("NodeB", InvalidIndex, Translation(0.0f, 2.0f, 0.0f));
    const uint32_t nodeC = tables.AddNode("NodeC", nodeB, Translation(0.0f, 0.0f, 3.0f));

    Canvas::ModelMeshDesc mesh{};
    mesh.MeshDataIndex = meshIndex;
    mesh.Name = "MeshA"; mesh.NodeIndex = nodeA;
    tables.AddMesh(mesh);
    mesh.Name = "MeshC"; mesh.NodeIndex = nodeC;
    tables.AddMesh(mesh);

    auto pModel = tables.Create();
    ASSERT_NE(pModel.Get(), nullptr);

    // The model's node table, parents first
    EXPECT_EQ(3u, pModel->GetNodeCount());
    EXPECT_STREQ("NodeC", pModel->GetNodeName(nodeC));
    EXPECT_EQ(nodeB, pModel->GetNodeParent(nodeC));
    EXPECT_EQ(InvalidIndex, pModel->GetNodeParent(nodeA));
    Canvas::Transform transform;
    EXPECT_TRUE(Succeeded(pModel->GetNodeTransform(nodeC, &transform)));
    EXPECT_TRUE(AlmostEqual(transform.Translation, FloatVector4(0.0f, 0.0f, 3.0f, 1.0f)));
    EXPECT_EQ(Gem::Result::InvalidArg, pModel->GetNodeTransform(3, &transform));

    // Instantiate into a scene
    Gem::TGemPtr<Canvas::XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "TestWorld")));

    Gem::TGemPtr<Canvas::XWorldObject> pInstance;
    EXPECT_TRUE(Succeeded(InstantiateModel(pWorld, pModel, nullptr, 0, &pInstance)));

    // The instance is a world object in the world, whose root node is the instance root
    ASSERT_NE(pInstance.Get(), nullptr);
    EXPECT_TRUE(pInstance->GetSceneGraph() == pWorld->GetSceneGraph());
    EXPECT_STREQ("TestModel", pInstance->GetName());
    EXPECT_EQ(pInstance->GetAnimationController(), nullptr); // no clips in the model

    // The instance root is at the top level
    EXPECT_EQ(nullptr, pInstance->GetParent());

    // Node 0 is the instance root, and model node i is node i + 1: NodeA and NodeB under the
    // instance root, NodeC under NodeB
    ASSERT_EQ(4u, pInstance->GetNodeCount());
    const uint32_t instanceA = nodeA + 1, instanceB = nodeB + 1, instanceC = nodeC + 1;
    EXPECT_STREQ("NodeA", pInstance->GetNodeName(instanceA));
    EXPECT_STREQ("NodeB", pInstance->GetNodeName(instanceB));
    EXPECT_EQ(0u, pInstance->GetNodeParent(instanceA));
    EXPECT_EQ(0u, pInstance->GetNodeParent(instanceB));
    EXPECT_EQ(instanceB, pInstance->GetNodeParent(instanceC));

    // Transforms come from the model nodes
    EXPECT_TRUE(AlmostEqual(pInstance->GetNodeTransform(instanceA).Translation, FloatVector4(1.0f, 0.0f, 0.0f, 1.0f)));
    EXPECT_TRUE(AlmostEqual(pInstance->GetNodeTransform(instanceB).Translation, FloatVector4(0.0f, 2.0f, 0.0f, 1.0f)));
    EXPECT_TRUE(AlmostEqual(pInstance->GetNodeTransform(instanceC).Translation, FloatVector4(0.0f, 0.0f, 3.0f, 1.0f)));

    // Mesh instances share the model's mesh data
    EXPECT_EQ(2u, pInstance->GetElementCount());
    Canvas::XMeshInstance *pMeshA = FindElement<Canvas::XMeshInstance>(pInstance, instanceA);
    ASSERT_NE(pMeshA, nullptr);
    EXPECT_STREQ("MeshA", pMeshA->GetName());
    EXPECT_TRUE(pMeshA->GetMeshData() == pMesh.Get());

    Canvas::XMeshInstance *pMeshC = FindElement<Canvas::XMeshInstance>(pInstance, instanceC);
    ASSERT_NE(pMeshC, nullptr);
    EXPECT_TRUE(pMeshC->GetMeshData() == pMesh.Get());
    EXPECT_EQ(0u, pMeshC->GetSkinBoneCount());
}

TEST(CanvasInterfacesTest, ModelInstantiateTransformIndependence)
{
    using namespace Canvas::Math;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    ModelTables tables(pEngine, "TestModel");
    tables.AddNode("NodeA", InvalidIndex, Translation(1.0f, 0.0f, 0.0f));
    auto pModel = tables.Create();
    ASSERT_NE(pModel.Get(), nullptr);

    // Create scene and instantiate twice
    Gem::TGemPtr<Canvas::XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "TestWorld")));

    Gem::TGemPtr<Canvas::XWorldObject> pInstance1, pInstance2;
    EXPECT_TRUE(Succeeded(InstantiateModel(pWorld, pModel, nullptr, 0, &pInstance1)));
    EXPECT_TRUE(Succeeded(InstantiateModel(pWorld, pModel, nullptr, 0, &pInstance2)));

    // Both instances should exist independently
    ASSERT_EQ(2u, pInstance1->GetNodeCount());
    ASSERT_EQ(2u, pInstance2->GetNodeCount());

    // Modify instance 1's NodeA transform
    SetNodeTranslation(pInstance1, 1, FloatVector4(99.0f, 0.0f, 0.0f, 0.0f));

    // Instance 2 and the model are unaffected
    EXPECT_TRUE(AlmostEqual(pInstance2->GetNodeTransform(1).Translation, FloatVector4(1.0f, 0.0f, 0.0f, 1.0f)));
    Canvas::Transform transform;
    EXPECT_TRUE(Succeeded(pModel->GetNodeTransform(0, &transform)));
    EXPECT_TRUE(AlmostEqual(transform.Translation, FloatVector4(1.0f, 0.0f, 0.0f, 1.0f)));
}

TEST(CanvasInterfacesTest, ModelInstantiateCopiesTransforms)
{
    using namespace Canvas::Math;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    Canvas::Transform transform;
    transform.Translation = FloatVector4(1.0f, 2.0f, 3.0f, 0.0f);
    transform.Rotation    = FloatQuaternion::FromEulerXYZ(0.0f, 0.0f, 0.5f);
    transform.Scale       = FloatVector4(100.0f, 2.0f, 0.5f, 0.0f);

    ModelTables tables(pEngine, "TestModel");
    tables.AddNode("Scaled", InvalidIndex, transform);
    auto pModel = tables.Create();
    ASSERT_NE(pModel.Get(), nullptr);

    Gem::TGemPtr<Canvas::XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "TestWorld")));

    Gem::TGemPtr<Canvas::XWorldObject> pInstance;
    EXPECT_TRUE(Succeeded(InstantiateModel(pWorld, pModel, nullptr, 0, &pInstance)));
    ASSERT_EQ(2u, pInstance->GetNodeCount());
    const Canvas::Transform copied = pInstance->GetNodeTransform(1);
    EXPECT_TRUE(AlmostEqual(copied.Translation, transform.Translation));
    EXPECT_TRUE(AlmostEqual(copied.Rotation, transform.Rotation));
    EXPECT_TRUE(AlmostEqual(copied.Scale, transform.Scale));
}

TEST(CanvasInterfacesTest, ModelCameraInstantiation)
{
    using namespace Canvas::Math;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    ModelTables tables(pEngine, "CameraModel");
    const uint32_t camNode = tables.AddNode("CamNode", InvalidIndex, Translation(0.0f, -5.0f, 2.0f));

    Canvas::ModelCameraDesc camera{};
    camera.Name             = "ModelCamera";
    camera.NodeIndex        = camNode;
    camera.Camera.FovAngle  = 1.2f;
    camera.Camera.NearClip  = 0.5f;
    camera.Camera.FarClip   = 500.0f;
    uint32_t cameraIndex = InvalidIndex;
    cameraIndex = tables.AddCamera(camera);

    auto pModel = tables.Create();
    ASSERT_NE(pModel.Get(), nullptr);
    EXPECT_EQ(1u, pModel->GetCameraCount());

    Gem::TGemPtr<Canvas::XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "TestWorld")));

    Gem::TGemPtr<Canvas::XWorldObject> pInstance;
    EXPECT_TRUE(Succeeded(InstantiateModel(pWorld, pModel, nullptr, 0, &pInstance)));

    // The instance's camera is on the instance's node for the camera's model node, and
    // carries the model camera's name and properties
    const uint32_t instanceCamNode = camNode + 1;
    Canvas::XCamera *pCamera = FindElement<Canvas::XCamera>(pInstance, instanceCamNode);
    ASSERT_NE(pCamera, nullptr);
    EXPECT_STREQ("ModelCamera", pCamera->GetName());
    EXPECT_EQ(1.2f, pCamera->GetFovAngle());
    EXPECT_EQ(0.5f, pCamera->GetNearClip());
    EXPECT_EQ(500.0f, pCamera->GetFarClip());
    EXPECT_EQ(pInstance.Get(), pCamera->GetWorldObject());
    EXPECT_EQ(instanceCamNode, pCamera->GetNode());
    EXPECT_TRUE(AlmostEqual(pInstance->GetNodeTransform(instanceCamNode).Translation, FloatVector4(0.0f, -5.0f, 2.0f, 1.0f)));
}

TEST(CanvasInterfacesTest, ModelLightInstantiation)
{
    using namespace Canvas::Math;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    ModelTables tables(pEngine, "LightModel");
    const uint32_t lightNode = tables.AddNode("LightNode", InvalidIndex);

    Canvas::ModelLightDesc light{};
    light.Name             = "PointLight";
    light.NodeIndex        = lightNode;
    light.Light.Type       = Canvas::LightType::Point;
    light.Light.Color      = FloatVector4(1.0f, 0.5f, 0.0f, 1.0f);
    light.Light.Intensity  = 3.0f;
    light.Light.Range      = 50.0f;
    tables.AddLight(light);

    auto pModel = tables.Create();
    ASSERT_NE(pModel.Get(), nullptr);

    Gem::TGemPtr<Canvas::XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "TestWorld")));

    Gem::TGemPtr<Canvas::XWorldObject> pInstance;
    EXPECT_TRUE(Succeeded(InstantiateModel(pWorld, pModel, nullptr, 0, &pInstance)));

    EXPECT_EQ(1u, pInstance->GetElementCount());
    Canvas::XLight *pLight = FindElement<Canvas::XLight>(pInstance, lightNode + 1);
    ASSERT_NE(pLight, nullptr);
    EXPECT_TRUE(pLight->GetType() == Canvas::LightType::Point);
    EXPECT_TRUE(AlmostEqual(pLight->GetColor(), FloatVector4(1.0f, 0.5f, 0.0f, 1.0f)));
    EXPECT_EQ(3.0f, pLight->GetIntensity());
    EXPECT_EQ(50.0f, pLight->GetRange());
    EXPECT_TRUE(pLight->GetFlags() == Canvas::LightFlags::Enabled);
}

// Emplacing a world object from a model instantiates it in the world, with an instance root that
// has no parent: the world object is at the top level until it is attached.
TEST(CanvasInterfacesTest, ModelInstantiateTopLevel)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    ModelTables tables(pEngine, "TestModel");
    tables.AddNode("Node", InvalidIndex);
    auto pModel = tables.Create();
    ASSERT_NE(pModel.Get(), nullptr);

    Gem::TGemPtr<Canvas::XWorld> pWorld;
    ASSERT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "TestWorld")));

    Gem::TGemPtr<Canvas::XWorldObject> pInstance, pNamed;
    ASSERT_TRUE(Succeeded(pWorld->GetSceneGraph()->EmplaceWorldObject(pModel, nullptr, &pInstance)));
    ASSERT_TRUE(Succeeded(pWorld->GetSceneGraph()->EmplaceWorldObject(pModel, "Named", &pNamed)));
    EXPECT_STREQ("TestModel", pInstance->GetName());
    EXPECT_STREQ("Named", pNamed->GetName());
    EXPECT_EQ(nullptr, pInstance->GetParent());
    EXPECT_STREQ("TestModel", pInstance->GetNodeName(0));
    EXPECT_STREQ("Named", pNamed->GetNodeName(0));
    EXPECT_EQ(2u, pInstance->GetNodeCount());

    EXPECT_TRUE(pInstance->GetSceneGraph() == pWorld->GetSceneGraph());

    // Attaching the instance puts its root node under another world object's node
    Gem::TGemPtr<XWorldObject> pStage;
    EmplaceObject(pWorld, "Stage", nullptr, 0, pStage);
    EXPECT_TRUE(Succeeded(pInstance->Attach(pStage, 0, false)));
    EXPECT_EQ(pStage.Get(), pInstance->GetParent());
    EXPECT_EQ(0u, pInstance->GetParentNode());
}

// A skeleton's bones are nodes of the instance, and a socket is a node under a bone, so posing a
// bone moves the socket and the content under it as any node's content moves.
TEST(CanvasInterfacesTest, SkeletonBonesAreNodes)
{
    using namespace Canvas::Math;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    Canvas::Transform kneeRest = Translation(0.0f, 0.0f, -0.5f);
    kneeRest.Rotation = FloatQuaternion::FromEulerXYZ(0.0f, 0.0f, 0.5f);

    ModelTables tables(pEngine, "Rig");
    const uint32_t armature = tables.AddNode("Armature", InvalidIndex, Translation(10.0f, 0.0f, 0.0f));
    const uint32_t hip      = tables.AddNode("Hip", armature, Translation(0.0f, 0.0f, 1.0f));
    const uint32_t knee     = tables.AddNode("Knee", hip, kneeRest);
    const uint32_t socket   = tables.AddNode("KneeSocket", knee, Translation(1.0f, 0.0f, 0.0f));
    const uint32_t prop     = tables.AddNode("Prop", socket);

    auto pModel = tables.Create();
    ASSERT_NE(pModel.Get(), nullptr);
    EXPECT_EQ(5u, pModel->GetNodeCount());
    EXPECT_EQ(knee, pModel->GetNodeParent(socket));

    Gem::TGemPtr<Canvas::XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "TestWorld")));
    Gem::TGemPtr<Canvas::XWorldObject> pInstance;
    EXPECT_TRUE(Succeeded(InstantiateModel(pWorld, pModel, nullptr, 0, &pInstance)));

    // Model node i is node i + 1, bones included.
    const uint32_t hipNode = hip + 1, kneeNode = knee + 1, socketNode = socket + 1, propNode = prop + 1;
    ASSERT_EQ(6u, pInstance->GetNodeCount());
    EXPECT_STREQ("Knee", pInstance->GetNodeName(kneeNode));
    EXPECT_EQ(kneeNode, pInstance->FindNode("Knee"));
    EXPECT_EQ(hipNode, pInstance->GetNodeParent(kneeNode));
    EXPECT_EQ(kneeNode, pInstance->GetNodeParent(socketNode));
    EXPECT_EQ(socketNode, pInstance->GetNodeParent(propNode));
    EXPECT_TRUE(AlmostEqual(pInstance->GetNodeTransform(kneeNode).Rotation, kneeRest.Rotation));

    // Reference: the same chain as the nodes of a world object at the top level.
    Gem::TGemPtr<XWorldObject> pReference;
    EmplaceObject(pWorld, "Reference", nullptr, 0, pReference);
    pReference->SetNodeTransform(0, Translation(10.0f, 0.0f, 0.0f));
    const uint32_t refHip    = AppendTestNode(pReference, 0, "Hip", Translation(0.0f, 0.0f, 1.0f));
    const uint32_t refKnee   = AppendTestNode(pReference, refHip, "Knee", kneeRest);
    const uint32_t refSocket = AppendTestNode(pReference, refKnee, "Socket", Translation(1.0f, 0.0f, 0.0f));
    EXPECT_TRUE(AlmostEqual(pInstance->GetNodeGlobalMatrix(socketNode), pReference->GetNodeGlobalMatrix(refSocket)));

    // Posing a bone moves the socket, and the content under it.
    const FloatQuaternion bent = FloatQuaternion::FromEulerXYZ(0.0f, 0.0f, 1.2f);
    SetNodeRotation(pInstance, kneeNode, bent);
    SetNodeRotation(pReference, refKnee, bent);
    EXPECT_TRUE(AlmostEqual(pInstance->GetNodeGlobalMatrix(socketNode), pReference->GetNodeGlobalMatrix(refSocket)));
    EXPECT_TRUE(AlmostEqual(pInstance->GetNodeGlobalMatrix(propNode), pInstance->GetNodeGlobalMatrix(socketNode)));

    // The model keeps each bone's rest transform, which returns the bone to rest.
    Canvas::Transform rest;
    EXPECT_TRUE(Succeeded(pModel->GetNodeTransform(knee, &rest)));
    pInstance->SetNodeTransform(kneeNode, rest);
    SetNodeRotation(pReference, refKnee, kneeRest.Rotation);
    EXPECT_TRUE(AlmostEqual(pInstance->GetNodeGlobalMatrix(socketNode), pReference->GetNodeGlobalMatrix(refSocket)));
}

// A mesh with no inverse bind poses is bound in the pose its model's nodes hold, so at rest
// each bone's palette matrix is the mesh node's global matrix, and the mesh's vertices stay
// where the mesh node puts them, wherever the mesh node is.
TEST(CanvasInterfacesTest, ModelDerivesInverseBindPoses)
{
    using namespace Canvas::Math;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    // The mesh node and the bones are rotated, scaled, and moved away from the origin
    Canvas::Transform meshPlace = Translation(2.0f, -1.0f, 3.0f);
    meshPlace.Rotation = FloatQuaternion::FromEulerXYZ(0.3f, 0.0f, 1.1f);
    meshPlace.Scale = FloatVector4(2.0f, 2.0f, 2.0f, 0.0f);
    Canvas::Transform upperPlace = Translation(0.0f, 0.0f, 4.0f);
    upperPlace.Rotation = FloatQuaternion::FromEulerXYZ(0.0f, 0.7f, 0.0f);
    Canvas::Transform lowerPlace = Translation(0.0f, 0.0f, -1.5f);
    lowerPlace.Rotation = FloatQuaternion::FromEulerXYZ(0.4f, 0.0f, -0.2f);
    lowerPlace.Scale = FloatVector4(1.0f, 0.5f, 1.5f, 0.0f);

    ModelTables tables(pEngine, "BoundAtRest");
    const uint32_t armature = tables.AddNode("Armature", InvalidIndex, Translation(0.0f, 5.0f, 0.0f));
    const uint32_t body     = tables.AddNode("Body", armature, meshPlace);
    const uint32_t upper    = tables.AddNode("Upper", armature, upperPlace);
    const uint32_t lower    = tables.AddNode("Lower", upper, lowerPlace);
    const uint32_t boneNodeIndices[2] = { lower, upper };
    Canvas::ModelMeshDesc mesh{};
    mesh.NodeIndex        = body;
    mesh.MeshDataIndex    = tables.AddMeshData(CreateTriangle(pDevice, "Tri"));
    mesh.BoneCount        = 2;
    mesh.pBoneNodeIndices = boneNodeIndices;
    tables.AddMesh(mesh);
    auto pModel = tables.Create();
    ASSERT_NE(pModel.Get(), nullptr);

    Gem::TGemPtr<Canvas::XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "TestWorld")));
    Gem::TGemPtr<Canvas::XWorldObject> pInstance;
    ASSERT_TRUE(Succeeded(InstantiateModel(pWorld, pModel, nullptr, 0, &pInstance)));
    Canvas::XMeshInstance *pMesh = FindElement<Canvas::XMeshInstance>(pInstance, body + 1);
    ASSERT_NE(pMesh, nullptr);
    ASSERT_EQ(2u, pMesh->GetSkinBoneCount());

    const FloatMatrix4x4 meshGlobal = pInstance->GetNodeGlobalMatrix(body + 1);
    FloatMatrix4x4 palette[2];
    ASSERT_TRUE(Succeeded(pMesh->ComputeSkinMatrices(palette, 2)));
    for (uint32_t b = 0; b < 2; ++b)
        EXPECT_TRUE(AlmostEqual(meshGlobal, palette[b])) << "bone " << b;

    // The model's bounds are the mesh's bounds under its node, which its rest palette repeats
    const AABB expected = pMesh->GetMeshData()->GetLocalBounds().Transform(meshGlobal);
    const AABB bounds = pModel->GetBounds();
    for (int c = 0; c < 3; ++c)
    {
        EXPECT_NEAR(expected.Min[c], bounds.Min[c], 1e-4f) << "axis " << c;
        EXPECT_NEAR(expected.Max[c], bounds.Max[c], 1e-4f) << "axis " << c;
    }
}

// A skinned mesh instance's palette maps its geometry through each bone's inverse bind pose
// and its bone node's global matrix; the mesh node's own transform plays no part.
TEST(CanvasInterfacesTest, SkinBindingComputesPalette)
{
    using namespace Canvas::Math;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    ModelTables tables(pEngine, "Skinned");
    const uint32_t armature = tables.AddNode("Armature", InvalidIndex, Translation(0.0f, 5.0f, 0.0f));
    const uint32_t body     = tables.AddNode("Body", armature, Translation(3.0f, 3.0f, 3.0f));
    const uint32_t root     = tables.AddNode("Root", armature, Translation(1.0f, 0.0f, 0.0f));
    const uint32_t tip      = tables.AddNode("Tip", root, Translation(0.0f, 2.0f, 0.0f));

    uint32_t meshIndex = InvalidIndex;
    meshIndex = tables.AddMeshData(CreateTriangle(pDevice, "Tri"));
    uint32_t boneNodeIndices[2] = { tip, root };
    FloatMatrix4x4 invBinds[2] = { FloatMatrix4x4::Identity(), FloatMatrix4x4::Identity() };
    invBinds[1][3][0] = 5.0f; // distinguish the second pose
    Canvas::ModelMeshDesc mesh{};
    mesh.NodeIndex        = body;
    mesh.MeshDataIndex    = meshIndex;
    mesh.BoneCount        = 2;
    mesh.pBoneNodeIndices = boneNodeIndices;
    mesh.pInvBindPoses    = invBinds;
    tables.AddMesh(mesh);

    auto pModel = tables.Create();
    ASSERT_NE(pModel.Get(), nullptr);

    // The builder copied the inverse bind poses.
    invBinds[1][3][0] = 99.0f;

    Gem::TGemPtr<Canvas::XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "TestWorld")));
    Gem::TGemPtr<Canvas::XWorldObject> pInstance;
    EXPECT_TRUE(Succeeded(InstantiateModel(pWorld, pModel, nullptr, 0, &pInstance)));

    // Model node i is node i + 1, so the skin's bones are the instance's nodes for its
    // model's bone nodes.
    const uint32_t bodyNode = body + 1, rootNode = root + 1, tipNode = tip + 1;
    ASSERT_EQ(5u, pInstance->GetNodeCount());
    Canvas::XMeshInstance *pMesh = FindElement<Canvas::XMeshInstance>(pInstance, bodyNode);
    ASSERT_NE(pMesh, nullptr);

    EXPECT_EQ(2u, pMesh->GetSkinBoneCount());
    EXPECT_EQ(tipNode, pMesh->GetSkinBoneNode(0));
    EXPECT_EQ(rootNode, pMesh->GetSkinBoneNode(1));
    EXPECT_EQ(InvalidIndex, pMesh->GetSkinBoneNode(2)); // out of range
    ASSERT_NE(pMesh->GetSkinInvBindPose(1), nullptr);
    EXPECT_FLOAT_EQ(5.0f, (*pMesh->GetSkinInvBindPose(1))[3][0]);
    EXPECT_EQ(nullptr, pMesh->GetSkinInvBindPose(2));

    const auto ExpectPalette = [&]()
    {
        FloatMatrix4x4 palette[2];
        ASSERT_TRUE(Succeeded(pMesh->ComputeSkinMatrices(palette, 2)));
        for (uint32_t b = 0; b < 2; ++b)
        {
            const FloatMatrix4x4 expected = *pMesh->GetSkinInvBindPose(b) *
                pInstance->GetNodeGlobalMatrix(pMesh->GetSkinBoneNode(b));
            EXPECT_TRUE(AlmostEqual(palette[b], expected)) << "bone " << b;
        }
    };
    ExpectPalette();

    // The model's bounds place the skinned mesh by its rest palette and, for the share its
    // weights leave, by its node.
    {
        FloatMatrix4x4 palette[2];
        ASSERT_TRUE(Succeeded(pMesh->ComputeSkinMatrices(palette, 2)));
        const AABB local = pMesh->GetMeshData()->GetLocalBounds();
        AABB expected;
        expected.Reset();
        expected.ExpandToInclude(local.Transform(pInstance->GetNodeGlobalMatrix(bodyNode)));
        for (const FloatMatrix4x4 &m : palette)
            expected.ExpandToInclude(local.Transform(m));
        const AABB bounds = pModel->GetBounds();
        EXPECT_TRUE(AlmostEqual(bounds.Min, expected.Min));
        EXPECT_TRUE(AlmostEqual(bounds.Max, expected.Max));
    }

    FloatMatrix4x4 one[1];
    EXPECT_EQ(Gem::Result::InvalidArg, pMesh->ComputeSkinMatrices(one, 1));

    // Moving the instance, or posing a bone, moves the palette with it.
    SetNodeTranslation(pInstance, 0, FloatVector4(0.0f, 0.0f, 7.0f, 0.0f));
    SetNodeRotation(pInstance, tipNode, FloatQuaternion::FromEulerXYZ(0.3f, 0.0f, 0.0f));
    ExpectPalette();

    // A skin's bones are nodes of the mesh instance's world object: a binding to another node
    // is rejected and leaves the skin intact.
    const uint32_t badBone = 5;
    Canvas::SkinBindingDesc bad{};
    bad.BoneCount     = 1;
    bad.pBoneNodes    = &badBone;
    bad.pInvBindPoses = invBinds;
    EXPECT_EQ(Gem::Result::OutOfRange, pMesh->SetSkinBinding(&bad));
    bad.pBoneNodes = nullptr;
    EXPECT_EQ(Gem::Result::BadPointer, pMesh->SetSkinBinding(&bad));
    EXPECT_EQ(2u, pMesh->GetSkinBoneCount());

    // A binding replaces the skin.
    Canvas::SkinBindingDesc single{};
    single.BoneCount     = 1;
    single.pBoneNodes    = &rootNode;
    single.pInvBindPoses = invBinds;
    EXPECT_TRUE(Succeeded(pMesh->SetSkinBinding(&single)));
    EXPECT_EQ(1u, pMesh->GetSkinBoneCount());
    EXPECT_EQ(rootNode, pMesh->GetSkinBoneNode(0));

    // A null descriptor clears the skin.
    EXPECT_TRUE(Succeeded(pMesh->SetSkinBinding(nullptr)));
    EXPECT_EQ(0u, pMesh->GetSkinBoneCount());
    EXPECT_TRUE(Succeeded(pMesh->ComputeSkinMatrices(nullptr, 0)));
}

// Exercises the per-instance controller's playback, clip-time looping at the Duration
// boundary, and rest-pose restoration.  Also confirms the controller keeps the model's
// shared clip data alive after the caller releases its own model reference.
TEST(CanvasInterfacesTest, AnimationControllerPlaybackLoopAndReset)
{
    using namespace Canvas::Math;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    // A model with a single node authored at a distinctive rest pose.
    ModelTables tables(pEngine, "AnimModel");
    const uint32_t node = tables.AddNode("Bone", InvalidIndex, Translation(7.0f, 7.0f, 7.0f));

    // One clip translating X from 0 to 40 over 2 seconds.
    const uint32_t target = tables.AddNodeTarget(node, Canvas::AnimationTargetType::NodeTranslation);
    const float times[2] = { 0.0f, 2.0f };
    const float values[6] = { 0.0f, 0.0f, 0.0f,  40.0f, 0.0f, 0.0f };
    const Canvas::AnimationTrackDesc track = Track(Canvas::AnimationValueType::Float3, times, values, 2);
    const Canvas::AnimationClipDesc clip = Clip("Slide", 2.0f, &track, &target, 1);
    tables.AddAnimationClip(clip);

    auto pModel = tables.Create();
    ASSERT_NE(pModel.Get(), nullptr);
    EXPECT_EQ(1u, pModel->GetAnimationClipCount());
    EXPECT_STREQ("Slide", pModel->GetAnimationClipName(0));

    Gem::TGemPtr<Canvas::XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "AnimWorld")));

    Gem::TGemPtr<Canvas::XWorldObject> pInstance;
    EXPECT_TRUE(Succeeded(InstantiateModel(pWorld, pModel, nullptr, 0, &pInstance)));
    ASSERT_NE(pInstance->GetAnimationController(), nullptr);

    Canvas::XAnimationController* pCtrl = pInstance->GetAnimationController();
    // Model node 0 is the instance's node 1
    const uint32_t instanceNode = 1;
    ASSERT_LT(instanceNode, pInstance->GetNodeCount());

    // Releasing the caller's model reference must not invalidate the controller's clips:
    // the controller holds its own strong reference to the model.
    pModel = nullptr;

    EXPECT_EQ(1u, pCtrl->GetClipCount());
    EXPECT_EQ(0u, pCtrl->FindClip("Slide"));
    EXPECT_STREQ("Slide", pCtrl->GetClipName(0));
    EXPECT_EQ(Canvas::InvalidClipIndex, pCtrl->FindClip("Missing"));
    EXPECT_FALSE(pCtrl->IsPlaying());

    // Play and advance to the midpoint: X interpolates to 20.
    EXPECT_TRUE(Succeeded(pCtrl->Play(0, 0.0f)));
    EXPECT_TRUE(pCtrl->IsPlaying());
    EXPECT_TRUE(Succeeded(pCtrl->Update(1.0f)));
    EXPECT_FLOAT_EQ(1.0f, pCtrl->GetTime());
    EXPECT_TRUE(AlmostEqual(pInstance->GetNodeTransform(instanceNode).Translation,
                            FloatVector4(20.0f, 0.0f, 0.0f, 1.0f)));

    // Advancing past Duration wraps the clip time back into [0, Duration).
    EXPECT_TRUE(Succeeded(pCtrl->Update(1.5f)));   // 1.0 + 1.5 = 2.5 -> 0.5
    EXPECT_FLOAT_EQ(0.5f, pCtrl->GetTime());
    EXPECT_TRUE(AlmostEqual(pInstance->GetNodeTransform(instanceNode).Translation,
                            FloatVector4(10.0f, 0.0f, 0.0f, 1.0f)));

    // ResetToRestPose restores the instantiation-time TRS and stops playback.
    pCtrl->ResetToRestPose();
    EXPECT_FALSE(pCtrl->IsPlaying());
    EXPECT_TRUE(AlmostEqual(pInstance->GetNodeTransform(instanceNode).Translation,
                            FloatVector4(7.0f, 7.0f, 7.0f, 1.0f)));
}

// XWorld::Update updates each active world object once, wherever its nodes are: in the scene
// graph, at the top level or attached to another world object's node.  An inactive world object
// is left as it is, and the world objects attached to its nodes are still updated.
TEST(CanvasInterfacesTest, WorldUpdateAdvancesTopLevelAndAttachedWorldObjects)
{
    using namespace Canvas::Math;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    ModelTables tables(pEngine, "SlideModel");
    const uint32_t node = tables.AddNode("Body", InvalidIndex, Translation(0.0f, 0.0f, 0.0f));
    const uint32_t target = tables.AddNodeTarget(node, Canvas::AnimationTargetType::NodeTranslation);
    const float times[2] = { 0.0f, 2.0f };
    const float values[6] = { 0.0f, 0.0f, 0.0f,  40.0f, 0.0f, 0.0f };
    const Canvas::AnimationTrackDesc track = Track(Canvas::AnimationValueType::Float3, times, values, 2);
    const Canvas::AnimationClipDesc clip = Clip("Slide", 2.0f, &track, &target, 1);
    tables.AddAnimationClip(clip);
    auto pModel = tables.Create();
    ASSERT_NE(pModel.Get(), nullptr);

    Gem::TGemPtr<Canvas::XWorld> pWorld;
    ASSERT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "PoolWorld")));

    // Two instances at the top level, and one attached to a node of the first
    Gem::TGemPtr<Canvas::XWorldObject> pShown, pRider, pPooled;
    ASSERT_TRUE(Succeeded(InstantiateModel(pWorld, pModel, nullptr, 0, &pShown)));
    ASSERT_TRUE(Succeeded(InstantiateModel(pWorld, pModel, pShown, 1, &pRider)));
    ASSERT_TRUE(Succeeded(InstantiateModel(pWorld, pModel, nullptr, 0, &pPooled)));
    Canvas::XAnimationController *pShownCtrl = pShown->GetAnimationController();
    Canvas::XAnimationController *pRiderCtrl = pRider->GetAnimationController();
    Canvas::XAnimationController *pPooledCtrl = pPooled->GetAnimationController();
    ASSERT_NE(pShownCtrl, nullptr);
    ASSERT_NE(pRiderCtrl, nullptr);
    ASSERT_NE(pPooledCtrl, nullptr);
    EXPECT_TRUE(pShownCtrl != pRiderCtrl);

    ASSERT_TRUE(Succeeded(pShownCtrl->Play(0, 0.0f)));
    ASSERT_TRUE(Succeeded(pRiderCtrl->Play(0, 0.0f)));
    ASSERT_TRUE(Succeeded(pPooledCtrl->Play(0, 0.0f)));
    ASSERT_TRUE(Succeeded(pWorld->Update(0.5f)));

    EXPECT_FLOAT_EQ(0.5f, pShownCtrl->GetTime());
    EXPECT_FLOAT_EQ(0.5f, pRiderCtrl->GetTime());
    EXPECT_FLOAT_EQ(0.5f, pPooledCtrl->GetTime());

    ASSERT_TRUE(Succeeded(pWorld->GetSceneGraph()->DeactivateObject(pShown)));
    ASSERT_TRUE(Succeeded(pWorld->Update(0.5f)));

    EXPECT_FLOAT_EQ(0.5f, pShownCtrl->GetTime());
    EXPECT_FLOAT_EQ(1.0f, pRiderCtrl->GetTime());
    EXPECT_FLOAT_EQ(1.0f, pPooledCtrl->GetTime());
}

// XWorld::Update updates the active world objects and leaves the inactive ones as they are.
// Deactivating and activating in mixed order exercises the swaps across the active boundary.
TEST(CanvasInterfacesTest, WorldUpdateSkipsInactiveWorldObjects)
{
    using namespace Canvas::Math;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    ModelTables tables(pEngine, "SlideModel");
    const uint32_t node = tables.AddNode("Body", InvalidIndex, Translation(0.0f, 0.0f, 0.0f));
    const uint32_t target = tables.AddNodeTarget(node, Canvas::AnimationTargetType::NodeTranslation);
    const float times[2] = { 0.0f, 8.0f };
    const float values[6] = { 0.0f, 0.0f, 0.0f,  80.0f, 0.0f, 0.0f };
    const Canvas::AnimationTrackDesc track = Track(Canvas::AnimationValueType::Float3, times, values, 2);
    const Canvas::AnimationClipDesc clip = Clip("Slide", 8.0f, &track, &target, 1);
    tables.AddAnimationClip(clip);
    auto pModel = tables.Create();
    ASSERT_NE(pModel.Get(), nullptr);

    Gem::TGemPtr<Canvas::XWorld> pWorld, pOtherWorld;
    ASSERT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "PoolWorld")));
    ASSERT_TRUE(Succeeded(CreateTestWorld(pEngine, &pOtherWorld, "OtherWorld")));

    // Three pooled projectiles, each a world object at the top level, playing the same clip
    constexpr int kCount = 3;
    Gem::TGemPtr<Canvas::XWorldObject> pObjects[kCount];
    Canvas::XAnimationController *pControllers[kCount] = {};
    for (int i = 0; i < kCount; ++i)
    {
        ASSERT_TRUE(Succeeded(InstantiateModel(pWorld, pModel, nullptr, 0, &pObjects[i])));
        pControllers[i] = pObjects[i]->GetAnimationController();
        ASSERT_NE(pControllers[i], nullptr);
        ASSERT_TRUE(Succeeded(pControllers[i]->Play(0, 0.0f)));
    }

    auto expectTimes = [&](float t0, float t1, float t2)
    {
        EXPECT_FLOAT_EQ(t0, pControllers[0]->GetTime());
        EXPECT_FLOAT_EQ(t1, pControllers[1]->GetTime());
        EXPECT_FLOAT_EQ(t2, pControllers[2]->GetTime());
    };

    // All start active
    ASSERT_TRUE(Succeeded(pWorld->Update(1.0f)));
    expectTimes(1.0f, 1.0f, 1.0f);

    // Deactivate the first; deactivating it again changes nothing
    ASSERT_TRUE(Succeeded(pWorld->GetSceneGraph()->DeactivateObject(pObjects[0])));
    ASSERT_TRUE(Succeeded(pWorld->GetSceneGraph()->DeactivateObject(pObjects[0])));
    ASSERT_TRUE(Succeeded(pWorld->Update(1.0f)));
    expectTimes(1.0f, 2.0f, 2.0f);

    // Deactivate the last, then reactivate the first
    ASSERT_TRUE(Succeeded(pWorld->GetSceneGraph()->DeactivateObject(pObjects[2])));
    ASSERT_TRUE(Succeeded(pWorld->GetSceneGraph()->ActivateObject(pObjects[0])));
    ASSERT_TRUE(Succeeded(pWorld->GetSceneGraph()->ActivateObject(pObjects[0])));
    ASSERT_TRUE(Succeeded(pWorld->Update(1.0f)));
    expectTimes(2.0f, 3.0f, 2.0f);

    // Deactivate all, then reactivate the middle one
    for (int i = 0; i < kCount; ++i)
        ASSERT_TRUE(Succeeded(pWorld->GetSceneGraph()->DeactivateObject(pObjects[i])));
    ASSERT_TRUE(Succeeded(pWorld->Update(1.0f)));
    expectTimes(2.0f, 3.0f, 2.0f);
    ASSERT_TRUE(Succeeded(pWorld->GetSceneGraph()->ActivateObject(pObjects[1])));
    ASSERT_TRUE(Succeeded(pWorld->Update(1.0f)));
    expectTimes(2.0f, 4.0f, 2.0f);

    // Only the world's own world objects
    EXPECT_EQ(Gem::Result::NotFound, pOtherWorld->GetSceneGraph()->DeactivateObject(pObjects[1]));
    EXPECT_EQ(Gem::Result::NotFound, pOtherWorld->GetSceneGraph()->ActivateObject(pObjects[0]));
    EXPECT_EQ(Gem::Result::NotFound, pWorld->GetSceneGraph()->ActivateObject(nullptr));
}

namespace
{
// A world object with no model named name, its root node at the given local translation,
// attached to node of pParent, or at the top level when pParent is nullptr.
void MakeObject(Canvas::XWorld *pWorld, Canvas::XWorldObject *pParent, uint32_t node, const char *name,
                float x, float y, float z, Gem::TGemPtr<Canvas::XWorldObject> &pObject)
{
    EmplaceObject(pWorld, name, pParent, node, pObject);
    if (pObject)
        pObject->SetNodeTransform(0, Translation(x, y, z));
}

// Whether pObject is attached to node of pParent, or at the top level when pParent is nullptr.
bool IsAttachedTo(Canvas::XWorldObject *pObject, Canvas::XWorldObject *pParent, uint32_t node)
{
    return pObject->GetParent() == pParent && pObject->GetParentNode() == (pParent ? node : InvalidIndex);
}

// The elevator example from the spec: an elevator carries a car on its platform node, and the car
// its driver on its seat node.  The world objects are weak pointers, as an app keeps them: the
// world retains its world objects until it deletes them.
struct ElevatorWorld
{
    Gem::TGemPtr<Canvas::XGameSession> pSession;
    Gem::TGemPtr<Canvas::XWorld> pWorld;
    Canvas::XWorldObject *pElevator = nullptr, *pCar = nullptr, *pDriver = nullptr;
    uint32_t platform = InvalidIndex, seat = InvalidIndex;

    ElevatorWorld(XEngine *pEngine)
    {
        EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "ElevatorWorld", &pSession)));
        Gem::TGemPtr<Canvas::XWorldObject> pElevatorObject, pCarObject, pDriverObject;
        MakeObject(pWorld, nullptr, 0, "Elevator", 10.0f, 0.0f, 0.0f, pElevatorObject);
        platform = AppendTestNode(pElevatorObject, 0, "Platform", Translation(0.0f, 5.0f, 0.0f));
        MakeObject(pWorld, pElevatorObject, platform, "Car", 1.0f, 0.0f, 0.0f, pCarObject);
        seat = AppendTestNode(pCarObject, 0, "Seat", Translation(0.0f, 1.0f, 0.0f));
        MakeObject(pWorld, pCarObject, seat, "Driver", 0.0f, 0.0f, 0.5f, pDriverObject);
        pElevator = pElevatorObject;
        pCar      = pCarObject;
        pDriver   = pDriverObject;
    }
};
} // anonymous namespace

TEST(CanvasInterfacesTest, WorldObjectPlace)
{
    using namespace Canvas::Math;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    ElevatorWorld w(pEngine);
    Gem::TGemPtr<XWorldObject> pScene;
    MakeObject(w.pWorld, nullptr, 0, "Scene", 0.0f, 0.0f, 0.0f, pScene);

    // The driver at (11, 6, 0.5) gets out onto the ground, keeping its world transform
    const uint32_t ground = AppendTestNode(pScene, 0, "Ground", Translation(0.0f, -1.0f, 0.0f));
    EXPECT_TRUE(AlmostEqual(GetNodeGlobalTranslation(w.pDriver, 0), FloatVector4(11.0f, 6.0f, 0.5f, 1.0f)));
    ASSERT_TRUE(Succeeded(w.pDriver->Attach(pScene, ground, true)));
    EXPECT_TRUE(IsAttachedTo(w.pDriver, pScene, ground));
    EXPECT_TRUE(AlmostEqual(GetNodeGlobalTranslation(w.pDriver, 0), FloatVector4(11.0f, 6.0f, 0.5f, 1.0f)));
    EXPECT_TRUE(AlmostEqual(w.pDriver->GetNodeTransform(0).Translation, FloatVector4(11.0f, 7.0f, 0.5f, 1.0f)));

    // A world object is attached only to a node of a world object in its own scene graph
    Gem::TGemPtr<Canvas::XWorld> pOtherWorld;
    ASSERT_TRUE(Succeeded(CreateTestWorld(pEngine, &pOtherWorld, "OtherWorld")));
    Gem::TGemPtr<XWorldObject> pOther;
    MakeObject(pOtherWorld, nullptr, 0, "Other", 0.0f, 0.0f, 0.0f, pOther);
    EXPECT_EQ(Gem::Result::InvalidArg, w.pCar->Attach(pOther, 0, false));
    EXPECT_TRUE(IsAttachedTo(w.pCar, w.pElevator, w.platform));
    EXPECT_TRUE(IsAttachedTo(pScene, nullptr, 0));

    // Keeping the world transform under a rotated, scaled, and mirrored parent
    Canvas::Transform turn = Translation(3.0f, 2.0f, -4.0f);
    turn.Rotation = QuaternionFromAngleAxis(FloatVector4(0.0f, 1.0f, 0.0f, 1.2f));
    turn.Scale    = FloatVector4(-2.0f, 2.0f, 2.0f, 0.0f);
    const uint32_t turntable = AppendTestNode(pScene, 0, "Turntable", turn);
    SetNodeRotation(w.pDriver, 0, QuaternionFromAngleAxis(FloatVector4(1.0f, 0.0f, 0.0f, 0.4f)));
    const FloatMatrix4x4 before = w.pDriver->GetNodeGlobalMatrix(0);
    ASSERT_TRUE(Succeeded(w.pDriver->Attach(pScene, turntable, true)));
    const FloatMatrix4x4 after = w.pDriver->GetNodeGlobalMatrix(0);
    for (int r = 0; r < 4; ++r)
        EXPECT_TRUE(AlmostEqual(after[r], before[r])) << "row " << r;

    // Back in the seat, keeping its local transform
    w.pDriver->SetNodeTransform(0, Translation(11.0f, 7.0f, 0.5f));
    ASSERT_TRUE(Succeeded(w.pDriver->Attach(w.pCar, w.seat, false)));
    EXPECT_TRUE(AlmostEqual(w.pDriver->GetNodeTransform(0).Translation, FloatVector4(11.0f, 7.0f, 0.5f, 1.0f)));
    EXPECT_TRUE(IsAttachedTo(w.pDriver, w.pCar, w.seat));

    // Moving the car moves the driver attached to its seat
    ASSERT_TRUE(Succeeded(w.pCar->Attach(pScene, ground, false)));
    EXPECT_TRUE(IsAttachedTo(w.pCar, pScene, ground));
    EXPECT_TRUE(IsAttachedTo(w.pDriver, w.pCar, w.seat));

    // A world object is placed only outside itself and the world objects attached to it
    EXPECT_EQ(Gem::Result::InvalidArg, w.pCar->Attach(w.pCar, 0, false));
    EXPECT_EQ(Gem::Result::InvalidArg, w.pCar->Attach(w.pDriver, 0, false));
    EXPECT_EQ(Gem::Result::BadPointer, w.pCar->Attach(nullptr, 0, false));

    // A world object made with no model is placed like any other
    Gem::TGemPtr<Canvas::XWorldObject> pRules;
    ASSERT_TRUE(Succeeded(w.pWorld->GetSceneGraph()->EmplaceWorldObject(nullptr, nullptr, &pRules)));
    EXPECT_TRUE(Succeeded(pRules->Attach(pScene, ground, false)));
    EXPECT_TRUE(IsAttachedTo(pRules, pScene, ground));
}

TEST(CanvasInterfacesTest, WorldObjectAttachToWorld)
{
    using namespace Canvas::Math;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    ElevatorWorld w(pEngine);

    // Returning the car to the top level takes its driver with it, keeping the car's local
    // transform
    w.pCar->Detach(false);
    EXPECT_TRUE(IsAttachedTo(w.pCar, nullptr, 0));
    EXPECT_EQ(w.pWorld->GetSceneGraph(), w.pCar->GetSceneGraph());
    EXPECT_TRUE(AlmostEqual(w.pCar->GetNodeTransform(0).Translation, FloatVector4(1.0f, 0.0f, 0.0f, 1.0f)));
    EXPECT_TRUE(IsAttachedTo(w.pDriver, w.pCar, w.seat));

    // Keeping the world transform at the top level makes the world transform the local one
    ASSERT_TRUE(Succeeded(w.pCar->Attach(w.pElevator, w.platform, false)));
    w.pCar->Detach(true);
    EXPECT_TRUE(AlmostEqual(w.pCar->GetNodeTransform(0).Translation, FloatVector4(11.0f, 5.0f, 0.0f, 1.0f)));
    EXPECT_TRUE(AlmostEqual(GetNodeGlobalTranslation(w.pDriver, 0), FloatVector4(11.0f, 6.0f, 0.5f, 1.0f)));

    // Attaching it puts it back
    ASSERT_TRUE(Succeeded(w.pCar->Attach(w.pElevator, w.platform, true)));
    EXPECT_TRUE(IsAttachedTo(w.pCar, w.pElevator, w.platform));
    EXPECT_TRUE(AlmostEqual(GetNodeGlobalTranslation(w.pDriver, 0), FloatVector4(11.0f, 6.0f, 0.5f, 1.0f)));
}

TEST(CanvasInterfacesTest, WorldObjectRemovalRemovesAttached)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    ElevatorWorld w(pEngine);
    WorldEventRecorder listener;
    ASSERT_TRUE(Succeeded(listener.Listen(w.pWorld)));
    Gem::TGemPtr<Canvas::XLight> pHeadlamp;
    ASSERT_TRUE(Succeeded(w.pDriver->EmplaceLight(Canvas::LightDesc{ Canvas::LightType::Spot }, 0, nullptr, &pHeadlamp)));

    // Removing the car queues it.  It stays on the platform, with its driver in it, and the
    // removal raises no event.
    ASSERT_TRUE(Succeeded(w.pWorld->GetSceneGraph()->RemoveWorldObject(w.pCar)));
    EXPECT_EQ(w.pWorld->GetSceneGraph(), w.pCar->GetSceneGraph());
    EXPECT_TRUE(IsAttachedTo(w.pCar, w.pElevator, w.platform));
    EXPECT_TRUE(IsAttachedTo(w.pDriver, w.pCar, w.seat));
    EXPECT_TRUE(listener.events.empty());

    // The next Update reports the driver due for removal, then announces the car and the driver,
    // which no handler moved, and deletes them
    ASSERT_TRUE(Succeeded(w.pWorld->Update(0.0f)));
    EXPECT_EQ(std::vector<std::string>({ "parent removed Driver", "object removed Car", "object removed Driver" }), listener.events);
    w.pCar = w.pDriver = nullptr;
    EXPECT_EQ(nullptr, pHeadlamp->GetWorldObject());

    ASSERT_TRUE(Succeeded(w.pWorld->Update(0.0f)));
    EXPECT_EQ(3u, listener.events.size());
}

// A world object queued with the world object it is attached to is not due for removal: it
// is already queued.
TEST(CanvasInterfacesTest, WorldObjectRemovalTogether)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    ElevatorWorld w(pEngine);
    WorldEventRecorder listener;
    ASSERT_TRUE(Succeeded(listener.Listen(w.pWorld)));

    ASSERT_TRUE(Succeeded(w.pWorld->GetSceneGraph()->RemoveWorldObject(w.pElevator)));
    ASSERT_TRUE(Succeeded(w.pWorld->GetSceneGraph()->RemoveWorldObject(w.pCar)));
    ASSERT_TRUE(Succeeded(w.pWorld->Update(0.0f)));
    EXPECT_EQ(std::vector<std::string>({ "parent removed Driver", "object removed Elevator", "object removed Car",
                                         "object removed Driver" }), listener.events);
}

// Removing the elevator makes the car due for removal, and the car, which no handler moves, makes
// its driver due in turn.  Then the world announces all three, in the order they were queued.
TEST(CanvasInterfacesTest, WorldObjectRemovalCascades)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    ElevatorWorld w(pEngine);
    WorldEventRecorder listener;
    ASSERT_TRUE(Succeeded(listener.Listen(w.pWorld)));

    ASSERT_TRUE(Succeeded(w.pWorld->GetSceneGraph()->RemoveWorldObject(w.pElevator)));
    ASSERT_TRUE(Succeeded(w.pWorld->Update(0.0f)));
    EXPECT_EQ(std::vector<std::string>({ "parent removed Car", "parent removed Driver", "object removed Elevator",
                                         "object removed Car", "object removed Driver" }), listener.events);

    ASSERT_TRUE(Succeeded(w.pWorld->Update(0.0f)));
    EXPECT_EQ(5u, listener.events.size());
}

// A handler that removes a world object queues it, and the same Update announces and deletes it,
// with the world objects attached to it.
TEST(CanvasInterfacesTest, WorldObjectRemovalFromHandlers)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    ElevatorWorld w(pEngine);
    WorldEventRecorder listener;
    ASSERT_TRUE(Succeeded(listener.Listen(w.pWorld)));

    listener.onEvent = [&]
    {
        if (listener.events.back() == "object removed Driver")
            EXPECT_TRUE(Succeeded(w.pWorld->GetSceneGraph()->RemoveWorldObject(w.pElevator)));
    };
    ASSERT_TRUE(Succeeded(w.pWorld->GetSceneGraph()->RemoveWorldObject(w.pDriver)));
    ASSERT_TRUE(Succeeded(w.pWorld->Update(0.0f)));
    EXPECT_EQ(std::vector<std::string>({ "object removed Driver", "parent removed Car", "object removed Elevator",
                                         "object removed Car" }), listener.events);
}

TEST(CanvasInterfacesTest, WorldObjectRemovalKeepsMovedObjects)
{
    using namespace Canvas::Math;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    ElevatorWorld w(pEngine);
    WorldEventRecorder listener;
    ASSERT_TRUE(Succeeded(listener.Listen(w.pWorld)));
    Gem::TGemPtr<XWorldObject> pScene;
    MakeObject(w.pWorld, nullptr, 0, "Scene", 0.0f, 0.0f, 0.0f, pScene);
    const uint32_t ground = AppendTestNode(pScene, 0, "Ground", Translation(0.0f, -1.0f, 0.0f));

    // A handler that attaches the car elsewhere keeps it, and the driver in it is not due
    listener.onEvent = [&]
    {
        if (listener.events.back() == "parent removed Car")
            EXPECT_TRUE(Succeeded(w.pCar->Attach(pScene, ground, true)));
    };
    ASSERT_TRUE(Succeeded(w.pWorld->GetSceneGraph()->RemoveWorldObject(w.pElevator)));
    ASSERT_TRUE(Succeeded(w.pWorld->Update(0.0f)));
    EXPECT_EQ(std::vector<std::string>({ "parent removed Car", "object removed Elevator" }), listener.events);
    w.pElevator = nullptr;
    EXPECT_EQ(w.pWorld->GetSceneGraph(), w.pCar->GetSceneGraph());
    EXPECT_TRUE(IsAttachedTo(w.pCar, pScene, ground));
    EXPECT_TRUE(IsAttachedTo(w.pDriver, w.pCar, w.seat));
    EXPECT_TRUE(AlmostEqual(GetNodeGlobalTranslation(w.pDriver, 0), FloatVector4(11.0f, 6.0f, 0.5f, 1.0f)));

    // Returning the driver to the top level before the next Update keeps it, with no event
    listener.onEvent = nullptr;
    ASSERT_TRUE(Succeeded(w.pWorld->GetSceneGraph()->RemoveWorldObject(w.pCar)));
    EXPECT_TRUE(IsAttachedTo(w.pDriver, w.pCar, w.seat));
    w.pDriver->Detach(true);
    ASSERT_TRUE(Succeeded(w.pWorld->Update(0.0f)));
    EXPECT_EQ(std::vector<std::string>({ "parent removed Car", "object removed Elevator", "object removed Car" }), listener.events);
    EXPECT_EQ(w.pWorld->GetSceneGraph(), w.pDriver->GetSceneGraph());
    EXPECT_TRUE(IsAttachedTo(w.pDriver, nullptr, 0));
    EXPECT_TRUE(AlmostEqual(GetNodeGlobalTranslation(w.pDriver, 0), FloatVector4(11.0f, 6.0f, 0.5f, 1.0f)));
}

TEST(CanvasInterfacesTest, WorldEventHandlers)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    ElevatorWorld w(pEngine);
    WorldEventRecorder first, second;
    ASSERT_TRUE(Succeeded(first.Listen(w.pWorld)));
    ASSERT_TRUE(Succeeded(second.Listen(w.pWorld)));

    Gem::TGemPtr<Canvas::XEventSource> pSource;
    ASSERT_TRUE(Succeeded(w.pWorld->GetSceneGraph()->QueryInterface(&pSource)));
    EXPECT_EQ(pEngine.Get(), pSource->GetEngine());
    Canvas::EventTypeId parentRemoved = 0;
    ASSERT_TRUE(Succeeded(pEngine->FindEventType("ParentRemoved", &parentRemoved)));

    // A handler is added once for each type and phase
    EXPECT_EQ(Gem::Result::AlreadyExists, pSource->AddHandler(parentRemoved, first.pParentRemoved));
    EXPECT_EQ(Gem::Result::NotFound,
              pSource->RemoveHandler(parentRemoved, first.pParentRemoved, Canvas::EventPhase::Preview));

    // A handler may remove a world object, and the events that causes are raised by the same
    // Update.  The first handler removes the second's handlers, which are not called after it.
    Canvas::EventTypeId objectRemoved = 0;
    ASSERT_TRUE(Succeeded(pEngine->FindEventType("ObjectRemoved", &objectRemoved)));
    first.onEvent = [&]
    {
        if (first.events.size() == 1)
        {
            EXPECT_EQ(Gem::Result::Unavailable, w.pWorld->Update(0.0f));
            EXPECT_TRUE(Succeeded(w.pWorld->GetSceneGraph()->RemoveWorldObject(w.pCar)));
            EXPECT_TRUE(Succeeded(pSource->RemoveHandler(parentRemoved, second.pParentRemoved)));
            EXPECT_TRUE(Succeeded(pSource->RemoveHandler(objectRemoved, second.pObjectRemoved)));
        }
    };
    ASSERT_TRUE(Succeeded(w.pWorld->GetSceneGraph()->RemoveWorldObject(w.pElevator)));
    ASSERT_TRUE(Succeeded(w.pWorld->Update(0.0f)));
    EXPECT_EQ(std::vector<std::string>({ "parent removed Car", "parent removed Driver", "object removed Elevator",
                                         "object removed Car", "object removed Driver" }), first.events);
    EXPECT_TRUE(second.events.empty());
    EXPECT_EQ(Gem::Result::NotFound, pSource->RemoveHandler(parentRemoved, second.pParentRemoved));

    // Destroying a world deletes its world objects, queued or not, and raises no event
    first.onEvent = nullptr;
    Gem::TGemPtr<Canvas::XWorldObject> pBus, pRider;
    MakeObject(w.pWorld, nullptr, 0, "Bus", 0.0f, 0.0f, 0.0f, pBus);
    MakeObject(w.pWorld, pBus, 0, "Rider", 0.0f, 0.0f, 0.0f, pRider);
    ASSERT_TRUE(Succeeded(w.pWorld->GetSceneGraph()->RemoveWorldObject(pBus)));
    pBus = pRider = nullptr;
    pSource = nullptr;
    ASSERT_TRUE(Succeeded(w.pSession->RemoveWorld(w.pWorld)));
    w.pWorld = nullptr;
    EXPECT_EQ(5u, first.events.size());
}

TEST(CanvasInterfacesTest, SceneElementEmplaceAndRemove)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    Gem::TGemPtr<Canvas::XWorld> pWorld;
    ASSERT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld)));

    Gem::TGemPtr<XWorldObject> pObject, pOther;
    EmplaceObject(pWorld, "Scene", nullptr, 0, pObject);
    EmplaceObject(pWorld, "Other", nullptr, 0, pOther);
    const uint32_t a = AppendTestNode(pObject, 0, "A");

    // A world object makes each element on a node from its description, with its name
    Canvas::CameraDesc cameraDesc;
    cameraDesc.NearClip      = 0.5f;
    cameraDesc.FarClip       = 50.0f;
    cameraDesc.FovAngle      = 1.0f;
    cameraDesc.ExposureStops = 1.5f;
    Gem::TGemPtr<Canvas::XCamera> pCamera;
    ASSERT_TRUE(Succeeded(pObject->EmplaceCamera(cameraDesc, a, "Camera", &pCamera)));
    EXPECT_EQ(pObject.Get(), pCamera->GetWorldObject());
    EXPECT_EQ(a, pCamera->GetNode());
    EXPECT_STREQ("Camera", pCamera->GetName());
    EXPECT_EQ(0.5f, pCamera->GetNearClip());
    EXPECT_EQ(50.0f, pCamera->GetFarClip());
    EXPECT_EQ(1.0f, pCamera->GetFovAngle());
    EXPECT_EQ(1.5f, pCamera->GetExposureStops());

    Canvas::LightDesc lightDesc;
    lightDesc.Type                 = Canvas::LightType::Spot;
    lightDesc.Color                = Canvas::Math::FloatVector4(1.0f, 0.5f, 0.25f, 1.0f);
    lightDesc.Intensity            = 2.0f;
    lightDesc.Flags                = Canvas::LightFlags::Enabled | Canvas::LightFlags::CastsShadows;
    lightDesc.Range                = 20.0f;
    lightDesc.AttenuationConstant  = 1.0f;
    lightDesc.AttenuationLinear    = 0.5f;
    lightDesc.AttenuationQuadratic = 0.25f;
    lightDesc.SpotInnerAngle       = 0.2f;
    lightDesc.SpotOuterAngle       = 0.4f;
    Gem::TGemPtr<Canvas::XLight> pLight;
    ASSERT_TRUE(Succeeded(pObject->EmplaceLight(lightDesc, a, "Light", &pLight)));
    EXPECT_EQ(pObject.Get(), pLight->GetWorldObject());
    EXPECT_STREQ("Light", pLight->GetName());
    EXPECT_EQ(Canvas::LightType::Spot, pLight->GetType());
    EXPECT_TRUE(AlmostEqual(lightDesc.Color, pLight->GetColor()));
    EXPECT_EQ(2.0f, pLight->GetIntensity());
    EXPECT_EQ(lightDesc.Flags, pLight->GetFlags());
    EXPECT_EQ(20.0f, pLight->GetRange());
    float constant = 0.0f, linear = 0.0f, quadratic = 0.0f;
    pLight->GetAttenuation(&constant, &linear, &quadratic);
    EXPECT_EQ(1.0f, constant);
    EXPECT_EQ(0.5f, linear);
    EXPECT_EQ(0.25f, quadratic);
    float inner = 0.0f, outer = 0.0f;
    pLight->GetSpotAngles(&inner, &outer);
    EXPECT_EQ(0.2f, inner);
    EXPECT_EQ(0.4f, outer);
    EXPECT_EQ(2u, pObject->GetElementCount());

    // Each element answers QueryInterface for XSceneElement with the pointer GetElement returns
    for (uint32_t i = 0; i < pObject->GetElementCount(); ++i)
    {
        Gem::TGemPtr<Canvas::XSceneElement> pElement;
        ASSERT_TRUE(Succeeded(pObject->GetElement(i)->QueryInterface(&pElement)));
        EXPECT_EQ(pObject->GetElement(i), pElement.Get());
    }

    // An element emplaced with no output pointer is retained by its world object alone
    ASSERT_TRUE(Succeeded(pOther->EmplaceMeshInstance(nullptr, 0, "Mesh", nullptr)));
    ASSERT_EQ(1u, pOther->GetElementCount());
    EXPECT_EQ(pOther.Get(), pOther->GetElement(0)->GetWorldObject());
    EXPECT_STREQ("Mesh", pOther->GetElement(0)->GetName());

    // Removing takes an element off its world object, and only an element on that world object
    EXPECT_EQ(Gem::Result::InvalidArg, pOther->RemoveSceneElement(pLight));
    ASSERT_TRUE(Succeeded(pObject->RemoveSceneElement(pLight)));
    ASSERT_EQ(1u, pObject->GetElementCount());
    EXPECT_EQ(pCamera.Get(), pObject->GetElement(0));
    EXPECT_EQ(nullptr, pLight->GetWorldObject());
    EXPECT_EQ(InvalidIndex, pLight->GetNode());
    EXPECT_EQ(Gem::Result::InvalidArg, pObject->RemoveSceneElement(pLight));
    EXPECT_STREQ("Light", pLight->GetName());

    // Removing an element that only its world object retains destroys it
    ASSERT_TRUE(Succeeded(pOther->RemoveSceneElement(pOther->GetElement(0))));
    EXPECT_EQ(0u, pOther->GetElementCount());
}

TEST(CanvasInterfacesTest, WorldObjectFindsElements)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    Gem::TGemPtr<Canvas::XWorld> pWorld;
    ASSERT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld)));

    Gem::TGemPtr<XWorldObject> pObject, pEmpty;
    EmplaceObject(pWorld, "Scene", nullptr, 0, pObject);
    EmplaceObject(pWorld, "Empty", nullptr, 0, pEmpty);
    const uint32_t a = AppendTestNode(pObject, 0, "A");
    const uint32_t b = AppendTestNode(pObject, 0, "B");

    Gem::TGemPtr<Canvas::XMeshInstance> pWalls, pRoof, pRepeat;
    Gem::TGemPtr<Canvas::XCamera> pCamera;
    ASSERT_TRUE(Succeeded(pObject->EmplaceMeshInstance(nullptr, a, "Walls", &pWalls)));
    ASSERT_TRUE(Succeeded(pObject->EmplaceCamera(Canvas::CameraDesc(), b, "Camera", &pCamera)));
    ASSERT_TRUE(Succeeded(pObject->EmplaceMeshInstance(nullptr, b, "Roof", &pRoof)));
    ASSERT_TRUE(Succeeded(pObject->EmplaceMeshInstance(nullptr, a, "Walls", &pRepeat)));
    ASSERT_TRUE(Succeeded(pObject->EmplaceMeshInstance(nullptr, 0, nullptr, nullptr)));

    // FindElement returns the first element made with the name, searching this world object alone
    EXPECT_EQ(static_cast<Canvas::XSceneElement *>(pWalls.Get()), pObject->FindElement("Walls"));
    EXPECT_EQ(static_cast<Canvas::XSceneElement *>(pCamera.Get()), pObject->FindElement("Camera"));
    EXPECT_EQ(static_cast<Canvas::XSceneElement *>(pRoof.Get()), pObject->FindElement("Roof"));
    EXPECT_EQ(nullptr, pObject->FindElement("Door"));
    EXPECT_EQ(nullptr, pObject->FindElement("walls"));
    EXPECT_EQ(nullptr, pObject->FindElement(nullptr));
    EXPECT_EQ(nullptr, pEmpty->FindElement("Walls"));

    // A removed element is no longer found, and the next one with its name is
    ASSERT_TRUE(Succeeded(pObject->RemoveSceneElement(pWalls)));
    EXPECT_EQ(static_cast<Canvas::XSceneElement *>(pRepeat.Get()), pObject->FindElement("Walls"));
}

TEST(CanvasInterfacesTest, FontIsRegisteredWithItsEngine)
{
    std::ifstream file(CANVAS_FONT_INTER, std::ios::binary);
    ASSERT_TRUE(file.is_open()) << CANVAS_FONT_INTER;
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    Gem::TGemPtr<Canvas::XFont> pFont;
    ASSERT_TRUE(Succeeded(pEngine->CreateFont(data.data(), data.size(), "Inter", &pFont)));
    EXPECT_EQ(pEngine.Get(), pFont->GetEngine());
    EXPECT_STREQ("Inter", pFont->GetName());
    EXPECT_STREQ("XFont", pFont->GetTypeName());
    EXPECT_GT(pFont->GetUnitsPerEm(), 0u);

    ASSERT_TRUE(Succeeded(pFont->Unregister()));
    EXPECT_EQ(nullptr, pFont->GetEngine());
    ASSERT_TRUE(Succeeded(pFont->Register(pEngine)));
    EXPECT_EQ(pEngine.Get(), pFont->GetEngine());

    // A font whose data cannot be read is not created, and the output is cleared
    const uint8_t notAFont[16] = {};
    Canvas::XFont *pBad = pFont.Get();
    EXPECT_TRUE(Gem::Failed(pEngine->CreateFont(notAFont, sizeof(notAFont), "Bad", &pBad)));
    EXPECT_EQ(nullptr, pBad);
    pBad = pFont.Get();
    EXPECT_EQ(Gem::Result::BadPointer, pEngine->CreateFont(nullptr, 0, "Bad", &pBad));
    EXPECT_EQ(nullptr, pBad);
}

TEST(CanvasInterfacesTest, UIElementEmplaceAndRemove)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    Gem::TGemPtr<Canvas::XUIGraph> pGraph;
    ASSERT_TRUE(Succeeded(CreateTestUIGraph(pEngine, &pGraph)));
    Gem::TGemPtr<Canvas::XUINode> pA;
    Gem::TGemPtr<Canvas::XUINode> pB;
    ASSERT_TRUE(Succeeded(pGraph->GetRootNode()->EmplaceChildNode(nullptr, &pA)));
    ASSERT_TRUE(Succeeded(pGraph->GetRootNode()->EmplaceChildNode(nullptr, &pB)));

    // A text element is made on its node, named, with no text, after the elements already on it
    Gem::TGemPtr<Canvas::XUITextElement> pFirst;
    Gem::TGemPtr<Canvas::XUITextElement> pText;
    ASSERT_TRUE(Succeeded(pA->EmplaceUITextElement("First", &pFirst)));
    ASSERT_TRUE(Succeeded(pA->EmplaceUITextElement("Text", &pText)));
    EXPECT_STREQ("Text", pText->GetName());
    EXPECT_STREQ("", pText->GetText());
    EXPECT_EQ(pA.Get(), pText->GetAttachedNode());
    ASSERT_EQ(2u, pA->GetElementCount());
    EXPECT_EQ(pFirst.Get(), pA->GetElement(0));
    EXPECT_EQ(pText.Get(), pA->GetElement(1));

    // An element made without an out pointer is on its node, which retains it
    ASSERT_TRUE(Succeeded(pB->EmplaceUITextElement("Unreferenced", nullptr)));
    ASSERT_EQ(1u, pB->GetElementCount());
    EXPECT_EQ(pB.Get(), pB->GetElement(0)->GetAttachedNode());
    EXPECT_STREQ("Unreferenced", pB->GetElement(0)->GetName());

    // RemoveUIElement takes off only an element on the node
    EXPECT_EQ(Gem::Result::InvalidArg, pB->RemoveUIElement(nullptr));
    EXPECT_EQ(Gem::Result::InvalidArg, pB->RemoveUIElement(pText));
    ASSERT_TRUE(Succeeded(pA->RemoveUIElement(pText)));
    ASSERT_EQ(1u, pA->GetElementCount());
    EXPECT_EQ(pFirst.Get(), pA->GetElement(0));
    EXPECT_EQ(nullptr, pText->GetAttachedNode());
    EXPECT_EQ(Gem::Result::InvalidArg, pA->RemoveUIElement(pText));

    // Removing an element that only its node retains destroys it
    ASSERT_TRUE(Succeeded(pB->RemoveUIElement(pB->GetElement(0))));
    EXPECT_EQ(0u, pB->GetElementCount());

    // An element outlives a deleted node
    ASSERT_TRUE(Succeeded(pA->Remove()));
    pA = nullptr;
    ASSERT_TRUE(Succeeded(pGraph->Update()));
    EXPECT_EQ(nullptr, pFirst->GetAttachedNode());
}

TEST(CanvasInterfacesTest, UINodeMoves)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    Gem::TGemPtr<Canvas::XUIGraph> pGraph;
    ASSERT_TRUE(Succeeded(CreateTestUIGraph(pEngine, &pGraph)));
    Canvas::XUINode *pRoot = pGraph->GetRootNode();
    auto childNames = [](Canvas::XUINode *pParent)
    {
        std::vector<std::string> names;
        for (Canvas::XUINode *pChild = pParent->GetFirstChild(); pChild; pChild = pChild->GetNextSibling())
            names.push_back(pChild->GetName());
        return names;
    };

    Gem::TGemPtr<Canvas::XUINode> pA, pB, pChild;
    ASSERT_TRUE(Succeeded(pRoot->EmplaceChildNode("A", &pA)));
    ASSERT_TRUE(Succeeded(pRoot->EmplaceChildNode("B", &pB)));
    ASSERT_TRUE(Succeeded(pA->EmplaceChildNode("Child", &pChild)));
    ASSERT_TRUE(Succeeded(pChild->EmplaceChildNode("Grandchild", nullptr)));

    // Moving a node to another parent takes it, with its subtree, out of its old parent's children
    Gem::TGemPtr<Canvas::XUINode> pX, pY;
    ASSERT_TRUE(Succeeded(pA->EmplaceChildNode("Last", nullptr)));
    ASSERT_TRUE(Succeeded(pB->EmplaceChildNode("X", &pX)));
    ASSERT_TRUE(Succeeded(pChild->Move(pB)));
    EXPECT_EQ(pB.Get(), pChild->GetParent());
    EXPECT_EQ(std::vector<std::string>({ "Last" }), childNames(pA));
    EXPECT_EQ(std::vector<std::string>({ "X", "Child" }), childNames(pB));
    EXPECT_STREQ("Grandchild", pChild->GetFirstChild()->GetName());

    // Ordering among siblings, moving within a parent and from another
    ASSERT_TRUE(Succeeded(pB->EmplaceChildNode("Y", &pY)));
    ASSERT_TRUE(Succeeded(pY->Move(pB, pX)));
    EXPECT_EQ(std::vector<std::string>({ "Y", "X", "Child" }), childNames(pB));
    ASSERT_TRUE(Succeeded(pX->Move(pB, pX)));
    EXPECT_EQ(std::vector<std::string>({ "Y", "X", "Child" }), childNames(pB));
    ASSERT_TRUE(Succeeded(pY->Move(pB)));
    EXPECT_EQ(std::vector<std::string>({ "X", "Child", "Y" }), childNames(pB));
    ASSERT_TRUE(Succeeded(pX->Move(pB)));
    EXPECT_EQ(std::vector<std::string>({ "Child", "Y", "X" }), childNames(pB));
    ASSERT_TRUE(Succeeded(pA->GetFirstChild()->Move(pB, pChild)));
    EXPECT_EQ(std::vector<std::string>({ "Last", "Child", "Y", "X" }), childNames(pB));
    EXPECT_EQ(nullptr, pA->GetFirstChild());

    // A failed move leaves the node where it was
    EXPECT_EQ(Gem::Result::InvalidArg, pX->Move(pA, pY));
    EXPECT_EQ(Gem::Result::InvalidArg, pX->Move(nullptr, pY));
    EXPECT_EQ(Gem::Result::InvalidArg, pX->Move(pB, pRoot));
    EXPECT_EQ(Gem::Result::InvalidArg, pB->Move(pChild->GetFirstChild()));
    EXPECT_EQ(Gem::Result::InvalidArg, pB->Move(pChild, pChild->GetFirstChild()));
    EXPECT_EQ(pRoot, pB->GetParent());
    EXPECT_EQ(std::vector<std::string>({ "Last", "Child", "Y", "X" }), childNames(pB));

    // A UI graph's root node does not move, and a node moves only within its own UI graph
    Gem::TGemPtr<Canvas::XUIGraph> pOtherGraph;
    ASSERT_TRUE(Succeeded(CreateTestUIGraph(pEngine, &pOtherGraph)));
    Gem::TGemPtr<Canvas::XUINode> pOther;
    ASSERT_TRUE(Succeeded(pOtherGraph->GetRootNode()->EmplaceChildNode("Other", &pOther)));
    EXPECT_EQ(Gem::Result::InvalidArg, pRoot->Move(nullptr));
    EXPECT_EQ(Gem::Result::InvalidArg, pRoot->Move(pOther));
    EXPECT_EQ(Gem::Result::InvalidArg, pOther->Move(pB));
    EXPECT_EQ(Gem::Result::InvalidArg, pOther->Move(pB, pX));
    EXPECT_EQ(Gem::Result::InvalidArg, pX->Move(pOtherGraph->GetRootNode(), pOther));
    EXPECT_EQ(pOtherGraph->GetRootNode(), pOther->GetParent());

    // A node stays in a tree of its UI graph
    EXPECT_EQ(Gem::Result::InvalidArg, pChild->Move(nullptr));
    EXPECT_EQ(pB.Get(), pChild->GetParent());
}

namespace
{
// A handler on a UI node that records the name of each node a Removed event that reaches it is
// raised on, and runs onRemoved after recording it.
struct UIRemovalRecorder
{
    std::vector<std::string> removed;
    std::function<void()> onRemoved;
    Gem::TGemPtr<Canvas::XEventHandler> pHandler;

    Gem::Result Listen(Canvas::XUINode *pNode)
    {
        return Canvas::AddHandler<Canvas::RemovedEvent>(pNode,
            [this](const Canvas::Event &event, Canvas::EventState &, const Canvas::RemovedEvent &)
            {
                Gem::TGemPtr<Canvas::XUINode> pSource;
                EXPECT_TRUE(Succeeded(event.pSource->QueryInterface(&pSource)));
                removed.push_back(pSource ? pSource->GetName() : "");
                if (onRemoved)
                    onRemoved();
            }, &pHandler);
    }
};

// Makes a node named name as the last child of pParent, which retains it, and returns a weak
// pointer to it.
Canvas::XUINode *EmplaceUINode(Canvas::XUINode *pParent, const char *name)
{
    Gem::TGemPtr<Canvas::XUINode> pNode;
    EXPECT_TRUE(Succeeded(pParent->EmplaceChildNode(name, &pNode)));
    return pNode;
}
} // anonymous namespace

// Removing a UI node queues it, with its subtree: it stays in its place until the next update
// raises Removed on it, which bubbles, and deletes it.
TEST(CanvasInterfacesTest, UINodeRemoval)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    Gem::TGemPtr<Canvas::XUIGraph> pGraph;
    ASSERT_TRUE(Succeeded(CreateTestUIGraph(pEngine, &pGraph)));
    Canvas::XUINode *pRoot = pGraph->GetRootNode();
    UIRemovalRecorder listener;
    ASSERT_TRUE(Succeeded(listener.Listen(pRoot)));

    // The app keeps weak pointers to the nodes, valid until the graph deletes them
    Canvas::XUINode *pMenu = EmplaceUINode(pRoot, "Menu");
    Canvas::XUINode *pButton = EmplaceUINode(pMenu, "Button");
    Canvas::XUINode *pStatus = EmplaceUINode(pRoot, "Status");
    Gem::TGemPtr<Canvas::XUITextElement> pLabel;
    ASSERT_TRUE(Succeeded(pButton->EmplaceUITextElement("Label", &pLabel)));

    // A graph's root node is not removed
    EXPECT_EQ(Gem::Result::InvalidArg, pRoot->Remove());

    // A queued node stays in its place, and removing it, or a node in its subtree, again
    // changes nothing
    ASSERT_TRUE(Succeeded(pMenu->Remove()));
    EXPECT_EQ(pRoot, pMenu->GetParent());
    EXPECT_EQ(pMenu, pButton->GetParent());
    EXPECT_EQ(pButton, pLabel->GetAttachedNode());
    EXPECT_TRUE(Succeeded(pMenu->Remove()));
    EXPECT_TRUE(Succeeded(pButton->Remove()));
    EXPECT_TRUE(listener.removed.empty());

    // The next update announces the top of what is deleted, and deletes it with its subtree
    ASSERT_TRUE(Succeeded(pGraph->Update()));
    EXPECT_EQ(std::vector<std::string>({ "Menu" }), listener.removed);
    pMenu = pButton = nullptr;
    EXPECT_EQ(pStatus, pRoot->GetFirstChild());
    EXPECT_EQ(nullptr, pStatus->GetNextSibling());
    EXPECT_EQ(nullptr, pLabel->GetAttachedNode());
    ASSERT_TRUE(Succeeded(pGraph->Update()));
    EXPECT_EQ(1u, listener.removed.size());
}

// What a Removed handler queues is announced and deleted by the same update, and the handler
// may not update the graph.
TEST(CanvasInterfacesTest, UINodeRemovalFromHandlers)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    Gem::TGemPtr<Canvas::XUIGraph> pGraph;
    ASSERT_TRUE(Succeeded(CreateTestUIGraph(pEngine, &pGraph)));
    Canvas::XUINode *pRoot = pGraph->GetRootNode();
    UIRemovalRecorder listener;
    ASSERT_TRUE(Succeeded(listener.Listen(pRoot)));

    Canvas::XUINode *pDialog = EmplaceUINode(pRoot, "Dialog");
    Canvas::XUINode *pTooltip = EmplaceUINode(pRoot, "Tooltip");

    Gem::Result nested = Gem::Result::Success;
    listener.onRemoved = [&]
    {
        if (listener.removed.back() == "Dialog")
        {
            nested = pGraph->Update();
            EXPECT_TRUE(Succeeded(pTooltip->Remove()));
        }
    };
    ASSERT_TRUE(Succeeded(pDialog->Remove()));
    ASSERT_TRUE(Succeeded(pGraph->Update()));
    EXPECT_EQ(Gem::Result::Unavailable, nested);
    EXPECT_EQ(std::vector<std::string>({ "Dialog", "Tooltip" }), listener.removed);
    EXPECT_EQ(nullptr, pRoot->GetFirstChild());
}

// A node moved out of a queued subtree stays queued, and is announced as the top of what is
// deleted; a node moved into a queued subtree is deleted with it.
TEST(CanvasInterfacesTest, UINodeRemovalAndMoves)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    Gem::TGemPtr<Canvas::XUIGraph> pGraph;
    ASSERT_TRUE(Succeeded(CreateTestUIGraph(pEngine, &pGraph)));
    Canvas::XUINode *pRoot = pGraph->GetRootNode();
    UIRemovalRecorder listener;
    ASSERT_TRUE(Succeeded(listener.Listen(pRoot)));

    Canvas::XUINode *pPanel = EmplaceUINode(pRoot, "Panel");
    Canvas::XUINode *pKeeper = EmplaceUINode(pPanel, "Keeper");
    Canvas::XUINode *pJoiner = EmplaceUINode(pRoot, "Joiner");
    Canvas::XUINode *pStayer = EmplaceUINode(pRoot, "Stayer");

    ASSERT_TRUE(Succeeded(pPanel->Remove()));
    ASSERT_TRUE(Succeeded(pKeeper->Move(pStayer)));
    EXPECT_TRUE(Succeeded(pKeeper->Remove()));
    ASSERT_TRUE(Succeeded(pJoiner->Move(pPanel)));
    ASSERT_TRUE(Succeeded(pGraph->Update()));
    EXPECT_EQ(std::vector<std::string>({ "Panel", "Keeper" }), listener.removed);
    EXPECT_EQ(pStayer, pRoot->GetFirstChild());
    EXPECT_EQ(nullptr, pStayer->GetFirstChild());
    EXPECT_EQ(nullptr, pStayer->GetNextSibling());
}

// Destroying a UI graph deletes its nodes, queued or not, and raises no events.
TEST(CanvasInterfacesTest, UIGraphDestructionDeletesNodes)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    UIRemovalRecorder listener;
    Gem::TGemPtr<Canvas::XUITextElement> pText, pQueuedText;
    {
        Gem::TGemPtr<Canvas::XGameSession> pSession;
        ASSERT_TRUE(Succeeded(pEngine->EmplaceGameSession("Game", &pSession)));
        Gem::TGemPtr<Canvas::XUIGraph> pGraph;
        ASSERT_TRUE(Succeeded(pSession->EmplaceUIGraph(&pGraph)));
        ASSERT_TRUE(Succeeded(listener.Listen(pGraph->GetRootNode())));
        Canvas::XUINode *pNode = EmplaceUINode(pGraph->GetRootNode(), "Node");
        ASSERT_TRUE(Succeeded(pNode->EmplaceUITextElement("Text", &pText)));
        Canvas::XUINode *pQueued = EmplaceUINode(pGraph->GetRootNode(), "Queued");
        ASSERT_TRUE(Succeeded(pQueued->EmplaceUITextElement("Text", &pQueuedText)));
        ASSERT_TRUE(Succeeded(pQueued->Remove()));
        ASSERT_TRUE(Succeeded(pSession->RemoveUIGraph(pGraph)));
    }

    EXPECT_TRUE(listener.removed.empty());
    EXPECT_EQ(nullptr, pText->GetAttachedNode());
    EXPECT_EQ(nullptr, pQueuedText->GetAttachedNode());
}

TEST(CanvasInterfacesTest, UINodeBoxProperties)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    Gem::TGemPtr<Canvas::XUIGraph> pGraph;
    ASSERT_TRUE(Succeeded(CreateTestUIGraph(pEngine, &pGraph)));
    Gem::TGemPtr<Canvas::XUINode> pNode;
    ASSERT_TRUE(Succeeded(pGraph->GetRootNode()->EmplaceChildNode(nullptr, &pNode)));

    // A new node's box draws nothing
    EXPECT_EQ(0.0f, pNode->GetSize().X);
    EXPECT_EQ(0.0f, pNode->GetSize().Y);
    EXPECT_EQ(0.0f, pNode->GetBackgroundColor().RGBA[3]);
    EXPECT_EQ(0.0f, pNode->GetBorderWidths().Left);
    EXPECT_EQ(0.0f, pNode->GetBorderColors().Bottom.RGBA[3]);
    EXPECT_EQ(0.0f, pNode->GetCornerRadii().TopRight);
    EXPECT_EQ(1.0f, pNode->GetOpacity());

    pNode->SetSize(Canvas::Math::FloatVector2(30.0f, 40.0f));
    pNode->SetBackgroundColor(Canvas::UIColor{ 0.1f, 0.2f, 0.3f, 0.4f });
    pNode->SetBorderWidths({ 1.0f, 2.0f, 3.0f, 4.0f });
    Canvas::UIBorderColors colors;
    colors.Left = Canvas::UIColor{ 1.0f, 0.0f, 0.0f, 1.0f };
    colors.Bottom = Canvas::UIColor{ 0.0f, 0.0f, 1.0f, 0.5f };
    pNode->SetBorderColors(colors);
    pNode->SetCornerRadii({ 5.0f, 6.0f, 7.0f, 8.0f });
    pNode->SetOpacity(0.25f);

    EXPECT_EQ(30.0f, pNode->GetSize().X);
    EXPECT_EQ(40.0f, pNode->GetSize().Y);
    EXPECT_EQ(0.3f, pNode->GetBackgroundColor().RGBA[2]);
    EXPECT_EQ(2.0f, pNode->GetBorderWidths().Top);
    EXPECT_EQ(4.0f, pNode->GetBorderWidths().Bottom);
    EXPECT_EQ(1.0f, pNode->GetBorderColors().Left.RGBA[0]);
    EXPECT_EQ(0.5f, pNode->GetBorderColors().Bottom.RGBA[3]);
    EXPECT_EQ(7.0f, pNode->GetCornerRadii().BottomRight);
    EXPECT_EQ(8.0f, pNode->GetCornerRadii().BottomLeft);
    EXPECT_EQ(0.25f, pNode->GetOpacity());

    // Opacity is clamped to [0, 1], and NaN is 0
    pNode->SetOpacity(2.0f);
    EXPECT_EQ(1.0f, pNode->GetOpacity());
    pNode->SetOpacity(-1.0f);
    EXPECT_EQ(0.0f, pNode->GetOpacity());
    pNode->SetOpacity(std::numeric_limits<float>::quiet_NaN());
    EXPECT_EQ(0.0f, pNode->GetOpacity());
}

TEST(CanvasInterfacesTest, DeviceCreatesOnlyTexturesOfFormatsItHas)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    // A 10-bit color format makes a texture of that format
    Gem::TGemPtr<Canvas::XGfxTexture> pTexture;
    ASSERT_TRUE(Succeeded(pDevice->CreateTexture(Canvas::GfxTextureDesc::TextureDesc2D(
        Canvas::GfxFormat::R10G10B10A2_UNorm, 4, 4, Canvas::GfxTextureFlags::RenderTarget, 1), nullptr, &pTexture)));
    EXPECT_EQ(Canvas::GfxFormat::R10G10B10A2_UNorm, pTexture->GetDesc().Format);

    // A format the backend has no texture format for is rejected, with no texture
    for (Canvas::GfxFormat format : { Canvas::GfxFormat::Unknown, Canvas::GfxFormat::R8G8B8_UNorm, Canvas::GfxFormat::R8G8B8_Int })
    {
        Gem::TGemPtr<Canvas::XGfxTexture> pRejected;
        EXPECT_EQ(Gem::Result::InvalidArg, pDevice->CreateTexture(Canvas::GfxTextureDesc::TextureDesc2D(
            format, 4, 4, Canvas::GfxTextureFlags::ShaderResource, 1), nullptr, &pRejected));
        EXPECT_EQ(nullptr, pRejected.Get());
    }
}

TEST(CanvasInterfacesTest, DeviceFactoriesNameTheirObjects)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    // Each factory names the object it creates, or gives it no name
    Gem::TGemPtr<Canvas::XGfxTexture> pTexture, pUnnamedTexture;
    const Canvas::GfxTextureDesc textureDesc = Canvas::GfxTextureDesc::TextureDesc2D(
        Canvas::GfxFormat::R8G8B8A8_UNorm, 4, 4, Canvas::GfxTextureFlags::ShaderResource, 1);
    ASSERT_TRUE(Succeeded(pDevice->CreateTexture(textureDesc, "Brick", &pTexture)));
    ASSERT_TRUE(Succeeded(pDevice->CreateTexture(textureDesc, nullptr, &pUnnamedTexture)));
    EXPECT_STREQ("Brick", pTexture->GetName());
    EXPECT_EQ(nullptr, pUnnamedTexture->GetName());

    Gem::TGemPtr<Canvas::XGfxMaterial> pMaterial, pUnnamedMaterial;
    ASSERT_TRUE(Succeeded(pDevice->CreateMaterial("Glass", &pMaterial)));
    ASSERT_TRUE(Succeeded(pDevice->CreateMaterial(nullptr, &pUnnamedMaterial)));
    EXPECT_STREQ("Glass", pMaterial->GetName());
    EXPECT_EQ(nullptr, pUnnamedMaterial->GetName());

    Gem::TGemPtr<Canvas::XGfxBuffer> pBuffer, pUnnamedBuffer;
    ASSERT_TRUE(Succeeded(pDevice->CreateBuffer(256, Canvas::GfxMemoryUsage::DeviceLocal, "Particles", &pBuffer)));
    ASSERT_TRUE(Succeeded(pDevice->CreateBuffer(256, Canvas::GfxMemoryUsage::HostWrite, nullptr, &pUnnamedBuffer)));
    EXPECT_STREQ("Particles", pBuffer->GetName());
    EXPECT_EQ(nullptr, pUnnamedBuffer->GetName());

    const Canvas::Math::FloatVector4 positions[] = { {0, 0, 0, 1}, {1, 0, 0, 1}, {0, 1, 0, 1} };
    const Canvas::Math::FloatVector4 normals[] = { {0, 0, 1, 0}, {0, 0, 1, 0}, {0, 0, 1, 0} };
    const Canvas::MeshDataGroupDesc group = Canvas::MeshDataGroupDesc::PositionsAndNormals(3, positions, normals);
    Gem::TGemPtr<Canvas::XGfxMeshData> pMesh, pUnnamedMesh;
    ASSERT_TRUE(Succeeded(pDevice->CreateMeshData(Canvas::MeshDataDesc::OneGroup(group), "Walls", &pMesh)));
    ASSERT_TRUE(Succeeded(pDevice->CreateMeshData(Canvas::MeshDataDesc::OneGroup(group), nullptr, &pUnnamedMesh)));
    EXPECT_STREQ("Walls", pMesh->GetName());
    EXPECT_EQ(nullptr, pUnnamedMesh->GetName());

    // SetName renames an object, or removes its name
    pTexture->SetName("Roof");
    EXPECT_STREQ("Roof", pTexture->GetName());
    pBuffer->SetName(nullptr);
    EXPECT_EQ(nullptr, pBuffer->GetName());
    pUnnamedMaterial->SetName("Iron");
    EXPECT_STREQ("Iron", pUnnamedMaterial->GetName());
}

TEST(CanvasInterfacesTest, DeviceHoldsItsRenderQueue)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    Canvas::XGfxRenderQueue *pQueue = pDevice->GetRenderQueue();
    ASSERT_NE(nullptr, pQueue);
    EXPECT_EQ(pQueue, pDevice->GetRenderQueue());

    // A swap chain needs a window of the backend's platform
    Canvas::NativeWindow window{};
    window.Kind = Canvas::NativeWindowKind::Win32;
    window.Win32.hWnd = nullptr;
    EXPECT_EQ(Gem::Result::BadPointer, pDevice->CreateSwapChain(window, true, nullptr, Canvas::GfxFormat::R8G8B8A8_UNorm, 2));
    Canvas::XGfxSwapChain *pSwapChain = reinterpret_cast<Canvas::XGfxSwapChain *>(uintptr_t(1));
    EXPECT_EQ(Gem::Result::InvalidArg, pDevice->CreateSwapChain(window, true, &pSwapChain, Canvas::GfxFormat::R8G8B8A8_UNorm, 2));
    EXPECT_EQ(nullptr, pSwapChain);
}

TEST(CanvasInterfacesTest, ExecuteFrameChecksUIDrawLists)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    Canvas::XGfxRenderQueue *pQueue = pDevice->GetRenderQueue();
    ASSERT_NE(nullptr, pQueue);

    Gem::TGemPtr<Canvas::XGfxTexture> pTexture;
    const Canvas::GfxTextureDesc desc = Canvas::GfxTextureDesc::TextureDesc2D(
        Canvas::GfxFormat::R8G8B8A8_UNorm, 64, 32, Canvas::GfxTextureFlags::ShaderResource, 1);
    ASSERT_TRUE(Succeeded(pDevice->CreateTexture(desc, nullptr, &pTexture)));
    const Canvas::GfxTextureDesc textureDesc = pTexture->GetDesc();
    EXPECT_EQ(Canvas::GfxFormat::R8G8B8A8_UNorm, textureDesc.Format);
    EXPECT_EQ(Canvas::GfxTextureDimension::Dimension2D, textureDesc.Dimension);
    EXPECT_EQ(Canvas::GfxTextureFlags::ShaderResource, textureDesc.Flags);
    EXPECT_EQ(64u, textureDesc.Width);
    EXPECT_EQ(32u, textureDesc.Height);
    EXPECT_EQ(1u, textureDesc.MipLevels);

    // A frame of one view of a render target, drawing one UI draw list
    Gem::TGemPtr<Canvas::XGfxTexture> pTarget;
    ASSERT_TRUE(Succeeded(pDevice->CreateTexture(Canvas::GfxTextureDesc::TextureDesc2D(
        Canvas::GfxFormat::R8G8B8A8_UNorm, 64, 32,
        Canvas::GfxTextureFlags::RenderTarget | Canvas::GfxTextureFlags::ShaderResource, 1), nullptr, &pTarget)));
    const Canvas::GfxViewContent content = { Canvas::GfxViewContentType::UIDrawList, 0 };
    Canvas::GfxFrameView view;
    view.View = { pTarget, {} };
    view.pContents = &content;
    view.ContentCount = 1;
    auto Execute = [&](const Canvas::GfxUIDrawList &drawList)
    {
        Canvas::GfxFrameDesc frame;
        frame.pViews = &view;
        frame.ViewCount = 1;
        frame.pUIDrawLists = &drawList;
        frame.UIDrawListCount = 1;
        return pQueue->ExecuteFrame(frame);
    };

    // Primitives drawn into no texture, or into a texture that is not the view's target
    Canvas::GfxUIBox box = {};
    box.Rect = { 0.0f, 0.0f, 8.0f, 8.0f };
    const Canvas::GfxUIPrimitive primitive = { Canvas::GfxUIPrimitiveType::Box, 0,
        { 0.0f, 0.0f, 64.0f, 32.0f }, 1.0f };
    Canvas::GfxUIDrawList boxList;
    boxList.pPrimitives = &primitive;
    boxList.PrimitiveCount = 1;
    boxList.pBoxes = &box;
    boxList.BoxCount = 1;
    EXPECT_EQ(Gem::Result::InvalidArg, Execute(boxList));
    boxList.pTarget = pTexture;
    EXPECT_EQ(Gem::Result::InvalidArg, Execute(boxList));
    boxList.pTarget = pTarget;
    EXPECT_EQ(Gem::Result::Success, Execute(boxList));

    std::vector<uint8_t> pixels(64 * 32 * 4);
    auto Submit = [&](uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t rowPitch)
    {
        Canvas::GfxUITextureWrite write = { pTexture, x, y, width, height, rowPitch, pixels.data() };
        Canvas::GfxUIDrawList drawList;
        drawList.pTextureWrites = &write;
        drawList.TextureWriteCount = 1;
        return Execute(drawList);
    };

    // Past the right or bottom edge
    EXPECT_EQ(Gem::Result::InvalidArg, Submit(60, 0, 8, 4, 8 * 4));
    EXPECT_EQ(Gem::Result::InvalidArg, Submit(0, 30, 8, 4, 8 * 4));
    // A row pitch shorter than a row of four-byte texels
    EXPECT_EQ(Gem::Result::InvalidArg, Submit(0, 0, 8, 4, 8 * 4 - 1));
    // The whole texture, with a tight row pitch
    EXPECT_EQ(Gem::Result::Success, Submit(0, 0, 64, 32, 64 * 4));
    // A pitch that overflows 32-bit alignment math; one row, so pData is read for one row only
    EXPECT_EQ(Gem::Result::Success, Submit(0, 0, 8, 1, UINT32_MAX));
}

// UploadTextureRegion writes a texture that no frame has used
TEST(CanvasInterfacesTest, UploadsWriteTexturesNoFrameHasUsed)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    Canvas::XGfxRenderQueue *pQueue = pDevice->GetRenderQueue();
    ASSERT_NE(nullptr, pQueue);

    Gem::TGemPtr<Canvas::XGfxTexture> pTarget;
    ASSERT_TRUE(Succeeded(pDevice->CreateTexture(Canvas::GfxTextureDesc::TextureDesc2D(
        Canvas::GfxFormat::R8G8B8A8_UNorm, 8, 8,
        Canvas::GfxTextureFlags::RenderTarget | Canvas::GfxTextureFlags::ShaderResource, 1), nullptr, &pTarget)));
    std::vector<uint8_t> pixels(8 * 8 * 4, 0x80);
    EXPECT_EQ(Gem::Result::Success, pDevice->UploadTextureRegion(pTarget, 0, 0, 0, 8, 8, pixels.data(), 8 * 4));

    // A frame that draws a box into it
    Canvas::GfxUIBox box = {};
    box.Rect = { 0.0f, 0.0f, 4.0f, 4.0f };
    const Canvas::GfxUIPrimitive primitive = { Canvas::GfxUIPrimitiveType::Box, 0,
        { 0.0f, 0.0f, 8.0f, 8.0f }, 1.0f };
    Canvas::GfxUIDrawList drawList;
    drawList.pTarget = pTarget;
    drawList.pPrimitives = &primitive;
    drawList.PrimitiveCount = 1;
    drawList.pBoxes = &box;
    drawList.BoxCount = 1;
    const Canvas::GfxViewContent content = { Canvas::GfxViewContentType::UIDrawList, 0 };
    Canvas::GfxFrameView view;
    view.View = { pTarget, {} };
    view.pContents = &content;
    view.ContentCount = 1;
    Canvas::GfxFrameDesc frame;
    frame.pViews = &view;
    frame.ViewCount = 1;
    frame.pUIDrawLists = &drawList;
    frame.UIDrawListCount = 1;
    ASSERT_EQ(Gem::Result::Success, pQueue->ExecuteFrame(frame));

    EXPECT_EQ(Gem::Result::InvalidArg, pDevice->UploadTextureRegion(pTarget, 0, 0, 0, 8, 8, pixels.data(), 8 * 4));
}

// A sealed texture keeps its contents: uploads, views, and UI texture writes into it are refused
TEST(CanvasInterfacesTest, SealedTexturesRefuseWrites)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    Canvas::XGfxRenderQueue *pQueue = pDevice->GetRenderQueue();
    ASSERT_NE(nullptr, pQueue);

    // A texture written in two pieces, then sealed, and sealed again
    Gem::TGemPtr<Canvas::XGfxTexture> pTexture;
    ASSERT_TRUE(Succeeded(pDevice->CreateTexture(Canvas::GfxTextureDesc::TextureDesc2D(
        Canvas::GfxFormat::R8G8B8A8_UNorm, 8, 8,
        Canvas::GfxTextureFlags::RenderTarget | Canvas::GfxTextureFlags::ShaderResource, 1), nullptr, &pTexture)));
    std::vector<uint8_t> pixels(8 * 8 * 4, 0x80);
    EXPECT_FALSE(pTexture->IsSealed());
    EXPECT_EQ(Gem::Result::Success, pDevice->UploadTextureRegion(pTexture, 0, 0, 0, 8, 4, pixels.data(), 8 * 4));
    EXPECT_EQ(Gem::Result::Success, pDevice->UploadTextureRegion(pTexture, 0, 0, 4, 8, 4, pixels.data(), 8 * 4));
    EXPECT_EQ(Gem::Result::Success, pTexture->Seal());
    EXPECT_TRUE(pTexture->IsSealed());
    EXPECT_EQ(Gem::Result::Success, pTexture->Seal());
    EXPECT_TRUE(pTexture->IsSealed());

    // An upload into it
    EXPECT_EQ(Gem::Result::InvalidArg, pDevice->UploadTextureRegion(pTexture, 0, 0, 0, 8, 8, pixels.data(), 8 * 4));

    // A view that targets it
    Canvas::GfxFrameView view;
    view.View = { pTexture, {} };
    Canvas::GfxFrameDesc frame;
    frame.pViews = &view;
    frame.ViewCount = 1;
    EXPECT_EQ(Gem::Result::InvalidArg, pQueue->ExecuteFrame(frame));

    // A UI texture write into it, in a view of an unsealed target
    Gem::TGemPtr<Canvas::XGfxTexture> pTarget;
    ASSERT_TRUE(Succeeded(pDevice->CreateTexture(Canvas::GfxTextureDesc::TextureDesc2D(
        Canvas::GfxFormat::R8G8B8A8_UNorm, 8, 8,
        Canvas::GfxTextureFlags::RenderTarget | Canvas::GfxTextureFlags::ShaderResource, 1), nullptr, &pTarget)));
    const Canvas::GfxViewContent content = { Canvas::GfxViewContentType::UIDrawList, 0 };
    view.View = { pTarget, {} };
    view.pContents = &content;
    view.ContentCount = 1;
    const Canvas::GfxUITextureWrite write = { pTexture, 0, 0, 8, 8, 8 * 4, pixels.data() };
    Canvas::GfxUIDrawList drawList;
    drawList.pTextureWrites = &write;
    drawList.TextureWriteCount = 1;
    frame.pUIDrawLists = &drawList;
    frame.UIDrawListCount = 1;
    EXPECT_EQ(Gem::Result::InvalidArg, pQueue->ExecuteFrame(frame));

    // The same frame with no write
    drawList.TextureWriteCount = 0;
    EXPECT_EQ(Gem::Result::Success, pQueue->ExecuteFrame(frame));
}

// A frame with two views side by side in one render target, each drawing a world and then a UI
// draw list, and the frames that fail the frame description's checks
TEST(CanvasInterfacesTest, ExecuteFrameViews)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    Canvas::XGfxRenderQueue *pQueue = pDevice->GetRenderQueue();
    ASSERT_NE(nullptr, pQueue);

    Gem::TGemPtr<Canvas::XGfxTexture> pTarget;
    ASSERT_TRUE(Succeeded(pDevice->CreateTexture(Canvas::GfxTextureDesc::TextureDesc2D(
        Canvas::GfxFormat::R8G8B8A8_UNorm, 128, 64,
        Canvas::GfxTextureFlags::RenderTarget | Canvas::GfxTextureFlags::ShaderResource, 1), nullptr, &pTarget)));
    Gem::TGemPtr<Canvas::XGfxTexture> pTexture;
    ASSERT_TRUE(Succeeded(pDevice->CreateTexture(Canvas::GfxTextureDesc::TextureDesc2D(
        Canvas::GfxFormat::R8G8B8A8_UNorm, 128, 64, Canvas::GfxTextureFlags::ShaderResource, 1), nullptr, &pTexture)));

    const Canvas::Math::FloatVector4 positions[] = {
        Canvas::Math::FloatVector4(0.0f, 0.0f, 0.0f, 1.0f),
        Canvas::Math::FloatVector4(1.0f, 0.0f, 0.0f, 1.0f),
        Canvas::Math::FloatVector4(0.0f, 1.0f, 0.0f, 1.0f),
    };
    const Canvas::Math::FloatVector4 normals[] = {
        Canvas::Math::FloatVector4(0.0f, 0.0f, 1.0f, 0.0f),
        Canvas::Math::FloatVector4(0.0f, 0.0f, 1.0f, 0.0f),
        Canvas::Math::FloatVector4(0.0f, 0.0f, 1.0f, 0.0f),
    };
    Gem::TGemPtr<Canvas::XGfxMeshData> pMeshData;
    ASSERT_TRUE(Succeeded(pDevice->CreateMeshData(
        Canvas::MeshDataDesc::OneGroup(Canvas::MeshDataGroupDesc::PositionsAndNormals(3, positions, normals)), nullptr, &pMeshData)));

    Canvas::GfxMeshItem mesh;
    mesh.pMeshData = pMeshData;
    mesh.World = Canvas::Math::FloatMatrix4x4::Identity();
    mesh.Bounds = Canvas::Math::AABB(
        Canvas::Math::FloatVector4(0.0f, 0.0f, 0.0f, 1.0f), Canvas::Math::FloatVector4(1.0f, 1.0f, 0.0f, 1.0f));

    // A point light, and a directional light that casts the mesh's shadow
    Canvas::GfxLightItem lights[2];
    lights[0].Type = Canvas::LightType::Point;
    lights[0].Color = Canvas::Math::FloatVector4(1.0f, 1.0f, 1.0f, 1.0f);
    lights[0].Intensity = 1.0f;
    lights[0].Position = Canvas::Math::FloatVector4(0.0f, 0.0f, 2.0f, 1.0f);
    lights[0].Range = 10.0f;
    lights[1].Type = Canvas::LightType::Directional;
    lights[1].Flags = Canvas::LightFlags::CastsShadows;
    lights[1].Color = Canvas::Math::FloatVector4(1.0f, 1.0f, 1.0f, 1.0f);
    lights[1].Intensity = 1.0f;
    lights[1].Direction = Canvas::Math::FloatVector4(0.0f, 0.0f, -1.0f, 0.0f);
    lights[1].ShadowResolution = 256;
    lights[1].FirstShadowCaster = 0;
    lights[1].ShadowCasterCount = 1;
    const uint32_t casters[] = { 0 };

    Canvas::GfxWorldDesc world;
    world.View = Canvas::Math::FloatMatrix4x4::Identity();
    world.Projection = Canvas::Math::PerspectiveReverseZ(1.0f, 1.0f, 0.1f, 100.0f);
    world.FovAngle = 1.0f;
    world.pMeshItems = &mesh;
    world.MeshItemCount = 1;
    world.pLightItems = lights;
    world.LightItemCount = 2;
    world.pShadowCasters = casters;
    world.ShadowCasterCount = 1;
    world.ShadowBounds = mesh.Bounds;

    // A box drawn into each view
    Canvas::GfxUIBox box = {};
    box.Rect = { 2.0f, 2.0f, 10.0f, 10.0f };
    const Canvas::GfxUIPrimitive primitive = { Canvas::GfxUIPrimitiveType::Box, 0,
        { 0.0f, 0.0f, 64.0f, 64.0f }, 1.0f };
    Canvas::GfxUIDrawList ui;
    ui.pTarget = pTarget;
    ui.pPrimitives = &primitive;
    ui.PrimitiveCount = 1;
    ui.pBoxes = &box;
    ui.BoxCount = 1;

    const Canvas::GfxViewContent contents[] = {
        { Canvas::GfxViewContentType::World, 0 },
        { Canvas::GfxViewContentType::UIDrawList, 0 },
    };
    Canvas::GfxFrameView views[2];
    views[0].View = { pTarget, { 0, 0, 64, 64 } };
    views[0].pContents = contents;
    views[0].ContentCount = 2;
    views[1].View = { pTarget, { 64, 0, 128, 64 } };
    views[1].pContents = contents;
    views[1].ContentCount = 2;

    Canvas::GfxFrameDesc frame;
    frame.pViews = views;
    frame.ViewCount = 2;
    frame.pWorlds = &world;
    frame.WorldCount = 1;
    frame.pUIDrawLists = &ui;
    frame.UIDrawListCount = 1;
    EXPECT_EQ(Gem::Result::Success, pQueue->ExecuteFrame(frame));

    // An empty frame, and one view of the whole target
    EXPECT_EQ(Gem::Result::Success, pQueue->ExecuteFrame(Canvas::GfxFrameDesc{}));
    views[0].View.Rect = {};
    frame.ViewCount = 1;
    EXPECT_EQ(Gem::Result::Success, pQueue->ExecuteFrame(frame));
    views[0].View.Rect = { 0, 0, 64, 64 };
    frame.ViewCount = 2;

    // A mesh item that only casts the directional light's shadow
    mesh.Flags = Canvas::GfxMeshItemFlags::ShadowsOnly;
    EXPECT_EQ(Gem::Result::Success, pQueue->ExecuteFrame(frame));
    mesh.Flags = Canvas::GfxMeshItemFlags::None;

    // Each check, then the frame restored
    auto Expect = [&](Gem::Result expected, const char *what)
    {
        EXPECT_EQ(expected, pQueue->ExecuteFrame(frame)) << what;
    };

    frame.pViews = nullptr;
    Expect(Gem::Result::BadPointer, "views missing");
    frame.pViews = views;

    // A target, mesh data, material, background texture, or UI texture of another device
    {
        Gem::TGemPtr<Canvas::XGfxDevice> pOtherDevice;
        CreateTestDevice(pEngine, "OtherDevice", pOtherDevice);
        ASSERT_NE(nullptr, pOtherDevice.Get());
        Gem::TGemPtr<Canvas::XGfxTexture> pOtherTarget;
        ASSERT_TRUE(Succeeded(pOtherDevice->CreateTexture(Canvas::GfxTextureDesc::TextureDesc2D(
            Canvas::GfxFormat::R8G8B8A8_UNorm, 128, 64, Canvas::GfxTextureFlags::RenderTarget, 1), nullptr, &pOtherTarget)));
        views[1].View.pTarget = pOtherTarget;
        Expect(Gem::Result::InvalidArg, "target of another device");
        views[1].View.pTarget = pTarget;

        Gem::TGemPtr<Canvas::XGfxMeshData> pOtherMeshData;
        ASSERT_TRUE(Succeeded(pOtherDevice->CreateMeshData(
            Canvas::MeshDataDesc::OneGroup(Canvas::MeshDataGroupDesc::PositionsAndNormals(3, positions, normals)), nullptr, &pOtherMeshData)));
        mesh.pMeshData = pOtherMeshData;
        Expect(Gem::Result::InvalidArg, "mesh data of another device");
        mesh.pMeshData = pMeshData;

        Gem::TGemPtr<Canvas::XGfxMaterial> pOtherMaterial;
        ASSERT_TRUE(Succeeded(pOtherDevice->CreateMaterial(nullptr, &pOtherMaterial)));
        mesh.pMaterial = pOtherMaterial;
        Expect(Gem::Result::InvalidArg, "material of another device");
        mesh.pMaterial = nullptr;

        world.Background.pMoonTexture = pOtherTarget;
        Expect(Gem::Result::InvalidArg, "background texture of another device");
        world.Background.pMoonTexture = nullptr;

        std::vector<uint8_t> pixels(4 * 4 * 4);
        const Canvas::GfxUITextureWrite write = { pOtherTarget, 0, 0, 4, 4, 4 * 4, pixels.data() };
        ui.pTextureWrites = &write;
        ui.TextureWriteCount = 1;
        Expect(Gem::Result::InvalidArg, "texture write to a texture of another device");
        ui.pTextureWrites = nullptr;
        ui.TextureWriteCount = 0;
    }

    // Projections other than reverse-Z perspective with finite clip distances
    {
        const Canvas::Math::FloatMatrix4x4 projection = world.Projection;
        world.Projection = Canvas::Math::FloatMatrix4x4::Identity();
        Expect(Gem::Result::InvalidArg, "identity projection");
        world.Projection = Canvas::Math::PerspectiveForwardZ(1.0f, 1.0f, 0.1f, 100.0f);
        Expect(Gem::Result::InvalidArg, "forward-Z projection");
        world.Projection = Canvas::Math::OrthoReverseZ(10.0f, 10.0f, 0.1f, 100.0f);
        Expect(Gem::Result::InvalidArg, "orthographic projection");
        world.Projection = projection;
        world.Projection[2][2] = 0.0f;
        world.Projection[3][2] = 0.1f;
        Expect(Gem::Result::InvalidArg, "infinite far clip");
        world.Projection = projection;
    }

    views[1].View.Rect = { 64, 0, 129, 64 };
    Expect(Gem::Result::InvalidArg, "rectangle past the target");
    views[1].View.Rect = { 64, 64, 128, 0 };
    Expect(Gem::Result::InvalidArg, "inverted rectangle");
    views[1].View.Rect = { 64, 0, 128, 64 };

    views[1].View.Rect = { 64, 0, 64, 64 };
    Expect(Gem::Result::InvalidArg, "rectangle with no pixels");
    views[1].View.Rect = { 64, 0, 128, 64 };

    Gem::TGemPtr<Canvas::XGfxTexture> pIntegerTarget;
    ASSERT_TRUE(Succeeded(pDevice->CreateTexture(Canvas::GfxTextureDesc::TextureDesc2D(
        Canvas::GfxFormat::R32_UInt, 128, 64, Canvas::GfxTextureFlags::RenderTarget, 1), nullptr, &pIntegerTarget)));
    views[1].View.pTarget = pIntegerTarget;
    views[1].ContentCount = 1;
    Expect(Gem::Result::InvalidArg, "target format that does not blend");
    views[1].ContentCount = 2;

    views[1].View.pTarget = pTexture;
    Expect(Gem::Result::InvalidArg, "target that is not a render target");
    views[1].View.pTarget = nullptr;
    Expect(Gem::Result::InvalidArg, "no target");
    views[1].View.pTarget = pTarget;

    const Canvas::GfxViewContent badWorld[] = { { Canvas::GfxViewContentType::World, 1 } };
    views[1].pContents = badWorld;
    views[1].ContentCount = 1;
    Expect(Gem::Result::InvalidArg, "world index out of range");
    const Canvas::GfxViewContent badUI[] = { { Canvas::GfxViewContentType::UIDrawList, 1 } };
    views[1].pContents = badUI;
    Expect(Gem::Result::InvalidArg, "UI draw list index out of range");
    views[1].pContents = contents;
    views[1].ContentCount = 2;

    ui.pTarget = pTexture;
    Expect(Gem::Result::InvalidArg, "UI draw list for another target");
    ui.pTarget = pTarget;

    mesh.MaterialGroup = 1;
    Expect(Gem::Result::InvalidArg, "material group out of range");
    mesh.MaterialGroup = 0;
    mesh.pMeshData = nullptr;
    Expect(Gem::Result::InvalidArg, "mesh item without mesh data");
    mesh.pMeshData = pMeshData;
    mesh.SkinBoneCount = 2;
    Expect(Gem::Result::BadPointer, "bone count without a skin palette");
    mesh.SkinBoneCount = 0;

    lights[1].ShadowCasterCount = 2;
    Expect(Gem::Result::InvalidArg, "light's casters past the caster list");
    lights[1].ShadowCasterCount = 1;
    const uint32_t badCasters[] = { 1 };
    world.pShadowCasters = badCasters;
    Expect(Gem::Result::InvalidArg, "caster index out of range");
    world.pShadowCasters = casters;

    // A skinned mesh whose vertices name bones 0 through 3 needs a palette of four or more
    const Canvas::Math::UIntVector4 boneIndices[] = {
        Canvas::Math::UIntVector4(0, 1, 0, 0),
        Canvas::Math::UIntVector4(2, 0, 0, 0),
        Canvas::Math::UIntVector4(0, 0, 0, 3),
    };
    const Canvas::Math::FloatVector4 boneWeights[] = {
        Canvas::Math::FloatVector4(0.5f, 0.5f, 0.0f, 0.0f),
        Canvas::Math::FloatVector4(1.0f, 0.0f, 0.0f, 0.0f),
        Canvas::Math::FloatVector4(1.0f, 0.0f, 0.0f, 0.0f),
    };
    Canvas::MeshDataGroupDesc skinnedGroup = Canvas::MeshDataGroupDesc::PositionsAndNormals(3, positions, normals);
    skinnedGroup.pBoneIndices = boneIndices;
    skinnedGroup.pBoneWeights = boneWeights;
    Gem::TGemPtr<Canvas::XGfxMeshData> pSkinnedMeshData;
    ASSERT_TRUE(Succeeded(pDevice->CreateMeshData(Canvas::MeshDataDesc::OneGroup(skinnedGroup), nullptr, &pSkinnedMeshData)));
    const Canvas::Math::FloatMatrix4x4 palette[4] = {
        Canvas::Math::FloatMatrix4x4::Identity(), Canvas::Math::FloatMatrix4x4::Identity(),
        Canvas::Math::FloatMatrix4x4::Identity(), Canvas::Math::FloatMatrix4x4::Identity() };
    mesh.pMeshData = pSkinnedMeshData;
    mesh.pSkinPalette = palette;
    mesh.SkinBoneCount = 3;
    Expect(Gem::Result::InvalidArg, "skin palette short of a bone index");
    mesh.SkinBoneCount = 4;
    EXPECT_EQ(Gem::Result::Success, pQueue->ExecuteFrame(frame)) << "skin palette covering every bone index";

    // The frame succeeds again after each failure
    mesh.pMeshData = pMeshData;
    mesh.pSkinPalette = nullptr;
    mesh.SkinBoneCount = 0;
    EXPECT_EQ(Gem::Result::Success, pQueue->ExecuteFrame(frame));

    // Frames that never present, with world views of alternating sizes, so the queue waits for
    // the GPU and reclaims what it finished with, and keeps its G-buffers
    for (uint32_t i = 0; i < 8; ++i)
    {
        views[0].View.Rect = (i % 2) ? Canvas::GfxRect{ 0, 0, 32, 16 } : Canvas::GfxRect{ 0, 0, 64, 64 };
        EXPECT_EQ(Gem::Result::Success, pQueue->ExecuteFrame(frame)) << "frame " << i;
    }

    EXPECT_EQ(Gem::Result::BadPointer, pQueue->Present(nullptr));
}

// Mesh data groups with indices: the indices CreateMeshData refuses, and frames drawing a quad of
// four vertices and six indices, with 16-bit and with 32-bit indices, the second with a material
// of its item's
TEST(CanvasInterfacesTest, IndexedMeshData)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    // A quad, and past it enough vertices to need 32-bit indices
    std::vector<Canvas::Math::FloatVector4> positions(0x10000, Canvas::Math::FloatVector4(0.0f, 0.0f, 0.0f, 1.0f));
    positions[1] = Canvas::Math::FloatVector4(1.0f, 0.0f, 0.0f, 1.0f);
    positions[2] = Canvas::Math::FloatVector4(1.0f, 1.0f, 0.0f, 1.0f);
    positions[3] = Canvas::Math::FloatVector4(0.0f, 1.0f, 0.0f, 1.0f);
    const std::vector<Canvas::Math::FloatVector4> normals(positions.size(), Canvas::Math::FloatVector4(0.0f, 0.0f, 1.0f, 0.0f));
    uint32_t indices[] = { 0, 1, 2, 0, 2, 3 };

    Canvas::MeshDataGroupDesc group = Canvas::MeshDataGroupDesc::PositionsAndNormals(4, positions.data(), normals.data());
    group.pIndices    = indices;
    group.IndexCount  = 6;
    const Canvas::MeshDataDesc desc = Canvas::MeshDataDesc::OneGroup(group);

    Gem::TGemPtr<Canvas::XGfxMeshData> pMeshData;
    group.pIndices = nullptr;
    EXPECT_EQ(Gem::Result::BadPointer, pDevice->CreateMeshData(desc, nullptr, &pMeshData));
    group.pIndices = indices;
    group.IndexCount = 5;
    EXPECT_EQ(Gem::Result::InvalidArg, pDevice->CreateMeshData(desc, nullptr, &pMeshData));
    group.IndexCount = 6;
    indices[5] = 4;
    EXPECT_EQ(Gem::Result::OutOfRange, pDevice->CreateMeshData(desc, nullptr, &pMeshData));
    EXPECT_EQ(nullptr, pMeshData.Get());
    indices[5] = 3;

    // Without indices, the vertices form whole triangles
    group.pIndices = nullptr;
    group.IndexCount = 0;
    EXPECT_EQ(Gem::Result::InvalidArg, pDevice->CreateMeshData(desc, nullptr, &pMeshData));
    group.pIndices = indices;
    group.IndexCount = 6;

    Gem::TGemPtr<Canvas::XGfxMeshData> pMesh16;
    ASSERT_TRUE(Succeeded(pDevice->CreateMeshData(desc, nullptr, &pMesh16)));
    group.VertexCount = static_cast<uint32_t>(positions.size());
    Gem::TGemPtr<Canvas::XGfxMeshData> pMesh32;
    ASSERT_TRUE(Succeeded(pDevice->CreateMeshData(desc, nullptr, &pMesh32)));

    Gem::TGemPtr<Canvas::XGfxTexture> pTarget;
    ASSERT_TRUE(Succeeded(pDevice->CreateTexture(Canvas::GfxTextureDesc::TextureDesc2D(
        Canvas::GfxFormat::R8G8B8A8_UNorm, 64, 64,
        Canvas::GfxTextureFlags::RenderTarget | Canvas::GfxTextureFlags::ShaderResource), nullptr, &pTarget)));

    Gem::TGemPtr<Canvas::XGfxMaterial> pMaterial;
    ASSERT_TRUE(Succeeded(pDevice->CreateMaterial(nullptr, &pMaterial)));
    pMaterial->SetBaseColorFactor(Canvas::Math::FloatVector4(1.0f, 0.0f, 0.0f, 1.0f));
    Canvas::GfxMeshItem meshes[2];
    meshes[0].pMeshData = pMesh16;
    meshes[1].pMeshData = pMesh32;
    meshes[1].pMaterial = pMaterial;
    for (Canvas::GfxMeshItem &mesh : meshes)
    {
        mesh.World = Canvas::Math::FloatMatrix4x4::Identity();
        mesh.Bounds = Canvas::Math::AABB(
            Canvas::Math::FloatVector4(0.0f, 0.0f, 0.0f, 1.0f), Canvas::Math::FloatVector4(1.0f, 1.0f, 0.0f, 1.0f));
    }
    Canvas::GfxWorldDesc world;
    world.View = Canvas::Math::FloatMatrix4x4::Identity();
    world.Projection = Canvas::Math::PerspectiveReverseZ(1.0f, 1.0f, 0.1f, 100.0f);
    world.FovAngle = 1.0f;
    world.pMeshItems = meshes;
    world.MeshItemCount = 2;

    const Canvas::GfxViewContent content = { Canvas::GfxViewContentType::World, 0 };
    Canvas::GfxFrameView view;
    view.View = { pTarget, {} };
    view.pContents = &content;
    view.ContentCount = 1;
    Canvas::GfxFrameDesc frame;
    frame.pViews = &view;
    frame.ViewCount = 1;
    frame.pWorlds = &world;
    frame.WorldCount = 1;
    for (uint32_t i = 0; i < 2; ++i)
        EXPECT_EQ(Gem::Result::Success, pDevice->GetRenderQueue()->ExecuteFrame(frame)) << "frame " << i;
}

TEST(CanvasInterfacesTest, UIGraphDrawOrder)
{
    RendererFixture f;
    f.Create();
    auto pTarget = f.MakeTarget(640, 480);

    Gem::TGemPtr<Canvas::XUIGraph> pGraph;
    ASSERT_TRUE(Succeeded(CreateTestUIGraph(f.pEngine, &pGraph)));

    // root -> A -> A1, A2 -> A2a; root -> B (no content) -> B1; root -> C
    Gem::TGemPtr<Canvas::XUINode> pA, pA1, pA2, pA2a, pB, pB1, pC;
    ASSERT_TRUE(Succeeded(pGraph->GetRootNode()->EmplaceChildNode(nullptr, &pA)));
    ASSERT_TRUE(Succeeded(pA->EmplaceChildNode(nullptr, &pA1)));
    ASSERT_TRUE(Succeeded(pA->EmplaceChildNode(nullptr, &pA2)));
    ASSERT_TRUE(Succeeded(pA2->EmplaceChildNode(nullptr, &pA2a)));
    ASSERT_TRUE(Succeeded(pGraph->GetRootNode()->EmplaceChildNode(nullptr, &pB)));
    ASSERT_TRUE(Succeeded(pB->EmplaceChildNode(nullptr, &pB1)));
    ASSERT_TRUE(Succeeded(pGraph->GetRootNode()->EmplaceChildNode(nullptr, &pC)));
    pA->SetLocalPosition(Canvas::Math::FloatVector2(100.0f, 50.0f));
    pA2->SetLocalPosition(Canvas::Math::FloatVector2(1.0f, 2.0f));

    // Each box's background's red channel is its place in draw order; B has no box
    float order = 0.0f;
    for (Canvas::XUINode *pNode : {pA.Get(), pA1.Get(), pA2.Get(), pA2a.Get(), pB1.Get(), pC.Get()})
    {
        pNode->SetSize(Canvas::Math::FloatVector2(10.0f, 20.0f));
        pNode->SetBackgroundColor(Canvas::UIColor{ order++, 0.0f, 0.0f, 1.0f });
    }

    // A graph not yet updated has an empty draw list
    ASSERT_TRUE(Succeeded(RenderUIGraphFrame(f, pGraph, pTarget)));
    EXPECT_TRUE(LastDrawList(f).Primitives.empty());

    // A node before its children, siblings in order, drawn into the view's target
    ASSERT_TRUE(Succeeded(pGraph->Update()));
    ASSERT_TRUE(Succeeded(RenderUIGraphFrame(f, pGraph, pTarget)));
    const RecordedDrawList &drawList = LastDrawList(f);
    EXPECT_EQ(pTarget.Get(), drawList.pTarget);
    ASSERT_EQ(6u, drawList.Primitives.size());
    for (uint32_t i = 0; i < 6; ++i)
    {
        const Canvas::GfxUIPrimitive &primitive = drawList.Primitives[i];
        ASSERT_EQ(Canvas::GfxUIPrimitiveType::Box, primitive.Type);
        ASSERT_LT(primitive.Index, drawList.Boxes.size());
        EXPECT_EQ(static_cast<float>(i), drawList.Boxes[primitive.Index].FillColor.RGBA[0]);
        EXPECT_EQ(1.0f, primitive.Opacity);
    }

    // A box lies at its node's global position
    const Canvas::GfxUIRect &a2a = drawList.Boxes[drawList.Primitives[3].Index].Rect;
    EXPECT_EQ(101.0f, a2a.Left);
    EXPECT_EQ(52.0f, a2a.Top);
    EXPECT_EQ(111.0f, a2a.Right);
    EXPECT_EQ(72.0f, a2a.Bottom);
    EXPECT_TRUE(drawList.TextureWrites.empty());
}

TEST(CanvasInterfacesTest, UIGraphNodeBoxes)
{
    RendererFixture f;
    f.Create();
    auto pTarget = f.MakeTarget(640, 480);

    Gem::TGemPtr<Canvas::XUIGraph> pGraph;
    ASSERT_TRUE(Succeeded(CreateTestUIGraph(f.pEngine, &pGraph)));

    // root -> P -> C; root -> Empty, Unseen, Invisible; root -> Faded -> FadedChild
    Gem::TGemPtr<Canvas::XUINode> pP, pC, pEmpty, pUnseen, pInvisible, pFaded, pFadedChild;
    ASSERT_TRUE(Succeeded(pGraph->GetRootNode()->EmplaceChildNode(nullptr, &pP)));
    ASSERT_TRUE(Succeeded(pP->EmplaceChildNode(nullptr, &pC)));
    ASSERT_TRUE(Succeeded(pGraph->GetRootNode()->EmplaceChildNode(nullptr, &pEmpty)));
    ASSERT_TRUE(Succeeded(pGraph->GetRootNode()->EmplaceChildNode(nullptr, &pUnseen)));
    ASSERT_TRUE(Succeeded(pGraph->GetRootNode()->EmplaceChildNode(nullptr, &pInvisible)));
    ASSERT_TRUE(Succeeded(pGraph->GetRootNode()->EmplaceChildNode(nullptr, &pFaded)));
    ASSERT_TRUE(Succeeded(pFaded->EmplaceChildNode(nullptr, &pFadedChild)));

    pP->SetLocalPosition(Canvas::Math::FloatVector2(10.0f, 20.0f));
    pP->SetSize(Canvas::Math::FloatVector2(100.0f, 50.0f));
    pP->SetBackgroundColor(Canvas::UIColor{ 0.1f, 0.2f, 0.3f, 0.4f });
    pP->SetBorderWidths({ 1.0f, 2.0f, 3.0f, 4.0f });
    Canvas::UIBorderColors colors;
    colors.Left = Canvas::UIColor{ 1.0f, 0.0f, 0.0f, 1.0f };
    colors.Top = Canvas::UIColor{ 0.0f, 1.0f, 0.0f, 1.0f };
    colors.Right = Canvas::UIColor{ 0.0f, 0.0f, 1.0f, 1.0f };
    colors.Bottom = Canvas::UIColor{ 1.0f, 1.0f, 0.0f, 0.5f };
    pP->SetBorderColors(colors);
    pP->SetCornerRadii({ 5.0f, 6.0f, 7.0f, 8.0f });
    pP->SetOpacity(0.5f);

    pC->SetLocalPosition(Canvas::Math::FloatVector2(5.0f, 5.0f));
    pC->SetSize(Canvas::Math::FloatVector2(10.0f, 10.0f));
    pC->SetBackgroundColor(Canvas::UIColor{ 1.0f, 1.0f, 1.0f, 1.0f });
    pC->SetOpacity(0.5f);

    // A box with no area, or with nothing that shows, adds no primitive
    pEmpty->SetSize(Canvas::Math::FloatVector2(0.0f, 10.0f));
    pEmpty->SetBackgroundColor(Canvas::UIColor{ 1.0f, 1.0f, 1.0f, 1.0f });
    pUnseen->SetSize(Canvas::Math::FloatVector2(10.0f, 10.0f));
    pUnseen->SetBorderWidths({ 1.0f, 1.0f, 1.0f, 1.0f });
    pInvisible->SetSize(Canvas::Math::FloatVector2(10.0f, 10.0f));
    pInvisible->SetBorderColor(Canvas::UIColor{ 1.0f, 1.0f, 1.0f, 1.0f });

    // A node with no opacity draws nothing, nor does its subtree
    for (Canvas::XUINode *pNode : {pFaded.Get(), pFadedChild.Get()})
    {
        pNode->SetSize(Canvas::Math::FloatVector2(10.0f, 10.0f));
        pNode->SetBackgroundColor(Canvas::UIColor{ 1.0f, 1.0f, 1.0f, 1.0f });
    }
    pFaded->SetOpacity(0.0f);

    ASSERT_TRUE(Succeeded(pGraph->Update()));
    ASSERT_TRUE(Succeeded(RenderUIGraphFrame(f, pGraph, pTarget)));
    const RecordedDrawList &drawList = LastDrawList(f);

    // P's box, then C's, each at the product of its node's and its ancestors' opacities
    ASSERT_EQ(2u, drawList.Primitives.size());
    for (const Canvas::GfxUIPrimitive &primitive : drawList.Primitives)
    {
        ASSERT_EQ(Canvas::GfxUIPrimitiveType::Box, primitive.Type);
        ASSERT_LT(primitive.Index, drawList.Boxes.size());
    }
    EXPECT_EQ(0.5f, drawList.Primitives[0].Opacity);
    EXPECT_EQ(0.25f, drawList.Primitives[1].Opacity);

    const Canvas::GfxUIBox &p = drawList.Boxes[drawList.Primitives[0].Index];
    EXPECT_EQ(10.0f, p.Rect.Left);
    EXPECT_EQ(20.0f, p.Rect.Top);
    EXPECT_EQ(110.0f, p.Rect.Right);
    EXPECT_EQ(70.0f, p.Rect.Bottom);
    EXPECT_EQ(0.4f, p.FillColor.RGBA[3]);
    EXPECT_EQ(1.0f, p.LeftBorder.Width);
    EXPECT_EQ(1.0f, p.LeftBorder.Color.RGBA[0]);
    EXPECT_EQ(2.0f, p.TopBorder.Width);
    EXPECT_EQ(1.0f, p.TopBorder.Color.RGBA[1]);
    EXPECT_EQ(3.0f, p.RightBorder.Width);
    EXPECT_EQ(1.0f, p.RightBorder.Color.RGBA[2]);
    EXPECT_EQ(4.0f, p.BottomBorder.Width);
    EXPECT_EQ(0.5f, p.BottomBorder.Color.RGBA[3]);
    EXPECT_EQ(5.0f, p.CornerRadii.TopLeft);
    EXPECT_EQ(6.0f, p.CornerRadii.TopRight);
    EXPECT_EQ(7.0f, p.CornerRadii.BottomRight);
    EXPECT_EQ(8.0f, p.CornerRadii.BottomLeft);

    const Canvas::GfxUIBox &c = drawList.Boxes[drawList.Primitives[1].Index];
    EXPECT_EQ(15.0f, c.Rect.Left);
    EXPECT_EQ(25.0f, c.Rect.Top);
    EXPECT_EQ(25.0f, c.Rect.Right);
    EXPECT_EQ(35.0f, c.Rect.Bottom);
}

TEST(CanvasInterfacesTest, UINodeVisibilityProperties)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    Gem::TGemPtr<Canvas::XUIGraph> pGraph;
    ASSERT_TRUE(Succeeded(CreateTestUIGraph(pEngine, &pGraph)));
    Gem::TGemPtr<Canvas::XUINode> pNode;
    ASSERT_TRUE(Succeeded(pGraph->GetRootNode()->EmplaceChildNode(nullptr, &pNode)));

    // A new node is visible, hit-testable, unclipped, and in layer 0
    EXPECT_TRUE(pNode->IsVisible());
    EXPECT_FALSE(pNode->GetClipsContents());
    EXPECT_TRUE(pNode->IsHitTestable());
    EXPECT_EQ(0, pNode->GetLayer());

    pNode->SetVisible(false);
    pNode->SetClipsContents(true);
    pNode->SetHitTestable(false);
    pNode->SetLayer(INT32_MIN);
    EXPECT_FALSE(pNode->IsVisible());
    EXPECT_TRUE(pNode->GetClipsContents());
    EXPECT_FALSE(pNode->IsHitTestable());
    EXPECT_EQ(INT32_MIN, pNode->GetLayer());
}

TEST(CanvasInterfacesTest, UIGraphHiddenNodes)
{
    RendererFixture f;
    f.Create();
    auto pTarget = f.MakeTarget(640, 480);

    Gem::TGemPtr<Canvas::XUIGraph> pGraph;
    ASSERT_TRUE(Succeeded(CreateTestUIGraph(f.pEngine, &pGraph)));

    // root -> A -> A1, A2; root -> B.  Each box's red channel names its node.
    Gem::TGemPtr<Canvas::XUINode> pA, pA1, pA2, pB;
    ASSERT_TRUE(Succeeded(pGraph->GetRootNode()->EmplaceChildNode(nullptr, &pA)));
    ASSERT_TRUE(Succeeded(pA->EmplaceChildNode(nullptr, &pA1)));
    ASSERT_TRUE(Succeeded(pA->EmplaceChildNode(nullptr, &pA2)));
    ASSERT_TRUE(Succeeded(pGraph->GetRootNode()->EmplaceChildNode(nullptr, &pB)));
    float name = 0.0f;
    for (Canvas::XUINode *pNode : {pA.Get(), pA1.Get(), pA2.Get(), pB.Get()})
    {
        pNode->SetSize(Canvas::Math::FloatVector2(10.0f, 10.0f));
        pNode->SetBackgroundColor(Canvas::UIColor{ name++, 0.0f, 0.0f, 1.0f });
    }

    auto DrawnNames = [&]()
    {
        std::vector<float> names;
        EXPECT_TRUE(Succeeded(pGraph->Update()));
        EXPECT_TRUE(Succeeded(RenderUIGraphFrame(f, pGraph, pTarget)));
        const RecordedDrawList &drawList = LastDrawList(f);
        for (const Canvas::GfxUIPrimitive &primitive : drawList.Primitives)
            names.push_back(drawList.Boxes[primitive.Index].FillColor.RGBA[0]);
        return names;
    };

    // A hidden node draws nothing, nor does its subtree
    pA1->SetVisible(false);
    EXPECT_EQ((std::vector<float>{ 0.0f, 2.0f, 3.0f }), DrawnNames());
    pA->SetVisible(false);
    EXPECT_EQ((std::vector<float>{ 3.0f }), DrawnNames());

    // Showing a node again draws it and its visible descendants
    pA->SetVisible(true);
    EXPECT_EQ((std::vector<float>{ 0.0f, 2.0f, 3.0f }), DrawnNames());

    // A hidden root draws nothing
    pGraph->GetRootNode()->SetVisible(false);
    EXPECT_TRUE(DrawnNames().empty());
}

TEST(CanvasInterfacesTest, UIGraphLayers)
{
    RendererFixture f;
    f.Create();
    auto pTarget = f.MakeTarget(640, 480);

    Gem::TGemPtr<Canvas::XUIGraph> pGraph;
    ASSERT_TRUE(Succeeded(CreateTestUIGraph(f.pEngine, &pGraph)));

    // root -> N0 (layer 1) -> N0a (layer -5); root -> N1 (layer 0), N2 (layer -1), N3 (layer 0).
    // Each box's red channel names its node, N0a being 4.
    Gem::TGemPtr<Canvas::XUINode> pN0, pN1, pN2, pN3, pN0a;
    ASSERT_TRUE(Succeeded(pGraph->GetRootNode()->EmplaceChildNode(nullptr, &pN0)));
    ASSERT_TRUE(Succeeded(pGraph->GetRootNode()->EmplaceChildNode(nullptr, &pN1)));
    ASSERT_TRUE(Succeeded(pGraph->GetRootNode()->EmplaceChildNode(nullptr, &pN2)));
    ASSERT_TRUE(Succeeded(pGraph->GetRootNode()->EmplaceChildNode(nullptr, &pN3)));
    ASSERT_TRUE(Succeeded(pN0->EmplaceChildNode(nullptr, &pN0a)));
    float name = 0.0f;
    for (Canvas::XUINode *pNode : {pN0.Get(), pN1.Get(), pN2.Get(), pN3.Get(), pN0a.Get()})
    {
        pNode->SetSize(Canvas::Math::FloatVector2(10.0f, 10.0f));
        pNode->SetBackgroundColor(Canvas::UIColor{ name++, 0.0f, 0.0f, 1.0f });
    }
    pN0->SetLayer(1);
    pN2->SetLayer(-1);
    pN0a->SetLayer(-5);

    // Siblings draw in increasing layer, in child order within a layer, and a node's children
    // draw after it whatever their layers
    ASSERT_TRUE(Succeeded(pGraph->Update()));
    ASSERT_TRUE(Succeeded(RenderUIGraphFrame(f, pGraph, pTarget)));
    const RecordedDrawList &drawList = LastDrawList(f);
    const float expected[] = { 2.0f, 1.0f, 3.0f, 0.0f, 4.0f };
    ASSERT_EQ(std::size(expected), drawList.Primitives.size());
    for (size_t i = 0; i < std::size(expected); ++i)
        EXPECT_EQ(expected[i], drawList.Boxes[drawList.Primitives[i].Index].FillColor.RGBA[0]) << "primitive " << i;

    // Child order is unchanged
    Canvas::XUINode *pRoot = pGraph->GetRootNode();
    EXPECT_EQ(pN0.Get(), pRoot->GetFirstChild());
    EXPECT_EQ(pN1.Get(), pN0->GetNextSibling());
    EXPECT_EQ(pN2.Get(), pN1->GetNextSibling());
    EXPECT_EQ(pN3.Get(), pN2->GetNextSibling());
}

TEST(CanvasInterfacesTest, UIGraphClipping)
{
    std::ifstream file(CANVAS_FONT_INTER, std::ios::binary);
    ASSERT_TRUE(file.is_open()) << CANVAS_FONT_INTER;
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

    RendererFixture f;
    f.Create();
    auto pTarget = f.MakeTarget(640, 480);

    Gem::TGemPtr<Canvas::XFont> pFont;
    ASSERT_TRUE(Succeeded(f.pEngine->CreateFont(data.data(), data.size(), "Inter", &pFont)));

    Gem::TGemPtr<Canvas::XUIGraph> pGraph;
    ASSERT_TRUE(Succeeded(CreateTestUIGraph(f.pEngine, &pGraph)));

    // root -> P (clips, with text) -> C (clips) -> D; root -> E; root -> F (clips to no area) -> G
    Gem::TGemPtr<Canvas::XUINode> pP, pC, pD, pE, pF, pG;
    ASSERT_TRUE(Succeeded(pGraph->GetRootNode()->EmplaceChildNode(nullptr, &pP)));
    ASSERT_TRUE(Succeeded(pP->EmplaceChildNode(nullptr, &pC)));
    ASSERT_TRUE(Succeeded(pC->EmplaceChildNode(nullptr, &pD)));
    ASSERT_TRUE(Succeeded(pGraph->GetRootNode()->EmplaceChildNode(nullptr, &pE)));
    ASSERT_TRUE(Succeeded(pGraph->GetRootNode()->EmplaceChildNode(nullptr, &pF)));
    ASSERT_TRUE(Succeeded(pF->EmplaceChildNode(nullptr, &pG)));
    for (Canvas::XUINode *pNode : {pP.Get(), pC.Get(), pD.Get(), pE.Get(), pF.Get(), pG.Get()})
    {
        pNode->SetSize(Canvas::Math::FloatVector2(100.0f, 100.0f));
        pNode->SetBackgroundColor(Canvas::UIColor{ 1.0f, 1.0f, 1.0f, 1.0f });
    }

    // P's padding box is (11, 22) to (107, 66)
    pP->SetLocalPosition(Canvas::Math::FloatVector2(10.0f, 20.0f));
    pP->SetSize(Canvas::Math::FloatVector2(100.0f, 50.0f));
    pP->SetBorderWidths({ 1.0f, 2.0f, 3.0f, 4.0f });
    pP->SetClipsContents(true);
    Gem::TGemPtr<Canvas::XUITextElement> pText;
    ASSERT_TRUE(Succeeded(pP->EmplaceUITextElement("Text", &pText)));
    pText->SetFont(pFont);
    pText->SetText("Hi");

    // C, at (60, 50), overhangs P's padding box
    pC->SetLocalPosition(Canvas::Math::FloatVector2(50.0f, 30.0f));
    pC->SetClipsContents(true);

    // F's border leaves its padding box no area
    pF->SetSize(Canvas::Math::FloatVector2(10.0f, 10.0f));
    pF->SetBorderWidths({ 5.0f, 5.0f, 5.0f, 5.0f });
    pF->SetBorderColor(Canvas::UIColor{ 1.0f, 1.0f, 1.0f, 1.0f });
    pF->SetClipsContents(true);

    ASSERT_TRUE(Succeeded(pGraph->Update()));
    ASSERT_TRUE(Succeeded(RenderUIGraphFrame(f, pGraph, pTarget)));
    const RecordedDrawList &drawList = LastDrawList(f);

    // P's box, P's text, C's box, D's box, E's box, F's box; G draws nothing
    ASSERT_EQ(6u, drawList.Primitives.size());
    EXPECT_EQ(Canvas::GfxUIPrimitiveType::GlyphRun, drawList.Primitives[1].Type);
    auto ExpectClip = [&](size_t index, float left, float top, float right, float bottom)
    {
        const Canvas::GfxUIRect &clip = drawList.Primitives[index].ClipRect;
        EXPECT_EQ(left, clip.Left) << "primitive " << index;
        EXPECT_EQ(top, clip.Top) << "primitive " << index;
        EXPECT_EQ(right, clip.Right) << "primitive " << index;
        EXPECT_EQ(bottom, clip.Bottom) << "primitive " << index;
    };

    // A clipping node's own box draws whole; its elements and children draw in its padding box
    ExpectClip(0, -FLT_MAX, -FLT_MAX, FLT_MAX, FLT_MAX);
    ExpectClip(1, 11.0f, 22.0f, 107.0f, 66.0f);
    ExpectClip(2, 11.0f, 22.0f, 107.0f, 66.0f);

    // Clipping nests: D draws in both C's padding box and P's
    ExpectClip(3, 60.0f, 50.0f, 107.0f, 66.0f);

    // A node with no clipping ancestor draws unclipped
    ExpectClip(4, -FLT_MAX, -FLT_MAX, FLT_MAX, FLT_MAX);
    ExpectClip(5, -FLT_MAX, -FLT_MAX, FLT_MAX, FLT_MAX);
}

TEST(CanvasInterfacesTest, UIGraphTextDrawList)
{
    std::ifstream file(CANVAS_FONT_INTER, std::ios::binary);
    ASSERT_TRUE(file.is_open()) << CANVAS_FONT_INTER;
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

    RendererFixture f;
    f.Create();
    auto pTarget = f.MakeTarget(640, 480);

    Gem::TGemPtr<Canvas::XFont> pFont;
    ASSERT_TRUE(Succeeded(f.pEngine->CreateFont(data.data(), data.size(), "Inter", &pFont)));

    Gem::TGemPtr<Canvas::XUIGraph> pGraph;
    ASSERT_TRUE(Succeeded(CreateTestUIGraph(f.pEngine, &pGraph)));
    Gem::TGemPtr<Canvas::XUINode> pNode;
    ASSERT_TRUE(Succeeded(pGraph->GetRootNode()->EmplaceChildNode(nullptr, &pNode)));
    pNode->SetLocalPosition(Canvas::Math::FloatVector2(10.0f, 20.0f));
    pNode->SetSize(Canvas::Math::FloatVector2(40.0f, 20.0f));
    pNode->SetBackgroundColor(Canvas::UIColor{ 0.0f, 0.0f, 0.0f, 1.0f });
    pNode->SetOpacity(0.5f);

    Gem::TGemPtr<Canvas::XUITextElement> pText;
    ASSERT_TRUE(Succeeded(pNode->EmplaceUITextElement("Text", &pText)));
    pText->SetText("Hi");

    // Text with no font fails the update
    EXPECT_EQ(Gem::Result::BadPointer, pGraph->Update());

    pText->SetFont(pFont);
    Canvas::TextLayoutConfig config;
    config.Color = Canvas::UIColor{ 0.5f, 0.25f, 1.0f, 1.0f };
    pText->SetLayoutConfig(config);
    ASSERT_TRUE(Succeeded(pGraph->Update()));

    const std::vector<RecordedFrame> &frames = f.Recorder().Frames;
    ASSERT_TRUE(Succeeded(RenderUIGraphFrame(f, pGraph, pTarget)));
    ASSERT_EQ(1u, frames.size());

    // The node's box, then one glyph run of two glyphs, in the text's color, right of and below
    // the node's position, with each new glyph written to the run's atlas page.  Both draw at
    // the node's opacity.
    const RecordedDrawList &first = frames[0].DrawLists[0];
    ASSERT_EQ(2u, first.Primitives.size());
    ASSERT_EQ(Canvas::GfxUIPrimitiveType::Box, first.Primitives[0].Type);
    ASSERT_EQ(Canvas::GfxUIPrimitiveType::GlyphRun, first.Primitives[1].Type);
    EXPECT_EQ(0.5f, first.Primitives[0].Opacity);
    EXPECT_EQ(0.5f, first.Primitives[1].Opacity);
    ASSERT_EQ(1u, first.GlyphRuns.size());
    const Canvas::GfxUIGlyphRun &run = first.GlyphRuns[0];
    ASSERT_NE(nullptr, run.pAtlasPage);
    ASSERT_EQ(2u, run.GlyphCount);
    ASSERT_LE(run.FirstGlyph + run.GlyphCount, first.Glyphs.size());
    for (uint32_t i = run.FirstGlyph; i < run.FirstGlyph + run.GlyphCount; ++i)
    {
        const Canvas::GfxUIGlyph &glyph = first.Glyphs[i];
        EXPECT_EQ(0.5f, glyph.Color.RGBA[0]);
        EXPECT_EQ(0.25f, glyph.Color.RGBA[1]);
        EXPECT_GE(glyph.Rect.Left, 10.0f);
        EXPECT_GE(glyph.Rect.Top, 20.0f);
        EXPECT_LT(glyph.Rect.Left, glyph.Rect.Right);
        EXPECT_LT(glyph.Rect.Top, glyph.Rect.Bottom);
    }
    EXPECT_LT(first.Glyphs[run.FirstGlyph].Rect.Left, first.Glyphs[run.FirstGlyph + 1].Rect.Left);
    ASSERT_EQ(2u, first.TextureWrites.size());
    for (const Canvas::GfxUITextureWrite &write : first.TextureWrites)
    {
        EXPECT_EQ(run.pAtlasPage, write.pTexture);
        EXPECT_NE(nullptr, write.pData);
        EXPECT_GT(write.Width, 0u);
        EXPECT_GE(write.RowPitch, write.Width);
    }

    // A later frame writes only glyphs added since; "iH" adds none
    ASSERT_TRUE(Succeeded(RenderUIGraphFrame(f, pGraph, pTarget)));
    ASSERT_EQ(2u, frames.size());
    EXPECT_TRUE(frames[1].DrawLists[0].TextureWrites.empty());
    EXPECT_EQ(1u, frames[1].DrawLists[0].GlyphRuns.size());

    pText->SetText("iH");
    ASSERT_TRUE(Succeeded(pGraph->Update()));
    ASSERT_TRUE(Succeeded(RenderUIGraphFrame(f, pGraph, pTarget)));
    ASSERT_EQ(3u, frames.size());
    EXPECT_TRUE(frames[2].DrawLists[0].TextureWrites.empty());
    EXPECT_EQ(2u, frames[2].DrawLists[0].Glyphs.size());

    // An element's local offset moves its glyphs by the offset
    pText->SetLocalOffset(Canvas::Math::FloatVector2(5.0f, 7.0f));
    ASSERT_TRUE(Succeeded(pGraph->Update()));
    ASSERT_TRUE(Succeeded(RenderUIGraphFrame(f, pGraph, pTarget)));
    ASSERT_EQ(4u, frames.size());
    const std::vector<Canvas::GfxUIGlyph> &unmoved = frames[2].DrawLists[0].Glyphs;
    const std::vector<Canvas::GfxUIGlyph> &moved = frames[3].DrawLists[0].Glyphs;
    ASSERT_EQ(unmoved.size(), moved.size());
    for (size_t i = 0; i < moved.size(); ++i)
    {
        EXPECT_FLOAT_EQ(unmoved[i].Rect.Left + 5.0f, moved[i].Rect.Left);
        EXPECT_FLOAT_EQ(unmoved[i].Rect.Top + 7.0f, moved[i].Rect.Top);
        EXPECT_FLOAT_EQ(unmoved[i].Rect.Right + 5.0f, moved[i].Rect.Right);
        EXPECT_FLOAT_EQ(unmoved[i].Rect.Bottom + 7.0f, moved[i].Rect.Bottom);
    }

    // A hidden element draws nothing, and its node's box still draws
    pText->SetVisible(false);
    ASSERT_TRUE(Succeeded(pGraph->Update()));
    ASSERT_TRUE(Succeeded(RenderUIGraphFrame(f, pGraph, pTarget)));
    ASSERT_EQ(5u, frames.size());
    ASSERT_EQ(1u, frames[4].DrawLists[0].Primitives.size());
    EXPECT_EQ(Canvas::GfxUIPrimitiveType::Box, frames[4].DrawLists[0].Primitives[0].Type);

    // At a scale of 2, the node's whole-unit position, the element's offset, and the laid-out
    // glyphs are each twice as many pixels
    const std::vector<Canvas::GfxUIGlyph> unscaled = frames[3].DrawLists[0].Glyphs;
    pText->SetVisible(true);
    ASSERT_TRUE(Succeeded(pGraph->SetScale(2.0f)));
    ASSERT_TRUE(Succeeded(pGraph->Update()));
    ASSERT_TRUE(Succeeded(RenderUIGraphFrame(f, pGraph, pTarget)));
    ASSERT_EQ(6u, frames.size());
    const std::vector<Canvas::GfxUIGlyph> &scaled = frames[5].DrawLists[0].Glyphs;
    ASSERT_EQ(unscaled.size(), scaled.size());
    for (size_t i = 0; i < scaled.size(); ++i)
    {
        EXPECT_FLOAT_EQ(unscaled[i].Rect.Left * 2.0f, scaled[i].Rect.Left);
        EXPECT_FLOAT_EQ(unscaled[i].Rect.Top * 2.0f, scaled[i].Rect.Top);
        EXPECT_FLOAT_EQ(unscaled[i].Rect.Right * 2.0f, scaled[i].Rect.Right);
        EXPECT_FLOAT_EQ(unscaled[i].Rect.Bottom * 2.0f, scaled[i].Rect.Bottom);
    }
}

// A queued node and its subtree are not drawn.
TEST(CanvasInterfacesTest, UINodeRemovalIsNotDrawn)
{
    RendererFixture f;
    f.Create();
    auto pTarget = f.MakeTarget(100, 100);

    Gem::TGemPtr<Canvas::XUIGraph> pGraph;
    ASSERT_TRUE(Succeeded(CreateTestUIGraph(f.pEngine, &pGraph)));
    ASSERT_TRUE(Succeeded(pGraph->SetBounds({ 0, 0, 100, 100 })));
    auto makeBox = [](Canvas::XUINode *pParent, float x)
    {
        Gem::TGemPtr<Canvas::XUINode> pBox;
        EXPECT_TRUE(Succeeded(pParent->EmplaceChildNode(nullptr, &pBox)));
        pBox->SetLocalPosition(Canvas::Math::FloatVector2(x, 0.0f));
        pBox->SetSize(Canvas::Math::FloatVector2(10.0f, 10.0f));
        pBox->SetBackgroundColor(Canvas::UIColor{ 1.0f, 1.0f, 1.0f, 1.0f });
        return pBox;
    };
    auto pKept = makeBox(pGraph->GetRootNode(), 0.0f);
    auto pRemoved = makeBox(pGraph->GetRootNode(), 20.0f);
    makeBox(pRemoved, 5.0f);

    ASSERT_TRUE(Succeeded(pGraph->Update()));
    ASSERT_TRUE(Succeeded(RenderUIGraphFrame(f, pGraph, pTarget)));
    EXPECT_EQ(3u, LastDrawList(f).Boxes.size());

    // The update that deletes the node draws without it
    ASSERT_TRUE(Succeeded(pRemoved->Remove()));
    pRemoved = nullptr;
    ASSERT_TRUE(Succeeded(pGraph->Update()));
    ASSERT_TRUE(Succeeded(RenderUIGraphFrame(f, pGraph, pTarget)));
    ASSERT_EQ(1u, LastDrawList(f).Boxes.size());
    EXPECT_EQ(0.0f, LastDrawList(f).Boxes[0].Rect.Left);
}

TEST(CanvasInterfacesTest, UIGraphScale)
{
    RendererFixture f;
    f.Create();
    auto pTarget = f.MakeTarget(300, 100);

    Gem::TGemPtr<Canvas::XUIGraph> pGraph;
    ASSERT_TRUE(Succeeded(CreateTestUIGraph(f.pEngine, &pGraph)));

    // The scale is 1 by default, and stays when the new one is not finite and positive
    EXPECT_EQ(1.0f, pGraph->GetScale());
    for (float bad : { 0.0f, -1.0f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN() })
        EXPECT_EQ(Gem::Result::InvalidArg, pGraph->SetScale(bad));
    EXPECT_EQ(1.0f, pGraph->GetScale());
    ASSERT_TRUE(Succeeded(pGraph->SetScale(2.0f)));
    EXPECT_EQ(2.0f, pGraph->GetScale());

    // Each update sizes the root node to fill the bounds, in UI units
    ASSERT_TRUE(Succeeded(pGraph->SetBounds({ 0, 0, 300, 100 })));
    ASSERT_TRUE(Succeeded(pGraph->Update()));
    EXPECT_EQ(150.0f, pGraph->GetRootNode()->GetSize().X);
    EXPECT_EQ(50.0f, pGraph->GetRootNode()->GetSize().Y);
    ASSERT_TRUE(Succeeded(pGraph->SetScale(1.5f)));
    ASSERT_TRUE(Succeeded(pGraph->Update()));
    EXPECT_EQ(200.0f, pGraph->GetRootNode()->GetSize().X);

    // A box's edges, the inner edges of its borders included, round to whole pixels; its corner
    // radii scale
    Gem::TGemPtr<Canvas::XUINode> pNode, pSliver;
    ASSERT_TRUE(Succeeded(pGraph->GetRootNode()->EmplaceChildNode(nullptr, &pNode)));
    pNode->SetLocalPosition(Canvas::Math::FloatVector2(10.1f, 20.5f));
    pNode->SetSize(Canvas::Math::FloatVector2(5.5f, 3.0f));
    pNode->SetBackgroundColor(Canvas::UIColor{ 1.0f, 1.0f, 1.0f, 1.0f });
    pNode->SetBorderWidths({ 1.0f, 0.5f, 1.0f, 0.25f });
    pNode->SetCornerRadii({ 2.0f, 2.0f, 2.0f, 2.0f });

    // A box narrower than half a pixel has no area once rounded, and draws nothing
    ASSERT_TRUE(Succeeded(pGraph->GetRootNode()->EmplaceChildNode(nullptr, &pSliver)));
    pSliver->SetLocalPosition(Canvas::Math::FloatVector2(10.0f, 0.0f));
    pSliver->SetSize(Canvas::Math::FloatVector2(0.2f, 10.0f));
    pSliver->SetBackgroundColor(Canvas::UIColor{ 1.0f, 1.0f, 1.0f, 1.0f });

    ASSERT_TRUE(Succeeded(pGraph->Update()));
    ASSERT_TRUE(Succeeded(RenderUIGraphFrame(f, pGraph, pTarget)));
    const RecordedDrawList &drawList = LastDrawList(f);
    ASSERT_EQ(1u, drawList.Boxes.size());
    const Canvas::GfxUIBox &box = drawList.Boxes[0];

    // At 1.5 pixels a unit: left 15.15 -> 15, top 30.75 -> 31, right 23.4 -> 23, bottom 35.25 -> 35
    EXPECT_EQ(15.0f, box.Rect.Left);
    EXPECT_EQ(31.0f, box.Rect.Top);
    EXPECT_EQ(23.0f, box.Rect.Right);
    EXPECT_EQ(35.0f, box.Rect.Bottom);

    // Inner edges: left 16.65 -> 17, top 31.5 -> 32, right 21.9 -> 22, bottom 34.875 -> 35
    EXPECT_EQ(2.0f, box.LeftBorder.Width);
    EXPECT_EQ(1.0f, box.TopBorder.Width);
    EXPECT_EQ(1.0f, box.RightBorder.Width);
    EXPECT_EQ(0.0f, box.BottomBorder.Width);
    EXPECT_EQ(3.0f, box.CornerRadii.TopLeft);
    EXPECT_EQ(3.0f, box.CornerRadii.BottomLeft);
}

// A graph's root node fills its bounds, and its draw list is in the pixels of the view, with the
// graph's origin at the bounds' top-left corner
TEST(CanvasInterfacesTest, UIGraphBounds)
{
    RendererFixture f;
    f.Create();
    auto pTarget = f.MakeTarget(640, 480);

    Gem::TGemPtr<Canvas::XUIGraph> pGraph;
    ASSERT_TRUE(Succeeded(CreateTestUIGraph(f.pEngine, &pGraph)));

    // Empty by default; inverted bounds are rejected and change nothing
    const Canvas::UIPixelRect initial = pGraph->GetBounds();
    EXPECT_EQ(0, initial.Left);
    EXPECT_EQ(0, initial.Right);
    EXPECT_EQ(Gem::Result::InvalidArg, pGraph->SetBounds({ 10, 0, 5, 10 }));
    EXPECT_EQ(Gem::Result::InvalidArg, pGraph->SetBounds({ 0, 10, 10, 5 }));
    EXPECT_EQ(0, pGraph->GetBounds().Right);

    // Bounds starting left of the view, at 2 pixels a unit
    ASSERT_TRUE(Succeeded(pGraph->SetBounds({ -20, 50, 380, 250 })));
    ASSERT_TRUE(Succeeded(pGraph->SetScale(2.0f)));
    EXPECT_EQ(-20, pGraph->GetBounds().Left);
    EXPECT_EQ(250, pGraph->GetBounds().Bottom);

    Gem::TGemPtr<Canvas::XUINode> pNode;
    ASSERT_TRUE(Succeeded(pGraph->GetRootNode()->EmplaceChildNode(nullptr, &pNode)));
    pNode->SetLocalPosition(Canvas::Math::FloatVector2(10.0f, 20.0f));
    pNode->SetSize(Canvas::Math::FloatVector2(15.0f, 5.0f));
    pNode->SetBackgroundColor(Canvas::UIColor{ 1.0f, 1.0f, 1.0f, 1.0f });

    ASSERT_TRUE(Succeeded(pGraph->Update()));
    EXPECT_EQ(200.0f, pGraph->GetRootNode()->GetSize().X);
    EXPECT_EQ(100.0f, pGraph->GetRootNode()->GetSize().Y);

    ASSERT_TRUE(Succeeded(RenderUIGraphFrame(f, pGraph, pTarget)));
    const RecordedDrawList &drawList = LastDrawList(f);
    ASSERT_EQ(1u, drawList.Boxes.size());

    // (10, 20) units at 2 pixels a unit, from the bounds' corner at (-20, 50)
    const Canvas::GfxUIRect &rect = drawList.Boxes[0].Rect;
    EXPECT_EQ(0.0f, rect.Left);
    EXPECT_EQ(90.0f, rect.Top);
    EXPECT_EQ(30.0f, rect.Right);
    EXPECT_EQ(100.0f, rect.Bottom);

    // Empty bounds size the root node to nothing, and still put the graph's origin at their
    // corner; a node outside the root node still draws
    ASSERT_TRUE(Succeeded(pGraph->SetBounds({ 10, 10, 10, 10 })));
    ASSERT_TRUE(Succeeded(pGraph->Update()));
    EXPECT_EQ(0.0f, pGraph->GetRootNode()->GetSize().X);
    EXPECT_EQ(0.0f, pGraph->GetRootNode()->GetSize().Y);
    ASSERT_TRUE(Succeeded(RenderUIGraphFrame(f, pGraph, pTarget)));
    ASSERT_EQ(1u, LastDrawList(f).Boxes.size());
    EXPECT_EQ(30.0f, LastDrawList(f).Boxes[0].Rect.Left);
    EXPECT_EQ(50.0f, LastDrawList(f).Boxes[0].Rect.Top);
}

TEST(CanvasInterfacesTest, WorldObjectMovesAmongNodes)
{
    using namespace Canvas::Math;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    ElevatorWorld w(pEngine);
    WorldEventRecorder listener;
    ASSERT_TRUE(Succeeded(listener.Listen(w.pWorld)));

    // Moving the car to another node of the elevator moves the driver attached to it, and
    // changes neither world object's nodes
    const uint32_t elevatorNodes = w.pElevator->GetNodeCount();
    const uint32_t shaft = AppendTestNode(w.pElevator, 0, "Shaft");
    ASSERT_TRUE(Succeeded(w.pCar->Attach(w.pElevator, shaft, false)));
    EXPECT_TRUE(IsAttachedTo(w.pCar, w.pElevator, shaft));
    EXPECT_TRUE(IsAttachedTo(w.pDriver, w.pCar, w.seat));
    EXPECT_EQ(elevatorNodes + 1, w.pElevator->GetNodeCount());
    EXPECT_EQ(2u, w.pCar->GetNodeCount());
    ASSERT_TRUE(Succeeded(w.pCar->Attach(w.pElevator, w.platform, false)));
    EXPECT_TRUE(AlmostEqual(GetNodeGlobalTranslation(w.pDriver, 0), FloatVector4(11.0f, 6.0f, 0.5f, 1.0f)));

    // A world object is attached only outside itself and the world objects attached to it
    EXPECT_EQ(Gem::Result::InvalidArg, w.pCar->Attach(w.pCar, w.seat, false));
    EXPECT_EQ(Gem::Result::InvalidArg, w.pCar->Attach(w.pDriver, 0, false));
    EXPECT_EQ(Gem::Result::InvalidArg, w.pElevator->Attach(w.pCar, w.seat, false));
    EXPECT_TRUE(IsAttachedTo(w.pCar, w.pElevator, w.platform));

    // No world object was due for removal
    ASSERT_TRUE(Succeeded(w.pWorld->Update(0.0f)));
    EXPECT_TRUE(listener.events.empty());
}

TEST(CanvasInterfacesTest, WorldObjectRemovalFromTopLevel)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    ElevatorWorld w(pEngine);
    WorldEventRecorder listener;
    ASSERT_TRUE(Succeeded(listener.Listen(w.pWorld)));

    // Removing a car at the top level makes its driver due for removal; a handler that returns
    // the driver to the top level keeps it
    listener.onEvent = [&]
    {
        if (listener.events.back() == "parent removed Driver")
            w.pDriver->Detach(true);
    };
    w.pCar->Detach(false);
    ASSERT_TRUE(Succeeded(w.pWorld->GetSceneGraph()->RemoveWorldObject(w.pCar)));
    ASSERT_TRUE(Succeeded(w.pWorld->Update(0.0f)));
    EXPECT_EQ(std::vector<std::string>({ "parent removed Driver", "object removed Car" }), listener.events);
    w.pCar = nullptr;
    EXPECT_EQ(w.pWorld->GetSceneGraph(), w.pDriver->GetSceneGraph());
    EXPECT_TRUE(IsAttachedTo(w.pDriver, nullptr, 0));
    listener.onEvent = nullptr;

    // A world object made with no model is removed like any other
    Gem::TGemPtr<Canvas::XWorldObject> pRules;
    ASSERT_TRUE(Succeeded(w.pWorld->GetSceneGraph()->EmplaceWorldObject(nullptr, "Rules", &pRules)));
    ASSERT_TRUE(Succeeded(w.pWorld->GetSceneGraph()->RemoveWorldObject(pRules)));
    pRules = nullptr;

    // Queued and remaining world objects keep the active collection consistent
    ASSERT_TRUE(Succeeded(w.pWorld->GetSceneGraph()->DeactivateObject(w.pElevator)));
    ASSERT_TRUE(Succeeded(w.pWorld->GetSceneGraph()->RemoveWorldObject(w.pElevator)));
    EXPECT_TRUE(Succeeded(w.pWorld->GetSceneGraph()->ActivateObject(w.pElevator)));
    EXPECT_TRUE(Succeeded(w.pWorld->GetSceneGraph()->DeactivateObject(w.pDriver)));
    EXPECT_TRUE(Succeeded(w.pWorld->GetSceneGraph()->ActivateObject(w.pDriver)));
    EXPECT_TRUE(Succeeded(w.pWorld->Update(0.0f)));
    EXPECT_EQ(std::vector<std::string>({ "parent removed Driver", "object removed Car", "object removed Rules",
                                         "object removed Elevator" }), listener.events);
    EXPECT_EQ(w.pWorld->GetSceneGraph(), w.pDriver->GetSceneGraph());
}

TEST(CanvasInterfacesTest, WorldObjectUniqueNames)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    ElevatorWorld w(pEngine);

    // A world object has no unique name until it is given one
    EXPECT_EQ(nullptr, w.pCar->GetUniqueName());
    EXPECT_EQ(nullptr, w.pWorld->GetSceneGraph()->FindObject("Car"));
    EXPECT_EQ(nullptr, w.pWorld->GetSceneGraph()->FindObject(nullptr));

    ASSERT_TRUE(Succeeded(w.pWorld->GetSceneGraph()->SetUniqueName(w.pCar, "Car")));
    EXPECT_STREQ("Car", w.pCar->GetUniqueName());
    EXPECT_EQ(w.pCar, w.pWorld->GetSceneGraph()->FindObject("Car"));
    EXPECT_EQ(nullptr, w.pWorld->GetSceneGraph()->FindObject("car"));
    EXPECT_TRUE(Succeeded(w.pWorld->GetSceneGraph()->SetUniqueName(w.pCar, "Car")));

    // A unique name in use is not given to another world object
    EXPECT_EQ(Gem::Result::AlreadyExists, w.pWorld->GetSceneGraph()->SetUniqueName(w.pDriver, "Car"));
    EXPECT_EQ(nullptr, w.pDriver->GetUniqueName());
    EXPECT_EQ(w.pCar, w.pWorld->GetSceneGraph()->FindObject("Car"));

    // Errors
    EXPECT_EQ(Gem::Result::InvalidArg, w.pWorld->GetSceneGraph()->SetUniqueName(w.pCar, ""));
    EXPECT_STREQ("Car", w.pCar->GetUniqueName());
    Gem::TGemPtr<Canvas::XWorld> pOtherWorld;
    ASSERT_TRUE(Succeeded(CreateTestWorld(pEngine, &pOtherWorld, "OtherWorld")));
    EXPECT_EQ(Gem::Result::NotFound, pOtherWorld->GetSceneGraph()->SetUniqueName(w.pCar, "Car"));
    EXPECT_EQ(nullptr, pOtherWorld->GetSceneGraph()->FindObject("Car"));

    // Changing a unique name releases the old one, and nullptr clears it
    ASSERT_TRUE(Succeeded(w.pWorld->GetSceneGraph()->SetUniqueName(w.pCar, "Sedan")));
    EXPECT_EQ(nullptr, w.pWorld->GetSceneGraph()->FindObject("Car"));
    ASSERT_TRUE(Succeeded(w.pWorld->GetSceneGraph()->SetUniqueName(w.pDriver, "Car")));
    EXPECT_EQ(w.pDriver, w.pWorld->GetSceneGraph()->FindObject("Car"));
    ASSERT_TRUE(Succeeded(w.pWorld->GetSceneGraph()->SetUniqueName(w.pDriver, nullptr)));
    EXPECT_EQ(nullptr, w.pDriver->GetUniqueName());
    EXPECT_EQ(nullptr, w.pWorld->GetSceneGraph()->FindObject("Car"));

    // Names need not be unique
    Gem::TGemPtr<Canvas::XWorldObject> pSecondCar;
    ASSERT_TRUE(Succeeded(w.pWorld->GetSceneGraph()->EmplaceWorldObject(nullptr, "Car", &pSecondCar)));
    EXPECT_STREQ(w.pCar->GetName(), pSecondCar->GetName());

    // A queued world object keeps its unique name until it is deleted, which frees it
    EXPECT_EQ(w.pCar, w.pWorld->GetSceneGraph()->FindObject("Sedan"));
    ASSERT_TRUE(Succeeded(w.pWorld->GetSceneGraph()->RemoveWorldObject(w.pCar)));
    EXPECT_EQ(w.pCar, w.pWorld->GetSceneGraph()->FindObject("Sedan"));
    EXPECT_EQ(Gem::Result::AlreadyExists, w.pWorld->GetSceneGraph()->SetUniqueName(pSecondCar, "Sedan"));
    ASSERT_TRUE(Succeeded(w.pWorld->Update(0.0f)));
    w.pCar = w.pDriver = nullptr;
    EXPECT_EQ(nullptr, w.pWorld->GetSceneGraph()->FindObject("Sedan"));
    EXPECT_TRUE(Succeeded(w.pWorld->GetSceneGraph()->SetUniqueName(pSecondCar, "Sedan")));
}

// Exercises cross-fade blending between two clips: the pose interpolates from the
// pre-blend snapshot toward the new clip, and snaps fully to the new clip once the
// blend duration elapses.
TEST(CanvasInterfacesTest, AnimationControllerCrossFadeBlend)
{
    using namespace Canvas::Math;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    ModelTables tables(pEngine, "BlendModel");
    const uint32_t node = tables.AddNode("Bone", InvalidIndex);

    // Two single-key clips that hold the node at constant, distinct translations.
    const uint32_t target = tables.AddNodeTarget(node, Canvas::AnimationTargetType::NodeTranslation);
    const float keyTime = 0.0f;
    const float keyA[3] = { 0.0f, 0.0f, 0.0f };
    const Canvas::AnimationTrackDesc trackA = Track(Canvas::AnimationValueType::Float3, &keyTime, keyA, 1);
    const Canvas::AnimationClipDesc clipA = Clip("A", 10.0f, &trackA, &target, 1);
    tables.AddAnimationClip(clipA);

    const float keyB[3] = { 100.0f, 0.0f, 0.0f };
    const Canvas::AnimationTrackDesc trackB = Track(Canvas::AnimationValueType::Float3, &keyTime, keyB, 1);
    const Canvas::AnimationClipDesc clipB = Clip("B", 10.0f, &trackB, &target, 1);
    tables.AddAnimationClip(clipB);

    auto pModel = tables.Create();
    ASSERT_NE(pModel.Get(), nullptr);

    Gem::TGemPtr<Canvas::XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "BlendWorld")));

    Gem::TGemPtr<Canvas::XWorldObject> pInstance;
    EXPECT_TRUE(Succeeded(InstantiateModel(pWorld, pModel, nullptr, 0, &pInstance)));
    ASSERT_NE(pInstance->GetAnimationController(), nullptr);

    Canvas::XAnimationController* pCtrl = pInstance->GetAnimationController();
    // Model node 0 is the instance's node 1
    const uint32_t instanceNode = 1;
    ASSERT_LT(instanceNode, pInstance->GetNodeCount());

    // Settle on clip A (X = 0).
    EXPECT_TRUE(Succeeded(pCtrl->Play(0, 0.0f)));
    EXPECT_TRUE(Succeeded(pCtrl->Update(0.1f)));
    EXPECT_TRUE(AlmostEqual(pInstance->GetNodeTransform(instanceNode).Translation,
                            FloatVector4(0.0f, 0.0f, 0.0f, 1.0f)));

    // Cross-fade to clip B (X = 100) over 1 second; halfway through, X is the 50/50 blend.
    EXPECT_TRUE(Succeeded(pCtrl->PlayByName("B", 1.0f)));
    EXPECT_EQ(1u, pCtrl->GetActiveClipIndex());
    EXPECT_TRUE(Succeeded(pCtrl->Update(0.5f)));
    EXPECT_TRUE(AlmostEqual(pInstance->GetNodeTransform(instanceNode).Translation,
                            FloatVector4(50.0f, 0.0f, 0.0f, 1.0f)));

    // Once the blend duration elapses the pose snaps fully to clip B.
    EXPECT_TRUE(Succeeded(pCtrl->Update(0.6f)));   // blend time 1.1 >= 1.0
    EXPECT_TRUE(AlmostEqual(pInstance->GetNodeTransform(instanceNode).Translation,
                            FloatVector4(100.0f, 0.0f, 0.0f, 1.0f)));

    // Subsequent updates keep applying clip B directly (blend state cleared).
    EXPECT_TRUE(Succeeded(pCtrl->Update(0.1f)));
    EXPECT_TRUE(AlmostEqual(pInstance->GetNodeTransform(instanceNode).Translation,
                            FloatVector4(100.0f, 0.0f, 0.0f, 1.0f)));
}

// A track on a bone's node drives that node in each instance, and the content under the bone,
// such as a socket, follows it.
TEST(CanvasInterfacesTest, AnimationControllerDrivesBones)
{
    using namespace Canvas::Math;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    ModelTables tables(pEngine, "ArmModel");
    const uint32_t armature = tables.AddNode("Armature", InvalidIndex);
    const uint32_t arm      = tables.AddNode("Arm", armature, Translation(0.0f, 0.0f, 1.0f));
    const uint32_t hand     = tables.AddNode("Hand", arm);

    // X from 0 to 4 over 2 seconds; Z held at the rest height.
    uint32_t target = InvalidIndex;
    target = tables.AddNodeTarget(arm, Canvas::AnimationTargetType::NodeTranslation);

    const float times[2] = { 0.0f, 2.0f };
    const float values[6] = { 0.0f, 0.0f, 1.0f,  4.0f, 0.0f, 1.0f };
    const Canvas::AnimationTrackDesc track = Track(Canvas::AnimationValueType::Float3, times, values, 2);
    const Canvas::AnimationClipDesc clip = Clip("Swing", 2.0f, &track, &target, 1);
    tables.AddAnimationClip(clip);

    auto pModel = tables.Create();
    ASSERT_NE(pModel.Get(), nullptr);

    Gem::TGemPtr<Canvas::XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "ArmWorld")));
    Gem::TGemPtr<Canvas::XWorldObject> pInstance;
    EXPECT_TRUE(Succeeded(InstantiateModel(pWorld, pModel, nullptr, 0, &pInstance)));
    ASSERT_NE(pInstance->GetAnimationController(), nullptr);

    // Model node i is the instance's node i + 1.
    const uint32_t armNode = arm + 1, handNode = hand + 1;
    ASSERT_EQ(4u, pInstance->GetNodeCount());

    Canvas::XAnimationController *pCtrl = pInstance->GetAnimationController();

    EXPECT_TRUE(Succeeded(pCtrl->Play(0, 0.0f)));
    EXPECT_TRUE(Succeeded(pWorld->Update(1.0f)));
    EXPECT_TRUE(AlmostEqual(pInstance->GetNodeTransform(armNode).Translation, FloatVector4(2.0f, 0.0f, 1.0f, 1.0f)));
    EXPECT_TRUE(AlmostEqual(GetNodeGlobalTranslation(pInstance, handNode), FloatVector4(2.0f, 0.0f, 1.0f, 1.0f)));

    // ResetToRestPose returns the bone, and the hand with it, to rest.
    pCtrl->ResetToRestPose();
    EXPECT_TRUE(AlmostEqual(pInstance->GetNodeTransform(armNode).Translation, FloatVector4(0.0f, 0.0f, 1.0f, 1.0f)));
    EXPECT_TRUE(AlmostEqual(GetNodeGlobalTranslation(pInstance, handNode), FloatVector4(0.0f, 0.0f, 1.0f, 1.0f)));
}

// Each clip drives only the targets it has tracks for; every other target takes its value at
// instantiation, including after switching from a clip that drove it.
TEST(CanvasInterfacesTest, AnimationControllerFillsUntrackedTargets)
{
    using namespace Canvas::Math;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    ModelTables tables(pEngine, "PropertyModel");

    // Rest pose: translated, turned 90 degrees about Z, and scaled by 2.
    const float s45 = std::sqrt(0.5f);
    Canvas::Transform rest;
    rest.Translation = FloatVector4(7.0f, 7.0f, 7.0f, 1.0f);
    rest.Rotation    = FloatQuaternion(0.0f, 0.0f, s45, s45);
    rest.Scale       = FloatVector4(2.0f, 2.0f, 2.0f, 0.0f);
    const uint32_t node = tables.AddNode("Node", InvalidIndex, rest);

    // "Spin" turns from identity to 90 degrees about X over 2 seconds; "Slide" moves along X.
    const uint32_t rotationTarget    = tables.AddNodeTarget(node, Canvas::AnimationTargetType::NodeRotation);
    const uint32_t translationTarget = tables.AddNodeTarget(node, Canvas::AnimationTargetType::NodeTranslation);
    const float times[2] = { 0.0f, 2.0f };
    const float spin[8]  = { 0.0f, 0.0f, 0.0f, 1.0f,  s45, 0.0f, 0.0f, s45 };
    const float slide[6] = { 0.0f, 0.0f, 0.0f,  10.0f, 0.0f, 0.0f };
    const Canvas::AnimationTrackDesc spinTrack  = Track(Canvas::AnimationValueType::Quaternion, times, spin, 2);
    const Canvas::AnimationTrackDesc slideTrack = Track(Canvas::AnimationValueType::Float3, times, slide, 2);
    const Canvas::AnimationClipDesc spinClip  = Clip("Spin", 4.0f, &spinTrack, &rotationTarget, 1);
    tables.AddAnimationClip(spinClip);
    const Canvas::AnimationClipDesc slideClip = Clip("Slide", 4.0f, &slideTrack, &translationTarget, 1);
    tables.AddAnimationClip(slideClip);

    auto pModel = tables.Create();
    ASSERT_NE(pModel.Get(), nullptr);
    Gem::TGemPtr<Canvas::XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "PropertyWorld")));
    Gem::TGemPtr<Canvas::XWorldObject> pInstance;
    EXPECT_TRUE(Succeeded(InstantiateModel(pWorld, pModel, nullptr, 0, &pInstance)));
    ASSERT_NE(pInstance->GetAnimationController(), nullptr);
    Canvas::XAnimationController *pCtrl = pInstance->GetAnimationController();
    // Model node 0 is the instance's node 1
    const uint32_t instanceNode = 1;
    ASSERT_LT(instanceNode, pInstance->GetNodeCount());

    // Halfway through Spin: 45 degrees about X, with translation and scale at the rest pose.
    const float s225 = std::sin(0.3926991f), c225 = std::cos(0.3926991f);
    EXPECT_TRUE(Succeeded(pCtrl->PlayByName("Spin", 0.0f)));
    EXPECT_TRUE(Succeeded(pCtrl->Update(1.0f)));
    EXPECT_TRUE(AlmostEqual(pInstance->GetNodeTransform(instanceNode).Rotation, FloatQuaternion(s225, 0.0f, 0.0f, c225)));
    EXPECT_TRUE(AlmostEqual(pInstance->GetNodeTransform(instanceNode).Translation, rest.Translation));
    EXPECT_TRUE(AlmostEqual(pInstance->GetNodeTransform(instanceNode).Scale, rest.Scale));

    // Slide moves the node and returns its rotation to the rest pose.
    EXPECT_TRUE(Succeeded(pCtrl->PlayByName("Slide", 0.0f)));
    EXPECT_TRUE(Succeeded(pCtrl->Update(1.0f)));
    EXPECT_TRUE(AlmostEqual(pInstance->GetNodeTransform(instanceNode).Translation, FloatVector4(5.0f, 0.0f, 0.0f, 1.0f)));
    EXPECT_TRUE(AlmostEqual(pInstance->GetNodeTransform(instanceNode).Rotation, rest.Rotation));
    EXPECT_TRUE(AlmostEqual(pInstance->GetNodeTransform(instanceNode).Scale, rest.Scale));
}

// A step track holds each key's value until the next key.
TEST(CanvasInterfacesTest, AnimationControllerStepInterpolation)
{
    using namespace Canvas::Math;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    ModelTables tables(pEngine, "StepModel");
    const uint32_t node = tables.AddNode("Node", InvalidIndex);

    const uint32_t target = tables.AddNodeTarget(node, Canvas::AnimationTargetType::NodeTranslation);
    const float times[3] = { 0.0f, 1.0f, 2.0f };
    const float values[9] = { 0.0f, 0.0f, 0.0f,  10.0f, 0.0f, 0.0f,  20.0f, 0.0f, 0.0f };
    const Canvas::AnimationInterpolation steps[3] = { Canvas::AnimationInterpolation::Step, Canvas::AnimationInterpolation::Step, Canvas::AnimationInterpolation::Step };
    const Canvas::AnimationTrackDesc track = Track(Canvas::AnimationValueType::Float3, times, values, 3, steps);
    const Canvas::AnimationClipDesc clip = Clip("Step", 3.0f, &track, &target, 1);
    tables.AddAnimationClip(clip);

    auto pModel = tables.Create();
    ASSERT_NE(pModel.Get(), nullptr);
    Gem::TGemPtr<Canvas::XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "StepWorld")));
    Gem::TGemPtr<Canvas::XWorldObject> pInstance;
    EXPECT_TRUE(Succeeded(InstantiateModel(pWorld, pModel, nullptr, 0, &pInstance)));
    ASSERT_NE(pInstance->GetAnimationController(), nullptr);
    Canvas::XAnimationController *pCtrl = pInstance->GetAnimationController();
    // Model node 0 is the instance's node 1
    const uint32_t instanceNode = 1;
    ASSERT_LT(instanceNode, pInstance->GetNodeCount());

    EXPECT_TRUE(Succeeded(pCtrl->Play(0, 0.0f)));
    EXPECT_TRUE(Succeeded(pCtrl->Update(0.5f)));
    EXPECT_TRUE(AlmostEqual(pInstance->GetNodeTransform(instanceNode).Translation, FloatVector4(0.0f, 0.0f, 0.0f, 1.0f)));
    EXPECT_TRUE(Succeeded(pCtrl->Update(1.0f)));     // t = 1.5
    EXPECT_TRUE(AlmostEqual(pInstance->GetNodeTransform(instanceNode).Translation, FloatVector4(10.0f, 0.0f, 0.0f, 1.0f)));
    EXPECT_TRUE(Succeeded(pCtrl->Update(1.0f)));     // t = 2.5, past the last key
    EXPECT_TRUE(AlmostEqual(pInstance->GetNodeTransform(instanceNode).Translation, FloatVector4(20.0f, 0.0f, 0.0f, 1.0f)));
}

// Instantiates pModel in pWorld and returns the instance's animation controller.
Canvas::XAnimationController *InstantiateAnimated(Canvas::XModel *pModel, Canvas::XWorld *pWorld,
    Gem::TGemPtr<Canvas::XWorldObject> &pInstance)
{
    pInstance = nullptr;
    EXPECT_TRUE(Succeeded(InstantiateModel(pWorld, pModel, nullptr, 0, &pInstance)));
    return pInstance ? pInstance->GetAnimationController() : nullptr;
}

// The value of target at clip time t: count components, with the rest zero.
Canvas::Math::FloatVector4 ValueAt(Canvas::XAnimationController *pCtrl, uint32_t target, float t, uint32_t count = 1)
{
    pCtrl->SetTime(t);
    EXPECT_TRUE(Succeeded(pCtrl->Update(0.0f)));
    float value[4] = {};
    EXPECT_TRUE(Succeeded(pCtrl->GetTargetValue(target, value, count)));
    return Canvas::Math::FloatVector4(value[0], value[1], value[2], value[3]);
}

// A cubic segment is the Hermite curve between its keys' values, leaving with the earlier key's
// Out tangent and arriving with the later key's In tangent, each in units per second.
TEST(CanvasInterfacesTest, AnimationControllerCubicInterpolation)
{
    using namespace Canvas::Math;
    using Canvas::AnimationValueType;
    using Canvas::AnimationInterpolation;
    constexpr AnimationInterpolation Cubic = AnimationInterpolation::Cubic;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    ModelTables tables(pEngine, "CubicModel");
    const uint32_t node = tables.AddNode("Node", InvalidIndex);

    const uint32_t curveTarget    = tables.AddValueTarget(AnimationValueType::Float);
    const uint32_t cubicTarget    = tables.AddValueTarget(AnimationValueType::Float);
    const uint32_t linearTarget   = tables.AddValueTarget(AnimationValueType::Float);
    const uint32_t packedTarget   = tables.AddValueTarget(AnimationValueType::Float3);
    const uint32_t jumpTarget     = tables.AddValueTarget(AnimationValueType::Float);
    const uint32_t nodeTarget     = tables.AddNodeTarget(node, Canvas::AnimationTargetType::NodeTranslation);
    const uint32_t rotationTarget = tables.AddNodeTarget(node, Canvas::AnimationTargetType::NodeRotation);
    const AnimationInterpolation cubic[4] = { Cubic, Cubic, Cubic, Cubic };

    // Segment 0 (1 s) eases from 0 to 10 with zero tangents. Segment 1 (2 s) runs from 10 to 4,
    // leaving at -3 per second and arriving at 1 per second; the 2 s duration scales both.
    const float curveTimes[3]    = { 0.0f, 1.0f, 3.0f };
    const float curveValues[3]   = { 0.0f, 10.0f, 4.0f };
    const float curveTangents[6] = { 0.0f, 0.0f,  0.0f, -3.0f,  1.0f, 0.0f };
    Canvas::AnimationTrackDesc curve = Track(AnimationValueType::Float, curveTimes, curveValues, 3, cubic);
    curve.pTangents = curveTangents;

    // A cubic whose tangents are the line's slope is linear.
    const float lineTimes[2]    = { 0.0f, 4.0f };
    const float lineValues[2]   = { 2.0f, 10.0f };
    const float lineTangents[4] = { 2.0f, 2.0f,  2.0f, 2.0f };
    Canvas::AnimationTrackDesc cubicLine = Track(AnimationValueType::Float, lineTimes, lineValues, 2, cubic);
    cubicLine.pTangents = lineTangents;
    const Canvas::AnimationTrackDesc linearLine = Track(AnimationValueType::Float, lineTimes, lineValues, 2);

    // Each component has its own tangents: per key, an In and an Out of three floats each.
    const float packedTimes[2]     = { 0.0f, 2.0f };
    const float packedValues[6]    = { 1.0f, 2.0f, 3.0f,  2.0f, 3.0f, 4.0f };
    const float packedTangents[12] = { 0.0f, 0.0f, 0.0f,  0.5f, 0.0f, 1.0f,    0.5f, 0.0f, 0.0f,  0.0f, 0.0f, 0.0f };
    Canvas::AnimationTrackDesc packed = Track(AnimationValueType::Float3, packedTimes, packedValues, 2, cubic);
    packed.pTangents = packedTangents;

    // Two keys at t = 1 make the value jump from 10 to 20.
    const float jumpTimes[4]    = { 0.0f, 1.0f, 1.0f, 2.0f };
    const float jumpValues[4]   = { 0.0f, 10.0f, 20.0f, 30.0f };
    const float jumpTangents[8] = { 10.0f, 10.0f,  10.0f, 10.0f,  10.0f, 10.0f,  10.0f, 10.0f };
    Canvas::AnimationTrackDesc jump = Track(AnimationValueType::Float, jumpTimes, jumpValues, 4, cubic);
    jump.pTangents = jumpTangents;

    // A node's translation eases from the origin to X = 10 over 2 seconds.
    const float nodeTimes[2]     = { 0.0f, 2.0f };
    const float nodeValues[6]    = { 0.0f, 0.0f, 0.0f,  10.0f, 0.0f, 0.0f };
    const float nodeTangents[12] = {};
    Canvas::AnimationTrackDesc nodeTrack = Track(AnimationValueType::Float3, nodeTimes, nodeValues, 2, cubic);
    nodeTrack.pTangents = nodeTangents;

    // A cubic rotation is normalized: halfway from identity to 90 degrees about Z, with zero
    // tangents, it is 45 degrees about Z.
    const float rotationValues[8]    = { 0.0f, 0.0f, 0.0f, 1.0f,  0.0f, 0.0f, 0.70710678f, 0.70710678f };
    const float rotationTangents[16] = {};
    Canvas::AnimationTrackDesc rotationTrack = Track(AnimationValueType::Quaternion, nodeTimes, rotationValues, 2, cubic);
    rotationTrack.pTangents = rotationTangents;

    const Canvas::AnimationTrackDesc tracks[7] = { curve, cubicLine, linearLine, packed, jump, nodeTrack, rotationTrack };
    const uint32_t targets[7] = { curveTarget, cubicTarget, linearTarget, packedTarget, jumpTarget, nodeTarget, rotationTarget };
    const Canvas::AnimationClipDesc clip = Clip("Curves", 5.0f, tracks, targets, 7);
    tables.AddAnimationClip(clip);

    auto pModel = tables.Create();
    ASSERT_NE(pModel.Get(), nullptr);
    Gem::TGemPtr<Canvas::XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "CubicWorld")));
    Gem::TGemPtr<Canvas::XWorldObject> pInstance;
    Canvas::XAnimationController *pCtrl = InstantiateAnimated(pModel.Get(), pWorld.Get(), pInstance);
    ASSERT_NE(pCtrl, nullptr);
    // Model node 0 is the instance's node 1
    const uint32_t instanceNode = 1;
    ASSERT_LT(instanceNode, pInstance->GetNodeCount());
    EXPECT_TRUE(Succeeded(pCtrl->Play(0, 0.0f)));

    // Every key's value, and the closed form between them.
    EXPECT_FLOAT_EQ(0.0f,      ValueAt(pCtrl, curveTarget, 0.0f).X);
    EXPECT_FLOAT_EQ(1.5625f,   ValueAt(pCtrl, curveTarget, 0.25f).X);    // 30/16 - 20/64
    EXPECT_FLOAT_EQ(5.0f,      ValueAt(pCtrl, curveTarget, 0.5f).X);
    EXPECT_FLOAT_EQ(10.0f,     ValueAt(pCtrl, curveTarget, 1.0f).X);
    EXPECT_FLOAT_EQ(6.0f,      ValueAt(pCtrl, curveTarget, 2.0f).X);     // u = 0.5: 7 - 0.75 - 0.25
    EXPECT_FLOAT_EQ(4.375f,    ValueAt(pCtrl, curveTarget, 2.5f).X);     // u = 0.75: 4.9375 - 0.28125 - 0.28125
    EXPECT_FLOAT_EQ(4.0f,      ValueAt(pCtrl, curveTarget, 3.0f).X);
    EXPECT_FLOAT_EQ(4.0f,      ValueAt(pCtrl, curveTarget, 4.0f).X);     // held after the last key

    for (float t : { 0.0f, 0.7f, 1.9f, 3.3f, 4.5f })
        EXPECT_FLOAT_EQ(ValueAt(pCtrl, linearTarget, t).X, ValueAt(pCtrl, cubicTarget, t).X) << "t = " << t;

    EXPECT_TRUE(AlmostEqual(ValueAt(pCtrl, packedTarget, 1.0f, 3), FloatVector4(1.5f, 2.5f, 3.75f, 0.0f)));

    EXPECT_FLOAT_EQ(5.0f,  ValueAt(pCtrl, jumpTarget, 0.5f).X);
    EXPECT_FLOAT_EQ(20.0f, ValueAt(pCtrl, jumpTarget, 1.0f).X);
    EXPECT_FLOAT_EQ(25.0f, ValueAt(pCtrl, jumpTarget, 1.5f).X);

    EXPECT_TRUE(AlmostEqual(ValueAt(pCtrl, nodeTarget, 1.0f, 3), FloatVector4(5.0f, 0.0f, 0.0f, 0.0f)));
    EXPECT_TRUE(AlmostEqual(pInstance->GetNodeTransform(instanceNode).Translation, FloatVector4(5.0f, 0.0f, 0.0f, 1.0f)));
    EXPECT_TRUE(AlmostEqual(ValueAt(pCtrl, rotationTarget, 1.0f, 4), FloatVector4(0.0f, 0.0f, 0.38268343f, 0.92387953f)));
}

// Two keys at the same time change the value instantly, to the later key's value, wherever
// the shared time falls in the track: at the first key, between keys, or at the last key.
TEST(CanvasInterfacesTest, AnimationControllerSharedKeyTimes)
{
    using Canvas::AnimationValueType;
    using Canvas::AnimationInterpolation;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    ModelTables tables(pEngine, "SharedKeyModel");
    tables.AddNode("Node", InvalidIndex);

    const uint32_t firstTarget = tables.AddValueTarget(AnimationValueType::Float);
    const uint32_t lastTarget  = tables.AddValueTarget(AnimationValueType::Float);
    const uint32_t stepTarget  = tables.AddValueTarget(AnimationValueType::Float);

    const float firstTimes[3]  = { 1.0f, 1.0f, 2.0f };
    const float firstValues[3] = { 10.0f, 20.0f, 30.0f };
    const float lastTimes[3]   = { 0.0f, 2.0f, 2.0f };
    const float lastValues[3]  = { 0.0f, 10.0f, 40.0f };
    const float stepTimes[3]   = { 0.0f, 1.0f, 1.0f };
    const float stepValues[3]  = { 5.0f, 6.0f, 7.0f };
    const AnimationInterpolation steps[3] = { AnimationInterpolation::Step, AnimationInterpolation::Step, AnimationInterpolation::Step };
    const Canvas::AnimationTrackDesc tracks[3] =
    {
        Track(AnimationValueType::Float, firstTimes, firstValues, 3),
        Track(AnimationValueType::Float, lastTimes, lastValues, 3),
        Track(AnimationValueType::Float, stepTimes, stepValues, 3, steps),
    };
    const uint32_t targets[3] = { firstTarget, lastTarget, stepTarget };
    const Canvas::AnimationClipDesc clip = Clip("Shared", 3.0f, tracks, targets, 3);
    tables.AddAnimationClip(clip);

    auto pModel = tables.Create();
    ASSERT_NE(pModel.Get(), nullptr);
    Gem::TGemPtr<Canvas::XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "SharedKeyWorld")));
    Gem::TGemPtr<Canvas::XWorldObject> pInstance;
    Canvas::XAnimationController *pCtrl = InstantiateAnimated(pModel.Get(), pWorld.Get(), pInstance);
    ASSERT_NE(pCtrl, nullptr);
    EXPECT_TRUE(Succeeded(pCtrl->Play(0, 0.0f)));

    EXPECT_FLOAT_EQ(10.0f, ValueAt(pCtrl, firstTarget, 0.5f).X);
    EXPECT_FLOAT_EQ(20.0f, ValueAt(pCtrl, firstTarget, 1.0f).X);
    EXPECT_FLOAT_EQ(25.0f, ValueAt(pCtrl, firstTarget, 1.5f).X);

    EXPECT_FLOAT_EQ(5.0f,  ValueAt(pCtrl, lastTarget, 1.0f).X);
    EXPECT_FLOAT_EQ(40.0f, ValueAt(pCtrl, lastTarget, 2.0f).X);
    EXPECT_FLOAT_EQ(40.0f, ValueAt(pCtrl, lastTarget, 2.5f).X);

    EXPECT_FLOAT_EQ(5.0f, ValueAt(pCtrl, stepTarget, 0.5f).X);
    EXPECT_FLOAT_EQ(7.0f, ValueAt(pCtrl, stepTarget, 1.0f).X);
}

// A Value target is zero while no clip drives it.  The application reads it from the
// controller, as many floats as its value type has, including mid-blend.
TEST(CanvasInterfacesTest, AnimationControllerValueTargets)
{
    using namespace Canvas::Math;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    ModelTables tables(pEngine, "WindModel");
    tables.AddNode("Node", InvalidIndex);

    const uint32_t wind = tables.AddValueTarget(Canvas::AnimationValueType::Float2);

    const float times[2]  = { 0.0f, 2.0f };
    const float values[4] = { 0.0f, 0.0f,  2.0f, 4.0f };
    const Canvas::AnimationTrackDesc track = Track(Canvas::AnimationValueType::Float2, times, values, 2);
    const Canvas::AnimationClipDesc gust = Clip("Gust", 4.0f, &track, &wind, 1);
    tables.AddAnimationClip(gust);
    const Canvas::AnimationClipDesc still = Clip("Still", 4.0f, nullptr, nullptr, 0);
    tables.AddAnimationClip(still);

    auto pModel = tables.Create();
    ASSERT_NE(pModel.Get(), nullptr);
    Gem::TGemPtr<Canvas::XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "WindWorld")));
    Gem::TGemPtr<Canvas::XWorldObject> pInstance;
    Canvas::XAnimationController *pCtrl = InstantiateAnimated(pModel.Get(), pWorld.Get(), pInstance);
    ASSERT_NE(pCtrl, nullptr);

    // GetTargetValue writes exactly the target's components and nothing past them.
    EXPECT_EQ(1u, pCtrl->GetTargetCount());
    float value[3] = { -1.0f, -1.0f, -1.0f };
    EXPECT_TRUE(Succeeded(pCtrl->GetTargetValue(wind, value, 2)));
    EXPECT_FLOAT_EQ(0.0f, value[0]);
    EXPECT_FLOAT_EQ(0.0f, value[1]);
    EXPECT_FLOAT_EQ(-1.0f, value[2]);
    EXPECT_EQ(Gem::Result::InvalidArg, pCtrl->GetTargetValue(wind, value, 3));
    EXPECT_EQ(Gem::Result::OutOfRange, pCtrl->GetTargetValue(1, value, 2));
    EXPECT_EQ(Gem::Result::BadPointer, pCtrl->GetTargetValue(wind, nullptr, 2));

    EXPECT_TRUE(Succeeded(pCtrl->PlayByName("Gust", 0.0f)));
    EXPECT_TRUE(Succeeded(pCtrl->Update(1.0f)));
    EXPECT_TRUE(Succeeded(pCtrl->GetTargetValue(wind, value, 2)));
    EXPECT_FLOAT_EQ(1.0f, value[0]);
    EXPECT_FLOAT_EQ(2.0f, value[1]);

    // Halfway through a cross-fade to a clip that does not drive it, the value is halfway back.
    EXPECT_TRUE(Succeeded(pCtrl->PlayByName("Still", 1.0f)));
    EXPECT_TRUE(Succeeded(pCtrl->Update(0.5f)));
    EXPECT_TRUE(Succeeded(pCtrl->GetTargetValue(wind, value, 2)));
    EXPECT_FLOAT_EQ(0.5f, value[0]);
    EXPECT_FLOAT_EQ(1.0f, value[1]);
    EXPECT_TRUE(Succeeded(pCtrl->Update(0.6f)));
    EXPECT_TRUE(Succeeded(pCtrl->GetTargetValue(wind, value, 2)));
    EXPECT_FLOAT_EQ(0.0f, value[0]);
    EXPECT_FLOAT_EQ(0.0f, value[1]);

    EXPECT_TRUE(Succeeded(pCtrl->PlayByName("Gust", 0.0f)));
    EXPECT_TRUE(Succeeded(pCtrl->Update(2.0f)));
    pCtrl->ResetToRestPose();
    EXPECT_TRUE(Succeeded(pCtrl->GetTargetValue(wind, value, 2)));
    EXPECT_FLOAT_EQ(0.0f, value[0]);
    EXPECT_FLOAT_EQ(0.0f, value[1]);
}

// AddAnimationTarget and AddAnimationClip validate their descriptors; a rejected call adds nothing.
TEST(CanvasInterfacesTest, ModelValidatesAnimation)
{
    using Canvas::AnimationValueType;
    using Canvas::AnimationInterpolation;
    using Canvas::AnimationTargetType;

    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    ModelTables tables(pEngine, "ValidationModel");
    const uint32_t node = tables.AddNode("Node", InvalidIndex);

    // A valid model: a translation and a rotation target on the node, two Value targets, and
    // a clip whose track drives the translation.  Each case changes one entry, then restores it.
    const uint32_t translation = 0;
    const uint32_t rotation = 1;
    Canvas::AnimationTargetDesc targets[4] = {};
    targets[translation].Type  = AnimationTargetType::NodeTranslation;
    targets[translation].Index = node;
    targets[rotation].Type     = AnimationTargetType::NodeRotation;
    targets[rotation].Index    = node;
    targets[2].Type      = AnimationTargetType::Value;
    targets[2].ValueType = AnimationValueType::Float;
    targets[3]           = targets[2];   // Value targets are each their own value

    const float times[2]  = { 0.0f, 1.0f };
    const float values[8] = { 0.0f, 0.0f, 0.0f, 1.0f,  0.0f, 0.0f, 0.0f, 1.0f };
    const float tangents[12] = {};
    const AnimationInterpolation unknown[2] = { AnimationInterpolation::Linear, static_cast<AnimationInterpolation>(3) };
    const AnimationInterpolation cubic[2] = { AnimationInterpolation::Cubic, AnimationInterpolation::Linear };
    Canvas::AnimationTrackDesc track = Track(AnimationValueType::Float3, times, values, 2);
    uint32_t trackTarget = translation;
    Canvas::AnimationClipDesc clip = Clip("Clip", 1.0f, &track, &trackTarget, 1);

    Canvas::ModelDesc desc = tables.Desc();
    desc.AnimationTargetCount = 4;
    desc.pAnimationTargets    = targets;
    desc.AnimationClipCount   = 1;
    desc.pAnimationClips      = &clip;
    EXPECT_TRUE(Succeeded(TryCreateModel(pEngine, desc)));

    // A target's type is known, and a Value target's value type.
    targets[translation].Type = static_cast<AnimationTargetType>(7);
    EXPECT_EQ(Gem::Result::InvalidArg, TryCreateModel(pEngine, desc));
    targets[translation].Type = AnimationTargetType::NodeTranslation;
    targets[2].ValueType = static_cast<AnimationValueType>(5);
    EXPECT_EQ(Gem::Result::InvalidArg, TryCreateModel(pEngine, desc));
    targets[2].ValueType = AnimationValueType::Float;

    // A target's node exists, and there is one target of each type per node.
    targets[translation].Index = 7;
    EXPECT_EQ(Gem::Result::OutOfRange, TryCreateModel(pEngine, desc));
    targets[translation].Index = node;
    targets[rotation].Type = AnimationTargetType::NodeTranslation;
    EXPECT_EQ(Gem::Result::AlreadyExists, TryCreateModel(pEngine, desc));
    targets[rotation].Type = AnimationTargetType::NodeRotation;

    // A clip needs its track and target arrays, and each track its keys.
    clip.pTrackTargets = nullptr;
    EXPECT_EQ(Gem::Result::BadPointer, TryCreateModel(pEngine, desc));
    clip.pTrackTargets = &trackTarget;
    track.pTimes = nullptr;
    EXPECT_EQ(Gem::Result::BadPointer, TryCreateModel(pEngine, desc));
    track.pTimes = times;

    // A track's value type and interpolation are known, its key times are in order, and it drives
    // an existing target of its value type.
    track.ValueType = static_cast<AnimationValueType>(5);
    EXPECT_EQ(Gem::Result::InvalidArg, TryCreateModel(pEngine, desc));
    track.ValueType = AnimationValueType::Float3;
    track.pInterpolations = unknown;
    EXPECT_EQ(Gem::Result::InvalidArg, TryCreateModel(pEngine, desc));
    track.pInterpolations = nullptr;
    const float unsorted[2] = { 1.0f, 0.0f };
    track.pTimes = unsorted;
    EXPECT_EQ(Gem::Result::InvalidArg, TryCreateModel(pEngine, desc));
    track.pTimes = times;
    trackTarget = 4;
    EXPECT_EQ(Gem::Result::OutOfRange, TryCreateModel(pEngine, desc));
    trackTarget = rotation;
    EXPECT_EQ(Gem::Result::InvalidArg, TryCreateModel(pEngine, desc));
    trackTarget = translation;

    // A clip drives each target with at most one track.
    const Canvas::AnimationTrackDesc twoTracks[2] = { track, track };
    const uint32_t sameTarget[2] = { translation, translation };
    const Canvas::AnimationClipDesc twice = Clip("Twice", 1.0f, twoTracks, sameTarget, 2);
    desc.pAnimationClips = &twice;
    EXPECT_EQ(Gem::Result::InvalidArg, TryCreateModel(pEngine, desc));
    desc.pAnimationClips = &clip;

    // A track with a cubic key needs its tangents, whatever its value type.
    track.pInterpolations = cubic;
    EXPECT_EQ(Gem::Result::BadPointer, TryCreateModel(pEngine, desc));
    track.pTangents = tangents;
    EXPECT_TRUE(Succeeded(TryCreateModel(pEngine, desc)));
    trackTarget = rotation;
    track.ValueType = AnimationValueType::Quaternion;
    EXPECT_TRUE(Succeeded(TryCreateModel(pEngine, desc)));
}

// A world object makes the scene elements on its nodes, holds them in the order they were made,
// and takes them off; each element knows its world object and node.
TEST(CanvasInterfacesTest, WorldObjectSceneElements)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    Gem::TGemPtr<Canvas::XWorld> pWorld;
    ASSERT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "ElementWorld")));
    Canvas::XSceneGraph *pScene = pWorld->GetSceneGraph();

    // A lone light is on node 0 of a world object of its own
    Gem::TGemPtr<Canvas::XWorldObject> pSun, pPlayer, pOther;
    ASSERT_TRUE(Succeeded(pScene->EmplaceWorldObject(nullptr, "Sun", &pSun)));
    Gem::TGemPtr<Canvas::XLight> pSunLight;
    ASSERT_TRUE(Succeeded(pSun->EmplaceLight(Canvas::LightDesc{ Canvas::LightType::Directional }, 0, "SunLight", &pSunLight)));
    EXPECT_EQ(pSun.Get(), pSunLight->GetWorldObject());
    EXPECT_EQ(0u, pSunLight->GetNode());
    EXPECT_STREQ("SunLight", pSunLight->GetName());

    // A chase camera on a boom appended to the player, and a mesh on its root node
    ASSERT_TRUE(Succeeded(pScene->EmplaceWorldObject(nullptr, "Player", &pPlayer)));
    uint32_t boom = InvalidIndex;
    ASSERT_TRUE(Succeeded(pPlayer->AppendNode(0, "CameraBoom", Canvas::Transform{}, &boom)));
    Gem::TGemPtr<Canvas::XCamera> pChaseCam;
    ASSERT_TRUE(Succeeded(pPlayer->EmplaceCamera(Canvas::CameraDesc{}, boom, "ChaseCam", &pChaseCam)));
    ASSERT_TRUE(Succeeded(pPlayer->EmplaceMeshInstance(nullptr, 0, "Body", nullptr)));
    EXPECT_EQ(pPlayer.Get(), pChaseCam->GetWorldObject());
    EXPECT_EQ(boom, pChaseCam->GetNode());
    ASSERT_EQ(2u, pPlayer->GetElementCount());
    EXPECT_EQ(static_cast<Canvas::XSceneElement *>(pChaseCam.Get()), pPlayer->GetElement(0));
    EXPECT_STREQ("Body", pPlayer->GetElement(1)->GetName());
    EXPECT_EQ(nullptr, pPlayer->GetElement(2));

    // An element is made only on one of the world object's nodes
    Gem::TGemPtr<Canvas::XCamera> pNone;
    pNone = pChaseCam;
    EXPECT_EQ(Gem::Result::InvalidArg, pPlayer->EmplaceCamera(Canvas::CameraDesc{}, 2, nullptr, &pNone));
    EXPECT_EQ(nullptr, pNone.Get());
    EXPECT_EQ(2u, pPlayer->GetElementCount());

    // An element is taken off only by its own world object, which releases it
    ASSERT_TRUE(Succeeded(pScene->EmplaceWorldObject(nullptr, "Other", &pOther)));
    EXPECT_EQ(Gem::Result::InvalidArg, pOther->RemoveSceneElement(pChaseCam));
    EXPECT_EQ(Gem::Result::InvalidArg, pPlayer->RemoveSceneElement(nullptr));
    ASSERT_TRUE(Succeeded(pPlayer->RemoveSceneElement(pChaseCam)));
    EXPECT_EQ(nullptr, pChaseCam->GetWorldObject());
    EXPECT_EQ(InvalidIndex, pChaseCam->GetNode());
    ASSERT_EQ(1u, pPlayer->GetElementCount());
    EXPECT_STREQ("Body", pPlayer->GetElement(0)->GetName());
    EXPECT_EQ(Gem::Result::InvalidArg, pPlayer->RemoveSceneElement(pChaseCam));
    EXPECT_TRUE(Succeeded(pWorld->Update(0.0f)));
}

// An instance's root node, node 0, is the instance root, and model node i is its node i + 1,
// with the model's elements on the matching nodes.
TEST(CanvasInterfacesTest, WorldObjectInstanceNodes)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    ModelTables tables(pEngine, "Car");
    const uint32_t body  = tables.AddNode("Body", InvalidIndex);
    const uint32_t mount = tables.AddNode("DashCamMount", body);
    tables.AddNode("Wheel", body);
    Canvas::ModelCameraDesc camera;
    camera.Name = "DashCam";
    camera.NodeIndex = mount;
    tables.AddCamera(camera);
    auto pModel = tables.Create();
    ASSERT_NE(nullptr, pModel.Get());

    Gem::TGemPtr<Canvas::XWorld> pWorld;
    ASSERT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "InstanceWorld")));
    Gem::TGemPtr<Canvas::XWorldObject> pCar;
    ASSERT_TRUE(Succeeded(pWorld->GetSceneGraph()->EmplaceWorldObject(pModel, "Car1", &pCar)));
    ASSERT_EQ(4u, pCar->GetNodeCount());
    EXPECT_STREQ("Car1", pCar->GetNodeName(0));
    EXPECT_STREQ("Body", pCar->GetNodeName(body + 1));
    EXPECT_STREQ("DashCamMount", pCar->GetNodeName(mount + 1));
    EXPECT_EQ(0u, pCar->GetNodeParent(body + 1));
    EXPECT_EQ(body + 1, pCar->GetNodeParent(mount + 1));
    EXPECT_EQ(mount + 1, pCar->FindNode("DashCamMount"));

    ASSERT_EQ(1u, pCar->GetElementCount());
    Canvas::XSceneElement *pDashCam = pCar->GetElement(0);
    EXPECT_STREQ("DashCam", pDashCam->GetName());
    EXPECT_EQ(pCar.Get(), pDashCam->GetWorldObject());
    EXPECT_EQ(mount + 1, pDashCam->GetNode());

    // Appended nodes follow the model's
    uint32_t extra = InvalidIndex;
    ASSERT_TRUE(Succeeded(pCar->AppendNode(body + 1, "Spoiler", Canvas::Transform{}, &extra)));
    EXPECT_EQ(4u, extra);
}

// An instance of a model with clips holds its own animation controller; an instance of a
// model without clips, and a world object the app builds, hold none.
TEST(CanvasInterfacesTest, WorldObjectAnimationController)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    ModelTables animatedTables(pEngine, "Animated");
    animatedTables.AddNode("Node", InvalidIndex);
    const uint32_t target = animatedTables.AddValueTarget(Canvas::AnimationValueType::Float);
    const float times[1]  = { 0.0f };
    const float values[1] = { 1.0f };
    const Canvas::AnimationTrackDesc track = Track(Canvas::AnimationValueType::Float, times, values, 1);
    const Canvas::AnimationClipDesc clip = Clip("Clip", 1.0f, &track, &target, 1);
    animatedTables.AddAnimationClip(clip);
    auto pAnimated = animatedTables.Create();
    ASSERT_NE(pAnimated.Get(), nullptr);

    ModelTables stillTables(pEngine, "Still");
    stillTables.AddNode("Node", InvalidIndex);
    auto pStill = stillTables.Create();
    ASSERT_NE(pStill.Get(), nullptr);

    Gem::TGemPtr<Canvas::XWorld> pWorld;
    EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "ReuseWorld")));
    Gem::TGemPtr<Canvas::XWorldObject> pFirst, pSecond, pStillInstance, pBuilt;
    Canvas::XAnimationController *pFirstCtrl = InstantiateAnimated(pAnimated.Get(), pWorld.Get(), pFirst);
    Canvas::XAnimationController *pSecondCtrl = InstantiateAnimated(pAnimated.Get(), pWorld.Get(), pSecond);
    EXPECT_NE(pFirstCtrl, nullptr);
    EXPECT_NE(pSecondCtrl, nullptr);
    EXPECT_TRUE(pFirstCtrl != pSecondCtrl);
    EXPECT_EQ(InstantiateAnimated(pStill.Get(), pWorld.Get(), pStillInstance), nullptr);
    EXPECT_NE(pStillInstance.Get(), nullptr);

    ASSERT_TRUE(Succeeded(pWorld->GetSceneGraph()->EmplaceWorldObject(nullptr, "Built", &pBuilt)));
    EXPECT_EQ(pBuilt->GetAnimationController(), nullptr);

    // A world object updates the controller it holds, while the world object is
    // active, placed or not
    ASSERT_TRUE(Succeeded(pFirstCtrl->Play(0, 0.0f)));
    ASSERT_TRUE(Succeeded(pWorld->Update(0.25f)));
    EXPECT_FLOAT_EQ(0.25f, pFirstCtrl->GetTime());
    ASSERT_TRUE(Succeeded(pWorld->GetSceneGraph()->DeactivateObject(pFirst)));
    ASSERT_TRUE(Succeeded(pWorld->Update(0.25f)));
    EXPECT_FLOAT_EQ(0.25f, pFirstCtrl->GetTime());
    ASSERT_TRUE(Succeeded(pWorld->GetSceneGraph()->ActivateObject(pFirst)));
    ASSERT_TRUE(Succeeded(pWorld->Update(0.25f)));
    EXPECT_FLOAT_EQ(0.5f, pFirstCtrl->GetTime());
}


TEST(CanvasInterfacesTest, GameSessionEmplace)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);

    // An Emplace method's output pointer is optional
    EXPECT_TRUE(Succeeded(pEngine->EmplaceGameSession("Unreferenced", nullptr)));

    // A game session's worlds and UI graphs use the engine's graphics device, its renderer's device
    Gem::TGemPtr<Canvas::XGameSession> pSession;
    ASSERT_TRUE(Succeeded(pEngine->EmplaceGameSession("Game", &pSession)));
    EXPECT_STREQ("Game", pSession->GetName());
    Gem::TGemPtr<Canvas::XGameSession> pUnnamed;
    ASSERT_TRUE(Succeeded(pEngine->EmplaceGameSession(nullptr, &pUnnamed)));
    EXPECT_STREQ("GameSession", pUnnamed->GetName());
    Gem::TGemPtr<Canvas::XWorld> pWorld;
    ASSERT_TRUE(Succeeded(pSession->EmplaceWorld("World", &pWorld)));
    EXPECT_EQ(pDevice.Get(), pWorld->GetDevice());
    Gem::TGemPtr<Canvas::XUIGraph> pGraph;
    ASSERT_TRUE(Succeeded(pSession->EmplaceUIGraph(&pGraph)));
    EXPECT_EQ(pDevice.Get(), pGraph->GetDevice());
    EXPECT_EQ(pDevice.Get(), pEngine->GetRenderer()->GetDevice());

    // An engine created with no graphics backend has no device for worlds or UI graphs
    Gem::TGemPtr<XEngine> pBareEngine;
    ASSERT_TRUE(Succeeded(Canvas::CreateEngine(Canvas::EngineDesc{}, &pBareEngine)));
    EXPECT_EQ(nullptr, pBareEngine->GetGfxDevice());
    EXPECT_EQ(nullptr, pBareEngine->GetRenderer());
    Gem::TGemPtr<Canvas::XGameSession> pBareSession;
    ASSERT_TRUE(Succeeded(pBareEngine->EmplaceGameSession("Bare", &pBareSession)));
    Canvas::XWorld *pNoWorld = reinterpret_cast<Canvas::XWorld *>(uintptr_t(1));
    EXPECT_EQ(Gem::Result::Unavailable, pBareSession->EmplaceWorld(nullptr, &pNoWorld));
    EXPECT_EQ(nullptr, pNoWorld);
    Canvas::XUIGraph *pNoGraph = reinterpret_cast<Canvas::XUIGraph *>(uintptr_t(1));
    EXPECT_EQ(Gem::Result::Unavailable, pBareSession->EmplaceUIGraph(&pNoGraph));
    EXPECT_EQ(nullptr, pNoGraph);

    // Each Remove takes only what is in its game session
    Gem::TGemPtr<Canvas::XGameSession> pOther;
    ASSERT_TRUE(Succeeded(pEngine->EmplaceGameSession("Other", &pOther)));
    EXPECT_EQ(Gem::Result::NotFound, pOther->RemoveWorld(pWorld));
    EXPECT_EQ(Gem::Result::NotFound, pOther->RemoveUIGraph(pGraph));
    EXPECT_TRUE(Succeeded(pSession->RemoveUIGraph(pGraph)));
    EXPECT_EQ(Gem::Result::NotFound, pSession->RemoveUIGraph(pGraph));

    // A game session is removed from its engine once
    EXPECT_TRUE(Succeeded(pEngine->RemoveGameSession(pOther)));
    EXPECT_EQ(Gem::Result::NotFound, pEngine->RemoveGameSession(pOther));
    EXPECT_EQ(Gem::Result::BadPointer, pEngine->RemoveGameSession(nullptr));
}

TEST(CanvasInterfacesTest, GameSessionActiveWorld)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    Gem::TGemPtr<Canvas::XGameSession> pSession;
    ASSERT_TRUE(Succeeded(pEngine->EmplaceGameSession("Game", &pSession)));

    Gem::TGemPtr<Canvas::XWorld> pFirst;
    Gem::TGemPtr<Canvas::XWorld> pSecond;
    ASSERT_TRUE(Succeeded(pSession->EmplaceWorld("First", &pFirst)));
    ASSERT_TRUE(Succeeded(pSession->EmplaceWorld("Second", &pSecond)));

    // A game session has no active world before its first activation, which takes effect at its next
    // update
    EXPECT_EQ(nullptr, pSession->GetActiveWorld());
    ASSERT_TRUE(Succeeded(pSession->ActivateWorld(pFirst)));
    EXPECT_EQ(nullptr, pSession->GetActiveWorld());
    ASSERT_TRUE(Succeeded(pEngine->Update(0.0f)));
    EXPECT_EQ(pFirst.Get(), pSession->GetActiveWorld());

    // Only the session's own worlds activate
    Gem::TGemPtr<Canvas::XWorld> pForeign;
    ASSERT_TRUE(Succeeded(CreateTestWorld(pEngine, &pForeign, "Foreign")));
    EXPECT_EQ(Gem::Result::NotFound, pSession->ActivateWorld(pForeign));
    EXPECT_EQ(Gem::Result::BadPointer, pSession->ActivateWorld(nullptr));

    // Removing a world cancels its pending activation
    ASSERT_TRUE(Succeeded(pSession->ActivateWorld(pSecond)));
    ASSERT_TRUE(Succeeded(pSession->RemoveWorld(pSecond)));
    EXPECT_EQ(Gem::Result::NotFound, pSession->RemoveWorld(pSecond));
    ASSERT_TRUE(Succeeded(pEngine->Update(0.0f)));
    EXPECT_EQ(pFirst.Get(), pSession->GetActiveWorld());

    // Removing the active world leaves the game session with no active world
    ASSERT_TRUE(Succeeded(pSession->RemoveWorld(pFirst)));
    EXPECT_EQ(nullptr, pSession->GetActiveWorld());
    ASSERT_TRUE(Succeeded(pEngine->Update(0.0f)));
    EXPECT_EQ(nullptr, pSession->GetActiveWorld());

    // A game session removed from its engine keeps its worlds, and is no longer updated
    Gem::TGemPtr<Canvas::XWorld> pThird;
    ASSERT_TRUE(Succeeded(pSession->EmplaceWorld("Third", &pThird)));
    ASSERT_TRUE(Succeeded(pSession->ActivateWorld(pThird)));
    ASSERT_TRUE(Succeeded(pEngine->RemoveGameSession(pSession)));
    ASSERT_TRUE(Succeeded(pEngine->Update(0.0f)));
    EXPECT_EQ(nullptr, pSession->GetActiveWorld());
    EXPECT_TRUE(Succeeded(pSession->ActivateWorld(pThird)));
}

TEST(CanvasInterfacesTest, EngineUpdate)
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestEngineAndDevice(pEngine, pDevice);
    Gem::TGemPtr<Canvas::XGameSession> pSession;
    ASSERT_TRUE(Succeeded(pEngine->EmplaceGameSession("Game", &pSession)));

    // Two worlds, each with a car due for removal once its elevator is removed; only the
    // active world's update deletes them
    auto makeElevatorWorld = [&](const char *name, Gem::TGemPtr<Canvas::XWorld> &pWorld)
    {
        ASSERT_TRUE(Succeeded(pSession->EmplaceWorld(name, &pWorld)));
        Gem::TGemPtr<Canvas::XWorldObject> pElevator, pCar;
        EmplaceObject(pWorld, "Elevator", nullptr, 0, pElevator);
        EmplaceObject(pWorld, "Car", pElevator, 0, pCar);
        ASSERT_TRUE(Succeeded(pWorld->GetSceneGraph()->SetUniqueName(pCar, "Car")));
        ASSERT_TRUE(Succeeded(pWorld->GetSceneGraph()->RemoveWorldObject(pElevator)));
    };
    Gem::TGemPtr<Canvas::XWorld> pActive, pInactive;
    makeElevatorWorld("Active", pActive);
    makeElevatorWorld("Inactive", pInactive);
    ASSERT_TRUE(Succeeded(pSession->ActivateWorld(pActive)));

    // The session's own UI graph is updated after its active world, which sizes its root node
    Gem::TGemPtr<Canvas::XUIGraph> pConsole;
    ASSERT_TRUE(Succeeded(pSession->EmplaceUIGraph(&pConsole)));
    ASSERT_TRUE(Succeeded(pConsole->SetBounds({ 0, 0, 300, 100 })));

    // XEngine::Update may not be called from inside itself, such as from an event handler
    Gem::Result nested = Gem::Result::Success;
    WorldEventRecorder listener;
    listener.onEvent = [&] { nested = pEngine->Update(0.0f); };
    ASSERT_TRUE(Succeeded(listener.Listen(pActive)));

    ASSERT_TRUE(Succeeded(pEngine->Update(0.0f)));
    EXPECT_EQ(nullptr, pActive->GetSceneGraph()->FindObject("Car"));
    EXPECT_NE(nullptr, pInactive->GetSceneGraph()->FindObject("Car"));
    EXPECT_EQ(300.0f, pConsole->GetRootNode()->GetSize().X);
    EXPECT_EQ(std::vector<std::string>({ "parent removed Car", "object removed Elevator", "object removed Car" }), listener.events);
    EXPECT_EQ(Gem::Result::Unavailable, nested);
}

}
