# XAssetLibrary

The engine's [asset library](../../src/CanvasCore/README.md#assets), which creates assets from descriptions. The engine holds it for its whole life, and any thread may call its methods.

Inherits [`XObject`](XObject.md). Returned by [`XEngine::GetAssetLibrary`](XEngine.md#getassetlibrary).

## Models

### CreateModel

```cpp
struct ModelDesc
{
    uint32_t                        MeshDataCount        = 0;
    XGfxMeshData* const*            ppMeshData           = nullptr;
    uint32_t                        MaterialCount        = 0;
    XGfxMaterial* const*            ppMaterials          = nullptr;
    uint32_t                        TextureCount         = 0;
    XGfxTexture* const*             ppTextures           = nullptr;

    uint32_t                        NodeCount            = 0;
    const ModelNodeDesc*         pNodes               = nullptr;
    uint32_t                        MeshCount            = 0;
    const ModelMeshDesc*         pMeshes              = nullptr;
    uint32_t                        CameraCount          = 0;
    const ModelCameraDesc*       pCameras             = nullptr;
    uint32_t                        LightCount           = 0;
    const ModelLightDesc*        pLights              = nullptr;

    uint32_t                        AnimationTargetCount = 0;
    const AnimationTargetDesc*      pAnimationTargets    = nullptr;
    uint32_t                        AnimationClipCount   = 0;
    const AnimationClipDesc*        pAnimationClips      = nullptr;
};

Gem::Result CreateModel(const ModelDesc &desc, const char *name, XModel **ppModel);
```

Creates a [model](XModel.md) from `desc`, named `name`, or with no name when `name` is `nullptr` or empty, and writes a strong reference to it to `*ppModel`. On failure, `*ppModel` is set to `nullptr`, and the log names the entry at fault.

`desc` holds tables, each a count and a pointer to that many entries, which may be `nullptr` when the count is 0. An entry refers to entries of other tables by their indices, and a node to an earlier node. `CreateModel` copies the tables, with the arrays and strings their entries point to, which need be valid only during the call. A name that is `nullptr` is stored as empty. A model has at least one node.

| Result        | When                                                                                     |
|---------------|------------------------------------------------------------------------------------------|
| `BadPointer`  | `ppModel` is `nullptr`, or a table with a nonzero count is `nullptr`                  |
| `InvalidArg`  | `NodeCount` is 0                                                                         |
| `OutOfMemory` | The model cannot be created                                                           |

Each table below gives the further results of its entries.

### Device Resources

`ppMeshData`, `ppMaterials`, and `ppTextures` list device resources of the engine's [graphics device](XEngine.md#getgfxdevice-getrenderer), which the model retains, and which every instance shares. A mesh names its mesh data, and the materials it draws its groups with, by index. The model retains every material and texture, including the default materials of its mesh data's groups and the textures its materials sample, so they live as long as it does.

| Result       | When                          |
|--------------|-------------------------------|
| `BadPointer` | A resource is `nullptr`       |

### Nodes

```cpp
struct ModelNodeDesc
{
    const char*         Name           = nullptr;
    uint32_t            ParentIndex    = InvalidIndex;
    Transform           LocalTransform;
};
```

A `pNodes` entry is a model node, a child of the earlier node `ParentIndex`, or a top-level node, whose node in an instance is a child of the instance's root node, when `ParentIndex` is `InvalidIndex`. `LocalTransform` is relative to the parent. Instantiating the model makes model node `i` the instance's node `i + 1`.

Each of a skeleton's **bones** has a model node, with the bone's rest transform as its `LocalTransform`, and a **socket**, such as a hand that holds a sword, is a node whose parent is a bone's node. Animating a bone's node, or setting its transform, moves its sockets and the content under them.

| Result       | When                                   |
|--------------|----------------------------------------|
| `OutOfRange` | `ParentIndex` names no earlier node    |

### Meshes

```cpp
struct ModelMeshDesc
{
    const char*                     Name             = nullptr;
    uint32_t                        NodeIndex        = InvalidIndex;
    uint32_t                        MeshDataIndex    = InvalidIndex;
    uint32_t                        BoneCount        = 0;
    const uint32_t*                 pBoneNodeIndices = nullptr;
    const Math::FloatMatrix4x4*     pInvBindPoses    = nullptr;
    uint32_t                        MaterialCount    = 0;
    const uint32_t*                 pMaterialIndices = nullptr;
};
```

A `pMeshes` entry is a mesh that draws the mesh data `MeshDataIndex` on the node `NodeIndex`. Each instance's mesh instance draws group `g` of the mesh data with the [material](XMeshInstance.md#materials) `ppMaterials[pMaterialIndices[g]]`, for each of the first `MaterialCount` groups. A group past `MaterialCount`, or whose entry is `InvalidIndex`, draws with its default material. A skinned mesh has `BoneCount` skin bones: skin bone `i` is the model node `pBoneNodeIndices[i]`, with the inverse bind matrix `pInvBindPoses[i]`, and each instance's mesh instance has the [skin](XMeshInstance.md#skin-binding) of those model nodes' nodes in the instance. An unskinned mesh has `BoneCount` 0.

When `pInvBindPoses` is `nullptr`, the mesh is bound in the pose the model's nodes hold, their `LocalTransform`s, as a hand-built model usually is. Each bone's inverse bind matrix is then the mesh node's model-space matrix times the inverse of the bone node's model-space matrix, so it maps the mesh's space to the bone's. A mesh bound in another pose, such as one an exchange format stores, gives its inverse bind matrices.

| Result       | When                                                                              |
|--------------|-----------------------------------------------------------------------------------|
| `OutOfRange` | `NodeIndex` or `MeshDataIndex` names no entry, a skin bone names no node, `MaterialCount` is more than the mesh data's group count, or an entry of `pMaterialIndices` other than `InvalidIndex` names no material |
| `BadPointer` | `BoneCount` is not 0 and `pBoneNodeIndices` is `nullptr`, or `MaterialCount` is not 0 and `pMaterialIndices` is `nullptr` |
| `InvalidArg` | `pInvBindPoses` is `nullptr` and a skin bone's model-space matrix cannot be inverted, such as a node of zero scale |

### Cameras

```cpp
struct CameraDesc
{
    float           NearClip      = 0.1f;
    float           FarClip       = 1000.0f;
    float           FovAngle      = static_cast<float>(Math::Pi / 4);
    float           ExposureStops = 0.0f;
};

struct ModelCameraDesc
{
    const char*     Name      = nullptr;
    uint32_t        NodeIndex = InvalidIndex;
    CameraDesc      Camera;
};
```

A `pCameras` entry is a [camera](XCamera.md) with the lens `Camera` on the node `NodeIndex`.

| Result       | When                          |
|--------------|-------------------------------|
| `OutOfRange` | `NodeIndex` names no node     |

### Lights

```cpp
struct LightDesc
{
    LightType           Type                 = LightType::Point;
    Math::FloatVector4  Color                = { 1.0f, 1.0f, 1.0f, 1.0f };
    float               Intensity            = 1.0f;
    LightFlags          Flags                = LightFlags::Enabled;
    float               Range                = 100.0f;
    float               AttenuationConstant  = 1.0f;
    float               AttenuationLinear    = 0.0f;
    float               AttenuationQuadratic = 0.0f;
    float               SpotInnerAngle       = 0.785398f;
    float               SpotOuterAngle       = 1.047198f;
};

struct ModelLightDesc
{
    const char*         Name      = nullptr;
    uint32_t            NodeIndex = InvalidIndex;
    LightDesc           Light;
};
```

A `pLights` entry is a [light](XLight.md) of the type and with the properties in `Light` on the node `NodeIndex`.

| Result       | When                          |
|--------------|-------------------------------|
| `OutOfRange` | `NodeIndex` names no node     |

## Animation

A model's **animation targets** are the values its clips animate in each instance: the local translation, rotation, or scale of a node, such as a bone, or a value the app reads from the [animation controller](XAnimationController.md). A **track** is the keys of one value over a clip's time, and a **clip** pairs each of its tracks with the target it drives. Targets and clips are shared by every instance.

### Animation Targets

```cpp
enum class AnimationTargetType : uint32_t
{
    NodeTranslation = 0,    // Float3
    NodeRotation    = 1,    // Quaternion
    NodeScale       = 2,    // Float3
    Value           = 3,    // ValueType
};

struct AnimationTargetDesc
{
    AnimationTargetType         Type          = AnimationTargetType::NodeTranslation;
    uint32_t                    Index         = InvalidIndex;
    AnimationValueType          ValueType     = AnimationValueType::Float;
};
```

A `pAnimationTargets` entry is an animation target. A node target is a property of the instance's node for model node `Index`. A `Value` target has the value type `ValueType`, and every other type has the value type its comment gives. A target that is not a `Value` starts each instance at the property's value when the instance is created; a `Value` target starts at zero.

| Result          | When                                                                                       |
|-----------------|--------------------------------------------------------------------------------------------|
| `InvalidArg`    | `Type` is outside the enum, or a `Value` target's `ValueType` is outside the enum          |
| `OutOfRange`    | A node target's `Index` names no model node                                             |
| `AlreadyExists` | An earlier target has the same type and names the same model node                       |

### Animation Clips

```cpp
enum class AnimationValueType : uint32_t
{
    Float      = 0,     // 1 component
    Float2     = 1,     // 2 components
    Float3     = 2,     // 3 components
    Float4     = 3,     // 4 components
    Quaternion = 4,     // 4 components: a unit quaternion, as (X, Y, Z, W)
};

enum class AnimationInterpolation : uint32_t
{
    Linear = 0,
    Step   = 1,
    Cubic  = 2,
};

struct AnimationTrackDesc
{
    AnimationValueType              ValueType       = AnimationValueType::Float;
    const float*                    pTimes          = nullptr;
    const float*                    pValues         = nullptr;
    const AnimationInterpolation*   pInterpolations = nullptr;
    const float*                    pTangents       = nullptr;
    uint32_t                        KeyCount        = 0;
};

struct AnimationClipDesc
{
    const char*                 Name          = nullptr;
    float                       Duration      = 0.0f;
    const AnimationTrackDesc*   pTracks       = nullptr;
    const uint32_t*             pTrackTargets = nullptr;
    uint32_t                    TrackCount    = 0;
};
```

A `pAnimationClips` entry is a clip of `Duration` seconds with `TrackCount` tracks, in which track `i` drives the animation target `pTrackTargets[i]`, whose value type is the track's. While a clip plays, each target takes the value of the track that drives it, and a target the clip has no track for takes its starting value.

A value of a type with N components is N consecutive floats, and `AnimationValueComponents(type)` returns N. A track has `KeyCount` keys: `pTimes` holds their times, in seconds from the start of the clip, in nondecreasing order, and `pValues` their values. Before the first key, the value is the first key's, and after the last key, the last key's. Two keys at the same time make the value change at that time to the later key's value. `pInterpolations` holds one interpolation per key, or is `nullptr` when every key's is `Linear`, and key `i`'s interpolation gives the value between keys `i` and `i + 1`, with `d = Time[i + 1] - Time[i]` and `u = (t - Time[i]) / d`:

| Key `i`'s interpolation | Value between keys `i` and `i + 1` |
|---|---|
| `Linear` | Linear from key `i`'s value to key `i + 1`'s; spherical linear for a `Quaternion` |
| `Step` | Key `i`'s value |
| `Cubic` | The cubic Hermite curve, component by component: `h00(u) * Value[i] + h10(u) * d * Out[i] + h01(u) * Value[i + 1] + h11(u) * d * In[i + 1]`; for a `Quaternion`, normalized |

The Hermite basis functions are `h00(u) = 2u^3 - 3u^2 + 1`, `h10(u) = u^3 - 2u^2 + u`, `h01(u) = -2u^3 + 3u^2`, and `h11(u) = u^3 - u^2`. `pTangents` holds two tangents per key, each a value: its `In` tangent, then its `Out` tangent, each the value's rate of change in units per second. A track with a `Cubic` key has `pTangents`; a track with none needs none.

| Result       | When                                                                                                                                                  |
|--------------|-------------------------------------------------------------------------------------------------------------------------------------------------------|
| `BadPointer` | `TrackCount` is not 0 and `pTracks` or `pTrackTargets` is `nullptr`, or a track with keys has no `pTimes` or `pValues`, or a track with a `Cubic` key has no `pTangents` |
| `InvalidArg` | A track's value type or one of its interpolations is outside its enum, a track's times are out of order, a track's value type is not its target's, or two tracks drive one target |
| `OutOfRange` | A track's target names no animation target                                                                                                            |
