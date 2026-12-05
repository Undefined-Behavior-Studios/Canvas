//================================================================================================
// CanvasEventsTest - event types, handlers, delivery, and routing
//================================================================================================

#include "pch.h"

#include <functional>
#include <utility>

namespace CanvasUnitTest
{
namespace
{

enum class Swing { Inward, Outward };

// An event type with an argument of each kind a struct member can hold
struct DoorOpenedEvent
{
    bool Locked = false;
    int32_t Count = 0;
    float Speed = 0.0f;
    float Tint[4] = {};
    const char *Label = nullptr;
    const char *Sound = nullptr;
    Swing Direction = Swing::Inward;
    Canvas::XSceneNode *Hinge = nullptr;
    Canvas::XCanvasElement *Opener = nullptr;
    float Offset[2] = {};

    static void Describe(Canvas::EventTypeBuilder<DoorOpenedEvent> &type)
    {
        type.Name("Opened")
            .Arg("Locked", &DoorOpenedEvent::Locked)
            .Arg("Count", &DoorOpenedEvent::Count)
            .Arg("Speed", &DoorOpenedEvent::Speed)
            .Arg("Tint", &DoorOpenedEvent::Tint, Canvas::ValueType::Color)
            .Arg("Label", &DoorOpenedEvent::Label)
            .Arg("Sound", &DoorOpenedEvent::Sound, Canvas::ValueType::AssetPath)
            .Arg("Direction", &DoorOpenedEvent::Direction, { "Inward", "Outward" })
            .Arg("Hinge", &DoorOpenedEvent::Hinge)
            .Arg("Opener", &DoorOpenedEvent::Opener)
            .Arg("Offset", &DoorOpenedEvent::Offset);
    }
};

// A bubbling event type with no arguments
struct PressedEvent
{
    static void Describe(Canvas::EventTypeBuilder<PressedEvent> &type)
    {
        type.Name("Pressed").Bubbles();
    }
};

// A non-bubbling event type with one argument
struct PingEvent
{
    int32_t Value = 0;

    static void Describe(Canvas::EventTypeBuilder<PingEvent> &type)
    {
        type.Name("Ping").Arg("Value", &PingEvent::Value);
    }
};

// A handler that counts its calls, expires when told to, and reports its destruction.  The first
// IsExpired call runs OnIsExpired.
class TestHandler : public Gem::TGeneric<Canvas::XEventHandler>
{
public:
    int Calls = 0;
    bool Expired = false;
    bool *pDestroyed = nullptr;
    std::function<void()> OnIsExpired;

    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(Canvas::XEventHandler)
    END_GEM_INTERFACE_MAP()

    void Initialize() {}
    ~TestHandler()
    {
        if (pDestroyed)
            *pDestroyed = true;
    }

