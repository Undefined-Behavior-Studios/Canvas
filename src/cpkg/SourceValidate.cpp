//================================================================================================
// SourceValidate - the build's Validate stage, and asset path resolution
//================================================================================================

#include "Project.h"
#include "Stages.h"

namespace CpkgTool
{

using Canvas::AssetType;

namespace
{

// text in double quotes, for a diagnostic.
std::string Quoted(std::string_view text)
{
    return "\"" + std::string(text) + "\"";
}

// The asset type with its article, such as "an image", for a diagnostic.
const char *AssetTypeNoun(AssetType type)
{
    switch (type)
    {
    case AssetType::Image: return "an image";
    case AssetType::Skybox: return "a skybox";
    case AssetType::Material: return "a material";
    case AssetType::MeshData: return "a mesh";
    case AssetType::Animation: return "an animation";
    default: return "an asset";
    }
}

// What a model entry of table is, with its article, such as "a node", for a diagnostic.
const char *EntryNoun(ModelTable table)
{
    switch (table)
    {
    case ModelTable::Nodes: return "a node";
    case ModelTable::Placements: return "a placement";
    case ModelTable::MeshFields: return "a mesh field";
    case ModelTable::Clips: return "a clip";
    default: return "an entry";
    }
}

// The property's name as the package source writes it, such as "rotation".
const char *PropertyName(Canvas::CpkgAnimationProperty property)
{
    switch (property)
    {
    case Canvas::CpkgAnimationProperty::Translation: return "translation";
    case Canvas::CpkgAnimationProperty::Rotation: return "rotation";
    case Canvas::CpkgAnimationProperty::Scale: return "scale";
    }
    return "";
}

// The shape an image reference requires.
enum class ImageShape
{
    Any,
    Texture2D,      // a Texture2D image with one array slice, for a material's textures
    Cube,           // a Cube image with 6 array slices, for a skybox
};

// The asset named name in assets, or null. Sets *pIndex to its index when found.
template <class T>
const SourceNamed<T> *FindNamed(const std::vector<SourceNamed<T>> &assets, std::string_view name, size_t *pIndex)
{
    for (size_t i = 0; i < assets.size(); ++i)
    {
        if (assets[i].Name.Text == name)
        {
            *pIndex = i;
            return &assets[i];
        }
    }
    return nullptr;
}

// count followed by the noun in the form count calls for, such as "1 vertex" or "3 vertices".
// plural defaults to singular followed by "s".
std::string Plural(size_t count, std::string_view singular, std::string_view plural = {})
{
    const std::string many = plural.empty() ? std::string(singular) + "s" : std::string(plural);
    return std::to_string(count) + " " + (count == 1 ? std::string(singular) : many);
}

// Checks one package source and reports its findings in document order.
class CValidator
{
public:
    CValidator(const SourcePackage &package, CProjectLookup *pProject) :
        m_Package(package),
        m_Lookup(package),
        m_pProject(pProject)
    {
    }

    bool Run(CDiagnostics &diagnostics)
    {
        CheckBundleNames();
        for (const SourceBundle &bundle : m_Package.Bundles)
            m_Layouts.emplace_back(bundle);
        for (const CBundleLayout &layout : m_Layouts)
            m_Placed.push_back(PlacedBundles(layout));
        for (size_t i = 0; i < m_Package.Bundles.size(); ++i)
            CheckBundle(i);

        std::stable_sort(m_Findings.begin(), m_Findings.end(), [](const Finding &a, const Finding &b)
        {
            return a.Where.File != b.Where.File ? a.Where.File < b.Where.File : a.Where.Offset < b.Where.Offset;
        });
        bool valid = true;
        for (const Finding &finding : m_Findings)
        {
            ReportAt(diagnostics, m_Package, finding.Level, finding.Where, finding.Message);
            valid = valid && finding.Level != Severity::Error;
        }
        return valid;
    }

private:
    struct Finding
    {
        Severity Level = Severity::Error;
        SourceLocation Where;
        std::string Message;
    };

    // Records an error at where, to report in document order when Run finishes.
    void Error(const SourceLocation &where, std::string message)
    {
        m_Findings.push_back({ Severity::Error, where, std::move(message) });
    }

    void Warning(const SourceLocation &where, std::string message)
    {
        m_Findings.push_back({ Severity::Warning, where, std::move(message) });
    }

    //--------------------------------------------------------------------------------------------
    // Names

    // Every bundle of the package has its own name; a later use of a name is reported.
    void CheckBundleNames()
    {
        std::vector<std::string_view> names;
        for (const SourceBundle &bundle : m_Package.Bundles)
        {
            if (std::find(names.begin(), names.end(), bundle.Name.Text) != names.end())
                Error(bundle.Name.Where, "the package already has a bundle named " + Quoted(bundle.Name.Text));
            else
                names.push_back(bundle.Name.Text);
        }
    }

