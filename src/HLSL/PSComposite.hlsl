// Composition pixel shader - reads G-buffers and performs deferred lighting.
// Pixels with no geometry are filled by the scene background: either the
// SolidColor or a sample from the bound skybox cubemap(s).  The composite
// owns every output pixel, so the render-target clear color is irrelevant.
// Outputs final lit color to the back buffer (SV_Target0).

// G-buffer textures (t0-t1, and the emissive G-buffer at t11), the scene
// depth (t2), optional skybox cubes (t3 = A, t4 = B), an optional stars
// cube (t5), and an optional moon sprite (t6).  Unbound slots hold null
// SRVs; the shader's HasCubemap / HasStars / HasMoon flags select active
// branches.  The sun has no
// texture -- it's a procedural disc in the composite, driven by
// SunDirAndCosRadius + SunColorAndIntensity.
Texture2D   GBufferNormals      : register(t0);
Texture2D   GBufferDiffuseColor : register(t1);
// Scene depth (R32_Float over the D32_Float reverse-Z depth buffer), in
// the G-buffers' top-left corner like them
Texture2D<float> SceneDepth     : register(t2);
TextureCube SkyCubeA            : register(t3);
TextureCube SkyCubeB            : register(t4);
TextureCube StarsCube           : register(t5);
Texture2D   MoonTexture         : register(t6);
// Shadow atlas (R32_Float over a D32_Float depth resource).  All
// shadow-casting lights this frame share this single 2D texture;
// each light's HlslLight.ShadowAtlasRectUV picks its tile.  Null
// SRV when no shadow casters exist this frame, in which case every
// light's ShadowFlags is also 0 and the PCF path is skipped.
Texture2D   ShadowAtlas         : register(t7);
// Linear emissive color (R11G11B10_Float), added to each lit pixel's color
Texture2D   GBufferEmissive     : register(t11);

// s0: point/clamp for exact G-buffer texel fetch.
// s1: linear/wrap for cubemap sky / stars sampling.
// s2: linear/clamp for the moon billboard quad.
// s3: hardware PCF comparison sampler (reverse-Z, GREATER_EQUAL).
SamplerState          PointSampler       : register(s0);
SamplerState          LinearWrapSampler  : register(s1);
SamplerState          LinearClampSampler : register(s2);
SamplerComparisonState ShadowCmpSampler  : register(s3);

#include "HlslTypes.h"

ConstantBuffer<HlslPerFrameConstants> PerFrame : register(b0);

// Per-frame light table, sized to PerFrame.LightCount: the global lights
// (ambient, directional, area), then the binned lights (point, spot),
// sorted by view depth.  Bound as a root SRV.
StructuredBuffer<HlslLight> Lights : register(t8);

// Light binning.  LightZBins[z] holds the first and last binned light
// that reach z-bin z (first > last when none do).  LightTileMasks holds
// each tile's PerFrame.LightTileWordCount words, with bit b % 32 of word
// b / 32 set when binned light b covers the tile.  Binned light b is
// Lights[PerFrame.GlobalLightCount + b].
StructuredBuffer<uint2> LightZBins     : register(t9);
StructuredBuffer<uint>  LightTileMasks : register(t10);

static const float PI = 3.14159265358979323846;
static const float INV_PI = 1.0 / PI;
static const float INV_FOUR_PI = 1.0 / (4.0 * PI);

struct FSInput
{
    float2 TexCoord : TEXCOORD0;
    float4 Position : SV_Position;
};

float ComputeAttenuation(float4 attenuationAndRange, float dist, float distSq)
{
    float denom = attenuationAndRange.x +
                  attenuationAndRange.y * dist +
                  attenuationAndRange.z * distSq;
    return (denom > 1e-6) ? rcp(denom) : 1.0;
}

