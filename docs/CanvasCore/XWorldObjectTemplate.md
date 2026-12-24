# XWorldObjectTemplate

An [asset](../../src/CanvasCore/README.md#assets) that [`XSceneGraph::EmplaceWorldObject`](XSceneGraph.md#emplaceworldobject) instantiates as a world object. A template holds tables, each indexed from 0: template nodes, listed parents first, among them its sockets, and the meshes, cameras, and lights on them, skeletons, animation targets, and animation clips. It also retains the device resources its meshes draw with, its mesh data, materials, and textures, which every instance shares. A template does not change once created, and any thread may call its methods.

Inherits [`XObject`](XObject.md). Created by [`XAssetLibrary::CreateWorldObjectTemplate`](XAssetLibrary.md#createworldobjecttemplate).

## Instances

An instance of a template is a [world object](XWorldObject.md) whose root node, node 0, is the instance root. The instance's node `i + 1` is template node `i`, with its name and local transform, under its parent's node, or under the instance root for a template node with no parent. Each mesh, camera, and light becomes an element of the same name on its template node's scene node, each skeleton a skeleton instance, and the clips are played through the instance's [animation controller](XAnimationController.md).

## Device Resources

### GetMeshDataCount, GetMeshData, GetMaterialCount, GetMaterial, GetTextureCount, GetTexture

```cpp
uint32_t GetMeshDataCount();
XGfxMeshData *GetMeshData(uint32_t index);
uint32_t GetMaterialCount();
XGfxMaterial *GetMaterial(uint32_t index);
uint32_t GetTextureCount();
XGfxSurface *GetTexture(uint32_t index);
```

Each count returns the number of the template's mesh data, materials, or textures. Each getter returns a weak pointer to the one at `index`, or `nullptr` when `index` is out of range.

## Nodes

### GetNodeCount, GetNodeName, GetNodeParent, GetNodeTransform

```cpp
uint32_t GetNodeCount();
const char *GetNodeName(uint32_t index);
uint32_t GetNodeParent(uint32_t index);
Gem::Result GetNodeTransform(uint32_t index, Transform *pTransform);
```

`GetNodeCount` returns the number of template nodes. `GetNodeName` returns the name of the template node at `index`, or `nullptr` when `index` is out of range. `GetNodeParent` returns the index of its parent node, or `InvalidIndex` when it has none, as for a socket on a skeleton in the space of the instance root, or when `index` is out of range. `GetNodeTransform` writes its local transform to `*pTransform`, which for a socket is its transform at its bone's rest pose.

| Result       | When                                                  |
|--------------|-------------------------------------------------------|
| `BadPointer` | `GetNodeTransform`: `pTransform` is `nullptr`         |
| `InvalidArg` | `GetNodeTransform`: `index` is out of range           |

## Cameras

### GetCameraCount

```cpp
uint32_t GetCameraCount();
```

Returns the number of the template's cameras. Each instance has a camera of the same name on its node for the camera's template node, which [`XWorldObject::FindNode`](XWorldObject.md#findnode) finds by the node's name, and which [`XWorldObject::GetElement`](XWorldObject.md#getelementcount-getelement) lists. Which camera renders the world is the app's choice, through [`XRenderer::RenderSceneGraph`](XRenderer.md#renderscenegraph).

## Skeletons and Animation

### GetSkeletonCount

```cpp
uint32_t GetSkeletonCount();
```

Returns the number of the template's skeletons. Each instance has one skeleton instance per skeleton.

### GetAnimationClipCount, GetAnimationClipName

```cpp
uint32_t GetAnimationClipCount();
const char *GetAnimationClipName(uint32_t index);
```

`GetAnimationClipCount` returns the number of the template's animation clips. `GetAnimationClipName` returns the name of the clip at `index`, or `nullptr` when `index` is out of range.

## Bounds

### GetBounds

```cpp
Math::AABB GetBounds();
```

Returns the axis-aligned bounding box of the template's meshes at rest, relative to the instance root. A skinned mesh is bounded in the rest pose of its skeleton.
