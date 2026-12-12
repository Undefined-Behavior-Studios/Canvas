//================================================================================================
// GpuTask.h - GPU task graph: a usage-derived dependency graph of GPU tasks
//
// A task graph derives the D3D12 Enhanced Barriers for the GPU work of one ExecuteCommandLists
// (ECL) scope on one direct queue.  Each task is a discrete chunk of GPU work, such as a pass: it
// declares the resources it uses and supplies a function that records its commands.  The graph
// derives the task's dependencies from those declarations, and its barriers from the
// dependencies.  GpuTaskGraph.md describes the model.
//
// USAGE:
//   CGpuTask& shadowPass = graph.CreateTask("ShadowPass");
//   graph.DeclareTextureUsage(shadowPass, pShadowMap,
//       D3D12_BARRIER_SYNC_DEPTH_STENCIL, D3D12_BARRIER_ACCESS_DEPTH_STENCIL_WRITE);
//   graph.SetRecordFunction(shadowPass, [=](ID3D12GraphicsCommandList* pCL) { ... });
//   graph.InsertTask(shadowPass);
//
//   CGpuTask& mainPass = graph.CreateTask("MainPass");
//   graph.DeclareTextureUsage(mainPass, pShadowMap,
//       D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
//   graph.SetRecordFunction(mainPass, [=](ID3D12GraphicsCommandList* pCL) { ... });
//   graph.InsertTask(mainPass);
//
//   graph.Dispatch();   // compiles, records, submits, and commits final layouts
//   ...
//   graph.Reset(fenceValue, completedFenceValue);
//
//================================================================================================

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <memory>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "CommandAllocatorPool.h"
#include "D3D12ResourceUtils.h"

struct ID3D12Resource;
struct ID3D12Device;

namespace Canvas
{

//------------------------------------------------------------------------------------------------
// Texture usage declared by a GPU task.  Layout is a declared layout, for a usage whose access
// doesn't determine one; without one, the graph chooses the layout.
struct GpuTextureUsage
{
    CTextureResource* pSurface = nullptr;
    UINT Subresources = 0xFFFFFFFF;  // All subresources by default
    D3D12_BARRIER_SYNC Sync = D3D12_BARRIER_SYNC_NONE;
    D3D12_BARRIER_ACCESS Access = D3D12_BARRIER_ACCESS_NO_ACCESS;
    std::optional<D3D12_BARRIER_LAYOUT> Layout;
};

//------------------------------------------------------------------------------------------------
// Buffer usage declared by a GPU task.  A buffer usage covers the whole buffer.
struct GpuBufferUsage
{
    CResource* pBuffer = nullptr;
    D3D12_BARRIER_SYNC Sync = D3D12_BARRIER_SYNC_NONE;
    D3D12_BARRIER_ACCESS Access = D3D12_BARRIER_ACCESS_NO_ACCESS;
};

//------------------------------------------------------------------------------------------------
// One edge of the compiled graph: the task depends on Task through a subresource of pResource
// (0xFFFFFFFF for all of them; buffers always use 0xFFFFFFFF).  Task is ScopeEntry for the state
// each subresource is in when the ECL scope starts.
struct GpuTaskDependency
{
    static constexpr uint32_t ScopeEntry = UINT32_MAX;

    uint32_t Task = ScopeEntry;
    ID3D12Resource* pResource = nullptr;
    UINT Subresources = 0xFFFFFFFF;
};

//------------------------------------------------------------------------------------------------
// A bump allocator for one graph's per-task storage: recording functions and the data they read.
// Clear destroys every object it holds and keeps its memory for the next graph.
class CGpuTaskArena
{
public:
    CGpuTaskArena() = default;
    ~CGpuTaskArena();

    CGpuTaskArena(const CGpuTaskArena&) = delete;
    CGpuTaskArena& operator=(const CGpuTaskArena&) = delete;
    CGpuTaskArena(CGpuTaskArena&&) noexcept = default;
    CGpuTaskArena& operator=(CGpuTaskArena&&) noexcept = default;

    void* Allocate(size_t size, size_t alignment);

