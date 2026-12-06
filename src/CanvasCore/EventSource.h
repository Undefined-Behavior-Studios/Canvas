//================================================================================================
// EventSource - XEventSource for a Canvas object, aggregated into it
//================================================================================================

#pragma once

#include "Engine.h"

namespace Canvas
{

//------------------------------------------------------------------------------------------------
// The XEventSource of a TOwner object, which holds it as
//     Gem::TAggregate<TEventSource<TOwner>, TOwner> m_EventSource;
// and maps XEventSource to it with GEM_INTERFACE_ENTRY_AGGREGATE.  TOwner provides:
//     bool HasCallbackThread()        whether the owner has a callback thread, and so raises events
//     bool IsOnCallbackThread()       whether the calling thread is the owner's callback thread
//     bool CanRaiseEvents()           whether the owner raises events now, called on its callback thread
//     TEventSource<TOwner> &GetEventSource()
// A bubbling event's route is the owner's ancestors, when TOwner has TOwner *GetParentImpl().
template<class TOwner>
class TEventSource : public XEventSource
{
    TOwner *m_pOwner;
    XEngine *m_pEngine;
    CEventHandlerList m_Handlers;

    CEventTypeRegistry &GetEventTypes() { return static_cast<CEngine *>(m_pEngine)->GetEventTypes(); }

    // Calls the handlers of pSource for phase, as the source whose handlers are being called.
    static void InvokeAt(TEventSource *pSource, const Event &event, EventState &state, EventPhase phase,
        EventPhase handlerPhase)
    {
        state.pCurrent = pSource;
        state.Phase = phase;
        pSource->m_Handlers.Invoke(event, state, handlerPhase);
    }

public:
    TEventSource(TOwner *pOwner, XEngine *pEngine) :
        m_pOwner(pOwner),
        m_pEngine(pEngine)
    {
    }

    // Adds the source's handlers to release when their release is due; called from the Update that
    // updates the owner.
    void CollectExpiredHandlers(CExpiredHandlerRelease &release) { release.Add(m_pOwner, m_Handlers); }

    // Releases every handler, calling none.
    void ClearHandlers() { m_Handlers.Clear(); }

    // Raises an event from inside Canvas, on the owner's callback thread.
    Gem::Result Raise(EventTypeId type, uint32_t argCount, const Value *pArgs)
    {
        const CEventTypeRegistry::Type *pType = GetEventTypes().FindType(type);
        if (!pType)
            return Gem::Result::NotFound;
        if (!CEventTypeRegistry::ArgsMatch(*pType, argCount, pArgs))
            return Gem::Result::InvalidArg;

        try
        {
            // The route holds each source, since a handler may release any of them
            std::vector<Gem::TGemPtr<TOwner>> ancestors;
            if constexpr (requires(TOwner &owner) { owner.GetParentImpl(); })
            {
                if (pType->Bubbles)
                {
                    for (TOwner *pParent = m_pOwner->GetParentImpl(); pParent; pParent = pParent->GetParentImpl())
                        ancestors.push_back(pParent);
                }
            }
            Gem::TGemPtr<TOwner> pOwner = m_pOwner;

            const Event event = { type, this, argCount, pArgs };
            EventState state = { this, EventPhase::Target, false };

            for (size_t i = ancestors.size(); i-- > 0 && !state.Handled; )
                InvokeAt(&ancestors[i]->GetEventSource(), event, state, EventPhase::Preview, EventPhase::Preview);

            if (!state.Handled)
            {
                InvokeAt(this, event, state, EventPhase::Target, EventPhase::Preview);
                InvokeAt(this, event, state, EventPhase::Target, EventPhase::Bubble);
            }

            for (size_t i = 0; i < ancestors.size() && !state.Handled; ++i)
                InvokeAt(&ancestors[i]->GetEventSource(), event, state, EventPhase::Bubble, EventPhase::Bubble);
        }
        catch (const std::bad_alloc &)
        {
            return Gem::Result::OutOfMemory;
        }
        return Gem::Result::Success;
    }

public: // XEventSource methods
    GEMMETHOD_(XEngine *, GetEngine)() final { return m_pEngine; }

    GEMMETHOD(AddHandler)(EventTypeId type, XEventHandler *pHandler, EventPhase phase) final
    {
        if (!pHandler)
            return Gem::Result::BadPointer;
        if (phase != EventPhase::Preview && phase != EventPhase::Bubble)
            return Gem::Result::InvalidArg;
        if (!GetEventTypes().FindType(type))
            return Gem::Result::NotFound;
        return m_Handlers.Add(type, pHandler, phase);
    }

    GEMMETHOD(RemoveHandler)(EventTypeId type, XEventHandler *pHandler, EventPhase phase) final
    {
        return m_Handlers.Remove(type, pHandler, phase);
    }

    GEMMETHOD(RaiseEvent)(EventTypeId type, uint32_t argCount, const Value *pArgs) final
    {
        if (!m_pOwner->HasCallbackThread())
        {
            Canvas::LogError(m_pEngine->GetLogger(), "XEventSource::RaiseEvent: the source has no callback thread, such as a world object in no world");
            return Gem::Result::Unavailable;
        }
        if (!m_pOwner->IsOnCallbackThread())
        {
            Canvas::LogError(m_pEngine->GetLogger(), "XEventSource::RaiseEvent: called from a thread other than the source's callback thread");
            return Gem::Result::WrongThread;
        }
        if (!m_pOwner->CanRaiseEvents())
        {
            Canvas::LogError(m_pEngine->GetLogger(), "XEventSource::RaiseEvent: the source raises no events now, such as an inactive world object");
            return Gem::Result::Unavailable;
        }

        Gem::Result result = Raise(type, argCount, pArgs);
        if (result == Gem::Result::InvalidArg)
            Canvas::LogError(m_pEngine->GetLogger(), "XEventSource::RaiseEvent: the arguments do not match the event type");
        return result;
    }
};

}
