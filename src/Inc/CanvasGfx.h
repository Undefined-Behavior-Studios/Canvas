//================================================================================================
// CanvasGfx
//================================================================================================

#pragma once
#include <Gem.hpp>
#include "CanvasCore.h"
#include "CanvasFormat.h"

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4324)
#endif

namespace Canvas
{

    // GfxFormat is defined in CanvasFormat.h and re-exported here.

    //------------------------------------------------------------------------------------------------
    enum GfxMemoryUsage
    {
        HostRead,               // CPU-writeable, GPU-readable (e.g. vertex uploads)
        HostWrite,              // GPU-writeable, CPU-readable (e.g. query results)
        DeviceLocal,            // GPU-only access (e.g. textures, render targets)
    };

    //------------------------------------------------------------------------------------------------
    enum class MaterialLayerRole : uint32_t
    {
        Albedo,
        Normal,
        Roughness,
        Metallic,
        AmbientOcclusion,
        Emissive,
    };

    //------------------------------------------------------------------------------------------------
    // Optional displacement extension on a material.  When attached, the
    // engine selects a tessellation+displacement render path for this
    // material instead of the standard lit path.  All shaders, root sigs,
    // and PSOs stay engine-owned; the material only describes intent.
    //
    // The displacement map is a single-channel UNorm texture sampled per
    // displaced vertex.  MapScale / MapBias decode the [0,1] sample into
    // world units along the surface normal (for a flat tile mesh this is
    // the local +Z direction).  Tess factors are computed by the engine
    // using a distance + curvature LOD scheme parameterized by the four
    // LOD knobs below; per-edge factors are computed from edge-midpoint
    // quantities so adjacent patches agree on shared edges.
    //
    // Per-draw world placement comes from the paired mesh's
    // GetLocalBounds + the owning node transform.
    struct GfxDisplacementDesc
    {
        XGfxSurface *pDisplacementMap  = nullptr;   // single-channel UNorm
        float        MapScale          = 1.0f;      // world units per 1.0 sample
        float        MapBias           = 0.0f;      // world units added to all samples

        float        MinTessFactor     = 2.0f;
        float        MaxTessFactor     = 32.0f;
        // Distance factor: clamp(scale * edge_world_length / dist_to_midpoint, Min, Max).
        float        DistanceLodScale  = 10.0f;
        // Curvature factor (added on top of distance): meters of 2nd-derivative
        // at a coarse-mip Laplacian, scaled by this constant.
        float        CurvatureLodScale = 0.5f;
    };

    //------------------------------------------------------------------------------------------------
    // World background description.  Owned by XWorld via SetBackground.
    // The background is what fills G-buffer pixels with no geometry; it
    // has no transform in the scene graph and is sampled by view direction
    // in the composite pass.  Every scene has a background -- the default
    // is opaque black -- so the composite pass always writes every pixel.
    struct GfxBackgroundDesc
    {
        // When pSkyboxCubemapA is non-null the background is sampled
        // from the cubemap(s) by world-space view direction; otherwise
        // the background is the flat SolidColor.
        Math::FloatVector4     SolidColor       = { 0.0f, 0.0f, 0.0f, 1.0f };

        // Optional skybox.  Surfaces must have Dimension = DimensionCube
        // and ArraySize = 6.  When pSkyboxCubemapB is non-null the sample
        // is a linear interpolation:
        //   lerp(sample(A, dir), sample(B, dir), BlendFactor)
        // so apps can crossfade between authored sky presets (day -> dusk
        // -> night, clear -> storm) without a CPU rebake.  Both surfaces
        // must share face size and format.  Orientation applies to both.
        // The view ray is rotated by the inverse of Orientation before
        // sampling, so cubemaps can be authored in any basis.
        XGfxSurface           *pSkyboxCubemapA  = nullptr;
        XGfxSurface           *pSkyboxCubemapB  = nullptr;   // optional; ignored when null
        float                  BlendFactor      = 0.0f;      // 0 = A, 1 = B
        Math::FloatQuaternion  Orientation;                  // identity by default
        float                  Intensity        = 1.0f;      // linear multiplier on sample

        // Optional rotating stars cubemap.  RGBA where rgb is per-star
        // colour and alpha is per-star coverage; the composite samples it
        // with the view direction rotated by the conjugate of
        // StarsOrientation, then additively blends rgb * alpha *
        // StarsIntensity over the skybox.  Apps drive sidereal motion by
        // updating StarsOrientation each frame.  Lower hemisphere
        // (viewDir.z < 0) is clipped so stars never appear through the
        // ground.  Format is typically R8G8B8A8_UNorm.
        XGfxSurface           *pStarsCubemap    = nullptr;
        Math::FloatQuaternion  StarsOrientation;             // identity by default
        float                  StarsIntensity   = 1.0f;

        // Sun: procedurally rendered as a soft-edged disc in the
        // composite shader, driven entirely by SunDirection (the same
        // unit vector the app uses for the sun's directional light, so
        // there's a single source of truth for the sun's position).
        // SunColor.a > 0 enables; .rgb tints the disc additively, .a
        // scales overall intensity.  Naturally clipped below the
        // horizon.
        Math::FloatVector4     SunDirection     = { 0.0f, 0.0f, 1.0f, 0.0f };
        Math::FloatVector4     SunColor         = { 0.0f, 0.0f, 0.0f, 0.0f };  // a = 0 disables
        float                  SunAngularRadius = 0.012f;    // radians (~0.69 deg)

