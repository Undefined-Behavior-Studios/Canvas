//================================================================================================
// AssetLibrary
//
// CAssetLibrary : the engine's asset library, which creates assets from descriptions.  It keeps
//                 no state of its own, so any thread may call it.
//================================================================================================

#pragma once

#include "pch.h"
#include "Engine.h"
#include "Object.h"

namespace Canvas
{

//------------------------------------------------------------------------------------------------
class CAssetLibrary :
    public TObject<XAssetLibrary>
{
public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XObject)
        GEM_INTERFACE_ENTRY(XAssetLibrary)
    END_GEM_INTERFACE_MAP()

    explicit CAssetLibrary(XEngine *pEngine) :
        TObject(pEngine)
    {}

    void Initialize() {}
    void Uninitialize() {}

public: // XAssetLibrary methods
    GEMMETHOD(CreateWorldObjectTemplate)(const WorldObjectTemplateDesc &desc, _In_opt_z_ const char *name,
        _Out_ XWorldObjectTemplate **ppTemplate) final;
};

}
