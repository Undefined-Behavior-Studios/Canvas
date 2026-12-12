//================================================================================================
// GpuTask.cpp - GPU task graph: a usage-derived dependency graph of GPU tasks
//================================================================================================

#include "pch.h"
#include "GpuTask.h"

#include <stdexcept>

namespace Canvas
{

namespace
{
constexpr UINT kAllSubresources = 0xFFFFFFFF;

constexpr D3D12_BARRIER_ACCESS kWriteAccess =
    D3D12_BARRIER_ACCESS_RENDER_TARGET |
    D3D12_BARRIER_ACCESS_DEPTH_STENCIL_WRITE |
    D3D12_BARRIER_ACCESS_UNORDERED_ACCESS |
    D3D12_BARRIER_ACCESS_COPY_DEST |
    D3D12_BARRIER_ACCESS_RESOLVE_DEST |
    D3D12_BARRIER_ACCESS_STREAM_OUTPUT |
    D3D12_BARRIER_ACCESS_RAYTRACING_ACCELERATION_STRUCTURE_WRITE |
    D3D12_BARRIER_ACCESS_VIDEO_DECODE_WRITE |
    D3D12_BARRIER_ACCESS_VIDEO_PROCESS_WRITE |
    D3D12_BARRIER_ACCESS_VIDEO_ENCODE_WRITE;

constexpr D3D12_BARRIER_ACCESS kDepthStencilAccess =
    D3D12_BARRIER_ACCESS_DEPTH_STENCIL_WRITE | D3D12_BARRIER_ACCESS_DEPTH_STENCIL_READ;

constexpr D3D12_BARRIER_ACCESS kReadLayoutAccess =
    D3D12_BARRIER_ACCESS_SHADER_RESOURCE |
    D3D12_BARRIER_ACCESS_COPY_SOURCE |
    D3D12_BARRIER_ACCESS_DEPTH_STENCIL_READ |
    D3D12_BARRIER_ACCESS_RESOLVE_SOURCE |
    D3D12_BARRIER_ACCESS_SHADING_RATE_SOURCE;

// Combines two accesses of one resource.  ACCESS_NO_ACCESS is a sentinel, not a bit, so a real
// access replaces it, and only real accesses are ORed together.
D3D12_BARRIER_ACCESS MergeAccess(D3D12_BARRIER_ACCESS existing, D3D12_BARRIER_ACCESS added)
{
    if (existing == D3D12_BARRIER_ACCESS_NO_ACCESS)
        return added;
    if (added == D3D12_BARRIER_ACCESS_NO_ACCESS)
        return existing;
    return existing | added;
}

bool IsWrite(D3D12_BARRIER_ACCESS access)
{
    return access != D3D12_BARRIER_ACCESS_NO_ACCESS && (access & kWriteAccess) != 0;
}

// Whether every access is made by raster commands, which complete in call order: render-target
// access, or depth-stencil access
bool IsRasterAccess(D3D12_BARRIER_ACCESS access)
{
    if (access == D3D12_BARRIER_ACCESS_NO_ACCESS)
        return false;
    return access == D3D12_BARRIER_ACCESS_RENDER_TARGET || (access & ~kDepthStencilAccess) == 0;
}

// Whether two raster accesses can share an epoch with no barrier: both render-target, or both
// depth-stencil
bool SameRasterTarget(D3D12_BARRIER_ACCESS a, D3D12_BARRIER_ACCESS b)
{
    if (a == D3D12_BARRIER_ACCESS_RENDER_TARGET || b == D3D12_BARRIER_ACCESS_RENDER_TARGET)
        return a == b;
    return (a & ~kDepthStencilAccess) == 0 && (b & ~kDepthStencilAccess) == 0;
}

// The accesses a layout allows, from the Layout Access Compatibility table of the D3D12
// Enhanced Barriers spec
D3D12_BARRIER_ACCESS LayoutAccesses(D3D12_BARRIER_LAYOUT layout)
{
    switch (layout)
    {
    case D3D12_BARRIER_LAYOUT_COMMON:
        return D3D12_BARRIER_ACCESS_SHADER_RESOURCE | D3D12_BARRIER_ACCESS_COPY_DEST | D3D12_BARRIER_ACCESS_COPY_SOURCE;
    case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COMMON:
    case D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_COMMON:
        return D3D12_BARRIER_ACCESS_SHADER_RESOURCE | D3D12_BARRIER_ACCESS_COPY_DEST | D3D12_BARRIER_ACCESS_COPY_SOURCE |
               D3D12_BARRIER_ACCESS_UNORDERED_ACCESS;
    case D3D12_BARRIER_LAYOUT_GENERIC_READ:
    case D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_GENERIC_READ:
        return D3D12_BARRIER_ACCESS_SHADER_RESOURCE | D3D12_BARRIER_ACCESS_COPY_SOURCE;
    case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_GENERIC_READ:
        return kReadLayoutAccess;
    case D3D12_BARRIER_LAYOUT_RENDER_TARGET:
        return D3D12_BARRIER_ACCESS_RENDER_TARGET;
    case D3D12_BARRIER_LAYOUT_UNORDERED_ACCESS:
    case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_UNORDERED_ACCESS:
    case D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_UNORDERED_ACCESS:
        return D3D12_BARRIER_ACCESS_UNORDERED_ACCESS;
    case D3D12_BARRIER_LAYOUT_DEPTH_STENCIL_WRITE:
        return kDepthStencilAccess;
    case D3D12_BARRIER_LAYOUT_DEPTH_STENCIL_READ:
        return D3D12_BARRIER_ACCESS_DEPTH_STENCIL_READ;
    case D3D12_BARRIER_LAYOUT_SHADER_RESOURCE:
    case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_SHADER_RESOURCE:
    case D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_SHADER_RESOURCE:
        return D3D12_BARRIER_ACCESS_SHADER_RESOURCE;
    case D3D12_BARRIER_LAYOUT_COPY_SOURCE:
    case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COPY_SOURCE:
    case D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_COPY_SOURCE:
        return D3D12_BARRIER_ACCESS_COPY_SOURCE;
    case D3D12_BARRIER_LAYOUT_COPY_DEST:
    case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COPY_DEST:
    case D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_COPY_DEST:
        return D3D12_BARRIER_ACCESS_COPY_DEST;
    case D3D12_BARRIER_LAYOUT_RESOLVE_SOURCE:
        return D3D12_BARRIER_ACCESS_RESOLVE_SOURCE;
    case D3D12_BARRIER_LAYOUT_RESOLVE_DEST:
        return D3D12_BARRIER_ACCESS_RESOLVE_DEST;
    case D3D12_BARRIER_LAYOUT_SHADING_RATE_SOURCE:
        return D3D12_BARRIER_ACCESS_SHADING_RATE_SOURCE;
    case D3D12_BARRIER_LAYOUT_VIDEO_DECODE_READ:
        return D3D12_BARRIER_ACCESS_VIDEO_DECODE_READ;
    case D3D12_BARRIER_LAYOUT_VIDEO_DECODE_WRITE:
        return D3D12_BARRIER_ACCESS_VIDEO_DECODE_WRITE;
    case D3D12_BARRIER_LAYOUT_VIDEO_PROCESS_READ:
        return D3D12_BARRIER_ACCESS_VIDEO_PROCESS_READ;
    case D3D12_BARRIER_LAYOUT_VIDEO_PROCESS_WRITE:
        return D3D12_BARRIER_ACCESS_VIDEO_PROCESS_WRITE;
    case D3D12_BARRIER_LAYOUT_VIDEO_ENCODE_READ:
        return D3D12_BARRIER_ACCESS_VIDEO_ENCODE_READ;
    case D3D12_BARRIER_LAYOUT_VIDEO_ENCODE_WRITE:
        return D3D12_BARRIER_ACCESS_VIDEO_ENCODE_WRITE;
    default:
        return D3D12_BARRIER_ACCESS_COMMON;  // no access bits
    }
}

bool LayoutAllows(D3D12_BARRIER_LAYOUT layout, D3D12_BARRIER_ACCESS access)
{
    if (access == D3D12_BARRIER_ACCESS_NO_ACCESS)
        return true;
    return (access & ~LayoutAccesses(layout)) == 0;
}

// The layout a direct-queue graph gives an epoch with these accesses and no declared layout, or
// none when no layout allows them all
std::optional<D3D12_BARRIER_LAYOUT> DeriveLayout(D3D12_BARRIER_ACCESS access)
{
    switch (access)
    {
    case D3D12_BARRIER_ACCESS_RENDER_TARGET:        return D3D12_BARRIER_LAYOUT_RENDER_TARGET;
    case D3D12_BARRIER_ACCESS_DEPTH_STENCIL_READ:   return D3D12_BARRIER_LAYOUT_DEPTH_STENCIL_READ;
    case D3D12_BARRIER_ACCESS_UNORDERED_ACCESS:     return D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_UNORDERED_ACCESS;
    case D3D12_BARRIER_ACCESS_COPY_DEST:            return D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COPY_DEST;
    case D3D12_BARRIER_ACCESS_RESOLVE_DEST:         return D3D12_BARRIER_LAYOUT_RESOLVE_DEST;
    case D3D12_BARRIER_ACCESS_SHADER_RESOURCE:      return D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_SHADER_RESOURCE;
    case D3D12_BARRIER_ACCESS_COPY_SOURCE:          return D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COPY_SOURCE;
    case D3D12_BARRIER_ACCESS_RESOLVE_SOURCE:       return D3D12_BARRIER_LAYOUT_RESOLVE_SOURCE;
    case D3D12_BARRIER_ACCESS_SHADING_RATE_SOURCE:  return D3D12_BARRIER_LAYOUT_SHADING_RATE_SOURCE;
    default:
        break;
    }
    if ((access & D3D12_BARRIER_ACCESS_DEPTH_STENCIL_WRITE) != 0 && (access & ~kDepthStencilAccess) == 0)
        return D3D12_BARRIER_LAYOUT_DEPTH_STENCIL_WRITE;
    if (access != D3D12_BARRIER_ACCESS_NO_ACCESS && (access & ~kReadLayoutAccess) == 0)
        return D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_GENERIC_READ;
    return std::nullopt;
}

// ACCESS_COMMON covers every access, writes included, so a usage that declares it can't say
// whether the task writes.  A usage declares explicit access bits instead.  SYNC_NONE pairs with
// ACCESS_NO_ACCESS.
void CheckSyncAndAccess(const CGpuTask& task, D3D12_BARRIER_SYNC sync, D3D12_BARRIER_ACCESS access, const char* caller)
{
    if (access == D3D12_BARRIER_ACCESS_COMMON)
    {
        throw std::invalid_argument(std::string(caller) + ": task '" + task.Name +
            "' declares ACCESS_COMMON; a usage declares explicit access bits");
    }
    if ((sync == D3D12_BARRIER_SYNC_NONE) != (access == D3D12_BARRIER_ACCESS_NO_ACCESS))
    {
        throw std::invalid_argument(std::string(caller) + ": task '" + task.Name +
            "' declares SYNC_NONE without ACCESS_NO_ACCESS, or ACCESS_NO_ACCESS without SYNC_NONE");
    }
}

D3D12_TEXTURE_BARRIER MakeTextureBarrier(ID3D12Resource* pResource, UINT subresources)
{
    D3D12_TEXTURE_BARRIER barrier = {};
    barrier.SyncBefore = D3D12_BARRIER_SYNC_NONE;
    barrier.SyncAfter = D3D12_BARRIER_SYNC_NONE;
    barrier.AccessBefore = D3D12_BARRIER_ACCESS_NO_ACCESS;
    barrier.AccessAfter = D3D12_BARRIER_ACCESS_NO_ACCESS;
    barrier.LayoutBefore = D3D12_BARRIER_LAYOUT_UNDEFINED;
    barrier.LayoutAfter = D3D12_BARRIER_LAYOUT_UNDEFINED;
    barrier.pResource = pResource;
    barrier.Subresources.IndexOrFirstMipLevel = subresources;
    barrier.Flags = D3D12_TEXTURE_BARRIER_FLAG_NONE;
    return barrier;
}
} // namespace

//================================================================================================
// CGpuTaskArena
//================================================================================================

CGpuTaskArena::~CGpuTaskArena()
{
    Clear();
}

void* CGpuTaskArena::Allocate(size_t size, size_t alignment)
{
    for (;;)
    {
        if (m_BlockIndex < m_Blocks.size())
        {
            Block& block = m_Blocks[m_BlockIndex];
            const uintptr_t base = reinterpret_cast<uintptr_t>(block.pData.get());
            const uintptr_t aligned = (base + m_Offset + alignment - 1) & ~(uintptr_t(alignment) - 1);
            const size_t offset = static_cast<size_t>(aligned - base);
            if (offset + size <= block.Size)
            {
                m_Offset = offset + size;
                return block.pData.get() + offset;
            }
            ++m_BlockIndex;
            m_Offset = 0;
            continue;
        }

        const size_t blockSize = (std::max)(kBlockSize, size + alignment);
        m_Blocks.push_back({ std::make_unique<std::byte[]>(blockSize), blockSize });
    }
}

void CGpuTaskArena::Clear()
{
    for (auto it = m_Destructors.rbegin(); it != m_Destructors.rend(); ++it)
        it->pDestroy(it->pObject);
    m_Destructors.clear();
    m_BlockIndex = 0;
    m_Offset = 0;
}

void CGpuTaskArena::Release()
{
    Clear();
    m_Blocks.clear();
    m_Blocks.shrink_to_fit();
    m_Destructors.shrink_to_fit();
}

//================================================================================================
// CGpuTaskGraph
//================================================================================================

CGpuTaskGraph::CGpuTaskGraph() = default;
CGpuTaskGraph::~CGpuTaskGraph() = default;

//------------------------------------------------------------------------------------------------
// Initialization
//------------------------------------------------------------------------------------------------

void CGpuTaskGraph::Init(ID3D12Device* pDevice, ID3D12CommandQueue* pCommandQueue, CCommandAllocatorPool* pAllocatorPool)
{
    m_pCommandQueue = pCommandQueue;
    m_pAllocatorPool = pAllocatorPool;

    pAllocatorPool->SwapAllocator(m_pWorkAllocator, 0, 0);

    pDevice->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, m_pWorkAllocator, nullptr, IID_PPV_ARGS(&m_pWorkCL));
    m_pWorkCL->Close();
    m_pWorkCL->QueryInterface(IID_PPV_ARGS(&m_pWorkCL7));
}

