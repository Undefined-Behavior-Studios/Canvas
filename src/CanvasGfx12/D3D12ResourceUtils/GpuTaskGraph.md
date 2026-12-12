# GPU Task Graph

`CGpuTaskGraph` derives the D3D12 Enhanced Barriers for the GPU work of one `ExecuteCommandLists` (ECL) scope on one queue. The work is a directed acyclic graph of tasks. Each task is a discrete chunk of GPU work: it declares the resources it uses and supplies a function that records its commands. The graph derives its edges from those declarations, and its barriers from its edges. The graph works in three phases:

1. **Build:** tasks are created, declared, and inserted, in order. Nothing is recorded yet.
2. **Compile:** with every task in view, the graph builds its dependency edges, then resolves each barrier, each fixup, and each surface's final layout from them. It places every barrier the edges call for, and only those.
3. **Execute:** the graph records the fixup barriers, then each task's barriers and commands, in insertion order, into one work command list, and submits it.

## Scope

The graph handles resource barriers: layout transitions and the sync and access hazards between tasks. Pipeline state, root signatures, descriptor heaps, and other command list state belong to each task's recording function.

## Execution Model

Tasks are inserted in order, and that order is the order their commands are recorded in. Recording order constrains the GPU in two ways:

- **Raster commands complete in call order.** Draws and render-target and depth-stencil clears update their targets in the order they were recorded, so a pixel write never races with an earlier draw's.
- **The graph treats every other command as reorderable.** Dispatches, copies, resolves, and the like may run concurrently unless a barrier separates them. Some of them serialize anyway, but the graph relies on none of that.

So two tasks with no barrier between them overlap on the GPU, except where raster order holds.

The graph compiles the whole graph before recording any of it, so a barrier's contents can come from every task that depends on it, including tasks inserted after the first one.

### Dependencies

A task depends on an earlier task when the two access the same subresource in a conflicting way. The graph derives each edge from the declared usages of the two tasks; a task declares its usages, and its edges follow from them:

- **A read after a write** depends on the write.
- **A write after a read or a write** depends on those accesses.
- **A use that needs a different layout** depends on the accesses in the earlier layout, and changes the layout.
- **A read after a read that can share its layout** adds no edge between the two reads.

An edge is an ordering constraint; a barrier is what the GPU needs to honor it. Most edges need a barrier: one that waits for the earlier access, makes its writes visible, changes the layout, or all three. An edge between **raster-ordered accesses** needs none: a render-target write after a render-target write, or a depth-stencil access after a depth-stencil write, in one layout, both made by raster commands. Call order already completes the earlier access first. The edge stays in the graph, so any schedule keeps the two tasks in order.

Each edge names the subresources that cause it. A task's dependencies are the union of the edges its usages produce. Every edge points from an earlier-inserted task to a later one, so the graph is acyclic and insertion order is one of its topological orders.

The **scope entry** is the graph's source. It stands for the state each subresource is in when the ECL scope starts, after all earlier work on the queue is complete. A task whose usage is its subresource's first in the graph depends on the scope entry through that subresource.

The compiled graph exposes each task's dependencies and barrier group, and the fixup barriers, so its structure can be inspected without a command list.

### Fork and Join

A fork is two tasks that share no conflicting access, and a join is a task that reads what several earlier tasks wrote. Neither needs anything beyond usage declarations. In this example P writes A, two branches read A and write B and D, and J reads B and D. Edges to the scope entry are left out:

| Task | Declares | Depends on | Barriers before the task |
|---|---|---|---|
| P | writes A as a render target | nothing | none |
| Branch1 | reads A in compute, writes B as UAV | P, through A | A: `RENDER_TARGET` to `DIRECT_QUEUE_SHADER_RESOURCE`, from `RENDER_TARGET` to `COMPUTE_SHADING \| PIXEL_SHADING` |
| Branch2 | reads A in pixel shading, writes D as a render target | P, through A | none: its read of A shares the barrier before Branch1 |
| J | reads B and D in pixel shading | Branch1, through B; Branch2, through D | one group: B from `COMPUTE_SHADING`, D from `RENDER_TARGET` |

