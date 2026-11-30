//================================================================================================
// PackageWrite - the build's Write stage: encodes each asset's payload and writes the package
//================================================================================================

#include "Stages.h"

namespace CpkgTool
{

using namespace Canvas;

namespace
{

// The transform; an omitted part keeps CpkgTransform's identity value.
CpkgTransform ToCpkgTransform(const SourceTransform &source)
{
    CpkgTransform transform;
    if (source.Scale)
        std::memcpy(transform.Scale, source.Scale->V, sizeof(transform.Scale));
    if (source.Rotation)
        std::memcpy(transform.Rotation, source.Rotation->Quaternion.V, sizeof(transform.Rotation));
    if (source.Translation)
        std::memcpy(transform.Translation, source.Translation->V, sizeof(transform.Translation));
    return transform;
}

// Copies values, whose size is a multiple of an element's, into elements of TElement.
template <class TElement, class T>
std::vector<TElement> Elements(const std::vector<T> &values)
{
    static_assert(sizeof(TElement) % sizeof(T) == 0);
    std::vector<TElement> elements(values.size() * sizeof(T) / sizeof(TElement));
    std::memcpy(elements.data(), values.data(), elements.size() * sizeof(TElement));
    return elements;
}

// Builds one payload, keeping the first failure.
template <class THeader>
class CEncoder
{
public:
    // Appends elements to the payload. Returns their span, or an empty span after a failure.
    template <class T>
    CpkgSpan<T> Append(std::span<const T> elements)
    {
        CpkgSpan<T> span;
        if (Succeeded(m_Result))
            m_Result = m_Builder.Append(elements, &span);
        return span;
    }

    template <class T>
    CpkgSpan<T> Append(const std::vector<T> &elements)
    {
        return Append(std::span<const T>(elements));
    }

    // Appends text's characters, without a terminator.
    CpkgSpan<char> AppendText(std::string_view text)
    {
        return Append(std::span<const char>(text.data(), text.size()));
    }

    // Sets the payload's header. Returns the first failure of this payload, if any.
    Canvas::CpkgResult Finish(const THeader &header)
    {
        if (Succeeded(m_Result))
            m_Result = m_Builder.SetHeader(header);
        return m_Result;
    }

    std::span<const std::byte> GetPayload() const { return m_Builder.GetPayload(); }

private:
    CCpkgPayloadBuilder<THeader> m_Builder;
    Canvas::CpkgResult m_Result = Canvas::CpkgResult::Success;
};

// Writes one validated package source to a .cpkg file.
class CPackageWriter
{
public:
    CPackageWriter(const SourcePackage &package, CDiagnostics &diagnostics) :
        m_Package(package),
        m_Diagnostics(diagnostics),
        m_Lookup(package)
    {
    }

    // Writes the package to a temporary file beside path, then replaces path with it, unless
    // path already holds the same bytes, which leaves path untouched. A failure leaves path as
    // it was.
    bool Write(const std::string &path)
    {
        CStagedFile file(PathOf(path));
        const std::string staged = Utf8Of(file.GetStagedPath());
        Canvas::CpkgResult result = m_Writer.Open(staged.c_str(), m_Package.PackageName.Text);
        for (const SourceBundle &bundle : m_Package.Bundles)
        {
            if (Failed(result))
                break;
            result = WriteBundle(bundle);
        }
        if (Succeeded(result))
            result = m_Writer.Close();

        if (Failed(result))
        {
            if (!m_InputFailed)
                m_Diagnostics.Report(Severity::Error, path, "cannot write the file");
            return false;
        }
        if (file.Commit() != FileResult::Success)
        {
            m_Diagnostics.Report(Severity::Error, path, "cannot replace the file");
            return false;
        }
        return true;
    }

private:
    // Finishes encoder's payload with header and appends it to the package as the asset name.
    template <class THeader>
    Canvas::CpkgResult Append(AssetType type, std::string_view name, CEncoder<THeader> &encoder, const THeader &header)
    {
        const Canvas::CpkgResult result = encoder.Finish(header);
        if (Failed(result))
            return result;
        return m_Writer.AppendAsset(type, name, CpkgCodec::None, encoder.GetPayload());
    }

