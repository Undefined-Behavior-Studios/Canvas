# XModel

An [asset](../../src/CanvasCore/README.md#assets) that [`XSceneGraph::EmplaceWorldObject`](XSceneGraph.md#emplaceworldobject) instantiates as a world object. A model holds tables, each indexed from 0: model nodes, listed parents first, among them its skeletons' bones and sockets, the meshes, cameras, and lights on them, animation targets, and animation clips. It also retains the device resources its meshes draw with, its mesh data, materials, and textures, which every instance shares. A model does not change once created, and any thread may call its methods.

Inherits [`XObject`](XObject.md). Created by [`XAssetLibrary::CreateModel`](XAssetLibrary.md#createmodel).

## Instances

An instance of a model is a [world object](XWorldObject.md) whose root node, node 0, is the instance root. The instance's node `i + 1` is model node `i`, with its name and local transform, under its parent's node, or under the instance root for a model node with no parent. Each mesh, camera, and light becomes an element of the same name on its model node's node, a mesh with the materials it draws its groups with, a skinned mesh with the skin of its bones' nodes, and the clips are played through the instance's [animation controller](XAnimationController.md).

## Device Resources

### GetMeshDataCount, GetMeshData, GetMaterialCount, GetMaterial, GetTextureCount, GetTexture

```cpp
uint32_t GetMeshDataCount();
XGfxMeshData *GetMeshData(uint32_t index);
uint32_t GetMaterialCount();
XGfxMaterial *GetMaterial(uint32_t index);
uint32_t GetTextureCount();
XGfxTexture *GetTexture(uint32_t index);
```

Each count returns the number of the model's mesh data, materials, or textures. Each getter returns a weak pointer to the one at `index`, or `nullptr` when `index` is out of range.

## Nodes

### GetNodeCount, GetNodeName, GetNodeParent, GetNodeTransform

```cpp
uint32_t GetNodeCount();
const char *GetNodeName(uint32_t index);
uint32_t GetNodeParent(uint32_t index);
Gem::Result GetNodeTransform(uint32_t index, Transform *pTransform);
```

`GetNodeCount` returns the number of model nodes. `GetNodeName` returns the name of the model node at `index`, or `nullptr` when `index` is out of range. `GetNodeParent` returns the index of its parent node, or `InvalidIndex` when it has none or `index` is out of range. `GetNodeTransform` writes its local transform to `*pTransform`, which for a bone is its rest transform, so a game returns an instance's bones to rest by setting their nodes' transforms from it.

| Result       | When                                                  |
|--------------|-------------------------------------------------------|
| `BadPointer` | `GetNodeTransform`: `pTransform` is `nullptr`         |
| `InvalidArg` | `GetNodeTransform`: `index` is out of range           |

## Cameras

### GetCameraCount

```cpp
uint32_t GetCameraCount();
```

Returns the number of the model's cameras. Each instance has a camera of the same name on its node for the camera's model node, which [`XWorldObject::FindNode`](XWorldObject.md#findnode) finds by the node's name, and which [`XWorldObject::GetElement`](XWorldObject.md#getelementcount-getelement) lists. Which camera renders the world is the app's choice, through [`XRenderer::RenderSceneGraph`](XRenderer.md#renderscenegraph).

## Animation

### GetAnimationClipCount, GetAnimationClipName

```cpp
uint32_t GetAnimationClipCount();
const char *GetAnimationClipName(uint32_t index);
```

`GetAnimationClipCount` returns the number of the model's animation clips. `GetAnimationClipName` returns the name of the clip at `index`, or `nullptr` when `index` is out of range.

## Bounds

### GetBounds

```cpp
Math::AABB GetBounds();
```

Returns the axis-aligned bounding box of the model's meshes at rest, relative to the instance root. A skinned mesh is bounded in the rest pose of its bones.