    // Every named asset of a bundle shares one namespace; a later use of a name is reported.
    void CheckAssetNames(const SourceBundle &bundle, const CBundleLayout &layout)
    {
        std::vector<const SourceString *> names;
        auto add = [&](const auto &assets)
        {
            for (const auto &asset : assets)
                names.push_back(&asset.Name);
        };
        add(bundle.Images);
        add(bundle.Materials);
        add(bundle.Meshes);
        add(bundle.Animations);
        add(bundle.Skyboxes);
        for (const std::vector<ModelEntry> &table : layout.GetTables())
        {
            for (const ModelEntry &entry : table)
            {
                if (entry.pName)
                    names.push_back(entry.pName);
            }
        }

        std::stable_sort(names.begin(), names.end(), [](const SourceString *pA, const SourceString *pB)
        {
            return pA->Where.Offset < pB->Where.Offset;
        });
        for (size_t i = 0; i < names.size(); ++i)
        {
            for (size_t j = 0; j < i; ++j)
            {
                if (names[j]->Text == names[i]->Text)
                {
                    Error(names[i]->Where, "the bundle already uses the name " + Quoted(names[i]->Text));
                    break;
                }
            }
        }
    }

    //--------------------------------------------------------------------------------------------
    // References

    // Checks that path, written in bundle, resolves to an asset of type, and for an image, of
    // shape. Returns what it resolves to.
    AssetTarget CheckAssetPath(const SourceBundle &bundle, const SourceString &path, AssetType type, ImageShape shape = ImageShape::Any)
    {
        const AssetTarget target = m_Lookup.ResolveAssetPath(bundle, path.Text);
        switch (target.State)
        {
        case AssetTarget::Kind::NotFound:
        {
            const std::vector<std::string_view> names = PathNames(path.Text);
            if (!target.pBundle)
                Error(path.Where, "the package has no bundle " + Quoted(names[names.size() - 2]));
            else if (target.pBundle == &bundle)
                Error(path.Where, "the bundle has no asset " + Quoted(names.back()));
            else
                Error(path.Where, "the bundle " + Quoted(target.pBundle->Name.Text) + " has no asset " + Quoted(names.back()));
            break;
        }

        case AssetTarget::Kind::OtherPackage:
            if (m_pProject)
                CheckOtherAssetPath(path, type);
            break;

        case AssetTarget::Kind::Asset:
            if (target.Type != type)
            {
                Error(path.Where, Quoted(path.Text) + " is " + AssetTypeNoun(target.Type) + ", not " + AssetTypeNoun(type));
                return { AssetTarget::Kind::NotFound, target.pBundle };
            }
            if (type == AssetType::Image && !HasShape(target.pBundle->Images[target.Index].Value, shape))
            {
                Error(path.Where, Quoted(path.Text) + (shape == ImageShape::Cube
                    ? " is not a cube image with 6 array slices" : " is not a 2D image with one array slice"));
            }
            break;

        default:
            break;
        }
        return target;
    }

    // Checks an asset path into another package against the project.
    void CheckOtherAssetPath(const SourceString &path, AssetType type)
    {
        const std::vector<std::string_view> names = PathNames(path.Text);
        const ProjectTarget target = m_pProject->FindAsset(names[0], names[1], names[2], type);
        switch (target.State)
        {
        case ProjectTarget::Kind::NoAsset:
            Error(path.Where, "the bundle " + Quoted(std::string(names[0]) + "/" + std::string(names[1])) + " has no asset " + Quoted(names[2]));
            break;
        case ProjectTarget::Kind::OtherType:
            Error(path.Where, Quoted(path.Text) + " is " + AssetTypeNoun(target.Type) + ", not " + AssetTypeNoun(type));
            break;
        default:
            CheckOtherPackage(path, names, target);
            break;
        }
    }

    // Reports what the package and bundle of a path into another package decide.
    void CheckOtherPackage(const SourceString &path, const std::vector<std::string_view> &names, const ProjectTarget &target)
    {
        switch (target.State)
        {
        case ProjectTarget::Kind::NoPackage:
            Error(path.Where, "the project has no package " + Quoted(names[0]));
            break;
        case ProjectTarget::Kind::Unreadable:
            if (std::find(m_Unreadable.begin(), m_Unreadable.end(), target.Package) == m_Unreadable.end())
            {
                m_Unreadable.push_back(target.Package);
                Error(path.Where, "the package " + Quoted(target.Package) + " cannot be read, so paths into it are not checked");
            }
            break;
        case ProjectTarget::Kind::NoBundle:
            Error(path.Where, "the package " + Quoted(names[0]) + " has no bundle " + Quoted(names[1]));
            break;
        case ProjectTarget::Kind::WorldBundle:
            Error(path.Where, Quoted(path.Text) + " is a world bundle, which a bundle path cannot name");
            break;
        default:
            break;
        }
    }

    // Whether image has the shape the reference requires.
    static bool HasShape(const SourceImage &image, ImageShape shape)
    {
        using Canvas::CpkgImageDimension;
        switch (shape)
        {
        case ImageShape::Texture2D:
            return image.Dimension == CpkgImageDimension::Texture2D && image.ArraySize == 1;
        case ImageShape::Cube:
            return image.Dimension == CpkgImageDimension::Cube && image.ArraySize == 6;
        default:
            return true;
        }
    }

