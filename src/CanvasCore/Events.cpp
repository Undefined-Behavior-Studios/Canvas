//================================================================================================
// Events
//================================================================================================

#include "pch.h"

#include "Events.h"

namespace Canvas
{

namespace
{
    bool IsValueType(ValueType type)
    {
        return static_cast<uint32_t>(type) <= static_cast<uint32_t>(ValueType::ObjectReference);
    }

    bool IsText(ValueType type)
    {
        return type == ValueType::String || type == ValueType::AssetPath || type == ValueType::Enum;
    }

    // Whether desc's names and argument types are well formed.  Logs the first problem.
    bool CheckDesc(const EventTypeDesc &desc, XLogger *pLogger)
    {
        const char *problem = nullptr;
        if (!desc.Name || !desc.Name[0])
            problem = "the event type has no name";
        else if (desc.ArgCount && !desc.pArgs)
            problem = "pArgs is nullptr";

        for (uint32_t i = 0; !problem && i < desc.ArgCount; ++i)
        {
            const EventArgDesc &arg = desc.pArgs[i];
            if (!arg.Name || !arg.Name[0])
                problem = "an argument has no name";
            else if (!IsValueType(arg.Type))
                problem = "an argument's value type is not a ValueType";
            else if (arg.Type == ValueType::Enum && (!arg.EnumValueCount || !arg.pEnumValues))
                problem = "an Enum argument has no value names";
            else if (arg.Type != ValueType::Enum && (arg.EnumValueCount || arg.pEnumValues))
                problem = "an argument that is not an Enum has value names";

            for (uint32_t j = 0; !problem && j < i; ++j)
            {
                if (std::string_view(desc.pArgs[j].Name) == arg.Name)
                    problem = "two arguments have the same name";
            }
            for (uint32_t v = 0; !problem && arg.Type == ValueType::Enum && v < arg.EnumValueCount; ++v)
            {
                if (!arg.pEnumValues[v] || !arg.pEnumValues[v][0])
                    problem = "an Enum argument has an empty value name";
            }
        }

        if (problem)
            Canvas::LogError(pLogger, "XCanvas::RegisterEventType: %s (%s)", problem, desc.Name ? desc.Name : "");
        return !problem;
    }

