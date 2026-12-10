//================================================================================================
// Context
//================================================================================================

#pragma once

#include "CanvasGfx12.h"
#include "GpuTask.h"
#include "HlslTypes.h"
#include "CommandAllocatorPool.h"
#include "ResourceManager.h"
#include "UploadRing.h"
#include "DescriptorRing.h"

#ifdef _MSC_VER
#pragma warning(push)
// 4324: 'CRenderQueue12': structure padded due to alignment specifier. Triggered
// by std::vector<DisplacedDrawDesc> embedding a FloatMatrix4x4 (alignas(16)).
#pragma warning(disable: 4324)
#endif

// Forward declarations
class CSurface12;
class CSwapChain12;
class CBuffer12;

// Private representation of one displaced patch-grid draw queued by
// CRenderQueue12::DrawMesh and drawn after the world's other mesh items.
// Carries the GPU resources, the per-tile world transform applied to
// CP positions, and the displacement decode scalars.  CP data (positions
// and UVs) is sourced from the mesh's vertex buffers and bound at draw
// time as StructuredBuffer SRVs.  Engine-internal only.
struct DisplacedDrawDesc
{
    Canvas::XGfxSurface         *pDisplacementMap = nullptr;
    Canvas::XGfxSurface         *pAlbedo          = nullptr;
    Canvas::XGfxSurface         *pAOMap           = nullptr;
    Canvas::XGfxSurface         *pRoughnessMap    = nullptr;
    CBuffer12                   *pPositions       = nullptr;
    CBuffer12                   *pUV0s            = nullptr;
    CBuffer12                   *pNormals         = nullptr;
    uint32_t                     CPVertexCount    = 0;
    Canvas::Math::FloatMatrix4x4 World;
    float                        MapScale         = 0.0f;
    float                        MapBias          = 0.0f;
};

// The view a world or UI draw list draws into: its target, the target's render-target view and
// format, and the view's rectangle of the target, in pixels.
struct ViewTarget
{
    CSurface12                  *pTarget = nullptr;
    D3D12_CPU_DESCRIPTOR_HANDLE  RTV     = {};
    DXGI_FORMAT                  Format  = DXGI_FORMAT_UNKNOWN;
    UINT                         Left    = 0;
    UINT                         Top     = 0;
    UINT                         Width   = 0;
    UINT                         Height  = 0;
};

// Enable resource usage validation diagnostics (conflict detection, write exclusivity checking)
// Set to 0 to disable for production builds with minimal overhead
#define CANVAS_RESOURCE_USAGE_DIAGNOSTICS 0

//------------------------------------------------------------------------------------------------
// Resource Usage Declaration System
//
// GPU operations declare their resource usage to enable:
// 1. Automatic barrier insertion based on resource transitions
// 2. Hazard detection (e.g., concurrent writes to same resource)
// 3. Proper synchronization point insertion
// 4. Elimination of manual barrier management
//
// Usage pattern: Caller declares required state at START of GPU work.
// RenderQueue automatically generates barriers for state transitions.
//================================----------------------------------------------------------------

// Texture usage declaration with layout, access, and sync requirements
// NOTE: Access type determines read/write semantics - no separate UsageType enum
struct TextureUsage
{
    CSurface12* pSurface = nullptr;
    
    // Layout state during this task's execution
    D3D12_BARRIER_LAYOUT RequiredLayout = D3D12_BARRIER_LAYOUT_COMMON;
    
    // GPU sync/access needed for this usage - this is the source of truth for what operation is happening
    D3D12_BARRIER_SYNC SyncForUsage = D3D12_BARRIER_SYNC_NONE;
    D3D12_BARRIER_ACCESS AccessForUsage = D3D12_BARRIER_ACCESS_NO_ACCESS;
    
    // Granularity control
    UINT Subresources = 0xFFFFFFFF;  // All subresources by default
    D3D12_TEXTURE_BARRIER_FLAGS Flags = D3D12_TEXTURE_BARRIER_FLAG_NONE;
    
    // Validation helpers - infer from D3D12_BARRIER_ACCESS
    bool IsValid() const { return pSurface != nullptr && AccessForUsage != D3D12_BARRIER_ACCESS_NO_ACCESS; }
    bool IsWriteUsage() const
    {
        // Check for any write access bits
        return (AccessForUsage & (D3D12_BARRIER_ACCESS_RENDER_TARGET | 
                                  D3D12_BARRIER_ACCESS_DEPTH_STENCIL_WRITE |
                                  D3D12_BARRIER_ACCESS_UNORDERED_ACCESS |
                                  D3D12_BARRIER_ACCESS_COPY_DEST)) != 0;
    }
    bool IsReadUsage() const
    {
        // Check for any read access bits
        return (AccessForUsage & (D3D12_BARRIER_ACCESS_SHADER_RESOURCE |
                                  D3D12_BARRIER_ACCESS_DEPTH_STENCIL_READ |
                                  D3D12_BARRIER_ACCESS_COPY_SOURCE |
                                  D3D12_BARRIER_ACCESS_RESOLVE_SOURCE |
                                  D3D12_BARRIER_ACCESS_INDEX_BUFFER |
                                  D3D12_BARRIER_ACCESS_VERTEX_BUFFER |
                                  D3D12_BARRIER_ACCESS_CONSTANT_BUFFER)) != 0;
    }
};

// Buffer usage declaration with access and sync requirements
// NOTE: Access type determines read/write semantics - no separate UsageType enum
struct BufferUsage
{
    CBuffer12* pBuffer = nullptr;
    
    // GPU sync/access needed for this usage - this is the source of truth for what operation is happening
    D3D12_BARRIER_SYNC SyncForUsage = D3D12_BARRIER_SYNC_NONE;
    D3D12_BARRIER_ACCESS AccessForUsage = D3D12_BARRIER_ACCESS_NO_ACCESS;
    
    // Granularity control
    UINT64 Offset = 0;
    UINT64 Size = UINT64_MAX;  // Whole resource by default
    