        // Moon: textured billboard on the celestial sphere.  pMoonTexture
        // (2D RGBA) is sampled within an angular disc centred on
        // MoonDirection; the sample's alpha modulates blending and
        // MoonColor.rgb tints the result.  MoonColor.a scales the
        // overall contribution (0 disables).  Naturally clipped below
        // the horizon.  Like the sun, MoonDirection is the same vector
        // the app uses for the moon's directional light.
        XGfxSurface           *pMoonTexture      = nullptr;
        Math::FloatVector4     MoonDirection     = { 0.0f, 0.0f, -1.0f, 0.0f };
        Math::FloatVector4     MoonColor         = { 1.0f, 1.0f, 1.0f, 0.0f };  // a = 0 disables
        float                  MoonAngularRadius = 0.012f;
    };

    //------------------------------------------------------------------------------------------------
    enum class MaterialLayerFlags : uint32_t
    {
        None            = 0,
        Decal           = 1 << 0,  // Projected onto surface
        Tiled           = 1 << 1,  // Repeats across UV space
        LODBias         = 1 << 2,  // Applies mip bias
        UVTransform     = 1 << 3,  // Uses custom UV matrix
        Masked          = 1 << 4,  // Uses alpha mask
    };
    CANVAS_ENUM_FLAG_OPERATORS(MaterialLayerFlags)

    //------------------------------------------------------------------------------------------------
    enum class MaterialBlendMode : uint32_t
    {
        Default,
        Additive,
        Multiply,
        AlphaMasked,
        Overlay,
    };

    //------------------------------------------------------------------------------------------------
    struct MaterialLayer
    {
        MaterialLayerRole Role;
        MaterialLayerFlags Flags;
        Math::FloatVector4 BlendFactor;
        Math::FloatVector4 Color;
        XGfxSurface *pSurface;
    };

    //------------------------------------------------------------------------------------------------
    struct
    XGfxMaterial : public XObject
    {
        GEM_INTERFACE_DECLARE(XGfxMaterial, 0xD6E17B2CB8454154);

        // Bind a texture to a specific material role. Pass nullptr to clear.
        // Implementations may reject roles they don't support (e.g. unused
        // roles in a fixed PBR layer set); see backend documentation.
        GEMMETHOD(SetTexture)(MaterialLayerRole role, XGfxSurface *pSurface) = 0;
        GEMMETHOD_(XGfxSurface *, GetTexture)(MaterialLayerRole role) = 0;

        // Constant factors used when no texture is bound (and as a tint when a
        // texture is bound). Linear-space colors. Default = identity (white,1).
        GEMMETHOD_(void, SetBaseColorFactor)(const Math::FloatVector4 &factor) = 0;
        GEMMETHOD_(Math::FloatVector4, GetBaseColorFactor)() = 0;

        GEMMETHOD_(void, SetEmissiveFactor)(const Math::FloatVector4 &factor) = 0;
        GEMMETHOD_(Math::FloatVector4, GetEmissiveFactor)() = 0;

        // R=Roughness, G=Metallic, B=AmbientOcclusion, A=spare. All in [0,1].
        // Default = (1,0,1,0): fully rough, non-metallic, no AO occlusion.
        GEMMETHOD_(void, SetRoughMetalAOFactor)(const Math::FloatVector4 &factor) = 0;
        GEMMETHOD_(Math::FloatVector4, GetRoughMetalAOFactor)() = 0;

        // Attach (or clear) a displacement extension.  Pass nullptr to clear.
        // Stored by value; the surface reference inside is held strongly.
        // When set, the engine routes draws of this material through its
        // built-in tessellation+displacement render path.
        GEMMETHOD_(void, SetDisplacement)(const GfxDisplacementDesc *pDesc) = 0;
        // Returns nullptr when no displacement is attached.
        GEMMETHOD_(const GfxDisplacementDesc *, GetDisplacement)() const = 0;
    };

    //------------------------------------------------------------------------------------------------
    enum class GfxVertexBufferType : uint32_t
    {
        Position,           // FloatVector3 array
        Normal,             // FloatVector3 array
        Tangent,            // FloatVector3 array
        Bitangent,          // FloatVector3 array
        SpecularColor,      // FloatVector3 array
        AlbedoColor,        // FloatVector4 array
        AmbientColor,       // FloatVector4 array
        EmissiveColor,      // FloatVector4 array
        U0,                 // Float array
        UV0,                // FloatVector2 array
        UV1,                // FloatVector2 array
        UV2,                // FloatVector2 array
        UV3,                // FloatVector2 array
        UVW0,               // FloatVector3 array
        UVW1,               // FloatVector3 array
        BoneWeights,        // Structured array (float4 per vertex: weights[0..3])
        BoneIndices,        // Structured array (uint4 per vertex: bone indices[0..3])
    };

    //------------------------------------------------------------------------------------------------
    struct GfxResourceAllocation
    {
        Gem::TGemPtr<XGfxBuffer> pBuffer;
        uint64_t Offset = 0;
        uint64_t Size = 0;
        uint64_t AllocationKey = 0;     // Opaque key for suballocator deallocation
    };