//------------------------------------------------------------------------------------------------
// Build
//------------------------------------------------------------------------------------------------

CGpuTask& CGpuTaskGraph::CreateTask(const char* name)
{
    // A reused task slot holds a new task, so the index can't describe it
    m_pIndexedTask = nullptr;

    CGpuTask& task = m_TaskCount < m_Tasks.size() ? m_Tasks[m_TaskCount] : m_Tasks.emplace_back();
    task.Name = name ? name : "";
    task.Index = m_TaskCount++;
    task.TextureUsages.clear();
    task.BufferUsages.clear();
    task.m_pInvoke = nullptr;
    task.m_pFunction = nullptr;
    task.m_Inserted = false;
    task.m_FirstDependency = task.m_DependencyCount = 0;
    task.m_FirstTextureBarrier = task.m_TextureBarrierCount = 0;
    task.m_FirstBufferBarrier = task.m_BufferBarrierCount = 0;
    return task;
}

void CGpuTaskGraph::DeclareTextureUsage(
    CGpuTask& task,
    CTextureResource* pSurface,
    D3D12_BARRIER_SYNC sync,
    D3D12_BARRIER_ACCESS access,
    UINT subresources)
{
    DeclareTextureUsage(task, GpuTextureUsage{ pSurface, subresources, sync, access, std::nullopt });
}

