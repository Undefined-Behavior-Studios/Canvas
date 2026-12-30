//================================================================================================
// WorldObjectTemplate
//================================================================================================

#include "pch.h"

#include "WorldObjectTemplate.h"
#include "Animation.h"
#include "Mesh.h"
#include "WorldObject.h"
#include "CanvasGfx.h"

#include <span>

namespace Canvas
{

namespace
{

std::string_view StringOrEmpty(const char *s)
{
    return s ? s : "";
}

// True when every pointer a descriptor's count requires is present.
template<class T>
bool HasArray(const T *p, uint32_t count)
{
    return count == 0 || p != nullptr;
}

// Bounds of every mesh at rest, relative to the instance root.  Nodes are listed parents
// first, so each node's parent global is composed before the node's own.  A skinned vertex
// blends its bones' palette matrices, so a skinned mesh's bounds are the union of its mesh
// bounds under its node's global and under each bone's rest palette matrix, the bone's inverse
// bind matrix times its node's global.
Math::AABB ComputeBounds(const TemplateContent &content)
{
    std::vector<Math::FloatMatrix4x4> globals(content.Nodes.size());
    for (size_t i = 0; i < content.Nodes.size(); ++i)
    {
        const TemplateNodeData &node = content.Nodes[i];
        const Math::FloatMatrix4x4 local = node.LocalTransform.ToMatrix();
        globals[i] = node.ParentIndex == InvalidIndex ? local : local * globals[node.ParentIndex];
    }

    Math::AABB bounds;
    bounds.Reset();
    for (const TemplateMeshData &mesh : content.Meshes)
    {
        const Math::AABB local = content.MeshData[mesh.MeshDataIndex]->GetLocalBounds();
        if (local.IsEmpty())
            continue;
        bounds.ExpandToInclude(local.Transform(globals[mesh.NodeIndex]));
        for (size_t b = 0; b < mesh.BoneNodeIndices.size(); ++b)
            bounds.ExpandToInclude(local.Transform(mesh.InvBindPoses[b] * globals[mesh.BoneNodeIndices[b]]));
    }
    return bounds;
}

//------------------------------------------------------------------------------------------------
// Copies a WorldObjectTemplateDesc into a TemplateContent, table by table, validating each entry
// against the tables it refers to.  Each method returns the result for the first entry at fault,
// which it logs.  Tables are copied in an order where every table an entry refers to is copied
// before it: resources, nodes, the elements on nodes, animation targets, then clips.
class CContentBuilder
{
    XLogger *m_pLogger;
    const char *m_Name;
    const WorldObjectTemplateDesc &m_Desc;
    TemplateContent &m_Content;

    Gem::Result Fail(Gem::Result result, const char *table, size_t index, const char *problem) const
    {
        Canvas::LogError(m_pLogger, "XAssetLibrary::CreateWorldObjectTemplate: template '%s': %s %zu %s",
            m_Name, table, index, problem);
        return result;
    }

    Gem::Result FailTable(const char *table) const
    {
        Canvas::LogError(m_pLogger, "XAssetLibrary::CreateWorldObjectTemplate: template '%s': the %s table is nullptr with a nonzero count",
            m_Name, table);
        return Gem::Result::BadPointer;
    }

    // Copies a table of device resources, which are retained by the template.
    template<class T>
    Gem::Result CopyResources(T *const *ppResources, uint32_t count, const char *table,
        std::vector<Gem::TGemPtr<T>> *pOut) const
    {
        pOut->reserve(count);
        for (uint32_t i = 0; i < count; ++i)
        {
            if (!ppResources[i])
                return Fail(Gem::Result::BadPointer, table, i, "is nullptr");
            pOut->push_back(ppResources[i]);
        }
        return Gem::Result::Success;
    }

public:
    CContentBuilder(XLogger *pLogger, const char *name, const WorldObjectTemplateDesc &desc, TemplateContent &content) :
        m_pLogger(pLogger),
        m_Name(name ? name : ""),
        m_Desc(desc),
        m_Content(content)
    {}