    //------------------------------------------------------------------------------------------------
    // Primitive topology for mesh data.  TriangleList is the standard case
    // (3 verts per triangle, requires position / normal vertex buffers).
    // PatchList4CP marks a "procedural" mesh: no vertex buffers, the
    // engine emits DrawInstanced(VertexCount, 1, 0, 0) with
    // 4-control-point patch list topology and the VS reconstructs the
    // mesh from SV_VertexID.  Used by tessellated displacement materials
    // and by any future SV_VertexID-driven mesh (instanced grids,
    // particle expansion).  Values are stored in .cpkg files.
    enum class GfxPrimitiveTopology : uint32_t
    {
        TriangleList = 0,
        PatchList4CP = 1,
    };

    //------------------------------------------------------------------------------------------------
    struct
    XGfxMeshData : public XObject
    {
        GEM_INTERFACE_DECLARE(XGfxMeshData, 0x7EBC2A5A40CC96D3);

        GEMMETHOD_(uint32_t, GetNumMaterialGroups)() = 0;
        GEMMETHOD_(GfxResourceAllocation *, GetVertexBuffer)(uint32_t materialIndex, GfxVertexBufferType type) = 0;
        GEMMETHOD_(XGfxMaterial *, GetMaterial)(uint32_t materialIndex) = 0;

        // Topology shared by all groups of this mesh.  Default constructed
        // mesh data is TriangleList for backward compatibility.
        GEMMETHOD_(GfxPrimitiveTopology, GetTopology)() = 0;

        // Total vertex / control-point count across all groups.  For a
        // procedural mesh this is what the engine passes to DrawInstanced;
        // for a triangle-list mesh it is the sum of per-group VertexCounts.
        GEMMETHOD_(uint32_t, GetTotalVertexCount)() = 0;

        // Mesh-local axis-aligned bounding box, in the same coordinate
        // space as the mesh's vertex positions.  Computed at
        // CreateMeshData time by walking any supplied position streams;
        // an XMeshInstance applies its node's global matrix to obtain
        // the world-space AABB.
        //
        // For displaced meshes the engine grows the pre-displacement
        // bounds outward symmetrically in all three axes by the
        // material's worst-case displacement magnitude, so cull and
        // shadow-frustum callers see the displaced geometry envelope
        // without needing to reason about displacement themselves.
        //
        // Returns an empty AABB when no group supplied positions.
        GEMMETHOD_(Canvas::Math::AABB, GetLocalBounds)() = 0;
    };

    //------------------------------------------------------------------------------------------------
    // One material partition of a mesh. Positions/Normals are required;
    // UV0/Tangents are optional and may be null. pMaterial is optional; when
    // null the backend renders the group with a default/untextured material.
    //
    // All vertex arrays must be VertexCount entries long. Topology is an
    // implicit triangle list; no index buffer in this layout.
    struct MeshDataGroupDesc
    {
        uint32_t                        VertexCount   = 0;
        const Canvas::Math::FloatVector4 *pPositions  = nullptr;   // required, W=1
        const Canvas::Math::FloatVector4 *pNormals    = nullptr;   // required, W=0
        const Canvas::Math::FloatVector2 *pUV0        = nullptr;   // optional
        const Canvas::Math::FloatVector4 *pTangents   = nullptr;   // optional, xyz=T, w=bitangent sign
        XGfxMaterial                    *pMaterial    = nullptr;   // optional
        const Canvas::Math::UIntVector4  *pBoneIndices = nullptr;  // optional, one per vertex
        const Canvas::Math::FloatVector4 *pBoneWeights = nullptr;  // optional, one per vertex
    };

    //------------------------------------------------------------------------------------------------
    struct MeshDataDesc
    {
        const MeshDataGroupDesc        *pGroups       = nullptr;
        uint32_t                        GroupCount    = 0;
        const char                     *pName         = nullptr;

        // Topology for all groups of this mesh.  Patch topologies feed the
        // displaced-mesh pipeline when paired with a displacement-equipped
        // material; the engine generates draws from these groups' position
        // and UV0 streams.
        GfxPrimitiveTopology            Topology      = GfxPrimitiveTopology::TriangleList;

        // Optional explicit local-space AABB.  When non-empty this
        // overrides the engine's auto-computation from group positions
        // and becomes the mesh's stored bounds verbatim.  Intended for
        // meshes whose drawn geometry covers a known extent that is
        // not fully described by any CPU position buffer (e.g. a patch
        // grid whose CPs sit at corner samples but whose interior is
        // generated by tessellation).
        //
        // For displaced meshes supply the pre-displacement CP envelope;
        // GetLocalBounds inflates outward by the paired material's
        // displacement magnitude automatically.
        Canvas::Math::AABB              LocalBounds;
    };

    //------------------------------------------------------------------------------------------------
    // Buffer resource
    struct XGfxBuffer : public XObject
    {
        GEM_INTERFACE_DECLARE(XGfxBuffer, 0xA1DF297C8FA4CF13);
    };

    //------------------------------------------------------------------------------------------------
    enum class NativeWindowKind : uint32_t
    {
        Win32,
    };