void CGpuTaskGraph::DeclareTextureUsage(CGpuTask& task, const GpuTextureUsage& usage)
{
    assert(usage.pSurface != nullptr);
    if (task.m_Inserted)
        throw std::invalid_argument("DeclareTextureUsage: task '" + task.Name + "' is already in the graph");
    CheckSyncAndAccess(task, usage.Sync, usage.Access, "DeclareTextureUsage");
    if (usage.Subresources != kAllSubresources && usage.Subresources >= usage.pSurface->m_NumSubresources)
    {
        throw std::invalid_argument("DeclareTextureUsage: task '" + task.Name +
            "' declares a subresource past the texture's last");
    }
    if (usage.Access == D3D12_BARRIER_ACCESS_NO_ACCESS && !usage.Layout)
    {
        throw std::invalid_argument("DeclareTextureUsage: task '" + task.Name +
            "' declares a layout-only usage with no layout");
    }

    IndexTask(task);
    ID3D12Resource* pResource = usage.pSurface->GetD3DResource();
    const UsageKey key = { pResource, usage.Subresources };
    if (auto it = m_UsageIndex.find(key); it != m_UsageIndex.end())
    {
        GpuTextureUsage& existing = task.TextureUsages[it->second];
        if (usage.Layout && existing.Layout && *usage.Layout != *existing.Layout)
        {
            throw std::invalid_argument("DeclareTextureUsage: task '" + task.Name +
                "' declares one subresource in two layouts");
        }
        if (usage.Layout)
            existing.Layout = usage.Layout;
        existing.Sync |= usage.Sync;
        existing.Access = MergeAccess(existing.Access, usage.Access);
        return;
    }

    // A task has one usage per subresource, so it declares a texture whole or per subresource
    const bool whole = usage.Subresources == kAllSubresources;
    const auto [modeIt, firstOfTexture] = m_IndexedTextureWhole.try_emplace(pResource, whole);
    if (!firstOfTexture && modeIt->second != whole)
    {
        throw std::invalid_argument("DeclareTextureUsage: task '" + task.Name +
            "' declares a texture both whole and per subresource");
    }

    task.TextureUsages.push_back(usage);
    m_UsageIndex.emplace(key, task.TextureUsages.size() - 1);
}

