# Canvas

A personal sandbox for exploring the layered design of a real-time 3D graphics engine, from high-level API surfaces down to GPU resource management.

## Overview

Canvas is an experimental engine built to study how the different layers of a modern rendering stack fit together:

- **API design**: how should scene graphs, materials, and rendering queues be expressed so that application code stays clean while the backend has room to optimise?
- **Resource lifecycle**: how do pooled buffers, placed allocations, upload rings, and multi-timeline fences cooperate to keep the GPU fed without leaking or stalling?
- **GPU work scheduling**: how can a task-graph automatically derive barriers and synchronisation from declared resource usage?
- **Rendering techniques**: deferred shading with a G-buffer, PBR materials, SDF text, and UI composition.

Canvas is *not* a production engine. It is a learning vehicle whose value lies in the patterns explored, not in feature completeness.

## Architecture

| Layer                    | Description                                                                                                                                  |
|--------------------------|----------------------------------------------------------------------------------------------------------------------------------------------|
| **Applications**         | CanvasModelViewer, CanvasTerrainViewer, CanvasConsole                                                                                        |
| **CanvasCore**           | Scene graph, Cameras, Lights, Mesh instances, UI graph, Font / text layout, Math library                                                     |
| **Graphics Backend**     | Plugin, loaded at runtime. GPU task graph, Resource manager, Render queue, Copy queue, Upload ring, Deferred renderer                        |
| **Supporting Libraries** | CanvasText, CanvasFbx, RectanglePacker                                                                                                       |

### CanvasCore

A shared library that defines every public Canvas interface and implements API-agnostic logic. CanvasCore has **no dependency on any graphics API**; all GPU-facing work is delegated to a backend loaded as a plugin at runtime.

Key concepts:

| Concept                             | Description                                                                                                                                                        |
|-------------------------------------|--------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| **XEngine**                         | Root object.  Makes game sessions, holds the asset library, and creates fonts.                                                                                     |
| **XWorld / XWorldObject**           | A world, its scene graph, and the world objects in it.  Each world object holds its nodes' local rotation (quaternion), translation, and scale in arrays, parents first, and composes their global matrices in one pass. |
| **XWorldObject**                    | The identity and state of something in a world, such as a camera, light or mesh instance.  It holds a hierarchy of nodes, rooted at node 0, and the scene elements on them.     |
| **XCamera**                         | Perspective camera (vertical FOV, near/far clip, exposure compensation), drawn with its view's aspect ratio.  Sits on a node of a world object, which places it.                                  |
| **XLight**                          | Point, directional, spot, ambient, and area light types with attenuation and spot-angle parameters.                                                                |
| **XMeshInstance**                   | Mesh data, and an optional skin, on a node of a world object, which the renderer draws.                                                                            |
| **XUIGraph / XUINode**              | 2-D UI overlay graph with position inheritance.  Each node draws a box: a background, a border per edge, and rounded corners, anti-aliased.                        |
| **XUITextElement**                  | Text (SDF-rendered) on a UI node.  Made by `XUINode::EmplaceUITextElement`.                                                                                        |
| **XFont**                           | TrueType font resource providing metric access (ascender, descender, units-per-em).                                                                                |

All interfaces use the **GEM** object model, a lightweight COM-style system with reference counting, `QueryInterface`, and 64-bit interface IDs. This gives Canvas a stable ABI boundary between core and backend without pulling in COM infrastructure.

### CanvasGfx12 graphics backend

The only backend that currently exists. It is loaded as a DLL plugin with `LoadPluginLibrary`, passed to `CreateEngine`, and exposes `XGfxDevice`, from which all GPU objects are created. Notable subsystems:

| Subsystem             | Purpose                                                                                                                                                 |
|-----------------------|---------------------------------------------------------------------------------------------------------------------------------------------------------|
| **GPU Task Graph**    | DAG-based automatic barrier management using Enhanced Barriers.  Tasks declare resource usage; the graph resolves transitions.                          |
| **Resource Manager**  | Placed allocations, power-of-2 bucketed buffer pool, and multi-timeline deferred release (fence tokens across render/copy queues).                      |
| **Render Queue**      | Orchestrates frame rendering: G-buffer geometry pass, deferred lighting, UI overlay, and presentation.                                                  |
| **Copy Queue**        | Asynchronous upload pipeline for mesh vertex data and textures.  Cross-queue fence synchronisation makes uploads visible before the next render submit. |
| **Upload Ring**       | Per-queue linear ring buffer on the upload heap for per-frame constant and staging data.                                                                |
| **Deferred Renderer** | 5-render-target G-buffer with an uber-shader, PBR material binding, and a fullscreen composition pass.                                                  |

### CanvasMath