    template <class THeader>
    Canvas::CpkgResult Append(AssetType type, const SourceString &name, CEncoder<THeader> &encoder, const THeader &header)
    {
        return Append(type, std::string_view(name.Text), encoder, header);
    }

    // Appends the bundle's assets in CanvasPkg's canonical order.
    Canvas::CpkgResult WriteBundle(const SourceBundle &bundle)
    {
        Canvas::CpkgResult result = m_Writer.BeginBundle(bundle.Name.Text);
        auto each = [&](const auto &assets, auto write)
        {
            for (const auto &asset : assets)
            {
                if (Failed(result))
                    return;
                result = (this->*write)(bundle, asset);
            }
        };
        each(bundle.Images, &CPackageWriter::WriteImage);
        each(bundle.Skyboxes, &CPackageWriter::WriteSkybox);
        each(bundle.Materials, &CPackageWriter::WriteMaterial);
        each(bundle.Meshes, &CPackageWriter::WriteMesh);
        each(bundle.Skeletons, &CPackageWriter::WriteSkeleton);
        each(bundle.Skins, &CPackageWriter::WriteSkin);
        each(bundle.SkeletalAnimations, &CPackageWriter::WriteSkeletalAnimation);

        const CBundleLayout layout(bundle);
        for (const LocalAsset &asset : layout.GetLocalAssets())
        {
            if (Failed(result))
                break;
            result = WriteLocalAsset(layout, asset);
        }

        if (Succeeded(result))
            result = m_Writer.EndBundle();
        return result;
    }

    //--------------------------------------------------------------------------------------------
    // Payloads

    // Stores each of the image's files' bytes unchanged, read again here so that the build
    // holds one image's files at a time, or the bytes an imported image embeds.
    Canvas::CpkgResult WriteImage(const SourceBundle &, const SourceNamed<SourceImage> &asset)
    {
        const SourceImage &image = asset.Value;
        CEncoder<CpkgImageData> encoder;
        CpkgImageData header;
        header.Encoding = image.Headers[0].Encoding;
        header.Dimension = image.Dimension;
        header.Width = image.Headers[0].Width;
        header.Height = image.Headers[0].Height;
        header.Depth = image.Dimension == CpkgImageDimension::Texture3D ? *Texture3DDepth(image.Files.size(), image.MipLevels) : 1;
        header.ArraySize = image.ArraySize;
        header.MipLevels = image.MipLevels;

        std::vector<CpkgSpan<uint8_t>> entries;
        for (const SourceFileRef &file : image.Files)
        {
            std::string read;
            std::string_view bytes;
            if (image.Embedded)
                bytes = *image.Embedded;
            else
            {
                if (ReadWholeFile(PathOf(file.Path), &read) != FileResult::Success)
                {
                    ReportAt(m_Diagnostics, m_Package, Severity::Error, file.Where, "cannot read the file: \"" + file.Written + "\"");
                    m_InputFailed = true;
                    return Canvas::CpkgResult::Fail;
                }
                bytes = read;
            }
            entries.push_back(encoder.Append(std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size())));
        }
        header.Images = encoder.Append(entries);
        return Append(AssetType::Image, asset.Name, encoder, header);
    }

    Canvas::CpkgResult WriteSkybox(const SourceBundle &, const SourceNamed<SourceSkybox> &asset)
    {
        const SourceSkybox &skybox = asset.Value;
        CEncoder<CpkgSkyboxData> encoder;
        CpkgSkyboxData header;
        header.Image = encoder.AppendText(skybox.Image.Text);
        if (skybox.Orientation)
            std::memcpy(header.Orientation, skybox.Orientation->Quaternion.V, sizeof(header.Orientation));
        header.Intensity = skybox.Intensity;
        return Append(AssetType::Skybox, asset.Name, encoder, header);
    }