void CGpuTaskGraph::DeclareBufferUsage(
    CGpuTask& task,
    CResource* pBuffer,
    D3D12_BARRIER_SYNC sync,
    D3D12_BARRIER_ACCESS access)
{
    DeclareBufferUsage(task, GpuBufferUsage{ pBuffer, sync, access });
}

void CGpuTaskGraph::DeclareBufferUsage(CGpuTask& task, const GpuBufferUsage& usage)
{
    assert(usage.pBuffer != nullptr);
    if (task.m_Inserted)
        throw std::invalid_argument("DeclareBufferUsage: task '" + task.Name + "' is already in the graph");
    CheckSyncAndAccess(task, usage.Sync, usage.Access, "DeclareBufferUsage");

    IndexTask(task);
    const UsageKey key = { usage.pBuffer->GetD3DResource(), kAllSubresources };
    if (auto it = m_UsageIndex.find(key); it != m_UsageIndex.end())
    {
        GpuBufferUsage& existing = task.BufferUsages[it->second];
        existing.Sync |= usage.Sync;
        existing.Access = MergeAccess(existing.Access, usage.Access);
        return;
    }

    task.BufferUsages.push_back(usage);
    m_UsageIndex.emplace(key, task.BufferUsages.size() - 1);
}

size_t CGpuTaskGraph::UsageKeyHash::operator()(const UsageKey& key) const
{
    size_t hash = std::hash<const void*>()(key.pResource);
    hash ^= std::hash<UINT>()(key.Subresources) + 0x9e3779b97f4a7c15ull + (hash << 6) + (hash >> 2);
    return hash;
}

void CGpuTaskGraph::IndexTask(const CGpuTask& task)
{
    if (m_pIndexedTask == &task)
        return;

    m_UsageIndex.clear();
    m_IndexedTextureWhole.clear();
    for (size_t i = 0; i < task.TextureUsages.size(); ++i)
    {
        const GpuTextureUsage& usage = task.TextureUsages[i];
        ID3D12Resource* pResource = usage.pSurface->GetD3DResource();
        m_UsageIndex.emplace(UsageKey{ pResource, usage.Subresources }, i);
        m_IndexedTextureWhole.try_emplace(pResource, usage.Subresources == kAllSubresources);
    }
    for (size_t i = 0; i < task.BufferUsages.size(); ++i)
        m_UsageIndex.emplace(UsageKey{ task.BufferUsages[i].pBuffer->GetD3DResource(), kAllSubresources }, i);
    m_pIndexedTask = &task;
}

void CGpuTaskGraph::InsertTask(CGpuTask& task)
{
    if (task.m_Inserted)
        throw std::invalid_argument("InsertTask: task '" + task.Name + "' is already in the graph");

    // A task is a chunk of GPU work with a known resource footprint, so it declares at least
    // one usage
    if (task.TextureUsages.empty() && task.BufferUsages.empty())
        throw std::invalid_argument("InsertTask: task '" + task.Name + "' declares no usages");

    for (const GpuTextureUsage& usage : task.TextureUsages)
    {
        if (usage.Layout ? !LayoutAllows(*usage.Layout, usage.Access) : !DeriveLayout(usage.Access))
        {
            throw std::invalid_argument("InsertTask: task '" + task.Name +
                "' declares a texture access that " + (usage.Layout ? "its declared layout doesn't allow" : "no layout allows"));
        }

        // A layout-only usage is valid only as a subresource's first usage in the graph, where
        // the fixup barrier applies it
        if (usage.Access != D3D12_BARRIER_ACCESS_NO_ACCESS)
            continue;
        auto it = m_Used.find(usage.pSurface->GetD3DResource());
        if (it == m_Used.end())
            continue;
        const UsedSubresources& used = it->second;
        const bool usedEarlier = used.All ||
            (usage.Subresources == kAllSubresources
                ? std::find(used.Subresources.begin(), used.Subresources.end(), true) != used.Subresources.end()
                : used.Subresources[usage.Subresources]);
        if (usedEarlier)
        {
            throw std::invalid_argument("InsertTask: task '" + task.Name +
                "' declares a layout-only usage of a subresource used earlier in the graph");
        }
    }

    for (const GpuTextureUsage& usage : task.TextureUsages)
    {
        UsedSubresources& used = m_Used[usage.pSurface->GetD3DResource()];
        if (usage.Subresources == kAllSubresources)
        {
            used.All = true;
        }
        else
        {
            used.Subresources.resize(usage.pSurface->m_NumSubresources, false);
            used.Subresources[usage.Subresources] = true;
        }
    }

    m_Order.push_back(task.Index);
    task.m_Inserted = true;
    m_Compiled = false;
}