    //------------------------------------------------------------------------------------------------
    // Platform-neutral description of an OS window, passed to XGfxDevice::CreateSwapChain.
    // Kind selects the active union member. Handles are the platform's own types stored untyped;
    // only the backend matching Kind casts them back.
    struct NativeWindow
    {
        NativeWindowKind Kind;
        union
        {
            struct
            {
                void *hWnd;     // HWND
            } Win32;
        };
    };

    //------------------------------------------------------------------------------------------------
    struct XGfxSwapChain : public XObject
    {
        GEM_INTERFACE_DECLARE(XGfxSwapChain, 0x1DEDFC0646129850);

        GEMMETHOD(GetSurface)(XGfxSurface **ppSurface) = 0;
        GEMMETHOD(WaitForLastPresent)() = 0;

        // Resizes the swap-chain back buffers to the given pixel dimensions
        // (typically the window client size after a resize or fullscreen
        // toggle).  A no-op when the size is  unchanged or either dimension is zero.
        GEMMETHOD(ResizeBuffers)(uint32_t width, uint32_t height) = 0;
    };

    //------------------------------------------------------------------------------------------------
    // UI draw lists.  A draw list holds the primitives that draw a UI graph, in draw order.  Its
    // rectangles are in pixels of the render target, with the origin at its top-left corner and y
    // increasing downward.  Its colors are RGBA with straight (not premultiplied) alpha.

    struct GfxUIRect
    {
        float Left;
        float Top;
        float Right;
        float Bottom;
    };

    enum class GfxUIPrimitiveType : uint32_t
    {
        Box,
        GlyphRun,
    };

    // One edge of a box's border: its width, in pixels, and its color
    struct GfxUIBorderEdge
    {
        float   Width = 0.0f;
        UIColor Color;
    };

    // The radius of each corner of a box, in pixels
    struct GfxUICornerRadii
    {
        float TopLeft     = 0.0f;
        float TopRight    = 0.0f;
        float BottomRight = 0.0f;
        float BottomLeft  = 0.0f;
    };

    // A rectangle with rounded corners, filled with a color, with a border drawn inside it over
    // the fill, anti-aliased.  A border edge's inner side lies its width inside the edge, and its
    // corners' inner curves have each corner's radius less the widths of the edges they join, so
    // a corner between edges of different widths tapers from one to the other.  Around a rounded
    // corner, the border's color blends from one edge's color to the other's; the blend narrows
    // with the radius, to the line from the outer to the inner corner of a square corner, and an
    // edge with no width gives a corner none of its color.  A negative, infinite, or NaN width or
    // radius counts as 0, and when the radii of two corners of a side add up to more than the
    // side, every radius is scaled down by the same factor until they fit.
    struct GfxUIBox
    {
        GfxUIRect        Rect = {};
        UIColor          FillColor;
        GfxUIBorderEdge  LeftBorder;
        GfxUIBorderEdge  TopBorder;
        GfxUIBorderEdge  RightBorder;
        GfxUIBorderEdge  BottomBorder;
        GfxUICornerRadii CornerRadii;
    };

    // One glyph quad: the rectangle it draws, the rectangle of its atlas page it samples, in
    // texture coordinates, and its color.
    struct GfxUIGlyph
    {
        GfxUIRect Rect;
        GfxUIRect AtlasRect;
        UIColor   Color;
    };

    // GlyphCount glyphs of the draw list, from FirstGlyph, drawn from one atlas page: a surface of
    // signed distance field glyphs in R8_UNorm, where 0.5 is the glyph's edge.
    struct GfxUIGlyphRun
    {
        XGfxSurface *pAtlasPage;
        uint32_t     FirstGlyph;
        uint32_t     GlyphCount;
    };

    struct GfxUIPrimitive
    {
        GfxUIPrimitiveType Type;
        uint32_t           Index;       // Into the draw list's boxes or glyph runs, by Type
        GfxUIRect          ClipRect;    // The primitive draws only inside it
        float              Opacity;     // Multiplies the alpha of the primitive's colors
    };

    // Pixels written to a rectangle of a surface before the draw list's primitives draw, such as
    // the glyphs added to an atlas page.  RowPitch is the byte distance between rows of pData; in
    // a block-compressed format, a row is a row of blocks.  pData is read no further than the
    // last row's pixels.
    struct GfxUISurfaceWrite
    {
        XGfxSurface *pSurface;
        uint32_t     X;
        uint32_t     Y;
        uint32_t     Width;
        uint32_t     Height;
        uint32_t     RowPitch;
        const void  *pData;
    };

    // A draw list's primitives draw into pTarget, the surface whose pixels its rectangles are in.
    struct GfxUIDrawList
    {
        XGfxSurface             *pTarget        = nullptr;
        const GfxUIPrimitive    *pPrimitives    = nullptr;
        uint32_t                 PrimitiveCount = 0;
        const GfxUIBox          *pBoxes         = nullptr;
        uint32_t                 BoxCount       = 0;
        const GfxUIGlyphRun     *pGlyphRuns     = nullptr;
        uint32_t                 GlyphRunCount  = 0;
        const GfxUIGlyph        *pGlyphs        = nullptr;
        uint32_t                 GlyphCount     = 0;
        const GfxUISurfaceWrite *pSurfaceWrites = nullptr;
        uint32_t                 SurfaceWriteCount = 0;
    };