    Canvas::CpkgResult WriteMaterial(const SourceBundle &, const SourceNamed<SourceMaterial> &asset)
    {
        const SourceMaterial &material = asset.Value;
        CEncoder<CpkgMaterialData> encoder;
        CpkgMaterialData header;
        std::memcpy(header.BaseColorFactor, material.BaseColor.V, sizeof(header.BaseColorFactor));
        std::memcpy(header.EmissiveFactor, material.Emissive.V, 3 * sizeof(float));
        header.RoughMetalAOFactor[0] = material.Roughness;
        header.RoughMetalAOFactor[1] = material.Metallic;
        header.RoughMetalAOFactor[2] = material.AmbientOcclusion;

        CpkgSpan<char> *textures[] = {
            &header.AlbedoTexture, &header.NormalTexture, &header.RoughnessTexture,
            &header.MetallicTexture, &header.AmbientOcclusionTexture, &header.EmissiveTexture,
        };
        static_assert(std::size(textures) == size_t(SourceTextureRole::Count));
        for (size_t role = 0; role < std::size(textures); ++role)
        {
            if (material.Textures[role])
                *textures[role] = encoder.AppendText(material.Textures[role]->Text);
        }

        if (material.Displacement)
        {
            const SourceDisplacement &displacement = *material.Displacement;
            header.HasDisplacement = 1;
            header.Displacement.DisplacementMap = encoder.AppendText(displacement.Map.Text);
            header.Displacement.MapScale = displacement.Scale;
            header.Displacement.MapBias = displacement.Bias;
            header.Displacement.MinTessFactor = displacement.MinTessFactor;
            header.Displacement.MaxTessFactor = displacement.MaxTessFactor;
            header.Displacement.DistanceLodScale = displacement.DistanceLodScale;
            header.Displacement.CurvatureLodScale = displacement.CurvatureLodScale;
        }
        return Append(AssetType::Material, asset.Name, encoder, header);
    }

    Canvas::CpkgResult WriteMesh(const SourceBundle &, const SourceNamed<SourceMesh> &asset)
    {
        const SourceMesh &mesh = asset.Value;
        CEncoder<CpkgMeshData> encoder;
        CpkgMeshData header;
        header.Topology = mesh.Topology;

        std::vector<CpkgMeshDataGroup> groups;
        for (const SourceMeshGroup &source : mesh.Groups)
        {
            CpkgMeshDataGroup &group = groups.emplace_back();
            if (source.Material)
                group.Material = encoder.AppendText(source.Material->Text);
            group.Positions = encoder.Append(Elements<CpkgVertexPosition>(source.Positions.Values));
            if (source.Normals)
                group.Normals = encoder.Append(Elements<CpkgVertexNormal>(source.Normals->Values));
            if (source.UV0)
                group.UV0 = encoder.Append(Elements<CpkgVertexUV>(source.UV0->Values));
            if (source.Tangents)
                group.Tangents = encoder.Append(Elements<CpkgVertexTangent>(source.Tangents->Values));
            if (source.BoneIndices)
                group.BoneIndices = encoder.Append(Elements<CpkgVertexBoneIndices>(source.BoneIndices->Values));
            if (source.BoneWeights)
                group.BoneWeights = encoder.Append(Elements<CpkgVertexBoneWeights>(source.BoneWeights->Values));

            if (mesh.BoundsForm == SourceBoundsForm::Computed)
            {
                const std::vector<float> &positions = source.Positions.Values;
                for (size_t i = 0; i + 2 < positions.size(); i += 3)
                {
                    for (size_t axis = 0; axis < 3; ++axis)
                    {
                        header.LocalBounds.Min[axis] = std::min(header.LocalBounds.Min[axis], positions[i + axis]);
                        header.LocalBounds.Max[axis] = std::max(header.LocalBounds.Max[axis], positions[i + axis]);
                    }
                }
            }
        }
        header.Groups = encoder.Append(groups);

        if (mesh.BoundsForm == SourceBoundsForm::Declared)
        {
            std::memcpy(header.LocalBounds.Min, mesh.Bounds.Min.V, sizeof(header.LocalBounds.Min));
            std::memcpy(header.LocalBounds.Max, mesh.Bounds.Max.V, sizeof(header.LocalBounds.Max));
        }
        return Append(AssetType::MeshData, asset.Name, encoder, header);
    }