    // Validation helpers - infer from D3D12_BARRIER_ACCESS
    bool IsValid() const { return pBuffer != nullptr && AccessForUsage != D3D12_BARRIER_ACCESS_NO_ACCESS; }
    bool IsWriteUsage() const
    {
        // Check for any write access bits
        return (AccessForUsage & (D3D12_BARRIER_ACCESS_UNORDERED_ACCESS |
                                  D3D12_BARRIER_ACCESS_COPY_DEST)) != 0;
    }
    bool IsReadUsage() const
    {
        // Check for any read access bits
        return (AccessForUsage & (D3D12_BARRIER_ACCESS_SHADER_RESOURCE |
                                  D3D12_BARRIER_ACCESS_COPY_SOURCE |
                                  D3D12_BARRIER_ACCESS_RESOLVE_SOURCE |
                                  D3D12_BARRIER_ACCESS_INDEX_BUFFER |
                                  D3D12_BARRIER_ACCESS_VERTEX_BUFFER |
                                  D3D12_BARRIER_ACCESS_CONSTANT_BUFFER)) != 0;
    }
};

// Container for all resource usages declared by a task
// Enables validation and automatic barrier generation
struct ResourceUsages
{
    std::vector<TextureUsage> TextureUsages;
    std::vector<BufferUsage> BufferUsages;
    
    // Convenience methods
    void AddTextureUsage(const TextureUsage& usage) { TextureUsages.push_back(usage); }
    void AddBufferUsage(const BufferUsage& usage) { BufferUsages.push_back(usage); }
    
    bool HasAnyUsage() const { return !TextureUsages.empty() || !BufferUsages.empty(); }
    
    // Validation: check for concurrent writes within this single task's declared resources
    // This checks if the task itself declares conflicting accesses (e.g., writing to same
    // texture with incompatible layouts), which would be an error in task declaration
    bool IsValidNoWriteConflicts() const
    {
        // Check for duplicate write accesses in textures
        for (size_t i = 0; i < TextureUsages.size(); ++i)
        {
            if (!TextureUsages[i].IsWriteUsage())
                continue;
            for (size_t j = i + 1; j < TextureUsages.size(); ++j)
            {
                if (!TextureUsages[j].IsWriteUsage())
                    continue;
                // Two write accesses to same resource = error
                if (TextureUsages[i].pSurface == TextureUsages[j].pSurface)
                {
                    // Same resource but different subresources might be OK
                    // (though it's usually a mistake). For now, allow different subresources.
                    if (TextureUsages[i].Subresources == TextureUsages[j].Subresources ||
                        TextureUsages[i].Subresources == 0xFFFFFFFF || 
                        TextureUsages[j].Subresources == 0xFFFFFFFF)
                    {
                        return false;  // Conflict!
                    }
                }
            }
        }
        
        // Check for duplicate write accesses in buffers
        for (size_t i = 0; i < BufferUsages.size(); ++i)
        {
            if (!BufferUsages[i].IsWriteUsage())
                continue;
            for (size_t j = i + 1; j < BufferUsages.size(); ++j)
            {
                if (!BufferUsages[j].IsWriteUsage())
                    continue;
                // Two write accesses to same resource = error
                if (BufferUsages[i].pBuffer == BufferUsages[j].pBuffer)
                {
                    // Check if ranges overlap
                    UINT64 i_end = BufferUsages[i].Offset + BufferUsages[i].Size;
                    UINT64 j_end = BufferUsages[j].Offset + BufferUsages[j].Size;
                    if (!(i_end <= BufferUsages[j].Offset || j_end <= BufferUsages[i].Offset))
                    {
                        return false;  // Ranges overlap = conflict
                    }
                }
            }
        }
        
        return true;  // No conflicts found
    }
};


// Builder pattern for convenient resource usage declaration
// Use explicit methods that take all parameters - the parameters themselves
// document what the resource is used for (layout, sync, access).
class ResourceUsageBuilder
{
public:
    //---------------------------------------------------------------------------------------------
    // Primary texture usage method - explicitly specify all parameters
    //---------------------------------------------------------------------------------------------
    ResourceUsageBuilder& SetTextureUsage(
        CSurface12* pSurface,
        D3D12_BARRIER_LAYOUT requiredLayout,
        D3D12_BARRIER_SYNC syncForUsage,
        D3D12_BARRIER_ACCESS accessForUsage,
        UINT subresources = 0xFFFFFFFF)
    {
        TextureUsage usage;
        usage.pSurface = pSurface;
        usage.RequiredLayout = requiredLayout;
        usage.SyncForUsage = syncForUsage;
        usage.AccessForUsage = accessForUsage;
        usage.Subresources = subresources;
        m_usages.AddTextureUsage(usage);
        return *this;
    }
    
    // Convenience: Texture as shader resource (read-only)
    ResourceUsageBuilder& TextureAsShaderResource(
        CSurface12* pSurface,
        UINT subresources = 0xFFFFFFFF)
    {
        return SetTextureUsage(
            pSurface,
            D3D12_BARRIER_LAYOUT_SHADER_RESOURCE,
            D3D12_BARRIER_SYNC_PIXEL_SHADING,
            D3D12_BARRIER_ACCESS_SHADER_RESOURCE,
            subresources);
    }
    
    // Convenience: Texture as unordered access view (read-write)
    ResourceUsageBuilder& TextureAsUnorderedAccess(
        CSurface12* pSurface,
        UINT subresources = 0xFFFFFFFF)
    {
        return SetTextureUsage(
            pSurface,
            D3D12_BARRIER_LAYOUT_UNORDERED_ACCESS,
            D3D12_BARRIER_SYNC_COMPUTE_SHADING,
            D3D12_BARRIER_ACCESS_UNORDERED_ACCESS,
            subresources);
    }
    
    // Convenience: Texture as render target
    ResourceUsageBuilder& TextureAsRenderTarget(
        CSurface12* pSurface,
        UINT subresources = 0xFFFFFFFF)
    {
        return SetTextureUsage(
            pSurface,
            D3D12_BARRIER_LAYOUT_RENDER_TARGET,
            D3D12_BARRIER_SYNC_RENDER_TARGET,
            D3D12_BARRIER_ACCESS_RENDER_TARGET,
            subresources);
    }
    
    // Convenience: Texture as depth-stencil target (write)
    ResourceUsageBuilder& TextureAsDepthStencilWrite(
        CSurface12* pSurface,
        UINT subresources = 0xFFFFFFFF)
    {
        return SetTextureUsage(
            pSurface,
            D3D12_BARRIER_LAYOUT_DEPTH_STENCIL_WRITE,
            D3D12_BARRIER_SYNC_DEPTH_STENCIL,
            D3D12_BARRIER_ACCESS_DEPTH_STENCIL_WRITE,
            subresources);
    }
    