//----------------------------------------------------------------------------
// Directional shadow lookup.  Returns a [0,1] visibility multiplier for
// receiver world-position P, normal N, against light `light`.  Inputs
// expect light.ShadowFlags bit 0 set (caller short-circuits otherwise)
// and light.ShadowAtlasRectUV.zw > 0 (the per-light atlas tile size in
// UV).  Implements the three layered self-shadowing fixes:
//   1. Caster-side rasterizer bias (baked into the shadow PSO).
//   2. Normal-offset push: shift P along N by ShadowNormalOffsetTexels
//      in world-space texel units before projecting; combats grazing-
//      angle acne that pure depth bias misses.
//   3. Receiver-side constant depth bias added to the projected z.
// Sampling is 2x2 hardware PCF via SamplerComparisonState (reverse-Z,
// GREATER_EQUAL); border-white addressing means receivers outside the
// tile fall back to "fully lit".
//----------------------------------------------------------------------------
float SampleDirectionalShadow(HlslLight light, float3 P, float3 N)
{
    if ((light.ShadowFlags & SHADOW_FLAG_HAS_SHADOW) == 0u)
        return 1.0;
    if (light.ShadowAtlasRectUV.z <= 0.0)
        return 1.0;
    if (PerFrame.ShadowAtlasSize == 0u)
        return 1.0;

    // Normal-offset push.  ShadowAtlasRectUV.z is the tile's UV width;
    // one tile texel in world-space meters is roughly
    //   tileWorldWidth / tilePixelWidth
    // and the tile world-width is implicit in light.ShadowViewProj.
    // For the offset to scale with map quality we measure it in
    // atlas texels and convert through ShadowPcfTexelStep (1 / atlas).
    float worldTexel = PerFrame.ShadowPcfTexelStep / light.ShadowAtlasRectUV.z;
    float3 Pbiased  = P + N * (light.ShadowNormalOffsetTexels * worldTexel);

    float4 clip = mul(float4(Pbiased, 1.0), light.ShadowViewProj);
    if (clip.w <= 0.0)
        return 1.0;
    float3 ndc = clip.xyz / clip.w;

    // NDC xy [-1, 1] -> shadow-clip UV [0, 1] (D3D texture-space Y flip).
    // Then remap to atlas UV via the light's tile rect.
    float2 tileUv = float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
    if (any(tileUv < 0.0) || any(tileUv > 1.0))
        return 1.0;
    float2 atlasUv =
        light.ShadowAtlasRectUV.xy + tileUv * light.ShadowAtlasRectUV.zw;

    // Receiver-side constant bias: reverse-Z means biasing the
    // receiver towards "more lit" pushes its depth UP (closer to 1).
    float receiverZ = saturate(ndc.z + light.ShadowDepthBias);

    // 2x2 hardware PCF.  GREATER_EQUAL compare means SampleCmp returns
    // 1.0 when receiverZ >= storedZ (lit) and 0.0 otherwise.
    float2 atlasTexel = float2(PerFrame.ShadowPcfTexelStep,
                               PerFrame.ShadowPcfTexelStep);
    float v = 0.0;
    v += ShadowAtlas.SampleCmpLevelZero(ShadowCmpSampler,
            atlasUv + float2(-0.5, -0.5) * atlasTexel, receiverZ);
    v += ShadowAtlas.SampleCmpLevelZero(ShadowCmpSampler,
            atlasUv + float2( 0.5, -0.5) * atlasTexel, receiverZ);
    v += ShadowAtlas.SampleCmpLevelZero(ShadowCmpSampler,
            atlasUv + float2(-0.5,  0.5) * atlasTexel, receiverZ);
    v += ShadowAtlas.SampleCmpLevelZero(ShadowCmpSampler,
            atlasUv + float2( 0.5,  0.5) * atlasTexel, receiverZ);
    return v * 0.25;
}

//----------------------------------------------------------------------------
// Reconstruct a world-space view ray for the current screen UV using the
// per-frame camera basis + projection params (no matrix inverse required).
//----------------------------------------------------------------------------
float3 ScreenUVToWorldDir(float2 uv)
{
    float2 ndc = uv * 2.0 - 1.0;
    ndc.y = -ndc.y;
    float tanHalfFovY = PerFrame.CamForwardAndTanHalfFov.w;
    float aspect      = PerFrame.CamRightAndAspect.w;
    float3 fwd        = PerFrame.CamForwardAndTanHalfFov.xyz;
    float3 right      = PerFrame.CamRightAndAspect.xyz;
    float3 up         = PerFrame.CamUp.xyz;
    float3 dir = fwd
               + right    * (ndc.x * tanHalfFovY * aspect)
               + up       * (ndc.y * tanHalfFovY);
    return normalize(dir);
}

//----------------------------------------------------------------------------
// Rotate a vector by the conjugate of a unit quaternion.  Used to map a
// world-space view direction into the cubemap's authoring basis before
// sampling, so apps can rotate the sky (e.g. for diurnal alignment) without
// re-uploading textures.
//----------------------------------------------------------------------------
float3 RotateByQuatConjugate(float4 q, float3 v)
{
    // Conjugate is (-q.xyz, q.w); rotation formula:
    //   v' = v + 2 * cross(-q.xyz, cross(-q.xyz, v) + q.w * v)
    float3 qv = -q.xyz;
    float3 t  = cross(qv, v) + q.w * v;
    return v + 2.0 * cross(qv, t);
}