    // The bone index of the earlier bone named name, which Validate found.
    static int32_t BoneIndex(const SourceSkeleton &skeleton, std::string_view name)
    {
        for (size_t i = 0; i < skeleton.Bones.size(); ++i)
        {
            if (skeleton.Bones[i].Name.Text == name)
                return int32_t(i);
        }
        return -1;
    }

    Canvas::CpkgResult WriteSkeleton(const SourceBundle &, const SourceNamed<SourceSkeleton> &asset)
    {
        const SourceSkeleton &skeleton = asset.Value;
        CEncoder<CpkgSkeletonData> encoder;
        std::vector<CpkgSkeletonBone> bones;
        for (const SourceBone &source : skeleton.Bones)
        {
            CpkgSkeletonBone &bone = bones.emplace_back();
            bone.ParentIndex = source.Parent ? BoneIndex(skeleton, source.Parent->Text) : -1;
            bone.Name = encoder.AppendText(source.Name.Text);
            bone.RestTransform = ToCpkgTransform(source.Rest);
        }
        CpkgSkeletonData header;
        header.Bones = encoder.Append(bones);
        return Append(AssetType::Skeleton, asset.Name, encoder, header);
    }

    Canvas::CpkgResult WriteSkin(const SourceBundle &, const SourceNamed<SourceSkin> &asset)
    {
        const SourceSkin &skin = asset.Value;
        CEncoder<CpkgMeshSkinData> encoder;
        CpkgMeshSkinData header;
        header.Skeleton = encoder.AppendText(skin.Skeleton.Text);

        std::vector<CpkgSpan<char>> bones;
        for (const SourceString &bone : skin.Bones)
            bones.push_back(encoder.AppendText(bone.Text));
        header.Bones = encoder.Append(bones);

        std::vector<CpkgTransform> poses;
        for (const SourceTransform &pose : skin.BindPoses)
            poses.push_back(ToCpkgTransform(pose));
        header.BindPoses = encoder.Append(poses);
        return Append(AssetType::MeshSkin, asset.Name, encoder, header);
    }

    // Encodes a track's keys into the fields every track has.
    template <class THeader, class TTrack>
    static void EncodeKeys(CEncoder<THeader> &encoder, const SourceTrack &source, TTrack *pTrack)
    {
        const size_t keys = source.Times.Values.size();
        pTrack->Property = source.Property;
        pTrack->Times = encoder.Append(source.Times.Values);
        pTrack->Values = encoder.Append(source.Values.Values);

        // Interpolations are stored per key unless every key's is Linear; tangents only for a
        // track with a Cubic key.
        const auto &interpolations = source.Interpolations;
        const bool linear = std::all_of(interpolations.begin(), interpolations.end(),
            [](CpkgInterpolation i) { return i == CpkgInterpolation::Linear; });
        const bool cubic = std::find(interpolations.begin(), interpolations.end(), CpkgInterpolation::Cubic) != interpolations.end();
        if (!linear)
        {
            pTrack->Interpolations = encoder.Append(source.InterpolationPerKey
                ? interpolations : std::vector<CpkgInterpolation>(keys, interpolations[0]));
        }
        if (cubic)
            pTrack->Tangents = encoder.Append(source.Tangents->Values);
    }