    GEMMETHOD_(void, Invoke)(const Canvas::Event &, Canvas::EventState &) final { ++Calls; }
    GEMMETHOD_(bool, IsExpired)() final
    {
        if (auto onIsExpired = std::exchange(OnIsExpired, nullptr))
            onIsExpired();
        return Expired;
    }
};

Gem::TGemPtr<TestHandler> MakeTestHandler(bool *pDestroyed = nullptr)
{
    Gem::TGemPtr<TestHandler> pHandler;
    EXPECT_TRUE(Succeeded(Gem::TGenericImpl<TestHandler>::Create(&pHandler)));
    pHandler->pDestroyed = pDestroyed;
    return pHandler;
}

Gem::TGemPtr<Canvas::XEventSource> GetSource(Gem::XGeneric *pObject)
{
    Gem::TGemPtr<Canvas::XEventSource> pSource;
    EXPECT_TRUE(Succeeded(pObject->QueryInterface(&pSource)));
    return pSource;
}

Canvas::Value IntValue(int32_t value)
{
    Canvas::Value v = {};
    v.Type = Canvas::ValueType::Int;
    v.Int = value;
    return v;
}

} // anonymous namespace

TEST(CanvasEventsTest, EventTypeRegistration)
{
    Gem::TGemPtr<Canvas::XCanvas> pCanvas;
    ASSERT_TRUE(Succeeded(Canvas::CreateCanvas(nullptr, &pCanvas)));

    // Canvas registers the world events
    Canvas::EventTypeId id = 0;
    EXPECT_TRUE(Succeeded(pCanvas->FindEventType("ParentReleased", &id)));
    EXPECT_NE(0u, id);
    EXPECT_TRUE(Succeeded(pCanvas->FindEventType("ActiveCameraLost", &id)));
    EXPECT_EQ(Gem::Result::NotFound, pCanvas->FindEventType("Opened", &id));
    EXPECT_EQ(0u, id);

    // Registering a type again with the same desc returns the same id
    Canvas::EventTypeId opened = 0, again = 0;
    ASSERT_TRUE(Succeeded(Canvas::RegisterEventType<DoorOpenedEvent>(pCanvas, &opened)));
    ASSERT_TRUE(Succeeded(Canvas::RegisterEventType<DoorOpenedEvent>(pCanvas, &again)));
    EXPECT_NE(0u, opened);
    EXPECT_EQ(opened, again);
    ASSERT_TRUE(Succeeded(pCanvas->FindEventType("Opened", &id)));
    EXPECT_EQ(opened, id);

    // A desc that differs from the registered one fails
    Canvas::EventArgDesc speed = { "Speed", Canvas::ValueType::Float, 0, nullptr };
    Canvas::EventTypeDesc other = { "Opened", false, 1, &speed };
    EXPECT_EQ(Gem::Result::InvalidArg, pCanvas->RegisterEventType(other, &id));
    other.Name = "Closed";
    ASSERT_TRUE(Succeeded(pCanvas->RegisterEventType(other, nullptr)));
    other.Bubbles = true;
    EXPECT_EQ(Gem::Result::InvalidArg, pCanvas->RegisterEventType(other, &id));

    // Malformed descs fail
    const char *const swings[] = { "Inward", "Outward" };
    Canvas::EventArgDesc enumArg = { "Swing", Canvas::ValueType::Enum, 0, nullptr };
    Canvas::EventArgDesc floatWithNames = { "Speed", Canvas::ValueType::Float, 2, swings };
    Canvas::EventArgDesc twice[] = { speed, speed };
    Canvas::EventTypeDesc bad = { "", false, 0, nullptr };
    EXPECT_EQ(Gem::Result::InvalidArg, pCanvas->RegisterEventType(bad, &id));
    bad = { "Bad", false, 1, &enumArg };
    EXPECT_EQ(Gem::Result::InvalidArg, pCanvas->RegisterEventType(bad, &id));
    bad = { "Bad", false, 1, &floatWithNames };
    EXPECT_EQ(Gem::Result::InvalidArg, pCanvas->RegisterEventType(bad, &id));
    bad = { "Bad", false, 2, twice };
    EXPECT_EQ(Gem::Result::InvalidArg, pCanvas->RegisterEventType(bad, &id));
    bad = { "Bad", false, 1, nullptr };
    EXPECT_EQ(Gem::Result::InvalidArg, pCanvas->RegisterEventType(bad, &id));
    EXPECT_EQ(Gem::Result::NotFound, pCanvas->FindEventType("Bad", &id));
}

TEST(CanvasEventsTest, HandlerRules)
{
    Gem::TGemPtr<Canvas::XCanvas> pCanvas;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestCanvasAndDevice(pCanvas, pDevice);
    Gem::TGemPtr<Canvas::XWorld> pWorld;
    ASSERT_TRUE(Succeeded(pCanvas->CreateWorld(pDevice, &pWorld, "World")));
    Gem::TGemPtr<Canvas::XWorldObject> pDoor;
    ASSERT_TRUE(Succeeded(pCanvas->CreateWorldObject(nullptr, &pDoor, "Door")));
    ASSERT_TRUE(Succeeded(pWorld->AddWorldObject(pDoor)));
    Gem::TGemPtr<Canvas::XEventSource> pSource = GetSource(pDoor);
    EXPECT_EQ(pCanvas.Get(), pSource->GetCanvas());

    auto handler = [](const Canvas::Event &, Canvas::EventState &, const PingEvent &) {};

    // A type that is not registered with the source's canvas
    EXPECT_EQ(Gem::Result::NotFound, Canvas::AddHandler<PingEvent>(pDoor, handler));
    EXPECT_EQ(Gem::Result::NotFound, Canvas::RaiseEvent(pDoor.Get(), PingEvent{}));
    Canvas::EventTypeId ping = 0;
    ASSERT_TRUE(Succeeded(Canvas::RegisterEventType<PingEvent>(pCanvas, &ping)));

    // An object that is not an event source
    Gem::TGemPtr<Canvas::XCamera> pCamera;
    ASSERT_TRUE(Succeeded(pCanvas->CreateCamera(&pCamera, "Camera")));
    EXPECT_EQ(Gem::Result::NoInterface, Canvas::AddHandler<PingEvent>(pCamera, handler));

    // Adding and removing
    Gem::TGemPtr<TestHandler> pHandler = MakeTestHandler();
    EXPECT_EQ(Gem::Result::NotFound, pSource->AddHandler(ping + 1000, pHandler));
    EXPECT_EQ(Gem::Result::InvalidArg, pSource->AddHandler(ping, pHandler, Canvas::EventPhase::Target));
    EXPECT_EQ(Gem::Result::BadPointer, pSource->AddHandler(ping, nullptr));
    ASSERT_TRUE(Succeeded(pSource->AddHandler(ping, pHandler)));
    EXPECT_EQ(Gem::Result::AlreadyExists, pSource->AddHandler(ping, pHandler));
    ASSERT_TRUE(Succeeded(pSource->AddHandler(ping, pHandler, Canvas::EventPhase::Preview)));
    EXPECT_EQ(Gem::Result::NotFound, pSource->RemoveHandler(ping + 1000, pHandler));

    // A source's own event is delivered to its Preview and Bubble handlers
    ASSERT_TRUE(Succeeded(Canvas::RaiseEvent(pDoor.Get(), PingEvent{ 1 })));
    EXPECT_EQ(2, pHandler->Calls);
    ASSERT_TRUE(Succeeded(pSource->RemoveHandler(ping, pHandler, Canvas::EventPhase::Preview)));
    EXPECT_EQ(Gem::Result::NotFound, pSource->RemoveHandler(ping, pHandler, Canvas::EventPhase::Preview));
    ASSERT_TRUE(Succeeded(Canvas::RaiseEvent(pDoor.Get(), PingEvent{ 1 })));
    EXPECT_EQ(3, pHandler->Calls);

    // A handler that AddHandler builds is returned for removal
    Gem::TGemPtr<Canvas::XEventHandler> pBuilt;
    int builtCalls = 0;
    ASSERT_TRUE(Succeeded(Canvas::AddHandler<PingEvent>(pDoor,
        [&](const Canvas::Event &, Canvas::EventState &, const PingEvent &) { ++builtCalls; }, &pBuilt)));
    ASSERT_NE(nullptr, pBuilt.Get());
    EXPECT_FALSE(pBuilt->IsExpired());
    ASSERT_TRUE(Succeeded(Canvas::RaiseEvent(pDoor.Get(), PingEvent{ 1 })));
    ASSERT_TRUE(Succeeded(pSource->RemoveHandler(ping, pBuilt)));
    ASSERT_TRUE(Succeeded(Canvas::RaiseEvent(pDoor.Get(), PingEvent{ 1 })));
    EXPECT_EQ(1, builtCalls);
    EXPECT_EQ(5, pHandler->Calls);

    // Releasing the source releases its handlers, calling none
    bool destroyed = false;
    {
        Gem::TGemPtr<TestHandler> pHeld = MakeTestHandler(&destroyed);
        ASSERT_TRUE(Succeeded(pSource->AddHandler(ping, pHeld)));
    }
    EXPECT_FALSE(destroyed);
    pSource = nullptr;
    pDoor = nullptr;
    pWorld = nullptr;
    EXPECT_TRUE(destroyed);
}

TEST(CanvasEventsTest, Arguments)
{
    Gem::TGemPtr<Canvas::XCanvas> pCanvas;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestCanvasAndDevice(pCanvas, pDevice);
    Gem::TGemPtr<Canvas::XWorld> pWorld;
    ASSERT_TRUE(Succeeded(pCanvas->CreateWorld(pDevice, &pWorld, "World")));
    Canvas::EventTypeId opened = 0;
    ASSERT_TRUE(Succeeded(Canvas::RegisterEventType<DoorOpenedEvent>(pCanvas, &opened)));
    Gem::TGemPtr<Canvas::XWorldObject> pDoor;
    ASSERT_TRUE(Succeeded(pCanvas->CreateWorldObject(nullptr, &pDoor, "Door")));
    ASSERT_TRUE(Succeeded(pWorld->AddWorldObject(pDoor)));
    Gem::TGemPtr<Canvas::XSceneNode> pHinge;
    ASSERT_TRUE(Succeeded(pCanvas->CreateSceneNode(&pHinge, "Hinge")));
    Gem::TGemPtr<Canvas::XEventSource> pSource = GetSource(pDoor);

    // A handler receives the struct's members, the event, and its state
    DoorOpenedEvent sent;
    sent.Locked = true;
    sent.Count = -3;
    sent.Speed = 2.5f;
    sent.Tint[0] = 0.25f;
    sent.Tint[1] = 0.5f;
    sent.Tint[2] = 0.75f;
    sent.Tint[3] = 1.0f;
    sent.Label = "Front";
    sent.Sound = "Doors/creak.wav";
    sent.Direction = Swing::Outward;
    sent.Hinge = pHinge;
    sent.Opener = pDoor;
    sent.Offset[0] = 3.0f;
    sent.Offset[1] = -4.0f;

    int calls = 0;
    ASSERT_TRUE(Succeeded(Canvas::AddHandler<DoorOpenedEvent>(pDoor,
        [&](const Canvas::Event &event, Canvas::EventState &state, const DoorOpenedEvent &args)
        {
            ++calls;
            EXPECT_EQ(opened, event.Type);
            EXPECT_EQ(pSource.Get(), event.pSource);
            EXPECT_EQ(10u, event.ArgCount);
            EXPECT_EQ(pSource.Get(), state.pCurrent);
            EXPECT_EQ(Canvas::EventPhase::Target, state.Phase);
            EXPECT_FALSE(state.Handled);
            EXPECT_TRUE(args.Locked);
            EXPECT_EQ(-3, args.Count);
            EXPECT_EQ(2.5f, args.Speed);
            EXPECT_EQ(0.75f, args.Tint[2]);
            EXPECT_EQ(1.0f, args.Tint[3]);
            EXPECT_EQ(-4.0f, args.Offset[1]);
            EXPECT_EQ(0.0f, event.pArgs[9].Vector[2]);
            EXPECT_EQ(0.0f, event.pArgs[9].Vector[3]);
            EXPECT_STREQ("Front", args.Label);
            EXPECT_STREQ("Doors/creak.wav", args.Sound);
            EXPECT_EQ(Swing::Outward, args.Direction);
            EXPECT_EQ(pHinge.Get(), args.Hinge);
            EXPECT_EQ(static_cast<Canvas::XCanvasElement *>(pDoor.Get()), args.Opener);
        })));
    ASSERT_TRUE(Succeeded(Canvas::RaiseEvent(pDoor.Get(), sent)));
    EXPECT_EQ(1, calls);

    // Arguments that do not match the type fail, and deliver nothing
    Canvas::Value values[10] = {};
    Canvas::Detail::GetEventType<DoorOpenedEvent>().WriteArgs(sent, values);
    EXPECT_EQ(Gem::Result::InvalidArg, pSource->RaiseEvent(opened, 9, values));
    EXPECT_EQ(Gem::Result::InvalidArg, pSource->RaiseEvent(opened, 10, nullptr));
    values[2].Type = Canvas::ValueType::Int;
    EXPECT_EQ(Gem::Result::InvalidArg, pSource->RaiseEvent(opened, 10, values));
    values[2].Type = Canvas::ValueType::Float;
    values[6].Text = "Sideways";
    EXPECT_EQ(Gem::Result::InvalidArg, pSource->RaiseEvent(opened, 10, values));
    values[6].Text = "Inward";
    values[4].Text = nullptr;
    EXPECT_EQ(Gem::Result::InvalidArg, pSource->RaiseEvent(opened, 10, values));
    values[4].Text = "Front";
    values[6].Text = "Outward";
    EXPECT_EQ(Gem::Result::NotFound, pSource->RaiseEvent(opened + 1000, 10, values));
    EXPECT_EQ(1, calls);
    ASSERT_TRUE(Succeeded(pSource->RaiseEvent(opened, 10, values)));
    EXPECT_EQ(2, calls);
}

TEST(CanvasEventsTest, Delivery)
{
    Gem::TGemPtr<Canvas::XCanvas> pCanvas;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestCanvasAndDevice(pCanvas, pDevice);
    Gem::TGemPtr<Canvas::XWorld> pWorld;
    ASSERT_TRUE(Succeeded(pCanvas->CreateWorld(pDevice, &pWorld, "World")));
    Canvas::EventTypeId ping = 0;
    ASSERT_TRUE(Succeeded(Canvas::RegisterEventType<PingEvent>(pCanvas, &ping)));
    Gem::TGemPtr<Canvas::XWorldObject> pLever;
    ASSERT_TRUE(Succeeded(pCanvas->CreateWorldObject(nullptr, &pLever, "Lever")));
    ASSERT_TRUE(Succeeded(pWorld->AddWorldObject(pLever)));
    Gem::TGemPtr<Canvas::XEventSource> pSource = GetSource(pLever);

    // Handlers are called in the order they were added.  A handler added during delivery
    // receives the next event, and one removed during delivery is not called again.
    std::vector<std::string> calls;
    Gem::TGemPtr<Canvas::XEventHandler> pFirst, pSecond, pThird, pLate;
    auto record = [&](const char *name)
    {
        return [&calls, name](const Canvas::Event &, Canvas::EventState &, const PingEvent &args)
        {
            calls.push_back(std::string(name) + " " + std::to_string(args.Value));
        };
    };
    ASSERT_TRUE(Succeeded(Canvas::AddHandler<PingEvent>(pLever,
        [&](const Canvas::Event &, Canvas::EventState &, const PingEvent &args)
        {
            calls.push_back("first " + std::to_string(args.Value));
            if (args.Value == 1)
            {
                EXPECT_TRUE(Succeeded(Canvas::AddHandler<PingEvent>(pLever, record("late"), &pLate)));
                EXPECT_TRUE(Succeeded(pSource->RemoveHandler(ping, pThird)));

                // An event raised by a handler is delivered inside the delivery that raised it
                EXPECT_TRUE(Succeeded(Canvas::RaiseEvent(pLever.Get(), PingEvent{ 2 })));
            }
        }, &pFirst)));
    ASSERT_TRUE(Succeeded(Canvas::AddHandler<PingEvent>(pLever, record("second"), &pSecond)));
    ASSERT_TRUE(Succeeded(Canvas::AddHandler<PingEvent>(pLever, record("third"), &pThird)));

    ASSERT_TRUE(Succeeded(Canvas::RaiseEvent(pLever.Get(), PingEvent{ 1 })));
    EXPECT_EQ(std::vector<std::string>({ "first 1", "first 2", "second 2", "late 2", "second 1" }), calls);

    calls.clear();
    ASSERT_TRUE(Succeeded(Canvas::RaiseEvent(pLever.Get(), PingEvent{ 3 })));
    EXPECT_EQ(std::vector<std::string>({ "first 3", "second 3", "late 3" }), calls);

    // A handler may remove itself
    calls.clear();
    Gem::TGemPtr<Canvas::XEventHandler> pOnce;
    ASSERT_TRUE(Succeeded(Canvas::AddHandler<PingEvent>(pLever,
        [&](const Canvas::Event &, Canvas::EventState &, const PingEvent &)
        {
            calls.push_back("once");
            EXPECT_TRUE(Succeeded(pSource->RemoveHandler(ping, pOnce)));
        }, &pOnce)));
    ASSERT_TRUE(Succeeded(Canvas::RaiseEvent(pLever.Get(), PingEvent{ 4 })));
    ASSERT_TRUE(Succeeded(Canvas::RaiseEvent(pLever.Get(), PingEvent{ 5 })));
    EXPECT_EQ(1, std::count(calls.begin(), calls.end(), "once"));
}

TEST(CanvasEventsTest, ExpiredHandlers)
{
    Gem::TGemPtr<Canvas::XCanvas> pCanvas;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestCanvasAndDevice(pCanvas, pDevice);
    Canvas::EventTypeId ping = 0;
    ASSERT_TRUE(Succeeded(Canvas::RegisterEventType<PingEvent>(pCanvas, &ping)));
    Gem::TGemPtr<Canvas::XWorld> pWorld;
    ASSERT_TRUE(Succeeded(pCanvas->CreateWorld(pDevice, &pWorld, "World")));
    Gem::TGemPtr<Canvas::XEventSource> pSource = GetSource(pWorld);
    Canvas::Value arg = IntValue(1);

    // An expired handler is released instead of being called
    bool firstDestroyed = false;
    {
        Gem::TGemPtr<TestHandler> pHandler = MakeTestHandler(&firstDestroyed);
        ASSERT_TRUE(Succeeded(pSource->AddHandler(ping, pHandler)));
        ASSERT_TRUE(Succeeded(pSource->RaiseEvent(ping, 1, &arg)));
        EXPECT_EQ(1, pHandler->Calls);
        pHandler->Expired = true;
        ASSERT_TRUE(Succeeded(pSource->RaiseEvent(ping, 1, &arg)));
        EXPECT_EQ(1, pHandler->Calls);
        EXPECT_EQ(Gem::Result::NotFound, pSource->RemoveHandler(ping, pHandler));
    }
    EXPECT_TRUE(firstDestroyed);

    // An expired handler of a source that raises nothing is released by an Update, once the
    // source holds twice the handlers it held when it last released its expired handlers
    bool destroyed[3] = {};
    Gem::TGemPtr<TestHandler> pHandlers[3];
    for (int i = 0; i < 3; ++i)
    {
        pHandlers[i] = MakeTestHandler(&destroyed[i]);
        ASSERT_TRUE(Succeeded(pSource->AddHandler(ping, pHandlers[i])));
    }
    ASSERT_TRUE(Succeeded(pWorld->Update(0.0f)));      // three handlers, none expired
    pHandlers[0]->Expired = true;
    pHandlers[0] = nullptr;
    ASSERT_TRUE(Succeeded(pWorld->Update(0.0f)));      // three is fewer than twice three
    EXPECT_FALSE(destroyed[0]);
    Gem::TGemPtr<TestHandler> pMore[3];
    for (int i = 0; i < 3; ++i)
    {
        pMore[i] = MakeTestHandler();
        ASSERT_TRUE(Succeeded(pSource->AddHandler(ping, pMore[i])));
    }
    ASSERT_TRUE(Succeeded(pWorld->Update(0.0f)));      // six is twice three
    EXPECT_TRUE(destroyed[0]);
    EXPECT_FALSE(destroyed[1]);
    EXPECT_FALSE(destroyed[2]);

    // An IsExpired that removes a handler added before it, while the Update releases expired handlers
    Gem::TGemPtr<Canvas::XWorld> pOtherWorld;
    ASSERT_TRUE(Succeeded(pCanvas->CreateWorld(pDevice, &pOtherWorld, "Other")));
    Gem::TGemPtr<Canvas::XEventSource> pOther = GetSource(pOtherWorld);
    bool removedDestroyed = false, expiringDestroyed = false, keptDestroyed = false;
    Gem::TGemPtr<TestHandler> pRemoved = MakeTestHandler(&removedDestroyed);
    Gem::TGemPtr<TestHandler> pExpiring = MakeTestHandler(&expiringDestroyed);
    Gem::TGemPtr<TestHandler> pKept = MakeTestHandler(&keptDestroyed);
    ASSERT_TRUE(Succeeded(pOther->AddHandler(ping, pRemoved)));
    ASSERT_TRUE(Succeeded(pOther->AddHandler(ping, pExpiring)));
    ASSERT_TRUE(Succeeded(pOther->AddHandler(ping, pKept)));
    Canvas::XEventHandler *pToRemove = pRemoved;
    pExpiring->Expired = true;
    pExpiring->OnIsExpired = [&]() { EXPECT_TRUE(Succeeded(pOther->RemoveHandler(ping, pToRemove))); };
    pRemoved = nullptr;
    pExpiring = nullptr;
    ASSERT_TRUE(Succeeded(pOtherWorld->Update(0.0f)));
    EXPECT_TRUE(removedDestroyed);
    EXPECT_TRUE(expiringDestroyed);
    EXPECT_FALSE(keptDestroyed);
    ASSERT_TRUE(Succeeded(pOther->RaiseEvent(ping, 1, &arg)));
    EXPECT_EQ(1, pKept->Calls);
}

TEST(CanvasEventsTest, ReleasingExpiredHandlersMayChangeWhatUpdateWalks)
{
    Gem::TGemPtr<Canvas::XCanvas> pCanvas;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestCanvasAndDevice(pCanvas, pDevice);
    Canvas::EventTypeId ping = 0;
    ASSERT_TRUE(Succeeded(Canvas::RegisterEventType<PingEvent>(pCanvas, &ping)));
    Gem::TGemPtr<Canvas::XWorld> pWorld;
    ASSERT_TRUE(Succeeded(pCanvas->CreateWorld(pDevice, &pWorld, "World")));

    // Adds an expired handler to pObject whose IsExpired runs onIsExpired, and reports when the
    // handler is destroyed
    auto addExpiring = [&](Gem::XGeneric *pObject, bool *pDestroyed, std::function<void()> onIsExpired)
    {
        Gem::TGemPtr<TestHandler> pHandler = MakeTestHandler(pDestroyed);
        pHandler->Expired = true;
        pHandler->OnIsExpired = std::move(onIsExpired);
        EXPECT_TRUE(Succeeded(GetSource(pObject)->AddHandler(ping, pHandler)));
    };

    // A node of a UI graph that an expired handler of the node removes from the graph
    {
        Gem::TGemPtr<Canvas::XUIGraph> pGraph;
        ASSERT_TRUE(Succeeded(pCanvas->CreateUIGraph(pDevice, &pGraph)));
        Gem::TGemPtr<Canvas::XUIGraphNode> pNode, pChild;
        ASSERT_TRUE(Succeeded(pGraph->CreateNode(nullptr, &pNode)));
        ASSERT_TRUE(Succeeded(pGraph->CreateNode(pNode, &pChild)));
        bool destroyed = false;
        Canvas::XUIGraphNode *pRemoved = pNode;
        addExpiring(pNode, &destroyed,
            [&]() { EXPECT_TRUE(Succeeded(pGraph->GetRootNode()->RemoveChild(pRemoved))); });
        pNode = nullptr;
        pChild = nullptr;
        ASSERT_TRUE(Succeeded(pGraph->Update()));
        EXPECT_TRUE(destroyed);
        EXPECT_EQ(nullptr, pGraph->GetRootNode()->GetFirstChild());
    }

    // A world object that an expired handler of the object releases from its world
    {
        Gem::TGemPtr<Canvas::XWorldObject> pDoor;
        ASSERT_TRUE(Succeeded(pCanvas->CreateWorldObject(nullptr, &pDoor, "Door")));
        ASSERT_TRUE(Succeeded(pWorld->AddWorldObject(pDoor)));
        bool destroyed = false;
        Canvas::XWorldObject *pReleased = pDoor;
        addExpiring(pDoor, &destroyed,
            [&]() { EXPECT_TRUE(Succeeded(pWorld->ReleaseWorldObject(pReleased))); });
        pDoor = nullptr;
        ASSERT_TRUE(Succeeded(pWorld->Update(0.0f)));
        EXPECT_TRUE(destroyed);
    }

    // A UI graph of a world that an expired handler of one of its nodes removes from the world
    {
        Gem::TGemPtr<Canvas::XUIGraph> pGraph;
        ASSERT_TRUE(Succeeded(pWorld->CreateUIGraph(&pGraph)));
        Gem::TGemPtr<Canvas::XUIGraphNode> pNode;
        ASSERT_TRUE(Succeeded(pGraph->CreateNode(nullptr, &pNode)));
        bool destroyed = false;
        Canvas::XUIGraph *pRemoved = pGraph;
        addExpiring(pNode, &destroyed,
            [&]() { EXPECT_TRUE(Succeeded(pWorld->RemoveUIGraph(pRemoved))); });
        pNode = nullptr;
        pGraph = nullptr;
        ASSERT_TRUE(Succeeded(pWorld->Update(0.0f)));
        EXPECT_TRUE(destroyed);
    }
}

TEST(CanvasEventsTest, ReleasingHandlersMayChangeTheList)
{
    Gem::TGemPtr<Canvas::XCanvas> pCanvas;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestCanvasAndDevice(pCanvas, pDevice);
    Gem::TGemPtr<Canvas::XWorld> pWorld;
    ASSERT_TRUE(Succeeded(pCanvas->CreateWorld(pDevice, &pWorld, "World")));
    Canvas::EventTypeId ping = 0;
    ASSERT_TRUE(Succeeded(Canvas::RegisterEventType<PingEvent>(pCanvas, &ping)));
    Gem::TGemPtr<Canvas::XWorldObject> pLever;
    ASSERT_TRUE(Succeeded(pCanvas->CreateWorldObject(nullptr, &pLever, "Lever")));
    ASSERT_TRUE(Succeeded(pWorld->AddWorldObject(pLever)));
    Gem::TGemPtr<Canvas::XEventSource> pSource = GetSource(pLever);

    // A handler whose release adds handlers to the source that releases it
    struct Replacer
    {
        Canvas::XEventSource *pSource;
        Canvas::EventTypeId Type;
        ~Replacer()
        {
            for (int i = 0; i < 16; ++i)
                EXPECT_TRUE(Succeeded(pSource->AddHandler(Type, MakeTestHandler())));
        }
    };
    auto addReplacing = [&](Canvas::XEventHandler **ppHandler)
    {
        auto pReplacer = std::make_shared<Replacer>(Replacer{ pSource.Get(), ping });
        EXPECT_TRUE(Succeeded(Canvas::AddHandler<PingEvent>(pLever,
            [pReplacer](const Canvas::Event &, Canvas::EventState &, const PingEvent &) {}, ppHandler)));
    };

    // Removed outside delivery
    Gem::TGemPtr<Canvas::XEventHandler> pFirst;
    addReplacing(&pFirst);
    ASSERT_TRUE(Succeeded(pSource->RemoveHandler(ping, pFirst)));
    pFirst = nullptr;

    // Removed during delivery, and released when the delivery compacts the list
    Gem::TGemPtr<Canvas::XEventHandler> pSecond;
    addReplacing(&pSecond);
    Canvas::XEventHandler *pToRemove = pSecond;
    pSecond = nullptr;
    ASSERT_TRUE(Succeeded(Canvas::AddHandler<PingEvent>(pLever,
        [&](const Canvas::Event &, Canvas::EventState &, const PingEvent &)
        {
            if (pToRemove)
                EXPECT_TRUE(Succeeded(pSource->RemoveHandler(ping, pToRemove)));
            pToRemove = nullptr;
        })));
    ASSERT_TRUE(Succeeded(Canvas::RaiseEvent(pLever.Get(), PingEvent{})));
    ASSERT_TRUE(Succeeded(Canvas::RaiseEvent(pLever.Get(), PingEvent{})));
}

TEST(CanvasEventsTest, Threads)
{
    Gem::TGemPtr<Canvas::XCanvas> pCanvas;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestCanvasAndDevice(pCanvas, pDevice);
    Canvas::EventTypeId ping = 0;
    ASSERT_TRUE(Succeeded(Canvas::RegisterEventType<PingEvent>(pCanvas, &ping)));
    Gem::TGemPtr<Canvas::XWorld> pWorld;
    ASSERT_TRUE(Succeeded(pCanvas->CreateWorld(pDevice, &pWorld, "World")));
    Gem::TGemPtr<Canvas::XWorldObject> pLever;
    ASSERT_TRUE(Succeeded(pCanvas->CreateWorldObject(nullptr, &pLever, "Lever")));
    Gem::TGemPtr<Canvas::XUIGraph> pHud;
    ASSERT_TRUE(Succeeded(pWorld->CreateUIGraph(&pHud)));
    Gem::TGemPtr<Canvas::XUIGraphNode> pButton;
    ASSERT_TRUE(Succeeded(pHud->CreateNode(nullptr, &pButton)));

    Gem::TGemPtr<TestHandler> pHandler = MakeTestHandler();
    for (Gem::XGeneric *pObject : { static_cast<Gem::XGeneric *>(pWorld.Get()), static_cast<Gem::XGeneric *>(pLever.Get()),
                                    static_cast<Gem::XGeneric *>(pButton.Get()) })
        ASSERT_TRUE(Succeeded(GetSource(pObject)->AddHandler(ping, pHandler)));

    // A world object in no world has no callback thread, so it raises no events; its handlers
    // are added and removed on any thread
    Gem::Result result = Gem::Result::Fail;
    EXPECT_EQ(Gem::Result::Unavailable, Canvas::RaiseEvent(pLever.Get(), PingEvent{}));
    std::thread([&] { result = Canvas::RaiseEvent(pLever.Get(), PingEvent{}); }).join();
    EXPECT_EQ(Gem::Result::Unavailable, result);
    Gem::TGemPtr<TestHandler> pOther = MakeTestHandler();
    std::thread([&] { result = GetSource(pLever)->AddHandler(ping, pOther); }).join();
    EXPECT_TRUE(Succeeded(result));
    std::thread([&] { result = GetSource(pLever)->RemoveHandler(ping, pOther); }).join();
    EXPECT_TRUE(Succeeded(result));
    EXPECT_EQ(0, pHandler->Calls);

    // A world, its world objects, and its UI graphs' nodes raise their events on the world's
    // callback thread
    ASSERT_TRUE(Succeeded(pWorld->AddWorldObject(pLever)));
    for (Gem::XGeneric *pObject : { static_cast<Gem::XGeneric *>(pWorld.Get()), static_cast<Gem::XGeneric *>(pLever.Get()),
                                    static_cast<Gem::XGeneric *>(pButton.Get()) })
    {
        std::thread([&] { result = Canvas::RaiseEvent(pObject, PingEvent{}); }).join();
        EXPECT_EQ(Gem::Result::WrongThread, result);
        EXPECT_TRUE(Succeeded(Canvas::RaiseEvent(pObject, PingEvent{})));
    }
    EXPECT_EQ(3, pHandler->Calls);

    // An inactive world object raises no events; its handlers are added and removed as before
    ASSERT_TRUE(Succeeded(pWorld->DeactivateObject(pLever)));
    EXPECT_EQ(Gem::Result::Unavailable, Canvas::RaiseEvent(pLever.Get(), PingEvent{}));
    std::thread([&] { result = Canvas::RaiseEvent(pLever.Get(), PingEvent{}); }).join();
    EXPECT_EQ(Gem::Result::WrongThread, result);
    ASSERT_TRUE(Succeeded(GetSource(pLever)->AddHandler(ping, pOther)));
    ASSERT_TRUE(Succeeded(GetSource(pLever)->RemoveHandler(ping, pOther)));
    EXPECT_EQ(3, pHandler->Calls);
    ASSERT_TRUE(Succeeded(pWorld->ActivateObject(pLever)));
    EXPECT_TRUE(Succeeded(Canvas::RaiseEvent(pLever.Get(), PingEvent{})));
    EXPECT_EQ(4, pHandler->Calls);

    // A node of a UI graph created on its own raises its events on the thread that created it
    Gem::TGemPtr<Canvas::XUIGraph> pConsole;
    Gem::TGemPtr<Canvas::XUIGraphNode> pLine;
    std::thread([&]
    {
        ASSERT_TRUE(Succeeded(pCanvas->CreateUIGraph(pDevice, &pConsole)));
        ASSERT_TRUE(Succeeded(pConsole->CreateNode(nullptr, &pLine)));
        ASSERT_TRUE(Succeeded(GetSource(pLine)->AddHandler(ping, pHandler)));
        EXPECT_TRUE(Succeeded(Canvas::RaiseEvent(pLine.Get(), PingEvent{})));
    }).join();
    ASSERT_NE(nullptr, pLine.Get());
    EXPECT_EQ(Gem::Result::WrongThread, Canvas::RaiseEvent(pLine.Get(), PingEvent{}));
    EXPECT_EQ(5, pHandler->Calls);
}

TEST(CanvasEventsTest, Routing)
{
    Gem::TGemPtr<Canvas::XCanvas> pCanvas;
    Gem::TGemPtr<Canvas::XGfxDevice> pDevice;
    CreateTestCanvasAndDevice(pCanvas, pDevice);
    ASSERT_TRUE(Succeeded(Canvas::RegisterEventType<PressedEvent>(pCanvas)));
    ASSERT_TRUE(Succeeded(Canvas::RegisterEventType<PingEvent>(pCanvas)));
    Gem::TGemPtr<Canvas::XUIGraph> pGraph;
    ASSERT_TRUE(Succeeded(pCanvas->CreateUIGraph(pDevice, &pGraph)));
    Canvas::XUIGraphNode *pRoot = pGraph->GetRootNode();
    Gem::TGemPtr<Canvas::XUIGraphNode> pPanel, pButton;
    ASSERT_TRUE(Succeeded(pGraph->CreateNode(nullptr, &pPanel)));
    ASSERT_TRUE(Succeeded(pGraph->CreateNode(pPanel, &pButton)));
    Gem::TGemPtr<Canvas::XEventSource> pButtonSource = GetSource(pButton);

    // Each handler records the node whose handlers are being called, and the phase
    std::vector<std::string> calls;
    const char *handledBy = nullptr;
    auto add = [&](Canvas::XUIGraphNode *pNode, const char *name, Canvas::EventPhase phase)
    {
        // A weak pointer, since a handler that holds its own source keeps the source alive
        Canvas::XEventSource *pSource = GetSource(pNode).Get();
        auto handler = [&calls, &handledBy, &pButtonSource, pSource, name](
            const Canvas::Event &event, Canvas::EventState &state, const auto &)
        {
            EXPECT_EQ(pButtonSource.Get(), event.pSource);
            EXPECT_EQ(pSource, state.pCurrent);
            const char *phases[] = { "preview", "target", "bubble" };
            calls.push_back(std::string(name) + " " + phases[static_cast<int>(state.Phase)]);
            if (handledBy && std::string_view(handledBy) == name)
                state.Handled = true;
        };
        EXPECT_TRUE(Succeeded(Canvas::AddHandler<PressedEvent>(pNode, handler, nullptr, phase)));
        EXPECT_TRUE(Succeeded(Canvas::AddHandler<PingEvent>(pNode, handler, nullptr, phase)));
    };
    for (auto phase : { Canvas::EventPhase::Bubble, Canvas::EventPhase::Preview })
    {
        add(pRoot, "root", phase);
        add(pPanel, "panel", phase);
        add(pButton, "button", phase);
    }

    // A bubbling event previews from the root down, reaches its source, and bubbles back up
    ASSERT_TRUE(Succeeded(Canvas::RaiseEvent(pButton.Get(), PressedEvent{})));
    EXPECT_EQ(std::vector<std::string>({ "root preview", "panel preview", "button target", "button target",
                                         "panel bubble", "root bubble" }), calls);

    // A handler that sets Handled stops the route after its source's handlers
    calls.clear();
    handledBy = "panel";
    ASSERT_TRUE(Succeeded(Canvas::RaiseEvent(pButton.Get(), PressedEvent{})));
    EXPECT_EQ(std::vector<std::string>({ "root preview", "panel preview" }), calls);

    // An event that does not bubble reaches only its source
    calls.clear();
    handledBy = nullptr;
    ASSERT_TRUE(Succeeded(Canvas::RaiseEvent(pButton.Get(), PingEvent{})));
    EXPECT_EQ(std::vector<std::string>({ "button target", "button target" }), calls);

    // A node removed from its parent no longer routes to it
    calls.clear();
    ASSERT_TRUE(Succeeded(pPanel->RemoveChild(pButton)));
    ASSERT_TRUE(Succeeded(Canvas::RaiseEvent(pButton.Get(), PressedEvent{})));
    EXPECT_EQ(std::vector<std::string>({ "button target", "button target" }), calls);
}

}