    //------------------------------------------------------------------------------------------------
    // Frame descriptions.  A frame description is plain data describing one frame: its views, in
    // the order they draw, and what each draws.  It describes a frame completely, so the render
    // queue needs no scene graph, camera, or light objects to draw it.  Matrices use row vectors.

    // A rectangle of a surface, in whole pixels, with the origin at the surface's top-left
    // corner and y increasing downward.  Right and Bottom are one past the last column and row.
    struct GfxRect
    {
        uint32_t Left   = 0;
        uint32_t Top    = 0;
        uint32_t Right  = 0;
        uint32_t Bottom = 0;
    };

    // A view: a single-sampled surface created with GfxSurfaceFlags::RenderTarget, in a format
    // that supports blending, and the rectangle of it that the view draws into.  The default
    // rectangle, all zeros, is the whole target; any other rectangle holds at least one pixel.
    struct GfxViewDesc
    {
        XGfxSurface *pTarget = nullptr;
        GfxRect      Rect;
    };

    enum class GfxMeshItemFlags : uint32_t
    {
        None       = 0,
        ShadowsOnly = 1 << 0,   // Only casts the shadows its lights list, drawing nothing in its world's view
    };
    CANVAS_ENUM_FLAG_OPERATORS(GfxMeshItemFlags)

    // One draw of one material group of a mesh.  World places the mesh in world space; Bounds
    // are the draw's world-space bounds.  A skinned mesh's palette holds one matrix per bone of
    // its skin, mapping bind-pose geometry space to world space for the current pose; a mesh
    // without one draws unskinned.  An item with GfxMeshItemFlags::ShadowsOnly only casts
    // shadows, for the lights that list it as a shadow caster.
    struct GfxMeshItem
    {
        XGfxMeshData                *pMeshData     = nullptr;
        GfxMeshItemFlags             Flags         = GfxMeshItemFlags::None;
        uint32_t                     MaterialGroup = 0;
        Math::FloatMatrix4x4         World         = {};
        Math::AABB                   Bounds;
        const Math::FloatMatrix4x4  *pSkinPalette  = nullptr;
        uint32_t                     SkinBoneCount = 0;
    };

    // One light.  Position is used by point and spot lights, and Direction, the unit vector the
    // light travels along, by directional and spot lights, both in world space.  Range, the
    // attenuation coefficients, and the spot angles, full cone angles in radians, mean what they
    // do on XLight.  Of its flags, only LightFlags::CastsShadows applies: such a light casts the
    // shadows of ShadowCasterCount mesh items, listed in its world description's pShadowCasters
    // from FirstShadowCaster.
    struct GfxLightItem
    {
        LightType           Type                  = LightType::Point;
        LightFlags          Flags                 = LightFlags::None;
        Math::FloatVector4  Color                 = { 1.0f, 1.0f, 1.0f, 1.0f };
        float               Intensity             = 1.0f;
        Math::FloatVector4  Position              = { 0.0f, 0.0f, 0.0f, 1.0f };
        Math::FloatVector4  Direction             = { 1.0f, 0.0f, 0.0f, 0.0f };
        float               Range                 = 0.0f;
        float               AttenuationConstant   = 1.0f;
        float               AttenuationLinear     = 0.0f;
        float               AttenuationQuadratic  = 0.0f;
        float               SpotInnerAngle        = 0.0f;
        float               SpotOuterAngle        = 0.0f;
        uint32_t            ShadowResolution      = 0;
        float               ShadowConstantBias    = 0.0f;
        float               ShadowSlopeScaleBias  = 0.0f;
        float               ShadowNormalOffset    = 0.0f;
        uint32_t            FirstShadowCaster     = 0;
        uint32_t            ShadowCasterCount     = 0;
    };

    enum class GfxWorldFlags : uint32_t
    {
        None      = 0,
        Wireframe = 1 << 0,     // Draw the world's geometry as wireframe
    };
    CANVAS_ENUM_FLAG_OPERATORS(GfxWorldFlags)

    // A world's scene graph as one camera sees it, drawn into a view.  View and Projection are
    // the camera's matrices, with the projection's aspect ratio taken from the view's rectangle;
    // FovAngle is its vertical field of view in radians, and ExposureStops its exposure.  The
    // world's lights light only its own mesh items.  pShadowCasters holds indices into
    // pMeshItems, and ShadowBounds is the world-space region whose shadows the view shows.
    struct GfxWorldDesc
    {
        Math::FloatMatrix4x4  View              = {};
        Math::FloatMatrix4x4  Projection        = {};
        float                 FovAngle          = 0.0f;
        float                 ExposureStops     = 0.0f;
        GfxBackgroundDesc     Background;
        GfxWorldFlags         Flags             = GfxWorldFlags::None;
        const GfxMeshItem    *pMeshItems        = nullptr;
        uint32_t              MeshItemCount     = 0;
        const GfxLightItem   *pLightItems       = nullptr;
        uint32_t              LightItemCount    = 0;
        const uint32_t       *pShadowCasters    = nullptr;
        uint32_t              ShadowCasterCount = 0;
        Math::AABB            ShadowBounds;
    };

    enum class GfxViewContentType : uint32_t
    {
        World,
        UIDrawList,
    };