    // Convenience: Texture as depth-stencil resource (read)
    ResourceUsageBuilder& TextureAsDepthStencilRead(
        CSurface12* pSurface,
        UINT subresources = 0xFFFFFFFF)
    {
        return SetTextureUsage(
            pSurface,
            D3D12_BARRIER_LAYOUT_DEPTH_STENCIL_READ,
            D3D12_BARRIER_SYNC_DEPTH_STENCIL,
            D3D12_BARRIER_ACCESS_DEPTH_STENCIL_READ,
            subresources);
    }
    
    // Convenience: Texture as copy destination
    ResourceUsageBuilder& TextureAsCopyDest(
        CSurface12* pSurface,
        UINT subresources = 0xFFFFFFFF)
    {
        return SetTextureUsage(
            pSurface,
            D3D12_BARRIER_LAYOUT_COMMON,
            D3D12_BARRIER_SYNC_COPY,
            D3D12_BARRIER_ACCESS_COPY_DEST,
            subresources);
    }
    
    // Convenience: Texture as copy source (read-only)
    ResourceUsageBuilder& TextureAsCopySource(
        CSurface12* pSurface,
        UINT subresources = 0xFFFFFFFF)
    {
        return SetTextureUsage(
            pSurface,
            D3D12_BARRIER_LAYOUT_COMMON,
            D3D12_BARRIER_SYNC_COPY,
            D3D12_BARRIER_ACCESS_COPY_SOURCE,
            subresources);
    }

    //---------------------------------------------------------------------------------------------
    // Primary buffer usage method - explicitly specify all parameters
    //---------------------------------------------------------------------------------------------
    ResourceUsageBuilder& SetBufferUsage(
        CBuffer12* pBuffer,
        D3D12_BARRIER_SYNC syncForUsage,
        D3D12_BARRIER_ACCESS accessForUsage,
        UINT64 offset = 0,
        UINT64 size = UINT64_MAX)
    {
        BufferUsage usage;
        usage.pBuffer = pBuffer;
        usage.SyncForUsage = syncForUsage;
        usage.AccessForUsage = accessForUsage;
        usage.Offset = offset;
        usage.Size = size;
        m_usages.AddBufferUsage(usage);
        return *this;
    }
    
    // Convenience: Buffer as shader resource (read-only)
    ResourceUsageBuilder& BufferAsShaderResource(
        CBuffer12* pBuffer,
        UINT64 offset = 0,
        UINT64 size = UINT64_MAX)
    {
        return SetBufferUsage(
            pBuffer,
            D3D12_BARRIER_SYNC_PIXEL_SHADING,
            D3D12_BARRIER_ACCESS_SHADER_RESOURCE,
            offset,
            size);
    }
    
    // Convenience: Buffer as unordered access (read-write)
    ResourceUsageBuilder& BufferAsUnorderedAccess(
        CBuffer12* pBuffer,
        UINT64 offset = 0,
        UINT64 size = UINT64_MAX)
    {
        return SetBufferUsage(
            pBuffer,
            D3D12_BARRIER_SYNC_COMPUTE_SHADING,
            D3D12_BARRIER_ACCESS_UNORDERED_ACCESS,
            offset,
            size);
    }
    
    // Convenience: Buffer as constant buffer (read-only)
    ResourceUsageBuilder& BufferAsConstantBuffer(
        CBuffer12* pBuffer,
        UINT64 offset = 0,
        UINT64 size = UINT64_MAX)
    {
        return SetBufferUsage(
            pBuffer,
            D3D12_BARRIER_SYNC_PIXEL_SHADING,
            D3D12_BARRIER_ACCESS_CONSTANT_BUFFER,
            offset,
            size);
    }
    
    // Convenience: Buffer as vertex buffer (read-only)
    ResourceUsageBuilder& BufferAsVertexBuffer(
        CBuffer12* pBuffer,
        UINT64 offset = 0,
        UINT64 size = UINT64_MAX)
    {
        return SetBufferUsage(
            pBuffer,
            D3D12_BARRIER_SYNC_VERTEX_SHADING,
            D3D12_BARRIER_ACCESS_VERTEX_BUFFER,
            offset,
            size);
    }
    
    // Convenience: Buffer as index buffer (read-only)
    ResourceUsageBuilder& BufferAsIndexBuffer(
        CBuffer12* pBuffer,
        UINT64 offset = 0,
        UINT64 size = UINT64_MAX)
    {
        return SetBufferUsage(
            pBuffer,
            D3D12_BARRIER_SYNC_INDEX_INPUT,
            D3D12_BARRIER_ACCESS_INDEX_BUFFER,
            offset,
            size);
    }
    
    // Convenience: Buffer as copy destination
    ResourceUsageBuilder& BufferAsCopyDest(
        CBuffer12* pBuffer,
        UINT64 offset = 0,
        UINT64 size = UINT64_MAX)
    {
        return SetBufferUsage(
            pBuffer,
            D3D12_BARRIER_SYNC_COPY,
            D3D12_BARRIER_ACCESS_COPY_DEST,
            offset,
            size);
    }
    
    // Convenience: Buffer as copy source (read-only)
    ResourceUsageBuilder& BufferAsCopySource(
        CBuffer12* pBuffer,
        UINT64 offset = 0,
        UINT64 size = UINT64_MAX)
    {
        return SetBufferUsage(
            pBuffer,
            D3D12_BARRIER_SYNC_COPY,
            D3D12_BARRIER_ACCESS_COPY_SOURCE,
            offset,
            size);
    }
    
    const ResourceUsages& Build() const { return m_usages; }
    ResourceUsages Build() { return m_usages; }

private:
    ResourceUsages m_usages;
};

//------------------------------------------------------------------------------------------------
// GPU synchronization point
struct GpuSyncPoint
{
    UINT64 FenceValue;
    ID3D12Fence* pFence;
};