    bool SameType(const CEventTypeRegistry::Type &type, const EventTypeDesc &desc)
    {
        if (type.Bubbles != desc.Bubbles || type.Args.size() != desc.ArgCount)
            return false;
        for (uint32_t i = 0; i < desc.ArgCount; ++i)
        {
            const CEventTypeRegistry::Arg &arg = type.Args[i];
            const EventArgDesc &other = desc.pArgs[i];
            if (arg.Name != other.Name || arg.Type != other.Type || arg.EnumValues.size() != other.EnumValueCount)
                return false;
            for (uint32_t v = 0; v < other.EnumValueCount; ++v)
            {
                if (arg.EnumValues[v] != other.pEnumValues[v])
                    return false;
            }
        }
        return true;
    }
}

//------------------------------------------------------------------------------------------------
Gem::Result CEventTypeRegistry::Register(const EventTypeDesc &desc, EventTypeId *pId, XLogger *pLogger)
{
    if (pId)
        *pId = 0;
    if (!CheckDesc(desc, pLogger))
        return Gem::Result::InvalidArg;

    try
    {
        std::lock_guard<std::mutex> lock(m_Mutex);

        auto it = m_Ids.find(desc.Name);
        if (it != m_Ids.end())
        {
            if (!SameType(*m_Types[it->second - 1], desc))
            {
                Canvas::LogError(pLogger, "XCanvas::RegisterEventType: %s is registered with another desc", desc.Name);
                return Gem::Result::InvalidArg;
            }
            if (pId)
                *pId = it->second;
            return Gem::Result::Success;
        }

        auto pType = std::make_unique<Type>();
        pType->Name = desc.Name;
        pType->Bubbles = desc.Bubbles;
        pType->Args.reserve(desc.ArgCount);
        for (uint32_t i = 0; i < desc.ArgCount; ++i)
        {
            const EventArgDesc &arg = desc.pArgs[i];
            Arg &copy = pType->Args.emplace_back();
            copy.Name = arg.Name;
            copy.Type = arg.Type;
            if (arg.EnumValueCount)
                copy.EnumValues.assign(arg.pEnumValues, arg.pEnumValues + arg.EnumValueCount);
        }

        EventTypeId id = static_cast<EventTypeId>(m_Types.size() + 1);
        m_Ids.emplace(pType->Name, id);
        try
        {
            m_Types.push_back(std::move(pType));
        }
        catch (const std::bad_alloc &)
        {
            m_Ids.erase(desc.Name);
            throw;
        }
        if (pId)
            *pId = id;
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
Gem::Result CEventTypeRegistry::Find(const char *name, EventTypeId *pId)
{
    if (!pId)
        return Gem::Result::BadPointer;
    *pId = 0;
    if (!name)
        return Gem::Result::BadPointer;

    try
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        auto it = m_Ids.find(name);
        if (it == m_Ids.end())
            return Gem::Result::NotFound;
        *pId = it->second;
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
const CEventTypeRegistry::Type *CEventTypeRegistry::FindType(EventTypeId id)
{
    std::lock_guard<std::mutex> lock(m_Mutex);
    if (id == 0 || id > m_Types.size())
        return nullptr;
    return m_Types[id - 1].get();
}

//------------------------------------------------------------------------------------------------
bool CEventTypeRegistry::ArgsMatch(const Type &type, uint32_t argCount, const Value *pArgs)
{
    if (argCount != type.Args.size() || (argCount && !pArgs))
        return false;

    for (uint32_t i = 0; i < argCount; ++i)
    {
        const Arg &arg = type.Args[i];
        const Value &value = pArgs[i];
        if (value.Type != arg.Type)
            return false;
        if (IsText(arg.Type) && !value.Text)
            return false;
        if (arg.Type == ValueType::Enum &&
            std::find(arg.EnumValues.begin(), arg.EnumValues.end(), value.Text) == arg.EnumValues.end())
            return false;
    }
    return true;
}

//------------------------------------------------------------------------------------------------
Gem::Result CEventHandlerList::Add(EventTypeId type, XEventHandler *pHandler, EventPhase phase)
{
    for (const Entry &entry : m_Entries)
    {
        if (!entry.Removed && entry.Type == type && entry.Phase == phase && entry.pHandler.Get() == pHandler)
            return Gem::Result::AlreadyExists;
    }

    try
    {
        m_Entries.push_back({ type, phase, pHandler, false });
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
Gem::Result CEventHandlerList::Remove(EventTypeId type, XEventHandler *pHandler, EventPhase phase)
{
    for (size_t i = 0; i < m_Entries.size(); ++i)
    {
        Entry &entry = m_Entries[i];
        if (entry.Removed || entry.Type != type || entry.Phase != phase || entry.pHandler.Get() != pHandler)
            continue;

        // While the list is being walked, the entry is marked and compacted afterward
        if (m_DeliveryDepth)
        {
            entry.Removed = true;
            m_HasRemoved = true;
        }
        else
        {
            // Released after the list is changed, since its release may run code that changes it
            Gem::TGemPtr<XEventHandler> pReleased = std::move(entry.pHandler);
            m_Entries.erase(m_Entries.begin() + i);
            m_CountAfterRelease = std::min(m_CountAfterRelease, m_Entries.size());
        }
        return Gem::Result::Success;
    }
    return Gem::Result::NotFound;
}

//------------------------------------------------------------------------------------------------
void CEventHandlerList::Invoke(const Event &event, EventState &state, EventPhase handlerPhase)
{
    ++m_DeliveryDepth;

    // Handlers added during delivery are past count, and receive the next event
    const size_t count = m_Entries.size();
    for (size_t i = 0; i < count; ++i)
    {
        // A handler may add handlers, which may move the entries, so each is read by index
        if (m_Entries[i].Removed || m_Entries[i].Type != event.Type || m_Entries[i].Phase != handlerPhase)
            continue;

        // Held for the call, since the handler may remove itself
        Gem::TGemPtr<XEventHandler> pHandler = m_Entries[i].pHandler;
        if (pHandler->IsExpired())
        {
            m_Entries[i].Removed = true;
            m_HasRemoved = true;
            continue;
        }

        EventState handlerState = state;
        pHandler->Invoke(event, handlerState);
        state.Handled = handlerState.Handled;
    }

    if (--m_DeliveryDepth == 0 && m_HasRemoved)
        Compact();
}

//------------------------------------------------------------------------------------------------
void CEventHandlerList::Compact()
{
    // The handlers are released after the list is changed, since releasing one may run code, such
    // as a destructor, that changes the list.  When there is no memory to hold them, the entries
    // stay marked, and a later compaction releases them.
    std::vector<Gem::TGemPtr<XEventHandler>> released;
    try
    {
        released.reserve(m_Entries.size());
    }
    catch (const std::bad_alloc &)
    {
        return;
    }

    size_t kept = 0;
    for (size_t i = 0; i < m_Entries.size(); ++i)
    {
        if (m_Entries[i].Removed)
        {
            released.push_back(std::move(m_Entries[i].pHandler));
            continue;
        }
        if (kept != i)
            m_Entries[kept] = std::move(m_Entries[i]);
        ++kept;
    }
    m_Entries.resize(kept);
    m_HasRemoved = false;
    m_CountAfterRelease = std::min(m_CountAfterRelease, m_Entries.size());
}

//------------------------------------------------------------------------------------------------
void CEventHandlerList::Clear()
{
    // Released after the list is changed, since their release may run code that changes it
    std::vector<Entry> entries = std::move(m_Entries);
    m_Entries.clear();
    m_HasRemoved = false;
    m_CountAfterRelease = 0;
}

//------------------------------------------------------------------------------------------------
bool CEventHandlerList::IsReleaseDue() const
{
    return !m_DeliveryDepth && m_Entries.size() > m_CountAfterRelease && m_Entries.size() >= 2 * m_CountAfterRelease;
}

//------------------------------------------------------------------------------------------------
void CEventHandlerList::ReleaseExpired()
{
    if (!IsReleaseDue())
        return;

    // IsExpired is app code that may add and remove handlers, so the list is walked as it is
    // during delivery: each entry is read by index, and removed entries are only marked
    ++m_DeliveryDepth;
    for (size_t i = 0, count = m_Entries.size(); i < count; ++i)
    {
        if (!m_Entries[i].Removed && m_Entries[i].pHandler->IsExpired())
        {
            m_Entries[i].Removed = true;
            m_HasRemoved = true;
        }
    }
    --m_DeliveryDepth;
    if (m_HasRemoved)
        Compact();
    m_CountAfterRelease = m_Entries.size();
}

//------------------------------------------------------------------------------------------------
void CExpiredHandlerRelease::Add(Gem::XGeneric *pOwner, CEventHandlerList &handlers)
{
    if (!handlers.IsReleaseDue())
        return;
    try
    {
        m_Due.push_back({ pOwner, &handlers });
    }
    catch (const std::bad_alloc &)
    {
    }
}

//------------------------------------------------------------------------------------------------
void CExpiredHandlerRelease::Release()
{
    for (Due &due : m_Due)
        due.pHandlers->ReleaseExpired();
    m_Due.clear();
}

}
