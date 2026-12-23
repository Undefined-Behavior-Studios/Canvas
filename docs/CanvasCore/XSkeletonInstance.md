# XSkeletonInstance

The pose of one skeleton in one instance of a [world object template](XWorldObjectTemplate.md). A skeleton instance is a [scene element](XSceneElement.md) on the node whose space the skeleton is in, and its bones are not scene nodes. Each bone has a local transform relative to its parent bone, or, for a root bone, to the node: the position and rotation of its **joint**, the point it pivots about, and its scale. A skinned [mesh instance](XMeshInstance.md) deforms with the bones, and the bones' names and parents are shared by every instance of the template.

Inherits [`XSceneElement`](XSceneElement.md). Created by [`XSceneGraph::EmplaceWorldObject`](XSceneGraph.md#emplaceworldobject), one for each skeleton of the template it instantiates, on the scene node of the skeleton's template node, or on the instance root. The skeleton instance takes the skeleton's name, and retains the template.

## Bones

Bones are indexed from 0, parents first: a bone's parent has a lower index.

### GetBoneCount, GetBoneName, GetBoneParent, FindBone

```cpp
uint32_t GetBoneCount() const;
const char *GetBoneName(uint32_t index) const;
uint32_t GetBoneParent(uint32_t index) const;
uint32_t FindBone(const char *name) const;
```

`GetBoneCount` returns the number of bones. `GetBoneName` returns the name of the bone at `index`, or `nullptr` when `index` is out of range. `GetBoneParent` returns the index of its parent, or `InvalidIndex` for a root bone or an `index` out of range. `FindBone` returns the index of the first bone named `name`, compared exactly, or `InvalidIndex` when there is none or `name` is `nullptr`.

## Pose

### GetBoneLocalTransform, SetBoneLocalTransform

```cpp
Gem::Result GetBoneLocalTransform(uint32_t index, Transform *pTransform) const;
Gem::Result SetBoneLocalTransform(uint32_t index, const Transform *pTransform);
```

Get and set the local transform of the bone at `index`. A skeleton instance starts in the skeleton's rest pose. The [animation controller](XAnimationController.md) of the instance sets the transforms its bone tracks drive.

| Result       | When                          |
|--------------|-------------------------------|
| `BadPointer` | `pTransform` is `nullptr`     |
| `InvalidArg` | `index` is out of range       |

### ResetToRestPose

```cpp
void ResetToRestPose();
```

Sets every bone's local transform to its rest transform.

### GetBoneMatrix

```cpp
Math::FloatMatrix4x4 GetBoneMatrix(uint32_t index);
```

Returns the matrix of the bone at `index` in skeleton space, relative to the skeleton instance's node: the bone's local matrix times its parent's bone matrix, or its local matrix for a root bone. A bone's world matrix is its bone matrix times the node's global matrix. Returns the identity when `index` is out of range.

## Sockets

A **socket** is a scene node of the instance that follows a bone: a child of the skeleton instance's node, with a transform relative to the bone, which its [template node](XAssetLibrary.md#nodes) gives it. Content placed under a socket follows the bone. A socket follows its bone while it is a child of the skeleton instance's node; a socket moved elsewhere keeps its last transform.

A socket's local transform is the bone's composed transform times the socket's transform relative to the bone. The translation is exact. The rotation and the scale compose the bone's and its ancestors' rotations and scales separately, as [`XSceneNode::GetGlobalRotation`](XSceneNode.md#getglobalrotation) does, and match the bone matrix when every ancestor's scale is uniform.

## Update

[`XWorld::Update`](XWorld.md#update) calls [`XSceneElement::Update`](XSceneElement.md#update) on the skeleton instance after the instance's animation controller, which recomputes the bone matrices and the sockets' transforms when the pose has changed. `GetBoneMatrix` recomputes the bone matrices when the pose has changed, without moving the sockets.
