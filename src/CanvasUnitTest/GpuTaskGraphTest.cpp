#include "pch.h"
#include "GpuTask.h"

namespace CanvasUnitTest
{
namespace
{
//------------------------------------------------------------------------------------------------
// Builds graphs over real D3D12 resources and checks what they compile to: each task's
// dependencies and barriers, the fixup barriers, and the final layouts.  The graphs have no
// command lists, since Compile records nothing.
class GpuTaskGraphTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        CComPtr<ID3D12Device> pDevice;
        ASSERT_TRUE(SUCCEEDED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&pDevice))))
            << "No D3D12 device available";
        ASSERT_TRUE(SUCCEEDED(pDevice->QueryInterface(IID_PPV_ARGS(&m_pDevice))));
    }

    // A 2D texture with mipLevels mips, committed in layout
    std::unique_ptr<CTextureResource> CreateTexture(UINT16 mipLevels, D3D12_BARRIER_LAYOUT layout)
    {
        CD3DX12_RESOURCE_DESC1 desc = CD3DX12_RESOURCE_DESC1::Tex2D(
            DXGI_FORMAT_R8G8B8A8_UNORM, 64, 64, 1, mipLevels, 1, 0,
            D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        CD3DX12_HEAP_PROPERTIES heapProp(D3D12_HEAP_TYPE_DEFAULT);
        CComPtr<ID3D12Resource> pResource;
        HRESULT hr = m_pDevice->CreateCommittedResource3(
            &heapProp, D3D12_HEAP_FLAG_NONE, &desc, layout, nullptr, nullptr, 0, nullptr,
            IID_PPV_ARGS(&pResource));
        EXPECT_TRUE(SUCCEEDED(hr));
        return std::make_unique<CTextureResource>(pResource, layout);
    }

    // A 256-byte buffer
    std::unique_ptr<CResource> CreateBuffer()
    {
        CD3DX12_RESOURCE_DESC1 desc = CD3DX12_RESOURCE_DESC1::Buffer(256, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        CD3DX12_HEAP_PROPERTIES heapProp(D3D12_HEAP_TYPE_DEFAULT);
        CComPtr<ID3D12Resource> pResource;
        HRESULT hr = m_pDevice->CreateCommittedResource3(
            &heapProp, D3D12_HEAP_FLAG_NONE, &desc, D3D12_BARRIER_LAYOUT_UNDEFINED, nullptr, nullptr, 0, nullptr,
            IID_PPV_ARGS(&pResource));
        EXPECT_TRUE(SUCCEEDED(hr));
        return std::make_unique<CResource>(pResource);
    }

    // Creates and inserts a task using one subresource of pTexture (all of them by default),
    // with a declared layout if layout holds one
    CGpuTask &AddTask(
        CTextureResource *pTexture,
        D3D12_BARRIER_SYNC sync,
        D3D12_BARRIER_ACCESS access,
        UINT subresources = 0xFFFFFFFF,
        std::optional<D3D12_BARRIER_LAYOUT> layout = std::nullopt)
    {
        CGpuTask &task = m_Graph.CreateTask();
        m_Graph.DeclareTextureUsage(task, GpuTextureUsage{ pTexture, subresources, sync, access, layout });
        m_Graph.InsertTask(task);
        return task;
    }

    // Creates and inserts a layout-only task, which declares layout and accesses nothing
    CGpuTask &AddLayoutOnlyTask(CTextureResource *pTexture, D3D12_BARRIER_LAYOUT layout, UINT subresources = 0xFFFFFFFF)
    {
        return AddTask(pTexture, D3D12_BARRIER_SYNC_NONE, D3D12_BARRIER_ACCESS_NO_ACCESS, subresources, layout);
    }

    CGpuTask &AddBufferTask(CResource *pBuffer, D3D12_BARRIER_SYNC sync, D3D12_BARRIER_ACCESS access)
    {
        CGpuTask &task = m_Graph.CreateTask();
        m_Graph.DeclareBufferUsage(task, pBuffer, sync, access);
        m_Graph.InsertTask(task);
        return task;
    }

    // The fixup barrier for one subresource of pTexture (0xFFFFFFFF for all of them)
    static const D3D12_TEXTURE_BARRIER *FindBarrier(
        std::span<const D3D12_TEXTURE_BARRIER> barriers, CTextureResource *pTexture, UINT subresource)
    {
        for (const D3D12_TEXTURE_BARRIER &barrier : barriers)
        {
            if (barrier.pResource == pTexture->GetD3DResource() &&
                barrier.Subresources.IndexOrFirstMipLevel == subresource)
                return &barrier;
        }
        return nullptr;
    }

    // Whether task depends on from through a subresource of pResource
    bool DependsOn(const CGpuTask &task, uint32_t from, ID3D12Resource *pResource, UINT subresources = 0xFFFFFFFF) const
    {
        for (const GpuTaskDependency &dependency : m_Graph.GetDependencies(task))
        {
            if (dependency.Task == from && dependency.pResource == pResource && dependency.Subresources == subresources)
                return true;
        }
        return false;
    }

    // Whether task depends on from through anything
    bool DependsOn(const CGpuTask &task, const CGpuTask &from) const
    {
        for (const GpuTaskDependency &dependency : m_Graph.GetDependencies(task))
        {
            if (dependency.Task == from.Index)
                return true;
        }
        return false;
    }

    CComPtr<ID3D12Device10> m_pDevice;
    Canvas::CGpuTaskGraph m_Graph;
};

constexpr D3D12_BARRIER_LAYOUT ShaderResourceLayout = D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_SHADER_RESOURCE;
} // namespace