    // One thing a view draws: a world description or a UI draw list of the frame description
    struct GfxViewContent
    {
        GfxViewContentType Type;
        uint32_t           Index;       // Into the frame's worlds or UI draw lists, by Type
    };

    // A view of a frame, and what it draws, in order.  A world draws every pixel of the view's
    // rectangle, and a UI draw list blends over what is beneath it.
    struct GfxFrameView
    {
        GfxViewDesc           View;
        const GfxViewContent *pContents    = nullptr;
        uint32_t              ContentCount = 0;
    };

    // A frame: its views, in the order they draw, and the world descriptions and UI draw lists
    // its views draw.  A view sees what the views before it drew into the surfaces it samples.
    struct GfxFrameDesc
    {
        const GfxFrameView  *pViews          = nullptr;
        uint32_t             ViewCount       = 0;
        const GfxWorldDesc  *pWorlds         = nullptr;
        uint32_t             WorldCount      = 0;
        const GfxUIDrawList *pUIDrawLists    = nullptr;
        uint32_t             UIDrawListCount = 0;
    };

    //------------------------------------------------------------------------------------------------
    // Render queue - submits and executes rendering work.
    //------------------------------------------------------------------------------------------------
    struct XGfxRenderQueue : public XObject
    {
        GEM_INTERFACE_DECLARE(XGfxRenderQueue, 0x8B928B9D5AD548AB);

        GEMMETHOD(FlushAndPresent)(XGfxSwapChain *pSwapChain) = 0;

        // Records the frame and submits it to the GPU.  The frame description is valid for the
        // call: the queue copies what it keeps, and holds the device resources it refers to until
        // the GPU has finished with them.  Records nothing, and returns BadPointer when an array
        // with a nonzero count is nullptr or a mesh item has a bone count and no skin palette, or
        // InvalidArg when a view's target is not a view's surface as GfxViewDesc describes it,
        // its rectangle holds no pixels or extends past its target, a content's index lies
        // outside the frame's worlds or draw lists, a mesh item has no mesh data, names a
        // material group outside it, or has a skin palette short of a bone index of the group's
        // vertices, a light's shadow casters lie outside its world's, a shadow caster's index
        // lies outside its world's mesh items, or a UI draw list fails the checks of
        // SubmitUIDrawList or has primitives and a target other than its view's.  Returns
        // Unavailable between BeginFrame and EndFrame.  A frame that fails while recording, such
        // as for want of memory, also records nothing, its draw lists' surface writes included.
        GEMMETHOD(ExecuteFrame)(const GfxFrameDesc &frame) = 0;

        // Presents the swap chain, showing what the frames before it drew into its back buffer.
        GEMMETHOD(Present)(XGfxSwapChain *pSwapChain) = 0;

        // Frame rendering
        GEMMETHOD(BeginFrame)(XGfxSwapChain *pSwapChain) = 0;
        GEMMETHOD(EndFrame)() = 0;

        // Scene graph submission
        GEMMETHOD(SubmitForRender)(XSceneNode *pNode) = 0;

        // Copies drawList, writes its surface writes, and at EndFrame draws its primitives in
        // order over the frame and the draw lists submitted before it, blending in premultiplied
        // alpha.  A glyph run with no glyphs draws nothing.  Submits nothing, and returns
        // BadPointer when an array with a nonzero count is nullptr, or InvalidArg when the draw
        // list has primitives and its target is not a surface the queue can draw into, a
        // primitive's index or a glyph run's glyphs lie outside the draw list, a glyph run or
        // surface write has no surface, a surface write has no pixels or area, its rectangle
        // lies partly outside its surface, or its RowPitch is less than one row of its pixels or
        // blocks.
        GEMMETHOD(SubmitUIDrawList)(const GfxUIDrawList &drawList) = 0;
        GEMMETHOD_(void, SetActiveCamera)(XCamera *pCamera) = 0;

        // Per-frame light visibility allowlist.  Once called, SubmitLight
        // accepts only XLight pointers present in the supplied array
        // and silently drops every other call; the engine still
        // applies its own per-frame light cap on top.  count == 0 is a
        // valid "drop every light this frame" state -- the filter is
        // installed even when the array is empty, so a scene with no
        // visible lights does not accidentally pass unculled lights
        // through.
        //
        // Callers that never call SetVisibleLights see the no-filter
        // default: SubmitLight accepts every call up to the engine cap
        // in submission order.
        //
        // The render queue takes no reference on the supplied lights;
        // pointers are observer references valid for the current frame
        // only (typically the scene graph holds the strong refs).  The
        // filter is auto-cleared at EndFrame back to the no-filter
        // state, so the next frame's defaults apply automatically.
        //
        // Pointer comparison is by raw XLight*.  Two light objects with
        // identical state but different addresses are distinct here.
        //
        // Returns OutOfMemory when the filter cannot be stored; the filter
        // is then installed and empty, so it drops every light.
        GEMMETHOD(SetVisibleLights)(XLight* const* ppLights, size_t count) = 0;

        // Set the scene background used by the composite pass to fill
        // pixels with no geometry.  Pass nullptr to clear back to opaque
        // black with no skybox.  The render queue takes its own strong
        // references to any surfaces referenced by the desc (sky cubes)
        // for the life of the binding.  XWorld::SubmitRenderables
        // forwards the scene's background here at the start of each
        // submission so apps only set background once on the scene.
        GEMMETHOD_(void, SetBackground)(const GfxBackgroundDesc *pDesc) = 0;

