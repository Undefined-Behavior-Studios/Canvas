//================================================================================================
// Events - the engine's event type registry, and the handlers an event source holds
//================================================================================================

#pragma once

#include <Gem.hpp>
#include "CanvasCore.h"

namespace Canvas
{

//------------------------------------------------------------------------------------------------
// The event types registered with one engine.  Registration and lookup may be called from any
// thread.  A registered type is never removed or changed, so a type FindType returns may be read
// without the lock for as long as the registry exists.
class CEventTypeRegistry
{
public:
    struct Arg
    {
        std::string Name;
        ValueType Type;
        std::vector<std::string> EnumValues;
    };

    struct Type
    {
        std::string Name;
        bool Bubbles = false;
        std::vector<Arg> Args;
    };

    Gem::Result Register(const EventTypeDesc &desc, EventTypeId *pId, XLogger *pLogger);
    Gem::Result Find(const char *name, EventTypeId *pId);

    // The type id names, or nullptr for an id the registry did not assign.
    const Type *FindType(EventTypeId id);

    // Whether args are values of the argument types of type, in order.
    static bool ArgsMatch(const Type &type, uint32_t argCount, const Value *pArgs);

private:
    std::mutex m_Mutex;
    std::vector<std::unique_ptr<Type>> m_Types;     // the type with id i is m_Types[i - 1]
    std::unordered_map<std::string, EventTypeId> m_Ids;
};

//------------------------------------------------------------------------------------------------
// The handlers added to one event source, with the rules of docs/Events.md: delivery in the
// order they were added, handlers added during delivery receiving the next event, handlers
// removed or expired during delivery not called again, and expired handlers released once the
// list has doubled since it last released them.
class CEventHandlerList
{
    struct Entry
    {
        EventTypeId Type;
        EventPhase Phase;
        Gem::TGemPtr<XEventHandler> pHandler;
        bool Removed;
    };

    std::vector<Entry> m_Entries;
    uint32_t m_DeliveryDepth = 0;
    bool m_HasRemoved = false;
    size_t m_CountAfterRelease = 0;     // the handler count when expired handlers were last released

    // Takes the entries marked Removed out of the list, and then releases their handlers.
    void Compact();

public:
    Gem::Result Add(EventTypeId type, XEventHandler *pHandler, EventPhase phase);
    Gem::Result Remove(EventTypeId type, XEventHandler *pHandler, EventPhase phase);

    // Calls each handler added for the event's type and handlerPhase, passing each its own copy
    // of state, and leaves state.Handled as the last handler left it.
    void Invoke(const Event &event, EventState &state, EventPhase handlerPhase);

    // Whether ReleaseExpired releases the expired handlers now: once the list holds twice the
    // handlers it held after it last released them.  Runs no app code.
    bool IsReleaseDue() const;

    // Releases the expired handlers when they are due.  Called by CExpiredHandlerRelease.
    void ReleaseExpired();

    // Releases every handler, calling none.
    void Clear();

    size_t GetCount() const { return m_Entries.size(); }
};

//------------------------------------------------------------------------------------------------
// The handler lists due to release their expired handlers at the end of an Update.  The Update
// collects them while it walks its contents, which runs no app code, and releases their expired
// handlers after the walk, since that runs app code that may change what is walked.  Each list's
// owner is held until then.
class CExpiredHandlerRelease
{
    struct Due
    {
        Gem::TGemPtr<Gem::XGeneric> pOwner;
        CEventHandlerList *pHandlers;       // weak pointer: the handlers of pOwner's event source
    };

    std::vector<Due> m_Due;

public:
    // Adds handlers, which pOwner holds, when their release is due.  When there is no memory to
    // add them, a later Update releases them.
    void Add(Gem::XGeneric *pOwner, CEventHandlerList &handlers);

    // Releases the expired handlers of each list added, and then their owners.
    void Release();
};

}
