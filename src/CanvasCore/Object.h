//================================================================================================
// Object
//================================================================================================

#pragma once

#include <Gem.hpp>
#include <optional>

namespace Canvas
{

//------------------------------------------------------------------------------------------------
template<class _Base>
class TObject :
    public Gem::TGeneric<_Base>
{
    std::optional<std::string> m_Name;

protected:
    XEngine *m_pEngine = nullptr;

public:
    using BaseType = _Base;

public:
    TObject() = default;

    TObject(XEngine *pEngine) :
        m_pEngine(pEngine)
    {
    }
    
    ~TObject()
    {
        Unregister();
    }

    // Static helper for creating and auto-registering engine objects
    template<typename _Impl, typename... _Args>
    static Gem::Result CreateAndRegister(_Impl **ppObject, Canvas::XEngine* pEngine, const char * name, _Args&&... args)
    {
        if (!ppObject || !pEngine) 
            return Gem::Result::BadPointer;

        *ppObject = nullptr;
        
        try
        {
            // Create the object using TGenericImpl pattern
            Gem::TGemPtr<_Impl> pObject = new Gem::TGenericImpl<_Impl>(pEngine, std::forward<_Args>(args)...);
            
            // Set the name if provided
            if (name != nullptr)
            {
                pObject->SetName(name);
            }
            
            // Auto-register with the engine
            Gem::ThrowGemError(pEngine->RegisterObject(pObject.Get()));
            
            *ppObject = pObject.Detach();
            return Gem::Result::Success;
        }
        catch (const std::bad_alloc &)
        {
            return Gem::Result::OutOfMemory;
        }
        catch (const Gem::GemError &e)
        {
            return e.Result();
        }
    }
    
    // XObject methods
    GEMMETHOD_(const char *, GetName)() { return m_Name.has_value() ? m_Name->c_str() : nullptr; }
    GEMMETHOD_(void, SetName)(const char * szName) { m_Name = szName; }
    GEMMETHOD_(XEngine *, GetEngine)() { return m_pEngine; }
    GEMMETHOD_(const char *, GetTypeName)() { return _Base::XFaceName; }
    GEMMETHOD(Register)(XEngine *pEngine)
    {
        if (!pEngine)
            return Gem::Result::BadPointer;
            
        // Unregister from current engine first
        Unregister();
        
        // Set the engine and register
        m_pEngine = pEngine;
        return m_pEngine->RegisterObject(this);
    }

    GEMMETHOD(Unregister)()
    {
        if(m_pEngine)
        {
            auto result = m_pEngine->UnregisterObject(this);
            m_pEngine = nullptr;
            return result;
        }
        return Gem::Result::Success;
    }
};

}