        // Debug: force the geometry pass to render as wireframe. UI / composite
        // passes are unaffected. Default false. The PSO variant is created
        // lazily on first enable so the cost is zero until used.
        GEMMETHOD_(void, SetGeometryWireframe)(bool wireframe) = 0;
        GEMMETHOD_(bool, GetGeometryWireframe)() const = 0;

        // Finalize a one-shot texture upload by scheduling a direct-queue
        // barrier that transitions the surface from LAYOUT_COMMON to
        // LAYOUT_SHADER_RESOURCE. Use after XGfxDevice::UploadTextureRegion
        // for textures that will be sampled as static SRVs (e.g. terrain
        // heightmaps, material atlases). The render queue stamps the surface
        // with a fence token so DATA_STATIC consumers can wait for the
        // transition to fully retire before binding the descriptor. Calling
        // this on a surface that is not in LAYOUT_COMMON is a no-op.
        GEMMETHOD(FinalizeUploadAsShaderResource)(XGfxSurface *pSurface) = 0;
    };

    enum class GfxSurfaceFlags : uint32_t
    {
        None = 0,
        RenderTarget = 1 << 0,
        DepthStencil = 1 << 1,
        ShaderResource = 1 << 2,
        UnorderedAccess = 1 << 3,
        CpuReadback = 1 << 4,
        CpuUpload = 1 << 5,
    };
    CANVAS_ENUM_FLAG_OPERATORS(GfxSurfaceFlags)

    enum class GfxSurfaceDimension : uint32_t
    {
        Dimension1D = 0,
        Dimension2D = 1,
        Dimension3D = 2,
        DimensionCube = 3,
    };

    struct GfxSurfaceDesc
    {
        GfxFormat Format;
        GfxSurfaceDimension Dimension;
        GfxSurfaceFlags Flags;
        uint32_t Width;
        uint32_t Height;
        uint32_t Depth;
        uint32_t ArraySize;
        uint32_t MipLevels;

        GfxSurfaceDesc()
            : Format(GfxFormat::Unknown)
            , Dimension(GfxSurfaceDimension::Dimension2D)
            , Flags(GfxSurfaceFlags::None)
            , Width(0)
            , Height(0)
            , Depth(1)
            , ArraySize(1)
            , MipLevels(1)
        {
        }

        static GfxSurfaceDesc SurfaceDesc1D(GfxFormat format, uint32_t width, GfxSurfaceFlags flags, uint32_t mipLevels = 1)
        {
            GfxSurfaceDesc desc;
            desc.Format = format;
            desc.Dimension = GfxSurfaceDimension::Dimension1D;
            desc.Flags = flags;
            desc.Width = width;
            desc.MipLevels = mipLevels;
            return desc;
        }   

        static GfxSurfaceDesc SurfaceDesc2D(GfxFormat format, uint32_t width, uint32_t height, GfxSurfaceFlags flags, uint32_t mipLevels = 1)
        {
            GfxSurfaceDesc desc;
            desc.Format = format;
            desc.Dimension = GfxSurfaceDimension::Dimension2D;
            desc.Flags = flags;
            desc.Width = width;
            desc.Height = height;
            desc.MipLevels = mipLevels;
            return desc;
        }

        static GfxSurfaceDesc SurfaceDesc3D(GfxFormat format, uint32_t width, uint32_t height, uint32_t depth, GfxSurfaceFlags flags, uint32_t mipLevels = 1)
        {
            GfxSurfaceDesc desc;
            desc.Format = format;
            desc.Dimension = GfxSurfaceDimension::Dimension3D;
            desc.Flags = flags;
            desc.Width = width;
            desc.Height = height;
            desc.Depth = depth;
            desc.MipLevels = mipLevels;
            return desc;
        }

        static GfxSurfaceDesc SurfaceDescCube(GfxFormat format, uint32_t size, uint32_t arraySize, GfxSurfaceFlags flags, uint32_t mipLevels = 1)
        {
            GfxSurfaceDesc desc;
            desc.Format = format;
            desc.Dimension = GfxSurfaceDimension::DimensionCube;
            desc.Flags = flags;
            desc.Width = size;
            desc.Height = size;
            desc.ArraySize = arraySize;
            desc.MipLevels = mipLevels;
            return desc;
        }   
    };

    //------------------------------------------------------------------------------------------------
    // A texture, render target, or depth buffer
    struct XGfxSurface : public XObject
    {
        GEM_INTERFACE_DECLARE(XGfxSurface, 0x73AF29A8E1A8CFCB);

        // The surface's description, read as a whole: the description it was created with, or
        // for a swap chain's surface, its format, GfxSurfaceFlags::RenderTarget, and the size of
        // its back buffers, which a resize changes.
        GEMMETHOD_(GfxSurfaceDesc, GetDesc)() = 0;
    };

