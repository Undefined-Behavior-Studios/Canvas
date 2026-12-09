//================================================================================================
// PSRect.hlsl - Box Rendering Pixel Shader
//
// Draws a box with rounded corners, a fill, and a border of a width and color per edge, as
// Canvas::GfxUIBox describes it.  A pixel's coverage of the box's outer and inner edges comes from
// its signed distance to each, anti-aliased over one pixel.  No texture sampling.
//================================================================================================

#include "HlslTypes.h"

ConstantBuffer<HlslRectConstants> RectCB : register(b0);

struct VSOutput
{
    float4 Position : SV_POSITION;
};

// Corner i's vertical edge, left (0) or right (2), and horizontal edge, top (1) or bottom (3),
// for corners top-left (0), top-right (1), bottom-right (2), and bottom-left (3)
uint VerticalEdge(uint corner) { return (corner == 0 || corner == 3) ? 0 : 2; }
uint HorizontalEdge(uint corner) { return corner < 2 ? 1 : 3; }

// Signed distance, in pixels, from p to a rectangle whose corners are quarter ellipses, negative
// inside.  rect is left, top, right, bottom; radiiX and radiiY give each corner's radii, top-left,
// top-right, bottom-right, bottom-left.
//
// The shape is the rectangle less what lies outside each corner's ellipse within that corner's
// region, the radii's extent from the corner, so the distance is the largest of the rectangle's
// distance and the distance to the ellipse of each corner whose region holds p.  A corner's
// region can reach past the rectangle's center when its neighbor's radius is smaller, so each
// corner is tested, not only the one nearest p.  Near a curved corner the distance is approximated
// to first order, which is exact on the curve and close within the pixel either side of it that
// anti-aliasing reads.
float RoundedRectDistance(float2 p, float4 rect, float4 radiiX, float4 radiiY)
{
    float2 center = (rect.xy + rect.zw) * 0.5f;
    float2 halfSize = max((rect.zw - rect.xy) * 0.5f, 0.0f);
    float2 q = abs(p - center) - halfSize;   // How far p lies outside each pair of edges
    float distance = length(max(q, 0.0f)) + min(max(q.x, q.y), 0.0f);

    [unroll]
    for (uint corner = 0; corner < 4; ++corner)
    {
        float2 radii = float2(radiiX[corner], radiiY[corner]);
        if (radii.x <= 0.0f || radii.y <= 0.0f)
            continue;

        // p from the center of the corner's ellipse, positive toward the corner
        float2 outward = float2(VerticalEdge(corner) == 0 ? -1.0f : 1.0f, HorizontalEdge(corner) == 1 ? -1.0f : 1.0f);
        float2 cornerPoint = float2(rect[VerticalEdge(corner)], rect[HorizontalEdge(corner)]);
        float2 qc = (p - (cornerPoint - outward * radii)) * outward;
        if (qc.x > 0.0f && qc.y > 0.0f)
        {
            // The ellipse's implicit function length(qc / radii) - 1, divided by its gradient
            float k = length(qc / radii);
            float g = length(qc / (radii * radii));
            distance = max(distance, (k - 1.0f) * k / max(g, 1e-6f));
        }
    }
    return distance;
}

float4 main(VSOutput input) : SV_TARGET
{
    float2 p = input.Position.xy;
    float4 rect = RectCB.Rect;
    float4 radii = RectCB.CornerRadii;
    float4 widths = RectCB.BorderWidths;

    float outerCoverage = saturate(0.5f - RoundedRectDistance(p, rect, radii, radii));
    if (outerCoverage <= 0.0f)
        discard;

    // The border's inner edge.  Each inner corner's radii are the outer radius less the widths of
    // the two edges the corner joins.
    float4 innerRect = rect + float4(widths.x, widths.y, -widths.z, -widths.w);
    float innerCoverage = 0.0f;
    if (innerRect.z > innerRect.x && innerRect.w > innerRect.y)
    {
        float4 innerRadiiX = max(radii - widths.xzzx, 0.0f);
        float4 innerRadiiY = max(radii - widths.yyww, 0.0f);
        innerCoverage = saturate(0.5f - RoundedRectDistance(p, innerRect, innerRadiiX, innerRadiiY));
    }

    // The edge whose border the pixel lies in is the one it is nearest relative to the edge's
    // width, which divides each corner along the line from its outer to its inner corner
    float4 edgeDistances = float4(p.x - rect.x, p.y - rect.y, rect.z - p.x, rect.w - p.y);
    uint edge = 0;
    float nearest = 3.402823e38f;
    [unroll]
    for (uint i = 0; i < 4; ++i)
    {
        if (widths[i] > 0.0f && edgeDistances[i] / widths[i] < nearest)
        {
            nearest = edgeDistances[i] / widths[i];
            edge = i;
        }
    }

    // The border draws over the fill.  The part of the pixel's coverage inside the inner edge is
    // fill alone, which is all of it where an edge has no border.
    float4 fill = RectCB.FillColor;
    float4 borderColor = RectCB.BorderColors[edge];
    float4 border = borderColor + fill * (1.0f - borderColor.a);
    float fillFraction = saturate(innerCoverage / outerCoverage);
    // The primitive's opacity multiplies the finished box, so that a translucent border shows as
    // much of the fill at any opacity
    return lerp(border, fill, fillFraction) * (outerCoverage * RectCB.Opacity);
}
