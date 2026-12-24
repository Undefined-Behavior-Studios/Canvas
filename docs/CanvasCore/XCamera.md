# XCamera

A perspective camera, a [scene element](XSceneElement.md) whose node gives its position and orientation. A camera looks along its node's forward axis, the first row of the node's global matrix, with its node's up axis, the third row, as up, in the [local basis](../../README.md#coordinate-system-and-local-basis) every node follows. [`XRenderer::RenderSceneGraph`](XRenderer.md#renderscenegraph) renders a camera's world as the camera sees it.

Inherits [`XSceneElement`](XSceneElement.md). Made on a node by [`XWorldObject::EmplaceCamera`](XWorldObject.md#emplacecamera-emplacelight-emplacemeshinstance) from a `CameraDesc`, and by instantiating a [world object template](XWorldObjectTemplate.md) that has cameras.

## Lens

| Property        | Default        | Description                                                              |
|-----------------|----------------|--------------------------------------------------------------------------|
| `NearClip`      | 0.1            | The distance to the near clip plane                                      |
| `FarClip`       | 1000           | The distance to the far clip plane, greater than `NearClip`              |
| `FovAngle`      | pi / 4         | The vertical field of view, in radians                                   |
| `AspectRatio`   | 16 / 9         | The width of the view divided by its height, for `GetProjectionMatrix`; [`XRenderer::RenderSceneGraph`](XRenderer.md#renderscenegraph) takes it from the view it renders into |
| `ExposureStops` | 0              | The exposure, in photographic stops: the scene's brightness is multiplied by 2 to the power `ExposureStops` |

`CameraDesc` holds the same properties, with the same defaults: [`XWorldObject::EmplaceCamera`](XWorldObject.md#emplacecamera-emplacelight-emplacemeshinstance) makes a camera from one, and a camera of a [template](XAssetLibrary.md#cameras) holds one.

### Getters and Setters

```cpp
void SetNearClip(float nearClip);
void SetFarClip(float farClip);
void SetFovAngle(float fovAngle);
void SetAspectRatio(float aspectRatio);
void SetExposureStops(float stops);
float GetNearClip();
float GetFarClip();
float GetFovAngle();
float GetAspectRatio();
float GetExposureStops();
```

Set and get the properties above.

## Matrices

### GetViewMatrix

```cpp
Math::FloatMatrix4x4 GetViewMatrix();
```

Returns the matrix that maps world space to the camera's view space, which puts the camera at the origin with +X to its right, +Y up, and +Z forward. View space is left-handed, unlike world space; the view matrix is the one place where the handedness changes. The view uses the node's global position and its axes made orthonormal, without its scale, so a scaled node gives a rigid view. A camera on no node returns the identity.

### GetProjectionMatrix

```cpp
Math::FloatMatrix4x4 GetProjectionMatrix();
```

Returns the perspective projection from view space to clip space, made by `Math::PerspectiveReverseZ` from the lens properties. The depth is reversed: 1 at the near clip plane and 0 at the far one.

### GetViewProjectionMatrix

```cpp
Math::FloatMatrix4x4 GetViewProjectionMatrix();
```

Returns the view matrix times the projection matrix, which maps world space to clip space.
