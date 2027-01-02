# CanvasGfx12

The Direct3D 12 graphics backend for Canvas. CanvasGfx12 is a DLL plugin, loaded at runtime, and exposes `XGfxDevice`, from which all GPU objects are created.

This document describes the current state of the design. CanvasGfx12 is still being developed; subsystems described here may be extended, restructured, or replaced as the project evolves.

## Prerequisites

CanvasGfx12 requires:

- **Windows 10 version 1909 or later** with a D3D12-capable GPU.
- **The D3D12 Agility SDK** whose version `src/CanvasGfx12/CMakeLists.txt` names. CMake downloads it from NuGet when it configures the build, and the build stops if it cannot. CanvasGfx12 compiles against its headers, and the build stages its runtime in a `D3D12` folder beside the executables. Each executable that creates a device exports `D3D12SDKVersion` (from the `CanvasD3D12AgilityVersion` target) and `D3D12SDKPath` so that it loads that runtime; on an older runtime, device creation logs why and returns `Unavailable`.
- **D3D12 Enhanced Barriers** support. The backend creates an `ID3D12Device16` and uses `D3D12_BARRIER_LAYOUT` / `ID3D12GraphicsCommandList7::Barrier`. Drivers that do not support Enhanced Barriers will fail at device creation.
- **D3D_FEATURE_LEVEL_11_0** as the minimum feature level.

The device is created with `ID3D12DeviceFactory::CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, ...)`, which selects the default adapter. Feature queries use `ID3D12Device16::CheckFeatureSupport1` with the Agility SDK version CanvasGfx12 is built against, so a newer runtime reports no capability CanvasGfx12 was not written for. Tight-alignment support is queried at runtime and used opportunistically for smaller heap units when available.

## Overview

CanvasGfx12 translates the abstract Canvas graphics interfaces into D3D12 API calls. Its major responsibilities are:

- **Resource allocation and lifecycle** across GPU heaps, buffer pools, and deferred-release queues.
- **Automatic barrier management** via a DAG-based task graph that uses D3D12 Enhanced Barriers.
- **Frame rendering** through a deferred shading pipeline with a 5-target G-buffer, fullscreen composition, and UI overlay.
- **Asynchronous uploads** on a dedicated COPY queue with cross-queue fence synchronization.