    Canvas::CpkgResult WriteSkeletalAnimation(const SourceBundle &, const SourceNamed<SourceSkeletalAnimation> &asset)
    {
        const SourceSkeletalAnimation &animation = asset.Value;
        CEncoder<CpkgSkeletalAnimationData> encoder;
        CpkgSkeletalAnimationData header;
        header.Skeleton = encoder.AppendText(animation.Skeleton.Text);

        std::vector<CpkgBoneTrack> tracks;
        for (const SourceTrack &source : animation.Tracks)
        {
            CpkgBoneTrack &track = tracks.emplace_back();
            track.Bone = encoder.AppendText(source.Target.Text);
            EncodeKeys(encoder, source, &track);
        }
        header.Tracks = encoder.Append(tracks);
        return Append(AssetType::SkeletalAnimation, asset.Name, encoder, header);
    }

    //--------------------------------------------------------------------------------------------
    // Bundle structure

    template <class TSource>
    static const TSource &SourceOf(const LocalAsset &asset)
    {
        return *std::get<const TSource *>(asset.pSource);
    }

    Canvas::CpkgResult WriteLocalAsset(const CBundleLayout &layout, const LocalAsset &asset)
    {
        const std::string_view name = asset.pName ? std::string_view(asset.pName->Text) : std::string_view();
        switch (asset.Type)
        {
        case AssetType::TransformNode:
        {
            const SourceNode &node = SourceOf<SourceNode>(asset);
            CEncoder<CpkgTransformNodeData> encoder;
            CpkgTransformNodeData header;
            header.ParentIndex = asset.Reference;
            header.Mobility = node.Mobility.value_or(CpkgMobility::Static);
            if (node.Bone)
                header.ParentBone = encoder.AppendText(node.Bone->Text);
            header.LocalTransform = ToCpkgTransform(node.Transform);
            return Append(asset.Type, name, encoder, header);
        }

        case AssetType::ImportNode:
        {
            const SourceImportNode &node = SourceOf<SourceImportNode>(asset);
            CEncoder<CpkgImportNodeData> encoder;
            CpkgImportNodeData header;
            header.PlacementIndex = asset.Reference;
            header.ExportName = encoder.AppendText(node.Export.Text);
            header.LocalTransform = ToCpkgTransform(node.Transform);
            return Append(asset.Type, name, encoder, header);
        }

        case AssetType::Placement:
        {
            const SourcePlacement &placement = SourceOf<SourcePlacement>(asset);
            CEncoder<CpkgPlacementData> encoder;
            CpkgPlacementData header;
            header.NodeIndex = asset.Reference;
            header.Mobility = placement.Mobility.value_or(CpkgMobility::Static);
            header.Bundle = encoder.AppendText(placement.Bundle.Text);
            header.Transform = ToCpkgTransform(placement.Transform);
            return Append(asset.Type, name, encoder, header);
        }

        case AssetType::SkeletonInstance:
        {
            CEncoder<CpkgSkeletonInstanceData> encoder;
            CpkgSkeletonInstanceData header;
            header.NodeIndex = asset.Reference;
            header.Skeleton = encoder.AppendText(SourceOf<SourceSkeletonInstance>(asset).Skeleton.Text);
            return Append(asset.Type, name, encoder, header);
        }

        case AssetType::MeshInstance:
        {
            const SourceMeshInstance &instance = SourceOf<SourceMeshInstance>(asset);
            CEncoder<CpkgMeshInstanceData> encoder;
            CpkgMeshInstanceData header;
            header.NodeIndex = asset.Reference;
            header.SkeletonInstanceIndex = asset.SkeletonInstance;
            header.MeshData = encoder.AppendText(instance.Mesh.Text);
            if (instance.Skin)
                header.Skin = encoder.AppendText(instance.Skin->Text);
            return Append(asset.Type, name, encoder, header);
        }

        case AssetType::MeshField:
        {
            const SourceMeshField &field = SourceOf<SourceMeshField>(asset);
            CEncoder<CpkgMeshFieldData> encoder;
            CpkgMeshFieldData header;
            header.NodeIndex = asset.Reference;
            header.CullDistance = field.CullDistance;
            header.MeshData = encoder.AppendText(field.Mesh.Text);
            std::vector<CpkgTransform> transforms;
            for (const SourceTransform &transform : field.Transforms)
                transforms.push_back(ToCpkgTransform(transform));
            header.Transforms = encoder.Append(transforms);
            return Append(asset.Type, name, encoder, header);
        }

        case AssetType::Camera:
        {
            const SourceCamera &camera = SourceOf<SourceCamera>(asset);
            CEncoder<CpkgCameraData> encoder;
            CpkgCameraData header;
            header.NodeIndex = asset.Reference;
            header.NearClip = camera.NearClip.value_or(header.NearClip);
            header.FarClip = camera.FarClip.value_or(header.FarClip);
            header.FovAngle = camera.FovAngle.value_or(header.FovAngle);
            header.ExposureStops = camera.ExposureStops.value_or(header.ExposureStops);
            return Append(asset.Type, name, encoder, header);
        }

        case AssetType::Light:
            return WriteLight(asset, name);

        case AssetType::AnimationClip:
            return WriteClip(layout, asset, name);

        case AssetType::WorldSettings:
            return WriteWorld(layout, asset, name);

        case AssetType::ExportList:
        {
            CEncoder<CpkgExportListData> encoder;
            std::vector<int32_t> nodes;
            for (const SourceString &exported : SourceOf<std::vector<SourceString>>(asset))
                nodes.push_back(layout.FindNamed(exported.Text)->Index);
            CpkgExportListData header;
            header.NodeIndices = encoder.Append(nodes);
            return Append(asset.Type, name, encoder, header);
        }

        default:
            return Canvas::CpkgResult::Fail;
        }
    }

