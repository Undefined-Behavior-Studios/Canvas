# GPU Task Graph

`CGpuTaskGraph` derives the D3D12 Enhanced Barriers for the GPU work of one `ExecuteCommandLists` (ECL) scope on one queue. The work is a sequence of tasks. Each task declares the resources it uses and supplies a function that records its commands. The graph works in three phases:

1. **Build:** tasks are created and declared, in order. Nothing is recorded yet.
2. **Compile:** with every task in view, the graph resolves each barrier, each fixup, and each surface's final layout. It places every barrier the declarations call for, and only those.
3. **Execute:** the graph records each task's barriers and then its commands, in order, into one work command list, and submits it.

## Scope

The graph handles resource barriers: layout transitions and the sync and access hazards between tasks. Pipeline state, root signatures, descriptor heaps, and other command list state belong to each task's recording function.

## Execution Model

GPU work on a queue runs concurrently unless a barrier separates it. Tasks are inserted in order, and that order is the order their commands are recorded in, but it implies no waiting: two tasks with no barrier between them overlap on the GPU.

The graph compiles the whole sequence before recording any of it, so a barrier's contents can come from every task that depends on it, including tasks inserted after the first one.

A barrier goes between two tasks when they access the same subresource in a conflicting way. The graph finds those conflicts from the declared usage of each task, so a task's dependencies are the earlier tasks whose accesses it conflicts with:

- **A read after a write** waits for the write.
- **A write after a read or a write** waits for those accesses.
- **A use in a different layout** waits for the accesses in the earlier layout, and changes the layout.
- **A read after a read in the same layout** waits for nothing new.

### Fork and Join

A fork is two tasks that share no conflicting access, and a join is a task that reads what several earlier tasks wrote. Neither needs anything beyond usage declarations. In this example P writes A, two branches read A and write B and D, and J reads B and D:

| Task | Declares | Barriers before the task |
|---|---|---|
| P | writes A as a render target | none |
| Branch1 | reads A in compute, writes B as UAV | A: render target to shader resource, from `RENDER_TARGET` to `COMPUTE_SHADING \| PIXEL_SHADING` |
| Branch2 | reads A in pixel shading, writes D as a render target | none: its read of A shares the barrier before Branch1 |
| J | reads B and D in pixel shading | one group: B from `COMPUTE_SHADING`, D from `RENDER_TARGET` |

Branch1 and Branch2 run concurrently, and J waits on both. Swapping the two branches produces the same barriers.

### Concurrent Access to a Shared Resource

Some tasks access one subresource concurrently on purpose, such as two compute passes writing disjoint regions of one UAV. A usage declared with `GpuUsageFlags::Concurrent` places no barrier against the usage just before it on the same subresource when that usage is also concurrent, in the same layout, with the same access. The caller guarantees that the concurrent accesses touch disjoint memory. Every other pairing places barriers as usual, so the first concurrent usage after a write still waits for the write, and the first usage after a run of concurrent usages waits for all of them.

## Tasks

A task carries:

- the texture and buffer usages it declares;
- a recording function, which the graph calls with the command list to record into.

### Usage Declarations

A texture usage declares the surface, the subresources (`0xFFFFFFFF` for all of them), the layout the task requires, the sync scope of the task's access, the access itself, texture barrier flags, and usage flags. A buffer usage declares the buffer, sync, access, an optional byte range, and usage flags. Buffers have no layout.

Helpers such as `TextureUsagePixelShaderResource` and `BufferUsageVertexBuffer` return the correct layout, sync, and access for common patterns. They use queue-specific layouts, such as `DIRECT_QUEUE_SHADER_RESOURCE`, which can avoid texture decompression on some hardware.

### Layout-Only Usages

A usage with `SYNC_NONE` and `ACCESS_NO_ACCESS` requires a layout without accessing the subresource. It hands the subresource to a consumer outside the graph: DXGI for the present transition, or the `DATA_STATIC` bindings a finalized upload is waiting for. A layout-only usage is valid as its subresource's first usage in the graph, where the fixup barrier applies it. A layout-only usage of a subresource used earlier in the graph throws `std::invalid_argument` before the graph resolves any barriers.

### Recording Functions

The graph calls each task's recording function during execution, inside `Dispatch`. A recording function captures only what stays valid until then: raw pointers, GPU virtual addresses, and plain values owned by the caller that builds and dispatches the graph. For a frame that caller is `XGfxRenderQueue::ExecuteFrame`, which builds, compiles, and executes its graph within the one call, so captures from its stack stay valid.

Task records and their recording functions live in a per-graph arena that `Reset` clears, so building a graph allocates nothing per task once the arena has grown to the frame's size. Ref-counting smart pointers stay out of captures, since a captured smart pointer would hold its object for as long as the arena keeps the function.

## Subresource State

The graph keeps one state per subresource it has seen, for the whole graph. The state is the subresource's current **epoch**: the run of accesses since its last barrier. An epoch holds:

- the layout;
- the sync and access of every access in the epoch, ORed together;
- whether the epoch holds a write;
- the barrier that opened the epoch: the subresource's fixup barrier, or an in-graph barrier.

A whole-resource usage reads and updates the state of every subresource of the resource, so a whole-texture use after a single-mip use sees the mip's state.

### Barrier Rules

For each usage a task declares, the graph compares the usage with its subresource's epoch:

