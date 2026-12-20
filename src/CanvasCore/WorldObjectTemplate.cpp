//================================================================================================
// WorldObjectTemplate
//================================================================================================

#include "pch.h"

#include "WorldObjectTemplate.h"
#include "Animation.h"
#include "Mesh.h"
#include "CanvasGfx.h"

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
// blends its bones' palette matrices with its node's global, so a skinned mesh's bounds are
// the union of its mesh bounds under each bone's rest palette matrix and under its node's
// global.
Math::AABB ComputeBounds(const TemplateContent &content, const std::vector<SkeletonPose> &restPoses)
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
        if (mesh.SkeletonIndex == InvalidIndex)
            continue;

        const uint32_t skeletonNode = content.Skeletons[mesh.SkeletonIndex].NodeIndex;
        const Math::FloatMatrix4x4 skeletonGlobal = skeletonNode == InvalidIndex
            ? Math::FloatMatrix4x4::Identity()
            : globals[skeletonNode];
        const SkeletonPose &pose = restPoses[mesh.SkeletonIndex];
        for (size_t b = 0; b < mesh.SkeletonBoneIndices.size(); ++b)
        {
            const Math::FloatMatrix4x4 palette =
                mesh.InvBindPoses[b] * pose.Matrices[mesh.SkeletonBoneIndices[b]] * skeletonGlobal;
            bounds.ExpandToInclude(local.Transform(palette));
        }
    }
    return bounds;
}

//------------------------------------------------------------------------------------------------
// Copies a WorldObjectTemplateDesc into a TemplateContent, table by table, validating each entry
// against the tables it refers to.  Each method returns the result for the first entry at fault,
// which it logs.  Tables are copied in an order where every table an entry refers to is copied
// before it: resources, skeletons, nodes, the elements on nodes, animation targets, then clips.
class CContentBuilder
{
    XLogger *m_pLogger;
    const char *m_Name;
    const WorldObjectTemplateDesc &m_Desc;
    TemplateContent &m_Content;

    // Rest pose of each skeleton, for placing sockets and computing bounds; parallel to
    // m_Content.Skeletons.
    std::vector<SkeletonPose> m_RestPoses;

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

    const std::vector<SkeletonPose> &RestPoses() const { return m_RestPoses; }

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
        if (!HasArray(m_Desc.pSkeletons, m_Desc.SkeletonCount))
            return FailTable("skeleton");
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

    Gem::Result CopySkeletons()
    {
        m_Content.Skeletons.reserve(m_Desc.SkeletonCount);
        m_RestPoses.reserve(m_Desc.SkeletonCount);
        for (uint32_t s = 0; s < m_Desc.SkeletonCount; ++s)
        {
            const TemplateSkeletonDesc &src = m_Desc.pSkeletons[s];
            if (src.BoneCount == 0)
                return Fail(Gem::Result::InvalidArg, "skeleton", s, "has no bones");
            if (!src.pBones)
                return Fail(Gem::Result::BadPointer, "skeleton", s, "has a nullptr bone table");
            if (src.NodeIndex != InvalidIndex && src.NodeIndex >= m_Desc.NodeCount)
                return Fail(Gem::Result::OutOfRange, "skeleton", s, "is on a node that does not exist");

            TemplateSkeletonData skeleton;
            skeleton.Name      = StringOrEmpty(src.Name);
            skeleton.NodeIndex = src.NodeIndex;
            skeleton.Bones.reserve(src.BoneCount);
            std::vector<Transform> rest;
            rest.reserve(src.BoneCount);
            for (uint32_t j = 0; j < src.BoneCount; ++j)
            {
                // Bones are listed parents first.
                const TemplateBoneDesc &boneDesc = src.pBones[j];
                if (boneDesc.ParentIndex != InvalidIndex && boneDesc.ParentIndex >= j)
                    return Fail(Gem::Result::OutOfRange, "skeleton", s, "has a bone whose parent is not an earlier bone");

                TemplateBoneData bone;
                bone.Name          = StringOrEmpty(boneDesc.Name);
                bone.ParentIndex   = boneDesc.ParentIndex;
                bone.RestTransform = boneDesc.RestTransform;
                skeleton.Bones.push_back(std::move(bone));
                rest.push_back(boneDesc.RestTransform);
            }

            SkeletonPose pose;
            pose.Compute(skeleton, rest.data());
            m_Content.Skeletons.push_back(std::move(skeleton));
            m_RestPoses.push_back(std::move(pose));
        }
        return Gem::Result::Success;
    }

