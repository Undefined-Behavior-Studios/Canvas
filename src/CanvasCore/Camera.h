//================================================================================================
// Camera
//
// The view matrix is the inverse of the camera's world matrix: world * view = identity.
//================================================================================================

#pragma once

#include "SceneElement.h"

namespace Canvas
{

//------------------------------------------------------------------------------------------------
class CCamera :
    public TSceneElement<XCamera>
{
    float m_NearClip = 0.1f;
    float m_FarClip = 1000.f;
    float m_FovAngle = float(Math::Pi / 4);
    float m_AspectRatio = 16.f / 9.f;
    float m_ExposureStops = 0.f;

    // The projection matrix, cached until a clip, field-of-view, or aspect ratio setter changes it
    bool m_ProjectionMatrixDirty = true;
    Math::FloatMatrix4x4 m_ProjectionMatrix;

public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XObject)
        GEM_INTERFACE_ENTRY(XSceneElement)
        GEM_INTERFACE_ENTRY(XCamera)
    END_GEM_INTERFACE_MAP()

    // Ctor
    CCamera(XEngine *pEngine) :
        TSceneElement<XCamera>(pEngine)
    {
    }

    void Initialize() {}
    void Uninitialize() {}
    
    // XSceneElement methods
    GEMMETHOD(Update)(float /*dtime*/) final 
    { 
        // Frame update logic can go here if needed in the future
        return Gem::Result::Success; 
    }

    // XCamera methods
    GEMMETHOD_(void, SetNearClip)(float nearClip) final 
    { 
        m_NearClip = nearClip; 
        m_ProjectionMatrixDirty = true;
    }
    
    GEMMETHOD_(void, SetFarClip)(float farClip) final 
    { 
        m_FarClip = farClip; 
        m_ProjectionMatrixDirty = true;
    }
    
    GEMMETHOD_(void, SetFovAngle)(float fovAngle) final 
    { 
        m_FovAngle = fovAngle; 
        m_ProjectionMatrixDirty = true;
    }
    
    GEMMETHOD_(void, SetAspectRatio)(float aspectRatio) final 
    { 
        m_AspectRatio = aspectRatio; 
        m_ProjectionMatrixDirty = true;
    }

    GEMMETHOD_(void, SetExposureStops)(float stops) final
    {
        m_ExposureStops = stops;
    }

    GEMMETHOD_(float, GetNearClip)() final { return m_NearClip; }
    GEMMETHOD_(float, GetFarClip)() final { return m_FarClip; }
    GEMMETHOD_(float, GetFovAngle)() final { return m_FovAngle; }
    GEMMETHOD_(float, GetAspectRatio)() final { return m_AspectRatio; }
    GEMMETHOD_(float, GetExposureStops)() final { return m_ExposureStops; }

    GEMMETHOD_(Math::FloatMatrix4x4, GetViewMatrix)() final;
    GEMMETHOD_(Math::FloatMatrix4x4, GetProjectionMatrix)() final;
    GEMMETHOD_(Math::FloatMatrix4x4, GetViewProjectionMatrix)() final;
};

}