    // The quaternion whose x, y, z and w are at pValues.
    static Canvas::Math::FloatQuaternion Quaternion(const float *pValues)
    {
        return Canvas::Math::FloatQuaternion(pValues[0], pValues[1], pValues[2], pValues[3]);
    }

    static std::string Number(float value)
    {
        char text[32];
        std::snprintf(text, sizeof(text), "%g", double(value));
        return text;
    }

    void CheckRotation(const SourceRotation &rotation)
    {
        const Canvas::Math::FloatQuaternion &q = rotation.Quaternion;
        if (!q.IsNormalized())
            Error(rotation.Where, "expected a unit quaternion; its squared length is " + Number(Canvas::Math::DotProduct(q, q)));
    }

    void CheckTransform(const SourceTransform &transform)
    {
        if (transform.Rotation)
            CheckRotation(*transform.Rotation);
    }

    //--------------------------------------------------------------------------------------------
    // Assets

    void CheckBundle(size_t bundleIndex)
    {
        const SourceBundle &bundle = m_Package.Bundles[bundleIndex];
        const CBundleLayout &layout = m_Layouts[bundleIndex];
        CheckAssetNames(bundle, layout);
        for (const auto &image : bundle.Images)
            CheckImage(image.Value);
        for (const auto &material : bundle.Materials)
            CheckMaterial(bundle, material.Value);
        for (const auto &mesh : bundle.Meshes)
            CheckMesh(bundle, mesh.Value);
        for (const auto &animation : bundle.Animations)
            CheckAnimation(animation.Value);
        for (const auto &skybox : bundle.Skyboxes)
            CheckSkybox(bundle, skybox.Value);
        CheckModel(bundleIndex, layout);
        if (bundle.World)
            CheckWorld(bundle, *bundle.World);
    }

    static std::string Size(uint32_t width, uint32_t height)
    {
        return std::to_string(width) + "x" + std::to_string(height);
    }

    // Checks an image's number of files, its shape, and each file's encoding and size, from the
    // headers Expand read.
    void CheckImage(const SourceImage &image)
    {
        using Canvas::CpkgImageDimension;
        if (image.Files.empty() || image.Headers.size() != image.Files.size())
            return;

        const bool volume = image.Dimension == CpkgImageDimension::Texture3D;
        const uint64_t count = image.Files.size();
        uint32_t depth = 1;
        if (volume)
        {
            const std::optional<uint32_t> found = Texture3DDepth(count, image.MipLevels);
            if (!found)
            {
                Error(image.Where, std::to_string(count) + " files fit no depth of a 3D image of " + Plural(image.MipLevels, "mip level")
                    + ", whose mip m holds max(1, depth >> m) files");
                return;
            }
            depth = *found;
            if (image.ArraySize != 1)
                Error(image.Where, "expected an arraySize of 1 for a 3D image; found " + std::to_string(image.ArraySize));
        }
        else
        {
            const uint64_t expected = uint64_t(image.ArraySize) * image.MipLevels;
            if (count != expected)
            {
                Error(image.Where, "expected " + Plural(expected, "file") + ", for " + Plural(image.ArraySize, "array slice") + " of "
                    + Plural(image.MipLevels, "mip level") + "; found " + std::to_string(count));
                return;
            }
            if (image.Dimension == CpkgImageDimension::Cube && image.ArraySize % 6 != 0)
                Error(image.Where, "expected an arraySize that is a multiple of 6 for a cube image; found " + std::to_string(image.ArraySize));
        }

        const ImageHeader &first = image.Headers[0];
        const uint32_t width = first.Width;
        const uint32_t height = first.Height;
        if (image.Dimension == CpkgImageDimension::Texture1D && height != 1)
            Error(image.Files[0].Where, "expected a file 1 pixel high for a 1D image; the file is " + Size(width, height) + ": " + Quoted(image.Files[0].Written));
        if (image.Dimension == CpkgImageDimension::Cube && width != height)
            Error(image.Files[0].Where, "expected a square file for a cube image; the file is " + Size(width, height) + ": " + Quoted(image.Files[0].Written));

        uint32_t largest = std::max({ width, height, depth });
        uint32_t fullChain = 1;
        while (largest >>= 1)
            ++fullChain;
        if (image.MipLevels > fullChain)
        {
            Error(image.Where, "expected at most " + Plural(fullChain, "mip level") + ", the full mip chain of a " + Size(width, height)
                + (volume ? "x" + std::to_string(depth) : "") + " image; found " + std::to_string(image.MipLevels));
            return;
        }

        // A 3D image's files are mip 0's depth slices, then mip 1's; the others' are each array
        // slice's mips in turn.
        uint32_t mip = 0;
        uint32_t remaining = std::max(1u, depth);
        for (size_t i = 0; i < image.Files.size(); ++i)
        {
            if (volume)
            {
                if (remaining == 0)
                    remaining = std::max(1u, depth >> ++mip);
                --remaining;
            }
            else
            {
                mip = uint32_t(i % image.MipLevels);
            }

            const SourceFileRef &file = image.Files[i];
            const ImageHeader &header = image.Headers[i];
            if (header.Encoding != first.Encoding)
            {
                Error(file.Where, std::string("expected a ") + ImageEncodingName(first.Encoding) + " image, the encoding of the image's first file; the file is a "
                    + ImageEncodingName(header.Encoding) + " image: " + Quoted(file.Written));
                continue;
            }
            const uint32_t mipWidth = std::max(1u, width >> mip);
            const uint32_t mipHeight = std::max(1u, height >> mip);
            if (i > 0 && (header.Width != mipWidth || header.Height != mipHeight))
            {
                Error(file.Where, "expected " + Size(mipWidth, mipHeight) + ", the size of mip " + std::to_string(mip) + "; the file is "
                    + Size(header.Width, header.Height) + ": " + Quoted(file.Written));
            }
        }
    }