    Canvas::CpkgResult WriteLight(const LocalAsset &asset, std::string_view name)
    {
        const SourceLight &light = SourceOf<SourceLight>(asset);
        CEncoder<CpkgLightData> encoder;
        CpkgLightData header;
        header.NodeIndex = asset.Reference;
        header.Type = light.Type.value_or(header.Type);
        if (light.Color)
            std::memcpy(header.Color, light.Color->V, 3 * sizeof(float));
        header.Intensity = light.Intensity.value_or(header.Intensity);
        header.Flags = CpkgLightFlags::None;
        if (light.Enabled.value_or(true))
            header.Flags |= CpkgLightFlags::Enabled;
        if (light.CastsShadows.value_or(false))
            header.Flags |= CpkgLightFlags::CastsShadows;
        header.AttenuationConstant = light.AttenuationConstant.value_or(header.AttenuationConstant);
        header.AttenuationLinear = light.AttenuationLinear.value_or(header.AttenuationLinear);
        header.AttenuationQuadratic = light.AttenuationQuadratic.value_or(header.AttenuationQuadratic);
        header.Range = light.Range.value_or(header.Range);
        header.SpotInnerAngle = light.SpotInnerAngle.value_or(header.SpotInnerAngle);
        header.SpotOuterAngle = light.SpotOuterAngle.value_or(header.SpotOuterAngle);
        header.ShadowResolution = light.ShadowResolution.value_or(header.ShadowResolution);
        header.ShadowConstantBias = light.ShadowConstantBias.value_or(header.ShadowConstantBias);
        header.ShadowSlopeScaleBias = light.ShadowSlopeScaleBias.value_or(header.ShadowSlopeScaleBias);
        header.ShadowNormalOffset = light.ShadowNormalOffset.value_or(header.ShadowNormalOffset);
        return Append(asset.Type, name, encoder, header);
    }

