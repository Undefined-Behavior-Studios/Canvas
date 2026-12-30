//================================================================================================
// AssetLibrary
//================================================================================================

#include "pch.h"

#include "AssetLibrary.h"
#include "Model.h"

namespace Canvas
{

//------------------------------------------------------------------------------------------------
GEMMETHODIMP CAssetLibrary::CreateModel(const ModelDesc &desc, const char *name,
    XModel **ppModel)
{
    CFunctionSentinel sentinel("XAssetLibrary::CreateModel", m_pEngine->GetLogger());

    if (!ppModel)
        return Gem::Result::BadPointer;

    return CModel::Create(m_pEngine, desc, name, ppModel);
}

}