    Gem::Result CheckTables() const
    {
        if (!HasArray(m_Desc.ppMeshData, m_Desc.MeshDataCount))
            return FailTable("mesh data");
        if (!HasArray(m_Desc.ppMaterials, m_Desc.MaterialCount))
            return FailTable("material");
        if (!HasArray(m_Desc.ppTextures, m_Desc.TextureCount))
            return FailTable("texture");
        if (!HasArray(m_Desc.pNodes, m_Desc.NodeCount))
            return FailTable("node");
        if (!HasArray(m_Desc.pMeshes, m_Desc.MeshCount))
            return FailTable("mesh");
        if (!HasArray(m_Desc.pCameras, m_Desc.CameraCount))
            return FailTable("camera");
        if (!HasArray(m_Desc.pLights, m_Desc.LightCount))
            return FailTable("light");
        if (!HasArray(m_Desc.pAnimationTargets, m_Desc.AnimationTargetCount))
            return FailTable("animation target");
        if (!HasArray(m_Desc.pAnimationClips, m_Desc.AnimationClipCount))
            return FailTable("animation clip");
        if (m_Desc.NodeCount == 0)
        {
            Canvas::LogError(m_pLogger, "XAssetLibrary::CreateWorldObjectTemplate: template '%s' has no nodes", m_Name);
            return Gem::Result::InvalidArg;
        }
        return Gem::Result::Success;
    }

    Gem::Result CopyResources()
    {
        Gem::Result result = CopyResources(m_Desc.ppMeshData, m_Desc.MeshDataCount, "mesh data", &m_Content.MeshData);
        if (Gem::Succeeded(result))
            result = CopyResources(m_Desc.ppMaterials, m_Desc.MaterialCount, "material", &m_Content.Materials);
        if (Gem::Succeeded(result))
            result = CopyResources(m_Desc.ppTextures, m_Desc.TextureCount, "texture", &m_Content.Textures);
        return result;
    }

    Gem::Result CopyNodes()
    {
        m_Content.Nodes.reserve(m_Desc.NodeCount);
        for (uint32_t i = 0; i < m_Desc.NodeCount; ++i)
        {
            const TemplateNodeDesc &src = m_Desc.pNodes[i];
            if (src.ParentIndex != InvalidIndex && src.ParentIndex >= i)
                return Fail(Gem::Result::OutOfRange, "node", i, "has a parent that is not an earlier node");

            TemplateNodeData node;
            node.Name           = StringOrEmpty(src.Name);
            node.ParentIndex    = src.ParentIndex;
            node.LocalTransform = src.LocalTransform;
            m_Content.Nodes.push_back(std::move(node));
        }
        return Gem::Result::Success;
    }

    Gem::Result CopyMeshes()
    {
        m_Content.Meshes.reserve(m_Desc.MeshCount);
        for (uint32_t i = 0; i < m_Desc.MeshCount; ++i)
        {
            const TemplateMeshDesc &src = m_Desc.pMeshes[i];
            if (src.NodeIndex >= m_Content.Nodes.size())
                return Fail(Gem::Result::OutOfRange, "mesh", i, "is on a node that does not exist");
            if (src.MeshDataIndex >= m_Content.MeshData.size())
                return Fail(Gem::Result::OutOfRange, "mesh", i, "names mesh data that does not exist");
            if (!HasArray(src.pBoneNodeIndices, src.BoneCount) || !HasArray(src.pInvBindPoses, src.BoneCount))
                return Fail(Gem::Result::BadPointer, "mesh", i, "has a nullptr skin table");
            for (uint32_t b = 0; b < src.BoneCount; ++b)
                if (src.pBoneNodeIndices[b] >= m_Content.Nodes.size())
                    return Fail(Gem::Result::OutOfRange, "mesh", i, "has a skin bone on a node that does not exist");

            TemplateMeshData mesh;
            mesh.Name          = StringOrEmpty(src.Name);
            mesh.NodeIndex     = src.NodeIndex;
            mesh.MeshDataIndex = src.MeshDataIndex;
            if (src.BoneCount > 0)
            {
                mesh.BoneNodeIndices.assign(src.pBoneNodeIndices, src.pBoneNodeIndices + src.BoneCount);
                mesh.InvBindPoses.assign(src.pInvBindPoses, src.pInvBindPoses + src.BoneCount);
            }
            m_Content.Meshes.push_back(std::move(mesh));
        }
        return Gem::Result::Success;
    }