    void CheckMaterial(const SourceBundle &bundle, const SourceMaterial &material)
    {
        for (const std::optional<SourceString> &texture : material.Textures)
        {
            if (texture)
                CheckAssetPath(bundle, *texture, AssetType::Image, ImageShape::Texture2D);
        }
        if (material.Displacement)
            CheckAssetPath(bundle, material.Displacement->Map, AssetType::Image, ImageShape::Texture2D);
    }

    // A vertex stream, of components values per vertex, has one entry per vertex.
    template <class T>
    void CheckStreamCount(const std::optional<SourceArray<T>> &stream, size_t components, size_t vertexCount)
    {
        if (stream && stream->Values.size() / components != vertexCount)
        {
            Error(stream->Where, "expected " + Plural(vertexCount, "vertex", "vertices") + ", as \"positions\" holds; found "
                + std::to_string(stream->Values.size() / components));
        }
    }

    void CheckMesh(const SourceBundle &bundle, const SourceMesh &mesh)
    {
        const bool skinned = !mesh.Bones.empty();

        for (const SourceMeshGroup &group : mesh.Groups)
        {
            if (group.Material)
                CheckAssetPath(bundle, *group.Material, AssetType::Material);

            const size_t vertexCount = group.Positions.Values.size() / 3;
            if (vertexCount == 0)
                Error(group.Positions.Where, "expected at least one vertex");
            if (!group.Normals)
                Error(group.Where, "a group needs \"normals\"");
            if (!group.UV0 && mesh.Topology == Canvas::CpkgPrimitiveTopology::PatchList4CP)
                Error(group.Where, "a group of a \"patchList4CP\" mesh needs \"uv0\"");
            if (skinned && !(group.BoneIndices && group.BoneWeights))
                Error(group.Where, "a group of a mesh with \"bones\" needs \"boneIndices\" and \"boneWeights\"");
            if (!skinned && (group.BoneIndices || group.BoneWeights))
                Error(group.Where, "a group with \"boneIndices\" or \"boneWeights\" needs its mesh to have \"bones\"");

            CheckStreamCount(group.Normals, 3, vertexCount);
            CheckStreamCount(group.UV0, 2, vertexCount);
            CheckStreamCount(group.Tangents, 4, vertexCount);
            CheckStreamCount(group.BoneIndices, 4, vertexCount);
            CheckStreamCount(group.BoneWeights, 4, vertexCount);
            if (group.BoneWeights)
                CheckBoneWeights(*group.BoneWeights);
            if (skinned && group.BoneIndices && group.BoneWeights)
                CheckBoneIndices(*group.BoneIndices, *group.BoneWeights, mesh.Bones.size());
            CheckIndices(mesh, group, vertexCount);
        }
        CheckBones(mesh);

        if (mesh.BoundsForm == SourceBoundsForm::Declared)
            CheckBounds(mesh.Bounds);
    }

    // A group's primitives are whole runs of its indices, or of its vertices without indices, and
    // each of its indices, of which it has at least one, names a vertex of the group.
    void CheckIndices(const SourceMesh &mesh, const SourceMeshGroup &group, size_t vertexCount)
    {
        const bool patches = mesh.Topology == Canvas::CpkgPrimitiveTopology::PatchList4CP;
        const size_t run = patches ? 4 : 3;
        const std::string primitives = patches ? "patches" : "triangles";
        if (group.Indices)
        {
            const std::vector<uint32_t> &indices = group.Indices->Values;
            if (indices.empty())
                Error(group.Indices->Where, "expected at least one index");
            else if (indices.size() % run != 0)
            {
                Error(group.Indices->Where, "expected whole " + primitives + " of " + std::to_string(run)
                    + " indices; found " + Plural(indices.size(), "index", "indices"));
            }
            for (size_t i = 0; i < indices.size(); ++i)
            {
                if (indices[i] >= vertexCount)
                {
                    Error(group.Indices->Where, "index " + std::to_string(i) + " names vertex " + std::to_string(indices[i])
                        + ", and the group has " + Plural(vertexCount, "vertex", "vertices"));
                    break;
                }
            }
        }
        else if (vertexCount % run != 0)
        {
            Error(group.Positions.Where, "expected whole " + primitives + " of " + std::to_string(run)
                + " vertices, or \"indices\"; found " + Plural(vertexCount, "vertex", "vertices"));
        }
    }

