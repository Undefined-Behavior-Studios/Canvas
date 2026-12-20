//================================================================================================
// AssetLibrary
//================================================================================================

#include "pch.h"

#include "AssetLibrary.h"
#include "WorldObjectTemplate.h"

namespace Canvas
{

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CAssetLibrary::CreateWorldObjectTemplate(const WorldObjectTemplateDesc &desc, const char *name,
    XWorldObjectTemplate **ppTemplate)
{
    CFunctionSentinel sentinel("XAssetLibrary::CreateWorldObjectTemplate", m_pEngine->GetLogger());

    if (!ppTemplate)
        return Gem::Result::BadPointer;

    return CWorldObjectTemplate::Create(m_pEngine, desc, name, ppTemplate);
}

}