    Canvas::CpkgResult WriteClip(const CBundleLayout &layout, const LocalAsset &asset, std::string_view name)
    {
        const SourceClip &clip = SourceOf<SourceClip>(asset);
        CEncoder<CpkgAnimationClipData> encoder;
        CpkgAnimationClipData header;

        // The default duration is the latest key time: a track's last, since its times are
        // nondecreasing. Validate requires a duration of a clip that binds an animation in
        // another package.
        float duration = 0.0f;
        std::vector<CpkgNodeTrack> tracks;
        for (const SourceTrack &source : clip.Tracks)
        {
            CpkgNodeTrack &track = tracks.emplace_back();
            track.NodeIndex = layout.FindNamed(source.Target.Text)->Index;
            EncodeKeys(encoder, source, &track);
            duration = std::max(duration, source.Times.Values.back());
        }
        header.Tracks = encoder.Append(tracks);

        std::vector<CpkgSkeletalAnimationBinding> bindings;
        for (const SourceClipBinding &source : clip.SkeletalAnimations)
        {
            CpkgSkeletalAnimationBinding &binding = bindings.emplace_back();
            binding.SkeletonInstanceIndex = layout.FindNamed(source.SkeletonInstance.Text)->SkeletonInstance;
            binding.Animation = encoder.AppendText(source.Animation.Text);
            const AssetTarget target = m_Lookup.ResolveAssetPath(layout.GetBundle(), source.Animation.Text);
            if (target.State == AssetTarget::Kind::Asset)
            {
                for (const SourceTrack &track : target.pBundle->SkeletalAnimations[target.Index].Value.Tracks)
                    duration = std::max(duration, track.Times.Values.back());
            }
        }
        header.SkeletalAnimations = encoder.Append(bindings);

        header.Duration = clip.Duration.value_or(duration);
        return Append(asset.Type, name, encoder, header);
    }

    Canvas::CpkgResult WriteWorld(const CBundleLayout &layout, const LocalAsset &asset, std::string_view name)
    {
        const SourceWorld &world = SourceOf<SourceWorld>(asset);
        CEncoder<CpkgWorldSettingsData> encoder;
        CpkgWorldSettingsData header;

        std::vector<CpkgWorldRegionRef> regions;
        for (const SourceRegion &source : world.Regions)
        {
            CpkgWorldRegionRef &region = regions.emplace_back();
            region.Region = encoder.AppendText(source.Region.Text);
            std::memcpy(region.StreamingBounds.Min, source.Bounds.Min.V, sizeof(region.StreamingBounds.Min));
            std::memcpy(region.StreamingBounds.Max, source.Bounds.Max.V, sizeof(region.StreamingBounds.Max));
        }
        header.Regions = encoder.Append(regions);

        std::vector<CpkgSpan<char>> skyboxes;
        for (size_t i = 0; i < world.Skyboxes.size(); ++i)
        {
            skyboxes.push_back(encoder.AppendText(world.Skyboxes[i].Text));
            if (world.DefaultSkybox && header.DefaultSkybox == -1 && world.Skyboxes[i].Text == world.DefaultSkybox->Text)
                header.DefaultSkybox = int32_t(i);
        }
        header.Skyboxes = encoder.Append(skyboxes);

        if (world.ActiveCamera)
            header.ActiveCameraIndex = layout.CameraOf(layout.FindNamed(world.ActiveCamera->Text)->Index);
        std::memcpy(header.BackgroundColor, world.BackgroundColor.V, sizeof(header.BackgroundColor));
        return Append(asset.Type, name, encoder, header);
    }

    const SourcePackage &m_Package;
    CDiagnostics &m_Diagnostics;
    CPackageLookup m_Lookup;
    CCpkgWriter m_Writer;
    bool m_InputFailed = false;     // a file the package holds could not be read, and was reported
};

} // namespace

bool WritePackage(const SourcePackage &package, const std::string &path, CDiagnostics &diagnostics)
{
    return CPackageWriter(package, diagnostics).Write(path);
}

} // namespace CpkgTool