All public types are [GEM](../../deps/GEM) interfaces. GEM is a lightweight COM-style object model that provides reference counting (`AddRef`/`Release`), interface discovery (`QueryInterface`), and 64-bit interface IDs. Smart pointers (`Gem::TGemPtr<T>`) automate lifetime management. Concrete classes declare their supported interfaces with the `BEGIN_GEM_INTERFACE_MAP` / `GEM_INTERFACE_ENTRY` / `END_GEM_INTERFACE_MAP` macros. The `TGfxObject<T>` template used throughout CanvasGfx12 is a convenience base class that wires up GEM interface mapping and registers the object with the `XEngine` root. See the [GEM interface model](../CanvasCore/README.md#gem-interface-model) in the CanvasCore spec for interface rules and the [GEM repository](../../deps/GEM) for the implementation.

## Plugin Entry Point

The DLL exports a `CreateCanvasPlugin` factory. CanvasCore's `LoadPluginLibrary` calls it to obtain the plugin, whose `XGfxBackend` interface creates `CDevice12` objects on demand. The plugin has no static registration; all wiring happens through GEM interface discovery.

## Life of a Frame

Before diving into subsystems, here is the end-to-end sequence for rendering a single frame. The renderer in CanvasCore decides what the frame draws and describes it in a `GfxFrameDesc` (see [Rendering](../../docs/Rendering.md)); everything below `ExecuteFrame` happens inside CanvasGfx12.

```
Renderer                         CanvasGfx12
--------                         -----------
pRenderQueue->ExecuteFrame(f)    Checks the whole description; a frame that
                                 fails records nothing.
                                 Creates/resizes the G-buffers and depth buffer
                                 to the largest view that draws a world.
                                 For each view, in order, and each of its
                                 contents, in order:
                                   World:
                                     Pack lights, fit shadows, bin lights into
                                     the view's tiles and z-bins, upload
                                     per-world constants.
                                     Insert the geometry pass: clear the view's
                                     corner of the G-buffers and depth buffer,
                                     then draw every mesh item and displaced draw.
                                     Insert the shadow pass: draw each light's
                                     shadow casters into the shadow atlas.
                                     Insert the composition pass: draw the
                                     view's rectangle with deferred lighting.
                                   UI draw list:
                                     Insert glyph atlas writes as copy tasks.
                                     Insert one UI task that draws its
                                     primitives in order, in the view.
                                 Dispatch the frame graph:
                                   Wait on copy-queue fence (if uploads pending).
                                   Compile: derive edges, barriers, fixups.
                                   Record fixups, then each task's barriers
                                   and commands, into the work CL.
                                   Submit the work CL via ECL.
                                 Signal the render fence.

pRenderQueue->Present(pSC)       Dispatch work recorded since the frame, if any.
                                 Dispatch present task graph:
                                   Transition back buffer to COMMON.
                                 Signal the render fence again.
                                 Wait on DXGI frame-latency waitable object.
                                 Call IDXGISwapChain::Present.
                                 Reclaim completed upload ring space,
                                 retired buffers, and deferred GEM refs.
```

A complete bootstrap sequence showing device creation, scene setup, and the render loop can be found in the [top-level README](../../README.md#getting-started).

## Device

`CDevice12` is the root object for the backend. It wraps an `ID3D12Device16` and owns the two major infrastructure pieces: the resource manager and the copy queue. It creates its one render queue when it is created, holds it, and serves as the factory for swap chains, buffers, textures, materials, mesh data, and UI elements. Like every object the device creates, the render queue and swap chains point back at the device weakly, so the app releases the device last.

On initialization, CDevice12 creates the D3D12 device, queries adapter information, and, when the device runs with validation, registers a validation-layer message callback that routes diagnostics through the Canvas logger.

Each device comes from its own `ID3D12DeviceFactory`, with `D3D12_DEVICE_FACTORY_FLAG_DISALLOW_STORING_NEW_DEVICE_AS_SINGLETON` set, so it is a D3D12 device of its own rather than the runtime's shared device for the adapter. The device's `GfxDeviceDesc::Validation` configures that factory's `ID3D12Debug` interface: `DebugLayer` enables the debug layer, and `GpuBased` also enables GPU-based validation. The setting applies to that device alone, and CanvasGfx12 changes no process-wide D3D12 state. The device logs its level at info level as `D3D12 validation: off|debug-layer|gpu-based`.

### Ownership and Destruction Order

The application holds a `TGemPtr<XGfxDevice>` that ref-counts the device. The device is the last graphics object destroyed. Shutdown proceeds in this order:

1. **The render queue** is released first, by the device's destructor. `Uninitialize` drains the GPU by waiting on the render fence, runs `ProcessCompletedWork` to free deferred resources, unregisters the queue's timeline from the resource manager, and shuts down the per-queue upload ring.
2. **The rest of the CDevice12 destructor** runs. It shuts down the copy queue, which drains its GPU work and unregisters its timeline. Then it calls `m_ResourceManager.Shutdown()`, which drains all remaining timelines, clears the buffer pool buckets, and breaks the `CDevice12 -> pool -> CBuffer12 -> CDevice12` reference cycle.
3. In debug builds, the D3D12 debug callback is unregistered before the logger is released.

Getting this order wrong causes D3D12 validation errors or leaks. The key constraint is that the copy queue must shut down before the resource manager because it defers releases through the manager's per-timeline queues.

Key factory methods:

| Method | Creates |
|---|---|
| `CreateSwapChain` | `CSwapChain12`, presented through the device's render queue |
| `CreateTexture` | `CTexture12` |
| `CreateBuffer` | `CBuffer12` |
| `CreateMeshData` | `CMeshData12` |
| `CreateMaterial` | `CMaterial12` |
| `AllocateStructuredBuffer` | Pooled buffer via resource manager, staged through copy queue |
| `UploadTextureRegion` | Texture upload via copy queue staging |

Each factory names its object with the `name` it takes, and a texture's or buffer's D3D12 resource takes the same debug name, which PIX and the debug layer show. `SetName` on a texture or buffer renames its resource too. An unnamed buffer's resource takes a debug name of its memory usage, such as `CanvasGfx_UploadBuffer`. Mesh data names its stream buffers from its name when it is created, such as `Walls_Positions`, and keeps those names when `SetName` renames the mesh data. The render queue names its own textures, such as `DepthBuffer`, `ShadowAtlas`, and `GBufferNormals`.

Memory usage types map directly to D3D12 heap types:

| Canvas Usage | D3D12 Heap Type |
|---|---|
| `DeviceLocal` | `DEFAULT` |
| `HostWrite` | `UPLOAD` |
| `HostRead` | `READBACK` |

All resources are created with `D3D12_RESOURCE_DESC1` and `D3D12_BARRIER_LAYOUT` for Enhanced Barriers compatibility. Debug builds tag every resource with a human-readable name for PIX and the validation layer.

### Initial Texture Layouts

The initial barrier layout assigned at creation depends on the heap type:

| Heap Type | Initial Layout |
|---|---|
| `DEFAULT` | `COMMON` |
| `UPLOAD` | `UNDEFINED` |
| `READBACK` | `UNDEFINED` |

Textures on the default heap start in COMMON, which is the layout required by copy-queue destinations. The task graph's first-use semantics handle the transition from COMMON to whatever layout the first task requires.

### Error Handling

Most factory methods return `Gem::Result`. On failure they return an error code such as `Gem::Result::Fail` or `Gem::Result::OutOfMemory`. The application should check every result; the `Gem::ThrowGemError` helper converts a failed result into a C++ exception for code paths that prefer exception-based control flow. D3D12 HRESULT failures are converted by `ThrowFailedHResult`.

## Resource Allocator

`CResourceAllocator` routes allocation requests through a tiered strategy. Small and medium allocations are placed into shared `ID3D12Heap` objects managed by buddy sub-allocators. Large allocations fall back to committed resources.

### Heap Pools

Two heap pools cover the sub-committed range:

| Pool | Unit Size | Heap Size | Use Case |
|---|---|---|---|
| **Small** | 256 B or 64 KB | 512 KB or 4 MB | Textures and buffers that fit in a single small heap |
| **Large** | 64 KB | 64 MB | Buffers and textures up to 64 MB |

The small pool's unit size depends on hardware support for tight alignment, queried via `D3D12_FEATURE_D3D12_TIGHT_ALIGNMENT` at initialization. When tight alignment is available the small pool uses 256-byte units; otherwise it falls back to 64 KB.

### Allocation Routing

```
if size <= SmallHeapSize and alignment <= SmallUnitSize
    --> placed allocation in Small pool
else if size <= LargeHeapSize
    --> placed allocation in Large pool
else
    --> committed resource
```

Within each pool, the buddy allocator grows on demand by adding new heaps. When a heap becomes completely free its `ID3D12Heap` is moved to a per-pool free list capped at 8 entries, reducing D3D12 heap creation churn.

### Allocation Key Encoding

Every placed allocation carries a 64-bit key that encodes the buddy block start, allocator tier, and block size in units:

```
[sizeInUnits:24 | tier:8 | blockStart+1:32]
```

A key of zero means committed. The `+1` on `blockStart` reserves zero for the committed sentinel.

The destructor checks that all buddy blocks are free and logs an error if leaks are detected.

## Resource Manager

`CResourceManager` sits above the allocator and owns the buffer pool, fence timelines, and deferred-release queues. It is pinned by pointer from `CDevice12` and is not reference-counted, avoiding circular references.

### Fence Timelines

Each command queue registers an `ID3D12Fence` with the manager and receives a stable `TimelineId`. Deferred operations carry a lightweight `FenceToken`:

```cpp
struct FenceToken
{
    uint32_t TimelineId;
    UINT64   Value;
};
```

A `FenceTimeline` holds the fence COM pointer along with two deques: retired buffers and deferred GEM object references. Because each timeline has exactly one producer, values within each deque are monotonically increasing, so a front-to-back drain correctly processes completed entries.

### Buffer Pool

Short-lived vertex buffers are recycled through a power-of-2 bucketed pool:

| Property | Value |
|---|---|
| Minimum bucket | 256 B (2^8) |
| Maximum bucket | 64 KB (2^16) |
| Bucket count | 9 |
| Per-bucket capacity | 8 |

`AcquireBuffer` pops a buffer from the smallest bucket that satisfies the request. `RetireBuffer` enqueues the allocation to the appropriate fence timeline. `Reclaim` walks every timeline, compares the fence's completed value against each retired entry, and either recycles the buffer into its bucket or drops it when the bucket is full.

Deferred GEM references follow the same pattern: `DeferRelease` enqueues a reference; `Reclaim` releases it once the fence value has been reached.

**When to use DeferRelease**: call `DeferRelease` any time a GEM object is still referenced by in-flight GPU work. For example, when the render queue finishes recording a frame it defers release of the glyph atlas pages that the frame's UI draws read during execution. Letting a `TGemPtr` go out of scope is only safe when the GPU has already finished consuming the object, which is usually only guaranteed after a fence wait.

### Thread Safety

All public methods acquire a mutex. To avoid deadlock when `CBuffer12` destructors call back into `Free`, the lock is released before destroying reclaimed objects. Thread-local scratch storage holds the objects until destruction completes outside the lock.

## Buffers

`CBuffer12` wraps an `ID3D12Resource` buffer and tracks allocation metadata so the correct cleanup path runs at destruction. When the buffer was sub-allocated from a buddy pool, the destructor decodes the allocation key and returns the block to the resource allocator. Committed allocations release the COM pointer and nothing more.

## Textures

`CTexture12` represents a GPU texture resource: a render target, shader resource, depth buffer, or swap chain back buffer. It inherits from `CTextureResource`, which provides per-subresource layout tracking for Enhanced Barriers.

### Layout Tracking

`SubresourceLayout` tracks the committed D3D12 barrier layout for every subresource of a texture. It is optimized for the common case where all subresources share a single layout:

- **Uniform mode** stores one layout value with no heap allocation.
- **Per-subresource mode** expands to a vector when different subresources diverge.
- `TryCollapse` checks whether all entries match and folds back to uniform mode.

The **committed layout** on `CTexture12::m_CurrentLayout` represents the layout the GPU will find the resource in at the start of the next `ExecuteCommandLists` scope. The task graph reads this state when it compiles, to choose each subresource's first layout and its fixup barrier, and writes it back after dispatch to reflect the layout of each subresource's final epoch. Within a task graph, barrier resolution uses the graph's own state for each subresource rather than the committed layout; the two are reconciled only at the ECL boundary.

Swap chain back buffers are special-cased: the texture holds a weak pointer to its owning `CSwapChain12` so it can be re-associated when DXGI rotates the back buffer index.

### Sealed Textures

A sealed texture's contents are final (see [Rendering](../../docs/Rendering.md#textures)). Every texture, sealed or unsealed, is bound through descriptor ranges flagged `DATA_STATIC_WHILE_SET_AT_EXECUTE`, and the task graph's first use of a texture after its uploads transitions it to the layout the use requires.

`Seal` returns `InvalidArg` for a swap chain's back buffer. `UploadTextureRegion` returns `InvalidArg` for a sealed texture, and `ExecuteFrame` refuses a frame with a view that targets a sealed texture or a texture write into one.

## GPU Task Graph

`CGpuTaskGraph` derives the Enhanced Barriers for the GPU work of one `ExecuteCommandLists` scope. Each task declares the textures and buffers it uses and records its commands; the graph places a barrier wherever two tasks access a subresource in a conflicting way, so work with no conflict runs concurrently. Every read that depends on one write shares a single barrier. Usages declare sync and access, and the graph chooses each layout. Fixup barriers bring each texture from its committed layout to the layout of its first epoch, and the graph commits each texture's final layout after dispatch. The graph compiles with every task in view, and records each task's commands only when it is dispatched.

The graph lives in `D3D12ResourceUtils` and is specified in [GpuTaskGraph.md](D3D12ResourceUtils/GpuTaskGraph.md): the execution model, fork and join, usage declarations, layout-only usages, the barrier rules and Enhanced Barrier bit rules, fixups, `DATA_STATIC` resources, errors, and the lifecycle.

## Render Queue

`CRenderQueue12` wraps a D3D12 DIRECT command queue and orchestrates the per-frame rendering pipeline. It is single-threaded by design; all methods must be called from one thread.

### Frame Flow

```
ExecuteFrame      Check the frame description; record and dispatch its views
Present           Dispatch remaining work, present the swap chain, reclaim resources
```

`ExecuteFrame` checks the whole frame description before recording anything, so a frame that fails changes nothing, and logs why it refuses a frame as an error (`RefuseFrame`), naming the view, world, item, or draw list at fault. The checks include each world's projection, which must be a reverse-Z perspective projection with finite clip distances for light binning and the composite's view depth, each target's format, which must be a blendable render-target format, and its sample count, which must be one, so creating a view's pipeline states succeeds. Work recorded before the frame, such as texture uploads, is dispatched first, so the frame graph then holds only the frame's work; a failure while recording, such as running out of memory, discards the open graph unsubmitted (`CGpuTaskGraph::Discard`), its draw lists' texture writes included, along with the frame's world state and UI draw lists, and takes back the upload and descriptor ring space the frame allocated (`DiscardUnsubmitted`). Each view resolves its target's render-target view and rectangle once (`BeginView`), and its contents record in order into that rectangle. Every world of the frame draws into the same G-buffers and depth buffer, in their top-left corner at the size of its view.

After dispatching, `ExecuteFrame` waits for the GPU to finish the frame three before it and reclaims completed resources, so a caller that renders without presenting stays as far ahead of the GPU, and holds as much, as one that presents. The single-threaded design means there is no locking on these paths; calling them from multiple threads causes undefined behavior.

### Task Graphs

The render queue owns two `CGpuTaskGraph` instances:

| Graph | Purpose |
|---|---|
| **Frame** | The frame's work in the order it is recorded: uploads, each world's geometry, shadow, and composition passes, glyph atlas writes, and the UI draw lists' primitives |
| **Present** | Back buffer transition to COMMON for DXGI presentation |

Each graph has its own work command list and pulls allocators from a shared `CCommandAllocatorPool`. Each graph maps to one `ExecuteCommandLists` call, and ECL submissions on the same queue execute in order.

Each task is a pass: a world's geometry pass with all of its draws, its shadow pass, its composition, a UI draw list, or a copy. The graph records each task's commands when `Flush` dispatches it, in insertion order, into the frame graph's one command list. Each task sets all the command list state it draws with (pipeline state, root signature and arguments, descriptor heaps, render targets, viewport, and scissor), and takes the per-view values among them, such as its viewport and pipeline state, when it is created. A pass's draw list is copied into the graph's arena (`CopyToArena`), where its recording function reads it at dispatch. The graph places the barriers between tasks from their declared usage, so work drawn into a texture is complete before a later task samples it. The present graph exists only to emit the back-buffer transition to COMMON, after the frame's work.

### Descriptor Heap Management

The shader-visible **CBV/SRV/UAV heap is owned by the device** (`CDevice12`) and shared across all render queues, so per-resource descriptors have a single stable home that any queue can bind. The sampler, RTV, and DSV heaps remain per-render-queue.

| Heap | Type | Count | Visibility | Owner |
|---|---|---|---|---|
| CBV/SRV/UAV | Shader resource | 65,536 | Shader-visible | Device (shared) |
| Sampler | Sampler | 1,024 | Shader-visible | Render queue |
| RTV | Render target view | 64 | CPU-only | Render queue |
| DSV | Depth stencil view | 64 | CPU-only | Render queue |

#### Shared CBV/SRV/UAV heap partitioning

The shared heap is split into two regions managed by different allocators:

| Region | Slots | Allocator | Lifetime |
|---|---|---|---|
| Persistent | `[0, 32768)` | `CDescriptorHeapAllocator` (free-list) | Per-resource - freed when the resource is destroyed |
| Transient | `[32768, 65536)` | `CDescriptorRing` (per queue) | Per-frame - recycled once the GPU retires the frame |

The split is a tunable constant (`CDevice12::kNumPersistentSrvDescriptors`).

**Persistent region** (`CDescriptorHeapAllocator`): size-segregated free lists (one per block size) plus a bump pointer, giving O(1) allocate/free with exact-fit reuse and no rounding waste. It hands out contiguous slot runs which live until explicitly freed, and is the home for descriptors that are created once and bound by GPU handle every draw - vertex-stream and material-texture SRVs that scale with the number of *live resources*, not draw calls.

**Transient region** (`CDescriptorRing`): a fence-protected ring for dynamic per-draw / per-frame descriptors. Slots are handed out as contiguous runs and advance through the region as a ring; a slot is not reused until the GPU work that referenced it has retired. The ring records a per-submission `{fenceValue, slotCount}` marker each frame (`MarkSubmissionEnd` in `Flush`) and releases completed submissions in `ProcessCompletedWork` (`Reclaim`), mirroring `CUploadRing`. The RTV and DSV heaps are each managed by their own `CDescriptorRing` over the whole per-queue heap (base slot 0); the SRV ring is given a base offset so it manages only the transient partition of the shared heap.

When wrap-around would overwrite a slot still referenced by in-flight GPU work, the ring blocks on this queue's fence and reclaims completed submissions before reusing those slots, so a descriptor in flight can never be overwritten. Because a descriptor heap cannot be resized, a single frame that demands more transient slots than the partition holds cannot be satisfied and raises `OutOfMemory` rather than silently corrupting in-flight descriptors.

The transient partition is owned by the device's **render queue**, claimed via `CDevice12::AcquireTransientSrvRange` when the queue is created and released at teardown. A GPU has one rendering engine, so the device creates one render queue; a second claim fails fast (`Gem::Result::Unavailable`) rather than letting two rings hand out overlapping slots. Future compute queues (physics, work graphs) are expected to address resources through the persistent region or root descriptors, not this transient ring - sharing it could let a long-running compute submission stall rendering or create a render/compute fence lock inversion.

> Migration in progress: per-resource residency (moving mesh vertex-stream and material-texture SRVs into the persistent region, and the per-object constant buffer to a root CBV) is being wired up. Until it lands, the geometry path still allocates its per-draw descriptor table from the transient ring, so the transient `OutOfMemory` ceiling above still bounds draws per frame. Persistent residency removes that ceiling because geometry stops consuming transient slots entirely.

### Root Signatures and Pipeline States

All PSOs are created lazily on first use and cached for the lifetime of the render queue. The composition, text, and rect pipelines draw into views of any render-target format, so each keeps one pipeline state per format it has drawn into.

**Geometry pass** (default PSO):
- Slot 0: root CBV at b0 for per-frame constants.
- Slot 1: root SRV at t0 for the position stream.
- Slot 2: root UAV at u0, reserved.
- Slot 3: descriptor table covering CBV[2] at b1-b2, SRV[9] at t1-t9, UAV[2] at u1-u2.
- Static sampler s0: linear wrap with anisotropic mip filtering.
- No input layout. Vertices are fetched from structured buffers using `SV_VertexID`.
- 4 render targets matching the G-buffer formats. D32_Float depth with reverse-Z.

**Composition pass**:
- Slot 0: root CBV at b0 for per-frame constants (camera, light counts, light tile and z-bin parameters, shadow atlas parameters, sky/background parameters).
- Slot 1: descriptor table with SRV[8] at t0-t7 and SRV[1] at t11: G-buffer (normals t0, diffuse t1), the depth buffer read as R32_Float (t2), optional skybox cube A (t3), optional skybox cube B (t4), optional stars cube (t5), optional moon billboard texture (t6), optional shadow atlas (t7), and the emissive G-buffer (t11), the table's ninth descriptor, placed after the root SRVs' registers. Unbound slots hold null SRVs; shader flags select active branches.
- Slot 2: root SRV at t8 for `StructuredBuffer<HlslLight>` (the per-frame light table, sized to `PerFrame.LightCount`). Always bound; a one-element dummy is uploaded when no lights are visible so the slot is never null.
- Slot 3: root SRV at t9 for `StructuredBuffer<uint2>` - the light z-bins: each z-bin's lowest and highest binned light index (see [Light Binning](#light-binning)).
- Slot 4: root SRV at t10 for `StructuredBuffer<uint>` - the light tile masks: each tile's `LightTileWordCount` mask words, back to back in tile order. A one-element dummy is bound when there are no binned lights.
- Static samplers: s0 = point/clamp (G-buffer texel fetch), s1 = linear/wrap (cubemap / stars sampling), s2 = linear/clamp (moon billboard), s3 = hardware PCF comparison sampler (GREATER_EQUAL reverse-Z, OPAQUE_WHITE border for shadow atlas).
- Single render target at the view's format. No depth.

**Text pass** (glyph runs):
- Slot 0: root CBV at b0 for `HlslTextConstants` (screen size).
- Slot 1: root SRV at t0 for `StructuredBuffer<HlslGlyphInstance>`: every glyph of the frame's glyph runs, in the upload ring.
- Slot 2: descriptor table with SRV[1] at t1 for the glyph run's atlas page.
- Static sampler s0: linear clamp.
- Premultiplied alpha blending: `ONE / INV_SRC_ALPHA`.
- The vertex shader expands each glyph instance to a 6-vertex quad using `SV_VertexID`. A glyph run binds the glyph buffer's root SRV at its first glyph and draws from vertex 0, since `SV_VertexID` counts from zero in each draw.

**Rect pass** (boxes):
- Slot 0: root CBV at b0 for `HlslRectConstants` (screen size, opacity, the box's rectangle, corner radii, border widths, fill color, and border colors), visible to both shaders.
- No vertex buffer - the vertex shader derives the quad from `SV_VertexID` and the constants, grown by a pixel on each side so every pixel the box partly covers is drawn.
- The pixel shader finds the pixel's signed distance to the box's rounded outer edge and to its border's inner edge, and anti-aliases each over one pixel. A pixel in the border along an edge takes the edge's color; in a corner, it blends the two edges' colors by its angle around the corner.
- Premultiplied alpha blending: `ONE / INV_SRC_ALPHA`.

### G-Buffer

The geometry pass writes to four render targets simultaneously:

| Target | Format | Content |
|---|---|---|
| 0 | R10G10B10A2_UNorm | World-space normals (encoded to [0,1]), coverage flag in alpha |
| 1 | R10G10B10A2_UNorm | Diffuse albedo color |
| 2 | R8G8B8A8_UNorm | Roughness (R), metallic (G), ambient occlusion (B) |
| 3 | R11G11B10_Float | Linear emissive color |

A pixel's world position comes from the depth buffer: the composition rebuilds it from the pixel's depth (see [Composition](#composition)).

A D32_Float depth buffer uses reverse-Z with `GREATER_EQUAL` comparison. In reverse-Z the near plane maps to 1.0 and the far plane to 0.0, which distributes floating-point precision more evenly across the depth range and virtually eliminates z-fighting at large distances. The depth buffer also has shader-resource usage, so the composition reads it through an R32_Float SRV, as it does the shadow atlas. G-buffers are created lazily and grow to the largest view of a frame that draws a world; they never shrink, so frames whose world views differ in size share them. A world draws into their top-left corner, the size of its view, and clears only that region. Their formats are fixed, so the pipeline states that draw into them last the life of the render queue.

### Geometry Drawing

The geometry pass draws the mesh items without `GfxMeshItemFlags::ShadowsOnly`; an item with it only casts shadows, for the lights that list it. For each mesh item it draws, the render queue:

1. Looks up the per-material-group vertex streams (position, normal, UV0, tangent) and index buffer.
2. Resolves the material, the item's or else the group's default, and gathers its textures by role.
3. Builds material flags that enable or disable uber-shader branches.
4. Uploads per-object constants to the upload ring.
5. Allocates 13 descriptors and populates them with CBVs for the per-object constants, SRVs for vertex streams and textures, and null UAV placeholders.
6. Adds the draw to the world's geometry pass, which declares the buffer and texture usages of all its draws and records them in order, the displaced draws after the others.

Positions are bound as a root SRV at t0 by GPU virtual address. Remaining vertex streams and material textures are bound through the descriptor table.

### Displaced Mesh Drawing (Tessellation Path)

When a mesh item's material group has a material with a `GfxDisplacementDesc` attached (`XGfxMaterial::SetDisplacement`) and the mesh uses `PatchList4CP` topology, the render queue routes it through the displaced-mesh pipeline instead of the standard geometry PSO. This path uses a VS+HS+DS+PS quad-patch pipeline; the VS reads per-CP positions, UVs, and base normals from `StructuredBuffer<float4>`/`StructuredBuffer<float2>`/`StructuredBuffer<float4>` SRVs (t4 / t5 / t6) backed by the mesh's own vertex buffers - no IA bindings.

The displaced PSO root signature:
- Slot 0: root CBV at b0 for per-frame constants.
- Slot 1: root CBV at b1 for per-tile `HlslDisplacedConstants` (per-tile world transform, `MapScale`, `MapBias`).
- Slot 2: descriptor table with SRV[1]: displacement-map texture (t0). Visibility ALL (HS samples for curvature LOD, DS samples for the displacement offset).
- Slot 3: descriptor table with SRV[3]: albedo / AO / roughness atlases (t1..t3). Visibility PIXEL.
- Slot 4: descriptor table with SRV[3]: per-CP position + UV0 + normal StructuredBuffer SRVs (t4..t6). Visibility VERTEX.
- Static sampler s0: linear/clamp for displacement-map and atlas sampling.

`HlslDisplacedConstants` is uploaded to the upload ring once per displaced draw. Its descriptor tables' ranges, the control-point buffers' included, are flagged `DATA_STATIC_WHILE_SET_AT_EXECUTE`, as every texture's are (see [Sealed Textures](#sealed-textures)).

The per-draw world tile rect for shadow / cull aggregation is derived by the engine from the mesh's `XGfxMeshData::GetLocalBounds` plus the owning node's world translation - `GfxDisplacementDesc` carries no world or geometry fields. The CP positions in the mesh's vertex buffer are interpreted in mesh-local space; the per-tile CB's `World` matrix transforms positions (and rotates normals) to world space in the VS. CP UVs are pre-baked in D3D texture-UV space pointing into whatever sub-rect of the bound displacement map the mesh samples (meshes sharing a single displacement map carry per-mesh UV sub-rects this way). CP normals are the world-space directions along which the displacement offsets each CP; supply `(0, 0, 1, 0)` for a classic flat XY-plane heightfield.

The HS computes per-edge tessellation factors using a distance * curvature LOD scheme: the distance term is proportional to `edgeWorldLength / distToMidpoint`, and the curvature term samples a coarse mip of the displacement map for the Laplacian second derivative. The DS bilerps the patch CPs' base positions, UVs, and normals at the output vertex, samples the displacement map for a world-unit scalar, and emits `basePos + sample * baseNormal` as the displaced world position. Per-vertex normals come from the patch's tangent basis (CP0->CP1 spans U, CP0->CP3 spans V) and the displacement-map gradient - the formulation collapses to the classic Z-only "heightfield" result when all CP normals point +Z and the patch sits in the XY plane. The PS samples the material atlases and writes the standard G-buffer layout, so the deferred lighting and composition passes are unchanged.

The displaced shadow PSO shares the VS and HS bytecode (ensuring shadow tessellation matches the scene LOD to prevent Peter Panning) and pairs them with `DSDisplacedShadow`, which writes only `SV_Position` from a `HlslShadowConstants` matrix with no pixel shader.

### Light Submission

`AddLight` packs each of a world's light items into an `HlslLight` struct, with its attenuation and cutoff distance computed on the CPU. Global lights, those without a cutoff distance (ambient, directional, and area lights), pack at the front of the light table, and point and spot lights follow them; `GlobalLightCount` in the per-world constants counts the global lights. The packed lights are uploaded per world as a `StructuredBuffer<HlslLight>` (bound at root slot 2 / shader register `t8`), sized to the world's light count, so the count scales with scene complexity the same way mesh-item count does.

For a directional light item with `LightFlags::CastsShadows`, `AddLight` queues a `PendingShadowCaster` record, and `ResolveShadowCasters` then:

1. Lazily allocates the shadow atlas (one `D32_Float` texture with both `DepthStencil` and `ShaderResource` usage, 4096 px per side, divided into a fixed 2x2 grid of 2048^2 tiles - up to four shadow casters per world).
2. Picks the next free atlas tile.
3. Builds a texel-snapped, reverse-Z orthographic `world -> shadow-clip` matrix via `BuildDirectionalShadowMatrix`, fitted to the world's `ShadowBounds`. Snapping the focus point to the atlas texel grid removes shimmer when the camera moves.
4. Writes `ShadowAtlasRectUV`, `ShadowViewProj`, `ShadowFlags`, `ShadowDepthBias`, and `ShadowNormalOffsetTexels` into the light's `HlslLight` entry so the composite can sample without additional CPU plumbing.

After the geometry pass, the world inserts one `ShadowPass` task that draws each resolved light's casters into the light's atlas tile. A light's casters are the mesh items its `FirstShadowCaster` and `ShadowCasterCount` select from the world's `pShadowCasters`, whether or not they draw in the view: ordinary mesh items, skinned or not, and displaced mesh items alike. The task first clears every resolved light's tile with one rect-restricted `ClearDepthStencilView(0.0f)` (reverse-Z far plane), so a light with no casters has an empty tile, then draws the mesh casters and the displaced casters, which accumulate depth. It declares DSV-write usage on the atlas, SRV-read usage on each mesh caster's vertex streams and indices, and SRV-read usage on each displaced caster's displacement map and control-point streams. The composite task downstream declares SRV usage on the atlas, so the `DEPTH_STENCIL_WRITE -> SHADER_RESOURCE` transition is emitted automatically by the task graph.

A mesh caster draws with a depth-only PSO (`m_pMeshShadowPSO`): the geometry pass's `VSPrimary` and root signature with no pixel shader, and the mesh item's own stream, material, object-constant, and bone-palette bindings, so a skinned mesh casts from the same current pose it draws in. Its per-frame constant buffer at `b0` is a copy of the world's with `ViewProj` replaced by the light's `ShadowViewProj`, one per light. A displaced caster draws with a depth-only PSO (`m_pDisplacedShadowPSO`) that reuses the existing `VSDisplaced` + `HSDisplaced` bytecode (so shadow tessellation tracks the camera and matches receiver LOD, preventing Peter Panning) and pairs them with `DSDisplacedShadow` (writes only `SV_Position` from a `b2` `HlslShadowConstants` matrix) with no pixel shader. The mesh shadow PSO culls no faces, so a one-sided mesh, such as a cloth or a leaf, casts from either side; the displaced shadow PSO culls back faces with the geometry pass's winding. Both bake in the same conservative caster-side `DepthBias` + `SlopeScaledDepthBias`; a light item's `ShadowSlopeScaleBias` is unused, and only the receiver-side constant + normal-offset terms vary per light.

### Light Binning

The composition shader lights each pixel with the global lights and with the point and spot lights that can reach it. It finds those lights through two structures over the view, built each frame after `ResolveShadowCasters` has run: tile masks, which select lights by the pixel's place on the screen, and z-bins, which select them by its view depth. A light is a candidate for a pixel when both select it.

`BinLights` builds them. It depends on no D3D12 types: from the light table, the view and projection matrices, and the view's size, it produces the z-bins, the tile masks, and the per-world constants that describe them, and the render queue uploads its results.

**Light bounds and order.** Each point or spot light bounds its reach with a sphere centered at its position, or a spot light's apex, with its cutoff distance (`AttenuationAndRange.w`) as the radius. These are the binned lights. `BinLights` sorts them in the light table, after the global lights, by the view depth of their centers, so a light's binned index (its light-table index less `GlobalLightCount`) is its place in that order.

**Z-bins.** The view's depth, between the camera's near and far clip distances, divides into `LIGHT_ZBIN_COUNT` (4096) z-bins whose boundaries grow exponentially with depth, so a bin's thickness grows in proportion to its distance, as a tile's width in the world does. Each z-bin holds the lowest and highest binned index of the lights whose spheres reach its depths; with the lights sorted by depth, the lights between them are the bin's candidates. A z-bin that no light reaches holds a lowest index above its highest.

**Tile masks.** The view's rectangle divides into square tiles of `LIGHT_TILE_SIZE_PIXELS` (32) pixels, numbered in row order from the top left, with the right column and bottom row covering what remains. Each tile holds a mask with one bit per binned light, in `LightTileWordCount` words of 32 bits: bit `b % 32` of word `b / 32` is set when light `b`'s sphere covers part of the tile. A light covers the tiles of the screen rectangle that bounds its sphere's projection, or the whole view when its sphere reaches the camera's near plane. A sphere outside the view frustum covers no tile and reaches no z-bin.

**Cost and size.** `BinLights` touches each binned light once for the sort, then for the tiles and z-bins it covers; distant lights, small on the screen, cover few of either. The z-bins take a fixed 32 KB. The tile masks take the tile count times `LightTileWordCount` words, about 1 MB for 4,000 binned lights over 1920 x 1080 pixels. There is no cap on the number of lights a pixel considers.

**Buffers.** The z-bins upload as a `StructuredBuffer<uint2>` of (lowest, highest) binned indices at root slot 3 (`t9`), and the tile masks as a `StructuredBuffer<uint>` holding each tile's words back to back at root slot 4 (`t10`). Both upload into the upload ring, sized each frame to fit.

**Shading.** The composition shader reads the pixel's reverse-Z depth `d` from the depth buffer and takes its view depth as `ProjectionDepthBias / (d - ProjectionDepthScale)`. Reverse-Z float depth keeps this view depth's error a near-constant fraction of the depth at every distance, as the z-bins' thicknesses are. The shader takes the pixel's z-bin as `floor(log2(depth) * LightZBinScale + LightZBinBias)`, clamped to the bins. Its tile is `SV_Position` less `ViewOrigin`, divided by the tile size. It lights the pixel with the first `GlobalLightCount` lights of the light table. Then, for each of its tile's mask words that holds part of its z-bin's index range, it clears the bits outside that range and lights the pixel with each light whose bit remains set.

The per-world constants carry `GlobalLightCount`, `LightTileCountX`, `LightTileCountY`, `LightTileSizePixels`, `LightTileWordCount`, `LightZBinCount`, `ProjectionDepthScale` and `ProjectionDepthBias` (the projection's depth terms, from its `[2][2]` and `[3][2]` elements, so that `d = ProjectionDepthScale + ProjectionDepthBias / depth`), and `LightZBinScale` and `LightZBinBias` (the z-bin mapping, `LIGHT_ZBIN_COUNT / log2(far / near)` and `-log2(near)` times that scale).

### Composition

After a world's geometry and shadow passes are inserted, the render queue inserts a composition task that reads the G-buffers and the depth buffer in the shader-resource layout, so the task graph emits their transitions from render target and depth write. The composition shader owns every pixel of the view's rectangle: G-buffer pixels receive deferred lighting; pixels with no geometry (normal alpha == 0) are filled by the world's background. Its viewport is the view's rectangle, and `GBufferUVScale` in the per-world constants maps the view's texture coordinates onto the world's corner of the G-buffers.

Three of the four G-buffer targets and the depth buffer are bound as SRVs for the lighting path:

| SRV Slot | Texture |
|---|---|
| t0 | Normals |
| t1 | Diffuse color |
| t2 | Depth buffer, read as R32_Float |
| t11 | Emissive color |

The composition shader rebuilds each lit pixel's world position from its depth. It takes the pixel's view depth from its reverse-Z depth `d` as `ProjectionDepthBias / (d - ProjectionDepthScale)`, its view-space x and y from its NDC position, the view depth, and the projection's x and y terms (`ProjectionXY`), and its world position as the camera's world position plus that view-space position in the camera's basis. Built relative to the camera, the position is accurate to single precision at any distance from the world origin.

The composition shader lights each pixel with a Lambertian diffuse term and adds the pixel's emissive color, before exposure. Emissive light lights only the surface that emits it. Background pixels get no emissive color. The PBR target is written by the geometry pass and reserved for a physically-based lighting pass that incorporates roughness, metallic, and AO.

The composition task binds the composition PSO for the view's format, sets the view's target as the single render target, and draws a fullscreen triangle over the view's rectangle. The pixel shader decodes normals, loops over the global lights and the lights its tile mask and z-bin select, accumulates contributions, adds the emissive color, applies an exposure multiplier, and writes the final color.

### Background and Skybox

For pixels with no geometry, the composition shader falls back to the world's background, the `Background` of its `GfxWorldDesc`. The background's textures are held until the GPU finishes the frame. The background is described by `GfxBackgroundDesc`:

- **Solid color fallback**: when no skybox is bound, the scene fills empty pixels with `SolidColor`. This is the default for newly created scenes (opaque black).
- **Skybox cubemap**: when `pSkyboxCubemapA` is set, empty pixels are filled by sampling the cubemap in the world-space view direction, rotated by the inverse of `Orientation`. `Intensity` is a linear multiplier on the sample.
- **Cubemap crossfade**: when both `pSkyboxCubemapA` and `pSkyboxCubemapB` are set, the result is `lerp(A, B, BlendFactor)`, enabling smooth transitions between authored sky presets (day -> dusk -> night) without per-frame CPU rebaking.
- **Stars cubemap**: an optional RGBA cubemap (`pStarsCubemap`) is additively blended over the skybox, rotated independently by `StarsOrientation`. The lower hemisphere (view direction z < 0) is clipped so stars never appear below the ground. Apps drive sidereal motion by updating `StarsOrientation` each frame.
- **Procedural sun disc**: rendered as a soft-edged disc in the composite shader, driven by `SunDirection` (the same unit vector the app uses for the sun's directional light, keeping a single source of truth for the sun's position). Enabled when `SunColor.a > 0`.
- **Moon billboard**: an optional 2D texture (`pMoonTexture`) rendered as a billboard centered on `MoonDirection` within an angular disc of radius `MoonAngularRadius`. Both celestial bodies are naturally clipped below the horizon.

All background parameters are packed into `HlslPerFrameConstants` and uploaded once per world alongside the light array.

Shadow sampling lives in this same loop. The directional-light branch calls `SampleDirectionalShadow(light, P, N)` whenever `light.ShadowFlags & SHADOW_FLAG_HAS_SHADOW` is set. The helper:

1. Pushes `P` along `N` by `ShadowNormalOffsetTexels` (in shadow-atlas texels, converted to world meters via `ShadowPcfTexelStep / tileUvWidth`) - combats grazing-angle acne that pure depth bias cannot remove.
2. Projects the biased position through `light.ShadowViewProj` and remaps NDC.xy into atlas UV via `light.ShadowAtlasRectUV`.
3. Adds `ShadowDepthBias` to the projected NDC z (receiver-side bias in reverse-Z space).
4. Does a 2x2 hardware PCF lookup with a `SamplerComparisonState` (s3) configured `GREATER_EQUAL` (reverse-Z) and `D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE` so receivers outside the shadow frustum read as fully lit.

The shadow atlas itself is bound at `t7`. When a world has no shadow casters, a null SRV is bound there and every light's `ShadowFlags == 0`, so the PCF path is short-circuited.

### UI Drawing

The render queue draws UI from the draw lists a frame description's views list as content (see [CanvasUI](../../docs/CanvasUI.md#rendering)). A draw list holds its target texture, boxes and glyph runs in draw order, each with a clip rectangle and an opacity, and the texture writes that add new glyphs to its atlas pages. The render queue needs no knowledge of nodes, layout, or text.

`ValidateUIDrawList` checks the draw list's indices and texture writes, and that a draw list with primitives targets its view's target. `AddUIDrawList` records its texture writes as copy tasks on the frame graph, and copies its primitives into `m_UIDrawOps`, premultiplying each color by its alpha and its primitive's opacity. Glyphs go into `m_UIGlyphs` as `HlslGlyphInstance`s, and each glyph run's atlas page is held until the frame draws it.

`DrawUI` then writes the glyphs to the upload ring once and inserts a single `DrawUI` task that draws every primitive in order: a box with the rect PSO, from per-draw constants, and a glyph run with the text PSO, from its atlas page. The draw list is in the view's pixels: the viewport is the view's rectangle, and each primitive's clip rectangle, clamped to the view, becomes its scissor rectangle. `VSRect` passes each pixel's position in the view to `PSRect`, which measures the box's coverage from it. The copy tasks come before the `DrawUI` task in the frame graph, and the task declares each atlas page as a pixel-shader read, so the task graph places the barrier that waits for the copies and moves the page to a shader-resource layout.

### Frame Submission

`Flush` performs the following steps:

1. Waits on any pending copy-queue fence token so uploads are visible.
2. Dispatches the frame graph.
3. Signals the render fence.
4. Marks the upload ring submission boundary.
5. Resets the frame graph for the next frame.

`ExecuteFrame` calls `Flush` once its views are recorded. `Present` calls `Flush` when work was recorded since, such as texture uploads, then dispatches the present task graph to transition the back buffer to COMMON, waits on the DXGI frame latency waitable object, calls `IDXGISwapChain::Present`, and reclaims completed resources.

### Resource Reclamation

`ProcessCompletedWork` queries the render fence's completed value and forwards it to the upload ring and the device-level resource manager so they can drain their retirement queues.

## Copy Queue

`CCopyQueue` owns an independent D3D12 COPY command queue with its own fence, command allocator pool, and upload ring. Buffer and texture upload requests accumulate in pending lists until `FlushIfPending` records them all into a single command list, executes it, and signals the copy fence.

### Which Upload Ring Is Used

Two upload rings exist: one on the copy queue and one on the render queue. The routing is:

- **Mesh vertex data and texture regions** are staged through the **copy queue's** upload ring and transferred with `CopyBufferRegion` / `CopyTextureRegion` on the COPY command queue. This path is used by `CDevice12::AllocateStructuredBuffer`, `CDevice12::CreateMeshData`, and `CDevice12::UploadTextureRegion`.
- **Per-frame and per-object constant buffers** are written into the **render queue's** upload ring, which is on the UPLOAD heap and directly GPU-readable. The GPU virtual address is bound as a root CBV with no copy step.

The distinction matters because copy-queue uploads require a cross-queue fence wait before the render queue can consume them, while render-queue upload ring data is available immediately on the same queue.

### Pending Copy Operations

Two flavors of pending copy exist:

- **Buffer copies** carry source/destination resource pointers, offsets, and size.
- **Texture copies** carry a placed subresource footprint, destination subresource index, and region coordinates.

Source resources are held via `CComPtr` to keep the staging memory alive if the upload ring grows and replaces its backing resource between enqueue and flush.

### Cross-Queue Synchronization

`FlushIfPending` returns a `FenceToken`. The render queue obtains this token from `CDevice12::EnsureUploadsRetired` and issues `ID3D12CommandQueue::Wait` against the copy fence before consuming the uploaded data. No barriers are needed inside the copy command list because buffers have no layout and texture destinations must already be in COMMON.

For textures, the COMMON layout requirement is satisfied by the initial layout assigned at texture creation: default-heap textures start in COMMON and stay there until a frame uses them. `UploadTextureRegion` writes only a texture that no frame has used, and returns `InvalidArg` for one a frame has used. A write into a texture that frames use, such as a glyph atlas page, is a UI texture write, which the render queue records as a copy task in the frame's graph.

### Staging Retention

Each flush records the set of staging resources it referenced. These are released only after the copy fence reaches the signaled value, ensuring the GPU has finished reading from the upload ring's backing resource even if the ring has since grown to a new allocation.

### Shutdown

`Shutdown` drains the GPU, unregisters the timeline from the resource manager, and releases all D3D12 objects. It is called from the `CDevice12` destructor before the resource manager shuts down.

## Upload Ring

`CUploadRing` is a linear ring buffer backed by a single committed UPLOAD-heap resource that is persistently mapped for both CPU write and GPU read.

### Allocation

`AllocateFromRing` pads the write offset to the requested alignment, checks whether enough free space is available, and if not attempts to reclaim completed submissions or grow the ring. The default alignment is `D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT` (512 bytes), which satisfies both constant-buffer and texture-placement alignment requirements. The returned `HostWriteAllocation` provides the mapped CPU pointer, the GPU virtual address, and the raw `ID3D12Resource*` with offset for use as a copy source.

### Frame Markers

`MarkSubmissionEnd` records a `{fenceValue, writeOffset}` pair. `Reclaim` advances the read pointer over every marker whose fence value has completed, freeing the ring space consumed before that marker.

### Growth

When the ring cannot satisfy an allocation even after reclaiming, it grows geometrically by doubling. The old backing resource is retired into a deque and held alive until the next `MarkSubmissionEnd` tags it with a fence value and the fence completes. This ensures that outstanding GPU reads from the previous backing resource are not disrupted.

### Scope

Each upload ring is private to exactly one queue, so its fence-value markers are bare `UINT64` values on that queue's fence. This is simpler than the device-level `FenceToken` scheme, which must disambiguate across queues.

## Command Allocator Pool

`CCommandAllocatorPool` recycles D3D12 command allocators using a fence-driven multimap keyed by submitted fence value.

`SwapAllocator` returns the caller's current allocator to the pool tagged with the just-signaled fence value, then either reuses the oldest completed allocator or creates a new one. The multimap allows multiple allocators to share the same fence value.

## Swap Chain

`CSwapChain12` wraps an `IDXGISwapChain4` created with the `FLIP_DISCARD` swap effect. At construction it queries tearing support via `IDXGIFactory5::CheckFeatureSupport` and, when available, sets `DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING` for variable refresh rate displays. Each present passes `DXGI_PRESENT_ALLOW_TEARING` only while the window's client area covers its monitor (borderless fullscreen). A windowed swap chain presents without tearing, since DWM can promote it to independent flip, where a tearing present flips mid-scanout.

Frame pacing uses a DXGI frame-latency waitable object. `WaitForFrameLatency` blocks until the compositor is ready for the next present. The back buffer texture is re-associated on each present to track DXGI's buffer rotation.

The swap chain supports HDR back-buffer formats such as `R16G16B16A16_Float`.

## Materials

`CMaterial12` is a CPU-side property bag holding PBR parameters and texture bindings. It stores:

- **Base color factor** (RGBA multiplier for albedo).
- **Emissive factor** (RGB multiplier for emissive).
- **Roughness / metallic / AO factor** (packed as R/G/B).
- **Textures** by role: albedo, normal, roughness, metallic, ambient occlusion, emissive.

During mesh drawing the render queue reads these properties, builds material-flag bits, and uploads per-object constants that tell the uber-shader which texture branches to enable.

### Material-to-Mesh Association

Each group of mesh data has a default material, which `CDevice12::CreateMeshData` takes from the group's `MeshDataGroupDesc::pMaterial`. For FBX imports, `CanvasFbx` creates a material for each FBX material, calls `SetTexture` and factor setters, then gives it to the groups that use it as their default. At draw time the render queue draws each mesh item with its `GfxMeshItem::pMaterial`, which the renderer sets from the mesh instance, or with `pMeshData->GetMaterial(groupIndex)` when the item has none.

### Adding a New PBR Parameter

Adding a parameter touches several files across the CPU/GPU boundary:

1. **`HlslTypes.h`** -- add the new field to `HlslPerObjectConstants` and, if needed, a new `MATERIAL_FLAG_*` bit.
2. **`Material12.h/cpp`** -- add a getter/setter pair and backing storage for the new parameter.
3. **`CanvasGfx.h`** -- add the getter/setter to the `XGfxMaterial` interface if the parameter should be public.
4. **`RenderQueue12.cpp`** (`AddMeshDraw`) -- read the new parameter from the material, set the flag bit, and populate the constant buffer field.
5. **`PSPrimary.hlsl`** -- consume the new field or texture in the pixel shader.

If the parameter adds a new texture role, also update the `SupportedRole` enum in `Material12.h` and allocate an additional SRV slot in the descriptor table.

## Mesh Data

`CMeshData12` organizes GPU vertex buffers by material group. Each group can have:

- **Position** vertex buffer (required).
- **Normal** vertex buffer.
- **UV0** vertex buffer (optional).
- **Tangent** vertex buffer (optional).
- An **index** buffer (optional).
- A default `XGfxMaterial`.

Vertex and index data are uploaded through the copy queue's upload ring and stored as device-local buffers. The render queue binds the vertex streams as structured buffers rather than traditional input-assembled vertex buffers; the vertex shader fetches elements by `SV_VertexID`. An indexed group binds its index buffer with `IASetIndexBuffer` and draws with `DrawIndexedInstanced`, so `SV_VertexID` is the index the input assembler read and the vertex shader fetches the same way either way. A group with fewer than 65,536 vertices stores its indices as 16-bit values, which halves its index buffer; other groups store them as 32-bit values.

## Shader Pipeline

Shaders are compiled offline from HLSL source to CSO files using DXC. CMake custom commands handle compilation with Shader Model 6.0 profiles. Compiled objects are staged to the runtime directory and loaded at PSO creation time.

### Shared C++/HLSL Types

`HlslTypes.h` is included by both C++ and HLSL code. It defines the constant buffer layouts that cross the CPU/GPU boundary:

**HlslPerFrameConstants** (register b0): view-projection matrix, camera world position and basis vectors (for fullscreen view rays and world positions), the projection's depth and x / y terms (`ProjectionDepthScale`, `ProjectionDepthBias`, `ProjectionXY`, for view depths and world positions), light count and global light count, exposure multiplier, shadow atlas global parameters (`ShadowAtlasSize`, `ShadowPcfTexelStep`), light tile and z-bin parameters (see [Light Binning](#light-binning)), and scene background parameters (solid color, skybox cubemap flags and blend factor, orientation quaternion, intensity, stars parameters, procedural sun disc parameters, moon billboard parameters). The per-frame light table itself is **not** in this CB; it lives in a separate `StructuredBuffer<HlslLight>` bound at `t8` and sized to `LightCount`. The light z-bins and tile masks are two more structured buffers, at `t9` / `t10`.

**HlslPerObjectConstants** (register b1): world transform, inverse-transpose for normals, base color / emissive / roughness-metallic-AO factors, and material flag bits.

**Material flags** are per-draw bits that gate conditional branches in the uber-shader:

| Flag | Bit | Meaning |
|---|---|---|
| `MATERIAL_FLAG_HAS_UV` | 0 | UV0 stream present |
| `MATERIAL_FLAG_HAS_TANGENT` | 1 | Tangent stream present |
| `MATERIAL_FLAG_HAS_ALBEDO_TEX` | 2 | Albedo texture bound |
| `MATERIAL_FLAG_HAS_NORMAL_TEX` | 3 | Normal map bound |
| `MATERIAL_FLAG_HAS_EMISSIVE_TEX` | 4 | Emissive texture bound |
| `MATERIAL_FLAG_HAS_ROUGH_TEX` | 5 | Roughness texture bound |
| `MATERIAL_FLAG_HAS_METAL_TEX` | 6 | Metallic texture bound |
| `MATERIAL_FLAG_HAS_AO_TEX` | 7 | AO texture bound |

### Geometry Shaders

**VSPrimary** transforms vertices from structured buffers. Positions are multiplied by the world matrix and then by the view-projection matrix using the row-vector convention (`v * M`). Normals are transformed by the inverse-transpose. UV and tangent streams are conditionally fetched based on material flags.

**PSPrimary** writes to the four G-buffer targets. When a normal map is present and tangents are available, it constructs a TBN matrix and transforms the sampled normal to world space. PBR parameters are conditionally sampled and multiplied by their factors. When a flag is clear the corresponding texture sample is skipped and only the factor value is used.

### Composition Shaders

**VSFullscreen** generates a fullscreen triangle from `SV_VertexID` with no vertex buffer. Three vertices at `(0,0)`, `(2,0)`, `(0,2)` in UV space map to a triangle that covers the entire screen.

**PSComposite** reads the G-buffer textures and performs deferred lighting. It decodes normals from [0,1] back to [-1,1], loops over the global lights and the lights its tile mask and z-bin select, and accumulates contributions based on light type. Point and spot lights use attenuation and cull-distance values pre-computed on the CPU. The result is scaled by the exposure multiplier.

### Text Shaders

**VSText** expands per-glyph instance data (`HlslGlyphInstance`: position, size, atlas UVs, premultiplied color) into screen-aligned quads using `SV_VertexID`. Each glyph is 6 vertices; `vertexId / 6` selects the glyph and `vertexId % 6` selects the quad corner. **PSText** samples the SDF glyph atlas, uses a smoothstep threshold to produce anti-aliased glyph coverage, and scales the glyph's premultiplied color by it.

The SDF atlas stores distance values in R8_UNorm format where 0 means far outside the glyph, 0.5 is the edge, and 1 is far inside. The pixel shader maps this to a signed distance in [-1, +1], then computes a 1-pixel-wide anti-aliased edge using `fwidth(signedDist)` as the smoothstep range. Because `fwidth` measures the screen-space rate of change, the transition width adapts automatically to the glyph's rendered size, keeping edges sharp at any scale without manual tuning.

### Rect Shaders

**VSRect** derives a screen-aligned quad entirely from `SV_VertexID` and the box's rectangle in `HlslRectConstants`, grown by a pixel on each side. No vertex buffer is bound. **PSRect** finds the pixel's signed distance to the box's rounded outer edge and to its border's inner edge, testing each corner's curve in its own region, and anti-aliases each over one pixel. The border draws over the fill, and the primitive's opacity multiplies the finished box. Along an edge, the border takes the edge's color, and around a rounded corner it blends the two edges' colors by the pixel's angle across the corner.

## Text Rendering Pipeline

Text rendering spans CanvasText, CanvasCore, and CanvasGfx12.

**CanvasText** parses TrueType font files, rasterizes signed-distance-field glyphs via `SDFGenerator`, and manages the glyph atlas via `CGlyphCache`. The glyph cache uses `RectanglePacker` to bin-pack SDF glyphs into a texture atlas. When a text element references glyphs not yet in the atlas, they are rasterized, packed, and held as pending uploads.

**CanvasCore** lays out text elements against each UI graph's glyph cache, creates the graph's atlas page on its graphics device, and puts the pending uploads in the draw list it submits as texture writes (see [CanvasUI](../../docs/CanvasUI.md#rendering)).

**CanvasGfx12** writes the texture writes to the atlas page and draws glyph runs from it, with no knowledge of fonts or layout.

## Scene and UI Integration

CanvasCore owns the scene graph and UI graph; CanvasGfx12 consumes them during rendering.

### Scene Graph

An `XWorld` holds a scene graph, a hierarchy of world objects, each holding an array of nodes. Each node carries a local rotation (quaternion), translation, and scale. Global transforms are computed lazily with dirty-flag propagation, avoiding redundant matrix recomputation when only a few nodes change.

During `Update`, the scene graph marks dirty transforms and propagates them down the hierarchy. `XRenderer::RenderSceneGraph` then culls the scene graph to a camera's frustum and describes what it reaches as a world of the frame description: a mesh item of each material group of each mesh instance, and a light item of each enabled light.

### UI Graph

`XUIGraph` is a 2D overlay graph whose `Update` produces a draw list, which `XRenderer::RenderUIGraph` adds to a view of the frame description. CanvasCore implements the UI elements; the render queue draws the draw list's primitives in its view, blending them in premultiplied alpha over what the view drew before (see [UI Drawing](#ui-drawing)).

## Source Layout

| Path | Description |
|---|---|
| `Lib/Device12.*` | Device wrapper and factory |
| `Lib/ResourceAllocator.*` | Tiered placed/committed allocator with buddy sub-allocators |
| `Lib/ResourceManager.*` | Fence timelines, buffer pool, deferred release |
| `Lib/Buffer12.*` | Buffer resource wrapper |
| `Lib/Texture12.*` | Texture resource wrapper with layout tracking |
| `Lib/RenderQueue12.*` | Frame descriptions, deferred rendering, descriptor heaps |
| `Lib/CopyQueue.*` | Asynchronous upload pipeline |
| `Lib/UploadRing.*` | Per-queue linear ring buffer |
| `Lib/SwapChain12.*` | DXGI swap chain and frame pacing |
| `Lib/Material12.*` | PBR material property bag |
| `Lib/MeshData12.*` | Per-material-group vertex buffers |
| `Lib/CanvasGfx12.*` | GEM interface helpers and plugin glue |
| `D3D12ResourceUtils/` | Resource base classes, subresource layout tracking, the GPU task graph, and allocator recycling |
| `LightBinning/` | `BinLights`: the z-bins and tile masks of a view's point and spot lights, with no D3D12 types (see [Light Binning](#light-binning)) |

### D3D12ResourceUtils

This static library provides the base classes used throughout the backend:

- **`CResource`** -- wraps an `ID3D12Resource` COM pointer, caches its `D3D12_RESOURCE_DESC`, and computes the subresource count.
- **`CTextureResource`** -- extends `CResource` with a `SubresourceLayout` that tracks the committed barrier layout per subresource for Enhanced Barriers.
- **`SubresourceLayout`** -- the uniform/per-subresource layout tracker described in the Textures section above.
- **`CGpuTaskGraph`** (`GpuTask.*`) -- the GPU task graph and its barrier resolution, specified in [GpuTaskGraph.md](D3D12ResourceUtils/GpuTaskGraph.md). It tracks `CTextureResource` and `CResource` objects, so it builds and is tested without the rest of the backend.
- **`CCommandAllocatorPool`** (`CommandAllocatorPool.*`) -- fence-driven command allocator recycling.
- **`SetD3D12DebugName`** -- helper for tagging resources with debug names.
- Utility functions for subresource index computation and planar format detection.

## Testing

Unit tests live in `src/CanvasUnitTest` and use GoogleTest. Tests relevant to CanvasGfx12:

| Test File | Coverage |
|---|---|
| `GpuTaskGraphTest.cpp` | Compiled dependencies and barriers: stacked reads, fork and join, raster order, derived layouts, per-subresource state, fixup barriers, layout-only usages, merged and refused usages, refused tasks |
| `D3D12ResourceUtilsTest.cpp` | Subresource count computation, layout tracking, planar format handling |
| `LightBinningTest.cpp` | `BinLights`: depth order, tile and z-bin coverage, lights behind the camera, past the far clip, beside the view, or reaching the near clip, a large light just past the near clip, many lights in one tile and z-bin, partial tiles |
| `CanvasInterfacesTest.cpp` | GEM interface maps and QueryInterface behavior |

Run the tests with:

```
cd build
ctest --build-config Release --output-on-failure
```

## Debugging

### PIX and Validation Layer

On a device created with validation, CDevice12 registers a message callback with `ID3D12InfoQueue1` that routes validation-layer diagnostics through the Canvas logger. All resources are tagged with descriptive names, making them identifiable in PIX captures and validation output.

### Diagnostic Workflow

When investigating a rendering issue:

1. **Enable the D3D12 debug layer** by creating the device with `GfxValidation::DebugLayer`, or `GfxValidation::GpuBased` for shader-level checks; the samples' `--gfx-validation` option sets it. Validation messages appear in the Canvas log output.
2. **Capture a PIX frame** to inspect the command list, resource states, and descriptor contents. Named resources and task names make the capture readable.
3. **Check the returned `Gem::Result`**: a task graph refuses an invalid usage declaration by throwing, and the render queue returns `InvalidArg`.
4. **Inspect the G-buffer** in PIX by examining individual render targets after the geometry pass. Missing geometry often points to incorrect material flags or missing vertex stream declarations.
5. **Verify upload completion** by confirming that `EnsureUploadsRetired` returns a valid fence token and that the render queue waits on it before the first draw.

## Future Directions

CanvasGfx12 is under active development. The architecture is intended to support growth in areas such as:

- Compute shader passes and UAV-driven workflows.
- Cascaded shadow maps for directional lights and shadow support for point / spot lights.
- Light binning in a GPU compute pass.
- Cone-shaped bounds for spot lights in light binning, in place of the sphere of their range.
- Full PBR lighting in the composition shader (the roughness, metallic, and AO G-buffer target is already populated by the geometry pass but not yet consumed).
- Multi-threaded command recording across the task graph.
- Additional rendering techniques beyond the current deferred pipeline.
- Alternative graphics backends leveraging the same CanvasCore interfaces.
- `DATA_STATIC` bindings of sealed textures, which let the GPU preload their contents and the driver fold them into shaders. `DATA_STATIC` requires a texture's data and layout to be final on the CPU timeline, its writes and transition retired as a fence's completed value shows, before a command list records a `Set*` call that refers to it. A descriptor range's flags are fixed by its root signature, so the design chooses which draws bind through `DATA_STATIC` ranges without a root signature for each combination of sealed and unsealed textures, and without requiring sealed textures where streaming writes them.

None of these are committed plans. They represent directions the current design leaves room for.