A header-only math library (`CanvasMath.hpp`) providing templated vectors, matrices, and quaternions. Key types include `FloatVector2`, `FloatVector3`, `FloatVector4`, `FloatMatrix4x4`, and `FloatQuaternion`. Utility functions cover dot/cross products, matrix multiplication, quaternion-to-matrix conversion, perspective projection, and basis construction (`ComposePointToBasisVectors`).

### Supporting Libraries

| Library             | Description                                                                                                                      |
|---------------------|----------------------------------------------------------------------------------------------------------------------------------|
| **CanvasText**      | TrueType font parsing and signed-distance-field (SDF) glyph rasterisation.                                                       |
| **CanvasFbx**       | FBX scene import (meshes, node hierarchies, materials, UVs, tangents) via the [ufbx](https://github.com/bqqbarbhg/ufbx) library. |
| **RectanglePacker** | Bin-packing algorithm used for texture atlas layout.                                                                             |
| **CanvasPkg**       | The `.cpkg` package file format, with its reader and writer.                                                                     |
| **CanvasProject**   | Project manifests: the packages used together, their package names, and their worlds.                                           |

### Applications

| Application              | Description                                                                                                                                                   |
|--------------------------|---------------------------------------------------------------------------------------------------------------------------------------------------------------|
| **CanvasModelViewer**    | Windowed viewer application.  Loads FBX models, renders with PBR deferred shading, SDF text HUD, and FPS-style camera controls.                               |
| **CanvasTerrainViewer**  | Windowed terrain viewer.  Loads a heightfield bitmap, renders GPU-tessellated displaced terrain with a 5-minute day/night cycle, skybox, and FPS-style camera. |
| **CanvasConsole**        | Lightweight console harness for API smoke-testing without a window.                                                                                           |
| **cpkg**                 | Command-line tool that builds package sources and projects into `.cpkg` files, and edits and inspects them. Partly implemented: `build`, `dump`, `validate`.  |

## Getting Started

The snippet below shows the minimal sequence to bootstrap a Canvas scene with a camera and a mesh. Error handling is abbreviated for clarity; production code should check every `Gem::Result`.

```cpp
#include "CanvasCore.h"
#include "CanvasGfx.h"

// 1. Load a graphics backend plugin
Gem::TGemPtr<Canvas::XPlugin> pPlugin;
Canvas::LoadPluginLibrary("CanvasGfx12.dll", &pPlugin);
Gem::TGemPtr<Canvas::XGfxBackend> pBackend;
pPlugin->QueryInterface(&pBackend);

// 2. Create the engine, with its graphics device, debug layer on, and its renderer
Canvas::EngineDesc engineDesc;
engineDesc.pLogger = pLogger;
engineDesc.pGraphicsBackend = pBackend;
engineDesc.GraphicsValidation = Canvas::GfxValidation::DebugLayer;
Gem::TGemPtr<Canvas::XEngine> pEngine;
Canvas::CreateEngine(engineDesc, &pEngine);
Canvas::XGfxDevice *pDevice = pEngine->GetGfxDevice();
Canvas::XRenderer *pRenderer = pEngine->GetRenderer();

// 3. Emplace a game session
Gem::TGemPtr<Canvas::XGameSession> pSession;
pEngine->EmplaceGameSession("MyGame", &pSession);

// 4. Create a swap chain

Canvas::NativeWindow window{};
window.Kind = Canvas::NativeWindowKind::Win32;
window.Win32.hWnd = hWnd;

Gem::TGemPtr<Canvas::XGfxSwapChain> pSwapChain;
pDevice->CreateSwapChain(
    window, true, &pSwapChain,
    Canvas::GfxFormat::R16G16B16A16_Float, 4);

// 5. Build a scene graph
Gem::TGemPtr<Canvas::XWorld> pWorld;
pSession->EmplaceWorld("MyWorld", &pWorld);
pSession->ActivateWorld(pWorld);

// 6. Add a camera
Canvas::CameraDesc cameraDesc;
cameraDesc.FovAngle = static_cast<float>(Canvas::Math::Pi / 4);
cameraDesc.NearClip = 0.1f;
cameraDesc.FarClip  = 1000.f;

// Every node belongs to a world object; this one's root node, node 0, holds the camera
Gem::TGemPtr<Canvas::XWorldObject> pViewer;
pWorld->GetSceneGraph()->EmplaceWorldObject(nullptr, "Viewer", &pViewer);
Canvas::Transform viewerTransform;
viewerTransform.Translation = {0.f, -5.f, 2.f, 1.f};
pViewer->SetNodeTransform(0, viewerTransform);
Gem::TGemPtr<Canvas::XCamera> pCamera;
pViewer->EmplaceCamera(cameraDesc, 0, "MainCamera", &pCamera);

// 7. Add a mesh
Gem::TGemPtr<Canvas::XGfxMeshData> pMeshData;
pDevice->CreateMeshData(vertexCount, positions, normals, &pMeshData, "Cube");

Gem::TGemPtr<Canvas::XWorldObject> pCube;
pWorld->GetSceneGraph()->EmplaceWorldObject(nullptr, "Cube", &pCube);
pCube->EmplaceMeshInstance(pMeshData, 0, "CubeInstance", nullptr);

// 8. Render loop: one view of the whole back buffer, seen by the camera
Gem::TGemPtr<Canvas::XGfxTexture> pBackBuffer;
pSwapChain->GetBackBuffer(&pBackBuffer);
while (running)
{
    pEngine->Update(deltaTime);
    pRenderer->BeginFrame();
    pRenderer->BeginView({ pBackBuffer, {} });
    pRenderer->RenderSceneGraph(pCamera);
    pRenderer->EndView();
    pRenderer->EndFrame();
    pRenderer->Present(pSwapChain);
}
```

## Engine Spec

The engine's design is specified in [CanvasCore](src/CanvasCore/README.md): the GEM interface model, the plugin architecture, the thread rules, worlds and world objects, and the game runtime, which runs a game session's worlds. Content is stored in [CanvasPkg](src/CanvasPkg/README.md) packages, grouped into [projects](src/CanvasProject/README.md), and built by [`cpkg`](src/cpkg/README.md).

## Conventions

### Matrix and Quaternion Conventions

Matrices use row vectors: a vector transforms as `v' = v * M`.

Quaternions are Hamilton quaternions: a unit quaternion `q` rotates a vector as `q * v * q⁻¹`.

### Coordinate System and Local Basis

Canvas uses a right-handed, Z-up world coordinate system. Each object's local basis is stored in the rows of a 4x4 affine matrix:

| Row | Basis vector | Description                                                             |
|-----|--------------|-------------------------------------------------------------------------|
| 0   | Forward      | Primary facing direction of the object.                                 |
| 1   | Side (left)  | Perpendicular to forward, pointing left.                                |
| 2   | Up           | Perpendicular to forward and side, aligned with world Z when unrotated. |
| 3   | Translation  | World-space position of the object.                                     |

The helper `ComposePointToBasisVectors(worldUp, forward, side, up)` derives an orthonormal side and up pair from a forward direction and a reference up vector. Camera, light, and mesh transforms all follow this layout.

### Text Encoding

Canvas strings are UTF-8 under any process code page:

1. Canvas APIs take and return text, including names and file paths, as UTF-8 `char` strings.
2. Canvas libraries call the operating system with explicit conversions: on Windows they convert with `CP_UTF8` and call the `-W` function. They call no `-A` function and convert nothing with `CP_ACP`.
3. Canvas libraries build a `std::filesystem::path` from a `std::u8string`, never from a `char` string.

Canvas source files are UTF-8, and the build compiles them with `/utf-8` so narrow string literals are UTF-8 too.

The Canvas executables also link the `CanvasUtf8Manifest` CMake target, which merges `src/Common/Utf8.manifest` into their manifests so they run with the UTF-8 active code page (Windows 10 version 1903 or later). Windows then reads `char` strings that third-party code passes it as UTF-8. Canvas libraries work under any code page, so an application that uses them chooses its own.

## Dependencies

Canvas pulls in the following libraries as Git submodules or via CMake `FetchContent`:

### Submodules (`deps/`)

| Submodule                                                              | Description                                                |
| ---------------------------------------------------------------------- | ---------------------------------------------------------- |
| [GEM](https://github.com/Undefined-Behavior-Studios/GEM)               | COM-like interface and smart-pointer framework.            |
| [QLog](https://github.com/Undefined-Behavior-Studios/QLog)             | Lightweight structured logging.                            |
| [Casement](https://github.com/Undefined-Behavior-Studios/Casement)     | Cross-platform windows, keyboard and mouse input.          |
| [InCommand](https://github.com/Undefined-Behavior-Studios/InCommand)   | Command-line argument parsing.                             |
| [WIL](https://github.com/microsoft/wil)                                | Windows Implementation Libraries (error handling helpers). |
| [Allocators](https://github.com/Undefined-Behavior-Studios/Allocators) | Header-only allocators (buddy sub-allocator, etc.).        |
| [ufbx](https://github.com/ufbx/ufbx)                                   | Single-file FBX parser.                                    |
| [FbxAssets](https://github.com/Undefined-Behavior-Studios/FbxAssets)   | Sample FBX models for testing.                             |

### Fetched at Configure Time

| Dependency | Description |
|------------|-------------|
| GoogleTest | Unit-test framework. |
| Open-source fonts | Inter and JetBrains Mono, bundled for SDF text rendering. |

## Building

### Current Platform Support

Canvas currently builds and runs on **Windows** with MSVC. The architecture is intended to be cross-platform: CanvasCore and CanvasMath have no platform-specific dependencies, but only the Windows toolchain is tested today. Contributions toward Linux / macOS support are welcome.

### Prerequisites

- Visual Studio 2022 (or the MSVC Build Tools) with the C++ workload
- CMake 3.24 or later
- Windows SDK (10.0.19041.0 or later recommended)

### Configure and Build

```bash
# Clone with submodules
git clone --recursive https://github.com/Undefined-Behavior-Studios/Canvas.git
cd Canvas

# Configure (Visual Studio generator)
cmake -S . -B build

# Build
cmake --build build --config Release

# Install (optional, copies binaries + assets to install/)
cmake --install build --config Release
```

The runtime staging system copies all binaries, shaders, fonts, and SDK DLLs into a single shared directory under `build/` so that executables can find their dependencies without a full install.

## Unit Tests

The `CanvasUnitTest` target uses GoogleTest and covers:

- **CanvasMathTest**: vector, matrix, and quaternion operations
- **CanvasInterfacesTest**: GEM interface map and QueryInterface behaviour
- **CanvasTextTest**: font loading and text layout
- **D3D12ResourceUtilsTest**: graphics-layer resource helpers
- **GpuTaskGraphTest**: barrier resolution and task-graph correctness
- **BVHTest**: world BVH build, refit, and frustum/sphere/cone/AABB query equivalence vs. brute force
- **LightBVHTest**: per-light influence culling, tracked/untracked classification, and refit as lights move or change
- **WorldBVHTest**: world BVH refit as nodes move and mesh bounds change
- **SceneChangeTrackerTest**: reporting of moved nodes, element changes, and scene graph structure changes

Tests are discovered automatically via `gtest_discover_tests`, so each `TEST(...)` case shows up as an individual CTest entry:

```bash
cd build
ctest --build-config Release --output-on-failure
```

To run a single test or filter by name, invoke the executable directly (it lives under the shared runtime directory, e.g. `build/runtime/Release/CanvasUnitTest.exe`) and use the standard GoogleTest flags, for example `--gtest_filter=BVHTest.*` or `--gtest_list_tests`.

The tests check the JSON files they write, such as package sources and project manifests, against the Canvas JSON schemas, using [jsonschema-cli](https://github.com/Stranger6667/jsonschema). On Windows, configure downloads a pinned release into `build/tools/` and checks its SHA-256 hash. To use another copy, set `CANVAS_JSONSCHEMA_CLI` to its path, for example `cmake -S . -B build -DCANVAS_JSONSCHEMA_CLI=C:/Tools/jsonschema-cli.exe`. On other hosts, configure looks for `jsonschema-cli` on `PATH`. When none is available, the tests skip their schema checks and print a note.

## Repository Structure

| Path                     | Description                                                    |
|--------------------------|----------------------------------------------------------------|
| `CMakeLists.txt`         | Root build file                                                |
| `cmake/`                 | CMake modules (WindowsConfig, RuntimeStaging, font/ufbx fetch) |
| `deps/`                  | Git submodules (GEM, QLog, Casement, InCommand, WIL, ...)       |
| `docs/`                  | API reference                                                  |
| `scripts/`               | Utility scripts                                                |
| `src/Inc/`               | Public headers (CanvasCore.h, CanvasGfx.h, CanvasMath.hpp)     |
| `src/CanvasCore/`        | Engine spec and core library implementation                    |
| `src/CanvasGfx12/`       | Graphics backend                                               |
| `src/CanvasText/`        | Font and SDF glyph generation                                  |
| `src/CanvasFbx/`         | FBX import                                                     |
| `src/CanvasPkg/`         | Package file format spec                                       |
| `src/CanvasProject/`     | Project manifest spec, schema, and library                     |
| `src/cpkg/`              | Package build tool and spec; package source spec and schema    |
| `src/RectanglePacker/`   | Rectangle bin-packing                                          |
| `src/HLSL/`              | Shader source and compiled header output                       |
| `src/Common/`            | Shared utilities                                               |
| `src/CanvasModelViewer/`     | Windowed viewer application                                |
| `src/CanvasTerrainViewer/`   | Heightfield terrain viewer application                     |
| `src/CanvasConsole/`         | Console test harness                                       |
| `src/CanvasUnitTest/`    | GoogleTest unit tests                                          |

## License

This project is licensed under the [MIT License](LICENSE).