    // Constructs a T in the arena.  Clear destroys it.
    template<class T, class... Args>
    T* New(Args&&... args)
    {
        void* p = Allocate(sizeof(T), alignof(T));
        // Room for the destructor first, so registering it can't fail after construction
        if constexpr (!std::is_trivially_destructible_v<T>)
        {
            if (m_Destructors.size() == m_Destructors.capacity())
                m_Destructors.reserve((std::max)(size_t(16), m_Destructors.capacity() * 2));
        }
        T* pObject = new (p) T(std::forward<Args>(args)...);
        if constexpr (!std::is_trivially_destructible_v<T>)
            m_Destructors.push_back({ [](void* pObj) { static_cast<T*>(pObj)->~T(); }, pObject });
        return pObject;
    }

    // Copies a span of plain values into the arena.
    template<class T>
    std::span<const T> Copy(std::span<const T> values)
    {
        static_assert(std::is_trivially_copyable_v<T> && std::is_trivially_destructible_v<T>,
            "CGpuTaskArena::Copy holds plain values only");
        if (values.empty())
            return {};
        T* p = static_cast<T*>(Allocate(values.size_bytes(), alignof(T)));
        std::memcpy(p, values.data(), values.size_bytes());
        return { p, values.size() };
    }

    // Destroys every object in the arena, newest first, and keeps the memory.
    void Clear();

    // Destroys every object and frees the memory.
    void Release();

private:
    struct Block
    {
        std::unique_ptr<std::byte[]> pData;
        size_t Size = 0;
    };
    struct Destructor
    {
        void (*pDestroy)(void*);
        void* pObject;
    };

    static constexpr size_t kBlockSize = 64 * 1024;

    std::vector<Block> m_Blocks;
    size_t m_BlockIndex = 0;
    size_t m_Offset = 0;
    std::vector<Destructor> m_Destructors;
};

//------------------------------------------------------------------------------------------------
// A GPU task: a discrete chunk of GPU work with declared resource usages and a recording function.
// The graph owns tasks; a reference is valid until Reset, Discard, or ReleaseMemory.
struct CGpuTask
{
    std::string Name;
    uint32_t Index = 0;  // Creation order within the graph
    std::vector<GpuTextureUsage> TextureUsages;
    std::vector<GpuBufferUsage> BufferUsages;

private:
    friend class CGpuTaskGraph;

    // The recording function, in the graph's arena; null for a task that records nothing
    void (*m_pInvoke)(void*, ID3D12GraphicsCommandList*) = nullptr;
    void* m_pFunction = nullptr;

    bool m_Inserted = false;

    // The task's ranges of the compiled graph's dependencies and barriers
    uint32_t m_FirstDependency = 0;
    uint32_t m_DependencyCount = 0;
    uint32_t m_FirstTextureBarrier = 0;
    uint32_t m_TextureBarrierCount = 0;
    uint32_t m_FirstBufferBarrier = 0;
    uint32_t m_BufferBarrierCount = 0;
};

//------------------------------------------------------------------------------------------------
// GPU Task Graph
//
// Lifecycle:
//   1. Init(device, queue, allocatorPool) - creates the work command list
//   2. Build: CreateTask, DeclareTextureUsage / DeclareBufferUsage, SetRecordFunction, and
//      InsertTask, in order.  InsertTask checks the task and appends it; nothing is recorded.
//   3. Compile (optional) - builds the edges and resolves barriers, fixups, and final layouts.
//   4. Dispatch - compiles if needed, records the fixups and every task into the work command
//      list, submits it in one ECL call, and commits each surface's final layouts.
//   5. Reset(fenceValue, completedFenceValue) for the next graph.
// Discard ends a graph that fails before it is submitted, in place of steps 3 to 5.
class CGpuTaskGraph
{
public:
    CGpuTaskGraph();
    ~CGpuTaskGraph();

    CGpuTaskGraph(const CGpuTaskGraph&) = delete;
    CGpuTaskGraph& operator=(const CGpuTaskGraph&) = delete;
    CGpuTaskGraph(CGpuTaskGraph&&) = default;
    CGpuTaskGraph& operator=(CGpuTaskGraph&&) = default;

    //---------------------------------------------------------------------------------------------
    // Initialization
    //---------------------------------------------------------------------------------------------

    // Creates the work command list, closed, and takes an allocator from the pool.
    void Init(ID3D12Device* pDevice, ID3D12CommandQueue* pCommandQueue, CCommandAllocatorPool* pAllocatorPool);

    //---------------------------------------------------------------------------------------------
    // Build
    //---------------------------------------------------------------------------------------------

