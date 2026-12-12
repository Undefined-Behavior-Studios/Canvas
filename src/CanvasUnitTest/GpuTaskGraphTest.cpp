#include "pch.h"
#include "GpuTask.h"

namespace CanvasUnitTest
{
namespace
{
//------------------------------------------------------------------------------------------------
// Builds graphs over real D3D12 textures and checks the barriers they resolve.  The graphs have
// no command lists: PrepareTask resolves a task's barriers, and ComputeFixupBarriers resolves the
// barriers Dispatch would record ahead of the work command list.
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

    // Creates a task using one subresource of pTexture (all of them by default) and resolves its
    // barriers
    const TaskBarriers &AddTask(
        CTextureResource *pTexture,
        D3D12_BARRIER_LAYOUT layout,
        D3D12_BARRIER_SYNC sync,
        D3D12_BARRIER_ACCESS access,
        UINT subresources = 0xFFFFFFFF)
    {
        CGpuTask &task = m_Graph.CreateTask();
        m_Graph.DeclareTextureUsage(task, pTexture, layout, sync, access, subresources);
        return m_Graph.PrepareTask(task);
    }

    // The fixup barrier for one subresource of pTexture (0xFFFFFFFF for all of them)
    static const D3D12_TEXTURE_BARRIER *FindFixup(
        const std::vector<D3D12_TEXTURE_BARRIER> &fixups, CTextureResource *pTexture, UINT subresource)
    {
        for (const D3D12_TEXTURE_BARRIER &barrier : fixups)
        {
            if (barrier.pResource == pTexture->GetD3DResource() &&
                barrier.Subresources.IndexOrFirstMipLevel == subresource)
                return &barrier;
        }
        return nullptr;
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
    AddTask(pTexture.get(), ShaderResourceLayout, D3D12_BARRIER_SYNC_NONE, D3D12_BARRIER_ACCESS_NO_ACCESS);

    const std::vector<D3D12_TEXTURE_BARRIER> fixups = m_Graph.ComputeFixupBarriers();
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
// Disabled until #277 is fixed
TEST_F(GpuTaskGraphTest, DISABLED_FixupAfterALayoutOnlyUseSyncsWithTheReadsThatFollow)
{
    auto pTexture = CreateTexture(1, D3D12_BARRIER_LAYOUT_COMMON);
    AddTask(pTexture.get(), ShaderResourceLayout, D3D12_BARRIER_SYNC_NONE, D3D12_BARRIER_ACCESS_NO_ACCESS);
    const TaskBarriers &readBarriers = AddTask(pTexture.get(), ShaderResourceLayout,
        D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    EXPECT_TRUE(readBarriers.TextureBarriers.empty());

    const std::vector<D3D12_TEXTURE_BARRIER> fixups = m_Graph.ComputeFixupBarriers();
    ASSERT_EQ(fixups.size(), 1u);
    EXPECT_EQ(fixups[0].LayoutAfter, ShaderResourceLayout);
    EXPECT_EQ(fixups[0].SyncAfter, D3D12_BARRIER_SYNC_PIXEL_SHADING);
    EXPECT_EQ(fixups[0].AccessAfter, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
}

//------------------------------------------------------------------------------------------------
// Reads stack without barriers between them, so every read before the first in-graph barrier on
// a subresource relies on its fixup barrier, and the fixup syncs with all of them.
// Disabled until #277 is fixed
TEST_F(GpuTaskGraphTest, DISABLED_FixupSyncsWithEveryStackedRead)
{
    auto pTexture = CreateTexture(1, D3D12_BARRIER_LAYOUT_COMMON);
    AddTask(pTexture.get(), ShaderResourceLayout,
        D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    const TaskBarriers &secondRead = AddTask(pTexture.get(), ShaderResourceLayout,
        D3D12_BARRIER_SYNC_NON_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    EXPECT_TRUE(secondRead.TextureBarriers.empty());

    const std::vector<D3D12_TEXTURE_BARRIER> fixups = m_Graph.ComputeFixupBarriers();
    ASSERT_EQ(fixups.size(), 1u);
    EXPECT_EQ(fixups[0].SyncAfter, D3D12_BARRIER_SYNC_PIXEL_SHADING | D3D12_BARRIER_SYNC_NON_PIXEL_SHADING);
    EXPECT_EQ(fixups[0].AccessAfter, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
}

//------------------------------------------------------------------------------------------------
// Each subresource's fixup barrier syncs with that subresource's own uses.
// Disabled until #277 is fixed
TEST_F(GpuTaskGraphTest, DISABLED_FixupSyncsPerSubresource)
{
    auto pTexture = CreateTexture(2, D3D12_BARRIER_LAYOUT_COMMON);
    AddTask(pTexture.get(), ShaderResourceLayout,
        D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE, 0);
    AddTask(pTexture.get(), D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_UNORDERED_ACCESS,
        D3D12_BARRIER_SYNC_COMPUTE_SHADING, D3D12_BARRIER_ACCESS_UNORDERED_ACCESS, 1);

    const std::vector<D3D12_TEXTURE_BARRIER> fixups = m_Graph.ComputeFixupBarriers();
    ASSERT_EQ(fixups.size(), 2u);

    const D3D12_TEXTURE_BARRIER *pMip0 = FindFixup(fixups, pTexture.get(), 0);
    ASSERT_NE(pMip0, nullptr);
    EXPECT_EQ(pMip0->LayoutAfter, ShaderResourceLayout);
    EXPECT_EQ(pMip0->SyncAfter, D3D12_BARRIER_SYNC_PIXEL_SHADING);
    EXPECT_EQ(pMip0->AccessAfter, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);

    const D3D12_TEXTURE_BARRIER *pMip1 = FindFixup(fixups, pTexture.get(), 1);
    ASSERT_NE(pMip1, nullptr);
    EXPECT_EQ(pMip1->LayoutAfter, D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_UNORDERED_ACCESS);
    EXPECT_EQ(pMip1->SyncAfter, D3D12_BARRIER_SYNC_COMPUTE_SHADING);
    EXPECT_EQ(pMip1->AccessAfter, D3D12_BARRIER_ACCESS_UNORDERED_ACCESS);
}

//------------------------------------------------------------------------------------------------
// A read stacked on an earlier read after a write is not covered by the barrier that ordered the
// first read after the write, so it needs a barrier of its own that waits on the write.
// Disabled until #277 is fixed
TEST_F(GpuTaskGraphTest, DISABLED_StackedReadAfterAWriteWaitsForTheWrite)
{
    auto pTexture = CreateTexture(1, D3D12_BARRIER_LAYOUT_RENDER_TARGET);
    AddTask(pTexture.get(), D3D12_BARRIER_LAYOUT_RENDER_TARGET,
        D3D12_BARRIER_SYNC_RENDER_TARGET, D3D12_BARRIER_ACCESS_RENDER_TARGET);

    const TaskBarriers &pixelRead = AddTask(pTexture.get(), ShaderResourceLayout,
        D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    ASSERT_EQ(pixelRead.TextureBarriers.size(), 1u);
    EXPECT_EQ(pixelRead.TextureBarriers[0].SyncBefore, D3D12_BARRIER_SYNC_RENDER_TARGET);
    EXPECT_EQ(pixelRead.TextureBarriers[0].SyncAfter, D3D12_BARRIER_SYNC_PIXEL_SHADING);

    const TaskBarriers &computeRead = AddTask(pTexture.get(), ShaderResourceLayout,
        D3D12_BARRIER_SYNC_NON_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    ASSERT_EQ(computeRead.TextureBarriers.size(), 1u);
    const ResolvedTextureBarrier &barrier = computeRead.TextureBarriers[0];
    EXPECT_NE(barrier.SyncBefore, D3D12_BARRIER_SYNC_NONE);
    EXPECT_NE(barrier.SyncAfter & D3D12_BARRIER_SYNC_NON_PIXEL_SHADING, 0);
    EXPECT_EQ(barrier.LayoutBefore, ShaderResourceLayout);
    EXPECT_EQ(barrier.LayoutAfter, ShaderResourceLayout);
}

//------------------------------------------------------------------------------------------------
// A layout-only use is valid only as a subresource's first use in a graph, where the fixup applies
// it.  After an earlier use of the subresource it is a caller error, and the graph refuses it.
TEST_F(GpuTaskGraphTest, LayoutOnlyUseAfterAnEarlierUseIsRefused)
{
    auto pTexture = CreateTexture(1, ShaderResourceLayout);
    AddTask(pTexture.get(), ShaderResourceLayout,
        D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);

    EXPECT_THROW(AddTask(pTexture.get(), D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COPY_SOURCE,
        D3D12_BARRIER_SYNC_NONE, D3D12_BARRIER_ACCESS_NO_ACCESS), std::invalid_argument);
}

//------------------------------------------------------------------------------------------------
// A layout-only use of a whole texture overlaps every subresource, so it is refused after any one
// of them was used.
TEST_F(GpuTaskGraphTest, LayoutOnlyUseOfAWholeTextureAfterOneMipIsRefused)
{
    auto pTexture = CreateTexture(2, ShaderResourceLayout);
    AddTask(pTexture.get(), ShaderResourceLayout,
        D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE, 1);

    EXPECT_THROW(AddTask(pTexture.get(), D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COPY_SOURCE,
        D3D12_BARRIER_SYNC_NONE, D3D12_BARRIER_ACCESS_NO_ACCESS), std::invalid_argument);
}

//------------------------------------------------------------------------------------------------
// The refusal is per subresource: a layout-only first use of one mip is valid after another mip
// was used.
TEST_F(GpuTaskGraphTest, LayoutOnlyFirstUseOfAnotherSubresourceIsValid)
{
    auto pTexture = CreateTexture(2, D3D12_BARRIER_LAYOUT_COMMON);
    AddTask(pTexture.get(), ShaderResourceLayout,
        D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE, 0);
    const TaskBarriers &layoutOnly = AddTask(pTexture.get(), ShaderResourceLayout,
        D3D12_BARRIER_SYNC_NONE, D3D12_BARRIER_ACCESS_NO_ACCESS, 1);
    EXPECT_TRUE(layoutOnly.TextureBarriers.empty());

    const std::vector<D3D12_TEXTURE_BARRIER> fixups = m_Graph.ComputeFixupBarriers();
    const D3D12_TEXTURE_BARRIER *pMip1 = FindFixup(fixups, pTexture.get(), 1);
    ASSERT_NE(pMip1, nullptr);
    EXPECT_EQ(pMip1->LayoutAfter, ShaderResourceLayout);
}

//------------------------------------------------------------------------------------------------
// A refused task records no barriers, so it leaves no layout behind: the committed layout after
// the graph is the layout of the last task the graph accepted.
TEST_F(GpuTaskGraphTest, RefusedTaskLeavesNoLayout)
{
    auto pTexture = CreateTexture(1, ShaderResourceLayout);
    AddTask(pTexture.get(), ShaderResourceLayout,
        D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    EXPECT_THROW(AddTask(pTexture.get(), D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COPY_SOURCE,
        D3D12_BARRIER_SYNC_NONE, D3D12_BARRIER_ACCESS_NO_ACCESS), std::invalid_argument);

    m_Graph.ComputeFinalLayouts();
    EXPECT_EQ(pTexture->m_CurrentLayout.GetLayout(0), ShaderResourceLayout);
}

//------------------------------------------------------------------------------------------------
// A task is a chunk of GPU work with a known resource footprint, so a task that declares no
// usages is refused.
TEST_F(GpuTaskGraphTest, TaskWithNoUsagesIsRefused)
{
    CGpuTask &task = m_Graph.CreateTask("NoUsages");
    EXPECT_THROW(m_Graph.PrepareTask(task), std::invalid_argument);
}

//------------------------------------------------------------------------------------------------
// A pass declares a texture once for each draw that reads it.  The declarations merge into one
// usage, so the pass places no barrier against itself, and a later write waits for every stage
// the pass read in.
TEST_F(GpuTaskGraphTest, RepeatedDeclarationsInOneTaskMerge)
{
    auto pTexture = CreateTexture(1, ShaderResourceLayout);
    CGpuTask &pass = m_Graph.CreateTask("Pass");
    m_Graph.DeclareTextureUsage(pass, pTexture.get(), ShaderResourceLayout,
        D3D12_BARRIER_SYNC_VERTEX_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    m_Graph.DeclareTextureUsage(pass, pTexture.get(), ShaderResourceLayout,
        D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    ASSERT_EQ(pass.TextureUsages.size(), 1u);
    EXPECT_EQ(pass.TextureUsages[0].Sync, D3D12_BARRIER_SYNC_VERTEX_SHADING | D3D12_BARRIER_SYNC_PIXEL_SHADING);
    EXPECT_TRUE(m_Graph.PrepareTask(pass).TextureBarriers.empty());

    const TaskBarriers &write = AddTask(pTexture.get(), D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_UNORDERED_ACCESS,
        D3D12_BARRIER_SYNC_COMPUTE_SHADING, D3D12_BARRIER_ACCESS_UNORDERED_ACCESS);
    ASSERT_EQ(write.TextureBarriers.size(), 1u);
    EXPECT_EQ(write.TextureBarriers[0].SyncBefore, D3D12_BARRIER_SYNC_VERTEX_SHADING | D3D12_BARRIER_SYNC_PIXEL_SHADING);
}

//------------------------------------------------------------------------------------------------
// ACCESS_COMMON covers every access, writes included, so a usage that declares it can't say
// whether the task writes; texture and buffer usages both refuse it.
TEST_F(GpuTaskGraphTest, CommonAccessUsageIsRefused)
{
    auto pTexture = CreateTexture(1, ShaderResourceLayout);
    CGpuTask &task = m_Graph.CreateTask("Common");
    EXPECT_THROW(m_Graph.DeclareTextureUsage(task, pTexture.get(), ShaderResourceLayout,
        D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_COMMON), std::invalid_argument);
    EXPECT_TRUE(task.TextureUsages.empty());

    CD3DX12_RESOURCE_DESC1 bufferDesc = CD3DX12_RESOURCE_DESC1::Buffer(256);
    CD3DX12_HEAP_PROPERTIES heapProp(D3D12_HEAP_TYPE_DEFAULT);
    CComPtr<ID3D12Resource> pBufferResource;
    ASSERT_TRUE(SUCCEEDED(m_pDevice->CreateCommittedResource3(
        &heapProp, D3D12_HEAP_FLAG_NONE, &bufferDesc, D3D12_BARRIER_LAYOUT_UNDEFINED, nullptr, nullptr, 0, nullptr,
        IID_PPV_ARGS(&pBufferResource))));
    CResource buffer(pBufferResource);
    EXPECT_THROW(m_Graph.DeclareBufferUsage(task, &buffer,
        D3D12_BARRIER_SYNC_VERTEX_SHADING, D3D12_BARRIER_ACCESS_COMMON), std::invalid_argument);
    EXPECT_TRUE(task.BufferUsages.empty());
}

//------------------------------------------------------------------------------------------------
// A subresource has one layout at a time, so one task can't declare it in two.
TEST_F(GpuTaskGraphTest, RepeatedDeclarationInAnotherLayoutIsRefused)
{
    auto pTexture = CreateTexture(1, ShaderResourceLayout);
    CGpuTask &pass = m_Graph.CreateTask("Pass");
    m_Graph.DeclareTextureUsage(pass, pTexture.get(), ShaderResourceLayout,
        D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE);
    EXPECT_THROW(m_Graph.DeclareTextureUsage(pass, pTexture.get(), D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COPY_SOURCE,
        D3D12_BARRIER_SYNC_COPY, D3D12_BARRIER_ACCESS_COPY_SOURCE), std::invalid_argument);
}

}