//------------------------------------------------------------------------------------------------
// CRenderQueue12 - D3D12 Command Queue Wrapper
//
// THREADING MODEL: NOT THREAD-SAFE
// - All methods must be called from a single thread
// - Concurrent access from multiple threads will cause undefined behavior
// - For multi-threaded rendering, create multiple RenderQueue instances (one per thread)
// - The mutex member is reserved for potential future use but is currently unused
//------------------------------------------------------------------------------------------------
class CRenderQueue12 :
    public TGfxObject<Canvas::XGfxRenderQueue>
{
    std::mutex m_mutex;  // Reserved for future use; currently unused (single-threaded model)

public:
    CComPtr<ID3D12CommandQueue> m_pCommandQueue;

    // Shared allocator pool for all task graphs
    CCommandAllocatorPool m_AllocatorPool;
    CComPtr<ID3D12DescriptorHeap> m_pShaderResourceDescriptorHeap;
    CComPtr<ID3D12DescriptorHeap> m_pSamplerDescriptorHeap;
    CComPtr<ID3D12DescriptorHeap> m_pRTVDescriptorHeap;
    CComPtr<ID3D12DescriptorHeap> m_pDSVDescriptorHeap;
    CComPtr<ID3D12RootSignature> m_pDefaultRootSig;
    CComPtr<ID3D12PipelineState> m_pDefaultPSO;
    CComPtr<ID3D12PipelineState> m_pDefaultPSOWireframe;  // built lazily on first wireframe enable
    bool                          m_GeometryWireframe = false;
    CComPtr<ID3D12RootSignature> m_pDisplacedRootSig;
    CComPtr<ID3D12PipelineState> m_pDisplacedPSO;
    CComPtr<ID3D12PipelineState> m_pDisplacedPSOWireframe;
    // Depth-only displaced PSO + root sig, used for shadow-atlas tile
    // rendering.  Reuses VSDisplaced + HSDisplaced bytecode (so shadow
    // tessellation tracks camera LOD and avoids Peter Panning) and
    // pairs them with DSDisplacedShadow + no PS.  Created lazily on
    // first shadow-casting light submission.
    CComPtr<ID3D12RootSignature> m_pDisplacedShadowRootSig;
    CComPtr<ID3D12PipelineState> m_pDisplacedShadowPSO;
    // The text, rect, and composite pipelines draw into views of any render-target format.  Each
    // keeps one pipeline state per format it has drawn into, so none is released while recorded
    // work may still use it, and m_p*PSO is the one for m_*PSOFormat.
    using PipelineStateByFormat = std::vector<std::pair<DXGI_FORMAT, CComPtr<ID3D12PipelineState>>>;
    CComPtr<ID3D12RootSignature> m_pTextRootSig;
    CComPtr<ID3D12PipelineState> m_pTextPSO;
    DXGI_FORMAT m_TextPSOFormat = DXGI_FORMAT_UNKNOWN;
    PipelineStateByFormat m_TextPSOs;
    CComPtr<ID3D12RootSignature> m_pRectRootSig;
    CComPtr<ID3D12PipelineState> m_pRectPSO;
    DXGI_FORMAT m_RectPSOFormat = DXGI_FORMAT_UNKNOWN;
    PipelineStateByFormat m_RectPSOs;
    UINT64 m_FenceValue = 0;
    CComPtr<ID3D12Fence> m_pFence;
    Gem::TGemPtr<CDevice12> m_pDevice;  // ref-counted; device outlives render queue

    // Stable id assigned by CDevice12::GetResourceManager().RegisterTimeline().
    // Combined with m_FenceValue this forms a FenceToken usable for queue-agnostic
    // deferred operations (RetireBuffer, DeferRelease).
    uint32_t m_TimelineId = FenceToken::kInvalidTimelineId;

    uint32_t GetTimelineId() const { return m_TimelineId; }
    FenceToken MakeFenceToken() const { return FenceToken{ m_TimelineId, m_FenceValue }; }

    // Per-queue upload ring for host-write staging (UPLOAD heap).
    // Private to this queue - only touched by this queue's thread - so its
    // fence-value markers are unambiguous bare UINT64s on this fence.
    CUploadRing m_UploadRing;

    CUploadRing& GetUploadRing() { return m_UploadRing; }

    // Depth buffer for rendering
    Gem::TGemPtr<CSurface12> m_pDepthBuffer;
    UINT m_DepthBufferWidth = 0;
    UINT m_DepthBufferHeight = 0;

    // Shadow atlas.  One engine-internal R32_TYPELESS surface shared by
    // every shadow-casting directional light this frame.  Sub-allocated
    // into a fixed 2x2 grid of square tiles (so up to 4 directional
    // shadow casters at the same time); each tile is selected via the
    // light's atlas-rect-UV in HlslLight.  Created lazily by
    // EnsureShadowAtlas() the first frame any enabled shadow-casting
    // light is submitted.
    //
    //   m_pShadowAtlas        - committed resource holding the depth data.
    //   m_ShadowAtlasSize     - atlas side length in texels (square).
    //   m_ShadowAtlasTilesPerSide - grid resolution (2 -> 2x2 = 4 tiles).
    //   m_ShadowAtlasDSV      - cached DSV referencing the whole atlas;
    //                           individual tiles select their region via
    //                           viewport / scissor / clear rect.
    //   m_NextShadowTileIndex - per-world allocator counter; reset to 0
    //                           by ResetWorldState.
    Gem::TGemPtr<CSurface12>     m_pShadowAtlas;
    UINT                         m_ShadowAtlasSize         = 0;
    UINT                         m_ShadowAtlasTilesPerSide = 0;
    D3D12_CPU_DESCRIPTOR_HANDLE  m_ShadowAtlasDSV          = {};
    UINT                         m_NextShadowTileIndex     = 0;

    static const UINT kShadowAtlasDefaultSize     = 4096;
    static const UINT kShadowAtlasTilesPerSide    = 2;     // 2 -> 4 tiles
    static const UINT kShadowAtlasMaxTiles        = kShadowAtlasTilesPerSide * kShadowAtlasTilesPerSide;

    // One allocated shadow tile.  Pixel coordinates index into the atlas;
    // AtlasRectUV is the same region expressed in [0,1] atlas UV (xy =
    // origin, zw = size) and is what the shader sees via HlslLight.
    struct ShadowAtlasTile
    {
        bool                         Valid;
        UINT                         PixelX;
        UINT                         PixelY;
        UINT                         PixelSize;
        Canvas::Math::FloatVector4   AtlasRectUV;
    };

    // G-buffer render targets for deferred shading
    Gem::TGemPtr<CSurface12> m_pGBufferNormals;
    Gem::TGemPtr<CSurface12> m_pGBufferDiffuseColor;
    Gem::TGemPtr<CSurface12> m_pGBufferWorldPos;
    Gem::TGemPtr<CSurface12> m_pGBufferPBR;       // R=Roughness, G=Metallic, B=AO, A=spare
    Gem::TGemPtr<CSurface12> m_pGBufferEmissive;  // RGB linear emissive
    Canvas::GfxFormat m_GBufferNormalsFormat  = Canvas::GfxFormat::R10G10B10A2_UNorm;
    Canvas::GfxFormat m_GBufferDiffuseFormat  = Canvas::GfxFormat::R10G10B10A2_UNorm;
    Canvas::GfxFormat m_GBufferWorldPosFormat = Canvas::GfxFormat::R16G16B16A16_Float;
    Canvas::GfxFormat m_GBufferPBRFormat      = Canvas::GfxFormat::R8G8B8A8_UNorm;
    Canvas::GfxFormat m_GBufferEmissiveFormat = Canvas::GfxFormat::R11G11B10_Float;
    UINT m_GBufferWidth = 0;
    UINT m_GBufferHeight = 0;

    bool m_GBufferDescriptorsDirty = true;

    // Composition pass PSO and root signature
    CComPtr<ID3D12PipelineState> m_pCompositePSO;
    CComPtr<ID3D12RootSignature> m_pCompositeRootSig;
    DXGI_FORMAT m_CompositePSOFormat = DXGI_FORMAT_UNKNOWN;
    PipelineStateByFormat m_CompositePSOs;

    // The world's light table, accumulated by AddLight and uploaded as a
    // StructuredBuffer<HlslLight> at the composite root SRV slot.  Reused
    // (not freed) across worlds via clear() in ResetWorldState.
    std::vector<HlslTypes::HlslLight> m_Lights;
    // Mirrors m_Lights.size() and indexes PendingShadowCaster::LightSlotIndex.
    uint32_t m_LightCount = 0;

    // Forward+ tile binning state.  Built each frame by
    // BuildTileLightLists() after AddLight has finished
    // accumulating m_Lights; uploaded as two structured buffers
    // (counts at t9, indices at t10) consumed by the composite PS.
    // Sizes scale with framebuffer dimensions: m_LightTileCountX/Y =
    // ceil(W/H over LIGHT_TILE_SIZE_PIXELS), m_TileLightCounts has
    // one uint per tile, m_TileLightIndices has MAX_LIGHTS_PER_TILE
    // uints per tile (fixed-stride layout).
    std::vector<uint32_t> m_TileLightCounts;
    std::vector<uint32_t> m_TileLightIndices;
    uint32_t              m_LightTileCountX = 0;
    uint32_t              m_LightTileCountY = 0;

    // Shadow-caster intents recorded by AddLight (one per directional
    // light item with LightFlags::CastsShadows).  Resolved by
    // ResolveShadowCasters, which allocates an atlas tile, fits a shadow
    // matrix to the world's shadow bounds, fills in this struct's tile +
    // matrix fields, and writes the shadow parameters back into
    // m_Lights[].  Entries whose world has empty shadow bounds get
    // dropped (no shadow rendered, HlslLight.ShadowFlags stays 0).
    struct PendingShadowCaster
    {
        // Set by AddLight:
        uint32_t                     LightSlotIndex;  // index into m_Lights[]
        const Canvas::GfxLightItem*  pLightItem;      // the light, and its casters

        // Filled by ResolveShadowCasters:
        bool                         Resolved;        // false = drop, no shadow for this world
        Canvas::Math::FloatMatrix4x4 ShadowViewProj;
        UINT                         TilePixelX;
        UINT                         TilePixelY;
        UINT                         TilePixelSize;
    };
    std::vector<PendingShadowCaster> m_PendingShadowCasters;
    D3D12_CPU_DESCRIPTOR_HANDLE  m_CurrentDSV = {};
    D3D12_CPU_DESCRIPTOR_HANDLE  m_GBufferRTVs[5] = {};

    // The G-buffer region the current world draws into: its view's size, at the G-buffers'
    // top-left corner.  Passes that switch to another render target (e.g. shadow atlas tiles)
    // restore it, so the world's later geometry draws stay in its region.
    D3D12_VIEWPORT               m_WorldViewport = {};
    D3D12_RECT                   m_WorldScissor  = {};

    // The current world's displaced-mesh draws, drawn after its other mesh items, and the index
    // of each mesh item's displaced draw, or kNoDisplacedDraw, so the shadow pass can find a
    // light's casters among them.
    std::vector<DisplacedDrawDesc> m_DisplacedDraws;
    std::vector<uint32_t>          m_DisplacedDrawByItem;
    static const uint32_t          kNoDisplacedDraw = UINT32_MAX;

    // The fence values of the last kMaxFramesInFlight frames ExecuteFrame submitted, oldest at
    // m_NextFrameFence, or 0 for none
    static const uint32_t          kMaxFramesInFlight = 3;
    UINT64                         m_FrameFences[kMaxFramesInFlight] = {};
    uint32_t                       m_NextFrameFence = 0;

    //---------------------------------------------------------------------------------------------
    // Frame state of BeginFrame through EndFrame, which build a frame description from scene
    // nodes and per-frame setters (RenderQueue12Legacy.cpp)
    //---------------------------------------------------------------------------------------------
    CSwapChain12 *m_pCurrentSwapChain = nullptr;   // Set during BeginFrame..EndFrame
    Canvas::XCamera *m_pActiveCamera = nullptr;    // Set by SetActiveCamera
    Canvas::GfxBackgroundDesc m_Background;        // Set by SetBackground, with its surfaces held
    Gem::TGemPtr<Canvas::XGfxSurface> m_pSkyCubeA;
    Gem::TGemPtr<Canvas::XGfxSurface> m_pSkyCubeB;
    Gem::TGemPtr<Canvas::XGfxSurface> m_pStarsCube;
    Gem::TGemPtr<Canvas::XGfxSurface> m_pMoonTexture;
    bool m_LegacyWireframe = false;                // Set by SetGeometryWireframe
    std::unordered_set<Canvas::XLight*> m_VisibleLightFilter;   // Set by SetVisibleLights
    bool                                m_HasVisibleLightFilter = false;
    std::vector<Canvas::XSceneNode*> m_RenderableQueue;  // Nodes from SubmitForRender
    std::vector<Canvas::XLight*> m_LegacyLights;         // Lights from SubmitForRender
    Canvas::Math::AABB m_FrameWorldBounds;               // Bounds of SubmitForRender's elements

    // A primitive of an added UI draw list, drawn by DrawUI: a box's shader constants,
    // all but the screen size, which carry the primitive's opacity, or a glyph run, whose glyphs
    // in m_UIGlyphs have their colors premultiplied by the primitive's opacity.
    struct UIDrawOp
    {
        Canvas::GfxUIPrimitiveType   Type = Canvas::GfxUIPrimitiveType::Box;
        Canvas::GfxUIRect            ClipRect = {};
        HlslTypes::HlslRectConstants BoxConstants = {};
        Canvas::XGfxSurface         *pAtlasPage = nullptr;  // held in m_UIHeldSurfaces
        uint32_t                     FirstGlyph = 0;
        uint32_t                     GlyphCount = 0;
    };

    // The UI draw lists added since DrawUI last ran, in order, and the surfaces their
    // surface writes write and their glyph runs draw from.  The surfaces are held until the
    // frame's work that uses them is recorded, then released once the GPU finishes it.
    std::vector<UIDrawOp> m_UIDrawOps;
    std::vector<HlslTypes::HlslGlyphInstance> m_UIGlyphs;
    std::vector<Gem::TGemPtr<Canvas::XGfxSurface>> m_UIHeldSurfaces;

    // The shader-visible CBV/SRV/UAV heap is device-owned (CDevice12) and shared across
    // queues; its size and partitioning live there.  RTV/DSV heaps remain per-queue.
    static const UINT NumSamplerDescriptors = 1024;
    static const UINT NumRTVDescriptors = 64;
    static const UINT NumDSVDescriptors = 64;

    // Fence-protected ring allocators.  Each hands out contiguous slot runs and refuses to
    // reuse a slot until the GPU work that referenced it has retired, so wrap-around can no
    // longer overwrite a descriptor still in flight.  Advanced one submission per frame
    // (MarkSubmissionEnd in Flush, Reclaim in ProcessCompletedWork), mirroring m_UploadRing.
    // m_RTVRing / m_DSVRing manage their whole per-queue heaps; m_SRVRing manages only the
    // transient upper partition of the shared device heap.
    CDescriptorRing m_RTVRing;
    CDescriptorRing m_DSVRing;
    CDescriptorRing m_SRVRing;

    UINT m_CbvSrvUavIncrement = 0;
    UINT m_SamplerIncrement   = 0;
    UINT m_RtvIncrement       = 0;
    UINT m_DsvIncrement       = 0;

    // { shader-resource heap, sampler heap } cache for SetDescriptorHeaps.
    ID3D12DescriptorHeap* m_DescriptorHeapsArray[2] = {};

    // GPU sync point tracking (fence-value based)
    std::unordered_map<UINT64, GpuSyncPoint> m_GpuSyncPoints;

    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(Canvas::XGfxRenderQueue)
        GEM_INTERFACE_ENTRY(Canvas::XObject)
    END_GEM_INTERFACE_MAP()

    CRenderQueue12(Canvas::XEngine* pEngine, CDevice12 *pDevice, const char * name = nullptr);

    // XGeneric methods
    void Initialize() {}
    void Uninitialize();

    // XGfxRenderQueue methods
    GEMMETHOD(CreateSwapChain)(const Canvas::NativeWindow &window, bool Windowed, Canvas::XGfxSwapChain **ppSwapChain, Canvas::GfxFormat Format, UINT NumBuffers) final;
    GEMMETHOD(FlushAndPresent)(Canvas::XGfxSwapChain *pSwapChain) final;
    GEMMETHOD(ExecuteFrame)(const Canvas::GfxFrameDesc &frame) final;
    GEMMETHOD(Present)(Canvas::XGfxSwapChain *pSwapChain) final;
    GEMMETHOD(BeginFrame)(Canvas::XGfxSwapChain *pSwapChain) final;
    GEMMETHOD(SubmitForRender)(Canvas::XSceneNode *pNode) final;
    GEMMETHOD(SubmitUIDrawList)(const Canvas::GfxUIDrawList &drawList) final;
    GEMMETHOD_(void, SetActiveCamera)(Canvas::XCamera *pCamera) final;
    GEMMETHOD(SetVisibleLights)(Canvas::XLight* const* ppLights, size_t count) final;
    GEMMETHOD_(void, SetBackground)(const Canvas::GfxBackgroundDesc *pDesc) final;
    GEMMETHOD_(void, SetGeometryWireframe)(bool wireframe) final;
    GEMMETHOD_(bool, GetGeometryWireframe)() const final;
    GEMMETHOD(FinalizeUploadAsShaderResource)(Canvas::XGfxSurface *pSurface) final;
    GEMMETHOD(EndFrame)() final;

    // Internal: queue a displaced-mesh draw for mesh item itemIndex, called by DrawMesh when it
    // detects a PatchList4CP mesh paired with a displacement-enabled material.
    Gem::Result SubmitDisplacedDraw(const DisplacedDrawDesc &desc, uint32_t itemIndex);

    // Internal functions
    CDevice12 *GetDevice() const { return m_pDevice; }
    ID3D12CommandQueue *GetD3DCommandQueue() { return m_pCommandQueue; }
    UINT64 GetFenceValue() const { return m_FenceValue; }

    // Draws mesh item itemIndex of the current world into the G-buffers.  throw(Gem::GemError)
    void DrawMesh(const Canvas::GfxMeshItem &item, uint32_t itemIndex);

    // Checks a frame description before anything of it is recorded
    Gem::Result ValidateFrame(const Canvas::GfxFrameDesc &frame) const;
    static Gem::Result ValidateMeshItem(const Canvas::GfxMeshItem &item);
    static Gem::Result ValidateUIDrawList(const Canvas::GfxUIDrawList &drawList, Canvas::XGfxSurface *pViewTarget);

    // The view a GfxViewDesc names, with a render-target view of its target, which is held until
    // the GPU finishes the frame.  throw(Gem::GemError)
    ViewTarget BeginView(const Canvas::GfxViewDesc &view);

    // Sizes the depth buffer and G-buffers to width by height and creates their views, for the
    // worlds of a frame.  throw(Gem::GemError)
    void PrepareWorldTargets(UINT width, UINT height);

    // Records a world into a view: its geometry into the G-buffers, its shadows, and its
    // composite into the view's rectangle.  throw(Gem::GemError)
    void RecordWorld(const Canvas::GfxWorldDesc &world, const ViewTarget &view);

    // Clears the state of the world being recorded
    void ResetWorldState();

    // Transitions the swap chain's back buffer for present and presents it.  throw(Gem::GemError)
    void PresentBackBuffer(CSwapChain12 *pSwapChain);

    // Flush: compute final layouts, update committed state, close/submit CL
    void Flush();

    // Blocks until the GPU has completed all work submitted so far.  Used
    // before destructive operations such as swap-chain back-buffer resize.
    void WaitForIdle()
    {
        UINT64 fenceValue = ++m_FenceValue;
        m_pCommandQueue->Signal(m_pFence, fenceValue);
        WaitForGpuFence(fenceValue);
    }

    D3D12_CPU_DESCRIPTOR_HANDLE CreateRenderTargetView(class CSurface12 *pSurface, UINT ArraySlice, UINT MipSlice, UINT PlaneSlice);
    D3D12_CPU_DESCRIPTOR_HANDLE CreateDepthStencilView(class CSurface12 *pSurface);

    // Reserve a contiguous run of slots from a descriptor ring, blocking on this queue's
    // fence (and reclaiming completed submissions) when a slot still referenced by in-flight
    // GPU work would otherwise be overwritten.  Return the base slot index.
    UINT AllocateRTVSlots(UINT count) { return m_RTVRing.Allocate(count, [this](UINT64 fv) { WaitForGpuFence(fv); }); }
    UINT AllocateDSVSlots(UINT count) { return m_DSVRing.Allocate(count, [this](UINT64 fv) { WaitForGpuFence(fv); }); }
    UINT AllocateSRVSlots(UINT count) { return m_SRVRing.Allocate(count, [this](UINT64 fv) { WaitForGpuFence(fv); }); }
    
    // Create or resize the depth buffer to match the given dimensions
    void EnsureDepthBuffer(UINT width, UINT height);

    // Create or resize G-buffer render targets to match the given dimensions
    void EnsureGBuffers(UINT width, UINT height);

    // Create the shadow atlas surface + DSV the first time a shadow-casting
    // light needs one this frame.  Idempotent; safe to call every frame.
    void EnsureShadowAtlas();

    // Allocate the next shadow tile from the atlas grid for a light that
    // wants up to `preferredResolution` texels per side.  Tile size is
    // clamped to the fixed grid cell (atlas side / tiles-per-side).
    // Returns Valid=false when the atlas is full this frame; caller should
    // then leave the light's HlslLight.ShadowAtlasRectUV zeroed so the
    // composite skips its shadow sample.
    ShadowAtlasTile AllocateShadowTile(UINT preferredResolution);
    
    // Create the default (geometry pass) PSO (lazily, on first use)
    void EnsureDefaultPSO();

    // Lazily create the wireframe variant of the geometry pass PSO.
    void EnsureDefaultPSOWireframe();

    // Lazily create the displaced-mesh root sig + PSO variants (solid + wireframe).
    void EnsureDisplacedPSO();
    void EnsureDisplacedPSOWireframe();

    // Lazily create the depth-only displaced shadow PSO + root sig used
    // for rendering shadow-atlas tiles.  Idempotent.
    void EnsureDisplacedShadowPSO();

    ID3D12PipelineState* GetActiveDisplacedPSO()
    {
        if (m_GeometryWireframe)
        {
            EnsureDisplacedPSOWireframe();
            return m_pDisplacedPSOWireframe;
        }
        EnsureDisplacedPSO();
        return m_pDisplacedPSO;
    }

    // Pick the appropriate variant of the default geometry pass PSO based
    // on the current wireframe debug flag.
    ID3D12PipelineState* GetActiveDefaultPSO()
    {
        if (m_GeometryWireframe)
        {
            EnsureDefaultPSOWireframe();
            return m_pDefaultPSOWireframe;
        }
        EnsureDefaultPSO();
        return m_pDefaultPSO;
    }

    // Create the composition PSO and root signature (lazily, on first use, and again for each
    // new render-target format)
    void EnsureCompositePSO(DXGI_FORMAT rtvFormat);
    
    // Create the text PSO and root signature (lazily, on first use)
    void EnsureTextPSO(DXGI_FORMAT rtvFormat);

    // Create the rect PSO and root signature (lazily, on first use)
    void EnsureRectPSO(DXGI_FORMAT rtvFormat);

    // Add a GPU resource ref for the current frame (released after fence completes)
    void DeferRelease(Gem::XGeneric* pResource);
    Gem::Result UploadTextureRegion(Canvas::XGfxSurface *pDstSurface, uint32_t dstX, uint32_t dstY, uint32_t width, uint32_t height, const void *pData, uint32_t srcRowPitch);

    // Copies a checked UI draw list into the UI draw ops and records its surface writes.
    Gem::Result AddUIDrawList(const Canvas::GfxUIDrawList &drawList);

    // Draws the added UI draw lists into a view in one UI task, then clears them.
    // throw(Gem::GemError)
    void DrawUI(const ViewTarget &view);

    // Clears the UI draw lists submitted this frame, and releases their surfaces once the GPU
    // finishes the frame's work.
    void ReleaseUIDrawLists();
    
    // Allocate a shader-visible SRV descriptor slot and return GPU handle
    D3D12_GPU_DESCRIPTOR_HANDLE CreateShaderResourceView(ID3D12Resource* pResource, const D3D12_SHADER_RESOURCE_VIEW_DESC& srvDesc);
    
    // Signal the GPU fence and record a sync point
    void CreateGpuSyncPoint(UINT64 fenceValue);
    
    // Wait on CPU for a GPU fence value to complete
    void WaitForGpuFence(UINT64 fenceValue);
    
    // Present the swap chain
    void PresentSwapChain(Canvas::XGfxSwapChain* pSwapChain);

    //---------------------------------------------------------------------------------------------
    // GPU Task Graph API
    //
    // Tasks are GPU operations (render passes). Each has a recording function and declares
    // resource usage. InsertGpuTask resolves barriers, emits them into the work CL, and
    // invokes the recording function - all atomically.
    //
    // Usage:
    //   auto& task = CreateGpuTask("ShadowPass");
    //   DeclareGpuTextureUsage(task, pShadowMap, DEPTH_STENCIL_WRITE, ...);
    //   task.RecordFunc = [](ID3D12GraphicsCommandList* pCL) { ... };
    //   InsertGpuTask(task);
    //---------------------------------------------------------------------------------------------
    
    // Create a GPU task within the current task graph
    Canvas::CGpuTask& CreateGpuTask(const char* name = nullptr);
    
    // Declare texture usage for a GPU task
    void DeclareGpuTextureUsage(
        Canvas::CGpuTask& task,
        CSurface12* pSurface,
        D3D12_BARRIER_LAYOUT requiredLayout,
        D3D12_BARRIER_SYNC sync,
        D3D12_BARRIER_ACCESS access,
        UINT subresources = 0xFFFFFFFF);
    
    // Declare buffer usage for a GPU task
    void DeclareGpuBufferUsage(
        Canvas::CGpuTask& task,
        CBuffer12* pBuffer,
        D3D12_BARRIER_SYNC sync,
        D3D12_BARRIER_ACCESS access,
        UINT64 offset = 0,
        UINT64 size = UINT64_MAX);
    
    // Get the current task graph (for advanced usage)
    Canvas::CGpuTaskGraph& GetTaskGraph() { return m_GpuTaskGraph; }

    //---------------------------------------------------------------------------------------------
    // Resource-Aware Command Recording (with automatic barrier insertion)
    //
    // These methods enable callers to declare resource usage, eliminating the need for manual
    // barrier management. The RenderQueue automatically:
    // 1. Inserts barriers for layout/access/sync transitions
    // 2. Detects and prevents concurrent writes to the same resource
    //---------------------------------------------------------------------------------------------
    
    // Record commands with declared resource usage.
    // Automatically generates barriers based on current recording state, executes the
    // recording lambda, and updates state.
    //
    // Example:
    //   ResourceUsageBuilder usages;
    //   usages.BufferAsCopySource(srcBuffer).BufferAsCopyDest(dest);
    //   
    //   pQueue->RecordCommandBlock(
    //       usages.Build(),
    //       [](ID3D12GraphicsCommandList* pCL) {
    //           pCL->CopyResource(dest, src);
    //       });
    void RecordCommandBlock(
        const ResourceUsages& resourceUsages,
        std::function<void(ID3D12GraphicsCommandList*)> recordFunc,
        const char* name = nullptr);
    
    // Validate resource usage declarations for write conflicts
    bool ValidateResourceUsageNoWriteConflicts(const ResourceUsages& resourceUsages) const;
    
    // Get resource state snapshot for a specific resource (for debugging/analysis)
    struct ResourceStateSnapshot
    {
        std::optional<D3D12_BARRIER_LAYOUT> UniformLayout;
        std::unordered_map<UINT, D3D12_BARRIER_LAYOUT> PerSubresourceLayouts;
        
        D3D12_BARRIER_LAYOUT GetLayout(UINT subresource = 0xFFFFFFFF) const {
            if (UniformLayout.has_value()) {
                return UniformLayout.value();
            }
            if (subresource == 0xFFFFFFFF) {
                return D3D12_BARRIER_LAYOUT_COMMON;
            }
            auto it = PerSubresourceLayouts.find(subresource);
            return (it != PerSubresourceLayouts.end()) ? it->second : D3D12_BARRIER_LAYOUT_COMMON;
        }
    };
    
    ResourceStateSnapshot GetResourceState(CSurface12* pSurface) const;
    
    // Process completed GPU work (release deferred resources)
    void ProcessCompletedWork();

private:
    // Ensure the task graph is active (lazy initialization)
    void EnsureTaskGraphActive();

    // Accumulate a light item for the current world's deferred lighting pass
    void AddLight(const Canvas::GfxLightItem &light);

    // Resolve every PendingShadowCaster: allocate an atlas tile, fit a
    // shadow matrix to the world's shadow bounds, and write the
    // resulting parameters back into the corresponding m_Lights[] entry.
    // Casters of a world with empty shadow bounds are dropped
    // (Resolved=false) and produce no shadow output.  Called by
    // RecordWorld after its lights are added and before its constants
    // are uploaded.
    void ResolveShadowCasters(const Canvas::Math::AABB &shadowBounds);

    // Build the per-frame Forward+ tile light-index lists from the
    // accumulated m_Lights and the current framebuffer dimensions.
    // Constructs an off-center sub-frustum per screen tile (computed
    // from the active camera's view-projection), intersects each
    // light's influence AABB against it, and packs the resulting
    // indices into m_TileLightCounts / m_TileLightIndices.  Always-on
    // lights (ambient / directional) are pre-baked into every tile's
    // list so the composite PS only runs one loop per pixel.
    void BuildTileLightLists(uint32_t framebufferWidth,
                             uint32_t framebufferHeight,
                             const Canvas::Math::FloatMatrix4x4& viewProj);

    // Build a texel-snapped world-to-shadow-clip matrix for a directional
    // light, fitting the ortho box to a world-space scene AABB.  Projects
    // the 8 corners of sceneBounds into light-view space, sizes the ortho
    // from the resulting light-view AABB, and centres / texel-snaps on
    // that AABB's centre.  Caller must ensure sceneBounds is non-empty.
    static Canvas::Math::FloatMatrix4x4 BuildDirectionalShadowMatrixFromBounds(
        const Canvas::Math::FloatVector4& lightDir,
        const Canvas::Math::FloatVector4& worldUp,
        const Canvas::Math::AABB&         sceneBounds,
        UINT                              resolution);
    
    // GPU task graphs, dispatched in order: the frame's work, in the order it is recorded, then
    // the back buffer's transition for present
    Canvas::CGpuTaskGraph m_GpuTaskGraph;         // Frame: uploads, passes, and UI, in order
    Canvas::CGpuTaskGraph m_PresentGpuTaskGraph;  // Present: back buffer -> COMMON
    bool m_TaskGraphActive = false;
};

#ifdef _MSC_VER
#pragma warning(pop)
#endif