    //------------------------------------------------------------------------------------------------
    // Verbosity threshold for a backend's debug / validation layer, ordered from
    // least to most verbose.  A given level reports messages of that severity and
    // all more-severe ones; e.g. Warning reports Warning/Error/Corruption and
    // suppresses Info/Verbose.  This is independent of the Canvas log level - it
    // caps how much the underlying graphics debug layer emits in the first place.
    // Backends without a debug layer treat SetDebugMessageSeverity as a no-op.
    enum class GfxDebugSeverity : uint32_t
    {
        Off,         // suppress all debug-layer messages
        Corruption,  // report corruption only (most severe)
        Error,       // report error and above
        Warning,     // report warning and above (default)
        Info,        // report info and above
        Verbose,     // report everything the debug layer emits
    };

    //------------------------------------------------------------------------------------------------
    // Interface to a graphics device.  The objects a device creates, its render queue included,
    // refer to it weakly, so the app releases the device after every one of them.
    struct XGfxDevice : public XObject
    {
        GEM_INTERFACE_DECLARE(XGfxDevice, 0x40F25F93BBC6F6E1);

        // The device's render queue, which it creates with itself.
        GEMMETHOD_(XGfxRenderQueue *, GetRenderQueue)() = 0;

        // Creates a swap chain for window, presented through the device's render queue.
        // Returns InvalidArg when window is not a window of this backend's platform.
        GEMMETHOD(CreateSwapChain)(const NativeWindow &window, bool Windowed, XGfxSwapChain **ppSwapChain, GfxFormat Format, uint32_t NumBuffers) = 0;
        GEMMETHOD(CreateMaterial)(XGfxMaterial **ppMaterial) = 0;
        GEMMETHOD(CreateSurface)(const GfxSurfaceDesc &desc, XGfxSurface **ppSurface) = 0;
        GEMMETHOD(CreateBuffer)(uint64_t sizeInBytes, GfxMemoryUsage memoryUsage, XGfxBuffer **ppBuffer) = 0;

        // Primary mesh-data factory: multi-group, supports UV0 / tangents /
        // per-group materials. Group count >= 1.
        GEMMETHOD(CreateMeshData)(const MeshDataDesc &desc, XGfxMeshData **ppMesh) = 0;

        // Debug mesh-data factory: single-group TriangleList wrapper for
        // ad-hoc debug geometry.  Positions / normals are required;
        // VertexCount must be a multiple of 3.
        GEMMETHOD(CreateDebugMeshData)(
            uint32_t vertexCount,
            const Canvas::Math::FloatVector4 *positions,
            const Canvas::Math::FloatVector4 *normals,
            XGfxMeshData **ppMesh,
            const char* name = nullptr) = 0;

        // Convenience wrapper around the descriptor-form CreateMeshData for the
        // common single-group, position+normal-only case. Non-virtual; calls
        // through to the primary virtual.
        Gem::Result CreateMeshData(
            uint32_t vertexCount,
            const Canvas::Math::FloatVector4 *positions,
            const Canvas::Math::FloatVector4 *normals,
            XGfxMeshData **ppMesh,
            const char *name = nullptr)
        {
            MeshDataGroupDesc group;
            group.VertexCount = vertexCount;
            group.pPositions  = positions;
            group.pNormals    = normals;

            MeshDataDesc desc;
            desc.pGroups    = &group;
            desc.GroupCount = 1;
            desc.pName      = name;
            return CreateMeshData(desc, ppMesh);
        }

        // Allocate a GPU buffer and optionally upload initial data.
        // If `inOut` already holds a buffer, it is retired to the pool for future reuse.
        // pInitialData may be null to allocate without uploading.
        GEMMETHOD(AllocateStructuredBuffer)(uint32_t elementCount, uint32_t elementStride, const void* pInitialData, XGfxRenderQueue* pRQ, GfxResourceAllocation& inOut) = 0;

        // Force any pending uploads (mesh data, vertex buffers) staged via this
        // device to be submitted to the GPU now.  Uploads run asynchronously on a
        // dedicated copy queue and are normally consumed when the next render
        // submit gates on them; this entry point lets callers publish them
        // eagerly (e.g., at scene-load time, before the first frame).
        GEMMETHOD(FlushUploads)() = 0;

        // Upload CPU data into a sub-region of a single subresource of a GPU
        // surface via a staging copy on the device's copy queue.  Safe to call
        // before the first BeginFrame; the next render submit gates on the
        // copy fence.  subresourceIndex selects the destination subresource
        // (for cube/array textures: arraySlice * MipLevels + mipSlice; cube
        // face order is posX=0, negX=1, posY=2, negY=3, posZ=4, negZ=5).
        GEMMETHOD(UploadTextureRegion)(
            XGfxSurface *pDstSurface,
            uint32_t subresourceIndex,
            uint32_t dstX, uint32_t dstY,
            uint32_t width, uint32_t height,
            const void *pData,
            uint32_t srcRowPitch) = 0;

        // Cap the verbosity of the backend's debug / validation layer (see
        // GfxDebugSeverity).  Best-effort: a no-op on backends with no debug
        // layer or in builds where one is not active.  May be called any time
        // after device creation.
        GEMMETHOD_(void, SetDebugMessageSeverity)(GfxDebugSeverity maxSeverity) = 0;

        GEMMETHOD_(uint64_t, GetMeshBoundsGeneration)() const = 0;
    };
}

#ifdef _MSC_VER
#pragma warning(pop)
#endif
