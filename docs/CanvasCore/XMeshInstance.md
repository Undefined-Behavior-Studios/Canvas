# XMeshInstance

A mesh placed in a world: a [scene element](XSceneElement.md) that draws mesh data at its node. Mesh data, an `XGfxMeshData` the graphics device creates, holds the geometry and materials, and many mesh instances may draw the same mesh data. A skinned mesh instance also has a **skin binding**, which deforms its geometry with the bones of a [skeleton instance](XSkeletonInstance.md).

Inherits [`XSceneElement`](XSceneElement.md). Made on a node by [`XWorldObject::EmplaceMeshInstance`](XWorldObject.md#emplacecamera-emplacelight-emplacemeshinstance), and by instantiating a [world object template](XWorldObjectTemplate.md) that has meshes, which gives each skinned mesh its skin binding.

## Mesh Data

### GetMeshData, SetMeshData

```cpp
XGfxMeshData *GetMeshData();
void SetMeshData(XGfxMeshData *pMesh);
```

`GetMeshData` returns a weak pointer to the mesh data the instance draws, or `nullptr` when it has none. `SetMeshData` makes the instance draw `pMesh`, and holds it, or draw nothing when `pMesh` is `nullptr`. The instance's [local bounds](XSceneElement.md#getlocalbounds) are the mesh data's bounds, or empty when it has none.

## Skin Binding

```cpp
struct SkinBindingDesc
{
    XSkeletonInstance*              pSkeleton            = nullptr;
    uint32_t                        BoneCount            = 0;
    const uint32_t*                 pSkeletonBoneIndices = nullptr;
    const Math::FloatMatrix4x4*     pInvBindPoses        = nullptr;
};
```

The mesh data's bone-index vertex stream refers to the **skin bones**, numbered from 0 in the skin binding's own order. Skin bone `i` is bone `pSkeletonBoneIndices[i]` of `pSkeleton`, and `pInvBindPoses[i]` maps the mesh's geometry space to that bone's space in the pose the mesh was bound in. Each array has `BoneCount` entries.

### SetSkinBinding

```cpp
Gem::Result SetSkinBinding(const SkinBindingDesc *pDesc);
```

Gives the instance the skin binding `*pDesc`, copying its arrays, and holds `pDesc->pSkeleton`. When `pDesc` is `nullptr` or `pDesc->BoneCount` is 0, clears the skin binding instead, and the mesh draws undeformed. A failed call leaves the skin binding unchanged.

| Result        | When                                                                                          |
|---------------|-----------------------------------------------------------------------------------------------|
| `BadPointer`  | `BoneCount` is not 0 and `pSkeleton`, `pSkeletonBoneIndices`, or `pInvBindPoses` is `nullptr` |
| `OutOfRange`  | An entry of `pSkeletonBoneIndices` is not less than the skeleton's bone count                 |
| `OutOfMemory` | The arrays cannot be copied                                                                   |

### GetSkinBoneCount, GetSkinSkeleton, GetSkinSkeletonBoneIndex, GetSkinInvBindPose

```cpp
uint32_t GetSkinBoneCount() const;
XSkeletonInstance *GetSkinSkeleton() const;
uint32_t GetSkinSkeletonBoneIndex(uint32_t index) const;
const Math::FloatMatrix4x4 *GetSkinInvBindPose(uint32_t index) const;
```

`GetSkinBoneCount` returns the number of skin bones, 0 when the instance has no skin binding. `GetSkinSkeleton` returns a weak pointer to the skeleton instance, or `nullptr`. `GetSkinSkeletonBoneIndex` returns the skeleton bone of skin bone `index`, or `InvalidIndex` when `index` is out of range. `GetSkinInvBindPose` returns a pointer to the inverse bind pose of skin bone `index`, valid until the skin binding changes, or `nullptr` when `index` is out of range.

### ComputeSkinMatrices

```cpp
Gem::Result ComputeSkinMatrices(Math::FloatMatrix4x4 *pMatrices, uint32_t count);
```

Writes the skin palette to `pMatrices`: for each skin bone, the matrix that maps the mesh's geometry space to world space in the skeleton's current pose. It is the skin bone's inverse bind pose, times its bone's [bone matrix](XSkeletonInstance.md#getbonematrix), times the global matrix of the skeleton instance's node, or the identity when the skeleton instance is on no node.

| Result       | When                                                   |
|--------------|--------------------------------------------------------|
| `InvalidArg` | `count` is not `GetSkinBoneCount()`                    |
| `BadPointer` | `count` is not 0 and `pMatrices` is `nullptr`          |
