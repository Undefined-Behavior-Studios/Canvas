//================================================================================================
// VSRect.hlsl - Box Rendering Vertex Shader
//
// Derives a screen-aligned quad entirely from SV_VertexID and per-draw constants: the box's
// rectangle grown by a pixel on each side, so that every pixel the box partly covers is drawn.
// PSRect.hlsl finds each pixel's coverage.  No vertex buffer is bound.
//================================================================================================

#include "HlslTypes.h"

ConstantBuffer<HlslRectConstants> RectCB : register(b0);

static const float2 kQuadUV[6] =
{
    float2(0, 0), float2(0, 1), float2(1, 0),
    float2(0, 1), float2(1, 1), float2(1, 0)
};

// Pixel is the position in the pixels of the view the box draws into, which SV_POSITION, in the
// target's pixels, is offset from by the view's origin
struct VSOutput
{
    float4 Position : SV_POSITION;
    float2 Pixel    : TEXCOORD0;
};

VSOutput main(uint vertexId : SV_VertexID)
{
    float2 topLeft     = RectCB.Rect.xy - 1.0f;
    float2 bottomRight = RectCB.Rect.zw + 1.0f;
    float2 pos = lerp(topLeft, bottomRight, kQuadUV[vertexId]);

    float ndcX =  (pos.x / RectCB.ScreenSize.x) * 2.0f - 1.0f;
    float ndcY = -(pos.y / RectCB.ScreenSize.y) * 2.0f + 1.0f;

    VSOutput output;
    output.Position = float4(ndcX, ndcY, 0.0f, 1.0f);
    output.Pixel = pos;
    return output;
}