Branch1 and Branch2 have no edge between them, so they run concurrently, and J waits on both. Swapping the two branches produces the same edges and the same barriers.

## Tasks

A task is a discrete chunk of GPU work with a known resource footprint: a pass, such as a geometry pass with all of its draws, a shadow pass, a composite, or a copy. Its usages cover every resource access its commands make, so the graph's edges describe the data flow of all the work in the scope. Every task declares at least one usage; `InsertTask` throws `std::invalid_argument` for a task with none.

A task carries:

- the texture and buffer usages it declares;
- a recording function, which the graph calls with the command list to record into.

### Usage Declarations

A texture usage declares the surface, the subresources (`0xFFFFFFFF` for all of them), the sync scope of the task's access, the access itself, and optionally a layout. A buffer usage declares the buffer, sync, and access. A buffer usage covers the whole buffer, as an Enhanced Barrier on a buffer does. Buffers have no layout.

A task has one usage per subresource or buffer. A pass declares a resource once for each command that uses it, and a declaration of subresources or a buffer the task already declared merges into the existing usage: sync and access are ORed together. A task declares a texture either whole or per subresource. Each of these throws `std::invalid_argument`: a declaration on a task already inserted, whose usages the graph has taken, two declared layouts of one subresource in one task, a texture declared both whole and per subresource in one task, and a subresource index past the texture's last.

A usage declares what the task does to the resource, in D3D12's own sync and access terms. The graph chooses each texture layout from those declarations (see Layouts), so most usages declare none. A declared layout is a real D3D12 layout, for the cases access alone doesn't determine.

Helpers such as `TextureUsagePixelShaderResource` and `BufferUsageVertexBuffer` return the correct sync and access for common patterns.

### Layout-Only Usages

A usage with `SYNC_NONE` and `ACCESS_NO_ACCESS` requires a layout without accessing the subresource, so it always declares its layout; one with no layout throws `std::invalid_argument`. `TextureUsagePresent` declares `COMMON`, which no access implies. A layout-only usage hands the subresource to a consumer outside the graph: DXGI for the present transition, or the `DATA_STATIC` bindings a finalized upload is waiting for. A layout-only usage is valid as its subresource's first usage in the graph, where the fixup barrier applies it. A layout-only usage of a subresource used earlier in the graph throws `std::invalid_argument` before the graph resolves any barriers.

### Recording Functions

The graph calls each task's recording function during execution, inside `Dispatch`. A recording function captures only what stays valid until then: raw pointers, GPU virtual addresses, and plain values owned by the caller that builds and dispatches the graph. Per-pass data that the caller builds on its stack, such as a pass's list of draws, is copied into the graph's arena (`CopyToArena`), and the recording function captures the copy. For a frame that caller is `XGfxRenderQueue::ExecuteFrame`, which builds, compiles, and executes its graph within the one call, so captures from its stack stay valid.

A recording function is self-contained. It sets all the command list state its commands rely on: pipeline state, root signature, root arguments, descriptor heaps, render targets, viewports, scissor rects, and primitive topology. It assumes nothing about the state an earlier task left in the command list, so a task's commands mean the same wherever the task executes.

The graph orders tasks, not the commands within one. Only one operation at a time may write a subresource, so a task that writes one subresource with several reorderable commands, such as two dispatches writing one UAV, records a barrier between them itself. Writes that look disjoint still race when they share a cache line.

Task records, their recording functions (`SetRecordFunction`), and the data copied for them live in a per-graph arena that `Reset` clears, so building a graph allocates nothing per task once the arena has grown to the frame's size. Ref-counting smart pointers stay out of captures, since a captured smart pointer would hold its object for as long as the arena keeps the function.

## Layouts

Each epoch of a texture subresource has one layout, and that layout allows every access in the epoch. The graph chooses it at compile time, with every usage in the epoch in view, from:

- **the accesses in the epoch;**
- **a declared layout:** an epoch takes a layout that one of its usages declares, and that layout must allow every access in the epoch;
- **the graph's queue type and the texture's queue scope**, the queue types that access the texture. Every texture has direct-queue scope, so it uses the `DIRECT_QUEUE_` variant of a layout where D3D12 has one. A transition between direct-queue layouts can skip decompression that a general layout would need on some hardware;
- **the committed layout**, for the first epoch: when the committed layout allows every access in the first epoch, the epoch keeps it, and needs no fixup.

For a direct-queue graph, an epoch with no declared layout gets:

| Accesses in the epoch | Layout |
|---|---|
| `RENDER_TARGET` | `RENDER_TARGET` |
| `DEPTH_STENCIL_WRITE`, with or without `DEPTH_STENCIL_READ` | `DEPTH_STENCIL_WRITE` |
| `DEPTH_STENCIL_READ` alone | `DEPTH_STENCIL_READ` |
| `UNORDERED_ACCESS` | `DIRECT_QUEUE_UNORDERED_ACCESS` |
| `COPY_DEST` | `DIRECT_QUEUE_COPY_DEST` |
| `RESOLVE_DEST` | `RESOLVE_DEST` |
| `SHADER_RESOURCE` alone | `DIRECT_QUEUE_SHADER_RESOURCE` |
| `COPY_SOURCE` alone | `DIRECT_QUEUE_COPY_SOURCE` |
| `RESOLVE_SOURCE` alone | `RESOLVE_SOURCE` |
| `SHADING_RATE_SOURCE` alone | `SHADING_RATE_SOURCE` |
| two or more of `SHADER_RESOURCE`, `COPY_SOURCE`, `DEPTH_STENCIL_READ`, `RESOLVE_SOURCE`, `SHADING_RATE_SOURCE` | `DIRECT_QUEUE_GENERIC_READ` |

A single read access type gets its own layout, and only an epoch that mixes read access types gets `DIRECT_QUEUE_GENERIC_READ`, since a specific layout can be cheaper to read. A usage whose access no layout allows together with the epoch's accesses opens a new epoch.

A usage whose own access the table doesn't cover, or that its declared layout doesn't allow, throws `std::invalid_argument` from `InsertTask`. A usage that needs a layout outside the table, such as `DIRECT_QUEUE_COMMON` for unordered access together with shader-resource access, declares it.

## Subresource State

The graph keeps one state per subresource it has seen, for the whole graph. The state is the subresource's current **epoch**: the run of accesses since its last barrier. An epoch holds:

- the layout;
- the sync and access of every access in the epoch, ORed together;
- whether the epoch holds a write;
- the tasks that access the subresource in the epoch;
- the barrier that opened the epoch: the subresource's fixup barrier, or an in-graph barrier;
- the epoch's predecessors: the tasks of the previous epoch, or the scope entry for the subresource's first epoch.

Every task in an epoch depends on each of the epoch's predecessors through the subresource. The barrier that opened the epoch is the boundary those edges cross, so one barrier carries every edge into the epoch. A raster-ordered access that joins an epoch also depends on the epoch's earlier raster writes, through edges that need no barrier.

A whole-resource usage reads and updates the state of every subresource of the resource, so a whole-texture use after a single-mip use sees the mip's state, and depends on the task that used the mip.

A barrier that leaves an epoch closes it: its sync and access become the barrier's SyncBefore and AccessBefore, and no later usage joins the epoch. When the subresources of a texture share an epoch and a barrier on one of them leaves it, a later read of another subresource waits on the epoch through its own barrier, so the barrier that opened the epoch for every subresource ends at the sync and access each leaving barrier starts from.

### Barrier Rules

For each usage a task declares, the graph compares the usage with its subresource's epoch:

| Epoch | Usage | Result |
|---|---|---|
| none | any | first use: the usage starts the first epoch, opened by the fixup barrier |
| reads only | a read that can share a layout with the epoch's reads | the usage joins the epoch: its sync and access are ORed into the barrier that opened the epoch, and into the epoch |
| raster-ordered writes | a raster-ordered access that the epoch's layout allows | the usage joins the epoch, with no barrier |
| any other | any | new barrier, new epoch |