    // Reports the first vertex whose bone weights are not each at least 0, with a sum of at most 1
    // within 8 * FLT_EPSILON.
    void CheckBoneWeights(const SourceArray<float> &weights)
    {
        for (size_t vertex = 0; vertex < weights.Values.size() / 4; ++vertex)
        {
            const float *pWeights = &weights.Values[vertex * 4];
            const bool negative = !(pWeights[0] >= 0.0f && pWeights[1] >= 0.0f && pWeights[2] >= 0.0f && pWeights[3] >= 0.0f);
            const float sum = pWeights[0] + pWeights[1] + pWeights[2] + pWeights[3];
            if (negative || !(sum <= 1.0f + 8.0f * FLT_EPSILON))
            {
                Error(weights.Where, "expected bone weights of at least 0 with a sum of at most 1; vertex " + std::to_string(vertex)
                    + (negative ? " has a negative weight" : "'s weights sum to " + Number(sum)));
                return;
            }
        }
    }

    void CheckBounds(const SourceBounds &bounds)
    {
        for (int axis = 0; axis < 3; ++axis)
        {
            if (!(bounds.Min[axis] <= bounds.Max[axis]))
            {
                Error(bounds.Where, "expected \"min\" <= \"max\" on every axis");
                return;
            }
        }
    }

    // Reports a repeated bone name, and bind poses that are not one per bone.
    void CheckBones(const SourceMesh &mesh)
    {
        for (size_t i = 0; i < mesh.Bones.size(); ++i)
        {
            const SourceString &bone = mesh.Bones[i];
            const auto same = [&](const SourceString &other) { return other.Text == bone.Text; };
            if (std::any_of(mesh.Bones.begin(), mesh.Bones.begin() + i, same))
                Error(bone.Where, "the mesh already has a bone named " + Quoted(bone.Text));
        }

        if (mesh.BindPoses.size() != mesh.Bones.size())
        {
            Error(mesh.BindPosesWhere, "expected " + Plural(mesh.Bones.size(), "bind pose") + ", one per bone; found "
                + std::to_string(mesh.BindPoses.size()));
        }
        for (const SourceTransform &pose : mesh.BindPoses)
        {
            if (pose.Rotation)
                CheckRotation(*pose.Rotation);
        }
    }

    // Reports the first influence with a nonzero weight whose bone index is not less than
    // boneCount.
    void CheckBoneIndices(const SourceArray<uint32_t> &indices, const SourceArray<float> &weights, size_t boneCount)
    {
        const size_t count = std::min(indices.Values.size(), weights.Values.size());
        for (size_t i = 0; i < count; ++i)
        {
            if (weights.Values[i] != 0.0f && indices.Values[i] >= boneCount)
            {
                Error(indices.Where, "expected the bone index of each weighted influence to be less than the mesh's "
                    + Plural(boneCount, "bone") + "; vertex " + std::to_string(i / 4) + " uses bone " + std::to_string(indices.Values[i]));
                return;
            }
        }
    }

    // Checks a track's keys.
    void CheckTrack(const SourceTrack &track)
    {
        const size_t components = track.Property == Canvas::CpkgAnimationProperty::Rotation ? 4 : 3;
        const std::vector<float> &times = track.Times.Values;
        const size_t keys = times.size();
        if (keys == 0)
            Error(track.Times.Where, "expected at least one key");
        for (size_t i = 1; i < keys; ++i)
        {
            if (times[i] < times[i - 1])
            {
                Error(track.Times.Where, "expected nondecreasing times; key " + std::to_string(i) + " is earlier than key " + std::to_string(i - 1));
                break;
            }
        }

        const std::vector<float> &values = track.Values.Values;
        if (values.size() != keys * components)
        {
            Error(track.Values.Where, "expected " + Plural(keys * components, "number") + ", " + std::to_string(components) + " for each of "
                + Plural(keys, "key") + "; found " + std::to_string(values.size()));
        }
        else if (components == 4)
        {
            for (size_t i = 0; i < keys; ++i)
            {
                const Canvas::Math::FloatQuaternion q = Quaternion(&values[i * 4]);
                if (!q.IsNormalized())
                {
                    Error(track.Values.Where, "expected unit quaternions; key " + std::to_string(i) + " has squared length "
                        + Number(Canvas::Math::DotProduct(q, q)));
                    break;
                }
            }
        }

        if (track.InterpolationPerKey && track.Interpolations.size() != keys)
        {
            Error(track.InterpolationWhere, "expected " + Plural(keys, "interpolation") + ", one per key; found "
                + std::to_string(track.Interpolations.size()));
        }

        const bool cubic = std::find(track.Interpolations.begin(), track.Interpolations.end(), Canvas::CpkgInterpolation::Cubic)
            != track.Interpolations.end();
        if (cubic && !track.Tangents)
        {
            Error(track.Where, "a track with a \"cubic\" key needs \"tangents\"");
        }
        else if (track.Tangents)
        {
            const size_t found = track.Tangents->Values.size();
            if (!cubic && found != 0)
                Error(track.Tangents->Where, "expected no tangents, since no key is \"cubic\"; found " + std::to_string(found));
            else if (cubic && found != 2 * keys * components)
            {
                Error(track.Tangents->Where, "expected " + Plural(2 * keys * components, "number") + ", two tangents of "
                    + std::to_string(components) + " for each of " + Plural(keys, "key") + "; found " + std::to_string(found));
            }
        }
    }

