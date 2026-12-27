# XMeshInstance

A mesh placed in a world: a [scene element](XSceneElement.md) that holds the mesh data the renderer draws at its node. Mesh data, an `XGfxMeshData` the graphics device creates, holds the geometry and materials, and many mesh instances may draw the same mesh data. A skinned mesh instance also has a **skin**, which deforms its geometry with its bones: [nodes](XWorldObject.md#nodes) of its own world object.

Inherits [`XSceneElement`](XSceneElement.md). Made on a node by [`XWorldObject::EmplaceMeshInstance`](XWorldObject.md#emplacecamera-emplacelight-emplacemeshinstance), and by instantiating a [world object template](XWorldObjectTemplate.md) that has meshes, which gives each skinned mesh its skin.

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
    uint32_t                        BoneCount     = 0;
    const uint32_t*                 pBoneNodes    = nullptr;
    const Math::FloatMatrix4x4*     pInvBindPoses = nullptr;
};
```

The mesh data's bone-index vertex stream refers to the **skin bones**, numbered from 0 in the skin's own order. Skin bone `i` has node `pBoneNodes[i]` of the instance's world object, and `pInvBindPoses[i]` maps the mesh's geometry space to that node's space in the pose the mesh was bound in. Each array has `BoneCount` entries. A skin reads only its own world object's nodes, so the meshes of one character, such as its body and a cape, share the character's bones.

### SetSkinBinding

```cpp
Gem::Result SetSkinBinding(const SkinBindingDesc *pDesc);
```

Gives the instance the skin `*pDesc`, copying its arrays. When `pDesc` is `nullptr` or `pDesc->BoneCount` is 0, clears the skin instead, and the mesh draws undeformed. A failed call leaves the skin unchanged.

| Result        | When                                                                                   |
|---------------|----------------------------------------------------------------------------------------|
| `BadPointer`  | `BoneCount` is not 0 and `pBoneNodes` or `pInvBindPoses` is `nullptr`                  |
| `OutOfRange`  | An entry of `pBoneNodes` is not a node of the instance's world object                  |
| `OutOfMemory` | The arrays cannot be copied                                                            |

### GetSkinBoneCount, GetSkinBoneNode, GetSkinInvBindPose

```cpp
uint32_t GetSkinBoneCount() const;
uint32_t GetSkinBoneNode(uint32_t index) const;
const Math::FloatMatrix4x4 *GetSkinInvBindPose(uint32_t index) const;
```

`GetSkinBoneCount` returns the number of skin bones, 0 when the instance has no skin. `GetSkinBoneNode` returns the node of skin bone `index`, or `InvalidIndex` when `index` is out of range. `GetSkinInvBindPose` returns a pointer to the inverse bind pose of skin bone `index`, valid until the skin changes, or `nullptr` when `index` is out of range.

### ComputeSkinMatrices

```cpp
Gem::Result ComputeSkinMatrices(Math::FloatMatrix4x4 *pMatrices, uint32_t count);
```

Writes the skin palette to `pMatrices`: for each skin bone, the matrix that maps the mesh's geometry space to world space in the bones' current pose. It is the skin bone's inverse bind pose times its node's [global matrix](XWorldObject.md#getnodetransform-setnodetransform-getnodeglobalmatrix) (row vectors), or the inverse bind pose alone when the instance is on no node.

| Result       | When                                                   |
|--------------|--------------------------------------------------------|
| `InvalidArg` | `count` is not `GetSkinBoneCount()`                    |
| `BadPointer` | `count` is not 0 and `pMatrices` is `nullptr`          |