    // Creates a task.  The returned reference is valid until Reset, Discard, or ReleaseMemory.
    CGpuTask& CreateTask(const char* name = nullptr);

    // Declares a texture usage whose layout the graph chooses.
    void DeclareTextureUsage(
        CGpuTask& task,
        CTextureResource* pSurface,
        D3D12_BARRIER_SYNC sync,
        D3D12_BARRIER_ACCESS access,
        UINT subresources = 0xFFFFFFFF);

    // Declares a texture usage, with a declared layout if usage.Layout holds one.
    //
    // Declaring subresources the task already declared merges into that usage: sync and access
    // are ORed together.  Each of the following throws std::invalid_argument and leaves the
    // task unchanged:
    //   - a task already inserted, whose usages the graph has taken;
    //   - ACCESS_COMMON: a usage declares explicit access bits;
    //   - a subresource index past the texture's last subresource;
    //   - a declared layout that differs from the one the task already declared;
    //   - a texture declared both whole and per subresource in one task;
    //   - a layout-only usage (SYNC_NONE and ACCESS_NO_ACCESS) with no declared layout.
    void DeclareTextureUsage(CGpuTask& task, const GpuTextureUsage& usage);

    // Declares a buffer usage.  Declaring a buffer the task already declared merges into that
    // usage: sync and access are ORed together.  A task already inserted, or ACCESS_COMMON,
    // throws std::invalid_argument.
    void DeclareBufferUsage(
        CGpuTask& task,
        CResource* pBuffer,
        D3D12_BARRIER_SYNC sync,
        D3D12_BARRIER_ACCESS access);
    void DeclareBufferUsage(CGpuTask& task, const GpuBufferUsage& usage);

    // Sets the task's recording function, which Dispatch calls with the work command list.  The
    // function lives in the graph's arena until Reset, Discard, or ReleaseMemory, so it captures
    // only what stays valid until Dispatch: raw pointers, GPU addresses, and plain values.
    // Ref-counting smart pointers stay out of captures.
    template<class F>
    void SetRecordFunction(CGpuTask& task, F&& function)
    {
        using Function = std::decay_t<F>;
        task.m_pFunction = m_Arena.New<Function>(std::forward<F>(function));
        task.m_pInvoke = [](void* pFunction, ID3D12GraphicsCommandList* pCL)
        {
            (*static_cast<Function*>(pFunction))(pCL);
        };
    }

    // Copies plain values into the graph's arena, where they stay until Reset, Discard, or
    // ReleaseMemory, for a recording function to read.
    template<class T>
    std::span<const T> CopyToArena(std::span<const T> values)
    {
        return m_Arena.Copy(values);
    }

    // Appends a task to the graph.  Tasks execute in insertion order.  Each of the following
    // throws std::invalid_argument, and the task is not inserted:
    //   - a task with no usages;
    //   - a usage whose access no layout allows, or that its declared layout doesn't allow;
    //   - a layout-only usage of a subresource that an earlier task in the graph used.
    void InsertTask(CGpuTask& task);

    // Whether the graph holds no inserted tasks.
    bool IsEmpty() const;

    //---------------------------------------------------------------------------------------------
    // Compile
    //---------------------------------------------------------------------------------------------

    // Builds the graph's edges and resolves each task's barriers, the fixup barriers, and each
    // surface's final layouts.  Records nothing and needs no command list.  The results below are
    // valid until the next InsertTask, Reset, Discard, or ReleaseMemory.
    void Compile();

    // The task's dependencies: one per (task, subresource) edge, including the scope entry.
    std::span<const GpuTaskDependency> GetDependencies(const CGpuTask& task) const;

    // The barrier group recorded before the task.
    std::span<const D3D12_TEXTURE_BARRIER> GetTextureBarriers(const CGpuTask& task) const;
    std::span<const D3D12_BUFFER_BARRIER> GetBufferBarriers(const CGpuTask& task) const;

    // The fixup barriers: the first barrier group of the work command list, one per subresource
    // whose committed layout differs from its first epoch's layout.
    std::span<const D3D12_TEXTURE_BARRIER> GetFixupBarriers() const;

    // The layouts the surface's subresources are in after the graph, or nullptr for a surface the
    // graph doesn't use.
    const SubresourceLayout* GetFinalLayout(CTextureResource* pSurface) const;