    void CheckAnimation(const SourceAnimation &animation)
    {
        for (size_t i = 0; i < animation.Tracks.size(); ++i)
        {
            const SourceTrack &track = animation.Tracks[i];
            CheckTrack(track);
            for (size_t j = 0; j < i; ++j)
            {
                if (animation.Tracks[j].Node.Text == track.Node.Text && animation.Tracks[j].Property == track.Property)
                {
                    Error(track.Node.Where, std::string("the animation already has a \"") + PropertyName(track.Property)
                        + "\" track for " + Quoted(track.Node.Text));
                    break;
                }
            }
        }
    }

    void CheckSkybox(const SourceBundle &bundle, const SourceSkybox &skybox)
    {
        CheckAssetPath(bundle, skybox.Image, AssetType::Image, ImageShape::Cube);
        if (skybox.Orientation)
            CheckRotation(*skybox.Orientation);
    }

    //--------------------------------------------------------------------------------------------
    // Bundle structure

    void CheckModel(size_t bundleIndex, const CBundleLayout &layout)
    {
        const SourceBundle &bundle = m_Package.Bundles[bundleIndex];
        for (const ModelEntry &node : layout.GetTable(ModelTable::Nodes))
            CheckTransform(std::get<const SourceNode *>(node.pSource)->Transform);
        for (const ModelEntry &placement : layout.GetTable(ModelTable::Placements))
            CheckPlacement(bundleIndex, layout, placement);
        for (const ModelEntry &instance : layout.GetTable(ModelTable::MeshInstances))
            CheckMeshInstance(bundle, layout, *std::get<const SourceMeshInstance *>(instance.pSource));
        for (const ModelEntry &entry : layout.GetTable(ModelTable::MeshFields))
        {
            const SourceMeshField &field = *std::get<const SourceMeshField *>(entry.pSource);
            CheckAssetPath(bundle, field.Mesh, AssetType::MeshData);
            for (const SourceTransform &transform : field.Transforms)
                CheckTransform(transform);
        }
        for (const ModelEntry &clip : layout.GetTable(ModelTable::Clips))
            CheckClip(bundleIndex, layout, *std::get<const SourceClip *>(clip.pSource));
    }

    // Checks that a bundle path names a bundle other than a world bundle. Returns the bundle when
    // it is in this package and passes, or null.
    const SourceBundle *CheckBundlePath(const SourceString &path)
    {
        bool otherPackage = false;
        const SourceBundle *pBundle = m_Lookup.ResolveBundlePath(path.Text, &otherPackage);
        if (otherPackage)
        {
            if (m_pProject)
            {
                const std::vector<std::string_view> names = PathNames(path.Text);
                CheckOtherPackage(path, names, m_pProject->FindBundle(names[0], names[1]));
            }
            return nullptr;
        }
        if (!pBundle)
        {
            Error(path.Where, "the package has no bundle " + Quoted(PathNames(path.Text).back()));
            return nullptr;
        }
        if (pBundle->World)
        {
            Error(path.Where, Quoted(path.Text) + " is a world bundle, which a bundle path cannot name");
            return nullptr;
        }
        return pBundle;
    }

    void CheckPlacement(size_t bundleIndex, const CBundleLayout &layout, const ModelEntry &entry)
    {
        const SourcePlacement &placement = *std::get<const SourcePlacement *>(entry.pSource);
        CheckTransform(placement.Transform);
        if (placement.Node)
            CheckTargetNode(*std::get<const SourcePlacement *>(layout.GetEntry(ModelTable::Placements, entry.Reference).pSource), *placement.Node);
        const SourceBundle *pPlaced = CheckBundlePath(placement.Bundle);
        if (!pPlaced)
            return;
        const size_t placedIndex = size_t(pPlaced - m_Package.Bundles.data());
        if (placedIndex == bundleIndex)
            Error(placement.Bundle.Where, "the bundle places itself");
        else if (Places(placedIndex, bundleIndex))
            Error(placement.Bundle.Where, Quoted(placement.Bundle.Text) + " places this bundle, directly or through the bundles it places");
    }