bool CGpuTaskGraph::IsEmpty() const
{
    return m_Order.empty();
}

//------------------------------------------------------------------------------------------------
// Compile
//------------------------------------------------------------------------------------------------

void CGpuTaskGraph::Compile()
{
    if (m_Compiled)
        return;
    ClearCompiled();

    for (uint32_t index : m_Order)
    {
        CGpuTask& task = m_Tasks[index];
        task.m_FirstDependency = static_cast<uint32_t>(m_Dependencies.size());
        task.m_FirstTextureBarrier = static_cast<uint32_t>(m_TextureBarriers.size());
        task.m_FirstBufferBarrier = static_cast<uint32_t>(m_BufferBarriers.size());

        for (const GpuTextureUsage& usage : task.TextureUsages)
            ApplyTextureUsage(task, usage);
        for (const GpuBufferUsage& usage : task.BufferUsages)
            ApplyBufferUsage(task, usage);

        task.m_DependencyCount = static_cast<uint32_t>(m_Dependencies.size()) - task.m_FirstDependency;
        task.m_TextureBarrierCount = static_cast<uint32_t>(m_TextureBarriers.size()) - task.m_FirstTextureBarrier;
        task.m_BufferBarrierCount = static_cast<uint32_t>(m_BufferBarriers.size()) - task.m_FirstBufferBarrier;
    }

    // Each barrier waits for the whole epoch before it, which was known when the barrier was
    // placed, and syncs with the whole epoch after it, which is known only now
    for (uint32_t e = 0; e < m_EpochCount; ++e)
    {
        Epoch& epoch = m_Epochs[e];
        if (epoch.IsTexture)
            ResolveLayout(epoch);
        if (epoch.Barrier == kNone)
            continue;
        if (epoch.IsTexture)
        {
            D3D12_TEXTURE_BARRIER& barrier = m_TextureBarriers[epoch.Barrier];
            barrier.SyncAfter = epoch.Sync;
            barrier.AccessAfter = epoch.Access;
            barrier.LayoutAfter = epoch.Layout;
        }
        else
        {
            D3D12_BUFFER_BARRIER& barrier = m_BufferBarriers[epoch.Barrier];
            barrier.SyncAfter = epoch.Sync;
            barrier.AccessAfter = epoch.Access;
        }
    }

    // A fixup is the boundary between the scope entry and a first epoch.  The previous ECL scope
    // is complete, so it waits for nothing.
    for (const Fixup& fixup : m_Fixups)
    {
        const Epoch& epoch = m_Epochs[fixup.Epoch];
        if (epoch.Committed == epoch.Layout)
            continue;
        D3D12_TEXTURE_BARRIER barrier = MakeTextureBarrier(fixup.pSurface->GetD3DResource(), fixup.Subresources);
        barrier.SyncAfter = epoch.Sync;
        barrier.AccessAfter = epoch.Access;
        barrier.LayoutBefore = epoch.Committed;
        barrier.LayoutAfter = epoch.Layout;
        m_FixupBarriers.push_back(barrier);
    }

    // Each subresource ends in its final epoch's layout
    for (uint32_t s = 0; s < m_TextureStateCount; ++s)
    {
        TextureState& state = m_TextureStates[s];
        const UINT numSubresources = state.pSurface->m_NumSubresources;
        if (state.Slots.size() == 1)
        {
            state.Final = SubresourceLayout(m_Epochs[state.Slots[0]].Layout, numSubresources);
            continue;
        }
        state.Final = state.pSurface->m_CurrentLayout;
        for (UINT sub = 0; sub < numSubresources; ++sub)
        {
            if (state.Slots[sub] != kNone)
                state.Final.SetLayout(sub, m_Epochs[state.Slots[sub]].Layout, numSubresources);
        }
        state.Final.TryCollapse();
    }

    m_Compiled = true;
}

CGpuTaskGraph::TextureState& CGpuTaskGraph::GetTextureState(CTextureResource* pSurface)
{
    const auto [it, isNew] = m_TextureStateIndex.try_emplace(pSurface->GetD3DResource(), m_TextureStateCount);
    if (!isNew)
        return m_TextureStates[it->second];

    if (m_TextureStateCount == m_TextureStates.size())
        m_TextureStates.emplace_back();
    TextureState& state = m_TextureStates[m_TextureStateCount++];
    state.pSurface = pSurface;

    // Subresources committed in different layouts each need their own fixup, so their states
    // start separate
    const bool uniform = pSurface->m_NumSubresources == 1 || pSurface->m_CurrentLayout.m_AllSame;
    state.Slots.assign(uniform ? 1 : pSurface->m_NumSubresources, kNone);
    return state;
}

void CGpuTaskGraph::ApplyTextureUsage(const CGpuTask& task, const GpuTextureUsage& usage)
{
    TextureState& state = GetTextureState(usage.pSurface);
    const UINT numSubresources = usage.pSurface->m_NumSubresources;

    if (usage.Subresources == kAllSubresources)
    {
        // Subresources back in one epoch share one state again
        if (state.Slots.size() > 1 && state.Slots[0] != kNone &&
            std::all_of(state.Slots.begin(), state.Slots.end(), [&](uint32_t e) { return e == state.Slots[0]; }))
        {
            state.Slots.resize(1);
        }

        if (state.Slots.size() == 1)
        {
            ApplyTextureSlot(task, usage, state, 0, kAllSubresources);
        }
        else
        {
            // A whole-texture usage reads and updates every subresource's state
            for (UINT sub = 0; sub < numSubresources; ++sub)
                ApplyTextureSlot(task, usage, state, sub, sub);
        }
        return;
    }

    if (state.Slots.size() == 1 && numSubresources > 1)
    {
        const uint32_t shared = state.Slots[0];
        state.Slots.assign(numSubresources, shared);
    }
    ApplyTextureSlot(task, usage, state, state.Slots.size() == 1 ? 0 : usage.Subresources, usage.Subresources);
}