    //---------------------------------------------------------------------------------------------
    // Dispatch
    //---------------------------------------------------------------------------------------------

    // Compiles the graph unless Compile already has, records the fixup barriers, then each task's
    // barriers and commands, in insertion order, into the work command list, submits it in one
    // ECL call, and commits each surface's final layouts.  A graph with no tasks submits nothing.
    // A Dispatch that throws, from a recording function or a failed command allocator or command
    // list call, submits nothing and commits no layouts; the caller then discards the graph.
    void Dispatch();

    //---------------------------------------------------------------------------------------------
    // Queries
    //---------------------------------------------------------------------------------------------

    ID3D12GraphicsCommandList* GetWorkCommandList() const;

    uint32_t GetTaskCount() const;

    //---------------------------------------------------------------------------------------------
    // Lifecycle
    //---------------------------------------------------------------------------------------------

    // Clears the tasks, the compiled graph, and the arena, and returns the allocator to the pool.
    // fenceValue: the fence value covering this graph's GPU work.
    // completedFenceValue: the latest GPU-completed fence value.
    void Reset(UINT64 fenceValue, UINT64 completedFenceValue);

    // Drops the tasks since the last Reset without submitting them, and clears the arena.
    // Committed layouts are unchanged, since only Dispatch commits them.  A Dispatch that failed
    // while recording leaves the work command list open; Discard closes it.
    void Discard();

    // Releases the command list and all pooled storage.
    void ReleaseMemory();

private:
    static constexpr uint32_t kNone = UINT32_MAX;

    // A subresource's run of accesses since its last barrier: all of a texture's subresources
    // while they share one state, one subresource of a texture, or a whole buffer.
    struct Epoch
    {
        struct Member
        {
            uint32_t Task;
            bool Wrote;
            const void* pUsage;  // the usage that brought the task into the epoch
        };

        bool IsTexture = false;
        D3D12_BARRIER_SYNC Sync = D3D12_BARRIER_SYNC_NONE;
        D3D12_BARRIER_ACCESS Access = D3D12_BARRIER_ACCESS_NO_ACCESS;
        bool HasWrite = false;
        bool Raster = false;  // every access is a raster access, and one of them writes

        std::optional<D3D12_BARRIER_LAYOUT> Declared;
        D3D12_BARRIER_LAYOUT Layout = D3D12_BARRIER_LAYOUT_UNDEFINED;
        bool LayoutResolved = false;

        // A barrier left the epoch, taking its sync and access as its SyncBefore and AccessBefore,
        // so no more usages join it
        bool Left = false;

        // The first epoch opens with the fixup barrier, from the committed layout
        bool First = false;
        D3D12_BARRIER_LAYOUT Committed = D3D12_BARRIER_LAYOUT_UNDEFINED;

        uint32_t Predecessor = kNone;  // the previous epoch, or kNone for the scope entry
        uint32_t Barrier = kNone;      // the in-graph barrier that opened the epoch
        std::vector<Member> Members;
    };

    // A texture's epochs: one slot while its subresources share one state, or one per
    // subresource.  kNone marks a subresource the graph hasn't used.
    struct TextureState
    {
        CTextureResource* pSurface = nullptr;
        std::vector<uint32_t> Slots;
        SubresourceLayout Final;
    };

    struct Fixup
    {
        CTextureResource* pSurface;
        UINT Subresources;
        uint32_t Epoch;
    };

    // Clears everything a graph holds from Reset to Reset, keeping capacity.
    void ClearGraph();
    void ClearCompiled();