| Epoch | Usage | Result |
|---|---|---|
| none | any | first use: the usage starts the epoch, opened by the fixup barrier |
| reads only, same layout | read | the usage's sync and access are ORed into the barrier that opened the epoch, and into the epoch |
| concurrent, same layout and access | concurrent | ORed into the epoch, with no barrier |
| holds a write | read | new barrier, new epoch |
| any | write | new barrier, new epoch |
| any | different layout | new barrier, new epoch |

A new barrier takes `SyncBefore` and `AccessBefore` from the whole epoch, so a write after several reads waits for all of them. It takes `SyncAfter`, `AccessAfter`, and `LayoutAfter` from the usage, and `LayoutBefore` from the epoch. Every read that depends on one write shares the single barrier after that write.

Buffers follow the same rules on the whole buffer, without layouts or fixups.

### Enhanced Barrier Bit Rules

Reference: [D3D12 Enhanced Barriers](https://github.com/microsoft/DirectX-Specs/blob/master/d3d/D3D12EnhancedBarriers.md).

- **`ACCESS_NO_ACCESS` (`0x80000000`) is a sentinel** for no access. Merging assigns a real access over it, keeps a real access when the other side is `NO_ACCESS`, and ORs only real access bits together.
- **`SYNC_NONE` pairs with `ACCESS_NO_ACCESS`.** `SyncBefore = SYNC_NONE` means no earlier access in the ECL scope, and `SyncAfter = SYNC_NONE` means no later one.
- **Aggregate sync bits** such as `SYNC_ALL`, `SYNC_DRAW`, and `SYNC_COMPUTE` contain several explicit bits. Comparisons treat them as supersets. Declarations use the most specific bits that apply, to avoid needless stalls.
- **`ACCESS_COMMON` (`0`) is a wildcard** compatible with every access. Hazard detection treats it as a read. The graph uses explicit write bits for `AccessBefore`, since `ACCESS_COMMON` there implies every write and can flush caches needlessly.
- **Sequential barriers on one subresource** in an ECL scope: each barrier's `SyncBefore` contains the previous barrier's `SyncAfter`. Opening each barrier from the whole epoch satisfies this, since the epoch includes the previous barrier's `SyncAfter`.
- **Barrier-free access at an ECL boundary:** at the start of an ECL scope, the previous scope's work is complete. A first use whose committed layout matches its required layout needs no barrier.

## First Use and Fixups

A subresource's first usage in the graph assumes the subresource is already in the usage's layout, and records it in the graph's **initial-access table**: the expected layout, and the sync and access of every usage in the subresource's first epoch, ORed together. The first epoch ends at the subresource's first in-graph barrier.

During compilation, each subresource whose committed layout differs from its expected layout gets a **fixup barrier**: `SyncBefore = SYNC_NONE` and `AccessBefore = NO_ACCESS`, since the previous ECL scope is complete, and `SyncAfter` and `AccessAfter` from the initial-access table. The fixup barriers are the first barrier group of the work command list. A graph whose only usages are layout-only first uses produces fixups with `SyncAfter = SYNC_NONE`: an ECL scope of barriers alone, with no work to synchronize against.

After submission, each surface's committed layout is the layout of each subresource's final epoch.

## `DATA_STATIC` Resources

A descriptor range flagged `DATA_STATIC` promises that the resources it refers to are unchanged from when the descriptor table is set at record time until the command list finishes executing. A barrier in an earlier command list of the same ECL scope executes after the binding command list was recorded, so it breaks that promise; the debug layer reports it as error 1002.

So a resource bound through a `DATA_STATIC` range is in its permanent layout before any graph that binds it, with the transition already retired on the CPU timeline. `XGfxRenderQueue::FinalizeUploadAsShaderResource` does that for uploaded textures: a layout-only first use in a barrier-only ECL scope, and a fence token that the binding passes wait on. In the graph that binds it, the resource's usages need no layout change.

## Errors

The graph reports a caller error by throwing a standard exception before it changes any resource state: `std::invalid_argument` for an invalid usage, such as a late layout-only usage. The render queue's GEM methods catch every exception and return `ResultFromCurrentException()`, which maps `std::invalid_argument` to `InvalidArg`, `std::out_of_range` to `OutOfRange`, `std::bad_alloc` to `OutOfMemory`, `Gem::GemError` to its result, and `_com_error` to its HRESULT's result.

## Lifecycle

1. `Init` takes the device, the queue, and the command allocator pool.
2. **Build:** tasks are created, declared, and inserted, in order. `InsertTask` checks each usage, refusing invalid ones, and appends the task.
3. `Dispatch` **compiles** the graph, **executes** it into the work command list, submits that list in one ECL call, and commits each surface's final layouts.
4. `Reset` returns the allocator to the pool, with the fence value that covers the graph's work, and clears the tasks and the arena.
5. `ReleaseMemory` releases the graph's command list and pooled storage.

`Discard` ends a graph that fails before it is submitted, such as a frame that runs out of memory while it is built, in place of steps 3 and 4: it drops the tasks inserted since the last `Reset`, clears the arena, and resets the work command list's allocator, which no submitted work uses. Each surface's committed layouts are unchanged, since only `Dispatch` commits them, so the next graph builds as if the discarded one had never been.

Each graph is one ECL scope. Work outside a frame, such as finalizing an uploaded texture's layout, is a graph of its own, dispatched before the frames that use it.

## Future Directions

### Fork and Join Across Queues

A copy task on the copy queue, a render task on the direct queue, and a compute task on an async compute queue that needs both. Across queues, dependencies become fence signals and waits between ECL scopes, and resources follow queue ownership rules, such as the COMMON layout for access from several queues. The graph for each queue keeps deriving its barriers from usage; the cross-queue edges are what the tasks declare.
