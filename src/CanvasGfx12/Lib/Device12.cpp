//================================================================================================
// Device12
//================================================================================================

#include "pch.h"

#include "RenderQueue12.h"
#include "Texture12.h"
#include "Buffer12.h"
#include "MeshData12.h"
#include "Material12.h"

//------------------------------------------------------------------------------------------------
static void __stdcall D3D12DebugMessageCallback(
    D3D12_MESSAGE_CATEGORY /*Category*/,
    D3D12_MESSAGE_SEVERITY Severity,
    D3D12_MESSAGE_ID ID,
    LPCSTR pDescription,
    void* pContext)
{
    try
    {
        auto* pLogger = static_cast<Canvas::XLogger*>(pContext);

        switch (Severity)
        {
        case D3D12_MESSAGE_SEVERITY_CORRUPTION:
            Canvas::LogCritical(pLogger, "[D3D12 %u] %s", static_cast<unsigned>(ID), pDescription);
            break;
        case D3D12_MESSAGE_SEVERITY_ERROR:
            Canvas::LogError(pLogger, "[D3D12 %u] %s", static_cast<unsigned>(ID), pDescription);
            break;
        case D3D12_MESSAGE_SEVERITY_WARNING:
            Canvas::LogWarn(pLogger, "[D3D12 %u] %s", static_cast<unsigned>(ID), pDescription);
            break;
        case D3D12_MESSAGE_SEVERITY_INFO:
            Canvas::LogInfo(pLogger, "[D3D12 %u] %s", static_cast<unsigned>(ID), pDescription);
            break;
        case D3D12_MESSAGE_SEVERITY_MESSAGE:
        default:
            Canvas::LogDebug(pLogger, "[D3D12 %u] %s", static_cast<unsigned>(ID), pDescription);
            break;
        }
    }
    catch (...)
    {
        // Never let exceptions escape across the D3D runtime boundary.
    }
}

//------------------------------------------------------------------------------------------------
CDevice12::CDevice12(Canvas::XEngine* pEngine, const Canvas::GfxDeviceDesc &desc, const char * name) :
    TGfxObject(pEngine),
    m_Validation(desc.Validation)
{
    if (name != nullptr)
        SetName(name);
}

//------------------------------------------------------------------------------------------------
CDevice12::~CDevice12()
{
    // The render queue drains its GPU work and returns its resources to the device first, while
    // the debug callback still reports what it does
    m_pRenderQueueImpl = nullptr;
    m_pRenderQueue = nullptr;

    // Unregister the debug callback first - the spec guarantees this will not
    // return until any outstanding callbacks have completed, so it is safe to
    // release the cached logger immediately afterwards.
    if (m_pInfoQueue1 && m_debugCallbackCookie != 0)
    {
        m_pInfoQueue1->UnregisterMessageCallback(m_debugCallbackCookie);
        m_debugCallbackCookie = 0;
    }
    m_pInfoQueue1.Release();
    m_pDebugLogger = nullptr;

    // Drain the copy queue and unregister its timeline before tearing down the
    // resource manager - the copy queue defers releases through the manager's
    // per-timeline queues which Shutdown() will then drain.
    m_CopyQueue.Shutdown();

    // Drain the resource manager before members are destroyed, breaking the
    // CDevice12 -> manager -> CBuffer12 -> CDevice12 reference cycle.
    m_ResourceManager.Shutdown();
}