void CGpuTaskGraph::ApplyTextureSlot(const CGpuTask& task, const GpuTextureUsage& usage, TextureState& state,
    size_t slot, UINT subresources)
{
    ID3D12Resource* pResource = usage.pSurface->GetD3DResource();
    const bool raster = IsRasterAccess(usage.Access);
    m_DependencyScanStart = m_Dependencies.size();
    const uint32_t current = state.Slots[slot];

    // First use: the usage starts the subresource's first epoch, which the fixup barrier opens
    if (current == kNone)
    {
        const uint32_t e = NewEpoch();
        Epoch& epoch = m_Epochs[e];
        epoch.IsTexture = true;
        epoch.First = true;
        epoch.Committed = usage.pSurface->m_CurrentLayout.GetLayout(subresources == kAllSubresources ? 0 : subresources);
        StartEpoch(e, task, &usage, usage.Sync, usage.Access, usage.Layout, raster);
        m_Fixups.push_back({ usage.pSurface, subresources, e });
        AddDependency(task, GpuTaskDependency::ScopeEntry, pResource, subresources);
        state.Slots[slot] = e;
        return;
    }

    // A whole-texture usage reaches an epoch that several subresources share once per
    // subresource; the first visit already applied it
    {
        const Epoch& epoch = m_Epochs[current];
        if (!epoch.Members.empty() && epoch.Members.back().pUsage == &usage)
            return;
        if (CanJoin(epoch, usage.Access, usage.Layout, raster))
        {
            JoinEpoch(current, task, &usage, usage.Sync, usage.Access, usage.Layout, pResource, subresources);
            return;
        }
    }

    // New barrier, new epoch
    ResolveLayout(m_Epochs[current]);
    m_Epochs[current].Left = true;
    D3D12_TEXTURE_BARRIER barrier = MakeTextureBarrier(pResource, subresources);
    barrier.SyncBefore = m_Epochs[current].Sync;
    barrier.AccessBefore = m_Epochs[current].Access;
    barrier.LayoutBefore = m_Epochs[current].Layout;
    m_TextureBarriers.push_back(barrier);

    const uint32_t e = NewEpoch();
    Epoch& epoch = m_Epochs[e];
    epoch.IsTexture = true;
    epoch.Predecessor = current;
    epoch.Barrier = static_cast<uint32_t>(m_TextureBarriers.size() - 1);
    StartEpoch(e, task, &usage, usage.Sync, usage.Access, usage.Layout, raster);
    AddPredecessorDependencies(task, e, pResource, subresources);
    state.Slots[slot] = e;
}

void CGpuTaskGraph::ApplyBufferUsage(const CGpuTask& task, const GpuBufferUsage& usage)
{
    ID3D12Resource* pResource = usage.pBuffer->GetD3DResource();
    const auto [it, isNew] = m_BufferEpochs.try_emplace(pResource, kNone);
    m_DependencyScanStart = m_Dependencies.size();

    // A buffer has no layout, so its first use needs no barrier
    if (isNew)
    {
        const uint32_t e = NewEpoch();
        m_Epochs[e].First = true;
        StartEpoch(e, task, &usage, usage.Sync, usage.Access, std::nullopt, false);
        AddDependency(task, GpuTaskDependency::ScopeEntry, pResource, kAllSubresources);
        it->second = e;
        return;
    }

    const uint32_t current = it->second;
    if (CanJoin(m_Epochs[current], usage.Access, std::nullopt, false))
    {
        JoinEpoch(current, task, &usage, usage.Sync, usage.Access, std::nullopt, pResource, kAllSubresources);
        return;
    }

    m_Epochs[current].Left = true;
    D3D12_BUFFER_BARRIER barrier = {};
    barrier.SyncBefore = m_Epochs[current].Sync;
    barrier.AccessBefore = m_Epochs[current].Access;
    barrier.pResource = pResource;
    barrier.Offset = 0;
    barrier.Size = UINT64_MAX;
    m_BufferBarriers.push_back(barrier);

    const uint32_t e = NewEpoch();
    Epoch& epoch = m_Epochs[e];
    epoch.Predecessor = current;
    epoch.Barrier = static_cast<uint32_t>(m_BufferBarriers.size() - 1);
    StartEpoch(e, task, &usage, usage.Sync, usage.Access, std::nullopt, false);
    AddPredecessorDependencies(task, e, pResource, kAllSubresources);
    it->second = e;
}

uint32_t CGpuTaskGraph::NewEpoch()
{
    if (m_EpochCount == m_Epochs.size())
        m_Epochs.emplace_back();
    Epoch& epoch = m_Epochs[m_EpochCount];
    std::vector<Epoch::Member> members = std::move(epoch.Members);
    members.clear();
    epoch = Epoch{};
    epoch.Members = std::move(members);
    return m_EpochCount++;
}

void CGpuTaskGraph::StartEpoch(uint32_t e, const CGpuTask& task, const void* pUsage, D3D12_BARRIER_SYNC sync,
    D3D12_BARRIER_ACCESS access, const std::optional<D3D12_BARRIER_LAYOUT>& layout, bool raster)
{
    Epoch& epoch = m_Epochs[e];
    const bool write = IsWrite(access);
    epoch.Sync = sync;
    epoch.Access = access;
    epoch.HasWrite = write;
    epoch.Raster = raster && write;
    epoch.Declared = layout;
    epoch.Members.push_back({ task.Index, write, pUsage });
}