A new barrier takes `SyncBefore` and `AccessBefore` from the whole previous epoch, so a write after several reads waits for all of them, and `LayoutBefore` from that epoch's layout. It takes `SyncAfter` and `AccessAfter` from every usage in the new epoch, ORed together, and `LayoutAfter` from the new epoch's layout. Every read that depends on one write shares the single barrier after that write.

Buffers follow the same rules on the whole buffer, without layouts or fixups.

### Enhanced Barrier Bit Rules

Reference: [D3D12 Enhanced Barriers](https://github.com/microsoft/DirectX-Specs/blob/master/d3d/D3D12EnhancedBarriers.md).

- **`ACCESS_NO_ACCESS` (`0x80000000`) is a sentinel** for no access. Merging assigns a real access over it, keeps a real access when the other side is `NO_ACCESS`, and ORs only real access bits together.
- **`SYNC_NONE` pairs with `ACCESS_NO_ACCESS`.** `SyncBefore = SYNC_NONE` means no earlier access in the ECL scope, and `SyncAfter = SYNC_NONE` means no later one. A usage that declares one without the other throws `std::invalid_argument`.
- **Aggregate sync bits** such as `SYNC_ALL`, `SYNC_DRAW`, and `SYNC_COMPUTE` contain several explicit bits. Comparisons treat them as supersets. Declarations use the most specific bits that apply, to avoid needless stalls.
- **`ACCESS_COMMON` (`0`) is a wildcard** covering every access, writes included. It suits a barrier that flushes all outstanding work on memory, such as an aliasing barrier for memory several resources share, but a usage that declares it can't say whether the task writes. So a usage declares explicit access bits, and a usage with `ACCESS_COMMON` throws `std::invalid_argument`. The barriers the graph derives from usages carry those explicit bits, since `ACCESS_COMMON` as `AccessBefore` implies every write and can flush caches needlessly.
- **Sequential barriers on one subresource** in an ECL scope: each barrier's `SyncBefore` contains the previous barrier's `SyncAfter`. Opening each barrier from the whole epoch satisfies this, since the epoch includes the previous barrier's `SyncAfter`.
- **Barrier-free access at an ECL boundary:** at the start of an ECL scope, the previous scope's work is complete. A first epoch whose committed layout allows all of its accesses needs no barrier.

## First Use and Fixups

A subresource's first usage in the graph starts its first epoch, and the graph records that epoch in its **initial-access table**: the expected layout, and the sync and access of every usage in the subresource's first epoch, ORed together. The first epoch ends at the subresource's first in-graph barrier. The fixup barrier is the boundary between the scope entry and the first epoch, so it follows the same rules as an in-graph barrier: one barrier carries the edges of every task in the epoch.

During compilation, each subresource whose committed layout differs from its expected layout gets a **fixup barrier**: `SyncBefore = SYNC_NONE` and `AccessBefore = NO_ACCESS`, since the previous ECL scope is complete, and `SyncAfter` and `AccessAfter` from the initial-access table. The fixup barriers are the first barrier group of the work command list. A graph whose only usages are layout-only first uses produces fixups with `SyncAfter = SYNC_NONE`: an ECL scope of barriers alone, with no work to synchronize against.

After submission, each surface's committed layout is the layout of each subresource's final epoch.

## `DATA_STATIC` Resources

A descriptor range flagged `DATA_STATIC` promises that the resources it refers to are unchanged from when the descriptor table is set at record time until the command list finishes executing. A barrier in an earlier command list of the same ECL scope executes after the binding command list was recorded, so it breaks that promise; the debug layer reports it as error 1002.

So a resource bound through a `DATA_STATIC` range is in its permanent layout before any graph that binds it, with the transition already retired on the CPU timeline. `XGfxRenderQueue::FinalizeUploadAsShaderResource` does that for uploaded textures: a layout-only first use in a barrier-only ECL scope, and a fence token, stamped when the scope is submitted, that the binding passes wait on. A second finalize of a texture the pending graph already finalizes adds nothing. In the graph that binds it, the resource's usages need no layout change.

## Errors

The graph reports a caller error by throwing a standard exception before it changes any resource state: `std::invalid_argument` for an invalid usage, such as a late layout-only usage. The render queue's GEM methods catch every exception and return `ResultFromCurrentException()`, which maps `std::invalid_argument` to `InvalidArg`, `std::out_of_range` to `OutOfRange`, `std::bad_alloc` to `OutOfMemory`, `Gem::GemError` to its result, and `_com_error` to its HRESULT's result.

## Lifecycle

1. `Init` takes the device, the queue, and the command allocator pool.
2. **Build:** tasks are created, declared, and inserted, in order. `InsertTask` checks each usage, refusing invalid ones, and appends the task.
3. `Compile` builds the edges and resolves the barriers, fixups, and final layouts. It records nothing and needs no command list, so the compiled graph can be inspected on its own.
4. `Dispatch` **compiles** the graph, unless `Compile` already has, **executes** it into the work command list, submits that list in one ECL call, and commits each surface's final layouts.
5. `Reset` returns the allocator to the pool, with the fence value that covers the graph's work, and clears the tasks, the edges, and the arena.
6. `ReleaseMemory` releases the graph's command list and pooled storage.

`Discard` ends a graph that fails before it is submitted, such as a frame that runs out of memory while it is built, in place of steps 3 to 5: it drops the tasks inserted since the last `Reset` and clears the arena. A `Dispatch` that fails while recording leaves the work command list open, and `Discard` closes it; the next `Dispatch` resets its allocator, which no submitted work uses. Each surface's committed layouts are unchanged, since only `Dispatch` commits them, so the next graph builds as if the discarded one had never been.

Each graph is one ECL scope. Work outside a frame, such as finalizing an uploaded texture's layout, is a graph of its own, dispatched before the frames that use it.

## Future Directions

### Scheduling

Insertion order is one topological order of the graph, and the compiled graph admits others. A scheduler could move independent tasks together so that their barriers share one group, or cull a task whose writes no later task reads and no consumer outside the graph needs. Self-contained recording functions are what make a task movable.

### Discarding Usages

A usage that overwrites a whole subresource, such as a full clear or a full copy, doesn't need its previous contents. Its barrier could take `LayoutBefore = UNDEFINED` with `AccessBefore = NO_ACCESS`, and `D3D12_TEXTURE_BARRIER_FLAG_DISCARD` where it applies: it still waits for earlier work, but with no flush and no decompression. The same holds for a fixup, so a target that every frame clears first would never transition from its committed layout.

### Async Commands

D3D12's async copy, resolve, clear, and fill commands drop the serialization of their older counterparts, so independent copies and clears can overlap. The graph already treats those commands as reorderable, so recording functions can switch to them without any change to the graph. They need a newer Agility SDK than Canvas uses.

### Fork and Join Across Queues

A copy task on the copy queue, a render task on the direct queue, and a compute task on an async compute queue that needs both. Across queues, the edges come from usage as they do within a queue, and an edge between tasks on different queues becomes a fence signal and wait. Open points:

- **Queue scope:** a texture accessed from several queue types can't use `DIRECT_QUEUE_` layouts. Its scope decides its layouts, such as `DIRECT_QUEUE_GENERIC_READ_COMPUTE_QUEUE_ACCESSIBLE` for reads from direct and compute queues.
- **Layouts per queue type:** a compute-queue graph uses the `COMPUTE_QUEUE_` variants, and a copy-queue graph uses `COMMON` for every texture usage, since copy queues support no other layout and no layout transitions.
- **Fence barriers** express a cross-queue edge within command lists, in place of split barriers. They need a newer Agility SDK than Canvas uses.
- **No return trips:** a wait chain that leaves a queue and comes back to it through another queue's fences isn't supported, so a fork to async compute and back needs another form.