//----------------------------------------------------------------------------
// Scene background sample for pixels with no geometry.  Selected by the
// SkyHasCubemap flag in per-frame constants; intensity / tint / orientation
// / crossfade are all CB-driven.
//----------------------------------------------------------------------------
float3 SampleBackground(float3 viewDir)
{
    if (PerFrame.SkyHasCubemap == 0)
        return PerFrame.SkySolidColor.rgb;

    float3 sampleDir = RotateByQuatConjugate(PerFrame.SkyOrientationQuat, viewDir);
    float3 sky = SkyCubeA.SampleLevel(LinearWrapSampler, sampleDir, 0).rgb;
    if (PerFrame.SkyHasCubemapB != 0)
    {
        float3 skyB = SkyCubeB.SampleLevel(LinearWrapSampler, sampleDir, 0).rgb;
        sky = lerp(sky, skyB, saturate(PerFrame.SkyBlendFactor));
    }
    return sky * PerFrame.SkyIntensity;
}

//----------------------------------------------------------------------------
// Stars overlay: rotating RGBA cubemap sampled with the conjugate-rotated
// view ray.  Returns an additive contribution (rgb * alpha * intensity),
// clipped below the horizon.  Returns zero when no stars cube is bound.
//----------------------------------------------------------------------------
float3 SampleStars(float3 viewDir)
{
    if (PerFrame.HasStars == 0)
        return float3(0.0, 0.0, 0.0);
    if (viewDir.z < 0.0)
        return float3(0.0, 0.0, 0.0);

    float3 sampleDir = RotateByQuatConjugate(PerFrame.StarsOrientationQuat, viewDir);
    float4 stars = StarsCube.SampleLevel(LinearWrapSampler, sampleDir, 0);
    return stars.rgb * stars.a * PerFrame.StarsIntensity;
}

//----------------------------------------------------------------------------
// Sun: procedural soft-edged disc rendered directly from SunDirection and
// SunAngularRadius.  Inside the cone we fade with a smooth disc + halo
// falloff so the body has a bright core and a soft atmospheric edge.
// Disabled when SunColorAndIntensity.a == 0; clipped below the horizon.
//----------------------------------------------------------------------------
float3 SampleProceduralSun(float3 viewDir)
{
    float intensity = PerFrame.SunColorAndIntensity.a;
    if (intensity <= 0.0)
        return float3(0.0, 0.0, 0.0);
    float3 sunDir = PerFrame.SunDirAndCosRadius.xyz;
    if (sunDir.z < 0.0)
        return float3(0.0, 0.0, 0.0);

    float cosRadius = PerFrame.SunDirAndCosRadius.w;
    float cosAngle  = dot(viewDir, sunDir);
    if (cosAngle < cosRadius)
        return float3(0.0, 0.0, 0.0);

    // Normalized distance from disc center in [0, 1] (0 = centre, 1 = edge).
    float sinRadius = sqrt(saturate(1.0 - cosRadius * cosRadius));
    float radial    = sqrt(saturate(1.0 - cosAngle * cosAngle)) / max(sinRadius, 1e-6);

    // Bright core out to ~0.6, then smooth falloff to the edge.
    float core = 1.0 - smoothstep(0.6, 1.0, radial);
    return PerFrame.SunColorAndIntensity.rgb * (intensity * core);
}

