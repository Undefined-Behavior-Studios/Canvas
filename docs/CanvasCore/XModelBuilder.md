# XModelBuilder

Builds [models](XModel.md), one at a time. The app starts a model with `Begin`, adds its content, entry by entry, with the `Add` methods, and makes the model with `Build`. Each entry refers to earlier entries by their indices, which the `Add` methods return, so a model's tables are filled in order: GPU resources and model nodes before the meshes, cameras, lights, and skeletons on them, skeletons before their sockets, and animation targets before the clips that drive them.

Inherits [`XCanvasElement`](XCanvasElement.md). Created by [`XCanvas::CreateModelBuilder`](XCanvas.md#createmodelbuilder).

## States

A builder is **Uninitialized** when it is created, after a successful `Build`, and after `Reset`. `Begin` puts it in the **Building** state, in which the `Add` methods and `Build` are available; while Uninitialized, they return `Uninitialized`. A successful `Build` moves the content into the new model, so one builder builds any number of models. A failed `Build` leaves the builder Building, with its content.

### Begin

```cpp
Gem::Result Begin(const char *name);
```

Starts a model, which takes the name `name`, or no name when `name` is `nullptr` or empty.

| Result          | When                         |
|-----------------|------------------------------|
| `AlreadyExists` | The builder is Building      |

### Reset

```cpp
void Reset();
```

Discards the content and makes the builder Uninitialized.

### IsBuilding

```cpp
bool IsBuilding() const;
```

Returns whether the builder is Building.

### GetDevice

```cpp
XGfxDevice *GetDevice();
```

Returns a weak pointer to the graphics device the builder was created for, whose GPU resources its models hold.

## Adding Content

Each `Add` method that takes a descriptor copies it, with the arrays and strings it points to, which need be valid only during the call. `AddMeshData`, `AddMaterial`, and `AddTexture` take a GPU resource instead, which the model holds. On success it writes the new entry's index to `*pIndex` when `pIndex` is not `nullptr`. A call that fails adds nothing. A name that is `nullptr` is stored as empty. Every `Add` method returns these results:

| Result          | When                                  |
|-----------------|---------------------------------------|
| `Uninitialized` | The builder is Uninitialized          |
| `BadPointer`    | The descriptor or object is `nullptr` |

### AddMeshData, AddMaterial, AddTexture

```cpp
Gem::Result AddMeshData(XGfxMeshData *pMeshData, uint32_t *pIndex);
Gem::Result AddMaterial(XGfxMaterial *pMaterial, uint32_t *pIndex);
Gem::Result AddTexture(XGfxSurface *pTexture, uint32_t *pIndex);
```

Add a GPU resource to the model, which holds it, and which every instance shares. A mesh names its mesh data by index. The model holds its materials and textures so they live as long as it does.

### AddNode

```cpp
struct ModelNodeDesc
{
    const char*         Name        = nullptr;
    uint32_t            ParentIndex = InvalidIndex;
    Transform           LocalTransform;
};

Gem::Result AddNode(const ModelNodeDesc *pDesc, uint32_t *pIndex);
```

Adds a model node, a child of the model node `ParentIndex`, or a top-level node, whose scene node is a child of the instance root, when `ParentIndex` is `InvalidIndex`. `LocalTransform` is relative to the parent.

| Result       | When                                       |
|--------------|--------------------------------------------|
| `OutOfRange` | `ParentIndex` names no model node          |

### AddMesh

```cpp
struct ModelMeshDesc
{
    const char*                     Name                 = nullptr;
    uint32_t                        NodeIndex            = InvalidIndex;
    uint32_t                        MeshDataIndex        = InvalidIndex;
    uint32_t                        SkeletonIndex        = InvalidIndex;
    uint32_t                        BoneCount            = 0;
    const uint32_t*                 pSkeletonBoneIndices = nullptr;
    const Math::FloatMatrix4x4*     pInvBindPoses        = nullptr;
};

Gem::Result AddMesh(const ModelMeshDesc *pDesc, uint32_t *pIndex);
```

Adds a mesh that draws the mesh data `MeshDataIndex` on the model node `NodeIndex`. A skinned mesh names the skeleton `SkeletonIndex` and its `BoneCount` skin bones, as a [skin binding](XMeshInstance.md#skin-binding) does; an unskinned mesh has `SkeletonIndex` `InvalidIndex` and no skin bones.

| Result       | When                                                                                                     |
|--------------|----------------------------------------------------------------------------------------------------------|
| `OutOfRange` | `NodeIndex`, `MeshDataIndex`, or `SkeletonIndex` names no entry, or a skin bone names no bone of the skeleton |
| `InvalidArg` | A skinned mesh has `BoneCount` 0, or an unskinned mesh has skin bones or skin arrays                     |
| `BadPointer` | A skinned mesh's `pSkeletonBoneIndices` or `pInvBindPoses` is `nullptr`                                  |

### AddCamera

```cpp
struct CameraParams
{
    float           NearClip      = 0.1f;
    float           FarClip       = 1000.0f;
    float           FovAngle      = static_cast<float>(Math::Pi / 4);
    float           AspectRatio   = 16.0f / 9.0f;
    float           ExposureStops = 0.0f;
};

struct ModelCameraDesc
{
    const char*     Name      = nullptr;
    uint32_t        NodeIndex = InvalidIndex;
    CameraParams    Params;
};

Gem::Result AddCamera(const ModelCameraDesc *pDesc, uint32_t *pIndex);
```

Adds a [camera](XCamera.md) with the lens `Params` on the model node `NodeIndex`.

| Result       | When                               |
|--------------|------------------------------------|
| `OutOfRange` | `NodeIndex` names no model node    |

### AddLight

```cpp
struct LightParams
{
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
    LightType           Type      = LightType::Point;
    LightParams         Params;
};

Gem::Result AddLight(const ModelLightDesc *pDesc, uint32_t *pIndex);
```

Adds a [light](XLight.md) of type `Type` with the properties `Params` on the model node `NodeIndex`.

| Result       | When                               |
|--------------|------------------------------------|
| `OutOfRange` | `NodeIndex` names no model node    |

### AddSkeleton

```cpp
struct ModelBoneDesc
{
    const char*         Name          = nullptr;
    uint32_t            ParentIndex   = InvalidIndex;
    Transform           RestTransform;
};

struct ModelSkeletonDesc
{
    const char*             Name       = nullptr;
    uint32_t                NodeIndex  = InvalidIndex;
    uint32_t                BoneCount  = 0;
    const ModelBoneDesc*    pBones     = nullptr;
};

Gem::Result AddSkeleton(const ModelSkeletonDesc *pDesc, uint32_t *pIndex);
```

Adds a skeleton of `BoneCount` bones, in the space of the model node `NodeIndex`, or of the instance root when `NodeIndex` is `InvalidIndex`. Each instance has a [skeleton instance](XSkeletonInstance.md) bound to that node. A bone's `ParentIndex` is a lower bone index, or `InvalidIndex` for a root bone, and its `RestTransform` is relative to its parent bone, or to the skeleton's node for a root bone.

| Result        | When                                                                     |
|---------------|--------------------------------------------------------------------------|
| `InvalidArg`  | `BoneCount` is 0                                                         |
| `BadPointer`  | `pBones` is `nullptr`                                                    |
| `OutOfRange`  | `NodeIndex` names no model node, or a bone's parent is not a lower index |
| `OutOfMemory` | The skeleton cannot be stored                                            |

### AddSocket

```cpp
struct ModelSocketDesc
{
    const char*         Name          = nullptr;
    uint32_t            SkeletonIndex = InvalidIndex;
    uint32_t            BoneIndex     = InvalidIndex;
    Transform           LocalTransform;
};

Gem::Result AddSocket(const ModelSocketDesc *pDesc, uint32_t *pNodeIndex);
```

Adds a [socket](XSkeletonInstance.md#sockets): a model node, a child of the skeleton's node, that follows the bone `BoneIndex` of the skeleton `SkeletonIndex`, with the transform `LocalTransform` relative to the bone. The model node's local transform is the socket's transform at the bone's rest pose. Writes the model node's index to `*pNodeIndex`, so other content can be added under the socket.

| Result        | When                                                                  |
|---------------|-----------------------------------------------------------------------|
| `OutOfRange`  | `SkeletonIndex` names no skeleton, or `BoneIndex` no bone of it       |
| `OutOfMemory` | The socket cannot be stored                                           |

## Animation

A model's **animation targets** are the values its clips animate in each instance: the local translation, rotation, or scale of a scene node or of a bone, or a value the app reads from the [animation controller](XAnimationController.md). A **track** is the keys of one value over a clip's time, and a **clip** pairs each of its tracks with the target it drives. Targets and clips are shared by every instance.

### AddAnimationTarget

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

Gem::Result AddAnimationTarget(const AnimationTargetDesc *pDesc, uint32_t *pIndex);
```

Adds an animation target. A scene node target is a property of the scene node of model node `Index`; a bone target is a property of bone `Index` of the skeleton instance for skeleton `SkeletonIndex`. A `Value` target has the value type `ValueType`, and every other type has the value type its comment gives. A target that is not a `Value` starts each instance at the property's value when the instance is created; a `Value` target starts at zero. The model node, skeleton, and bone indices are checked by `Build`, so targets may be added before the nodes and skeletons they name.

| Result          | When                                                                                       |
|-----------------|--------------------------------------------------------------------------------------------|
| `InvalidArg`    | `Type` is outside the enum, or a `Value` target's `ValueType` is outside the enum          |
| `AlreadyExists` | An earlier target has the same type and names the same scene node, or the same bone         |

### AddAnimationClip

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

Gem::Result AddAnimationClip(const AnimationClipDesc *pDesc, uint32_t *pIndex);
```

Adds a clip of `Duration` seconds with `TrackCount` tracks, in which track `i` drives the animation target `pTrackTargets[i]`, whose value type is the track's. While a clip plays, each target takes the value of the track that drives it, and a target the clip has no track for takes its starting value.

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
| `OutOfRange` | A track's target does not exist yet                                                                                                                   |

## Building

### Build

```cpp
Gem::Result Build(XModel **ppModel);
```

Makes a model from the builder's content, registered with the builder's canvas, and makes the builder Uninitialized. The model's [bounds](XModel.md#getbounds) are computed from its meshes at rest. `*ppModel` receives the model.

| Result          | When                                                                                       |
|-----------------|--------------------------------------------------------------------------------------------|
| `BadPointer`    | `ppModel` is `nullptr`                                                                     |
| `Uninitialized` | The builder is Uninitialized                                                               |
| `InvalidArg`    | The model has no model nodes                                                               |
| `OutOfRange`    | An animation target names a model node, skeleton, or bone that does not exist             |
| `OutOfMemory`   | The model cannot be created                                                                |