//------------------------------------------------------------------------------------------------
// A graph that only changes a texture's layout accesses nothing, so its fixup barrier syncs with
// nothing: an ECL scope of barriers alone has no work to synchronize against.
TEST_F(GpuTaskGraphTest, FixupForALayoutOnlyUseSyncsWithNothing)
{
    auto pTexture = CreateTexture(1, D3D12_BARRIER_LAYOUT_COMMON);
    AddLayoutOnlyTask(pTexture.get(), ShaderResourceLayout);
    m_Graph.Compile();

    const auto fixups = m_Graph.GetFixupBarriers();
    ASSERT_EQ(fixups.size(), 1u);
    EXPECT_EQ(fixups[0].LayoutBefore, D3D12_BARRIER_LAYOUT_COMMON);
    EXPECT_EQ(fixups[0].LayoutAfter, ShaderResourceLayout);
    EXPECT_EQ(fixups[0].SyncBefore, D3D12_BARRIER_SYNC_NONE);
    EXPECT_EQ(fixups[0].SyncAfter, D3D12_BARRIER_SYNC_NONE);
    EXPECT_EQ(fixups[0].AccessBefore, D3D12_BARRIER_ACCESS_NO_ACCESS);
    EXPECT_EQ(fixups[0].AccessAfter, D3D12_BARRIER_ACCESS_NO_ACCESS);
}