//----------------------------------------------------------------------------
// Moon: textured billboard sampled inside an angular disc around
// MoonDirection.  Texture's alpha modulates blending; MoonColor.rgb
// tints; MoonColor.a is the overall multiplier (0 disables).  Clipped
// below the horizon.  Returns straight-alpha rgba so the caller can
// alpha-over.
//----------------------------------------------------------------------------
float4 SampleMoonBillboard(float3 viewDir)
{
    if (PerFrame.HasMoon == 0)
        return float4(0.0, 0.0, 0.0, 0.0);
    float intensity = PerFrame.MoonColorAndIntensity.a;
    if (intensity <= 0.0)
        return float4(0.0, 0.0, 0.0, 0.0);

    float3 moonDir = PerFrame.MoonDirAndCosRadius.xyz;
    if (moonDir.z < 0.0)
        return float4(0.0, 0.0, 0.0, 0.0);

    float cosRadius = PerFrame.MoonDirAndCosRadius.w;
    float cosAngle  = dot(viewDir, moonDir);
    if (cosAngle < cosRadius)
        return float4(0.0, 0.0, 0.0, 0.0);

    // Local 2D basis perpendicular to moonDir; project the in-cone offset
    // and map to texture UV.  Y flipped so the texture's top row maps to
    // the visual top of the disc on screen.
    float3 ref = (abs(moonDir.z) > 0.9) ? float3(0.0, 1.0, 0.0)
                                        : float3(0.0, 0.0, 1.0);
    float3 right = normalize(cross(ref, moonDir));
    float3 up    = cross(moonDir, right);

    float3 offset = viewDir - cosAngle * moonDir;
    float  sinRadius = sqrt(saturate(1.0 - cosRadius * cosRadius));
    float2 discUV    = float2(dot(offset, right), dot(offset, up)) / max(sinRadius, 1e-6);
    float2 uv        = float2(discUV.x * 0.5 + 0.5, 0.5 - discUV.y * 0.5);

    float4 tex = MoonTexture.SampleLevel(LinearClampSampler, uv, 0);
    return float4(tex.rgb * PerFrame.MoonColorAndIntensity.rgb,
                  tex.a   * intensity);
}

// The light one light gives a surface at world position P with normal N,
// before the surface's albedo
float3 EvaluateLight(HlslLight light, float3 P, float3 N)
{
    if (light.Type == LIGHT_DIRECTIONAL)
    {
        // Directional lights store their forward/emission direction.
        // Lambert needs the vector from surface toward the light source.
        float3 L = normalize(-light.DirectionOrPosition.xyz);
        float NdotL = saturate(dot(N, L));
        float shadow = SampleDirectionalShadow(light, P, N);
        return light.Color.rgb * (NdotL * shadow);
    }

    if (light.Type == LIGHT_AMBIENT)
        return light.Color.rgb;

    if (light.Type != LIGHT_POINT && light.Type != LIGHT_SPOT)
        return float3(0.0, 0.0, 0.0);

    float3 toLight = light.DirectionOrPosition.xyz - P;
    float distSq = dot(toLight, toLight);
    if (distSq <= 1e-8)
        return float3(0.0, 0.0, 0.0);

    float dist = sqrt(distSq);

    // Cutoff distance is precomputed on the CPU and stored in .w
    float cutoffDist = light.AttenuationAndRange.w;
    if (cutoffDist <= 0.0 || dist > cutoffDist)
        return float3(0.0, 0.0, 0.0);

    float3 L = toLight / dist;
    float NdotL = saturate(dot(N, L));
    float attenuation = ComputeAttenuation(light.AttenuationAndRange, dist, distSq);

    if (light.Type == LIGHT_POINT)
    {
        // Blender/FBX point light power is flux-like. Convert isotropic flux to
        // directional intensity by dividing by 4*pi before distance attenuation.
        return light.Color.rgb * (NdotL * attenuation * INV_FOUR_PI);
    }

    if (NdotL <= 0.0)
        return float3(0.0, 0.0, 0.0);

    float3 lightForward = normalize(light.DirectionAndSpot.xyz);
    float cosTheta = dot(-L, lightForward);
    float outerCos = light.DirectionAndSpot.w;
    float innerCos = light.Color.w;
    float cone = smoothstep(outerCos, max(innerCos, outerCos + 1e-4), cosTheta);
    if (cone <= 0.0)
        return float3(0.0, 0.0, 0.0);

    // Treat spot light intensity as total cone flux. Convert to directional
    // intensity using cone solid angle: Omega = 2*pi*(1-cos(theta_outer)).
    float coneSolidAngle = max(2.0 * PI * (1.0 - outerCos), 1e-4);
    return light.Color.rgb * (NdotL * cone * attenuation * rcp(coneSolidAngle));
}

