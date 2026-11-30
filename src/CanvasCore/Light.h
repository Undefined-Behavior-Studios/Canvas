//================================================================================================
// Light
//================================================================================================

#pragma once

#include "SceneGraph.h"

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4324)
#endif

namespace Canvas
{

//------------------------------------------------------------------------------------------------
class CLight :
    public TSceneElement<XLight>
{
    // Immutable attributes (set at construction)
    const LightType m_Type;
    
    // Mutable attributes
    Math::FloatVector4 m_Color;
    float m_Intensity;
    LightFlags m_Flags;
    
    // Attenuation parameters (for Point and Spot lights)
    float m_AttenuationConstant;
    float m_AttenuationLinear;
    float m_AttenuationQuadratic;
    float m_Range;
    
    // Spot light parameters (only valid for Spot lights)
    float m_SpotInnerAngle;  // In radians
    float m_SpotOuterAngle;  // In radians

    // Shadow parameters (consumed by the backend when LightFlags::CastsShadows is set).
    // Frustum extent for directional lights is intentionally absent --
    // that's a view / scene property, not a light property; the backend
    // uses a fixed default until proper camera-driven shadow regions land.
    uint32_t  m_ShadowResolution        = 0;       // 0 = backend default (2048)
    float m_ShadowConstantBias      = 1e-4f;
    float m_ShadowSlopeScaleBias    = 2.0f;
    float m_ShadowNormalOffset      = 0.5f;    // In shadow-map texels

public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XNamedElement)
        GEM_INTERFACE_ENTRY(XCanvasElement)
        GEM_INTERFACE_ENTRY(XLight)
    END_GEM_INTERFACE_MAP()

    CLight(XCanvas *pCanvas, LightType type = LightType::Point) :
        TSceneElement(pCanvas),
        m_Type(type),
        m_Color(1.0f, 1.0f, 1.0f, 1.0f),
        m_Intensity(1.0f),
        m_Flags(LightFlags::Enabled),
        m_AttenuationConstant(1.0f),
        m_AttenuationLinear(0.0f),
        m_AttenuationQuadratic(0.0f),
        m_Range(100.0f),
        m_SpotInnerAngle(0.785398f), // 45 degrees
        m_SpotOuterAngle(1.047198f)  // 60 degrees
    {}

    void Initialize() {}
    void Uninitialize() {}
    
    // XSceneElement methods
    GEMMETHOD(Update)(float) final { return Gem::Result::Success; }

    GEMMETHOD(NotifyNodeContextChanged)(_In_ XSceneNode *pNode) final 
    { 
        // Call base class to actually set m_pNode
        return TSceneElement<XLight>::NotifyNodeContextChanged(pNode);
    }

    // XLight methods - Immutable attributes
    GEMMETHOD_(LightType, GetType)() const final { return m_Type; }

    // XLight methods - Mutable attributes
    GEMMETHOD_(void, SetColor)(const Math::FloatVector4& color) final { m_Color = color; }
    GEMMETHOD_(Math::FloatVector4, GetColor)() const final { return m_Color; }

    GEMMETHOD_(void, SetIntensity)(float intensity) final { m_Intensity = intensity; }
    GEMMETHOD_(float, GetIntensity)() const final { return m_Intensity; }

    GEMMETHOD_(void, SetFlags)(LightFlags flags) final { m_Flags = flags; }
    GEMMETHOD_(LightFlags, GetFlags)() const final { return m_Flags; }

    // Attenuation
    GEMMETHOD_(void, SetRange)(float range) final
    {
        m_Range = range;
        NotifyBoundsChanged();
    }
    GEMMETHOD_(float, GetRange)() const final { return m_Range; }

    GEMMETHOD_(void, SetAttenuation)(float constant, float linear, float quadratic) final
    {
        m_AttenuationConstant = constant;
        m_AttenuationLinear = linear;
        m_AttenuationQuadratic = quadratic;
    }

    GEMMETHOD_(void, GetAttenuation)(float* pConstant, float* pLinear, float* pQuadratic) const final
    {
        if (pConstant) *pConstant = m_AttenuationConstant;
        if (pLinear) *pLinear = m_AttenuationLinear;
        if (pQuadratic) *pQuadratic = m_AttenuationQuadratic;
    }

    // Spot light parameters
    GEMMETHOD_(void, SetSpotAngles)(float innerAngle, float outerAngle) final
    {
        m_SpotInnerAngle = innerAngle;
        m_SpotOuterAngle = outerAngle;
        NotifyBoundsChanged();
    }

    GEMMETHOD_(void, GetSpotAngles)(float* pInnerAngle, float* pOuterAngle) const final
    {
        if (pInnerAngle) *pInnerAngle = m_SpotInnerAngle;
        if (pOuterAngle) *pOuterAngle = m_SpotOuterAngle;
    }

    // Shadow parameters
    GEMMETHOD_(void, SetShadowResolution)(uint32_t pixels) final { m_ShadowResolution = pixels; }
    GEMMETHOD_(uint32_t, GetShadowResolution)() const final { return m_ShadowResolution; }

    GEMMETHOD_(void, SetShadowDepthBias)(float constantBias, float slopeScaleBias, float normalOffset) final
    {
        m_ShadowConstantBias   = constantBias;
        m_ShadowSlopeScaleBias = slopeScaleBias;
        m_ShadowNormalOffset   = normalOffset;
    }

    GEMMETHOD_(void, GetShadowDepthBias)(float* pConstantBias, float* pSlopeScaleBias, float* pNormalOffset) const final
    {
        if (pConstantBias)   *pConstantBias   = m_ShadowConstantBias;
        if (pSlopeScaleBias) *pSlopeScaleBias = m_ShadowSlopeScaleBias;
        if (pNormalOffset)   *pNormalOffset   = m_ShadowNormalOffset;
    }

};

}

#ifdef _MSC_VER
#pragma warning(pop)
#endif