    Gem::Result CopyCamerasAndLights()
    {
        m_Content.Cameras.reserve(m_Desc.CameraCount);
        for (uint32_t i = 0; i < m_Desc.CameraCount; ++i)
        {
            const TemplateCameraDesc &src = m_Desc.pCameras[i];
            if (src.NodeIndex >= m_Content.Nodes.size())
                return Fail(Gem::Result::OutOfRange, "camera", i, "is on a node that does not exist");
            TemplateCameraData camera;
            camera.Name      = StringOrEmpty(src.Name);
            camera.NodeIndex = src.NodeIndex;
            camera.Camera    = src.Camera;
            m_Content.Cameras.push_back(std::move(camera));
        }

        m_Content.Lights.reserve(m_Desc.LightCount);
        for (uint32_t i = 0; i < m_Desc.LightCount; ++i)
        {
            const TemplateLightDesc &src = m_Desc.pLights[i];
            if (src.NodeIndex >= m_Content.Nodes.size())
                return Fail(Gem::Result::OutOfRange, "light", i, "is on a node that does not exist");
            TemplateLightData light;
            light.Name      = StringOrEmpty(src.Name);
            light.NodeIndex = src.NodeIndex;
            light.Light     = src.Light;
            m_Content.Lights.push_back(std::move(light));
        }
        return Gem::Result::Success;
    }

    Gem::Result CopyAnimationTargets()
    {
        m_Content.AnimTargets.reserve(m_Desc.AnimationTargetCount);
        for (uint32_t i = 0; i < m_Desc.AnimationTargetCount; ++i)
        {
            const AnimationTargetDesc &src = m_Desc.pAnimationTargets[i];
            if (src.Type > AnimationTargetType::Value)
                return Fail(Gem::Result::InvalidArg, "animation target", i, "has an unknown type");

            AnimTarget target;
            target.Type = src.Type;
            if (src.Type == AnimationTargetType::Value)
            {
                if (src.ValueType > AnimationValueType::Quaternion)
                    return Fail(Gem::Result::InvalidArg, "animation target", i, "has an unknown value type");
                target.ValueType = src.ValueType;
            }
            else
            {
                if (src.Index >= m_Content.Nodes.size())
                    return Fail(Gem::Result::OutOfRange, "animation target", i, "is on a node that does not exist");
                for (const AnimTarget &existing : m_Content.AnimTargets)
                {
                    if (existing.Type == src.Type && existing.Index == src.Index)
                        return Fail(Gem::Result::AlreadyExists, "animation target", i, "has the type and node of an earlier one");
                }
                target.Index         = src.Index;
                target.ValueType     = TargetValueType(src.Type);
            }
            m_Content.AnimTargets.push_back(target);
        }
        return Gem::Result::Success;
    }

    // A track's per-key interpolations; empty when every key is Linear.
    static std::span<const AnimationInterpolation> InterpolationsOf(const AnimationTrackDesc &td)
    {
        return td.pInterpolations ? std::span(td.pInterpolations, td.KeyCount) : std::span<const AnimationInterpolation>();
    }

