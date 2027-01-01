# Package Source

A **package source** is the text form of one [CanvasPkg](../CanvasPkg/README.md) package: JSON files describing the package's bundles and assets, together with the image and binary files they name. It is what an editor saves and what can be written by hand, and the [`cpkg`](README.md) tool builds a `.cpkg` file from it. Its shape, meaning the keys of each object and the types and forms of their values, is defined by [package-source.schema.json](package-source.schema.json), and any validator that supports JSON Schema 2020-12 can check a package file or a bundle file against it. This document defines what each field means, and the rules a schema cannot express, such as references between assets and the sizes of binary array files. [`cpkg validate`](README.md#validate) checks both.

A package source expresses every `AssetType`, so any package can be built from one, including a package holding [world bundles](../CanvasPkg/README.md#worlds). It mirrors the package format closely, with conveniences for authoring: a nested node tree, references by name in place of asset indices, defaults for omitted fields, alternative forms for values that are awkward to write by hand, and [imports](#imports) that bring the content of exchange files into a bundle.

## Files

A package source is one **package file** and any number of **bundle files**:

```json
{
  "$schema": "package-source.schema.json",
  "formatVersion": 1,
  "packageName": "Levels",
  "bundles": [
    { "name": "Crate", "...": "..." },
    { "include": "village.cbundle.json" }
  ]
}
```

| Field | Meaning |
|---|---|
| `$schema` | Optional. The schema the file follows, for editors that validate JSON as it is typed. |
| `formatVersion` | Package source format version. This spec defines version `1`. |
| `packageName` | The package's [declared name](../CanvasPkg/README.md#projects), written to its file header. |
| `bundles` | The package's bundles, each written inline or as `{ "include": file }`. The package's bundles are in this order. |

A bundle file holds one bundle:

```json
{
  "$schema": "package-source.schema.json",
  "formatVersion": 1,
  "bundle": { "name": "Village", "...": "..." }
}
```

A bundle file belongs to the package file that includes it, and is included once.

**File extensions.** A package file's name ends in `.cpkg.json`, and a bundle file's in `.cbundle.json`. The `.json` ending lets text editors treat both as JSON, and the part before it lets tools recognize which file is which. The build's default output for `levels.cpkg.json` is `levels.cpkg`, beside it.

**File references.** A field that names a file on disk, such as an image, a bundle file, an exchange file, or a binary array, holds a file path using `/` as its separator: absolute, or relative to the directory of the JSON file that contains the field.

**Format keys.** A key beginning with `$` belongs to this format, in every object, including a map whose keys are names. Two such keys hold content the build ignores, for the people and tools that edit a source: `$comment` holds a string, and `$extras` holds any JSON value. The package file and the bundle file also hold `$schema`. Every other key beginning with `$` is reserved.

## Names and References

Every bundle, asset, and node name follows CanvasPkg's [name rules](../CanvasPkg/README.md#names) and begins with a character other than `$`, which begins the [format keys](#files). Within a bundle, every name shares one namespace, whatever it names: the keys of the bundle's asset and clip maps, the names of its nodes, placements, and mesh fields, and the names of the content its imports build, are all unique within the bundle. Authored content refers to imported content by its built name, as it refers to authored content.

A source refers to other content in one of two ways, matching the class of what it refers to:

| Refers to | Written as | Built as |
|---|---|---|
| A [shared asset](../CanvasPkg/README.md#shared-and-local-assets) or a bundle | A [path](../CanvasPkg/README.md#paths): `asset`, `bundle/asset`, or `package/bundle/asset`; `bundle` or `package/bundle` | The same path, unchanged |
| An entry of the bundle's [model](../CanvasPkg/README.md#cpkgmodeldata-assettypemodel) (a node or placement) | Its name | Its index in its table |

A path names another package by the name the source's author uses for it, and the [project](../CanvasProject/README.md#package-names) that lists the package resolves that name to one of its packages. A reference by name requires its target to be named.

**Bones** are named in skinned [meshes](#meshes), and animated nodes in [animations](#animations), which are shared, and each name binds to the node of that name in the bundle that uses the mesh or animation (see CanvasPkg's [Bones](../CanvasPkg/README.md#nodes)).

## Values

| Value | Written as |
|---|---|
| Vector | An array of numbers: `[x, y, z]` |
| Color | Linear RGB `[r, g, b]` or RGBA `[r, g, b, a]`, as each field states |
| Rotation | A unit quaternion `[x, y, z, w]`, or `{ "degrees": [x, y, z] }` |
| Transform | An object with optional `translation`, `rotation`, and `scale`; omitted parts are the identity |
| Mobility | `"static"`, `"stationary"`, or `"movable"` |
| Large numeric array | An inline array, or `{ "file": file }` |

Values follow CanvasPkg's [conventions](../CanvasPkg/README.md#conventions): Canvas space, meters, radians, seconds, and linear color.

**Rotation in degrees.** `{ "degrees": [x, y, z] }` rotates about the X axis by `x` degrees, then about the Y axis by `y`, then about the Z axis by `z`, each axis fixed in the parent space. The build converts it to a unit quaternion.

**Binary arrays.** A large array, such as a vertex stream or an animation's keys, may be written as a range of a binary file, which keeps the JSON readable and loads without parsing text. `{ "file": file }` names a file holding the array's elements tightly packed, little-endian, in the element layout of the CanvasPkg struct the array becomes (see [Payload Layout](../CanvasPkg/README.md#payload-layout)). Two optional fields select the range, so one file may hold several arrays, such as every stream of a mesh:

| Field | Default | Meaning |
|---|---|---|
| `offset` | `0` | The byte offset of the array's first element, a multiple of 4 |
| `count` | The rest of the file | The number of elements |

Without `count`, the bytes from `offset` to the end of the file hold a whole number of elements. An inline array holds the same elements flattened, so `positions` holds three numbers per vertex.

**Defaults.** An omitted field takes the default of the CanvasPkg struct field it fills, unless this spec gives another.

## Bundles

A bundle is an object with a `name` and any of these members:

| Member | Holds | Builds |
|---|---|---|
| `images` | Map of name to [image](#images) | `Image` |
| `materials` | Map of name to [material](#materials) | `Material` |
| `meshes` | Map of name to [mesh](#meshes) | `MeshData` |
| `animations` | Map of name to [animation](#animations) | `Animation` |
| `skyboxes` | Map of name to [skybox](#skyboxes) | `Skybox` |
| `nodes` | Array of root [nodes](#nodes) | [Model](../CanvasPkg/README.md#cpkgmodeldata-assettypemodel) `Nodes` entries and their attachments |
| `placements` | Array of [placements](#placements) relative to the instance transform | `Placements` entries with `NodeIndex = -1` |
| `meshFields` | Array of [mesh fields](#mesh-fields) relative to the instance transform | `MeshFields` entries with `NodeIndex = -1` |
| `clips` | Map of name to [animation clip](#animation-clips) | `Clips` entries |
| `world` | A [world](#worlds) | `WorldSettings` |
| `imports` | Array of [imports](#imports) | The assets each import builds |

Each map key is the name of the asset or clip it builds. A bundle with a `nodes`, `placements`, `meshFields`, or `clips` member, or an import that builds nodes, builds a `Model` asset. A bundle with a `world` member is a world bundle.

The build appends a bundle's assets in CanvasPkg's [canonical order](../CanvasPkg/README.md#append-order), type by type, and the assets of one type in source order. It appends the hierarchy assets in pre-order: the trees of `nodes` and then the bundle's `placements`, where each node is followed by its placements and its children, and each placement by the placements that attach into its nested instance. Each kind of attachment follows the order of the nodes it attaches to, and the bundle's own `meshFields` follow those attached to nodes.

## Shared Assets

### Images

An image is one of three forms:

- **A file**, written as a string: a `Texture2D` image with one array slice and one mip.
- **A cubemap**, `{ "cubemap": { "+X": file, "-X": file, "+Y": file, "-Y": file, "+Z": file, "-Z": file } }`: a `Cube` image with `ArraySize` 6 and one mip. The six faces are square and share one size and one encoding.
- **A general image**, `{ "dimension", "arraySize", "mipLevels", "files" }`: any shape `CpkgImageData` holds. `dimension` is `"texture1D"`, `"texture2D"`, `"texture3D"`, or `"cube"`; `arraySize` and `mipLevels` default to 1; `files` lists one file per `Images` entry, in [CpkgImageData order](../CanvasPkg/README.md#cpkgimagedata-assettypeimage). A `"texture3D"` image's depth is the one its number of files calls for, mip `m` contributing `max(1, depth >> m)` files.

The build stores each file's bytes unchanged and reads each file's header for its size and encoding. Every file of one image shares one encoding. The image's width and height are its first file's.

### Materials

```json
"Brass": {
  "baseColor": [0.9, 0.7, 0.3, 1.0],
  "roughness": 0.35,
  "metallic": 1.0,
  "textures": { "albedo": "BrassAlbedo", "normal": "Shared/Metals/BrassNormal" }
}
```

| Field | Default | Builds |
|---|---|---|
| `baseColor` | `[1, 1, 1, 1]` | `BaseColorFactor`, linear RGBA |
| `emissive` | `[0, 0, 0]` | `EmissiveFactor`, linear RGB |
| `roughness` | `1` | `RoughMetalAOFactor` R |
| `metallic` | `0` | `RoughMetalAOFactor` G |
| `ambientOcclusion` | `1` | `RoughMetalAOFactor` B |
| `textures` | none | One asset path per role: `albedo`, `normal`, `roughness`, `metallic`, `ambientOcclusion`, `emissive` |
| `displacement` | none | `Displacement`, with `HasDisplacement = 1`: `map` (asset path, required), `scale`, `bias`, `minTessFactor`, `maxTessFactor`, `distanceLodScale`, `curvatureLodScale` |

### Meshes

```json
"CrateMesh": {
  "groups": [
    {
      "material": "Wood",
      "positions": [ 0,0,0,  1,0,0,  1,1,0 ],
      "normals":   [ 0,0,1,  0,0,1,  0,0,1 ],
      "uv0":       [ 0,0,    1,0,    1,1 ],
      "indices":   [ 0, 1, 2 ]
    }
  ]
}
```

| Field | Default | Builds |
|---|---|---|
| `topology` | `"triangleList"` | `Topology`: `"triangleList"` or `"patchList4CP"` |
| `bounds` | Computed from every group's positions | `LocalBounds`, as `{ "min", "max" }`, or `"none"` for the empty sentinel |
| `groups` | Required; at least one | `Groups` |
| `bones` | None: the mesh is not skinned | `Bones`: one bone name per bone, in the mesh's order |
| `bindPoses` | Required with `bones`; one per bone | `BindPoses`: per bone, a transform, as a node's is written |

Each group has an optional `material` (asset path), its default material, the vertex streams `positions`, `normals`, `uv0`, `tangents`, `boneIndices`, and `boneWeights`, and optional `indices`, each a large numeric array. A group without `indices` forms its primitives from its vertices in order. The build stores a group's vertices and indices in the order written. The streams each topology requires, and the rules for skinned meshes, are CanvasPkg's (see [CpkgMeshData](../CanvasPkg/README.md#cpkgmeshdata-assettypemeshdata)).

A skinned mesh adds to these members its bones by name, each with its bind pose:

```json
"bones": ["Hips", "Spine"],
"bindPoses": [ { "translation": [0, 0, 0.9] }, { "translation": [0, 0, 1.02] } ]
```

A bind pose is where a bone was when the mesh was bound to it, in the mesh's space (see [Skinned Meshes](../CanvasPkg/README.md#skinned-meshes)). A mesh bound with its bones at rest has, as each bind pose, its bone node's rest transform composed with those of the nodes between it and the mesh instance's node.

### Animations

```json
"Walk.anim": {
  "tracks": [
    { "node": "Hips", "property": "translation", "times": [0, 0.6, 1.2], "values": [0, 0, 0.9, 0, 0, 0.95, 0, 0, 0.9] }
  ]
}
```

| Field | Default | Builds |
|---|---|---|
| `duration` | The greatest key time of its tracks | `Duration` |
| `tracks` | Required; at least one | `Tracks`: each a [track](#tracks) |

### Tracks

A track in an animation builds one CanvasPkg [animation track](../CanvasPkg/README.md#animation-tracks):

| Field | Default | Builds |
|---|---|---|
| `node` | Required | `Node`, the name of the node the track animates in each bundle whose clip plays the animation |
| `property` | Required | `Property`: `"translation"`, `"rotation"`, or `"scale"` |
| `times` | Required | `Times`, a large numeric array |
| `values` | Required | `Values`, a large numeric array: three numbers per key for `translation` and `scale`, and a unit quaternion of four for `rotation` |
| `interpolation` | `"linear"` | `Interpolations`: `"linear"`, `"step"`, or `"cubic"`, for every key, or an array of them, one per key |
| `tangents` | Empty | `Tangents`, a large numeric array: per key, its in tangent and then its out tangent, each as many numbers as a value; for a track with a `"cubic"` key, required |

```json
{ "node": "Lid", "property": "translation", "times": [0, 0.5, 1], "values": [0, 0, 0, 0, 0, 0.3, 0, 0, 0],
  "interpolation": ["cubic", "cubic", "step"],
  "tangents": [0, 0, 0, 0, 0, 1.2,   0, 0, 0, 0, 0, 0,   0, 0, -1.2, 0, 0, 0] }
```

### Skyboxes

| Field | Default | Builds |
|---|---|---|
| `image` | Required | `Image`, an asset path to a cube image |
| `orientation` | Identity | `Orientation`, a rotation |
| `intensity` | `1` | `Intensity` |

## Models

### Nodes

`nodes` is a tree: each node may hold `children`, and the tree is flattened into the model's `Nodes`, parents before children, with `ParentIndex` links. A root node has `ParentIndex = -1`.

```json
"nodes": [
  {
    "name": "Goblin",
    "mobility": "movable",
    "meshInstances": [ { "mesh": "GoblinBody" } ],
    "children": [
      { "name": "Hips", "translation": [0, 0, 0.9], "children": [
        { "name": "Spine", "translation": [0, 0, 0.12] }
      ] },
      { "name": "Eyes", "translation": [0.1, 0, 1.6], "camera": { "fovAngle": 1.2 } }
    ]
  }
]
```

| Field | Default | Builds |
|---|---|---|
| `name` | Unnamed | `Name` |
| `translation`, `rotation`, `scale` | Identity | `LocalTransform` |
| `mobility` | `"static"` | `Mobility` |
| `meshInstances` | None | One `MeshInstances` entry attached to the node per entry (see below) |
| `meshFields` | None | One [mesh field](#mesh-fields) attached to the node per entry |
| `camera` | None | A `Cameras` entry attached to the node (see below) |
| `light` | None | A `Lights` entry attached to the node (see below) |
| `placements` | None | One [placement](#placements) attached to the node per entry |
| `children` | None | Child nodes |

A node holds at most one `camera` and one `light`; more of one kind attach to child nodes.

**Mesh instances.** Each entry has `mesh`, an asset path (required), and optional `materials`, the materials it draws the mesh's groups with in place of their own: one entry per group, in the mesh's order, each an asset path or `null` for the group's own material. Groups past the end of `materials` draw with their own. An entry whose mesh is skinned binds each of the mesh's bones to the node of this bundle with the bone's name.

```json
"meshInstances": [ { "mesh": "HouseWalls", "materials": [ "RedBrick", null, "LitGlass" ] } ]
```

**Cameras** have the optional fields `nearClip`, `farClip`, `fovAngle` (vertical), and `exposureStops`.

**Lights** have a required `type` (`"ambient"`, `"point"`, `"directional"`, `"spot"`, or `"area"`) and the optional fields `color` (linear RGB; stored with alpha 1), `intensity`, `enabled`, `castsShadows`, `range`, `attenuationConstant`, `attenuationLinear`, `attenuationQuadratic`, `spotInnerAngle`, `spotOuterAngle`, `shadowResolution`, `shadowConstantBias`, `shadowSlopeScaleBias`, and `shadowNormalOffset`. `enabled` defaults to `true` and `castsShadows` to `false`.

### Placements

A placement in a node's `placements` attaches to that node, and one in the bundle's `placements` is relative to the instance transform. One in a placement's `placements` attaches into that placement's nested instance, at the node its `node` names (see CanvasPkg's [Attaching to Nested Instances](../CanvasPkg/README.md#attaching-to-nested-instances)).

```json
"placements": [
  {
    "name": "Goblin1", "bundle": "Characters/Goblin", "mobility": "movable", "translation": [12, 4, 0],
    "placements": [ { "bundle": "Weapons/Sword", "node": "Hand_R", "rotation": { "degrees": [0, 0, 90] } } ]
  },
  { "name": "Goblin2", "bundle": "Characters/Goblin", "mobility": "movable", "translation": [14, 5, 0] },
  {
    "name": "Rider1", "bundle": "Characters/GoblinRider", "mobility": "movable", "translation": [20, 4, 0],
    "placements": [ { "bundle": "Weapons/Sword", "node": "Goblin/Hand_R" } ]
  }
]
```

| Field | Default | Builds |
|---|---|---|
| `name` | Unnamed | `Name` |
| `bundle` | Required | `Bundle`, a bundle path |
| `mobility` | `"static"` | `Mobility` |
| `translation`, `rotation`, `scale` | Identity | `Transform` |
| `node` | Required in a placement's `placements`, and only there | `TargetNode`: the nested node path, within the containing placement's nested instance, of the node this placement attaches to; the containing placement is its `PlacementIndex` |
| `placements` | None | Placements that attach into this placement's nested instance |

### Mesh Fields

A mesh field in a node's `meshFields` attaches to that node; one in the bundle's `meshFields` is relative to the instance transform.

```json
"meshFields": [
  {
    "mesh": "Plants/WhiteFlower",
    "cullDistance": 60,
    "transforms": [ { "translation": [1, 2, 0] }, { "translation": [3, 1, 0], "rotation": { "degrees": [0, 0, 40] } } ]
  }
]
```

| Field | Default | Builds |
|---|---|---|
| `name` | Unnamed | `Name` |
| `mesh` | Required | `MeshData`, an asset path |
| `cullDistance` | `0` (no limit) | `CullDistance`; at least `0` |
| `transforms` | Required | `Transforms`: each entry has `translation`, `rotation`, and `scale`, each defaulting to identity; at least one entry |

### Animation Clips

```json
"animations": {
  "DoorSwing.anim": {
    "tracks": [ { "node": "Hinge", "property": "rotation", "times": [0, 1.5], "values": [0, 0, 0, 1, 0, 0, 0.76604444, 0.64278761] } ]
  }
},
"clips": {
  "DoorSwing": { "animation": "DoorSwing.anim" },
  "Walk": { "animation": "Characters/Walk.anim" }
}
```

| Field | Default | Builds |
|---|---|---|
| `animation` | Required | `Animation`: the asset path of an `Animation` asset, played on the nodes of this bundle that its tracks name |

## Worlds

A bundle's `world` member builds its `WorldSettings`:

```json
"world": {
  "regions": [ { "region": "Village", "bounds": { "min": [0, 0, -10], "max": [64, 64, 50] } } ],
  "skyboxes": [ "Day", "Skies/Sky/Night" ],
  "defaultSkybox": "Day",
  "backgroundColor": [0, 0, 0, 1]
}
```

| Field | Default | Builds |
|---|---|---|
| `regions` | None | `Regions`: each a `region` bundle path and its streaming `bounds` |
| `skyboxes` | None | `Skyboxes`: asset paths to `Skybox` assets |
| `defaultSkybox` | None | `DefaultSkybox`: one of the `skyboxes` entries, stored as its position |
| `backgroundColor` | `[0, 0, 0, 1]` | `BackgroundColor`, linear RGBA |

## Imports

An **import** builds the content of an **exchange file**, a 3D scene file from a content creation tool, into the bundle that lists it: its images, materials, meshes, and animation, and its node hierarchy with the cameras, lights, and mesh instances attached to it. The exchange format the build reads is FBX (see [Exchange Formats](#exchange-formats)). The build reads the file whenever it builds the package, and the file is one of the build's inputs, so a changed exchange file is picked up by the next build. The import's settings are kept with the import rather than in the file.

```json
{
  "name": "Goblin",
  "imports": [
    {
      "file": "art/goblin.fbx",
      "scale": 0.01,
      "rename": { "meshes": { "Cube.001": "GoblinBody" } },
      "replace": { "materials": { "Skin": "Shared/Materials/GoblinSkin" } },
      "clips": [ "Idle", "Walk" ],
      "edits": {
        "Hand_R": {
          "children": [ { "name": "Hand_R_Grip", "translation": [0.04, 0, 0] } ]
        }
      }
    },
    { "file": "art/goblin_attack.fbx", "nodes": false, "clips": [ "Attack" ] }
  ],
  "clips": {
    "Attack": { "animation": "Attack.anim" }
  }
}
```

| Field | Default | Meaning |
|---|---|---|
| `file` | Required | The exchange file: an FBX file |
| `scale` | `1` | A uniform scale applied to the file's content, after conversion to meters |
| `rotation` | Identity | A rotation applied to the file's content, after conversion to Canvas space |
| `nodes` | `true` | Whether the import builds the file's node hierarchy (see [Imported Nodes](#imported-nodes)) |
| `parent` | None | The name of a node of this bundle, not built by this import, that the file's root nodes attach to; without one they are root nodes of the bundle |
| `names` | See [Imported Names](#imported-names) | A name template per kind of built asset |
| `rename` | None | Per kind, a map from a name in the file to the built asset's name |
| `replace` | None | `materials` and `images`: a map from a name in the file to the asset path of an existing asset used in its place |
| `clips` | Every clip in the file | The names of the clips in the file that the import builds (see [Imported Animation](#imported-animation)) |
| `edits` | None | A map from the built name of an imported node to an [edit](#editing-imported-nodes) of that node |

A bundle may list any number of imports, of the same file or of different files. The build adds each import's content to the bundle as though it were authored there, so the bundle's assets follow CanvasPkg's [canonical order](../CanvasPkg/README.md#append-order) whatever mix of authored and imported content they come from.

### Conversion

The build converts the file's content to CanvasPkg's [conventions](../CanvasPkg/README.md#conventions), using the unit scale and axis system the file declares, and then applies the import's `rotation` and `scale` about the file's origin. Each is baked into the built assets:

- **Axes and `rotation`.** With `nodes` true, they turn the local transforms of the file's root nodes and the keys that animate them, and every node, mesh, and bone below them keeps its own axes. With `nodes` false, they turn vertex positions, normals, and tangents, bind poses, and animation values.
- **`scale`.** It scales vertex positions, bounds, every translation, including those of bind poses, animated translations, and distances such as camera clip planes. Node scales keep their values.
- **Unit.** The file's unit scale lands in one of two places, and the built content measures the same either way. It either scales the root nodes' local scales and the keys that animate them, leaving the geometry and every node below the root nodes in the file's numbers, or scales the geometry and every translation, as `scale` does. The build chooses the first when it leaves the root nodes' scales nearer 1, by the sum of the magnitudes of the logarithms of their scale components. A file whose root nodes are scaled to make up for its declared unit, such as one with geometry in meters, a declared unit of centimeters, and root nodes scaled by 100, so builds root nodes with the scales its author gave them. A file with unit node scales builds them unscaled, with its geometry converted to meters.

`rotation` corrects a file whose declared axis system does not match its content; `scale` corrects a file whose declared unit does not, or resizes content on purpose.

Polygons are triangulated, and normals are generated for geometry the file holds none for. This section defines what an import builds and how a source controls it; how the build reads an FBX file is described in `cpkg`'s [Imports](README.md#imports).

### Exchange Formats

The build reads one exchange format, FBX. An import's `file` is an FBX file, whose extension is `.fbx` in any case; a file with any other extension is reported as an error at the import.

An FBX file's content maps to the terms of this section as follows. A [clip in the file](#imported-animation) is an FBX animation stack, except that the stacks of one action form one clip, named after the action. A stack belongs to an action when its name is `object|action` and `object` is the name of a node the stack animates, as Blender names the stack it writes for each object an action animates. A texture is either embedded in the FBX file or held in an image file the FBX file names (see `cpkg`'s [Imports](README.md#imports)).

### What an Import Builds

| From the file | Builds | Kind |
|---|---|---|
| A texture used by a built material | `Image`, its bytes stored unchanged | `images` |
| A material | `Material`, with its factors and texture roles | `materials` |
| A mesh | `MeshData`, one group per material the mesh uses; a skinned mesh also lists its bones, with their transforms when the file bound the mesh to them | `meshes` |
| A clip's tracks | `Animation` | `animations` |
| A clip, when the import builds nodes | A `Clips` entry, playing the clip's animation | `clips` |
| A node | A `Nodes` entry | `nodes` |
| A camera, light, or mesh on a node | A `Cameras`, `Lights`, or `MeshInstances` entry attached to the node's entry | None: these are unnamed |

A texture file's encoding is one CanvasPkg stores, such as PNG, and its image is a `Texture2D` with one mip. A texture the file embeds is stored from the embedded bytes, and an external texture from the image file the exchange file names (see `cpkg`'s [Imports](README.md#imports)). A texture in any other encoding is either replaced, with `replace`, or converted to a stored encoding before the build.

A mesh used by several nodes builds one `MeshData`, and each node that uses it gets a mesh instance. A material replaced with `replace` is not built, and neither is an image that only replaced materials use.

### Imported Names

Each built asset's name comes from the file. A kind's **name template** forms it: the template's `{name}` is replaced by the name of the content in the file. A name in `rename` is used as written, without the template.

| Kind | Name in the file | Default template |
|---|---|---|
| `images` | The file name the file records for the texture, without its extension, or else the texture's own name in the file | `{name}.image` |
| `materials` | The material's name | `{name}.material` |
| `meshes` | The mesh's name | `{name}.mesh` |
| `animations` | The clip's name | `{name}.anim` |
| `clips` | The clip's name | `{name}` |
| `nodes` | The node's name | `{name}` |

The templates keep the names of different kinds from colliding where a file names them alike, as when a node and its mesh are both named `Crate`. Two imports of files with overlapping names give one of them templates such as `"Tree_{name}.mesh"`. An unnamed node builds an unnamed node. An unnamed mesh, material, clip, or texture takes the name `Mesh<n>`, `Material<n>`, `Clip<n>`, or `Image<n>`, where `<n>` is its position among the file's content of that kind, counting from 0.

`rename` and `names` are keyed by kind, using the kind names above:

```json
"names":  { "meshes": "Tree_{name}.mesh", "nodes": "Tree_{name}" },
"rename": { "materials": { "lambert1": "Bark" } }
```

### Imported Nodes

With `nodes` true, each node of the file builds a node and keeps its parent and its local transform, except that a bone's local transform is its rest transform (see [Bones and Skinned Meshes](#bones-and-skinned-meshes)). The file's cameras, lights, and meshes attach to the nodes that hold them. Imported nodes are `"static"`, except nodes that a built clip animates, which are `"movable"`, and edits may declare any mobility.

With `nodes` false, the import builds only shared assets: images, materials, meshes, and animations. It builds no nodes, attachments, or clips; a clip authored in the bundle plays an animation it builds on the bundle's nodes, as the example's `Attack` clip does. An import of this kind is the way to build a library of meshes or materials, or animation alone, from a file.

### Bones and Skinned Meshes

A node of the file is a **bone** when the file marks it as a skeleton bone, or a skin in the file deforms with it. A bone's local transform is its **rest transform**: its transform where the file's meshes were bound to it, relative to its parent. Content the file places on a bone attaches to the bone's node, and a node that the file parents to a bone is a child of the bone's node, so its tracks animate it relative to the bone.

A skinned mesh lists the bones it deforms with, by the names their nodes are built with, each with its bind pose, and each mesh instance that draws it binds them to those nodes. Each vertex keeps the weights the file gives it of the 4 bones that weight it most. The share of a vertex that its weights leave follows the mesh instance's node, as a vertex the file weights to no bone does (see [CpkgMeshData](../CanvasPkg/README.md#cpkgmeshdata-assettypemeshdata)). A vertex that more than 4 bones weight is reported as a warning.

The meshes and animations of an import with `nodes` false name their bones and nodes by their names in the file, which are the names an import of the same file with `nodes` true gives their nodes when it keeps the file's node names. A second import of a character's animation then binds to the bones the first import built, as `goblin_attack.fbx` does above.

### Imported Animation

An exchange file holds **clips**: named animations, each of one timeline, that animate the file's nodes and bones. In an FBX file they are its animation stacks (see [Exchange Formats](#exchange-formats)). An import builds one animation from each clip in the file that `clips` lists, or from every one when `clips` is absent; `"clips": []` builds no animation. With `nodes` true, it also builds a clip that plays each animation it builds. Each is named after the clip in the file, through the `animations` and `clips` [name templates](#imported-names) or `rename`.

The built animation starts at time 0, at the start of the clip in the file, and its `Duration` is that clip's length. Each property of a named node that the clip in the file animates builds one track, which names the node by its built name, and whose keys follow the clip in the file, converted as the property's values are (see [Conversion](#conversion)). Where the file holds a property still and then changes it at once, the track's key there has `"step"` interpolation. The nodes the tracks animate are built `"movable"`.

Tracks on bones move the bones about their joints. Tracks on every other node are **rigid animation**: the node moves as one body with everything attached to it, such as a door, a vehicle's wheels, or a prop animated in a character's hand. An unnamed node that the clip in the file animates builds no track, since a track names its node, and the build reports each one.

### Editing Imported Nodes

An **edit** changes an imported node, or adds content to it, without changing the file. Each key of `edits` is the built name of a node the import builds, and its value holds any of these fields:

| Field | Effect |
|---|---|
| `translation`, `rotation`, `scale` | Replaces that part of the node's imported local transform |
| `mobility` | Replaces the node's mobility |
| `camera` | Sets the listed camera fields of the node's camera, or attaches a camera with them when the node has none |
| `light` | Sets the listed light fields of the node's light, or attaches a light with them when the node has none; a light it attaches has a `type` |
| `meshInstances`, `meshFields`, `placements`, `children` | Adds mesh instances, mesh fields, placements, or child nodes to the node, as a [node](#nodes) holds them |

An edit of a bone adds content to the bone's node, as the example's `Hand_R_Grip` socket does. Content refers to imported nodes by name: the bones of a skinned mesh, the nodes of an animation that the bundle binds, and the `node` of a placement in a bundle that places this one each accept an imported node.

## Validation

The schema checks each file's shape. A package source is also valid only when it satisfies these rules, which the build checks and reports with the file and location of the content that breaks them:

- **Files.** Every named file exists and is readable. Each bundle file is included once.
- **Names.** Bundle names are unique within the package. Asset names and the names of model entries are unique within their bundle (see [Names and References](#names-and-references)).
- **References by name.** Each refers to an existing node or placement of the same bundle, of the kind the field requires: an import's `parent` is a node that import does not build. A placement's `node` is a nested node path: each name but the last names a placement of the bundle reached so far, and the last names a node of the last bundle reached. The build checks the paths that reach only bundles of this package; the others resolve when the content loads.
- **Bones and animated nodes.** Each bone of a mesh instance's skinned mesh names a node of the bundle, and a mesh instance's `materials` has at most one entry per group of its mesh. A track of the animation a clip plays whose node names no node of the bundle is reported as a warning and left out of the clip; a name that names something else of the bundle, such as a placement, is an error. The build checks the names of the meshes and animations in this package; those of another package resolve when the content loads. A mesh's bone names are unique.
- **Tracks.** `times` is nondecreasing, and `values`, an `interpolation` array, and `tangents` hold the number of entries its keys and `property` call for (see [Animation Tracks](../CanvasPkg/README.md#animation-tracks)). The effective mobility of each node that a clip's animation animates is `"movable"`, with the bundle's instance counting as `"static"`. An animation animates each node property at most once, and its `duration` is at least 0.
- **Paths.** Each path is well formed for its kind. A path within the same package resolves to an existing asset of the declared type or to an existing bundle; a path into another package is checked when the build has a project. A placement's or region's bundle is not a world bundle.
- **Arrays.** Each inline array's length is a multiple of its element size, and each binary array's range lies within its file. Parallel streams have equal counts, and a skinned mesh has one bind pose per bone. A group's `indices` holds at least one index, each naming a vertex of the group, and a group's index count, or its vertex count when it has no indices, is a multiple of its topology's vertices per primitive. Each vertex's bone weights are each at least 0, and sum to at most 1, within `8 * FLT_EPSILON`.
- **Images.** Each image file is a PNG, JPEG, or TIFF file, recognized by its content, and the files of one image share one encoding. An image has the number of files its shape calls for, a cube image's `arraySize` is a multiple of 6, and a `"texture3D"` image's is 1. Each file measures its mip's size, `max(1, width >> m)` by `max(1, height >> m)` for mip `m`; a `"texture1D"` image's files are 1 pixel high, and a cube image's are square. `mipLevels` is at most the length of the image's full mip chain.
- **Values.** Each quaternion is a unit quaternion: its squared length is within `8 * FLT_EPSILON`, about `9.5e-7`, of 1, which takes about 7 significant digits in each component. The build stores it as written. Bounds have `min <= max` on every axis. A world's `defaultSkybox` is one of its `skyboxes`.
- **Imports.** Each `file` is an FBX file the build can read. Each name in `clips` names a clip in the file. Each clip of the file that the import builds animates at least one named node, and within it, at most one animation stack animates each property of a node. Each key of `rename` and `replace` names content of its kind in the file, and each key of `edits` names a node the import builds, so a misspelled key is reported. An import with `nodes` false has no `parent`, `edits`, or `rename` of `nodes`. Each built name follows the rules of [Names and References](#names-and-references) and is unique within the bundle. Each image the import builds has an encoding CanvasPkg stores. A skinned mesh's bones are nodes of the file.
- **Hierarchy.** No bundle places itself, directly or through the bundles it places; a cycle through another package is checked when the build has a project. Every other rule of the [package format](../CanvasPkg/README.md) holds for the built package.

## Future Directions

Directions the current design leaves room for, by area. This section is not part of the spec, and none are committed plans.

### Behaviors

What a package source will need for designers to author [behaviors](../../docs/Behaviors.md), gathered from a content maker's review, following the increments in [CanvasPkg](../CanvasPkg/README.md#behaviors). Each goal moves into the spec as it is designed.

**Authoring.**

- **Bindings in bundle files.** A bundle will list its bindings, each with a type name, parameter values by name, and an `enabled` flag, with parameters left out taking their defaults.
- **Overrides in placements.** A placement will carry overrides of its nested instance's binding values, written by binding type and parameter name.
- **Wiring by name.** A reference to a binding in another placement will be written as the placement's name and the binding's type, so that a designer wires a lever to a door by naming the door's placement.
- **Connections.** A world will list [event](../../docs/Events.md) connections: the source, as a placement and a binding or a UI graph node, the event type, and the target placement, binding, and action.
- **One binding of a type per placement**, as guidance, so that a reference by type is never ambiguous; a later step may name bindings.

**Schema files.**

- **One file per type**, generated from code for types the game carries out, and written by hand for data-only types, so that designers add data-only types and schema changes rarely conflict.
- **A flag for types carried by code**, so that content using a new type builds and runs, with a warning, before its code lands, and a release build fails while any such type has no factory.
- **Editor metadata**: a display name and description for each parameter and enum value, a range and step, units, a category, an advanced flag, and the asset type an `AssetPath` takes.
- **Type rules**: one binding of a type per host, and types a type requires, such as `Lockable` requiring `Door`.
- **Renames**: aliases that map a former parameter name to its current one.
- **Colors** written as sRGB, which the build converts to the linear values a `Color` parameter holds.

**Validation.** The build will check each binding against its type's schema, and each failure will name the package source file and location. A behavior's runtime failure will name its world, placement path, bundle, and binding type.

**Iteration.** Changing a parameter value while the game runs, so that a designer tunes a door's speed without restarting, is a goal that needs a runtime path in the Behaviors spec.
