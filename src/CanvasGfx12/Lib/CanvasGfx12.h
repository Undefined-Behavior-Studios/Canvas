//================================================================================================
// CanvasGfx12
//================================================================================================

#pragma once

extern DXGI_FORMAT CanvasFormatToDXGIFormat(Canvas::GfxFormat Fmt);

//------------------------------------------------------------------------------------------------
inline Gem::Result ResultFromHRESULT(HRESULT hr)
{
    switch (hr)
    {
    case S_OK:
        return Gem::Result::Success;

    case E_FAIL:
        return Gem::Result::Fail;

    case E_OUTOFMEMORY:
        return Gem::Result::OutOfMemory;

    case E_INVALIDARG:
    case DXGI_ERROR_INVALID_CALL:
        return Gem::Result::InvalidArg;

    case DXGI_ERROR_DEVICE_REMOVED:
        // BUGBUG: TODO...
        return Gem::Result::Fail;

    case E_NOINTERFACE:
        return Gem::Result::NoInterface;

    default:
        return Gem::Result::Fail;
    }
}

//------------------------------------------------------------------------------------------------
// The result for the exception being handled, for a GEM method to return from catch (...): a
// GemError's result, a _com_error's code mapped by ResultFromHRESULT, OutOfMemory for
// std::bad_alloc, InvalidArg for std::invalid_argument, OutOfRange for std::out_of_range, and
// Fail for any other exception.  Call it only while handling an exception.
inline Gem::Result ResultFromCurrentException() noexcept
{
    try
    {
        throw;
    }
    catch (const Gem::GemError &e)
    {
        return e.Result();
    }
    catch (const _com_error &e)
    {
        return ResultFromHRESULT(e.Error());
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }
    catch (const std::invalid_argument &)
    {
        return Gem::Result::InvalidArg;
    }
    catch (const std::out_of_range &)
    {
        return Gem::Result::OutOfRange;
    }
    catch (...)
    {
        return Gem::Result::Fail;
    }
}

//================================================================================================
// D3D12 debug naming - UTF-8 via SetPrivateData(WKPDID_D3DDebugObjectName)
//================================================================================================

// Sets pObject's debug name to name, or clears it when name is nullptr
inline void SetD3D12DebugName(ID3D12Object* pObject, const char* name)
{
    if (pObject)
        pObject->SetPrivateData(WKPDID_D3DDebugObjectName,
                                name ? static_cast<UINT>(strlen(name)) : 0, name);
}

inline void SetD3D12DebugName(ID3D12Object* pObject, const char* prefix, const char* suffix)
{
    if (!pObject || !prefix) return;
    std::string name = prefix;
    if (suffix) { name += '_'; name += suffix; }
    pObject->SetPrivateData(WKPDID_D3DDebugObjectName,
                            static_cast<UINT>(name.size()), name.c_str());
}

//================================================================================================
// GfxObject - Template helper for graphics engine objects
//================================================================================================

#pragma once

#include <string>
#include <Gem.hpp>
#include "CanvasGfx.h"

//------------------------------------------------------------------------------------------------
// Template helper for graphics objects that need engine object functionality
// Usage: class CMyGfxObject : public TGfxObject<XMyGfxInterface>
// This allows external plugins to implement engine object functionality
template<class _Base>
class TGfxObject :
    public Gem::TGeneric<_Base>
{
protected:
    // Engine object tracking for external plugins
    Canvas::XEngine* m_pEngine = nullptr;
    std::string m_Name;

public:
    using BaseType = _Base;

public:
    TGfxObject() = default;
    TGfxObject(Canvas::XEngine* pEngine) : m_pEngine(pEngine) {}
    ~TGfxObject() { Unregister(); }

    // XObject interface implementation for external plugins
    GEMMETHOD_(Canvas::XEngine *, GetEngine)() { return m_pEngine; }
    GEMMETHOD_(const char *, GetTypeName)() { return _Base::XFaceName; }
    GEMMETHOD_(const char *, GetName)() { return m_Name.empty() ? nullptr : m_Name.c_str(); }
    GEMMETHOD_(void, SetName)(const char * szName) { m_Name = szName ? szName : ""; }
    
    GEMMETHOD(Register)(Canvas::XEngine* pEngine)
    {
        if (!pEngine) return Gem::Result::BadPointer;
        
        // Only unregister if switching to a different engine
        if (m_pEngine && m_pEngine != pEngine)
        {
            Unregister();
        }
        
        m_pEngine = pEngine;
        
        // External plugin: call engine->RegisterObject
        auto result = m_pEngine->RegisterObject(this);
        if (result != Gem::Result::Success)
        {
            m_pEngine = nullptr;  // Clear m_pEngine if registration failed
        }
        return result;
    }

    GEMMETHOD(Unregister)()
    {
        if (m_pEngine)
        {
            auto result = m_pEngine->UnregisterObject(this);
            m_pEngine = nullptr;
            return result;
        }
        return Gem::Result::Success;
    }

    // Static helper for creating and auto-registering engine objects
    template<typename _Impl, typename... _Args>
    static Gem::Result CreateAndRegister(_Impl **ppObject, Canvas::XEngine* pEngine, _Args&&... args)
    {
        if (!ppObject || !pEngine) 
            return Gem::Result::BadPointer;

        *ppObject = nullptr;
        
        try
        {
            // Create the object using TGenericImpl pattern, passing pEngine as first argument
            Gem::TGemPtr<_Impl> pObject = new Gem::TGenericImpl<_Impl>(pEngine, std::forward<_Args>(args)...);
            
            // Auto-register with the engine
            Gem::ThrowGemError(pObject->Register(pEngine));
            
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
};

class CCanvasPlugin :
    public Gem::TGeneric<Canvas::XGfxBackend>
{
public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(Canvas::XGfxBackend)
        GEM_INTERFACE_ENTRY(Canvas::XPlugin)
    END_GEM_INTERFACE_MAP()

    void Initialize() {}
    void Uninitialize() {}

    GEMMETHOD(CreateDevice)(Canvas::XEngine *pEngine, const Canvas::GfxDeviceDesc &desc, const char *name, Canvas::XGfxDevice **ppDevice) final;
};