//------------------------------------------------------------------------------------------------
void CDevice12::Initialize()
{
    // Creation catches a GemError and returns its result, so each failure is thrown as one.
    try
    {
        // Each device comes from its own factory, kept out of the runtime's per-adapter device
        // singleton, so its validation applies to it alone
        CComPtr<ID3D12DeviceFactory> pDeviceFactory;
        ThrowFailedHResult(D3D12GetInterface(CLSID_D3D12DeviceFactory, IID_PPV_ARGS(&pDeviceFactory)));
        ThrowFailedHResult(pDeviceFactory->SetFlags(D3D12_DEVICE_FACTORY_FLAG_DISALLOW_STORING_NEW_DEVICE_AS_SINGLETON));
        if (m_Validation != Canvas::GfxValidation::Off)
        {
            // Fails when the debug layer is not installed
            CComPtr<ID3D12Debug3> pDebug;
            if (FAILED(pDeviceFactory->GetConfigurationInterface(CLSID_D3D12Debug, IID_PPV_ARGS(&pDebug))))
            {
                Canvas::LogError(GetLogger(), "CDevice12::Initialize: the D3D12 debug layer is unavailable");
                throw Gem::GemError(Gem::Result::Unavailable);
            }
            pDebug->EnableDebugLayer();
            if (m_Validation == Canvas::GfxValidation::GpuBased)
                pDebug->SetEnableGPUBasedValidation(TRUE);
        }

        // A runtime older than the Agility SDK CanvasGfx12 is built against has no
        // ID3D12Device16. The executable loads the Agility runtime by exporting D3D12SDKVersion
        // and D3D12SDKPath.
        CComPtr<ID3D12Device16> pDevice;
        const HRESULT hrCreate = pDeviceFactory->CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&pDevice));
        if (hrCreate == E_NOINTERFACE)
        {
            Canvas::LogError(GetLogger(), "CDevice12::Initialize: the D3D12 runtime predates Agility SDK %u; "
                             "the executable exports D3D12SDKVersion and D3D12SDKPath to load it", D3D12_SDK_VERSION);
            throw Gem::GemError(Gem::Result::Unavailable);
        }
        ThrowFailedHResult(hrCreate);
        m_pD3DDevice.Attach(pDevice.Detach());

        if (GetName())
            SetD3D12DebugName(m_pD3DDevice, GetName());

        // Log the GPU device name and adapter information
        LUID adapterLuid = m_pD3DDevice->GetAdapterLuid();
        CComPtr<IDXGIFactory4> pFactory;
        CComPtr<IDXGIAdapter1> pAdapter;
        ThrowFailedHResult(CreateDXGIFactory2(0, IID_PPV_ARGS(&pFactory)));
        ThrowFailedHResult(pFactory->EnumAdapterByLuid(adapterLuid, IID_PPV_ARGS(&pAdapter)));
        
        DXGI_ADAPTER_DESC1 adapterDesc;
        ThrowFailedHResult(pAdapter->GetDesc1(&adapterDesc));
        
        // Get driver version using CheckInterfaceSupport
        LARGE_INTEGER driverVersion = {};
        HRESULT hr = pAdapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &driverVersion);
        
        char deviceName[256];
        WideCharToMultiByte(CP_UTF8, 0, adapterDesc.Description, -1, deviceName, sizeof(deviceName), nullptr, nullptr);
        
        if (SUCCEEDED(hr))
        {
            // Extract driver version components from the LARGE_INTEGER (Product.Version.SubVersion.Build)
            UINT driverProduct = HIWORD(driverVersion.HighPart);
            UINT driverVersionNum = LOWORD(driverVersion.HighPart);
            UINT driverSubVersion = HIWORD(driverVersion.LowPart);
            UINT driverBuild = LOWORD(driverVersion.LowPart);
            
            Canvas::LogInfo(GetLogger(), "D3D12 Device created: %s (VendorId: 0x%04X, DeviceId: 0x%04X, Driver: %u.%u.%u.%u)", 
                            deviceName, adapterDesc.VendorId, adapterDesc.DeviceId,
                            driverProduct, driverVersionNum, driverSubVersion, driverBuild);
        }
        else
        {
            Canvas::LogInfo(GetLogger(), "D3D12 Device created: %s (VendorId: 0x%04X, DeviceId: 0x%04X)", 
                            deviceName, adapterDesc.VendorId, adapterDesc.DeviceId);
        }

        const char *validationName = "off";
        switch (m_Validation)
        {
        case Canvas::GfxValidation::DebugLayer: validationName = "debug-layer"; break;
        case Canvas::GfxValidation::GpuBased:   validationName = "gpu-based";   break;
        default: break;
        }
        Canvas::LogInfo(GetLogger(), "D3D12 validation: %s", validationName);

        // Register a debug layer message callback so D3D12 validation messages
        // are routed through the Canvas logger. This is best-effort - older
        // runtimes that lack ID3D12InfoQueue1 will simply skip registration.
        CComPtr<ID3D12InfoQueue1> pInfoQueue1;
        if (m_Validation != Canvas::GfxValidation::Off &&
            SUCCEEDED(m_pD3DDevice->QueryInterface(IID_PPV_ARGS(&pInfoQueue1))))
        {
            m_pDebugLogger = GetLogger();
            DWORD cookie = 0;
            if (m_pDebugLogger && SUCCEEDED(pInfoQueue1->RegisterMessageCallback(
                D3D12DebugMessageCallback,
                D3D12_MESSAGE_CALLBACK_FLAG_NONE,
                static_cast<Canvas::XLogger*>(m_pDebugLogger),
                &cookie)))
            {
                m_pInfoQueue1 = pInfoQueue1;
                m_debugCallbackCookie = cookie;
                // Default the storage filter to warnings-and-above
                SetDebugMessageSeverity(Canvas::GfxDebugSeverity::Warning);
                Canvas::LogInfo(GetLogger(), "D3D12 debug message callback registered");
            }
            else
            {
                m_pDebugLogger = nullptr;
            }
        }

        m_ResourceManager.Initialize(this);
        m_CopyQueue.Initialize(this);
        InitializeDescriptorHeap();

        // A GPU has one rendering engine, so the device has one render queue
        Gem::TGemPtr<CRenderQueue12> pRenderQueue;
        Gem::ThrowGemError(TGfxObject<CRenderQueue12>::CreateAndRegister(&pRenderQueue, GetEngine(), this, "RenderQueue"));
        m_pRenderQueueImpl = pRenderQueue.Get();
        m_pRenderQueue = pRenderQueue.Get();
    }
    catch (const _com_error &e)
    {
        Canvas::LogError(GetLogger(), "CDevice12::Initialize: HRESULT 0x%08x", e.Error());
        throw Gem::GemError(ResultFromHRESULT(e.Error()));
    }
}

//------------------------------------------------------------------------------------------------
HRESULT CDevice12::CheckFeatureSupport(D3D12_FEATURE feature, void *pData, UINT dataSize) const
{
    // CheckFeatureSupport1 caps what it reports at the given SDK version, so a newer runtime
    // reports nothing CanvasGfx12 was not written for
    return m_pD3DDevice->CheckFeatureSupport1(feature, pData, dataSize, D3D12_SDK_VERSION);
}

//------------------------------------------------------------------------------------------------
void CDevice12::InitializeDescriptorHeap()
{
    D3D12_DESCRIPTOR_HEAP_DESC desc = {};
    desc.Type           = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    desc.Flags          = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    desc.NumDescriptors = kNumShaderResourceDescriptors;
    ThrowFailedHResult(m_pD3DDevice->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&m_pShaderResourceDescriptorHeap)));
    SetD3D12DebugName(m_pShaderResourceDescriptorHeap, "Device_SRV_DescHeap");

    m_CbvSrvUavIncrement = m_pD3DDevice->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

    // Persistent allocator owns the low region; render-queue rings own the high region.
    m_PersistentSrvAllocator.Initialize(0, kNumPersistentSrvDescriptors);

    // Reserve the shared all-null material block up front, bound by mesh draws for groups that
    // legitimately have no material (MeshDataGroupDesc::pMaterial is documented optional).
    m_DefaultMaterialSlot = m_PersistentSrvAllocator.Allocate(kMaterialDescriptorCount);
    for (UINT i = 0; i < kMaterialDescriptorCount; ++i)
        WriteTexture2DSRV(m_DefaultMaterialSlot + i, nullptr);
}

//------------------------------------------------------------------------------------------------
void CDevice12::AcquireTransientSrvRange(UINT& baseSlotOut, UINT& countOut)
{
    if (m_TransientSrvRangeClaimed)
    {
        Canvas::LogError(GetLogger(),
            "CDevice12: the shared descriptor heap's transient partition is already owned by a "
            "render queue; only one render queue per device is supported.");
        throw Gem::GemError(Gem::Result::Unavailable);
    }

    m_TransientSrvRangeClaimed = true;
    baseSlotOut = kNumPersistentSrvDescriptors;
    countOut    = kNumTransientSrvDescriptors;
}

//------------------------------------------------------------------------------------------------
D3D12_CPU_DESCRIPTOR_HANDLE CDevice12::GetSrvCpuHandle(UINT slot) const
{
    return CD3DX12_CPU_DESCRIPTOR_HANDLE(
        m_pShaderResourceDescriptorHeap->GetCPUDescriptorHandleForHeapStart(), slot, m_CbvSrvUavIncrement);
}