    // Compile steps
    TextureState& GetTextureState(CTextureResource* pSurface);
    void ApplyTextureUsage(const CGpuTask& task, const GpuTextureUsage& usage);
    void ApplyTextureSlot(const CGpuTask& task, const GpuTextureUsage& usage, TextureState& state,
        size_t slot, UINT subresources);
    void ApplyBufferUsage(const CGpuTask& task, const GpuBufferUsage& usage);
    uint32_t NewEpoch();
    void StartEpoch(uint32_t epoch, const CGpuTask& task, const void* pUsage, D3D12_BARRIER_SYNC sync,
        D3D12_BARRIER_ACCESS access, const std::optional<D3D12_BARRIER_LAYOUT>& layout, bool raster);
    void JoinEpoch(uint32_t epoch, const CGpuTask& task, const void* pUsage, D3D12_BARRIER_SYNC sync,
        D3D12_BARRIER_ACCESS access, const std::optional<D3D12_BARRIER_LAYOUT>& layout,
        ID3D12Resource* pResource, UINT subresources);
    static bool CanJoin(const Epoch& epoch, D3D12_BARRIER_ACCESS access,
        const std::optional<D3D12_BARRIER_LAYOUT>& layout, bool raster);
    void AddDependency(const CGpuTask& task, uint32_t from, ID3D12Resource* pResource, UINT subresources);
    void AddPredecessorDependencies(const CGpuTask& task, uint32_t epoch, ID3D12Resource* pResource, UINT subresources);
    static void ResolveLayout(Epoch& epoch);

    // Owned command list (created by Init, released by ReleaseMemory)
    CComPtr<ID3D12GraphicsCommandList> m_pWorkCL;
    CComPtr<ID3D12GraphicsCommandList7> m_pWorkCL7;

    // Command queue for ECL submission (not owned)
    ID3D12CommandQueue* m_pCommandQueue = nullptr;

    // Allocator pool (not owned) and the allocator in use
    CCommandAllocatorPool* m_pAllocatorPool = nullptr;
    CComPtr<ID3D12CommandAllocator> m_pWorkAllocator;

    // Task records: a grow-only deque reused across graphs (references stay valid across
    // push_back), the tasks in insertion order, and the arena for their recording functions
    std::deque<CGpuTask> m_Tasks;
    uint32_t m_TaskCount = 0;
    std::vector<uint32_t> m_Order;
    CGpuTaskArena m_Arena;

    // The subresources inserted tasks have used, for refusing late layout-only usages.  Each
    // entry is whether the whole texture was used, and which subresources were.
    struct UsedSubresources
    {
        bool All = false;
        std::vector<bool> Subresources;
    };
    std::unordered_map<ID3D12Resource*, UsedSubresources> m_Used;

    // Where each usage of one task sits in its TextureUsages or BufferUsages, so a repeated
    // declaration finds the usage to merge into without a scan.  It indexes m_pIndexedTask only,
    // and is rebuilt when a declaration names another task.  The key is the resource and the
    // subresources (0xFFFFFFFF for all of them, and for buffers).
    struct UsageKey
    {
        ID3D12Resource* pResource;
        UINT Subresources;

        bool operator==(const UsageKey&) const = default;
    };
    struct UsageKeyHash
    {
        size_t operator()(const UsageKey& key) const;
    };
    std::unordered_map<UsageKey, size_t, UsageKeyHash> m_UsageIndex;
    std::unordered_map<ID3D12Resource*, bool> m_IndexedTextureWhole;  // whether the texture is declared whole
    const CGpuTask* m_pIndexedTask = nullptr;
    void IndexTask(const CGpuTask& task);

    // The compiled graph
    bool m_Compiled = false;
    std::vector<Epoch> m_Epochs;
    uint32_t m_EpochCount = 0;
    std::vector<TextureState> m_TextureStates;
    uint32_t m_TextureStateCount = 0;
    std::unordered_map<ID3D12Resource*, uint32_t> m_TextureStateIndex;
    std::unordered_map<ID3D12Resource*, uint32_t> m_BufferEpochs;
    std::vector<Fixup> m_Fixups;
    std::vector<GpuTaskDependency> m_Dependencies;
    size_t m_DependencyScanStart = 0;  // the first edge of the subresource being applied
    std::vector<D3D12_TEXTURE_BARRIER> m_TextureBarriers;
    std::vector<D3D12_BUFFER_BARRIER> m_BufferBarriers;
    std::vector<D3D12_TEXTURE_BARRIER> m_FixupBarriers;

    // Whether the work command list is open, between Dispatch's Reset and Close
    bool m_Recording = false;