//------------------------------------------------------------------------------------------------
// A layout-only use places no sync obligation: a read after it in the graph relies on the fixup
// barrier, so the fixup syncs with that read.
TEST_F(GpuTaskGraphTest, FixupAfterALayoutOnlyUseSyncsWithTheReadsThatFollow)
{
    auto pTexture = CreateTexture(1, D3D12_BARRIER_LAYOUT_COMMON);
    AddLayoutOnlyTask(pTexture.get(), ShaderResourceLayout);
    CGpuTask &read = AddTask(pTexture.get(), D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    m_Graph.Compile();

    EXPECT_TRUE(m_Graph.GetTextureBarriers(read).empty());
    const auto fixups = m_Graph.GetFixupBarriers();
    ASSERT_EQ(fixups.size(), 1u);
    EXPECT_EQ(fixups[0].LayoutAfter, ShaderResourceLayout);
    EXPECT_EQ(fixups[0].SyncAfter, D3D12_BARRIER_SYNC_PIXEL_SHADING);
    EXPECT_EQ(fixups[0].AccessAfter, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
}

//------------------------------------------------------------------------------------------------
// Reads stack without barriers between them, so every read before the first in-graph barrier on
// a subresource relies on its fixup barrier, and the fixup syncs with all of them.
TEST_F(GpuTaskGraphTest, FixupSyncsWithEveryStackedRead)
{
    auto pTexture = CreateTexture(1, D3D12_BARRIER_LAYOUT_RENDER_TARGET);
    AddTask(pTexture.get(), D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    CGpuTask &secondRead = AddTask(pTexture.get(), D3D12_BARRIER_SYNC_NON_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    m_Graph.Compile();

    EXPECT_TRUE(m_Graph.GetTextureBarriers(secondRead).empty());
    const auto fixups = m_Graph.GetFixupBarriers();
    ASSERT_EQ(fixups.size(), 1u);
    EXPECT_EQ(fixups[0].LayoutBefore, D3D12_BARRIER_LAYOUT_RENDER_TARGET);
    EXPECT_EQ(fixups[0].LayoutAfter, ShaderResourceLayout);
    EXPECT_EQ(fixups[0].SyncAfter, D3D12_BARRIER_SYNC_PIXEL_SHADING | D3D12_BARRIER_SYNC_NON_PIXEL_SHADING);
    EXPECT_EQ(fixups[0].AccessAfter, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
}

//------------------------------------------------------------------------------------------------
// Each subresource's fixup barrier syncs with that subresource's own uses.
TEST_F(GpuTaskGraphTest, FixupSyncsPerSubresource)
{
    auto pTexture = CreateTexture(2, D3D12_BARRIER_LAYOUT_RENDER_TARGET);
    AddTask(pTexture.get(), D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE, 0);
    AddTask(pTexture.get(), D3D12_BARRIER_SYNC_COMPUTE_SHADING, D3D12_BARRIER_ACCESS_UNORDERED_ACCESS, 1);
    m_Graph.Compile();

    const auto fixups = m_Graph.GetFixupBarriers();
    ASSERT_EQ(fixups.size(), 2u);

    const D3D12_TEXTURE_BARRIER *pMip0 = FindBarrier(fixups, pTexture.get(), 0);
    ASSERT_NE(pMip0, nullptr);
    EXPECT_EQ(pMip0->LayoutAfter, ShaderResourceLayout);
    EXPECT_EQ(pMip0->SyncAfter, D3D12_BARRIER_SYNC_PIXEL_SHADING);
    EXPECT_EQ(pMip0->AccessAfter, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);

    const D3D12_TEXTURE_BARRIER *pMip1 = FindBarrier(fixups, pTexture.get(), 1);
    ASSERT_NE(pMip1, nullptr);
    EXPECT_EQ(pMip1->LayoutAfter, D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_UNORDERED_ACCESS);
    EXPECT_EQ(pMip1->SyncAfter, D3D12_BARRIER_SYNC_COMPUTE_SHADING);
    EXPECT_EQ(pMip1->AccessAfter, D3D12_BARRIER_ACCESS_UNORDERED_ACCESS);
}

//------------------------------------------------------------------------------------------------
// Every read that depends on one write shares the single barrier after the write, which syncs
// with all of them; the later read depends on the write through it, and needs no barrier.
TEST_F(GpuTaskGraphTest, StackedReadsAfterAWriteShareOneBarrier)
{
    auto pTexture = CreateTexture(1, D3D12_BARRIER_LAYOUT_RENDER_TARGET);
    CGpuTask &write = AddTask(pTexture.get(), D3D12_BARRIER_SYNC_RENDER_TARGET, D3D12_BARRIER_ACCESS_RENDER_TARGET);
    CGpuTask &pixelRead = AddTask(pTexture.get(), D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    CGpuTask &computeRead = AddTask(pTexture.get(), D3D12_BARRIER_SYNC_NON_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    m_Graph.Compile();

    const auto barriers = m_Graph.GetTextureBarriers(pixelRead);
    ASSERT_EQ(barriers.size(), 1u);
    EXPECT_EQ(barriers[0].SyncBefore, D3D12_BARRIER_SYNC_RENDER_TARGET);
    EXPECT_EQ(barriers[0].AccessBefore, D3D12_BARRIER_ACCESS_RENDER_TARGET);
    EXPECT_EQ(barriers[0].SyncAfter, D3D12_BARRIER_SYNC_PIXEL_SHADING | D3D12_BARRIER_SYNC_NON_PIXEL_SHADING);
    EXPECT_EQ(barriers[0].AccessAfter, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    EXPECT_EQ(barriers[0].LayoutBefore, D3D12_BARRIER_LAYOUT_RENDER_TARGET);
    EXPECT_EQ(barriers[0].LayoutAfter, ShaderResourceLayout);

    EXPECT_TRUE(m_Graph.GetTextureBarriers(computeRead).empty());
    EXPECT_TRUE(DependsOn(computeRead, write.Index, pTexture->GetD3DResource()));
    EXPECT_FALSE(DependsOn(computeRead, pixelRead));
}

//------------------------------------------------------------------------------------------------
// A write after several reads depends on every reader, through one barrier that waits for them
// all.
TEST_F(GpuTaskGraphTest, WriteAfterStackedReadsWaitsForEveryRead)
{
    auto pTexture = CreateTexture(1, ShaderResourceLayout);
    CGpuTask &pixelRead = AddTask(pTexture.get(), D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    CGpuTask &computeRead = AddTask(pTexture.get(), D3D12_BARRIER_SYNC_NON_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    CGpuTask &write = AddTask(pTexture.get(), D3D12_BARRIER_SYNC_COMPUTE_SHADING, D3D12_BARRIER_ACCESS_UNORDERED_ACCESS);
    m_Graph.Compile();

    const auto barriers = m_Graph.GetTextureBarriers(write);
    ASSERT_EQ(barriers.size(), 1u);
    EXPECT_EQ(barriers[0].SyncBefore, D3D12_BARRIER_SYNC_PIXEL_SHADING | D3D12_BARRIER_SYNC_NON_PIXEL_SHADING);
    EXPECT_EQ(barriers[0].AccessBefore, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    EXPECT_EQ(barriers[0].LayoutBefore, ShaderResourceLayout);
    EXPECT_EQ(barriers[0].LayoutAfter, D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_UNORDERED_ACCESS);
    EXPECT_TRUE(DependsOn(write, pixelRead));
    EXPECT_TRUE(DependsOn(write, computeRead));
    EXPECT_TRUE(m_Graph.GetFixupBarriers().empty());
}

//------------------------------------------------------------------------------------------------
// The fork and join of GpuTaskGraph.md: P writes A; Branch1 reads A and writes B; Branch2 reads A
// and writes D; J reads B and D.  The branches depend on P only, and J on both branches.
TEST_F(GpuTaskGraphTest, ForkAndJoin)
{
    for (bool swapBranches : { false, true })
    {
        SCOPED_TRACE(swapBranches ? "Branch2 inserted first" : "Branch1 inserted first");
        auto pA = CreateTexture(1, D3D12_BARRIER_LAYOUT_RENDER_TARGET);
        auto pB = CreateTexture(1, D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_UNORDERED_ACCESS);
        auto pD = CreateTexture(1, D3D12_BARRIER_LAYOUT_RENDER_TARGET);

        CGpuTask &p = m_Graph.CreateTask("P");
        m_Graph.DeclareTextureUsage(p, pA.get(), D3D12_BARRIER_SYNC_RENDER_TARGET, D3D12_BARRIER_ACCESS_RENDER_TARGET);
        m_Graph.InsertTask(p);

        CGpuTask &branch1 = m_Graph.CreateTask("Branch1");
        m_Graph.DeclareTextureUsage(branch1, pA.get(), D3D12_BARRIER_SYNC_COMPUTE_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
        m_Graph.DeclareTextureUsage(branch1, pB.get(), D3D12_BARRIER_SYNC_COMPUTE_SHADING, D3D12_BARRIER_ACCESS_UNORDERED_ACCESS);

        CGpuTask &branch2 = m_Graph.CreateTask("Branch2");
        m_Graph.DeclareTextureUsage(branch2, pA.get(), D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
        m_Graph.DeclareTextureUsage(branch2, pD.get(), D3D12_BARRIER_SYNC_RENDER_TARGET, D3D12_BARRIER_ACCESS_RENDER_TARGET);

        CGpuTask &first = swapBranches ? branch2 : branch1;
        CGpuTask &second = swapBranches ? branch1 : branch2;
        m_Graph.InsertTask(first);
        m_Graph.InsertTask(second);

        CGpuTask &j = m_Graph.CreateTask("J");
        m_Graph.DeclareTextureUsage(j, pB.get(), D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
        m_Graph.DeclareTextureUsage(j, pD.get(), D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
        m_Graph.InsertTask(j);
        m_Graph.Compile();

        // Edges
        EXPECT_TRUE(DependsOn(branch1, p.Index, pA->GetD3DResource()));
        EXPECT_TRUE(DependsOn(branch2, p.Index, pA->GetD3DResource()));
        EXPECT_FALSE(DependsOn(branch1, branch2));
        EXPECT_FALSE(DependsOn(branch2, branch1));
        EXPECT_TRUE(DependsOn(j, branch1.Index, pB->GetD3DResource()));
        EXPECT_TRUE(DependsOn(j, branch2.Index, pD->GetD3DResource()));
        EXPECT_FALSE(DependsOn(j, p));

        // The first branch carries the one barrier on A, which syncs with both branches' reads
        const auto firstBarriers = m_Graph.GetTextureBarriers(first);
        ASSERT_EQ(firstBarriers.size(), 1u);
        EXPECT_EQ(firstBarriers[0].pResource, pA->GetD3DResource());
        EXPECT_EQ(firstBarriers[0].SyncBefore, D3D12_BARRIER_SYNC_RENDER_TARGET);
        EXPECT_EQ(firstBarriers[0].SyncAfter, D3D12_BARRIER_SYNC_COMPUTE_SHADING | D3D12_BARRIER_SYNC_PIXEL_SHADING);
        EXPECT_EQ(firstBarriers[0].LayoutBefore, D3D12_BARRIER_LAYOUT_RENDER_TARGET);
        EXPECT_EQ(firstBarriers[0].LayoutAfter, ShaderResourceLayout);
        EXPECT_TRUE(m_Graph.GetTextureBarriers(second).empty());

        // J's one group waits for B's UAV write and D's render-target write
        const auto joinBarriers = m_Graph.GetTextureBarriers(j);
        ASSERT_EQ(joinBarriers.size(), 2u);
        const D3D12_TEXTURE_BARRIER *pBBarrier = FindBarrier(joinBarriers, pB.get(), 0xFFFFFFFF);
        const D3D12_TEXTURE_BARRIER *pDBarrier = FindBarrier(joinBarriers, pD.get(), 0xFFFFFFFF);
        ASSERT_NE(pBBarrier, nullptr);
        ASSERT_NE(pDBarrier, nullptr);
        EXPECT_EQ(pBBarrier->SyncBefore, D3D12_BARRIER_SYNC_COMPUTE_SHADING);
        EXPECT_EQ(pDBarrier->SyncBefore, D3D12_BARRIER_SYNC_RENDER_TARGET);

        m_Graph.Discard();
    }
}

//------------------------------------------------------------------------------------------------
// Draws complete in call order, so a render-target write after a render-target write depends on
// it with no barrier.  A UAV write after a UAV write needs one.
TEST_F(GpuTaskGraphTest, RasterOrderedWritesNeedNoBarrier)
{
    auto pTarget = CreateTexture(1, D3D12_BARRIER_LAYOUT_RENDER_TARGET);
    CGpuTask &firstDraw = AddTask(pTarget.get(), D3D12_BARRIER_SYNC_RENDER_TARGET, D3D12_BARRIER_ACCESS_RENDER_TARGET);
    CGpuTask &secondDraw = AddTask(pTarget.get(), D3D12_BARRIER_SYNC_RENDER_TARGET, D3D12_BARRIER_ACCESS_RENDER_TARGET);

    auto pUAV = CreateTexture(1, D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_UNORDERED_ACCESS);
    AddTask(pUAV.get(), D3D12_BARRIER_SYNC_COMPUTE_SHADING, D3D12_BARRIER_ACCESS_UNORDERED_ACCESS);
    CGpuTask &secondDispatch = AddTask(pUAV.get(), D3D12_BARRIER_SYNC_COMPUTE_SHADING, D3D12_BARRIER_ACCESS_UNORDERED_ACCESS);
    m_Graph.Compile();

    EXPECT_TRUE(m_Graph.GetTextureBarriers(secondDraw).empty());
    EXPECT_TRUE(DependsOn(secondDraw, firstDraw.Index, pTarget->GetD3DResource()));

    const auto barriers = m_Graph.GetTextureBarriers(secondDispatch);
    ASSERT_EQ(barriers.size(), 1u);
    EXPECT_EQ(barriers[0].SyncBefore, D3D12_BARRIER_SYNC_COMPUTE_SHADING);
    EXPECT_EQ(barriers[0].AccessBefore, D3D12_BARRIER_ACCESS_UNORDERED_ACCESS);
    EXPECT_TRUE(m_Graph.GetFixupBarriers().empty());
}

//------------------------------------------------------------------------------------------------
// Buffers follow the same rules on the whole buffer: stacked reads after a write share one
// barrier.
TEST_F(GpuTaskGraphTest, StackedBufferReadsShareOneBarrier)
{
    auto pBuffer = CreateBuffer();
    CGpuTask &write = AddBufferTask(pBuffer.get(), D3D12_BARRIER_SYNC_COMPUTE_SHADING, D3D12_BARRIER_ACCESS_UNORDERED_ACCESS);
    CGpuTask &vertexRead = AddBufferTask(pBuffer.get(), D3D12_BARRIER_SYNC_VERTEX_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    CGpuTask &pixelRead = AddBufferTask(pBuffer.get(), D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    m_Graph.Compile();

    EXPECT_TRUE(m_Graph.GetBufferBarriers(write).empty());
    const auto barriers = m_Graph.GetBufferBarriers(vertexRead);
    ASSERT_EQ(barriers.size(), 1u);
    EXPECT_EQ(barriers[0].SyncBefore, D3D12_BARRIER_SYNC_COMPUTE_SHADING);
    EXPECT_EQ(barriers[0].SyncAfter, D3D12_BARRIER_SYNC_VERTEX_SHADING | D3D12_BARRIER_SYNC_PIXEL_SHADING);
    EXPECT_EQ(barriers[0].Offset, 0u);
    EXPECT_EQ(barriers[0].Size, UINT64_MAX);
    EXPECT_TRUE(m_Graph.GetBufferBarriers(pixelRead).empty());
    EXPECT_TRUE(DependsOn(pixelRead, write));
}

//------------------------------------------------------------------------------------------------
// Buffer reads that no texture layout allows, such as constant and vertex buffer reads, still
// stack: buffers have no layout.
TEST_F(GpuTaskGraphTest, BufferOnlyReadsStack)
{
    auto pBuffer = CreateBuffer();
    CGpuTask &write = AddBufferTask(pBuffer.get(), D3D12_BARRIER_SYNC_COPY, D3D12_BARRIER_ACCESS_COPY_DEST);
    CGpuTask &constantRead = AddBufferTask(pBuffer.get(), D3D12_BARRIER_SYNC_ALL_SHADING, D3D12_BARRIER_ACCESS_CONSTANT_BUFFER);
    CGpuTask &vertexRead = AddBufferTask(pBuffer.get(), D3D12_BARRIER_SYNC_INDEX_INPUT, D3D12_BARRIER_ACCESS_VERTEX_BUFFER);
    CGpuTask &shaderRead = AddBufferTask(pBuffer.get(), D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    m_Graph.Compile();

    const auto barriers = m_Graph.GetBufferBarriers(constantRead);
    ASSERT_EQ(barriers.size(), 1u);
    EXPECT_EQ(barriers[0].SyncBefore, D3D12_BARRIER_SYNC_COPY);
    EXPECT_EQ(barriers[0].AccessAfter,
        D3D12_BARRIER_ACCESS_CONSTANT_BUFFER | D3D12_BARRIER_ACCESS_VERTEX_BUFFER | D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    EXPECT_TRUE(m_Graph.GetBufferBarriers(vertexRead).empty());
    EXPECT_TRUE(m_Graph.GetBufferBarriers(shaderRead).empty());
    EXPECT_FALSE(DependsOn(vertexRead, constantRead));
    EXPECT_FALSE(DependsOn(shaderRead, vertexRead));
    EXPECT_TRUE(DependsOn(shaderRead, write));
}

//------------------------------------------------------------------------------------------------
// An epoch that mixes read access types gets DIRECT_QUEUE_GENERIC_READ.
TEST_F(GpuTaskGraphTest, MixedReadsShareGenericRead)
{
    auto pTexture = CreateTexture(1, D3D12_BARRIER_LAYOUT_RENDER_TARGET);
    AddTask(pTexture.get(), D3D12_BARRIER_SYNC_RENDER_TARGET, D3D12_BARRIER_ACCESS_RENDER_TARGET);
    CGpuTask &pixelRead = AddTask(pTexture.get(), D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    CGpuTask &copyRead = AddTask(pTexture.get(), D3D12_BARRIER_SYNC_COPY, D3D12_BARRIER_ACCESS_COPY_SOURCE);
    m_Graph.Compile();

    const auto barriers = m_Graph.GetTextureBarriers(pixelRead);
    ASSERT_EQ(barriers.size(), 1u);
    EXPECT_EQ(barriers[0].LayoutAfter, D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_GENERIC_READ);
    EXPECT_EQ(barriers[0].AccessAfter, D3D12_BARRIER_ACCESS_SHADER_RESOURCE | D3D12_BARRIER_ACCESS_COPY_SOURCE);
    EXPECT_TRUE(m_Graph.GetTextureBarriers(copyRead).empty());
    EXPECT_EQ(m_Graph.GetFinalLayout(pTexture.get())->GetLayout(0), D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_GENERIC_READ);
}

//------------------------------------------------------------------------------------------------
// A first epoch keeps a committed layout that allows its accesses, so it needs no fixup.
TEST_F(GpuTaskGraphTest, FirstEpochKeepsAnAllowingCommittedLayout)
{
    auto pTexture = CreateTexture(1, D3D12_BARRIER_LAYOUT_COMMON);
    AddTask(pTexture.get(), D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    m_Graph.Compile();

    EXPECT_TRUE(m_Graph.GetFixupBarriers().empty());
    EXPECT_EQ(m_Graph.GetFinalLayout(pTexture.get())->GetLayout(0), D3D12_BARRIER_LAYOUT_COMMON);
}

//------------------------------------------------------------------------------------------------
// An epoch takes the layout one of its usages declares.
TEST_F(GpuTaskGraphTest, DeclaredLayoutIsKept)
{
    auto pTexture = CreateTexture(1, D3D12_BARRIER_LAYOUT_RENDER_TARGET);
    AddTask(pTexture.get(), D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE, 0xFFFFFFFF,
        D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_GENERIC_READ);
    m_Graph.Compile();

    const auto fixups = m_Graph.GetFixupBarriers();
    ASSERT_EQ(fixups.size(), 1u);
    EXPECT_EQ(fixups[0].LayoutAfter, D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_GENERIC_READ);
}

//------------------------------------------------------------------------------------------------
// A whole-texture use after a single-mip use sees the mip's state: it waits for the mip's write
// and changes its layout, and the unused mip gets its own fixup.  Both mips end in the whole
// texture's layout.
TEST_F(GpuTaskGraphTest, WholeTextureUseAfterOneMipUseWaitsForIt)
{
    auto pTexture = CreateTexture(2, D3D12_BARRIER_LAYOUT_RENDER_TARGET);
    CGpuTask &mipWrite = AddTask(pTexture.get(), D3D12_BARRIER_SYNC_RENDER_TARGET, D3D12_BARRIER_ACCESS_RENDER_TARGET, 0);
    CGpuTask &wholeRead = AddTask(pTexture.get(), D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    m_Graph.Compile();

    const auto barriers = m_Graph.GetTextureBarriers(wholeRead);
    ASSERT_EQ(barriers.size(), 1u);
    EXPECT_EQ(barriers[0].Subresources.IndexOrFirstMipLevel, 0u);
    EXPECT_EQ(barriers[0].SyncBefore, D3D12_BARRIER_SYNC_RENDER_TARGET);
    EXPECT_EQ(barriers[0].LayoutBefore, D3D12_BARRIER_LAYOUT_RENDER_TARGET);
    EXPECT_EQ(barriers[0].LayoutAfter, ShaderResourceLayout);
    EXPECT_TRUE(DependsOn(wholeRead, mipWrite.Index, pTexture->GetD3DResource(), 0));

    const auto fixups = m_Graph.GetFixupBarriers();
    const D3D12_TEXTURE_BARRIER *pMip1 = FindBarrier(fixups, pTexture.get(), 1);
    ASSERT_NE(pMip1, nullptr);
    EXPECT_EQ(pMip1->LayoutAfter, ShaderResourceLayout);
    EXPECT_EQ(pMip1->SyncAfter, D3D12_BARRIER_SYNC_PIXEL_SHADING);

    const SubresourceLayout *pFinal = m_Graph.GetFinalLayout(pTexture.get());
    ASSERT_NE(pFinal, nullptr);
    EXPECT_EQ(pFinal->GetLayout(0), ShaderResourceLayout);
    EXPECT_EQ(pFinal->GetLayout(1), ShaderResourceLayout);
}

//------------------------------------------------------------------------------------------------
// A single-mip use after a whole-texture use changes only that mip.
TEST_F(GpuTaskGraphTest, OneMipUseAfterWholeTextureUseChangesOnlyThatMip)
{
    auto pTexture = CreateTexture(2, D3D12_BARRIER_LAYOUT_RENDER_TARGET);
    AddTask(pTexture.get(), D3D12_BARRIER_SYNC_RENDER_TARGET, D3D12_BARRIER_ACCESS_RENDER_TARGET);
    CGpuTask &mipRead = AddTask(pTexture.get(), D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE, 1);
    m_Graph.Compile();

    const auto barriers = m_Graph.GetTextureBarriers(mipRead);
    ASSERT_EQ(barriers.size(), 1u);
    EXPECT_EQ(barriers[0].Subresources.IndexOrFirstMipLevel, 1u);
    EXPECT_EQ(barriers[0].SyncBefore, D3D12_BARRIER_SYNC_RENDER_TARGET);
    EXPECT_EQ(barriers[0].LayoutAfter, ShaderResourceLayout);

    const SubresourceLayout *pFinal = m_Graph.GetFinalLayout(pTexture.get());
    ASSERT_NE(pFinal, nullptr);
    EXPECT_EQ(pFinal->GetLayout(0), D3D12_BARRIER_LAYOUT_RENDER_TARGET);
    EXPECT_EQ(pFinal->GetLayout(1), ShaderResourceLayout);
}

//------------------------------------------------------------------------------------------------
// Once a barrier on one mip leaves an epoch that the mips share, a read of another mip waits on the
// epoch through its own barrier instead of joining it.  Joining would widen the sync of the barrier
// that opened the epoch for every mip beyond the leaving barrier's SyncBefore.
TEST_F(GpuTaskGraphTest, ReadAfterAnotherMipLeftASharedEpochGetsItsOwnBarrier)
{
    auto pTexture = CreateTexture(2, D3D12_BARRIER_LAYOUT_RENDER_TARGET);
    CGpuTask &wholeRead = AddTask(pTexture.get(), D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    CGpuTask &mipWrite = AddTask(pTexture.get(), D3D12_BARRIER_SYNC_RENDER_TARGET, D3D12_BARRIER_ACCESS_RENDER_TARGET, 0);
    CGpuTask &mipRead = AddTask(pTexture.get(), D3D12_BARRIER_SYNC_COMPUTE_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE, 1);
    m_Graph.Compile();

    const auto fixups = m_Graph.GetFixupBarriers();
    ASSERT_EQ(fixups.size(), 1u);
    EXPECT_EQ(fixups[0].SyncAfter, D3D12_BARRIER_SYNC_PIXEL_SHADING);

    const auto writeBarriers = m_Graph.GetTextureBarriers(mipWrite);
    ASSERT_EQ(writeBarriers.size(), 1u);
    EXPECT_EQ(writeBarriers[0].SyncBefore, D3D12_BARRIER_SYNC_PIXEL_SHADING);

    const auto readBarriers = m_Graph.GetTextureBarriers(mipRead);
    ASSERT_EQ(readBarriers.size(), 1u);
    EXPECT_EQ(readBarriers[0].Subresources.IndexOrFirstMipLevel, 1u);
    EXPECT_EQ(readBarriers[0].SyncBefore, D3D12_BARRIER_SYNC_PIXEL_SHADING);
    EXPECT_EQ(readBarriers[0].SyncAfter, D3D12_BARRIER_SYNC_COMPUTE_SHADING);
    EXPECT_TRUE(DependsOn(mipRead, wholeRead));
    EXPECT_FALSE(DependsOn(mipRead, mipWrite));
}

//------------------------------------------------------------------------------------------------
// A layout-only use is valid only as a subresource's first use in a graph, where the fixup applies
// it.  After an earlier use of the subresource it is a caller error, and the graph refuses it.
TEST_F(GpuTaskGraphTest, LayoutOnlyUseAfterAnEarlierUseIsRefused)
{
    auto pTexture = CreateTexture(1, ShaderResourceLayout);
    AddTask(pTexture.get(), D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);

    EXPECT_THROW(AddLayoutOnlyTask(pTexture.get(), D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COPY_SOURCE), std::invalid_argument);
}

//------------------------------------------------------------------------------------------------
// A layout-only use of a whole texture overlaps every subresource, so it is refused after any one
// of them was used.
TEST_F(GpuTaskGraphTest, LayoutOnlyUseOfAWholeTextureAfterOneMipIsRefused)
{
    auto pTexture = CreateTexture(2, ShaderResourceLayout);
    AddTask(pTexture.get(), D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE, 1);

    EXPECT_THROW(AddLayoutOnlyTask(pTexture.get(), D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COPY_SOURCE), std::invalid_argument);
}

//------------------------------------------------------------------------------------------------
// The refusal is per subresource: a layout-only first use of one mip is valid after another mip
// was used.
TEST_F(GpuTaskGraphTest, LayoutOnlyFirstUseOfAnotherSubresourceIsValid)
{
    auto pTexture = CreateTexture(2, D3D12_BARRIER_LAYOUT_COMMON);
    AddTask(pTexture.get(), D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE, 0);
    CGpuTask &layoutOnly = AddLayoutOnlyTask(pTexture.get(), ShaderResourceLayout, 1);
    m_Graph.Compile();

    EXPECT_TRUE(m_Graph.GetTextureBarriers(layoutOnly).empty());
    const D3D12_TEXTURE_BARRIER *pMip1 = FindBarrier(m_Graph.GetFixupBarriers(), pTexture.get(), 1);
    ASSERT_NE(pMip1, nullptr);
    EXPECT_EQ(pMip1->LayoutAfter, ShaderResourceLayout);
}

//------------------------------------------------------------------------------------------------
// A refused task isn't inserted, so it leaves no layout behind.
TEST_F(GpuTaskGraphTest, RefusedTaskLeavesNoLayout)
{
    auto pTexture = CreateTexture(1, ShaderResourceLayout);
    AddTask(pTexture.get(), D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    EXPECT_THROW(AddLayoutOnlyTask(pTexture.get(), D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COPY_SOURCE), std::invalid_argument);
    m_Graph.Compile();

    EXPECT_EQ(m_Graph.GetFinalLayout(pTexture.get())->GetLayout(0), ShaderResourceLayout);
}

//------------------------------------------------------------------------------------------------
// A task is a chunk of GPU work with a known resource footprint, so a task that declares no
// usages is refused.
TEST_F(GpuTaskGraphTest, TaskWithNoUsagesIsRefused)
{
    CGpuTask &task = m_Graph.CreateTask("NoUsages");
    EXPECT_THROW(m_Graph.InsertTask(task), std::invalid_argument);
    EXPECT_TRUE(m_Graph.IsEmpty());
}

//------------------------------------------------------------------------------------------------
// A usage whose accesses no layout allows together is refused, unless it declares a layout that
// allows them.
TEST_F(GpuTaskGraphTest, AccessesNoLayoutAllowsAreRefused)
{
    auto pTexture = CreateTexture(1, D3D12_BARRIER_LAYOUT_COMMON);
    CGpuTask &task = m_Graph.CreateTask("UAVAndSRV");
    m_Graph.DeclareTextureUsage(task, pTexture.get(), D3D12_BARRIER_SYNC_COMPUTE_SHADING,
        D3D12_BARRIER_ACCESS_UNORDERED_ACCESS | D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    EXPECT_THROW(m_Graph.InsertTask(task), std::invalid_argument);

    CGpuTask &declared = m_Graph.CreateTask("DeclaredCommon");
    m_Graph.DeclareTextureUsage(declared, GpuTextureUsage{ pTexture.get(), 0xFFFFFFFF, D3D12_BARRIER_SYNC_COMPUTE_SHADING,
        D3D12_BARRIER_ACCESS_UNORDERED_ACCESS | D3D12_BARRIER_ACCESS_SHADER_RESOURCE,
        D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COMMON });
    EXPECT_NO_THROW(m_Graph.InsertTask(declared));
}

//------------------------------------------------------------------------------------------------
// A pass declares a texture once for each draw that reads it.  The declarations merge into one
// usage, so the pass places no barrier against itself, and a later write waits for every stage
// the pass read in.
TEST_F(GpuTaskGraphTest, RepeatedDeclarationsInOneTaskMerge)
{
    auto pTexture = CreateTexture(1, ShaderResourceLayout);
    CGpuTask &pass = m_Graph.CreateTask("Pass");
    m_Graph.DeclareTextureUsage(pass, pTexture.get(), D3D12_BARRIER_SYNC_VERTEX_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    m_Graph.DeclareTextureUsage(pass, pTexture.get(), D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    ASSERT_EQ(pass.TextureUsages.size(), 1u);
    EXPECT_EQ(pass.TextureUsages[0].Sync, D3D12_BARRIER_SYNC_VERTEX_SHADING | D3D12_BARRIER_SYNC_PIXEL_SHADING);
    m_Graph.InsertTask(pass);

    CGpuTask &write = AddTask(pTexture.get(), D3D12_BARRIER_SYNC_COMPUTE_SHADING, D3D12_BARRIER_ACCESS_UNORDERED_ACCESS);
    m_Graph.Compile();

    EXPECT_TRUE(m_Graph.GetTextureBarriers(pass).empty());
    const auto barriers = m_Graph.GetTextureBarriers(write);
    ASSERT_EQ(barriers.size(), 1u);
    EXPECT_EQ(barriers[0].SyncBefore, D3D12_BARRIER_SYNC_VERTEX_SHADING | D3D12_BARRIER_SYNC_PIXEL_SHADING);
}

//------------------------------------------------------------------------------------------------
// ACCESS_COMMON covers every access, writes included, so a usage that declares it can't say
// whether the task writes; texture and buffer usages both refuse it.
TEST_F(GpuTaskGraphTest, CommonAccessUsageIsRefused)
{
    auto pTexture = CreateTexture(1, ShaderResourceLayout);
    CGpuTask &task = m_Graph.CreateTask("Common");
    EXPECT_THROW(m_Graph.DeclareTextureUsage(task, pTexture.get(),
        D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_COMMON), std::invalid_argument);
    EXPECT_TRUE(task.TextureUsages.empty());

    auto pBuffer = CreateBuffer();
    EXPECT_THROW(m_Graph.DeclareBufferUsage(task, pBuffer.get(),
        D3D12_BARRIER_SYNC_VERTEX_SHADING, D3D12_BARRIER_ACCESS_COMMON), std::invalid_argument);
    EXPECT_TRUE(task.BufferUsages.empty());
}

//------------------------------------------------------------------------------------------------
// A subresource has one layout at a time, so one task can't declare it in two.
TEST_F(GpuTaskGraphTest, RepeatedDeclarationInAnotherLayoutIsRefused)
{
    auto pTexture = CreateTexture(1, ShaderResourceLayout);
    CGpuTask &pass = m_Graph.CreateTask("Pass");
    m_Graph.DeclareTextureUsage(pass, GpuTextureUsage{ pTexture.get(), 0xFFFFFFFF, D3D12_BARRIER_SYNC_PIXEL_SHADING,
        D3D12_BARRIER_ACCESS_SHADER_RESOURCE, ShaderResourceLayout });
    EXPECT_THROW(m_Graph.DeclareTextureUsage(pass, GpuTextureUsage{ pTexture.get(), 0xFFFFFFFF, D3D12_BARRIER_SYNC_COPY,
        D3D12_BARRIER_ACCESS_COPY_SOURCE, D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COPY_SOURCE }),
        std::invalid_argument);
}

//------------------------------------------------------------------------------------------------
// A task has one usage per subresource, so it can't declare a texture both whole and per
// subresource.
TEST_F(GpuTaskGraphTest, WholeAndPerSubresourceInOneTaskIsRefused)
{
    auto pTexture = CreateTexture(2, ShaderResourceLayout);
    CGpuTask &pass = m_Graph.CreateTask("Pass");
    m_Graph.DeclareTextureUsage(pass, pTexture.get(), D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE, 1);
    EXPECT_THROW(m_Graph.DeclareTextureUsage(pass, pTexture.get(), D3D12_BARRIER_SYNC_PIXEL_SHADING,
        D3D12_BARRIER_ACCESS_SHADER_RESOURCE), std::invalid_argument);
}

//------------------------------------------------------------------------------------------------
// InsertTask hands the task's usages to the graph, so a declaration on an inserted task is refused
// and leaves the task unchanged.
TEST_F(GpuTaskGraphTest, DeclarationOnAnInsertedTaskIsRefused)
{
    auto pTexture = CreateTexture(1, ShaderResourceLayout);
    auto pBuffer = CreateBuffer();
    CGpuTask &pass = AddTask(pTexture.get(), D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);

    EXPECT_THROW(m_Graph.DeclareTextureUsage(pass, pTexture.get(), D3D12_BARRIER_SYNC_RENDER_TARGET,
        D3D12_BARRIER_ACCESS_RENDER_TARGET), std::invalid_argument);
    EXPECT_THROW(m_Graph.DeclareBufferUsage(pass, pBuffer.get(), D3D12_BARRIER_SYNC_PIXEL_SHADING,
        D3D12_BARRIER_ACCESS_SHADER_RESOURCE), std::invalid_argument);
    ASSERT_EQ(pass.TextureUsages.size(), 1u);
    EXPECT_EQ(pass.TextureUsages[0].Access, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    EXPECT_TRUE(pass.BufferUsages.empty());
}

//------------------------------------------------------------------------------------------------
// A Dispatch that throws while recording submits nothing and commits no layouts.  Discarding the
// graph closes its work command list, and the next graph dispatches.
TEST_F(GpuTaskGraphTest, DiscardAfterAFailedDispatchLeavesAGraphThatDispatches)
{
    D3D12_COMMAND_QUEUE_DESC queueDesc = {};
    queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    CComPtr<ID3D12CommandQueue> pQueue;
    ASSERT_TRUE(SUCCEEDED(m_pDevice->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&pQueue))));
    CComPtr<ID3D12Fence> pFence;
    ASSERT_TRUE(SUCCEEDED(m_pDevice->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&pFence))));
    CCommandAllocatorPool pool;
    pool.Init(m_pDevice, D3D12_COMMAND_LIST_TYPE_DIRECT);
    Canvas::CGpuTaskGraph graph;
    graph.Init(m_pDevice, pQueue, &pool);

    auto pTexture = CreateTexture(1, D3D12_BARRIER_LAYOUT_RENDER_TARGET);
    CGpuTask &failing = graph.CreateTask("Failing");
    graph.DeclareTextureUsage(failing, pTexture.get(), D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    graph.SetRecordFunction(failing, [](ID3D12GraphicsCommandList *) { throw std::runtime_error("recording failed"); });
    graph.InsertTask(failing);
    EXPECT_THROW(graph.Dispatch(), std::runtime_error);
    EXPECT_EQ(pTexture->m_CurrentLayout.GetLayout(0), D3D12_BARRIER_LAYOUT_RENDER_TARGET);

    graph.Discard();
    EXPECT_TRUE(graph.IsEmpty());

    CGpuTask &read = graph.CreateTask("Read");
    graph.DeclareTextureUsage(read, pTexture.get(), D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    graph.InsertTask(read);
    EXPECT_NO_THROW(graph.Dispatch());
    EXPECT_EQ(pTexture->m_CurrentLayout.GetLayout(0), ShaderResourceLayout);

    ASSERT_TRUE(SUCCEEDED(pQueue->Signal(pFence, 1)));
    ASSERT_TRUE(SUCCEEDED(pFence->SetEventOnCompletion(1, nullptr)));
    graph.Reset(1, 1);
}

}
