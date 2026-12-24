# XLight

A light, a [scene element](XSceneElement.md) whose node gives its position and direction. A directional or spot light shines along its node's forward axis, the first row of the node's global matrix, in the [local basis](../../README.md#coordinate-system-and-local-basis) every node follows.

Inherits [`XSceneElement`](XSceneElement.md). Made on a node by [`XWorldObject::EmplaceLight`](XWorldObject.md#emplacecamera-emplacelight-emplacemeshinstance) from a `LightDesc`, and by instantiating a [world object template](XWorldObjectTemplate.md) that has lights.

## Type

```cpp
enum class LightType : uint32_t
{
    Ambient = 0,
    Point = 1,
    Directional = 2,
    Spot = 3,
    Area = 4,
};
```

| Type          | Light                                                          |
|---------------|----------------------------------------------------------------|
| `Ambient`     | Light from every direction, everywhere                         |
| `Point`       | Light from the node's position in every direction              |
| `Directional` | Parallel light along the node's forward axis, everywhere       |
| `Spot`        | Light from the node's position in a cone around its forward axis |
| `Area`        | Light from a surface                                           |

The graphics backend states which light types it draws.

### GetType

```cpp
LightType GetType() const;
```

Returns the light's type, which is set when the light is created.

## Properties

| Property               | Default            | Description                                                                 |
|------------------------|--------------------|-----------------------------------------------------------------------------|
| `Color`                | (1, 1, 1, 1)       | The light's color, RGB, before `Intensity`                                  |
| `Intensity`            | 1                  | A multiplier on `Color`                                                     |
| `Flags`                | `Enabled`          | The `LightFlags` below                                                      |
| `Range`                | 100                | The distance a point or spot light reaches                                  |
| `AttenuationConstant`  | 1                  | The constant term of a point or spot light's falloff with distance          |
| `AttenuationLinear`    | 0                  | The linear term                                                             |
| `AttenuationQuadratic` | 0                  | The quadratic term                                                          |
| `SpotInnerAngle`       | 0.785398 (45 deg)  | The full angle, in radians, of a spot light's cone at full intensity        |
| `SpotOuterAngle`       | 1.047198 (60 deg)  | The full angle, in radians, of a spot light's cone, past which it gives no light |

`LightDesc` holds the light's type, `Point` by default, which stays as made, and the same properties, with the same defaults: [`XWorldObject::EmplaceLight`](XWorldObject.md#emplacecamera-emplacelight-emplacemeshinstance) makes a light from one, and a light of a [template](XAssetLibrary.md#lights) holds one.

```cpp
enum class LightFlags : uint32_t
{
    None = 0,
    CastsShadows = 1 << 0,
    Enabled = 1 << 1,
};
```

`CastsShadows` asks the graphics backend to draw the light's shadows, for the light types it can draw shadows for. `Enabled` lights the scene; a light without it gives no light. `LightFlags` combines with the bitwise operators, and `HasAnyFlag(flags, mask)` tests it.

### SetColor, GetColor, SetIntensity, GetIntensity, SetFlags, GetFlags, SetRange, GetRange

```cpp
void SetColor(const Math::FloatVector4 &color);
Math::FloatVector4 GetColor() const;
void SetIntensity(float intensity);
float GetIntensity() const;
void SetFlags(LightFlags flags);
LightFlags GetFlags() const;
void SetRange(float range);
float GetRange() const;
```

Set and get the properties of the same names.

### SetAttenuation, GetAttenuation

```cpp
void SetAttenuation(float constant, float linear, float quadratic);
void GetAttenuation(float *pConstant, float *pLinear, float *pQuadratic) const;
```

Set and get the three attenuation terms. `GetAttenuation` writes each term whose pointer is not `nullptr`.

### SetSpotAngles, GetSpotAngles

```cpp
void SetSpotAngles(float innerAngle, float outerAngle);
void GetSpotAngles(float *pInnerAngle, float *pOuterAngle) const;
```

Set and get a spot light's inner and outer cone angles. `GetSpotAngles` writes each angle whose pointer is not `nullptr`.

## Shadows

The shadow properties take effect while the light has `LightFlags::CastsShadows` and the graphics backend draws shadows for its type. The backend creates and keeps the light's shadow map.

| Property         | Default | Description                                                                                          |
|------------------|---------|------------------------------------------------------------------------------------------------------|
| `Resolution`     | 0       | The width and height of the square shadow map, in texels; 0 chooses the backend's default            |
| `ConstantBias`   | 0.0001  | Added to a surface's depth before it is compared with the shadow map, so a surface does not shadow itself |
| `SlopeScaleBias` | 2       | Scaled by the depth slope of each shadow-casting triangle and added to its depth, for steep surfaces |
| `NormalOffset`   | 0.5     | The distance, in shadow-map texels, a surface's sample point moves along its normal before the compare |

### SetShadowResolution, GetShadowResolution

```cpp
void SetShadowResolution(uint32_t pixels);
uint32_t GetShadowResolution() const;
```

Set and get the shadow map resolution.

### SetShadowDepthBias, GetShadowDepthBias

```cpp
void SetShadowDepthBias(float constantBias, float slopeScaleBias, float normalOffset);
void GetShadowDepthBias(float *pConstantBias, float *pSlopeScaleBias, float *pNormalOffset) const;
```

Set and get the three bias terms. `GetShadowDepthBias` writes each term whose pointer is not `nullptr`.