    // Whether Dispatch ran since the last Reset
    bool m_Dispatched = false;
};

//------------------------------------------------------------------------------------------------
// Predefined usages: the sync and access of common patterns.
//------------------------------------------------------------------------------------------------

// Texture usages
inline GpuTextureUsage TextureUsageRenderTarget(CTextureResource* p, UINT sub = 0xFFFFFFFF) {
    return { p, sub, D3D12_BARRIER_SYNC_RENDER_TARGET, D3D12_BARRIER_ACCESS_RENDER_TARGET };
}
inline GpuTextureUsage TextureUsageDepthStencilWrite(CTextureResource* p, UINT sub = 0xFFFFFFFF) {
    return { p, sub, D3D12_BARRIER_SYNC_DEPTH_STENCIL, D3D12_BARRIER_ACCESS_DEPTH_STENCIL_WRITE };
}
inline GpuTextureUsage TextureUsageDepthStencilRead(CTextureResource* p, UINT sub = 0xFFFFFFFF) {
    return { p, sub, D3D12_BARRIER_SYNC_DEPTH_STENCIL, D3D12_BARRIER_ACCESS_DEPTH_STENCIL_READ };
}
inline GpuTextureUsage TextureUsagePixelShaderResource(CTextureResource* p, UINT sub = 0xFFFFFFFF) {
    return { p, sub, D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE };
}
inline GpuTextureUsage TextureUsageNonPixelShaderResource(CTextureResource* p, UINT sub = 0xFFFFFFFF) {
    return { p, sub, D3D12_BARRIER_SYNC_NON_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE };
}
inline GpuTextureUsage TextureUsageAllShaderResource(CTextureResource* p, UINT sub = 0xFFFFFFFF) {
    return { p, sub, D3D12_BARRIER_SYNC_ALL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE };
}
inline GpuTextureUsage TextureUsageCopySource(CTextureResource* p, UINT sub = 0xFFFFFFFF) {
    return { p, sub, D3D12_BARRIER_SYNC_COPY, D3D12_BARRIER_ACCESS_COPY_SOURCE };
}
inline GpuTextureUsage TextureUsageCopyDest(CTextureResource* p, UINT sub = 0xFFFFFFFF) {
    return { p, sub, D3D12_BARRIER_SYNC_COPY, D3D12_BARRIER_ACCESS_COPY_DEST };
}
inline GpuTextureUsage TextureUsageUnorderedAccess(CTextureResource* p, UINT sub = 0xFFFFFFFF) {
    return { p, sub, D3D12_BARRIER_SYNC_COMPUTE_SHADING, D3D12_BARRIER_ACCESS_UNORDERED_ACCESS };
}
// A layout-only usage handing the back buffer to DXGI, which presents from COMMON
inline GpuTextureUsage TextureUsagePresent(CTextureResource* p) {
    return { p, 0xFFFFFFFF, D3D12_BARRIER_SYNC_NONE, D3D12_BARRIER_ACCESS_NO_ACCESS,
             D3D12_BARRIER_LAYOUT_COMMON };
}

// Buffer usages
inline GpuBufferUsage BufferUsageVertexBuffer(CResource* p) {
    return { p, D3D12_BARRIER_SYNC_VERTEX_SHADING, D3D12_BARRIER_ACCESS_VERTEX_BUFFER };
}
inline GpuBufferUsage BufferUsageIndexBuffer(CResource* p) {
    return { p, D3D12_BARRIER_SYNC_INDEX_INPUT, D3D12_BARRIER_ACCESS_INDEX_BUFFER };
}
inline GpuBufferUsage BufferUsageConstantBuffer(CResource* p) {
    return { p, D3D12_BARRIER_SYNC_ALL_SHADING, D3D12_BARRIER_ACCESS_CONSTANT_BUFFER };
}
inline GpuBufferUsage BufferUsageCopySource(CResource* p) {
    return { p, D3D12_BARRIER_SYNC_COPY, D3D12_BARRIER_ACCESS_COPY_SOURCE };
}
inline GpuBufferUsage BufferUsageCopyDest(CResource* p) {
    return { p, D3D12_BARRIER_SYNC_COPY, D3D12_BARRIER_ACCESS_COPY_DEST };
}
inline GpuBufferUsage BufferUsageUnorderedAccess(CResource* p) {
    return { p, D3D12_BARRIER_SYNC_COMPUTE_SHADING, D3D12_BARRIER_ACCESS_UNORDERED_ACCESS };
}
inline GpuBufferUsage BufferUsageIndirectArgument(CResource* p) {
    return { p, D3D12_BARRIER_SYNC_EXECUTE_INDIRECT, D3D12_BARRIER_ACCESS_INDIRECT_ARGUMENT };
}

} // namespace Canvas
