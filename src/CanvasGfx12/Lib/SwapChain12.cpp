//================================================================================================
// SwapChain12
//================================================================================================

#include "pch.h"

CSwapChain12::CSwapChain12(Canvas::XEngine* pEngine, HWND hWnd, bool Windowed, class CRenderQueue12 *pRenderQueue, Canvas::GfxFormat Format, UINT NumBuffers, const char * name) :
    TGfxObject(pEngine),
    m_pRenderQueue(pRenderQueue)
{
    if (name != nullptr)
        SetName(name);
        
    // Create the DXGI factory
    CComPtr<IDXGIFactory7> pFactory;
    ThrowFailedHResult(CreateDXGIFactory2(0, IID_PPV_ARGS(&pFactory)));

    // Detect tearing support
    BOOL tearingSupported = FALSE;
    if (CComPtr<IDXGIFactory5> pFactory5; SUCCEEDED(pFactory->QueryInterface(&pFactory5)))
    {
        (void)pFactory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearingSupported, sizeof(tearingSupported));
    }

    CDevice12 *pDevice = pRenderQueue->GetDevice();
    ID3D12Device *pD3DDevice = pDevice->GetD3DDevice();

    // Create the swap chain
    CComPtr<IDXGISwapChain1> pSwapChain1;
    DXGI_SWAP_CHAIN_DESC1 swapChainDesc = {};
    swapChainDesc.BufferCount = NumBuffers;
    swapChainDesc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    if (tearingSupported)
        swapChainDesc.Flags |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
    swapChainDesc.AlphaMode = DXGI_ALPHA_MODE_UNSPECIFIED;
    swapChainDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    swapChainDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    swapChainDesc.SampleDesc.Count = 1;
    swapChainDesc.SampleDesc.Quality = 0;
    swapChainDesc.Scaling = DXGI_SCALING_NONE;
    swapChainDesc.Width = 0;
    swapChainDesc.Height = 0;
    swapChainDesc.Format = CanvasFormatToDXGIFormat(Format);
    DXGI_SWAP_CHAIN_FULLSCREEN_DESC swapChainDescFS = {};
    swapChainDescFS.RefreshRate.Denominator = 1;
    swapChainDescFS.Windowed = Windowed;
    ThrowFailedHResult(pFactory->CreateSwapChainForHwnd(pRenderQueue->GetD3DCommandQueue(), hWnd, &swapChainDesc, &swapChainDescFS, nullptr, &pSwapChain1));

    // Disable DXGI's built-in Alt+Enter handler: without this it calls SetFullscreenState(TRUE),
    // entering exclusive fullscreen, where DXGI_PRESENT_ALLOW_TEARING and the frame-latency
    // waitable object are both illegal -- causing Present errors and an infinite wait lockup.
    ThrowFailedHResult(pFactory->MakeWindowAssociation(hWnd, DXGI_MWA_NO_ALT_ENTER));

    CComPtr<IDXGISwapChain4> pSwapChain4;
    ThrowFailedHResult(pSwapChain1->QueryInterface(&pSwapChain4));

    // Get current back buffer and create texture for it
    CComPtr<ID3D12Resource> pBackBuffer;
    UINT bbindex = pSwapChain4->GetCurrentBackBufferIndex();
    ThrowFailedHResult(pSwapChain4->GetBuffer(bbindex, IID_PPV_ARGS(&pBackBuffer)));

    // Create and register the texture with the engine
    Gem::TGemPtr<CTexture12> pTexture;
    Gem::ThrowGemError(TGfxObject<Canvas::XGfxTexture>::CreateAndRegister<CTexture12>(&pTexture, m_pEngine, m_pRenderQueue->GetDevice(), pBackBuffer, D3D12_BARRIER_LAYOUT_COMMON,
        Canvas::GfxTextureDesc::TextureDesc2D(Format, static_cast<uint32_t>(pBackBuffer->GetDesc().Width),
            pBackBuffer->GetDesc().Height, Canvas::GfxTextureFlags::RenderTarget),
        "SwapChainBackBuffer"));
    
    // Set the back pointer so the texture knows it belongs to this swap chain
    pTexture->m_pOwnerSwapChain = this;

    CComPtr<ID3D12Fence> pFence;
    ThrowFailedHResult(pD3DDevice->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&pFence)));

    // Configure frame latency waitable object for pacing
    pSwapChain4->SetMaximumFrameLatency(3);
    m_hFrameLatencyWaitableObject = pSwapChain4->GetFrameLatencyWaitableObject();

    m_pFence.Attach(pFence.Detach());
    m_pDXGIFactory.Attach(pFactory.Detach());
    m_pSwapChain.Attach(pSwapChain4.Detach());
    m_pTexture.Attach(pTexture.Detach());
    m_hWnd = hWnd;
    m_TearingSupported = !!tearingSupported;

    if (name)
        SetD3D12DebugName(m_pFence, name, "Fence");
}

