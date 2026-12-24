//================================================================================================
// Camera
//================================================================================================

#include "pch.h"
#include "Camera.h"
#include <cmath>

namespace Canvas
{

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(Math::FloatMatrix4x4) CCamera::GetViewMatrix()
{
    // The view matrix is the engine's single internal RHS->LHS bridge.
    // It takes Canvas world coordinates (RHS: +X=forward, +Y=left,
    // +Z=up) and produces view-space coordinates (LHS: +X=right, +Y=up,
    // +Z=forward).  The 3x3 has determinant -1, which flips triangle
    // winding once across the whole pipeline; see CanvasMath.hpp
    // PerspectiveReverseZ for the full winding contract and the
    // matching rasterizer setting.

    // The camera's world transform is its node's
    Math::FloatMatrix4x4 view;
    if (m_pWorldObject)
    {
        // Canvas world / scene-graph convention (right-handed):
        //   row 0 of the camera node's local rotation = forward (+X)
        //   row 1 = left    (+Y)
        //   row 2 = up      (+Z)
        //
        // Canvas view-space convention (left-handed, standard D3D):
        //   +X = right, +Y = up, +Z = forward
        //
        // The view matrix takes world coordinates and produces view-space
        // coordinates, so its 3x3 rotation is the transpose of a
        // (right, up, forward)-rowed basis expressed in world coords:
        //   right_world   = -left_world      (left and right are opposites)
        //   up_world      =  up_world
        //   forward_world =  forward_world
        //
        // With row vectors, the columns of View's 3x3 are
        // (right_world, up_world, forward_world). The translation row is
        // -cameraPos projected onto each view-space axis.
        const Math::FloatMatrix4x4 worldMatrix = GetNodeGlobalMatrix();

        Math::FloatVector4 cameraPos(worldMatrix[3][0], worldMatrix[3][1], worldMatrix[3][2], 0.0f);

        // Read the camera node's world-space basis rows.
        Math::FloatVector4 basisFwd (worldMatrix[0][0], worldMatrix[0][1], worldMatrix[0][2], 0.0f);
        Math::FloatVector4 basisLeft(worldMatrix[1][0], worldMatrix[1][1], worldMatrix[1][2], 0.0f);
        Math::FloatVector4 basisUp  (worldMatrix[2][0], worldMatrix[2][1], worldMatrix[2][2], 0.0f);

        // Camera view should be rigid even if imported hierarchy contains
        // scale. Orthonormalize the basis rows to remove scale/shear
        // before constructing the view matrix.
        // A degenerate row, such as one a zero scale collapses, takes the fallback axis.
        auto NormalizeOr = [](const Math::FloatVector4 &v, const Math::FloatVector4 &fallback)
        {
            const Math::FloatVector4 normalized = v.Normalize();
            return normalized.IsZero() ? fallback : normalized;
        };

        basisFwd  = NormalizeOr(basisFwd,  Math::FloatVector4(1.0f, 0.0f, 0.0f, 0.0f));
        basisLeft = basisLeft - basisFwd * Math::DotProduct(basisLeft, basisFwd);
        basisLeft = NormalizeOr(basisLeft, Math::FloatVector4(0.0f, 1.0f, 0.0f, 0.0f));
        basisUp   = Math::CrossProduct(basisFwd, basisLeft);
        basisUp   = NormalizeOr(basisUp,   Math::FloatVector4(0.0f, 0.0f, 1.0f, 0.0f));

        // Right is the world-space negation of the camera's local left.
        Math::FloatVector4 basisRight(-basisLeft[0], -basisLeft[1], -basisLeft[2], 0.0f);

        // 3x3 rotation: columns are (right_world, up_world, forward_world).
        view[0][0] = basisRight[0];
        view[0][1] = basisUp[0];
        view[0][2] = basisFwd[0];
        view[0][3] = 0.0f;

        view[1][0] = basisRight[1];
        view[1][1] = basisUp[1];
        view[1][2] = basisFwd[1];
        view[1][3] = 0.0f;

        view[2][0] = basisRight[2];
        view[2][1] = basisUp[2];
        view[2][2] = basisFwd[2];
        view[2][3] = 0.0f;

        // Translation row (row vectors): -cameraPos projected onto each view axis.
        view[3][0] = -(cameraPos.X * basisRight[0] + cameraPos.Y * basisRight[1] + cameraPos.Z * basisRight[2]);
        view[3][1] = -(cameraPos.X * basisUp[0]    + cameraPos.Y * basisUp[1]    + cameraPos.Z * basisUp[2]);
        view[3][2] = -(cameraPos.X * basisFwd[0]   + cameraPos.Y * basisFwd[1]   + cameraPos.Z * basisFwd[2]);
        view[3][3] = 1.0f;
    }
    else
    {
        // On no node, the identity
        view = Math::FloatMatrix4x4::Identity();
    }
    return view;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(Math::FloatMatrix4x4) CCamera::GetProjectionMatrix()
{
    if (m_ProjectionMatrixDirty)
    {
        // Projection consumes view space (X=right, Y=up, Z=forward, LHS).
        // The view matrix is responsible for the world(X-fwd,Y-left,Z-up)
        // -> view(X-right,Y-up,Z-forward) basis remap.
        m_ProjectionMatrix = Math::PerspectiveReverseZ(
            m_FovAngle,
            m_AspectRatio,
            m_NearClip,
            m_FarClip
        );
        
        m_ProjectionMatrixDirty = false;
    }
    return m_ProjectionMatrix;
}

//------------------------------------------------------------------------------------------------
GEMMETHODIMP_(Math::FloatMatrix4x4) CCamera::GetViewProjectionMatrix()
{
    // ViewProjection = View * Projection
    return GetViewMatrix() * GetProjectionMatrix();
}

}
