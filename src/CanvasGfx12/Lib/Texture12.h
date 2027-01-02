//================================================================================================
// Texture12
//================================================================================================

#pragma once

#include <atomic>

#include "D3D12ResourceUtils.h"
#include "CanvasGfx12.h"

//------------------------------------------------------------------------------------------------
class CTexture12 :
    public TGfxObject<Canvas::XGfxTexture>,
    public CTextureResource
{
public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(Canvas::XGfxTexture)
        GEM_INTERFACE_ENTRY(Canvas::XObject)
    END_GEM_INTERFACE_MAP()

    CTexture12(Canvas::XEngine* pEngine, class CDevice12 *pDevice, ID3D12Resource *pResource, D3D12_BARRIER_LAYOUT InitLayout, const Canvas::GfxTextureDesc &desc, const char * name = nullptr) :
        TGfxObject(pEngine),
        CTextureResource(pResource, InitLayout),
        m_pDevice(pDevice),
        m_pOwnerSwapChain(nullptr),
        m_GfxDesc(desc)
    {
        SetName(name);
    }

    // The texture's name, which is also its resource's debug name
    GEMMETHOD_(void, SetName)(const char *szName) final
    {
        TGfxObject::SetName(szName);
        SetD3D12DebugName(GetD3DResource(), szName);
    }

    void Initialize() {}
    void Uninitialize() {}

    // Read under m_GfxDescMutex, not from m_Desc: another thread may read the description while
    // the swap chain's Present or ResizeBuffers renames the texture
    GEMMETHOD_(Canvas::GfxTextureDesc, GetDesc)() final
    {
        std::lock_guard<std::mutex> lock(m_GfxDescMutex);
        return m_GfxDesc;
    }

    GEMMETHOD(Seal)() final;

    GEMMETHOD_(bool, IsSealed)() final
    {
        return m_Sealed.load(std::memory_order_acquire);
    }

    // Makes the texture pResource, such as a swap chain's next back buffer, taking its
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

    // Weak pointer to owner swap chain (if this texture is a swap chain back buffer)
    class CDevice12* m_pDevice;  // Weak pointer to the device that created this texture
    class CSwapChain12* m_pOwnerSwapChain;

private:
    // The description GetDesc returns, which Rename resizes
    std::mutex m_GfxDescMutex;
    Canvas::GfxTextureDesc m_GfxDesc;

    // Whether Seal has sealed the texture.  Another thread may read it while the update thread
    // seals the texture.
    std::atomic<bool> m_Sealed = false;
};