//------------------------------------------------------------------------------------------------
D3D12_GPU_DESCRIPTOR_HANDLE CDevice12::GetSrvGpuHandle(UINT slot) const
{
    return CD3DX12_GPU_DESCRIPTOR_HANDLE(
        m_pShaderResourceDescriptorHeap->GetGPUDescriptorHandleForHeapStart(), slot, m_CbvSrvUavIncrement);
}

//------------------------------------------------------------------------------------------------
void CDevice12::WriteStructuredBufferSRV(UINT slot, CBuffer12* pBuffer, UINT stride)
{
    // A null SRV is described as a structured buffer too: shaders declare these slots as
    // StructuredBuffer, and the debug layer checks the descriptor's kind even when it is null.
    ID3D12Resource* pResource = pBuffer ? pBuffer->GetD3DResource() : nullptr;
    D3D12_SHADER_RESOURCE_VIEW_DESC d = {};
    d.Format                     = DXGI_FORMAT_UNKNOWN;
    d.ViewDimension              = D3D12_SRV_DIMENSION_BUFFER;
    d.Shader4ComponentMapping    = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    d.Buffer.NumElements         = pResource ? static_cast<UINT>(pResource->GetDesc().Width / stride) : 0;
    d.Buffer.StructureByteStride = stride;
    m_pD3DDevice->CreateShaderResourceView(pResource, &d, GetSrvCpuHandle(slot));
}

//------------------------------------------------------------------------------------------------
void CDevice12::WriteTexture2DSRV(UINT slot, CTexture12* pTexture)
{
    D3D12_CPU_DESCRIPTOR_HANDLE h = GetSrvCpuHandle(slot);
    if (pTexture)
    {
        D3D12_RESOURCE_DESC rd = pTexture->GetD3DResource()->GetDesc();
        D3D12_SHADER_RESOURCE_VIEW_DESC d = {};
        d.Format                  = rd.Format;
        d.ViewDimension           = D3D12_SRV_DIMENSION_TEXTURE2D;
        d.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        d.Texture2D.MipLevels     = rd.MipLevels ? rd.MipLevels : 1;
        m_pD3DDevice->CreateShaderResourceView(pTexture->GetD3DResource(), &d, h);
    }
    else
    {
        D3D12_SHADER_RESOURCE_VIEW_DESC nullDesc = {};
        nullDesc.Format                  = DXGI_FORMAT_R8G8B8A8_UNORM;
        nullDesc.ViewDimension           = D3D12_SRV_DIMENSION_TEXTURE2D;
        nullDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        nullDesc.Texture2D.MipLevels     = 1;
        m_pD3DDevice->CreateShaderResourceView(nullptr, &nullDesc, h);
    }
}

