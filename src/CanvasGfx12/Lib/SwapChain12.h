//================================================================================================
// Context
//================================================================================================

#pragma once

#include "Texture12.h"
#include "CanvasGfx12.h"

//------------------------------------------------------------------------------------------------
class CSwapChain12 :
    public TGfxObject<Canvas::XGfxSwapChain>
{
    friend class CRenderQueue12;  // Allow render queue to access task tracking
    
    std::mutex m_mutex;
    CComPtr<IDXGIFactory7> m_pDXGIFactory;
    CComPtr<IDXGISwapChain4> m_pSwapChain;
    CComPtr<ID3D12Fence> m_pFence;
    UINT64 m_FenceValue = 0;
    class CRenderQueue12 *m_pRenderQueue = nullptr; // weak pointer
    // DXGI frame pacing
    HANDLE m_hFrameLatencyWaitableObject = nullptr;
    HWND m_hWnd = nullptr;
    bool m_TearingSupported = false;

    bool WindowCoversMonitor() const;

public:

    Gem::TGemPtr<CTexture12> m_pTexture;

    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(Canvas::XGfxSwapChain)
        GEM_INTERFACE_ENTRY(Canvas::XObject)
    END_GEM_INTERFACE_MAP()

    CSwapChain12(Canvas::XEngine* pEngine, HWND hWnd, bool Windowed, class CRenderQueue12 *pRenderQueue, Canvas::GfxFormat Format, UINT NumBuffers, const char * name = nullptr);

    void Initialize() {}
    void Uninitialize() {}

    GEMMETHOD(GetBackBuffer)(Canvas::XGfxTexture **ppTexture) final;
    GEMMETHOD(WaitForLastPresent)() final;
    GEMMETHOD(ResizeBuffers)(uint32_t width, uint32_t height) final;

    // Internal functions
    Gem::Result Present();
    void WaitForFrameLatency()
    {
        if (m_hFrameLatencyWaitableObject)
        {
            WaitForSingleObject(m_hFrameLatencyWaitableObject, INFINITE);
        }
    }
};
