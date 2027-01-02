//================================================================================================
// Buffer12
//================================================================================================

#pragma once

#include "D3D12ResourceUtils.h"
#include "CanvasGfx12.h"

class CDevice12;

//------------------------------------------------------------------------------------------------
class CBuffer12 :
    public TGfxObject<Canvas::XGfxBuffer>,
    public CResource
{
    // Raw, non-owning: the CResourceManager that owns this buffer's allocation is a
    // member of CDevice12, so the device outlives every buffer it issued.
    CDevice12* m_pDevice = nullptr;
    uint64_t m_AllocationKey = 0;
    uint32_t m_SizeInUnits   = 0;
    uint32_t m_AllocatorTier = 0;

public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(Canvas::XGfxBuffer)
        GEM_INTERFACE_ENTRY(Canvas::XObject)
    END_GEM_INTERFACE_MAP()

    CBuffer12(Canvas::XEngine* pEngine, ID3D12Resource *pResource, const char * name = nullptr)
        : TGfxObject(pEngine),
          CResource(pResource)
    {
        SetName(name);
    }

    // The buffer's name, which is also its resource's debug name
    GEMMETHOD_(void, SetName)(const char *szName) final
    {
        TGfxObject::SetName(szName);
        SetD3D12DebugName(GetD3DResource(), szName);
    }

    ~CBuffer12();

    void SetAllocationTracking(CDevice12* pDevice,
                               uint64_t allocationKey, uint32_t sizeInUnits, uint32_t allocatorTier)
    {
        m_pDevice       = pDevice;
        m_AllocationKey = allocationKey;
        m_SizeInUnits   = sizeInUnits;
        m_AllocatorTier = allocatorTier;
    }

    void Initialize() {}
    void Uninitialize() {}
};