bool CGpuTaskGraph::CanJoin(const Epoch& epoch, D3D12_BARRIER_ACCESS access,
    const std::optional<D3D12_BARRIER_LAYOUT>& layout, bool raster)
{
    // Once a barrier on one of a texture's subresources leaves an epoch the subresources share,
    // the epoch's sync and access are fixed: the barrier that opened the epoch, which covers
    // every subresource, ends at the sync and access the leaving barrier starts from
    if (epoch.Left)
        return false;

    if (layout && epoch.Declared && *layout != *epoch.Declared)
        return false;

    // A texture epoch's layout must allow the usage's access too.  Buffers have no layout.
    if (epoch.IsTexture)
    {
        const D3D12_BARRIER_ACCESS merged = MergeAccess(epoch.Access, access);
        const std::optional<D3D12_BARRIER_LAYOUT> declared = layout ? layout : epoch.Declared;
        if (declared ? !LayoutAllows(*declared, merged) : !DeriveLayout(merged))
            return false;
    }

    const bool write = IsWrite(access);

    // A read joins an epoch of reads
    if (!epoch.HasWrite && !write)
        return true;

    // A raster access joins an epoch of raster writes to the same target: call order completes
    // the earlier access first.  Every other write after a write needs a barrier, since only one
    // operation at a time may write a subresource.
    return epoch.Raster && raster && SameRasterTarget(epoch.Access, access);
}

void CGpuTaskGraph::JoinEpoch(uint32_t e, const CGpuTask& task, const void* pUsage, D3D12_BARRIER_SYNC sync,
    D3D12_BARRIER_ACCESS access, const std::optional<D3D12_BARRIER_LAYOUT>& layout,
    ID3D12Resource* pResource, UINT subresources)
{
    // Every task in an epoch depends on the epoch's predecessors, through the barrier that
    // opened it, and a raster access also on the epoch's earlier raster writes, in call order
    AddPredecessorDependencies(task, e, pResource, subresources);
    Epoch& epoch = m_Epochs[e];
    if (epoch.Raster)
    {
        for (const Epoch::Member& member : epoch.Members)
        {
            if (member.Wrote)
                AddDependency(task, member.Task, pResource, subresources);
        }
    }

    const bool write = IsWrite(access);
    epoch.Sync |= sync;
    epoch.Access = MergeAccess(epoch.Access, access);
    epoch.HasWrite = epoch.HasWrite || write;
    if (layout && !epoch.Declared)
        epoch.Declared = layout;
    epoch.Members.push_back({ task.Index, write, pUsage });
}

void CGpuTaskGraph::AddDependency(const CGpuTask& task, uint32_t from, ID3D12Resource* pResource, UINT subresources)
{
    if (from == task.Index)
        return;
    // Only one subresource's application can repeat an edge: its epoch can list a task twice
    for (size_t i = m_DependencyScanStart; i < m_Dependencies.size(); ++i)
    {
        const GpuTaskDependency& dependency = m_Dependencies[i];
        if (dependency.Task == from && dependency.pResource == pResource && dependency.Subresources == subresources)
            return;
    }
    m_Dependencies.push_back({ from, pResource, subresources });
}

void CGpuTaskGraph::AddPredecessorDependencies(const CGpuTask& task, uint32_t e, ID3D12Resource* pResource, UINT subresources)
{
    const uint32_t predecessor = m_Epochs[e].Predecessor;
    if (predecessor == kNone)
    {
        AddDependency(task, GpuTaskDependency::ScopeEntry, pResource, subresources);
        return;
    }
    for (const Epoch::Member& member : m_Epochs[predecessor].Members)
        AddDependency(task, member.Task, pResource, subresources);
}

void CGpuTaskGraph::ResolveLayout(Epoch& epoch)
{
    if (epoch.LayoutResolved)
        return;

    // A declared layout, else the committed layout for a first epoch it allows, else the layout
    // the accesses call for.  InsertTask and CanJoin admit only accesses some layout allows.
    if (epoch.Declared)
    {
        epoch.Layout = *epoch.Declared;
    }
    else if (epoch.First && LayoutAllows(epoch.Committed, epoch.Access) && LayoutAccesses(epoch.Committed) != 0)
    {
        epoch.Layout = epoch.Committed;
    }
    else
    {
        const std::optional<D3D12_BARRIER_LAYOUT> derived = DeriveLayout(epoch.Access);
        if (!derived)
            throw std::logic_error("CGpuTaskGraph: an epoch's accesses have no layout");
        epoch.Layout = *derived;
    }
    epoch.LayoutResolved = true;
}

std::span<const GpuTaskDependency> CGpuTaskGraph::GetDependencies(const CGpuTask& task) const
{
    assert(m_Compiled);
    return { m_Dependencies.data() + task.m_FirstDependency, task.m_DependencyCount };
}

std::span<const D3D12_TEXTURE_BARRIER> CGpuTaskGraph::GetTextureBarriers(const CGpuTask& task) const
{
    assert(m_Compiled);
    return { m_TextureBarriers.data() + task.m_FirstTextureBarrier, task.m_TextureBarrierCount };
}

std::span<const D3D12_BUFFER_BARRIER> CGpuTaskGraph::GetBufferBarriers(const CGpuTask& task) const
{
    assert(m_Compiled);
    return { m_BufferBarriers.data() + task.m_FirstBufferBarrier, task.m_BufferBarrierCount };
}

std::span<const D3D12_TEXTURE_BARRIER> CGpuTaskGraph::GetFixupBarriers() const
{
    assert(m_Compiled);
    return m_FixupBarriers;
}

