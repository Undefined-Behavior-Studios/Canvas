// MeshBuilder.h
//
// Builds indexed triangle-list geometry on the CPU for the samples, with positions, normals, UVs,
// and tangents, and creates mesh data from one or more builders, one material group each.

#pragma once

#include <vector>

#include "CanvasMath.hpp"
#include "CanvasGfx.h"

namespace Samples
{

//------------------------------------------------------------------------------------------------
// Indexed triangle-list geometry.  A triangle's vertices wind so that the cross product of its
// first two edges points along its normal, which faces out of the solid it bounds.  Each flat
// face has vertices of its own, which its triangles share.
struct MeshBuilder
{
    std::vector<Canvas::Math::FloatVector4> Positions;  // W = 1
    std::vector<Canvas::Math::FloatVector4> Normals;    // W = 0
    std::vector<Canvas::Math::FloatVector2> UV0;
    std::vector<Canvas::Math::FloatVector4> Tangents;   // xyz = tangent, w = bitangent sign
    std::vector<uint32_t>                   Indices;    // three per triangle

    uint32_t VertexCount() const { return uint32_t(Positions.size()); }

    // A triangle with UVs uv0..uv2, whose normal is the normalized cross product of its edges
    void AddTriangle(
        const Canvas::Math::FloatVector4 &p0, const Canvas::Math::FloatVector4 &p1, const Canvas::Math::FloatVector4 &p2,
        const Canvas::Math::FloatVector2 &uv0, const Canvas::Math::FloatVector2 &uv1, const Canvas::Math::FloatVector2 &uv2)
    {
        const uint32_t base = VertexCount();
        AddFaceVertices(p0, p1, p2, uv0, uv1, uv2);
        Indices.insert(Indices.end(), { base, base + 1, base + 2 });
    }

    // A parallelogram from origin along du and dv, with normal du x dv.  Its UVs run from
    // (0, 0) at origin to uvScale at origin + du + dv, U along du and V along -dv, so a texture
    // reads upright when dv points up.
    void AddQuad(
        const Canvas::Math::FloatVector4 &origin, const Canvas::Math::FloatVector4 &du, const Canvas::Math::FloatVector4 &dv,
        const Canvas::Math::FloatVector2 &uvScale)
    {
        using Canvas::Math::FloatVector2;
        const Canvas::Math::FloatVector4 p0 = origin, p1 = origin + du, p2 = origin + du + dv, p3 = origin + dv;
        const FloatVector2 t0(0.0f, uvScale.Y), t1(uvScale.X, uvScale.Y), t2(uvScale.X, 0.0f), t3(0.0f, 0.0f);
        const uint32_t base = VertexCount();
        AddFaceVertices(p0, p1, p2, t0, t1, t2);
        Positions.push_back(Canvas::Math::FloatVector4(p3.X, p3.Y, p3.Z, 1.0f));
        UV0.push_back(t3);
        Normals.push_back(Normals.back());
        Tangents.push_back(Tangents.back());
        Indices.insert(Indices.end(), { base, base + 1, base + 2, base, base + 2, base + 3 });
    }

    // An axis-aligned box from minCorner to maxCorner, its faces facing out.  uvPerUnit scales
    // each face's UVs by its size, so a texture repeats uvPerUnit times per unit of length.
    void AddBox(const Canvas::Math::FloatVector4 &minCorner, const Canvas::Math::FloatVector4 &maxCorner, float uvPerUnit)
    {
        using Canvas::Math::FloatVector4;
        using Canvas::Math::FloatVector2;
        const float sx = maxCorner.X - minCorner.X, sy = maxCorner.Y - minCorner.Y, sz = maxCorner.Z - minCorner.Z;
        const FloatVector4 x(sx, 0.0f, 0.0f, 0.0f), y(0.0f, sy, 0.0f, 0.0f), z(0.0f, 0.0f, sz, 0.0f);
        const FloatVector4 &o = minCorner;
        const FloatVector4 m = maxCorner;
        AddQuad(FloatVector4(m.X, o.Y, o.Z, 1.0f), y, z, FloatVector2(sy, sz) * uvPerUnit);            // +X
        AddQuad(FloatVector4(o.X, m.Y, o.Z, 1.0f), -y, z, FloatVector2(sy, sz) * uvPerUnit);           // -X
        AddQuad(FloatVector4(m.X, m.Y, o.Z, 1.0f), -x, z, FloatVector2(sx, sz) * uvPerUnit);           // +Y
        AddQuad(o, x, z, FloatVector2(sx, sz) * uvPerUnit);                                             // -Y
        AddQuad(FloatVector4(o.X, o.Y, m.Z, 1.0f), x, y, FloatVector2(sx, sy) * uvPerUnit);            // +Z
        AddQuad(FloatVector4(o.X, m.Y, o.Z, 1.0f), x, -y, FloatVector2(sx, sy) * uvPerUnit);           // -Z
    }

    // A group of mesh data drawn with pMaterial, which refers to this builder's arrays
    Canvas::MeshDataGroupDesc Group(Canvas::XGfxMaterial *pMaterial) const
    {
        Canvas::MeshDataGroupDesc group;
        group.VertexCount = VertexCount();
        group.pPositions = Positions.data();
        group.pNormals = Normals.data();
        group.pUV0 = UV0.data();
        group.pTangents = Tangents.data();
        group.pIndices = Indices.data();
        group.IndexCount = uint32_t(Indices.size());
        group.pMaterial = pMaterial;
        return group;
    }

private:
    // Three vertices of a flat face, with UVs uv0..uv2, whose normal is the normalized cross
    // product of their edges and whose tangent follows +U
    void AddFaceVertices(
        const Canvas::Math::FloatVector4 &p0, const Canvas::Math::FloatVector4 &p1, const Canvas::Math::FloatVector4 &p2,
        const Canvas::Math::FloatVector2 &uv0, const Canvas::Math::FloatVector2 &uv1, const Canvas::Math::FloatVector2 &uv2)
    {
        using Canvas::Math::FloatVector4;
        const FloatVector4 e1 = p1 - p0;
        const FloatVector4 e2 = p2 - p0;
        const FloatVector4 normal = Canvas::Math::CrossProduct(e1, e2).Normalize();

        // The tangent follows +U: solve e = du * T + dv * B for T
        const float du1 = uv1.X - uv0.X, dv1 = uv1.Y - uv0.Y;
        const float du2 = uv2.X - uv0.X, dv2 = uv2.Y - uv0.Y;
        const float det = du1 * dv2 - du2 * dv1;
        FloatVector4 tangent = e1.Normalize();
        float sign = 1.0f;
        if (det != 0.0f)
        {
            const float r = 1.0f / det;
            tangent = ((e1 * dv2 - e2 * dv1) * r).Normalize();
            const FloatVector4 bitangent = (e2 * du1 - e1 * du2) * r;
            sign = Canvas::Math::DotProduct(Canvas::Math::CrossProduct(normal, tangent), bitangent) < 0.0f ? -1.0f : 1.0f;
        }
        tangent.W = sign;

        for (const FloatVector4 *p : { &p0, &p1, &p2 })
            Positions.push_back(FloatVector4(p->X, p->Y, p->Z, 1.0f));
        for (const Canvas::Math::FloatVector2 *uv : { &uv0, &uv1, &uv2 })
            UV0.push_back(*uv);
        for (int i = 0; i < 3; ++i)
        {
            Normals.push_back(normal);
            Tangents.push_back(tangent);
        }
    }
};

} // namespace Samples
