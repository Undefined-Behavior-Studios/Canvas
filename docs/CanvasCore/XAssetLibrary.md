# XAssetLibrary

The engine's [asset library](../../src/CanvasCore/README.md#assets), which creates assets from descriptions. The engine holds it for its whole life, and any thread may call its methods.

Inherits [`XObject`](XObject.md). Returned by [`XEngine::GetAssetLibrary`](XEngine.md#getassetlibrary).

## World Object Templates

### CreateWorldObjectTemplate

```cpp
struct WorldObjectTemplateDesc
{
    uint32_t                        MeshDataCount        = 0;
    XGfxMeshData* const*            ppMeshData           = nullptr;
    uint32_t                        MaterialCount        = 0;
    XGfxMaterial* const*            ppMaterials          = nullptr;
    uint32_t                        TextureCount         = 0;
    XGfxSurface* const*             ppTextures           = nullptr;

    uint32_t                        NodeCount            = 0;
    const TemplateNodeDesc*         pNodes               = nullptr;
    uint32_t                        MeshCount            = 0;
    const TemplateMeshDesc*         pMeshes              = nullptr;
    uint32_t                        CameraCount          = 0;
    const TemplateCameraDesc*       pCameras             = nullptr;
    uint32_t                        LightCount           = 0;
    const TemplateLightDesc*        pLights              = nullptr;
    uint32_t                        SkeletonCount        = 0;
    const TemplateSkeletonDesc*     pSkeletons           = nullptr;

    uint32_t                        AnimationTargetCount = 0;
    const AnimationTargetDesc*      pAnimationTargets    = nullptr;
    uint32_t                        AnimationClipCount   = 0;
    const AnimationClipDesc*        pAnimationClips      = nullptr;
};

Gem::Result CreateWorldObjectTemplate(const WorldObjectTemplateDesc &desc, const char *name, XWorldObjectTemplate **ppTemplate);
```

Creates a [world object template](XWorldObjectTemplate.md) from `desc`, named `name`, or with no name when `name` is `nullptr` or empty, and writes a strong reference to it to `*ppTemplate`. On failure, `*ppTemplate` is set to `nullptr`, and the log names the entry at fault.

`desc` holds tables, each a count and a pointer to that many entries, which may be `nullptr` when the count is 0. An entry refers to entries of other tables by their indices, and a node to an earlier node. `CreateWorldObjectTemplate` copies the tables, with the arrays and strings their entries point to, which need be valid only during the call. A name that is `nullptr` is stored as empty. A template has at least one node.

| Result        | When                                                                                     |
|---------------|------------------------------------------------------------------------------------------|
| `BadPointer`  | `ppTemplate` is `nullptr`, or a table with a nonzero count is `nullptr`                  |
| `InvalidArg`  | `NodeCount` is 0                                                                         |
| `OutOfMemory` | The template cannot be created                                                           |

Each table below gives the further results of its entries.

### Device Resources

`ppMeshData`, `ppMaterials`, and `ppTextures` list device resources of the engine's [graphics device](XEngine.md#getgfxdevice-getrenderer), which the template retains, and which every instance shares. A mesh names its mesh data by index. The template retains its materials and textures so they live as long as it does.

| Result       | When                          |
|--------------|-------------------------------|
| `BadPointer` | A resource is `nullptr`       |

### Nodes

```cpp
struct TemplateNodeDesc
{
    const char*         Name                = nullptr;
    uint32_t            ParentIndex         = InvalidIndex;
    uint32_t            ParentSkeletonIndex = InvalidIndex;
    uint32_t            ParentBoneIndex     = InvalidIndex;
    Transform           LocalTransform;
};
```

A `pNodes` entry is a template node, a child of the earlier node `ParentIndex`, or a top-level node, whose scene node is a child of the instance root, when `ParentIndex` is `InvalidIndex`. `LocalTransform` is relative to the parent.

A node whose `ParentSkeletonIndex` names a skeleton is a [socket](XSkeletonInstance.md#sockets): it follows the bone `ParentBoneIndex` of that skeleton, with the transform `LocalTransform` relative to the bone. A socket's `ParentIndex` is `InvalidIndex`, and its scene node is a child of the skeleton's node, which is an earlier node, or of the instance root for a skeleton in its space. The template's local transform for the socket is the socket's transform at the bone's rest pose. Content goes under a socket as it goes under any node, by the socket's index.

| Result       | When                                                                                                                  |
|--------------|-----------------------------------------------------------------------------------------------------------------------|
| `OutOfRange` | `ParentIndex` names no earlier node, a socket's skeleton or bone does not exist, or a socket's skeleton is on a later node |
| `InvalidArg` | A socket has a `ParentIndex`                                                                                          |

### Meshes

```cpp
struct TemplateMeshDesc
{
    const char*                     Name                 = nullptr;
    uint32_t                        NodeIndex            = InvalidIndex;
    uint32_t                        MeshDataIndex        = InvalidIndex;
    uint32_t                        SkeletonIndex        = InvalidIndex;
    uint32_t                        BoneCount            = 0;
    const uint32_t*                 pSkeletonBoneIndices = nullptr;
    const Math::FloatMatrix4x4*     pInvBindPoses        = nullptr;
};
```

A `pMeshes` entry is a mesh that draws the mesh data `MeshDataIndex` on the node `NodeIndex`. A skinned mesh names the skeleton `SkeletonIndex` and its `BoneCount` skin bones, as a [skin binding](XMeshInstance.md#skin-binding) does; an unskinned mesh has `SkeletonIndex` `InvalidIndex` and no skin bones.

| Result       | When                                                                                                     |
|--------------|----------------------------------------------------------------------------------------------------------|
| `OutOfRange` | `NodeIndex`, `MeshDataIndex`, or `SkeletonIndex` names no entry, or a skin bone names no bone of the skeleton |
| `InvalidArg` | A skinned mesh has `BoneCount` 0, or an unskinned mesh has skin bones or skin arrays                     |
| `BadPointer` | A skinned mesh's `pSkeletonBoneIndices` or `pInvBindPoses` is `nullptr`                                  |

### Cameras

```cpp
struct CameraDesc
{
    float           NearClip      = 0.1f;
    float           FarClip       = 1000.0f;
    float           FovAngle      = static_cast<float>(Math::Pi / 4);
    float           AspectRatio   = 16.0f / 9.0f;
    float           ExposureStops = 0.0f;
};

struct TemplateCameraDesc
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

struct TemplateLightDesc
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

### Skeletons

```cpp
struct TemplateBoneDesc
{
    const char*         Name          = nullptr;
    uint32_t            ParentIndex   = InvalidIndex;
    Transform           RestTransform;
};

struct TemplateSkeletonDesc
{
    const char*                 Name       = nullptr;
    uint32_t                    NodeIndex  = InvalidIndex;
    uint32_t                    BoneCount  = 0;
    const TemplateBoneDesc*     pBones     = nullptr;
};
```

A `pSkeletons` entry is a skeleton of `BoneCount` bones, in the space of the node `NodeIndex`, or of the instance root when `NodeIndex` is `InvalidIndex`. Each instance has a [skeleton instance](XSkeletonInstance.md) on that node. A bone's `ParentIndex` is a lower bone index, or `InvalidIndex` for a root bone, and its `RestTransform` is relative to its parent bone, or to the skeleton's node for a root bone.

| Result        | When                                                               |
|---------------|--------------------------------------------------------------------|
| `InvalidArg`  | `BoneCount` is 0                                                   |
| `BadPointer`  | `pBones` is `nullptr`                                              |
| `OutOfRange`  | `NodeIndex` names no node, or a bone's parent is not a lower index |

## Animation

A template's **animation targets** are the values its clips animate in each instance: the local translation, rotation, or scale of a scene node or of a bone, or a value the app reads from the [animation controller](XAnimationController.md). A **track** is the keys of one value over a clip's time, and a **clip** pairs each of its tracks with the target it drives. Targets and clips are shared by every instance.

### Animation Targets

```cpp
enum class AnimationTargetType : uint32_t
{
    SceneNodeTranslation = 0,   // Float3
    SceneNodeRotation    = 1,   // Quaternion
    SceneNodeScale       = 2,   // Float3
    BoneTranslation      = 3,   // Float3
    BoneRotation         = 4,   // Quaternion
    BoneScale            = 5,   // Float3
    Value                = 6,   // ValueType
};

struct AnimationTargetDesc
{
    AnimationTargetType         Type          = AnimationTargetType::SceneNodeTranslation;
    uint32_t                    SkeletonIndex = InvalidIndex;
    uint32_t                    Index         = InvalidIndex;
    AnimationValueType          ValueType     = AnimationValueType::Float;
};
```

A `pAnimationTargets` entry is an animation target. A scene node target is a property of the scene node of template node `Index`; a bone target is a property of bone `Index` of the skeleton instance for skeleton `SkeletonIndex`. A `Value` target has the value type `ValueType`, and every other type has the value type its comment gives. A target that is not a `Value` starts each instance at the property's value when the instance is created; a `Value` target starts at zero.

| Result          | When                                                                                       |
|-----------------|--------------------------------------------------------------------------------------------|
| `InvalidArg`    | `Type` is outside the enum, or a `Value` target's `ValueType` is outside the enum          |
| `OutOfRange`    | `Index` names no template node, or `SkeletonIndex` and `Index` no bone of a skeleton       |
| `AlreadyExists` | An earlier target has the same type and names the same scene node, or the same bone        |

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
    AnimationValueType          ValueType     = AnimationValueType::Float;
    AnimationInterpolation      Interpolation = AnimationInterpolation::Linear;
    const float*                pTimes        = nullptr;
    const float*                pValues       = nullptr;
    const float*                pCoefficients = nullptr;
    uint32_t                    KeyCount      = 0;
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

A value of a type with N components is N consecutive floats, and `AnimationValueComponents(type)` returns N. A track has `KeyCount` keys: `pTimes` holds their times, in seconds from the start of the clip, in nondecreasing order, and `pValues` their values. Before the first key, the value is the first key's, and after the last key, the last key's. Two keys at the same time make the value change at that time to the later key's value. Between two keys, `Interpolation` gives the value:

| Interpolation | Value between keys `i` and `i + 1`                                                                         |
|---------------|------------------------------------------------------------------------------------------------------------|
| `Linear`      | Linear from key `i`'s value to key `i + 1`'s; spherical linear for a `Quaternion`                           |
| `Step`        | Key `i`'s value                                                                                            |
| `Cubic`       | `Value[i] + C1 * u + C2 * u^2 + C3 * u^3`, with `u = (t - Time[i]) / (Time[i + 1] - Time[i])`             |

A `Cubic` track's `pCoefficients` holds C1, C2, and C3, each a value, for each of its `KeyCount - 1` segments in order. A `Quaternion` track is not `Cubic`.

| Result       | When                                                                                                                                                  |
|--------------|-------------------------------------------------------------------------------------------------------------------------------------------------------|
| `BadPointer` | `TrackCount` is not 0 and `pTracks` or `pTrackTargets` is `nullptr`, or a track with keys has no `pTimes` or `pValues`, or a `Cubic` track with more than one key has no `pCoefficients` |
| `InvalidArg` | A track's value type or interpolation is outside its enum, a `Quaternion` track is `Cubic`, a track's times are out of order, a track's value type is not its target's, or two tracks drive one target |
| `OutOfRange` | A track's target names no animation target                                                                                                            |