float4 PSComposite(FSInput input) : SV_Target0
{
    // Sample the world's corner of the G-buffers
    float2 gbufferUV = input.TexCoord * PerFrame.GBufferUVScale;
    float4 normalSample  = GBufferNormals.Sample(PointSampler, gbufferUV);
    float4 diffuseSample = GBufferDiffuseColor.Sample(PointSampler, gbufferUV);

    // No geometry at this pixel: emit the scene background (solid color
    // or skybox) plus the stars + procedural sun + moon billboard, then
    // run the composite's exposure curve so the result tonemaps
    // consistently with the lit scene.  Stars and sun are additive over
    // the sky; the moon is alpha-blended on top so its rgb is independent
    // of the sky brightness behind it.
    if (normalSample.a == 0.0)
    {
        float3 viewDir   = ScreenUVToWorldDir(input.TexCoord);
        float3 skyColor  = SampleBackground(viewDir);
        skyColor += SampleStars(viewDir);
        skyColor += SampleProceduralSun(viewDir);
        float4 moonRgba  = SampleMoonBillboard(viewDir);
        skyColor         = lerp(skyColor, moonRgba.rgb, saturate(moonRgba.a));
        skyColor = 1.0 - exp(-skyColor * PerFrame.Exposure);
        return float4(skyColor, 1.0);
    }

    // Decode world-space normal from [0,1] -> [-1,1]
    float3 N = normalize(normalSample.rgb * 2.0 - 1.0);
    float3 albedo = diffuseSample.rgb;

    // The pixel's view depth from the reverse-Z depth buffer, in the
    // G-buffers' corner like the rest of the pixel, and its world position:
    // the camera's position plus the pixel's view-space position in the
    // camera's basis.  Built from depth relative to the camera, it is
    // accurate to single precision at any distance from the world origin.
    uint2 pixel = uint2(input.Position.xy - PerFrame.ViewOrigin);
    float depth = SceneDepth.Load(int3(pixel, 0));
    float viewDepth = PerFrame.ProjectionDepthBias / (depth - PerFrame.ProjectionDepthScale);
    float2 ndc = float2(input.TexCoord.x * 2.0 - 1.0, 1.0 - input.TexCoord.y * 2.0);
    float2 viewXY = (ndc - PerFrame.ProjectionXY.zw) / PerFrame.ProjectionXY.xy * viewDepth;
    float3 P = PerFrame.CameraWorldPos.xyz
             + PerFrame.CamRightAndAspect.xyz * viewXY.x
             + PerFrame.CamUp.xyz * viewXY.y
             + PerFrame.CamForwardAndTanHalfFov.xyz * viewDepth;

    // The global lights light every pixel
    float3 totalLight = float3(0.0, 0.0, 0.0);
    for (uint g = 0; g < PerFrame.GlobalLightCount; ++g)
        totalLight += EvaluateLight(Lights[g], P, N);

    // The binned lights that both the pixel's tile mask and its z-bin
    // select.  The clamps guard pixels on the view's right and bottom edges.
    float zBinF = floor(log2(viewDepth) * PerFrame.LightZBinScale + PerFrame.LightZBinBias);
    uint zBin = (uint)clamp(zBinF, 0.0, (float)(PerFrame.LightZBinCount - 1));
    uint2 binRange = LightZBins[zBin];

    if (binRange.x <= binRange.y)
    {
        uint2 tileXY = pixel / PerFrame.LightTileSizePixels;
        tileXY.x = min(tileXY.x, PerFrame.LightTileCountX - 1);
        tileXY.y = min(tileXY.y, PerFrame.LightTileCountY - 1);
        uint tileBase = (tileXY.y * PerFrame.LightTileCountX + tileXY.x) * PerFrame.LightTileWordCount;

        uint firstWord = binRange.x / 32;
        uint lastWord  = binRange.y / 32;
        for (uint w = firstWord; w <= lastWord; ++w)
        {
            // Clear the bits outside the z-bin's range
            uint mask = LightTileMasks[tileBase + w];
            if (w == firstWord)
                mask &= 0xFFFFFFFFu << (binRange.x % 32);
            if (w == lastWord)
                mask &= 0xFFFFFFFFu >> (31 - binRange.y % 32);

            while (mask != 0)
            {
                uint bit = firstbitlow(mask);
                mask &= mask - 1;
                totalLight += EvaluateLight(Lights[PerFrame.GlobalLightCount + w * 32 + bit], P, N);
            }
        }
    }

    // Lambertian diffuse BRDF term, plus the light the surface emits, which
    // lights only the surface itself
    float3 emissive = GBufferEmissive.Sample(PointSampler, gbufferUV).rgb;
    float3 color = albedo * totalLight * INV_PI + emissive;

    // Apply camera exposure multiplier, then a simple Reinhard-style
    // exponential roll-off so highlights don't clip immediately. A future
    // tonemapping pass (ACES/AgX/Filmic) should replace the roll-off.
    color = 1.0 - exp(-color * PerFrame.Exposure);
    return float4(color, 1.0);
}
