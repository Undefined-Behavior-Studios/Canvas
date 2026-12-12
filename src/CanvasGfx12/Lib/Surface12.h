//================================================================================================
// Surface12
//================================================================================================

#pragma once

#include <atomic>

#include "D3D12ResourceUtils.h"
#include "CanvasGfx12.h"
#include "FenceToken.h"

//------------------------------------------------------------------------------------------------
class CSurface12 :
    public TGfxObject<Canvas::XGfxSurface>,
    public CTextureResource
{
public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(Canvas::XGfxSurface)
        GEM_INTERFACE_ENTRY(Canvas::XObject)
    END_GEM_INTERFACE_MAP()

    CSurface12(Canvas::XEngine* pEngine, class CDevice12 *pDevice, ID3D12Resource *pResource, D3D12_BARRIER_LAYOUT InitLayout, const Canvas::GfxSurfaceDesc &desc, const char * name = nullptr) :
        TGfxObject(pEngine),
        CTextureResource(pResource, InitLayout),
        m_pDevice(pDevice),
        m_pOwnerSwapChain(nullptr),
        m_GfxDesc(desc)
    {
        if (name != nullptr)
        {
            SetName(name);
            SetD3D12DebugName(pResource, name);
        }
    }

    void Initialize() {}
    void Uninitialize() {}

    // Read under m_GfxDescMutex, not from m_Desc: another thread may read the description while
    // the swap chain's Present or ResizeBuffers renames the surface
    GEMMETHOD_(Canvas::GfxSurfaceDesc, GetDesc)() final
    {
        std::lock_guard<std::mutex> lock(m_GfxDescMutex);
        return m_GfxDesc;
    }

    // Makes the surface pResource, such as a swap chain's next back buffer, taking its
    // description.  A null pResource keeps the description.
    void Rename(ID3D12Resource *pResource)
    {
        m_pD3DResource = pResource;
        if (pResource)
        {
            m_Desc = pResource->GetDesc();
            std::lock_guard<std::mutex> lock(m_GfxDescMutex);
            m_GfxDesc.Width = static_cast<uint32_t>(m_Desc.Width);
            m_GfxDesc.Height = m_Desc.Height;
        }
        // Propagate the Canvas element name to the new D3D12 resource
        const char * name = GetName();
        if (name)
            SetD3D12DebugName(pResource, name);
    }

    // The bytes in one row of blocks width texels wide, as a copy lays them out, in rowSize.
    // Fails when the format has no row-major layout or the size overflows.
    HRESULT GetCopyRowSize(uint32_t width, UINT &rowSize) const
    {
        return D3D12_PROPERTY_LAYOUT_FORMAT_TABLE::CalculateMinimumRowMajorRowPitch(m_Desc.Format, width, rowSize);
    }

    // The rows of blocks in height texel rows, as a copy lays them out
    uint32_t GetCopyRowCount(uint32_t height) const
    {
        const UINT blockHeight = D3D12_PROPERTY_LAYOUT_FORMAT_TABLE::GetHeightAlignment(m_Desc.Format);
        return static_cast<uint32_t>((uint64_t(height) + blockHeight - 1) / blockHeight);
    }

    // Weak pointer to owner swap chain (if this surface is a swap chain back buffer)
    class CDevice12* m_pDevice;  // Weak pointer to the device that created this surface
    class CSwapChain12* m_pOwnerSwapChain;

    // Fence token set when an upload + SHADER_RESOURCE fixup barrier has been
    // queued via UploadTextureRegion. The render queue must not bind this
    // surface through a DATA_STATIC SRV range until this token has retired
    // on the GPU: D3D12 considers the layout transition that put the surface
    // in SHADER_RESOURCE to be a "state change", and DATA_STATIC promises no
    // such change happens during any in-flight CL that has the descriptor
    // bound. Waiting for retirement guarantees the change is in the past.
    // Default-constructed token is invalid -> treated as "no pending upload".
    FenceToken m_UploadFixupToken;

private:
    // The description GetDesc returns, which Rename resizes
    std::mutex m_GfxDescMutex;
    Canvas::GfxSurfaceDesc m_GfxDesc;
};
