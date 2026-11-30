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
// std::bad_alloc, and Fail for any other exception.  Call it only while handling an exception.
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
    catch (...)
    {
        return Gem::Result::Fail;
    }
}

//================================================================================================
// D3D12 debug naming - UTF-8 via SetPrivateData(WKPDID_D3DDebugObjectName)
//================================================================================================

inline void SetD3D12DebugName(ID3D12Object* pObject, const char* name)
{
    if (pObject && name)
        pObject->SetPrivateData(WKPDID_D3DDebugObjectName,
                                static_cast<UINT>(strlen(name)), name);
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
// GfxElement - Template helper for graphics Canvas elements
//================================================================================================

#pragma once

#include <string>
#include <Gem.hpp>
#include "CanvasGfx.h"

//------------------------------------------------------------------------------------------------
// Template helper for graphics objects that need Canvas element functionality
// Usage: class CMyGfxObject : public TGfxElement<XMyGfxInterface>
// This allows external plugins to implement Canvas element functionality
template<class _Base>
class TGfxElement :
    public Gem::TGeneric<_Base>
{
protected:
    // Canvas element tracking for external plugins
    Canvas::XCanvas* m_pCanvas = nullptr;
    std::string m_Name;

public:
    using BaseType = _Base;

public:
    TGfxElement() = default;
    TGfxElement(Canvas::XCanvas* pCanvas) : m_pCanvas(pCanvas) {}
    ~TGfxElement() { Unregister(); }

    // XCanvasElement interface implementation for external plugins
    GEMMETHOD_(Canvas::XCanvas *, GetCanvas)() { return m_pCanvas; }
    GEMMETHOD_(const char *, GetTypeName)() { return _Base::XFaceName; }
    GEMMETHOD_(const char *, GetName)() { return m_Name.empty() ? nullptr : m_Name.c_str(); }
    GEMMETHOD_(void, SetName)(const char * szName) { m_Name = szName ? szName : ""; }
    
    GEMMETHOD(Register)(Canvas::XCanvas* pCanvas)
    {
        if (!pCanvas) return Gem::Result::BadPointer;
        
        // Only unregister if switching to a different canvas
        if (m_pCanvas && m_pCanvas != pCanvas)
        {
            Unregister();
        }
        
        m_pCanvas = pCanvas;
        
        // External plugin: call canvas->RegisterElement
        auto result = m_pCanvas->RegisterElement(this);
        if (result != Gem::Result::Success)
        {
            m_pCanvas = nullptr;  // Clear m_pCanvas if registration failed
        }
        return result;
    }

    GEMMETHOD(Unregister)()
    {
        if (m_pCanvas)
        {
            auto result = m_pCanvas->UnregisterElement(this);
            m_pCanvas = nullptr;
            return result;
        }
        return Gem::Result::Success;
    }

    // Static helper for creating and auto-registering Canvas elements
    template<typename _Impl, typename... _Args>
    static Gem::Result CreateAndRegister(_Impl **ppElement, Canvas::XCanvas* pCanvas, _Args&&... args)
    {
        if (!ppElement || !pCanvas) 
            return Gem::Result::BadPointer;

        *ppElement = nullptr;
        
        try
        {
            // Create the object using TGenericImpl pattern, passing pCanvas as first argument
            Gem::TGemPtr<_Impl> pElement = new Gem::TGenericImpl<_Impl>(pCanvas, std::forward<_Args>(args)...);
            
            // Auto-register with Canvas
            Gem::ThrowGemError(pElement->Register(pCanvas));
            
            *ppElement = pElement.Detach();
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
    public Gem::TGeneric<Canvas::XCanvasPlugin>
{
public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(Canvas::XCanvasPlugin)
    END_GEM_INTERFACE_MAP()

    CCanvasPlugin();
    Gem::Result Initialize() { return Gem::Result::Success; }
    void Uninitialize() {}

    GEMMETHOD(CreateCanvasElement)(Canvas::XCanvas *pCanvas, Canvas::TypeId typeId, const char *name, Gem::InterfaceId iid, void **ppElement) final;
};