Gem::Result CSwapChain12::Present()
{
    Canvas::CFunctionSentinel sentinel("XGfxSwapChain::Present", m_pRenderQueue->GetDevice()->GetLogger(), Canvas::LogLevel::Debug);
    try
    {
        std::unique_lock<std::mutex> Lock(m_mutex);

        // Queue the Present. Tearing is allowed only while the window covers its monitor
        // (borderless fullscreen). A windowed swap chain that DWM promotes to independent
        // flip would otherwise flip mid-scanout and show bands of other frames.
        UINT presentFlags = 0;
        if (m_TearingSupported && WindowCoversMonitor())
            presentFlags |= DXGI_PRESENT_ALLOW_TEARING;
        ThrowFailedHResult(m_pSwapChain->Present(0, presentFlags));

        // Get the new back buffer
        CComPtr<ID3D12Resource> pBackBuffer;
        UINT bbindex = m_pSwapChain->GetCurrentBackBufferIndex();
        ThrowFailedHResult(m_pSwapChain->GetBuffer(bbindex, IID_PPV_ARGS(&pBackBuffer)));
        m_pTexture->Rename(pBackBuffer);

        // Reset committed layout: new back buffer starts in COMMON layout by spec
        m_pTexture->m_CurrentLayout = SubresourceLayout(D3D12_BARRIER_LAYOUT_COMMON, m_pTexture->m_NumSubresources);

        // Increment the swapchain fence value and queue a signal
        m_FenceValue++;
        ID3D12CommandQueue *pCommandQueue = m_pRenderQueue->GetD3DCommandQueue();
        pCommandQueue->Signal(m_pFence, m_FenceValue);
    }
    catch (_com_error &e)
    {
        sentinel.SetResultCode(ResultFromHRESULT(e.Error()));
        return ResultFromHRESULT(e.Error());
    }

    return Gem::Result::Success;
}

bool CSwapChain12::WindowCoversMonitor() const
{
    RECT client{};
    if (!GetClientRect(m_hWnd, &client))
        return false;
    POINT topLeft{ client.left, client.top };
    POINT bottomRight{ client.right, client.bottom };
    if (!ClientToScreen(m_hWnd, &topLeft) || !ClientToScreen(m_hWnd, &bottomRight))
        return false;

    MONITORINFO monitorInfo{ sizeof(monitorInfo) };
    if (!GetMonitorInfoW(MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST), &monitorInfo))
        return false;

    const RECT &monitor = monitorInfo.rcMonitor;
    return topLeft.x <= monitor.left && topLeft.y <= monitor.top &&
        bottomRight.x >= monitor.right && bottomRight.y >= monitor.bottom;
}

GEMMETHODIMP CSwapChain12::GetBackBuffer(Canvas::XGfxTexture **ppTexture)
{
    return m_pTexture->QueryInterface(ppTexture);
}

GEMMETHODIMP CSwapChain12::WaitForLastPresent()
{
    std::unique_lock<std::mutex> Lock(m_mutex);
    HANDLE hEvent = CreateEvent(nullptr, 0, 0, nullptr);
    m_pFence->SetEventOnCompletion(m_FenceValue, hEvent);
    WaitForSingleObject(hEvent, INFINITE);
    CloseHandle(hEvent);
    return Gem::Result::Success;
}

GEMMETHODIMP CSwapChain12::ResizeBuffers(uint32_t width, uint32_t height)
{
    Canvas::CFunctionSentinel sentinel("XGfxSwapChain::ResizeBuffers", m_pRenderQueue->GetDevice()->GetLogger());
    try
    {
        if (width == 0 || height == 0)
            return Gem::Result::Success;

        std::unique_lock<std::mutex> Lock(m_mutex);

        DXGI_SWAP_CHAIN_DESC1 desc{};
        ThrowFailedHResult(m_pSwapChain->GetDesc1(&desc));
        if (desc.Width == width && desc.Height == height)
            return Gem::Result::Success;

        // The GPU must be finished with the current back buffers, and every CPU
        // reference to them must be released, before ResizeBuffers can succeed.
        m_pRenderQueue->WaitForIdle();
        m_pTexture->Rename(nullptr);

        ThrowFailedHResult(m_pSwapChain->ResizeBuffers(
            desc.BufferCount, width, height, desc.Format, desc.Flags));

        // Reacquire the (new) current back buffer into the existing texture.
        CComPtr<ID3D12Resource> pBackBuffer;
        UINT bbindex = m_pSwapChain->GetCurrentBackBufferIndex();
        ThrowFailedHResult(m_pSwapChain->GetBuffer(bbindex, IID_PPV_ARGS(&pBackBuffer)));
        m_pTexture->Rename(pBackBuffer);
        m_pTexture->m_CurrentLayout =
            SubresourceLayout(D3D12_BARRIER_LAYOUT_COMMON, m_pTexture->m_NumSubresources);
    }
    catch (_com_error &e)
    {
        sentinel.SetResultCode(ResultFromHRESULT(e.Error()));
        return ResultFromHRESULT(e.Error());
    }
    catch (...)
    {
        const Gem::Result result = ResultFromCurrentException();
        sentinel.SetResultCode(result);
        return result;
    }

    return Gem::Result::Success;
}