//------------------------------------------------------------------------------------------------
D3D12_GPU_DESCRIPTOR_HANDLE CDevice12::GetDefaultMaterialTableHandle()
{
    return GetSrvGpuHandle(m_DefaultMaterialSlot);
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(Canvas::XGfxRenderQueue *) CDevice12::GetRenderQueue()
{
    return m_pRenderQueue.Get();
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CDevice12::CreateSwapChain(const Canvas::NativeWindow &window, bool Windowed, Canvas::XGfxSwapChain **ppSwapChain, Canvas::GfxFormat Format, uint32_t NumBuffers)
{
    Canvas::CFunctionSentinel sentinel("XGfxDevice::CreateSwapChain", GetLogger());
    if (!ppSwapChain)
    {
        sentinel.SetResultCode(Gem::Result::BadPointer);
        return Gem::Result::BadPointer;
    }
    *ppSwapChain = nullptr;
    if (window.Kind != Canvas::NativeWindowKind::Win32 || window.Win32.hWnd == nullptr)
    {
        sentinel.SetResultCode(Gem::Result::InvalidArg);
        return Gem::Result::InvalidArg;
    }

    try
    {
        HWND hWnd = static_cast<HWND>(window.Win32.hWnd);

        // Create and register the swapchain
        Gem::TGemPtr<CSwapChain12> pSwapChain;
        Gem::ThrowGemError(TGfxObject<CSwapChain12>::CreateAndRegister<CSwapChain12>(&pSwapChain, GetEngine(), hWnd, Windowed, m_pRenderQueueImpl, Format, NumBuffers, "SwapChain"));

        return pSwapChain->QueryInterface(ppSwapChain);
    }
    catch (const Gem::GemError &e)
    {
        sentinel.SetResultCode(e.Result());
        return e.Result();
    }
    catch (...)
    {
        const Gem::Result result = ResultFromCurrentException();
        sentinel.SetResultCode(result);
        return result;
    }
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CDevice12::CreateMaterial(const char *name, Canvas::XGfxMaterial **ppMaterial)
{
    Canvas::CFunctionSentinel sentinel("XGfxDevice::CreateMaterial", GetLogger());

    if (!ppMaterial)
        return Gem::Result::BadPointer;

    *ppMaterial = nullptr;

    try
    {
        Gem::TGemPtr<CMaterial12> pMaterial;
        Gem::ThrowGemError(TGfxObject<Canvas::XGfxMaterial>::CreateAndRegister<CMaterial12>(
            &pMaterial, GetEngine(), this, name));
        *ppMaterial = pMaterial.Detach();
        return Gem::Result::Success;
    }
    catch (const Gem::GemError &e)
    {
        sentinel.SetResultCode(e.Result());
        return e.Result();
    }
    catch (...)
    {
        const Gem::Result result = ResultFromCurrentException();
        sentinel.SetResultCode(result);
        return result;
    }
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CDevice12::CreateTexture(const Canvas::GfxTextureDesc &desc, const char *name, Canvas::XGfxTexture **ppTexture)
{
    Canvas::CFunctionSentinel sentinel("XGfxDevice::CreateTexture", GetLogger());
    
    if (!ppTexture)
        return Gem::Result::BadPointer;
    
    *ppTexture = nullptr;
    
    try
    {
        // Convert GfxTextureDesc to D3D12_RESOURCE_DESC1
        D3D12_RESOURCE_DESC1 resourceDesc = {};
        
        switch (desc.Dimension)
        {
        case Canvas::GfxTextureDimension::Dimension1D:
            resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE1D;
            resourceDesc.Width = desc.Width;
            resourceDesc.Height = 1;
            resourceDesc.DepthOrArraySize = static_cast<UINT16>(desc.ArraySize);
            break;
        case Canvas::GfxTextureDimension::Dimension2D:
            resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            resourceDesc.Width = desc.Width;
            resourceDesc.Height = desc.Height;
            resourceDesc.DepthOrArraySize = static_cast<UINT16>(desc.ArraySize);
            break;
        case Canvas::GfxTextureDimension::Dimension3D:
            resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE3D;
            resourceDesc.Width = desc.Width;
            resourceDesc.Height = desc.Height;
            resourceDesc.DepthOrArraySize = static_cast<UINT16>(desc.Depth);
            break;
        case Canvas::GfxTextureDimension::DimensionCube:
            resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            resourceDesc.Width = desc.Width;
            resourceDesc.Height = desc.Height;
            resourceDesc.DepthOrArraySize = static_cast<UINT16>(desc.ArraySize * 6);
            break;
        }
        
        resourceDesc.MipLevels = static_cast<UINT16>(desc.MipLevels);
        resourceDesc.Format = CanvasFormatToDXGIFormat(desc.Format);
        if (resourceDesc.Format == DXGI_FORMAT_UNKNOWN)
        {
            Canvas::LogError(GetLogger(), "XGfxDevice::CreateTexture: '%s' has format %u, which this backend cannot create",
                name ? name : "", static_cast<uint32_t>(desc.Format));
            throw Gem::GemError(Gem::Result::InvalidArg);
        }
        resourceDesc.SampleDesc.Count = 1;
        resourceDesc.SampleDesc.Quality = 0;
        resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        resourceDesc.Flags = D3D12_RESOURCE_FLAG_NONE;
        
        // Set resource flags based on GfxTextureFlags
        if (Canvas::HasAnyFlag(desc.Flags, Canvas::GfxTextureFlags::RenderTarget))
            resourceDesc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        if (Canvas::HasAnyFlag(desc.Flags, Canvas::GfxTextureFlags::DepthStencil))
            resourceDesc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
        if (Canvas::HasAnyFlag(desc.Flags, Canvas::GfxTextureFlags::UnorderedAccess))
            resourceDesc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        
        // Determine heap properties and initial state
        D3D12_HEAP_PROPERTIES heapProps = {};
        D3D12_BARRIER_LAYOUT initialLayout;
        
        if (Canvas::HasAnyFlag(desc.Flags, Canvas::GfxTextureFlags::CpuUpload))
        {
            heapProps.Type = D3D12_HEAP_TYPE_UPLOAD;
            initialLayout = D3D12_BARRIER_LAYOUT_UNDEFINED;
        }
        else if (Canvas::HasAnyFlag(desc.Flags, Canvas::GfxTextureFlags::CpuReadback))
        {
            heapProps.Type = D3D12_HEAP_TYPE_READBACK;
            initialLayout = D3D12_BARRIER_LAYOUT_UNDEFINED;
        }
        else
        {
            heapProps.Type = D3D12_HEAP_TYPE_DEFAULT;
            initialLayout = D3D12_BARRIER_LAYOUT_COMMON;
        }
        
        heapProps.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
        heapProps.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
        heapProps.CreationNodeMask = 1;
        heapProps.VisibleNodeMask = 1;
        
        // Provide optimized clear value for render target and depth-stencil textures
        D3D12_CLEAR_VALUE clearValue = {};
        const D3D12_CLEAR_VALUE* pOptimizedClearValue = nullptr;
        
        if (Canvas::HasAnyFlag(desc.Flags, Canvas::GfxTextureFlags::DepthStencil))
        {
            clearValue.Format = resourceDesc.Format;
            clearValue.DepthStencil.Depth = 0.0f;  // Reverse-Z: far plane
            clearValue.DepthStencil.Stencil = 0;
            pOptimizedClearValue = &clearValue;
        }
        else if (Canvas::HasAnyFlag(desc.Flags, Canvas::GfxTextureFlags::RenderTarget))
        {
            clearValue.Format = resourceDesc.Format;
            clearValue.Color[0] = 0.0f;
            clearValue.Color[1] = 0.0f;
            clearValue.Color[2] = 0.0f;
            clearValue.Color[3] = 0.0f;
            pOptimizedClearValue = &clearValue;
        }
        
        // Create the resource
        CComPtr<ID3D12Resource> pResource;
        ThrowFailedHResult(m_pD3DDevice->CreateCommittedResource3(
            &heapProps,
            D3D12_HEAP_FLAG_NONE,
            &resourceDesc,
            initialLayout,
            pOptimizedClearValue,
            nullptr,
            0,
            nullptr,
            IID_PPV_ARGS(&pResource)));
        
        // Create and register the CTexture12 wrapper
        Gem::TGemPtr<CTexture12> pTexture;
        Gem::ThrowGemError(TGfxObject<Canvas::XGfxTexture>::CreateAndRegister<CTexture12>(&pTexture, GetEngine(), this, pResource, initialLayout, desc, name));
        
        return pTexture->QueryInterface(ppTexture);
    }
    catch (const _com_error &e)
    {
        Canvas::LogError(GetLogger(), "CDevice12::CreateTexture: HRESULT 0x%08x", e.Error());
        sentinel.SetResultCode(ResultFromHRESULT(e.Error()));
        return ResultFromHRESULT(e.Error());
    }
    catch (const Gem::GemError &e)
    {
        sentinel.SetResultCode(e.Result());
        return e.Result();
    }
    catch (...)
    {
        const Gem::Result result = ResultFromCurrentException();
        sentinel.SetResultCode(result);
        return result;
    }
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CDevice12::CreateBuffer(uint64_t sizeInBytes, Canvas::GfxMemoryUsage memoryUsage, const char *name, Canvas::XGfxBuffer **ppBuffer)
{
    Canvas::CFunctionSentinel sentinel("XGfxDevice::CreateBuffer", GetLogger());
    
    if (!ppBuffer)
        return Gem::Result::BadPointer;
    
    *ppBuffer = nullptr;
    
    try
    {
        // Create buffer resource descriptor (D3D12_RESOURCE_DESC1 for Enhanced Barriers)
        D3D12_RESOURCE_DESC1 bufferDesc = {};
        bufferDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        bufferDesc.Alignment = 0;
        bufferDesc.Width = sizeInBytes;
        bufferDesc.Height = 1;
        bufferDesc.DepthOrArraySize = 1;
        bufferDesc.MipLevels = 1;
        bufferDesc.Format = DXGI_FORMAT_UNKNOWN;
        bufferDesc.SampleDesc.Count = 1;
        bufferDesc.SampleDesc.Quality = 0;
        bufferDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        bufferDesc.Flags = D3D12_RESOURCE_FLAG_NONE;
        
        // Create buffer with Enhanced Barriers API
        D3D12_HEAP_PROPERTIES heapProps = {};
        heapProps.Type = GfxMemoryUsageToD3D12HeapType(memoryUsage);
        heapProps.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
        heapProps.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
        heapProps.CreationNodeMask = 1;
        heapProps.VisibleNodeMask = 1;
        
        // Buffers don't have layouts in Enhanced Barriers - use UNDEFINED
        D3D12_BARRIER_LAYOUT initialLayout = D3D12_BARRIER_LAYOUT_UNDEFINED;
        
        // Create the resource
        CComPtr<ID3D12Resource> pResource;
        ThrowFailedHResult(m_pD3DDevice->CreateCommittedResource3(
            &heapProps,
            D3D12_HEAP_FLAG_NONE,
            &bufferDesc,
            initialLayout,
            nullptr,
            nullptr,
            0,
            nullptr,
            IID_PPV_ARGS(&pResource)));
        
        // Create and register the CBuffer12 wrapper.  An unnamed buffer's resource takes a debug
        // name of its memory usage.
        Gem::TGemPtr<CBuffer12> pBuffer;
        Gem::ThrowGemError(TGfxObject<Canvas::XGfxBuffer>::CreateAndRegister<CBuffer12>(&pBuffer, GetEngine(), pResource, name));
        if (!name)
        {
            SetD3D12DebugName(pResource, (memoryUsage == Canvas::GfxMemoryUsage::HostWrite) ? "CanvasGfx_UploadBuffer"
                                       : (memoryUsage == Canvas::GfxMemoryUsage::DeviceLocal) ? "CanvasGfx_DeviceBuffer"
                                       : "CanvasGfx_Buffer");
        }
        
        return pBuffer->QueryInterface(ppBuffer);
    }
    catch (const _com_error &e)
    {
        Canvas::LogError(GetLogger(), "CDevice12::CreateBuffer: HRESULT 0x%08x", e.Error());
        sentinel.SetResultCode(ResultFromHRESULT(e.Error()));
        return ResultFromHRESULT(e.Error());
    }
    catch (const Gem::GemError &e)
    {
        sentinel.SetResultCode(e.Result());
        return e.Result();
    }
    catch (...)
    {
        const Gem::Result result = ResultFromCurrentException();
        sentinel.SetResultCode(result);
        return result;
    }
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CDevice12::CreateMeshData(
    const Canvas::MeshDataDesc &desc,
    const char *name,
    Canvas::XGfxMeshData **ppMesh)
{
    if (!ppMesh)
        return Gem::Result::BadPointer;

    *ppMesh = nullptr;

    if (desc.GroupCount == 0 || desc.pGroups == nullptr)
        return Gem::Result::InvalidArg;

    // Per-topology stream requirements: positions are always required;
    // TriangleList additionally requires normals; PatchList4CP requires
    // UV0 (per-CP map UVs) and Normal (per-CP base direction along which
    // the displacement extends the CP).
    uint32_t totalVertexCount = 0;
    Canvas::Math::AABB meshBounds;
    const uint32_t verticesPerPrimitive =
        desc.Topology == Canvas::GfxPrimitiveTopology::PatchList4CP ? 4u : 3u;
    for (uint32_t gi = 0; gi < desc.GroupCount; ++gi)
    {
        const Canvas::MeshDataGroupDesc &g = desc.pGroups[gi];
        if (g.VertexCount == 0)
            return Gem::Result::InvalidArg;
        if (g.IndexCount != 0 && g.pIndices == nullptr)
            return Gem::Result::BadPointer;
        if ((g.IndexCount != 0 ? g.IndexCount : g.VertexCount) % verticesPerPrimitive != 0)
            return Gem::Result::InvalidArg;
        for (uint32_t ii = 0; ii < g.IndexCount; ++ii)
        {
            if (g.pIndices[ii] >= g.VertexCount)
                return Gem::Result::OutOfRange;
        }
        if (g.pPositions == nullptr)
            return Gem::Result::InvalidArg;
        if (desc.Topology == Canvas::GfxPrimitiveTopology::TriangleList &&
            g.pNormals == nullptr)
            return Gem::Result::InvalidArg;
        if (desc.Topology == Canvas::GfxPrimitiveTopology::PatchList4CP &&
            (g.pUV0 == nullptr || g.pNormals == nullptr))
            return Gem::Result::InvalidArg;
        for (uint32_t vi = 0; vi < g.VertexCount; ++vi)
            meshBounds.ExpandToInclude(g.pPositions[vi]);
        totalVertexCount += g.VertexCount;
    }

    const char *baseName = name;

    try
    {
        std::vector<CMeshData12::GroupResources> groups(desc.GroupCount);

        // Pre-compute a single staging allocation that holds every
        // stream of every group concatenated, so the upload ring is
        // amortized across the whole mesh.
        struct StreamLayout
        {
            uint32_t                                Group;
            Canvas::GfxVertexBufferType             Type;
            const void                             *pSrc;
            uint64_t                                Size;
            uint64_t                                StagingOffset;
            uint32_t                                IndexStride = 0;  // 2 or 4 for the group's indices, 0 for a vertex stream
        };

        // Each group contributes up to 6 vertex streams: Position (required) plus
        // optional Normal, UV0, Tangent, BoneWeights, BoneIndices, and its optional
        // indices (see push_back calls below). Reserve the worst case to avoid
        // reallocation during fill.
        constexpr uint32_t kMaxStreamsPerGroup = 7;
        std::vector<StreamLayout> streams;
        streams.reserve(desc.GroupCount * kMaxStreamsPerGroup);

        uint64_t stagingTotal = 0;
        for (uint32_t gi = 0; gi < desc.GroupCount; ++gi)
        {
            const Canvas::MeshDataGroupDesc &g = desc.pGroups[gi];
            const uint64_t v4Size  = static_cast<uint64_t>(g.VertexCount) * sizeof(Canvas::Math::FloatVector4);
            const uint64_t v2Size  = static_cast<uint64_t>(g.VertexCount) * sizeof(Canvas::Math::FloatVector2);
            const uint64_t ui4Size = static_cast<uint64_t>(g.VertexCount) * sizeof(Canvas::Math::UIntVector4);

            // Position is required.  All others uploaded only when supplied.
            streams.push_back({ gi, Canvas::GfxVertexBufferType::Position, g.pPositions, v4Size, stagingTotal });
            stagingTotal += v4Size;
            if (g.pNormals)
            {
                streams.push_back({ gi, Canvas::GfxVertexBufferType::Normal, g.pNormals, v4Size, stagingTotal });
                stagingTotal += v4Size;
            }
            if (g.pUV0)
            {
                streams.push_back({ gi, Canvas::GfxVertexBufferType::UV0, g.pUV0, v2Size, stagingTotal });
                stagingTotal += v2Size;
            }
            if (g.pTangents)
            {
                streams.push_back({ gi, Canvas::GfxVertexBufferType::Tangent, g.pTangents, v4Size, stagingTotal });
                stagingTotal += v4Size;
            }
            if (g.pBoneWeights)
            {
                streams.push_back({ gi, Canvas::GfxVertexBufferType::BoneWeights, g.pBoneWeights, v4Size, stagingTotal });
                stagingTotal += v4Size;
            }
            if (g.pBoneIndices)
            {
                streams.push_back({ gi, Canvas::GfxVertexBufferType::BoneIndices, g.pBoneIndices, ui4Size, stagingTotal });
                stagingTotal += ui4Size;

                // The vertex shader reads all four of a vertex's bone indices
                uint64_t boneCount = 0;
                for (uint32_t v = 0; v < g.VertexCount; ++v)
                {
                    const Canvas::Math::UIntVector4 &indices = g.pBoneIndices[v];
                    for (uint32_t k = 0; k < 4; ++k)
                        boneCount = (std::max)(boneCount, static_cast<uint64_t>(indices[k]) + 1);
                }
                groups[gi].SkinBoneCount = static_cast<uint32_t>((std::min)(boneCount, static_cast<uint64_t>(UINT32_MAX)));
            }

            // A group whose vertices all fit 16-bit indices stores them as 16-bit values
            groups[gi].DrawVertexCount = g.IndexCount != 0 ? g.IndexCount : g.VertexCount;
            if (g.IndexCount != 0)
            {
                const uint32_t stride = g.VertexCount <= 0xFFFFu ? 2u : 4u;
                const uint64_t indexSize = static_cast<uint64_t>(g.IndexCount) * stride;
                streams.push_back({ gi, Canvas::GfxVertexBufferType::Position, g.pIndices, indexSize, stagingTotal, stride });
                stagingTotal += (indexSize + 15) & ~uint64_t(15);
                groups[gi].IndexFormat = stride == 2 ? DXGI_FORMAT_R16_UINT : DXGI_FORMAT_R32_UINT;
            }
        }

        HostWriteAllocation staging;
        Gem::ThrowGemError(m_CopyQueue.GetUploadRing().AllocateFromRing(stagingTotal, staging));
        {
            uint8_t *dst = static_cast<uint8_t *>(staging.pMapped);
            for (const StreamLayout &s : streams)
            {
                if (s.IndexStride == 2)
                {
                    const uint32_t *pSrc = static_cast<const uint32_t *>(s.pSrc);
                    uint16_t *pDst = reinterpret_cast<uint16_t *>(dst + s.StagingOffset);
                    for (uint64_t ii = 0; ii < s.Size / 2; ++ii)
                        pDst[ii] = static_cast<uint16_t>(pSrc[ii]);
                }
                else
                    memcpy(dst + s.StagingOffset, s.pSrc, static_cast<size_t>(s.Size));
            }
        }

        D3D12_RESOURCE_DESC bufDesc = {};
        bufDesc.Dimension        = D3D12_RESOURCE_DIMENSION_BUFFER;
        bufDesc.Height           = 1;
        bufDesc.DepthOrArraySize = 1;
        bufDesc.MipLevels        = 1;
        bufDesc.SampleDesc.Count = 1;
        bufDesc.Layout           = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

        auto streamSuffix = [](Canvas::GfxVertexBufferType t) -> const char *
        {
            switch (t)
            {
            case Canvas::GfxVertexBufferType::Position:    return "_Positions";
            case Canvas::GfxVertexBufferType::Normal:      return "_Normals";
            case Canvas::GfxVertexBufferType::UV0:         return "_UV0";
            case Canvas::GfxVertexBufferType::Tangent:     return "_Tangents";
            case Canvas::GfxVertexBufferType::BoneWeights: return "_BoneWeights";
            case Canvas::GfxVertexBufferType::BoneIndices: return "_BoneIndices";
            default:                                       return "_Stream";
            }
        };

        for (const StreamLayout &s : streams)
        {
            std::string streamName = baseName ? std::string(baseName) : std::string("Mesh");
            streamName += s.IndexStride ? "_Indices" : streamSuffix(s.Type);
            if (desc.GroupCount > 1)
            {
                streamName += "_g";
                streamName += std::to_string(s.Group);
            }

            bufDesc.Width = s.Size;
            ResourceAllocation alloc;
            Gem::ThrowGemError(m_ResourceManager.Alloc(bufDesc, D3D12_BARRIER_LAYOUT_UNDEFINED, alloc, streamName.c_str()));

            Gem::TGemPtr<CBuffer12> pBuffer;
            Gem::ThrowGemError(TGfxObject<Canvas::XGfxBuffer>::CreateAndRegister<CBuffer12>(
                &pBuffer, GetEngine(), alloc.pResource, streamName.c_str()));
            pBuffer->SetAllocationTracking(this, alloc.AllocationKey, alloc.SizeInUnits, alloc.AllocatorTier);

            Gem::TGemPtr<Gem::XGeneric> pKeepAlive;
            pBuffer->QueryInterface(&pKeepAlive);
            m_CopyQueue.EnqueueBufferCopy(
                staging.pResource, staging.ResourceOffset + s.StagingOffset,
                pBuffer->GetD3DResource(), 0,
                s.Size,
                std::move(pKeepAlive));

            Canvas::GfxResourceAllocation vb;
            vb.pBuffer = pBuffer;
            vb.Offset  = 0;
            vb.Size    = s.Size;

            CMeshData12::GroupResources &group = groups[s.Group];
            if (s.IndexStride)
            {
                group.IndexBuffer = vb;
                continue;
            }
            switch (s.Type)
            {
            case Canvas::GfxVertexBufferType::Position:    group.PositionVB    = vb; break;
            case Canvas::GfxVertexBufferType::Normal:      group.NormalVB      = vb; break;
            case Canvas::GfxVertexBufferType::UV0:         group.UV0VB         = vb; break;
            case Canvas::GfxVertexBufferType::Tangent:     group.TangentVB     = vb; break;
            case Canvas::GfxVertexBufferType::BoneWeights: group.BoneWeightsVB = vb; break;
            case Canvas::GfxVertexBufferType::BoneIndices: group.BoneIndicesVB = vb; break;
            default: break;
            }
        }

        // Attach materials (if any) to their groups.
        for (uint32_t gi = 0; gi < desc.GroupCount; ++gi)
            groups[gi].pMaterial = desc.pGroups[gi].pMaterial;

        // Populate each group's persistent mesh-stream descriptor block: kMeshStreamDescriptorCount
        // contiguous SRVs in the shared heap (normals t1, UV0 t2, tangents t3, bone indices t10,
        // bone weights t11),
        // null where the stream is absent.  Created once here and bound by GPU handle every draw.
        for (size_t gi = 0; gi < groups.size(); ++gi)
        {
            auto& group = groups[gi];
            const UINT base = AllocatePersistentDescriptors(kMeshStreamDescriptorCount);
            if (base == CDescriptorHeapAllocator::kInvalidSlot)
            {
                // Roll back the blocks already taken for earlier groups: the CMeshData12 that frees
                // them on destruction has not been created yet, so nothing else owns them.
                for (size_t gj = 0; gj < gi; ++gj)
                    FreePersistentDescriptors(groups[gj].StreamDescriptorBase, kMeshStreamDescriptorCount);
                throw Gem::GemError(Gem::Result::OutOfMemory);
            }
            group.StreamDescriptorBase = base;

            auto bufOf = [](Canvas::GfxResourceAllocation& a) -> CBuffer12*
            {
                return a.pBuffer ? static_cast<CBuffer12*>(a.pBuffer.Get()) : nullptr;
            };
            WriteStructuredBufferSRV(base + 0, bufOf(group.NormalVB),      sizeof(Canvas::Math::FloatVector4));
            WriteStructuredBufferSRV(base + 1, bufOf(group.UV0VB),         sizeof(Canvas::Math::FloatVector2));
            WriteStructuredBufferSRV(base + 2, bufOf(group.TangentVB),     sizeof(Canvas::Math::FloatVector4));
            WriteStructuredBufferSRV(base + 3, bufOf(group.BoneIndicesVB), sizeof(Canvas::Math::UIntVector4));
            WriteStructuredBufferSRV(base + 4, bufOf(group.BoneWeightsVB), sizeof(Canvas::Math::FloatVector4));
        }

        Gem::TGemPtr<CMeshData12> pMeshData;
        Gem::ThrowGemError(TGfxObject<Canvas::XGfxMeshData>::CreateAndRegister(&pMeshData, GetEngine(), this, baseName));
        pMeshData->SetGroups(std::move(groups));
        pMeshData->SetTopology(desc.Topology);
        pMeshData->SetTotalVertexCount(totalVertexCount);
        // Explicit bounds from the desc override anything we walked from
        // positions -- callers whose drawn geometry extends beyond the CP
        // positions (e.g. tessellated patch grids) supply this directly.
        pMeshData->SetLocalBounds(desc.LocalBounds.IsEmpty() ? meshBounds : desc.LocalBounds);

        *ppMesh = pMeshData.Detach();
        return Gem::Result::Success;
    }
    catch (const Gem::GemError &e)
    {
        return e.Result();
    }
    catch (...)
    {
        return ResultFromCurrentException();
    }
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CDevice12::FlushUploads()
{
    try
    {
        m_CopyQueue.FlushIfPending();
    }
    catch (...)
    {
        return ResultFromCurrentException();
    }
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CDevice12::AllocateStructuredBuffer(uint32_t elementCount, uint32_t elementStride, const void* pInitialData, Canvas::XGfxRenderQueue* pRQ, Canvas::GfxResourceAllocation& inOut)
{
    if (elementCount == 0 || elementStride == 0 || !pRQ)
        return Gem::Result::InvalidArg;

    try
    {
        uint64_t dataSize = static_cast<uint64_t>(elementCount) * elementStride;
        auto* pRQ12 = static_cast<CRenderQueue12*>(pRQ);

        // Caller is swapping in a fresh buffer; retire the old one to the pool.
        if (inOut.pBuffer)
            m_ResourceManager.RetireBuffer(std::move(inOut), pRQ12->MakeFenceToken());

        // Try to reuse a pooled buffer.
        if (!m_ResourceManager.AcquireBuffer(dataSize, inOut))
        {
            // Pool miss - allocate a new buffer.  Use power-of-2 capacity for
            // poolable sizes so the buffer fits a bucket exactly when retired.
            uint64_t capacity = dataSize;
            if (CResourceManager::IsPoolableSize(dataSize))
                capacity = CResourceManager::RoundUpPow2(dataSize);

            D3D12_RESOURCE_DESC bufferDesc = {};
            bufferDesc.Dimension        = D3D12_RESOURCE_DIMENSION_BUFFER;
            bufferDesc.Width            = capacity;
            bufferDesc.Height           = 1;
            bufferDesc.DepthOrArraySize = 1;
            bufferDesc.MipLevels        = 1;
            bufferDesc.SampleDesc.Count = 1;
            bufferDesc.Layout           = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

            ResourceAllocation alloc;
            Gem::ThrowGemError(m_ResourceManager.Alloc(bufferDesc, D3D12_BARRIER_LAYOUT_UNDEFINED, alloc));

            Gem::TGemPtr<CBuffer12> pBuffer;
            Gem::ThrowGemError(TGfxObject<Canvas::XGfxBuffer>::CreateAndRegister<CBuffer12>(
                &pBuffer, GetEngine(), alloc.pResource, "StructuredBuffer"));
            pBuffer->SetAllocationTracking(this, alloc.AllocationKey, alloc.SizeInUnits, alloc.AllocatorTier);

            inOut.pBuffer       = pBuffer;
        }

        inOut.Offset = 0;
        inOut.Size   = dataSize;

        // Upload initial data if provided
        if (pInitialData)
        {
            auto* pDstBuffer = static_cast<CBuffer12*>(inOut.pBuffer.Get());
            HostWriteAllocation staging;
            Gem::ThrowGemError(m_CopyQueue.GetUploadRing().AllocateFromRing(dataSize, staging));
            memcpy(staging.pMapped, pInitialData, static_cast<size_t>(dataSize));

            Gem::TGemPtr<Gem::XGeneric> pDstKeepAlive;
            pDstBuffer->QueryInterface(&pDstKeepAlive);
            m_CopyQueue.EnqueueBufferCopy(
                staging.pResource, staging.ResourceOffset,
                pDstBuffer->GetD3DResource(), 0,
                dataSize,
                std::move(pDstKeepAlive));
        }

        return Gem::Result::Success;
    }
    catch (Gem::GemError& e) { return e.Result(); }
    catch (_com_error& e) { return ResultFromHRESULT(e.Error()); }
    catch (...)
    {
        return ResultFromCurrentException();
    }
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CDevice12::UploadTextureRegion(
    Canvas::XGfxTexture *pDstTexture,
    uint32_t subresourceIndex,
    uint32_t dstX, uint32_t dstY,
    uint32_t width, uint32_t height,
    const void *pData,
    uint32_t srcRowPitch)
{
    if (!pDstTexture || !pData || width == 0 || height == 0)
        return Gem::Result::BadPointer;

    try
    {
        auto* pDst = static_cast<CTexture12*>(pDstTexture);
        if (pDst->IsSealed())
        {
            Canvas::LogError(GetLogger(), "XGfxDevice::UploadTextureRegion: '%s' is sealed",
                pDst->GetName() ? pDst->GetName() : "");
            return Gem::Result::InvalidArg;
        }

        // The copy queue copies into a texture in COMMON, the layout a texture has until a frame
        // uses it
        if (!pDst->m_CurrentLayout.m_AllSame ||
            pDst->m_CurrentLayout.m_UniformLayout != D3D12_BARRIER_LAYOUT_COMMON)
        {
            Canvas::LogError(GetLogger(), "XGfxDevice::UploadTextureRegion: a frame has used '%s'",
                pDst->GetName() ? pDst->GetName() : "");
            return Gem::Result::InvalidArg;
        }
        ID3D12Resource* pDstResource = pDst->GetD3DResource();

        constexpr uint32_t kPitchAlign = D3D12_TEXTURE_DATA_PITCH_ALIGNMENT;
        const uint32_t alignedRowPitch = (srcRowPitch + kPitchAlign - 1) & ~(kPitchAlign - 1);
        const uint64_t imageSize       = static_cast<uint64_t>(alignedRowPitch) * height;

        HostWriteAllocation hw;
        Gem::ThrowGemError(m_CopyQueue.GetUploadRing().AllocateFromRing(imageSize, hw));

        uint8_t* pStagingBase = static_cast<uint8_t*>(hw.pMapped);

        if (srcRowPitch == alignedRowPitch)
        {
            memcpy(pStagingBase, pData, static_cast<size_t>(srcRowPitch) * height);
        }
        else
        {
            for (uint32_t row = 0; row < height; ++row)
            {
                const uint8_t* pSrcRow = static_cast<const uint8_t*>(pData) + row * srcRowPitch;
                uint8_t*       pDstRow = pStagingBase + row * alignedRowPitch;
                memcpy(pDstRow, pSrcRow, srcRowPitch);
            }
        }

        D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = {};
        footprint.Offset             = hw.ResourceOffset;
        footprint.Footprint.Format   = pDst->m_Desc.Format;
        footprint.Footprint.Width    = width;
        footprint.Footprint.Height   = height;
        footprint.Footprint.Depth    = 1;
        footprint.Footprint.RowPitch = alignedRowPitch;

        Gem::TGemPtr<Gem::XGeneric> pDstKeepAlive;
        pDst->QueryInterface(&pDstKeepAlive);
        m_CopyQueue.EnqueueTextureCopy(
            hw.pResource, footprint,
            pDstResource, subresourceIndex,
            dstX, dstY,
            width, height,
            std::move(pDstKeepAlive));

        return Gem::Result::Success;
    }
    catch (Gem::GemError& e) { return e.Result(); }
    catch (_com_error& e)    { return ResultFromHRESULT(e.Error()); }
    catch (...)
    {
        return ResultFromCurrentException();
    }
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(void) CDevice12::SetDebugMessageSeverity(Canvas::GfxDebugSeverity maxSeverity)
{
    // No-op when the debug layer / info queue is unavailable (e.g. the debug
    // layer was not enabled, or RegisterMessageCallback failed during init).
    if (!m_pInfoQueue1)
        return;

    // D3D severities run most-severe (CORRUPTION=0) to least-severe (MESSAGE=4).
    // Translate the requested threshold into the least-severe D3D value we still
    // allow; everything with a larger value is denied.  Off allows nothing.
    int allowDownTo;
    switch (maxSeverity)
    {
    case Canvas::GfxDebugSeverity::Off:        allowDownTo = -1;                                break;
    case Canvas::GfxDebugSeverity::Corruption: allowDownTo = D3D12_MESSAGE_SEVERITY_CORRUPTION; break;
    case Canvas::GfxDebugSeverity::Error:      allowDownTo = D3D12_MESSAGE_SEVERITY_ERROR;      break;
    case Canvas::GfxDebugSeverity::Warning:    allowDownTo = D3D12_MESSAGE_SEVERITY_WARNING;    break;
    case Canvas::GfxDebugSeverity::Info:       allowDownTo = D3D12_MESSAGE_SEVERITY_INFO;       break;
    case Canvas::GfxDebugSeverity::Verbose:    allowDownTo = D3D12_MESSAGE_SEVERITY_MESSAGE;    break;
    default:                                   allowDownTo = D3D12_MESSAGE_SEVERITY_WARNING;    break;
    }

    D3D12_MESSAGE_SEVERITY denied[D3D12_MESSAGE_SEVERITY_MESSAGE + 1];
    UINT denyCount = 0;
    for (int s = D3D12_MESSAGE_SEVERITY_CORRUPTION; s <= D3D12_MESSAGE_SEVERITY_MESSAGE; ++s)
    {
        if (s > allowDownTo)
            denied[denyCount++] = static_cast<D3D12_MESSAGE_SEVERITY>(s);
    }

    // Replace any existing storage filter with the new deny list.  An empty deny
    // list (Verbose) leaves the filter cleared so everything passes.
    m_pInfoQueue1->ClearStorageFilter();
    if (denyCount > 0)
    {
        D3D12_INFO_QUEUE_FILTER filter = {};
        filter.DenyList.NumSeverities = denyCount;
        filter.DenyList.pSeverityList = denied;
        m_pInfoQueue1->AddStorageFilterEntries(&filter);
    }
}

