//================================================================================================
// Texture12
//================================================================================================

#include "pch.h"

#include "Texture12.h"
#include "Device12.h"

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CTexture12::Seal()
{
    if (m_pOwnerSwapChain)
    {
        Canvas::LogError(m_pDevice->GetLogger(), "XGfxTexture::Seal: '%s' is a swap chain's back buffer",
            GetName() ? GetName() : "");
        return Gem::Result::InvalidArg;
    }

    m_Sealed.store(true, std::memory_order_release);
    return Gem::Result::Success;
}