    // Each name of path, a nested node path within the nested instance of placement, but the last
    // names a placement of the bundle reached so far, and the last names a node of the last
    // bundle reached. The loader checks the names past a bundle in another package.
    void CheckTargetNode(const SourcePlacement &placement, const SourceString &path)
    {
        const std::vector<std::string_view> names = PathNames(path.Text);
        const SourcePlacement *pAt = &placement;
        for (size_t i = 0; i < names.size(); ++i)
        {
            bool otherPackage = false;
            const SourceBundle *pBundle = m_Lookup.ResolveBundlePath(pAt->Bundle.Text, &otherPackage);
            if (!pBundle || pBundle->World)
                return;     // in another package, or reported at the placement's bundle
            const CBundleLayout &layout = m_Layouts[size_t(pBundle - m_Package.Bundles.data())];
            const bool last = i + 1 == names.size();
            const ModelTable expected = last ? ModelTable::Nodes : ModelTable::Placements;
            const std::string name = Quoted(std::string(names[i]));
            const ModelEntry *pNamed = layout.FindNamed(names[i]);
            if (!pNamed)
            {
                Error(path.Where, "the bundle " + Quoted(pBundle->Name.Text) + " has no " + (last ? "node " : "placement ") + name);
                return;
            }
            if (pNamed->Table != expected)
            {
                Error(path.Where, name + " of the bundle " + Quoted(pBundle->Name.Text) + " is " + EntryNoun(pNamed->Table)
                    + ", not " + EntryNoun(expected));
                return;
            }
            if (!last)
                pAt = std::get<const SourcePlacement *>(pNamed->pSource);
        }
    }

    void CheckMeshInstance(const SourceBundle &bundle, const CBundleLayout &layout, const SourceMeshInstance &instance)
    {
        // The bones of a mesh in this package each name a node of the bundle; the loader checks
        // those of a mesh in another package.
        const AssetTarget mesh = CheckAssetPath(bundle, instance.Mesh, AssetType::MeshData);
        for (const std::optional<SourceString> &material : instance.Materials)
        {
            if (material)
                CheckAssetPath(bundle, *material, AssetType::Material);
        }
        if (mesh.State != AssetTarget::Kind::Asset)
            return;
        const SourceMesh &source = mesh.pBundle->Meshes[mesh.Index].Value;
        for (const SourceString &bone : source.Bones)
            CheckBoundNode(layout, bone, instance.Mesh.Where, true);

        // At most one material per group of a mesh in this package; the loader checks those of
        // a mesh in another package
        if (instance.Materials.size() > source.Groups.size())
        {
            Error(instance.MaterialsWhere, "expected at most " + Plural(source.Groups.size(), "material", "materials")
                + ", one per group of the mesh; found " + std::to_string(instance.Materials.size()));
        }
    }

    // The node of the bundle named by name, a bone of a mesh, or else the node of an
    // animation's track, or null after reporting at where, the reference to that asset. An
    // animation's node that names nothing of the bundle is a warning: the clip leaves out its
    // tracks.
    const ModelEntry *CheckBoundNode(const CBundleLayout &layout, const SourceString &name, const SourceLocation &where, bool bone)
    {
        const ModelEntry *pNamed = layout.FindNamed(name.Text);
        if (pNamed && pNamed->Table == ModelTable::Nodes)
            return pNamed;
        const std::string named = std::string(bone ? "the mesh's bone " : "the animation's node ") + Quoted(name.Text);
        if (!pNamed && bone)
            Error(where, named + " names no node of the bundle");
        else if (!pNamed)
            Warning(where, named + " names no node of the bundle; the clip leaves out its tracks");
        else
            Error(where, named + " names " + EntryNoun(pNamed->Table) + ", not a node");
        return nullptr;
    }

    void CheckClip(size_t bundleIndex, const CBundleLayout &layout, const SourceClip &clip)
    {
        // The tracks of an animation in this package each animate a movable node of the bundle;
        // the loader checks those of an animation in another package.
        const AssetTarget animation = CheckAssetPath(m_Package.Bundles[bundleIndex], clip.Animation, AssetType::Animation);
        if (animation.State != AssetTarget::Kind::Asset)
            return;
        std::unordered_set<std::string_view> checked;     // node names, each reported once
        for (const SourceTrack &track : animation.pBundle->Animations[animation.Index].Value.Tracks)
        {
            if (!checked.insert(track.Node.Text).second)
                continue;
            const ModelEntry *pNode = CheckBoundNode(layout, track.Node, clip.Animation.Where, false);
            if (pNode && !IsMovable(bundleIndex, pNode->Index))
                Error(clip.Animation.Where, "the animation animates " + Quoted(track.Node.Text) + ", whose effective mobility is not \"movable\"");
        }
    }

    // Whether the node at index node of the bundle has an effective mobility of Movable. A
    // root node's instance counts as Static.
    bool IsMovable(size_t bundleIndex, int32_t node) const
    {
        const CBundleLayout &layout = m_Layouts[bundleIndex];
        for (int32_t at = node; at != -1; at = layout.GetEntry(ModelTable::Nodes, at).Reference)
        {
            if (std::get<const SourceNode *>(layout.GetEntry(ModelTable::Nodes, at).pSource)->Mobility == Canvas::CpkgMobility::Movable)
                return true;
        }
        return false;
    }

