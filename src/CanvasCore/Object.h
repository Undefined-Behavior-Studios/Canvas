//================================================================================================
// Object
//================================================================================================

#pragma once

#include <Gem.hpp>
#include <optional>

namespace Canvas
{

//------------------------------------------------------------------------------------------------
// The number of strong references to pObject beyond the expected ones.  Used by debug builds to
// warn of contents that references retain when their container deletes them.
inline unsigned long OtherReferences(Gem::XGeneric *pObject, unsigned long expected)
{
    const unsigned long count = pObject->AddRef() - 1;
    pObject->Release();
    return count > expected ? count - expected : 0;
}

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
            Gem::ThrowGemError(pObject->RegisterWithEngine());
            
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
    GEMMETHOD_(void, SetName)(const char * szName)
    {
        if (szName)
            m_Name = szName;
        else
            m_Name.reset();
    }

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
        return RegisterWithEngine();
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

    // Registers the object with the engine it holds; on failure the object holds no engine.
    Gem::Result RegisterWithEngine()
    {
        Gem::Result result = m_pEngine->RegisterObject(this);
        if (Gem::Failed(result))
            m_pEngine = nullptr;
        return result;
    }
};

}