    Gem::Result CopyNodes()
    {
        m_Content.Nodes.reserve(m_Desc.NodeCount);
        for (uint32_t i = 0; i < m_Desc.NodeCount; ++i)
        {
            const TemplateNodeDesc &src = m_Desc.pNodes[i];
            TemplateNodeData node;
            node.Name = StringOrEmpty(src.Name);

            if (src.ParentSkeletonIndex == InvalidIndex)
            {
                if (src.ParentIndex != InvalidIndex && src.ParentIndex >= i)
                    return Fail(Gem::Result::OutOfRange, "node", i, "has a parent that is not an earlier node");
                node.ParentIndex    = src.ParentIndex;
                node.LocalTransform = src.LocalTransform;
            }
            else
            {
                // A socket is a child of its skeleton's node, placed at its bone's rest pose;
                // each instance's skeleton instance moves it with the bone.
                if (src.ParentIndex != InvalidIndex)
                    return Fail(Gem::Result::InvalidArg, "node", i, "is a socket with a ParentIndex");
                if (src.ParentSkeletonIndex >= m_Content.Skeletons.size() ||
                    src.ParentBoneIndex >= m_Content.Skeletons[src.ParentSkeletonIndex].Bones.size())
                    return Fail(Gem::Result::OutOfRange, "node", i, "is a socket on a bone that does not exist");
                const uint32_t skeletonNode = m_Content.Skeletons[src.ParentSkeletonIndex].NodeIndex;
                if (skeletonNode != InvalidIndex && skeletonNode >= i)
                    return Fail(Gem::Result::OutOfRange, "node", i, "is a socket on a skeleton that is not on an earlier node");

                node.ParentIndex    = skeletonNode;
                node.LocalTransform = m_RestPoses[src.ParentSkeletonIndex].SocketTransform(src.ParentBoneIndex, src.LocalTransform);

                TemplateSocketData socket;
                socket.NodeIndex      = i;
                socket.SkeletonIndex  = src.ParentSkeletonIndex;
                socket.BoneIndex      = src.ParentBoneIndex;
                socket.LocalTransform = src.LocalTransform;
                m_Content.Sockets.push_back(socket);
            }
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

            TemplateMeshData mesh;
            mesh.Name          = StringOrEmpty(src.Name);
            mesh.NodeIndex     = src.NodeIndex;
            mesh.MeshDataIndex = src.MeshDataIndex;

            if (src.SkeletonIndex != InvalidIndex)
            {
                if (src.SkeletonIndex >= m_Content.Skeletons.size())
                    return Fail(Gem::Result::OutOfRange, "mesh", i, "names a skeleton that does not exist");
                if (src.BoneCount == 0)
                    return Fail(Gem::Result::InvalidArg, "mesh", i, "has a skeleton and no skin bones");
                if (!src.pSkeletonBoneIndices || !src.pInvBindPoses)
                    return Fail(Gem::Result::BadPointer, "mesh", i, "has a nullptr skin table");

                const size_t skeletonBoneCount = m_Content.Skeletons[src.SkeletonIndex].Bones.size();
                for (uint32_t b = 0; b < src.BoneCount; ++b)
                    if (src.pSkeletonBoneIndices[b] >= skeletonBoneCount)
                        return Fail(Gem::Result::OutOfRange, "mesh", i, "has a skin bone on a bone that does not exist");

                mesh.SkeletonIndex = src.SkeletonIndex;
                mesh.SkeletonBoneIndices.assign(src.pSkeletonBoneIndices, src.pSkeletonBoneIndices + src.BoneCount);
                mesh.InvBindPoses.assign(src.pInvBindPoses, src.pInvBindPoses + src.BoneCount);
            }
            else if (src.BoneCount != 0 || src.pSkeletonBoneIndices || src.pInvBindPoses)
            {
                return Fail(Gem::Result::InvalidArg, "mesh", i, "has skin data and no skeleton");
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
                const bool isBone = IsBoneTarget(src.Type);
                if (isBone ? (src.SkeletonIndex >= m_Content.Skeletons.size() ||
                              src.Index >= m_Content.Skeletons[src.SkeletonIndex].Bones.size())
                           : src.Index >= m_Content.Nodes.size())
                    return Fail(Gem::Result::OutOfRange, "animation target", i, "has a transform that does not exist");
                for (const AnimTarget &existing : m_Content.AnimTargets)
                {
                    if (existing.Type == src.Type && existing.Index == src.Index &&
                        (!isBone || existing.SkeletonIndex == src.SkeletonIndex))
                        return Fail(Gem::Result::AlreadyExists, "animation target", i, "has the type and transform of an earlier one");
                }
                target.SkeletonIndex = isBone ? src.SkeletonIndex : InvalidIndex;
                target.Index         = src.Index;
                target.ValueType     = TargetValueType(src.Type);
            }
            m_Content.AnimTargets.push_back(target);
        }
        return Gem::Result::Success;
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
                const bool cubic = td.Interpolation == AnimationInterpolation::Cubic;
                if (!HasArray(td.pTimes, td.KeyCount) || !HasArray(td.pValues, td.KeyCount) ||
                    (cubic && td.KeyCount > 1 && !td.pCoefficients))
                    return Fail(Gem::Result::BadPointer, "animation clip", c, "has a track with a nullptr key table");
                if (td.ValueType > AnimationValueType::Quaternion || td.Interpolation > AnimationInterpolation::Cubic ||
                    (cubic && td.ValueType == AnimationValueType::Quaternion))
                    return Fail(Gem::Result::InvalidArg, "animation clip", c, "has a track with an unknown value type or interpolation");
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
                track.ValueType     = td.ValueType;
                track.Interpolation = td.Interpolation;
                if (td.KeyCount > 0)
                {
                    track.Times.assign(td.pTimes, td.pTimes + td.KeyCount);
                    track.Values.assign(td.pValues, td.pValues + td.KeyCount * n);
                }
                if (td.Interpolation == AnimationInterpolation::Cubic && td.KeyCount > 1)
                    track.Coefficients.assign(td.pCoefficients, td.pCoefficients + (td.KeyCount - 1) * 3 * n);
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
            result = builder.CopySkeletons();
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

        content.Bounds = ComputeBounds(content, builder.RestPoses());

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
Gem::Result CWorldObjectTemplate::CreateInstance(const std::shared_ptr<NodeScope> &pScope, XSceneNode **ppInstanceRoot)
{
    *ppInstanceRoot = nullptr;

    try
    {
        // Instance root
        Gem::TGemPtr<CSceneNode> pInstanceRoot;
        {
            std::string instanceName = std::string(GetName() ? GetName() : "Template") + "_Instance";
            Gem::ThrowGemError(CSceneNode::Create(m_pEngine, pScope, instanceName.c_str(), &pInstanceRoot));
        }

        // One scene node per template node.  Nodes are listed parents first, and are made under
        // their parents in index order, so siblings keep the template's order.  Each node's
        // parent retains it; the vector holds weak pointers.
        std::vector<XSceneNode *> nodes(m_Content.Nodes.size(), nullptr);
        for (size_t i = 0; i < m_Content.Nodes.size(); ++i)
        {
            const TemplateNodeData &src = m_Content.Nodes[i];
            XSceneNode *pParent = src.ParentIndex == InvalidIndex ? pInstanceRoot.Get() : nodes[src.ParentIndex];
            Gem::TGemPtr<XSceneNode> pNode;
            Gem::ThrowGemError(pParent->EmplaceChildNode(src.Name.c_str(), &pNode));
            pNode->SetLocalTransform(src.LocalTransform);
            nodes[i] = pNode.Get();
        }

        // One skeleton instance per skeleton, on the node whose space it is in.
        std::vector<CSkeletonInstance *> skeletons(m_Content.Skeletons.size(), nullptr);
        for (size_t s = 0; s < m_Content.Skeletons.size(); ++s)
        {
            const TemplateSkeletonData &src = m_Content.Skeletons[s];
            CSkeletonInstance *pRaw = nullptr;
            Gem::ThrowGemError(
                TObject<XSkeletonInstance>::CreateAndRegister<CSkeletonInstance>(
                    &pRaw, m_pEngine, src.Name.c_str()));
            Gem::TGemPtr<CSkeletonInstance> pSkeleton;
            pSkeleton.Attach(pRaw);
            pSkeleton->Bind(this, &src);

            XSceneNode *pNode = src.NodeIndex == InvalidIndex ? pInstanceRoot.Get() : nodes[src.NodeIndex];
            Gem::ThrowGemError(static_cast<CSceneNode *>(pNode)->AddElement(pSkeleton));
            skeletons[s] = pSkeleton.Get();
        }

        for (const TemplateSocketData &socket : m_Content.Sockets)
            skeletons[socket.SkeletonIndex]->AddSocket(nodes[socket.NodeIndex], socket.BoneIndex, socket.LocalTransform);

        for (const TemplateMeshData &src : m_Content.Meshes)
        {
            Gem::TGemPtr<XMeshInstance> pMesh;
            Gem::ThrowGemError(nodes[src.NodeIndex]->EmplaceMeshInstance(m_Content.MeshData[src.MeshDataIndex], src.Name.c_str(), &pMesh));
            if (src.SkeletonIndex != InvalidIndex)
            {
                SkinBindingDesc desc{};
                desc.pSkeleton            = skeletons[src.SkeletonIndex];
                desc.BoneCount            = static_cast<uint32_t>(src.SkeletonBoneIndices.size());
                desc.pSkeletonBoneIndices = src.SkeletonBoneIndices.data();
                desc.pInvBindPoses        = src.InvBindPoses.data();
                Gem::ThrowGemError(pMesh->SetSkinBinding(&desc));
            }
        }

        for (const TemplateCameraData &src : m_Content.Cameras)
            Gem::ThrowGemError(nodes[src.NodeIndex]->EmplaceCamera(src.Camera, src.Name.c_str(), nullptr));

        for (const TemplateLightData &src : m_Content.Lights)
            Gem::ThrowGemError(nodes[src.NodeIndex]->EmplaceLight(src.Light, src.Name.c_str(), nullptr));

        // Animation controller when the template has clips
        if (!m_Content.AnimClips.empty())
        {
            CAnimationController* pRaw = nullptr;
            Gem::ThrowGemError(
                TObject<XAnimationController>::CreateAndRegister<CAnimationController>(
                    &pRaw, m_pEngine, "AnimationController"));
            Gem::TGemPtr<CAnimationController> pCtrl;
            pCtrl.Attach(pRaw);

            pCtrl->BuildFromTemplate(this, m_Content.AnimTargets, m_Content.AnimClips, nodes, skeletons);
            static_cast<CSceneNode *>(pInstanceRoot.Get())->SetAnimationController(pCtrl.Get());
        }

        // Place sockets at their bones' rest pose before the first update.
        for (CSkeletonInstance *pSkeleton : skeletons)
            Gem::ThrowGemError(pSkeleton->Update(0.0f));

        *ppInstanceRoot = pInstanceRoot.Detach();
    }
    catch (const Gem::GemError &e)
    {
        Canvas::LogError(m_pEngine->GetLogger(),
            "XWorld::EmplaceWorldObject: instantiating the template failed: %s", GemResultString(e.Result()));
        return e.Result();
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }

    return Gem::Result::Success;
}

}