    void CheckWorld(const SourceBundle &bundle, const SourceWorld &world)
    {
        for (const SourceRegion &region : world.Regions)
        {
            CheckBundlePath(region.Region);
            CheckBounds(region.Bounds);
        }
        for (const SourceString &skybox : world.Skyboxes)
            CheckAssetPath(bundle, skybox, AssetType::Skybox);
        if (world.DefaultSkybox)
        {
            const std::string &name = world.DefaultSkybox->Text;
            if (std::none_of(world.Skyboxes.begin(), world.Skyboxes.end(), [&](const SourceString &skybox) { return skybox.Text == name; }))
                Error(world.DefaultSkybox->Where, Quoted(name) + " is not one of the world's \"skyboxes\"");
        }
    }

    //--------------------------------------------------------------------------------------------
    // Placement graph

    // The indices of the package's bundles that the bundle places, each once.
    std::vector<size_t> PlacedBundles(const CBundleLayout &layout) const
    {
        std::vector<size_t> placed;
        for (const ModelEntry &placement : layout.GetTable(ModelTable::Placements))
        {
            bool otherPackage = false;
            const SourceBundle *pPlaced = m_Lookup.ResolveBundlePath(std::get<const SourcePlacement *>(placement.pSource)->Bundle.Text, &otherPackage);
            if (!pPlaced)
                continue;
            const size_t index = size_t(pPlaced - m_Package.Bundles.data());
            if (std::find(placed.begin(), placed.end(), index) == placed.end())
                placed.push_back(index);
        }
        return placed;
    }

    // Whether bundle from places bundle to, directly or through the bundles it places.
    bool Places(size_t from, size_t to) const
    {
        std::vector<bool> visited(m_Package.Bundles.size(), false);
        std::vector<size_t> pending = { from };
        visited[from] = true;
        while (!pending.empty())
        {
            const size_t at = pending.back();
            pending.pop_back();
            for (size_t placed : m_Placed[at])
            {
                if (placed == to)
                    return true;
                if (!visited[placed])
                {
                    visited[placed] = true;
                    pending.push_back(placed);
                }
            }
        }
        return false;
    }

    const SourcePackage &m_Package;
    CPackageLookup m_Lookup;
    CProjectLookup *m_pProject;                 // null without a project
    std::vector<std::string> m_Unreadable;      // the project names of packages reported unreadable
    std::vector<CBundleLayout> m_Layouts;       // per bundle
    std::vector<std::vector<size_t>> m_Placed;  // per bundle, what PlacedBundles returns
    std::vector<Finding> m_Findings;
};

} // namespace

//------------------------------------------------------------------------------------------------
std::vector<std::string_view> PathNames(std::string_view path)
{
    std::vector<std::string_view> names;
    for (size_t start = 0;;)
    {
        const size_t end = path.find('/', start);
        names.push_back(path.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start));
        if (end == std::string_view::npos)
            return names;
        start = end + 1;
    }
}

AssetTarget CPackageLookup::ResolveAssetPath(const SourceBundle &from, std::string_view path) const
{
    const std::vector<std::string_view> names = PathNames(path);
    AssetTarget target;
    const SourceBundle *pBundle = &from;
    if (names.size() > 1)
    {
        if (names.size() == 3 && names[0] != m_Package.PackageName.Text)
        {
            target.State = AssetTarget::Kind::OtherPackage;
            return target;
        }
        pBundle = FindBundle(names[names.size() - 2]);
        if (!pBundle)
            return target;
    }

    const std::string_view name = names.back();
    target.pBundle = pBundle;
    target.State = AssetTarget::Kind::Asset;
    if (FindNamed(pBundle->Images, name, &target.Index))
        target.Type = AssetType::Image;
    else if (FindNamed(pBundle->Skyboxes, name, &target.Index))
        target.Type = AssetType::Skybox;
    else if (FindNamed(pBundle->Materials, name, &target.Index))
        target.Type = AssetType::Material;
    else if (FindNamed(pBundle->Meshes, name, &target.Index))
        target.Type = AssetType::MeshData;
    else if (FindNamed(pBundle->Animations, name, &target.Index))
        target.Type = AssetType::Animation;
    else
        target.State = AssetTarget::Kind::NotFound;
    return target;
}

const SourceBundle *CPackageLookup::ResolveBundlePath(std::string_view path, bool *pOtherPackage) const
{
    const std::vector<std::string_view> names = PathNames(path);
    *pOtherPackage = names.size() == 2 && names[0] != m_Package.PackageName.Text;
    return *pOtherPackage ? nullptr : FindBundle(names.back());
}

const SourceBundle *CPackageLookup::FindBundle(std::string_view name) const
{
    for (const SourceBundle &bundle : m_Package.Bundles)
    {
        if (bundle.Name.Text == name)
            return &bundle;
    }
    return nullptr;
}

bool ValidatePackageSource(const SourcePackage &package, CDiagnostics &diagnostics, CProjectLookup *pProject)
{
    return CValidator(package, pProject).Run(diagnostics);
}

} // namespace CpkgTool