    Gem::Result CopyAnimationClips()
    {
        m_Content.AnimClips.reserve(m_Desc.AnimationClipCount);
        std::vector<bool> driven;
        for (uint32_t c = 0; c < m_Desc.AnimationClipCount; ++c)
        {
            const AnimationClipDesc &src = m_Desc.pAnimationClips[c];
            if (!HasArray(src.pTracks, src.TrackCount) || !HasArray(src.pTrackTargets, src.TrackCount))
                return Fail(Gem::Result::BadPointer, "animation clip", c, "has a nullptr track table");

            driven.assign(m_Content.AnimTargets.size(), false);
            for (uint32_t ti = 0; ti < src.TrackCount; ++ti)
            {
                const AnimationTrackDesc &td = src.pTracks[ti];
                if (!HasArray(td.pTimes, td.KeyCount) || !HasArray(td.pValues, td.KeyCount))
                    return Fail(Gem::Result::BadPointer, "animation clip", c, "has a track with a nullptr key table");
                if (td.ValueType > AnimationValueType::Quaternion)
                    return Fail(Gem::Result::InvalidArg, "animation clip", c, "has a track with an unknown value type");
                const std::span<const AnimationInterpolation> interpolations = InterpolationsOf(td);
                if (std::ranges::any_of(interpolations, [](AnimationInterpolation i) { return i > AnimationInterpolation::Cubic; }))
                    return Fail(Gem::Result::InvalidArg, "animation clip", c, "has a track with an unknown interpolation");
                if (!td.pTangents && std::ranges::find(interpolations, AnimationInterpolation::Cubic) != interpolations.end())
                    return Fail(Gem::Result::BadPointer, "animation clip", c, "has a cubic track with no tangents");
                if (!std::is_sorted(td.pTimes, td.pTimes + td.KeyCount))
                    return Fail(Gem::Result::InvalidArg, "animation clip", c, "has a track whose key times are out of order");

                const uint32_t targetIndex = src.pTrackTargets[ti];
                if (targetIndex >= m_Content.AnimTargets.size())
                    return Fail(Gem::Result::OutOfRange, "animation clip", c, "has a track that drives a target that does not exist");
                if (m_Content.AnimTargets[targetIndex].ValueType != td.ValueType)
                    return Fail(Gem::Result::InvalidArg, "animation clip", c, "has a track whose value type differs from its target's");
                if (driven[targetIndex])
                    return Fail(Gem::Result::InvalidArg, "animation clip", c, "drives a target with more than one track");
                driven[targetIndex] = true;
            }

            CAnimationClip clip;
            clip.Name     = StringOrEmpty(src.Name);
            clip.Duration = src.Duration;
            clip.Tracks.reserve(src.TrackCount);
            clip.TrackTargets.assign(src.pTrackTargets, src.pTrackTargets + src.TrackCount);
            for (uint32_t ti = 0; ti < src.TrackCount; ++ti)
            {
                const AnimationTrackDesc &td = src.pTracks[ti];
                const size_t n = AnimationValueComponents(td.ValueType);
                AnimTrack track;
                track.ValueType = td.ValueType;
                if (td.KeyCount > 0)
                {
                    track.Times.assign(td.pTimes, td.pTimes + td.KeyCount);
                    track.Values.assign(td.pValues, td.pValues + td.KeyCount * n);
                }
                const std::span<const AnimationInterpolation> interpolations = InterpolationsOf(td);
                if (std::ranges::any_of(interpolations, [](AnimationInterpolation i) { return i != AnimationInterpolation::Linear; }))
                    track.Interpolations.assign(interpolations.begin(), interpolations.end());
                if (std::ranges::find(interpolations, AnimationInterpolation::Cubic) != interpolations.end())
                    track.Tangents.assign(td.pTangents, td.pTangents + 2 * size_t(td.KeyCount) * n);
                clip.Tracks.push_back(std::move(track));
            }
            m_Content.AnimClips.push_back(std::move(clip));
        }
        return Gem::Result::Success;
    }
};

} // anonymous namespace

//------------------------------------------------------------------------------------------------
Gem::Result CWorldObjectTemplate::Create(XEngine *pEngine, const WorldObjectTemplateDesc &desc, const char *name,
    XWorldObjectTemplate **ppTemplate)
{
    *ppTemplate = nullptr;

    try
    {
        TemplateContent content;
        CContentBuilder builder(pEngine->GetLogger(), name, desc, content);
        Gem::Result result = builder.CheckTables();
        if (Gem::Succeeded(result))
            result = builder.CopyResources();
        if (Gem::Succeeded(result))
            result = builder.CopyNodes();
        if (Gem::Succeeded(result))
            result = builder.CopyMeshes();
        if (Gem::Succeeded(result))
            result = builder.CopyCamerasAndLights();
        if (Gem::Succeeded(result))
            result = builder.CopyAnimationTargets();
        if (Gem::Succeeded(result))
            result = builder.CopyAnimationClips();
        if (Gem::Failed(result))
            return result;

        content.Bounds = ComputeBounds(content);

        Gem::TGemPtr<CWorldObjectTemplate> pTemplate = new Gem::TGenericImpl<CWorldObjectTemplate>(pEngine, content);
        if (name && name[0])
            pTemplate->SetName(name);

        result = pTemplate->RegisterWithEngine();
        if (Gem::Failed(result))
            return result;

        *ppTemplate = pTemplate.Detach();
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }
    return Gem::Result::Success;
}

//------------------------------------------------------------------------------------------------
Gem::Result CWorldObjectTemplate::Instantiate(CWorldObject *pObject)
{
    try
    {
        // One node per template node, appended in index order after the instance root, so
        // template node i is node i + 1, parents first as in the template.
        for (const TemplateNodeData &src : m_Content.Nodes)
        {
            const uint32_t parent = src.ParentIndex == InvalidIndex ? 0 : src.ParentIndex + 1;
            Gem::ThrowGemError(pObject->AppendNode(parent, src.Name.c_str(), src.LocalTransform, nullptr));
        }
        auto nodeOf = [](uint32_t templateNode) { return templateNode == InvalidIndex ? 0 : templateNode + 1; };

        std::vector<uint32_t> boneNodes;
        for (const TemplateMeshData &src : m_Content.Meshes)
        {
            Gem::TGemPtr<XMeshInstance> pMesh;
            Gem::ThrowGemError(pObject->EmplaceMeshInstance(m_Content.MeshData[src.MeshDataIndex], nodeOf(src.NodeIndex), src.Name.c_str(), &pMesh));
            if (!src.BoneNodeIndices.empty())
            {
                boneNodes.resize(src.BoneNodeIndices.size());
                std::transform(src.BoneNodeIndices.begin(), src.BoneNodeIndices.end(), boneNodes.begin(), nodeOf);
                SkinBindingDesc desc{};
                desc.BoneCount     = static_cast<uint32_t>(boneNodes.size());
                desc.pBoneNodes    = boneNodes.data();
                desc.pInvBindPoses = src.InvBindPoses.data();
                Gem::ThrowGemError(pMesh->SetSkinBinding(&desc));
            }
        }

        for (const TemplateCameraData &src : m_Content.Cameras)
            Gem::ThrowGemError(pObject->EmplaceCamera(src.Camera, nodeOf(src.NodeIndex), src.Name.c_str(), nullptr));

        for (const TemplateLightData &src : m_Content.Lights)
            Gem::ThrowGemError(pObject->EmplaceLight(src.Light, nodeOf(src.NodeIndex), src.Name.c_str(), nullptr));

        // Animation controller when the template has clips
        if (!m_Content.AnimClips.empty())
        {
            CAnimationController* pRaw = nullptr;
            Gem::ThrowGemError(
                TObject<XAnimationController>::CreateAndRegister<CAnimationController>(
                    &pRaw, m_pEngine, "AnimationController"));
            Gem::TGemPtr<CAnimationController> pCtrl;
            pCtrl.Attach(pRaw);

            pCtrl->BuildFromTemplate(this, m_Content.AnimTargets, m_Content.AnimClips, pObject);
            pObject->SetAnimationController(pCtrl.Get());
        }
    }
    catch (const Gem::GemError &e)
    {
        Canvas::LogError(m_pEngine->GetLogger(),
            "XSceneGraph::EmplaceWorldObject: instantiating the template failed: %s", GemResultString(e.Result()));
        return e.Result();
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }

    return Gem::Result::Success;
}

}