const SubresourceLayout* CGpuTaskGraph::GetFinalLayout(CTextureResource* pSurface) const
{
    assert(m_Compiled);
    auto it = m_TextureStateIndex.find(pSurface->GetD3DResource());
    return it == m_TextureStateIndex.end() ? nullptr : &m_TextureStates[it->second].Final;
}

//------------------------------------------------------------------------------------------------
// Dispatch
//------------------------------------------------------------------------------------------------

void CGpuTaskGraph::Dispatch()
{
    Compile();

    if (m_Order.empty())
    {
        m_Dispatched = true;
        return;
    }

    HRESULT hr = m_pWorkAllocator->Reset();
    if (FAILED(hr))
        throw _com_error(hr);
    hr = m_pWorkCL->Reset(m_pWorkAllocator, nullptr);
    if (FAILED(hr))
        throw _com_error(hr);
    m_Recording = true;

    if (!m_FixupBarriers.empty())
    {
        D3D12_BARRIER_GROUP group = {};
        group.Type = D3D12_BARRIER_TYPE_TEXTURE;
        group.NumBarriers = static_cast<UINT32>(m_FixupBarriers.size());
        group.pTextureBarriers = m_FixupBarriers.data();
        m_pWorkCL7->Barrier(1, &group);
    }

    for (uint32_t index : m_Order)
    {
        const CGpuTask& task = m_Tasks[index];
        D3D12_BARRIER_GROUP groups[2] = {};
        UINT32 groupCount = 0;
        if (task.m_TextureBarrierCount)
        {
            groups[groupCount].Type = D3D12_BARRIER_TYPE_TEXTURE;
            groups[groupCount].NumBarriers = task.m_TextureBarrierCount;
            groups[groupCount].pTextureBarriers = m_TextureBarriers.data() + task.m_FirstTextureBarrier;
            ++groupCount;
        }
        if (task.m_BufferBarrierCount)
        {
            groups[groupCount].Type = D3D12_BARRIER_TYPE_BUFFER;
            groups[groupCount].NumBarriers = task.m_BufferBarrierCount;
            groups[groupCount].pBufferBarriers = m_BufferBarriers.data() + task.m_FirstBufferBarrier;
            ++groupCount;
        }
        if (groupCount)
            m_pWorkCL7->Barrier(groupCount, groups);

        if (task.m_pInvoke)
            task.m_pInvoke(task.m_pFunction, m_pWorkCL);
    }

    hr = m_pWorkCL->Close();
    if (FAILED(hr))
        throw _com_error(hr);
    m_Recording = false;

    ID3D12CommandList* pLists[] = { m_pWorkCL };
    m_pCommandQueue->ExecuteCommandLists(1, pLists);

    for (uint32_t s = 0; s < m_TextureStateCount; ++s)
        m_TextureStates[s].pSurface->m_CurrentLayout = m_TextureStates[s].Final;

    m_Dispatched = true;
}

//------------------------------------------------------------------------------------------------
// Queries
//------------------------------------------------------------------------------------------------

ID3D12GraphicsCommandList* CGpuTaskGraph::GetWorkCommandList() const
{
    return m_pWorkCL;
}

uint32_t CGpuTaskGraph::GetTaskCount() const
{
    return m_TaskCount;
}

//------------------------------------------------------------------------------------------------
// Lifecycle
//------------------------------------------------------------------------------------------------

void CGpuTaskGraph::ClearCompiled()
{
    m_Compiled = false;
    m_EpochCount = 0;
    m_TextureStateCount = 0;
    m_TextureStateIndex.clear();
    m_BufferEpochs.clear();
    m_Fixups.clear();
    m_Dependencies.clear();
    m_TextureBarriers.clear();
    m_BufferBarriers.clear();
    m_FixupBarriers.clear();
}

void CGpuTaskGraph::ClearGraph()
{
    // The recording functions, and anything they captured, are destroyed here, at the graph
    // boundary
    m_Arena.Clear();
    m_TaskCount = 0;
    m_Order.clear();
    m_Used.clear();
    m_pIndexedTask = nullptr;
    ClearCompiled();
}

void CGpuTaskGraph::Reset(UINT64 fenceValue, UINT64 completedFenceValue)
{
    assert((m_Order.empty() || m_Dispatched) && "CGpuTaskGraph::Reset called without Dispatch");
    ClearGraph();
    if (m_pAllocatorPool)
        m_pAllocatorPool->SwapAllocator(m_pWorkAllocator, fenceValue, completedFenceValue);
    m_Dispatched = false;
}

void CGpuTaskGraph::Discard()
{
    if (m_Recording)
    {
        m_pWorkCL->Close();
        m_Recording = false;
    }
    ClearGraph();
    m_Dispatched = false;
}

void CGpuTaskGraph::ReleaseMemory()
{
    ClearGraph();
    m_Tasks.clear();
    m_Tasks.shrink_to_fit();
    m_Arena.Release();
    m_Used = {};
    m_UsageIndex = {};
    m_IndexedTextureWhole = {};
    m_Epochs.clear();
    m_Epochs.shrink_to_fit();
    m_TextureStates.clear();
    m_TextureStates.shrink_to_fit();
    m_TextureStateIndex = {};
    m_BufferEpochs = {};
    m_Fixups.shrink_to_fit();
    m_Dependencies.shrink_to_fit();
    m_TextureBarriers.shrink_to_fit();
    m_BufferBarriers.shrink_to_fit();
    m_FixupBarriers.shrink_to_fit();
    m_pWorkCL.Release();
    m_pWorkCL7.Release();
    m_pWorkAllocator.Release();
    m_pAllocatorPool = nullptr;
}

} // namespace Canvas
