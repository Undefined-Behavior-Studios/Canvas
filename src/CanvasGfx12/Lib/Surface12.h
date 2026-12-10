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

    CSurface12(Canvas::XEngine* pEngine, ID3D12Resource *pResource, D3D12_BARRIER_LAYOUT InitLayout, const char * name = nullptr) :
        TGfxObject(pEngine),
        CTextureResource(pResource, InitLayout),
        m_pOwnerSwapChain(nullptr)
    {
        StoreSize();
        if (name != nullptr)
        {
            SetName(name);
            SetD3D12DebugName(pResource, name);
        }
    }

    void Initialize() {}
    void Uninitialize() {}

    // Read from m_Size, not m_Desc: a thread that updates a UI graph may read the size while
    // the swap chain's Present or ResizeBuffers renames the surface.  One load gives both
    // values, so the width and height are always of the same size.
    GEMMETHOD_(Canvas::Math::UIntVector2, GetSize)() final
    {
        const uint64_t size = m_Size.load(std::memory_order_relaxed);
        return Canvas::Math::UIntVector2(static_cast<uint32_t>(size), static_cast<uint32_t>(size >> 32));
    }

    // Makes the surface pResource, such as a swap chain's next back buffer, taking its
    // description.  A null pResource keeps the description.
    void Rename(ID3D12Resource *pResource)
    {
        m_pD3DResource = pResource;
        if (pResource)
        {
            m_Desc = pResource->GetDesc();
            StoreSize();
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
    // The width of m_Desc in the low 32 bits and its height in the high 32 bits, stored as one
    // value so a reader never sees the width of one size with the height of another.
    std::atomic<uint64_t> m_Size{0};

    void StoreSize()
    {
        m_Size.store(uint64_t(static_cast<uint32_t>(m_Desc.Width)) | (uint64_t(m_Desc.Height) << 32),
                     std::memory_order_relaxed);
    }
};
