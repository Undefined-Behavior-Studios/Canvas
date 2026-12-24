//================================================================================================
// CanvasFbxTest -- checks imported FBX transforms against ufbx's own evaluation.
//
// The imported node TRS values are loaded into Canvas scene nodes. As imported, every
// global matrix must match ufbx's bind pose and the skin must leave the mesh undeformed.
// Mid-animation, globals must match ufbx's node_to_world and skin palettes (InvBind *
// boneGlobal) ufbx's per-cluster geometry_to_world.
//================================================================================================

#include "pch.h"
#include "CanvasFbx.h"
#include <ufbx.h>
#include <filesystem>

using namespace Canvas;

namespace CanvasUnitTest
{
namespace {

// Assets prefixed "ufbx:" come from ufbx's own test data (used for Maya-exported files);
// "data:" assets are hand-authored ASCII files in CanvasUnitTest/Data, each built to pin
// down one case.
std::filesystem::path AssetPath(std::string_view name)
{
    if (name.starts_with("ufbx:"))
        return std::filesystem::path(CANVAS_UFBX_DATA_DIR) / name.substr(5);
    if (name.starts_with("data:"))
        return std::filesystem::path(CANVAS_TEST_DATA_DIR) / name.substr(5);
    return std::filesystem::path(CANVAS_FBX_ASSET_DIR) / name;
}

// Same load options as Canvas::Fbx::ImportScene, so both sides see the same scene:
// Blender files put the unit/axis conversion on the root, everything else converts geometry.
ufbx_scene *LoadReference(const std::filesystem::path &path)
{
    ufbx_load_opts opts = {};
    opts.target_axes = { UFBX_COORDINATE_AXIS_POSITIVE_Y, UFBX_COORDINATE_AXIS_POSITIVE_Z, UFBX_COORDINATE_AXIS_POSITIVE_X };
    opts.target_camera_axes = { UFBX_COORDINATE_AXIS_NEGATIVE_Y, UFBX_COORDINATE_AXIS_POSITIVE_Z, UFBX_COORDINATE_AXIS_NEGATIVE_X };
    opts.target_light_axes = opts.target_camera_axes;
    opts.target_unit_meters = 1.0f;
    opts.space_conversion = UFBX_SPACE_CONVERSION_MODIFY_GEOMETRY;
    opts.geometry_transform_handling = UFBX_GEOMETRY_TRANSFORM_HANDLING_MODIFY_GEOMETRY;
    opts.inherit_mode_handling = UFBX_INHERIT_MODE_HANDLING_HELPER_NODES;
    opts.generate_missing_normals = true;
    ufbx_scene *pScene = ufbx_load_file(path.string().c_str(), &opts, nullptr);
    if (pScene && (pScene->metadata.exporter == UFBX_EXPORTER_BLENDER_BINARY ||
                   pScene->metadata.exporter == UFBX_EXPORTER_BLENDER_ASCII))
    {
        ufbx_free_scene(pScene);
        opts.space_conversion = UFBX_SPACE_CONVERSION_TRANSFORM_ROOT;
        pScene = ufbx_load_file(path.string().c_str(), &opts, nullptr);
    }
    return pScene;
}

constexpr const char *kAllAssets[] = {
    "Blocky.fbx",
    "HAnimation.fbx",
    "WeirdLocomotive.fbx",
    "Tick.fbx",
    "ufbx:maya_transformed_skin_7700_binary.fbx",
    "ufbx:maya_advanced_skinned_pivot_7700_binary.fbx",
};

// The sausage files record a mesh BindPose entry that disagrees with their skin clusters;
// maya_instanced_skin has a second, unbound instance of its skinned mesh.
constexpr const char *kSkinnedAssets[] = {
    "Blocky.fbx",
    "Tick.fbx",
    "ufbx:maya_transformed_skin_7700_binary.fbx",
    "ufbx:maya_advanced_skinned_pivot_7700_binary.fbx",
    "ufbx:maya_instanced_skin_7700_binary.fbx",
    "ufbx:blender_279_sausage_6100_ascii.fbx",
    "ufbx:motionbuilder_sausage_rrss_7700_binary.fbx",
};

// ufbx matrices act on column vectors; transpose the 3x4 into Canvas row-vector form.
Math::FloatMatrix4x4 ToRowMatrix(const ufbx_matrix &m)
{
    Math::FloatMatrix4x4 r = Math::FloatMatrix4x4::Identity();
    for (int col = 0; col < 4; ++col)
        for (int row = 0; row < 3; ++row)
            r[col][row] = static_cast<float>(m.cols[col].v[row]);
    return r;
}

// Largest element difference, relative to the larger matrix magnitude.
float RelativeDiff(const Math::FloatMatrix4x4 &a, const Math::FloatMatrix4x4 &b)
{
    float diff = 0.0f, mag = 1.0f;
    for (int row = 0; row < 4; ++row)
        for (int col = 0; col < 4; ++col)
        {
            diff = std::max(diff, std::abs(a[row][col] - b[row][col]));
            mag  = std::max({ mag, std::abs(a[row][col]), std::abs(b[row][col]) });
        }
    return diff / mag;
}

constexpr float kTolerance = 1e-4f;

struct ImportedFixture
{
    Fbx::ImportedScene                             Scene;
    ufbx_scene                                    *pRef = nullptr;
    Gem::TGemPtr<XEngine>                          pEngine;
    Gem::TGemPtr<XWorld>                           pNodeWorld;
    Gem::TGemPtr<XWorldObject>                pNodeObject;    // holds a node for each imported node
    std::vector<uint32_t>                     NodeIndices;    // pNodeObject's node for each imported node

    ~ImportedFixture() { if (pRef) ufbx_free_scene(pRef); }

    // Returns false (after recording a skip/failure) when the asset is unavailable.
    bool Load(std::string_view assetName)
    {
        return LoadPath(AssetPath(assetName));
    }

    bool LoadPath(const std::filesystem::path &path)
    {
        if (!std::filesystem::exists(path))
            return false;

        EXPECT_TRUE(Succeeded(Fbx::ImportScene(path.wstring().c_str(), Fbx::ImportOptions{}, &Scene)));
        pRef = LoadReference(path);
        EXPECT_NE(nullptr, pRef);
        Gem::TGemPtr<XGfxDevice> pDevice;
        CreateTestEngineAndDevice(pEngine, pDevice);
        if (!pRef || !pEngine)
            return false;
        EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pNodeWorld)));
        if (!pNodeWorld)
            return false;

        // Each node is appended to a world object at the top level, whose root node's transform
        // is the identity, after its parent, which may come later in the imported list.
        EXPECT_TRUE(Succeeded(pNodeWorld->GetSceneGraph()->EmplaceWorldObject(nullptr, "Scene", &pNodeObject)));
        if (!pNodeObject)
            return false;
        NodeIndices.assign(Scene.Nodes.size(), InvalidIndex);
        std::function<uint32_t(size_t)> append = [&](size_t i)
        {
            if (NodeIndices[i] == InvalidIndex)
            {
                const Fbx::ImportedNode &src = Scene.Nodes[i];
                const uint32_t parent = src.ParentIndex >= 0 ? append(static_cast<size_t>(src.ParentIndex)) : 0;
                EXPECT_TRUE(Succeeded(pNodeObject->AppendNode(parent, src.Name.c_str(), src.LocalTransform, &NodeIndices[i])));
            }
            return NodeIndices[i];
        };
        for (size_t i = 0; i < Scene.Nodes.size(); ++i)
            append(i);
        return true;
    }

    // The world matrix of imported node i.
    Math::FloatMatrix4x4 NodeGlobal(size_t i) const
    {
        return pNodeObject->GetNodeGlobalMatrix(NodeIndices[i]);
    }

    // World-space position of the imported node with the given name.
    Math::FloatVector4 NodePosition(std::string_view name) const
    {
        for (size_t i = 0; i < Scene.Nodes.size(); ++i)
            if (Scene.Nodes[i].Name == name)
            {
                const Math::FloatMatrix4x4 m = NodeGlobal(i);
                return Math::FloatVector4(m[3][0], m[3][1], m[3][2], 1.0f);
            }
        ADD_FAILURE() << "missing node " << name;
        return Math::FloatVector4(0.0f, 0.0f, 0.0f, 1.0f);
    }

    // SceneBounds must enclose every mesh where the imported hierarchy places it.
    void ExpectSceneBoundsMatchHierarchy() const
    {
        Math::AABB expected;
        expected.Reset();
        for (size_t i = 0; i < Scene.Nodes.size(); ++i)
        {
            const int32_t meshIndex = Scene.Nodes[i].MeshIndex;
            if (meshIndex >= 0)
                expected.ExpandToInclude(Scene.Meshes[static_cast<size_t>(meshIndex)].Bounds.Transform(NodeGlobal(i)));
        }

        const Math::AABB &actual = Scene.SceneBounds;
        const float size = std::max({ 1.0f, expected.Max.X - expected.Min.X, expected.Max.Y - expected.Min.Y, expected.Max.Z - expected.Min.Z });
        EXPECT_NEAR(actual.Min.X, expected.Min.X, kTolerance * size);
        EXPECT_NEAR(actual.Min.Y, expected.Min.Y, kTolerance * size);
        EXPECT_NEAR(actual.Min.Z, expected.Min.Z, kTolerance * size);
        EXPECT_NEAR(actual.Max.X, expected.Max.X, kTolerance * size);
        EXPECT_NEAR(actual.Max.Y, expected.Max.Y, kTolerance * size);
        EXPECT_NEAR(actual.Max.Z, expected.Max.Z, kTolerance * size);
    }

    // True when the import reported a sheared bind pose for the named node (or, with an
    // empty name, for any node).
    bool HasShearWarning(std::string_view nodeName = {}) const
    {
        const std::string quoted = "'" + std::string(nodeName) + "'";
        return std::any_of(Scene.Diagnostics.begin(), Scene.Diagnostics.end(), [&](const Fbx::ImportDiag &d)
            {
                return d.Level == Fbx::DiagLevel::Warning && d.Message.find("shear") != std::string::npos &&
                       (nodeName.empty() || d.Message.find(quoted) != std::string::npos);
            });
    }

    const ufbx_node *RefNode(const ufbx_scene *pScene, size_t nodeIndex) const
    {
        const std::string &name = Scene.Nodes[nodeIndex].Name;
        return ufbx_find_node_len(pScene, name.data(), name.size());
    }

    // Every Canvas global matrix must match ufbx's node_to_world.
    void ExpectNodeGlobalsMatch(const ufbx_scene *pScene) const
    {
        for (size_t i = 0; i < NodeIndices.size(); ++i)
        {
            const ufbx_node *pNode = RefNode(pScene, i);
            ASSERT_NE(nullptr, pNode) << Scene.Nodes[i].Name;
            EXPECT_LT(RelativeDiff(NodeGlobal(i), ToRowMatrix(pNode->node_to_world)), kTolerance)
                << "node " << Scene.Nodes[i].Name;
        }
    }

    // ufbx's world matrix for a node in the bind pose: its cluster bind matrix; for a skinned
    // mesh (first instance), the placement its skin was bound at; its BindPose entry;
    // otherwise the parent's bind world times the node's stored local transform.
    static ufbx_matrix RefBindWorld(const ufbx_scene *pScene, const ufbx_node *pNode)
    {
        for (const ufbx_skin_cluster *pCluster : pScene->skin_clusters)
            if (pCluster->bone_node == pNode)
                return pCluster->bind_to_world;
        if (IsFirstSkinnedInstance(pNode))
            for (const ufbx_skin_cluster *pCluster : pNode->mesh->skin_deformers.data[0]->clusters)
                if (pCluster->bone_node)
                {
                    const ufbx_matrix nodeToGeometry = ufbx_matrix_invert(&pNode->geometry_to_node);
                    const ufbx_matrix nodeToBone = ufbx_matrix_mul(&pCluster->geometry_to_bone, &nodeToGeometry);
                    return ufbx_matrix_mul(&pCluster->bind_to_world, &nodeToBone);
                }
        for (const ufbx_pose *pPose : pScene->poses)
            if (pPose->is_bind_pose)
                if (const ufbx_bone_pose *pBonePose = ufbx_get_bone_pose(pPose, pNode))
                    return pBonePose->bone_to_world;
        if (!pNode->parent)
            return pNode->node_to_world;
        const ufbx_matrix parentToWorld = RefBindWorld(pScene, pNode->parent);
        return ufbx_matrix_mul(&parentToWorld, &pNode->node_to_parent);
    }

    // Every Canvas global matrix, as imported, must match ufbx's bind pose.
    void ExpectBindPoseGlobalsMatch(const ufbx_scene *pScene) const
    {
        for (size_t i = 0; i < NodeIndices.size(); ++i)
        {
            const ufbx_node *pNode = RefNode(pScene, i);
            ASSERT_NE(nullptr, pNode) << Scene.Nodes[i].Name;
            EXPECT_LT(RelativeDiff(NodeGlobal(i), ToRowMatrix(RefBindWorld(pScene, pNode))), kTolerance)
                << "node " << Scene.Nodes[i].Name;
        }
    }

    // True for the node a skinned mesh's bind data refers to: ufbx binds a skin to the
    // mesh's first instance.
    static bool IsFirstSkinnedInstance(const ufbx_node *pNode)
    {
        const ufbx_mesh *pMesh = pNode->mesh;
        return pMesh && pMesh->skin_deformers.count > 0 && pMesh->instances.count > 0 && pMesh->instances.data[0] == pNode;
    }

    // In the bind pose the skin applies no deformation: every palette entry (InvBind *
    // boneGlobal) equals the skinned mesh node's own global matrix. Checked for each skinned
    // mesh's first instance, the one its bind data refers to.
    void ExpectSkinPalettesUndeformed(const ufbx_scene *pScene) const
    {
        for (size_t ni = 0; ni < Scene.Nodes.size(); ++ni)
        {
            const int32_t meshIndex = Scene.Nodes[ni].MeshIndex;
            if (meshIndex < 0 || !Scene.Meshes[static_cast<size_t>(meshIndex)].Skin.HasSkin)
                continue;
            const ufbx_node *pMeshNode = RefNode(pScene, ni);
            ASSERT_NE(nullptr, pMeshNode) << Scene.Nodes[ni].Name;
            if (!IsFirstSkinnedInstance(pMeshNode))
                continue;

            const Fbx::ImportedSkin &skin = Scene.Meshes[static_cast<size_t>(meshIndex)].Skin;
            const Math::FloatMatrix4x4 meshGlobal = NodeGlobal(ni);
            for (size_t c = 0; c < skin.InvBindPoses.size(); ++c)
            {
                const int32_t bone = skin.BoneNodeIndices[c];
                ASSERT_GE(bone, 0);
                const Math::FloatMatrix4x4 palette = skin.InvBindPoses[c] * NodeGlobal(static_cast<size_t>(bone));
                EXPECT_LT(RelativeDiff(palette, meshGlobal), kTolerance)
                    << "cluster " << c << " bone " << Scene.Nodes[static_cast<size_t>(bone)].Name;
            }
        }
    }

    // A track's value at time: its key's value at a key time, and linearly interpolated
    // between keys.
    static Math::FloatVector4 SampleTrack(const Fbx::ImportedAnimationTrack &track, float time)
    {
        const std::vector<float> &times = track.Times;
        const std::vector<Math::FloatVector4> &values = track.Values;
        if (times.size() == 1 || time <= times.front())
            return values.front();
        if (time >= times.back())
            return values.back();
        const size_t next = static_cast<size_t>(std::upper_bound(times.begin(), times.end(), time) - times.begin());
        const size_t prev = next - 1;
        const float alpha = (time - times[prev]) / (times[next] - times[prev]);
        const Math::FloatVector4 value = values[prev] + (values[next] - values[prev]) * alpha;
        return track.Property == Fbx::ImportedTransformProperty::Rotation ? Math::FloatQuaternion(value).Normalize() : value;
    }

    // Plays the imported clip: poses every node at its imported pose, overwritten by the
    // clip's tracks at one of the clip's key times, then compares globals and skin palettes
    // with ufbx's evaluation of the matching stack at that time.
    void ExpectClipMatchesUfbx(std::string_view clipName)
    {
        const auto itClip = std::find_if(Scene.AnimationClips.begin(), Scene.AnimationClips.end(),
            [clipName](const Fbx::ImportedAnimationClip &c) { return c.Name == clipName; });
        ASSERT_NE(Scene.AnimationClips.end(), itClip) << "missing clip " << clipName;
        ASSERT_FALSE(itClip->Tracks.empty());
        const float time = ClipKeyTime(*itClip);

        std::vector<Transform> pose(Scene.Nodes.size());
        for (size_t i = 0; i < Scene.Nodes.size(); ++i)
            pose[i] = Scene.Nodes[i].LocalTransform;
        for (const Fbx::ImportedAnimationTrack &track : itClip->Tracks)
        {
            ASSERT_FALSE(track.Times.empty());
            ASSERT_EQ(track.Times.size(), track.Values.size());
            Transform &t = pose[static_cast<size_t>(track.NodeIndex)];
            const Math::FloatVector4 value = SampleTrack(track, time);
            switch (track.Property)
            {
            case Fbx::ImportedTransformProperty::Translation: t.Translation = value; break;
            case Fbx::ImportedTransformProperty::Rotation:    t.Rotation    = value; break;
            case Fbx::ImportedTransformProperty::Scale:       t.Scale       = value; break;
            }
        }
        for (size_t i = 0; i < Scene.Nodes.size(); ++i)
            pNodeObject->SetNodeTransform(NodeIndices[i], pose[i]);

        const ufbx_anim_stack *pStack = FindStack(clipName);
        ASSERT_NE(nullptr, pStack) << "missing stack for clip " << clipName;

        ufbx_scene *pPosed = ufbx_evaluate_scene(pRef, pStack->anim, pStack->time_begin + time, nullptr, nullptr);
        ASSERT_NE(nullptr, pPosed);
        ExpectNodeGlobalsMatch(pPosed);
        ExpectSkinPalettesMatch(pPosed);
        ufbx_free_scene(pPosed);
    }

    // The key time a clip is checked at: the middle key of its longest track.  With
    // beforeEnd, the latest key at or before that one that precedes the clip's end: the
    // animation controller loops, so it plays the end time as the start.
    static float ClipKeyTime(const Fbx::ImportedAnimationClip &clip, bool beforeEnd = false)
    {
        const auto &times = std::max_element(clip.Tracks.begin(), clip.Tracks.end(),
            [](const Fbx::ImportedAnimationTrack &a, const Fbx::ImportedAnimationTrack &b)
            { return a.Times.size() < b.Times.size(); })->Times;
        size_t k = times.size() / 2;
        while (beforeEnd && k > 0 && times[k] >= clip.DurationSeconds)
            --k;
        return times[k];
    }

    // Blender names stacks "Object|Action"; the clip takes the action name.
    const ufbx_anim_stack *FindStack(std::string_view clipName) const
    {
        const ufbx_anim_stack *pStack = nullptr;
        for (const ufbx_anim_stack *pCandidate : pRef->anim_stacks)
        {
            const std::string_view name(pCandidate->name.data, pCandidate->name.length);
            const size_t bar = name.find('|');
            if ((bar == std::string_view::npos ? name : name.substr(bar + 1)) == clipName)
                pStack = pCandidate;
        }
        return pStack;
    }

    // Builds the imported scene into a template with BuildWorldObjectTemplate, which turns skin bones into
    // skeleton bones, and instantiates it at the origin.  With no clip, the instance stays
    // at the bind pose, and every imported node's world matrix and every skin palette must
    // match the imported hierarchy's.  With a clip, the instance's animation controller plays
    // it to a key time (see ClipKeyTime), and they must match ufbx's evaluation there.  With
    // a prior clip too, the controller first plays the prior clip and then switches to clip.
    void ExpectBuiltTemplateMatches(std::string_view clipName = {}, std::string_view priorClipName = {})
    {
        Gem::TGemPtr<XWorldObjectTemplate> pTemplate;
        ASSERT_TRUE(Succeeded(Fbx::BuildWorldObjectTemplate(pEngine, Scene, Fbx::BuildTemplateOptions{}, &pTemplate)));
        Gem::TGemPtr<XWorld> pWorld;
        ASSERT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld, "BuiltTemplateWorld")));
        Gem::TGemPtr<XWorldObject> pInstance;
        ASSERT_TRUE(Succeeded(pWorld->GetSceneGraph()->EmplaceWorldObject(pTemplate, nullptr, &pInstance)));

        std::unique_ptr<ufbx_scene, decltype(&ufbx_free_scene)> posed(nullptr, &ufbx_free_scene);
        if (!clipName.empty())
        {
            const auto itClip = std::find_if(Scene.AnimationClips.begin(), Scene.AnimationClips.end(),
                [clipName](const Fbx::ImportedAnimationClip &c) { return c.Name == clipName; });
            ASSERT_NE(Scene.AnimationClips.end(), itClip) << "missing clip " << clipName;
            const ufbx_anim_stack *pStack = FindStack(clipName);
            ASSERT_NE(nullptr, pStack) << "missing stack for clip " << clipName;
            const float time = ClipKeyTime(*itClip, true);

            ASSERT_NE(nullptr, pInstance->GetAnimationController());
            if (!priorClipName.empty())
            {
                const auto itPrior = std::find_if(Scene.AnimationClips.begin(), Scene.AnimationClips.end(),
                    [priorClipName](const Fbx::ImportedAnimationClip &c) { return c.Name == priorClipName; });
                ASSERT_NE(Scene.AnimationClips.end(), itPrior) << "missing clip " << priorClipName;
                ASSERT_TRUE(Succeeded(pInstance->GetAnimationController()->PlayByName(std::string(priorClipName).c_str(), 0.0f)));
                ASSERT_TRUE(Succeeded(pWorld->Update(ClipKeyTime(*itPrior, true))));
            }
            ASSERT_TRUE(Succeeded(pInstance->GetAnimationController()->PlayByName(std::string(clipName).c_str(), 0.0f)));
            ASSERT_TRUE(Succeeded(pWorld->Update(time)));

            posed.reset(ufbx_evaluate_scene(pRef, pStack->anim, pStack->time_begin + time, nullptr, nullptr));
            ASSERT_NE(nullptr, posed);
        }

        const ufbx_scene *pPosed = posed.get();

        // The instance's scene nodes by name, and its skeleton instances.
        std::unordered_map<std::string, XSceneNode *> sceneNodes;
        std::vector<XSkeletonInstance *> skeletons;
        std::vector<XSceneNode *> stack{ pInstance->GetRootSceneNode() };
        while (!stack.empty())
        {
            XSceneNode *pNode = stack.back();
            stack.pop_back();
            sceneNodes.emplace(pNode->GetName() ? pNode->GetName() : "", pNode);
            for (uint32_t e = 0; e < pNode->GetElementCount(); ++e)
            {
                Gem::TGemPtr<XSkeletonInstance> pSkeleton;
                if (Succeeded(pNode->GetElement(e)->QueryInterface(&pSkeleton)))
                    skeletons.push_back(pSkeleton.Get());
            }
            for (XSceneNode *pChild = pNode->GetFirstChild(); pChild; pChild = pNode->GetNextChild(pChild))
                stack.push_back(pChild);
        }

        // A scene with a skinned mesh builds at least one skeleton.
        const bool anySkin = std::any_of(Scene.Meshes.begin(), Scene.Meshes.end(),
            [](const Fbx::ImportedMesh &m) { return m.Skin.HasSkin; });
        EXPECT_EQ(anySkin, !skeletons.empty());
        EXPECT_EQ(skeletons.size(), pTemplate->GetSkeletonCount());

        // An imported node is a bone of one of the skeletons or a scene node of its own.
        const auto WorldMatrix = [&](size_t ni, Math::FloatMatrix4x4 &world) -> bool
        {
            const std::string &name = Scene.Nodes[ni].Name;
            for (XSkeletonInstance *pSkeleton : skeletons)
            {
                const uint32_t bone = pSkeleton->FindBone(name.c_str());
                if (bone != InvalidIndex)
                {
                    world = pSkeleton->GetBoneMatrix(bone) * pSkeleton->GetAttachedNode()->GetGlobalMatrix();
                    return true;
                }
            }
            const auto it = sceneNodes.find(name);
            if (it == sceneNodes.end())
                return false;
            world = it->second->GetGlobalMatrix();
            return true;
        };

        for (size_t ni = 0; ni < Scene.Nodes.size(); ++ni)
        {
            Math::FloatMatrix4x4 world;
            ASSERT_TRUE(WorldMatrix(ni, world)) << "node " << Scene.Nodes[ni].Name << " missing from the instance";
            if (pPosed)
            {
                const ufbx_node *pNode = RefNode(pPosed, ni);
                ASSERT_NE(nullptr, pNode) << Scene.Nodes[ni].Name;
                EXPECT_LT(RelativeDiff(world, ToRowMatrix(pNode->node_to_world)), kTolerance) << "node " << Scene.Nodes[ni].Name;
            }
            else
            {
                EXPECT_LT(RelativeDiff(world, NodeGlobal(ni)), kTolerance) << "node " << Scene.Nodes[ni].Name;
            }
        }

        // Each skin is bound on the first node that carries its mesh, or that node's socket
        // when the node is a bone.
        for (size_t meshIndex = 0; meshIndex < Scene.Meshes.size(); ++meshIndex)
        {
            const Fbx::ImportedSkin &skin = Scene.Meshes[meshIndex].Skin;
            if (!skin.HasSkin)
                continue;
            const auto itNode = std::find_if(Scene.Nodes.begin(), Scene.Nodes.end(),
                [meshIndex](const Fbx::ImportedNode &n) { return n.MeshIndex == static_cast<int32_t>(meshIndex); });
            if (itNode == Scene.Nodes.end())
                continue;
            const size_t ni = static_cast<size_t>(itNode - Scene.Nodes.begin());

            auto itScene = sceneNodes.find(itNode->Name);
            if (itScene == sceneNodes.end())
                itScene = sceneNodes.find(itNode->Name + "_Socket");
            ASSERT_NE(sceneNodes.end(), itScene) << "mesh node " << itNode->Name;
            XMeshInstance *pMesh = nullptr;
            for (uint32_t e = 0; e < itScene->second->GetElementCount() && !pMesh; ++e)
            {
                Gem::TGemPtr<XMeshInstance> p;
                if (Succeeded(itScene->second->GetElement(e)->QueryInterface(&p)))
                    pMesh = p.Get();
            }
            ASSERT_NE(nullptr, pMesh) << "mesh node " << itNode->Name;
            ASSERT_EQ(skin.InvBindPoses.size(), pMesh->GetSkinBoneCount()) << "mesh node " << itNode->Name;

            std::vector<Math::FloatMatrix4x4> palette(skin.InvBindPoses.size());
            ASSERT_TRUE(Succeeded(pMesh->ComputeSkinMatrices(palette.data(), static_cast<uint32_t>(palette.size()))));
            const ufbx_skin_deformer *pSkin = nullptr;
            if (pPosed)
            {
                const ufbx_node *pMeshNode = RefNode(pPosed, ni);
                ASSERT_TRUE(pMeshNode && pMeshNode->mesh && pMeshNode->mesh->skin_deformers.count > 0);
                pSkin = pMeshNode->mesh->skin_deformers.data[0];
            }
            for (size_t c = 0; c < palette.size(); ++c)
            {
                const size_t bone = static_cast<size_t>(skin.BoneNodeIndices[c]);
                const Math::FloatMatrix4x4 expected = pSkin
                    ? ToRowMatrix(pSkin->clusters.data[c]->geometry_to_world)
                    : skin.InvBindPoses[c] * NodeGlobal(bone);
                EXPECT_LT(RelativeDiff(palette[c], expected), kTolerance)
                    << "cluster " << c << " bone " << Scene.Nodes[bone].Name;
            }
        }
    }

    // Every skin palette entry (InvBind * boneGlobal, as uploaded by the renderer) must
    // match ufbx's geometry_to_world for that cluster.
    void ExpectSkinPalettesMatch(const ufbx_scene *pScene) const
    {
        for (size_t ni = 0; ni < Scene.Nodes.size(); ++ni)
        {
            const int32_t meshIndex = Scene.Nodes[ni].MeshIndex;
            if (meshIndex < 0 || !Scene.Meshes[static_cast<size_t>(meshIndex)].Skin.HasSkin)
                continue;

            const Fbx::ImportedSkin &skin = Scene.Meshes[static_cast<size_t>(meshIndex)].Skin;
            const ufbx_node *pMeshNode = RefNode(pScene, ni);
            ASSERT_TRUE(pMeshNode && pMeshNode->mesh && pMeshNode->mesh->skin_deformers.count > 0);
            const ufbx_skin_deformer *pSkin = pMeshNode->mesh->skin_deformers.data[0];
            ASSERT_EQ(pSkin->clusters.count, skin.InvBindPoses.size());

            for (size_t c = 0; c < skin.InvBindPoses.size(); ++c)
            {
                const int32_t bone = skin.BoneNodeIndices[c];
                ASSERT_GE(bone, 0);
                const Math::FloatMatrix4x4 palette = skin.InvBindPoses[c] * NodeGlobal(static_cast<size_t>(bone));
                EXPECT_LT(RelativeDiff(palette, ToRowMatrix(pSkin->clusters.data[c]->geometry_to_world)), kTolerance)
                    << "cluster " << c << " bone " << Scene.Nodes[static_cast<size_t>(bone)].Name;
            }
        }
    }
};

} // anonymous namespace

TEST(CanvasFbxTest, HierarchyMatchesUfbx)
{
    bool anyLoaded = false;
    for (const char *asset : kAllAssets)
    {
        SCOPED_TRACE(asset);
        ImportedFixture f;
        if (!f.Load(asset))
            continue;
        anyLoaded = true;
        f.ExpectBindPoseGlobalsMatch(f.pRef);
    }
    if (!anyLoaded)
        GTEST_SKIP() << "No FBX assets available";
}

TEST(CanvasFbxTest, BindPoseMatchesUfbx)
{
    bool anyLoaded = false;
    for (const char *asset : kSkinnedAssets)
    {
        SCOPED_TRACE(asset);
        ImportedFixture f;
        if (!f.Load(asset))
            continue;
        anyLoaded = true;
        f.ExpectSkinPalettesUndeformed(f.pRef);
        EXPECT_FALSE(f.HasShearWarning());
    }
    if (!anyLoaded)
        GTEST_SKIP() << "No FBX assets available";
}

// A skinned mesh moved after binding, in a file with no BindPose: the mesh node's bind
// placement comes from the skin alone. Tri and its bone were bound at the origin and saved
// 10 m away, so the mesh must import at the origin, where its skin renders it.
TEST(CanvasFbxTest, SkinnedMeshWithoutBindPoseEntry)
{
    ImportedFixture f;
    ASSERT_TRUE(f.Load("data:MovedSkinNoBindPose.fbx"));
    ASSERT_EQ(0u, f.pRef->poses.count);

    const Math::FloatVector4 tri = f.NodePosition("Tri");
    EXPECT_LT(std::sqrt(tri.X * tri.X + tri.Y * tri.Y + tri.Z * tri.Z), 1e-4f)
        << "Tri at (" << tri.X << ", " << tri.Y << ", " << tri.Z << ")";
    // The 1 m triangle's bounds must surround the origin, not its saved spot 10 m away.
    const Math::AABB &bounds = f.Scene.SceneBounds;
    EXPECT_LT(std::max({ std::abs(bounds.Min.X), std::abs(bounds.Min.Y), std::abs(bounds.Min.Z),
                         std::abs(bounds.Max.X), std::abs(bounds.Max.Y), std::abs(bounds.Max.Z) }), 1.0f + 1e-4f);

    f.ExpectBindPoseGlobalsMatch(f.pRef);
    f.ExpectSkinPalettesUndeformed(f.pRef);
}

// A clip explicitly holds bone B at its bind rotation while B's stored rotation is 30
// degrees away. Playing the clip must keep B at bind, not fall back to the stored rotation.
TEST(CanvasFbxTest, ClipHoldsNodeAtBindPose)
{
    ImportedFixture f;
    ASSERT_TRUE(f.Load("data:ClipHoldsBindPose.fbx"));
    f.ExpectClipMatchesUfbx("Hold");
}

// A clip whose only track is redundant (A held at its bind position) still plays: it holds
// unanimated bone C at its stored rotation, 30 degrees from bind.
TEST(CanvasFbxTest, PoseClipHoldsUnanimatedNode)
{
    ImportedFixture f;
    ASSERT_TRUE(f.Load("data:PoseClipHoldsUnanimatedBone.fbx"));
    f.ExpectClipMatchesUfbx("Pose");
}

// Bone B's bind matrix has shear relative to its non-uniformly scaled parent, which a Canvas
// node's translation, rotation, and scale cannot represent. The importer must say so, and
// the scene bounds must still enclose Rigid (an unskinned mesh under B) where it renders,
// with B's approximated transform.
TEST(CanvasFbxTest, ShearedBindPoseIsReported)
{
    ImportedFixture f;
    ASSERT_TRUE(f.Load("data:ShearedBindPose.fbx"));
    EXPECT_TRUE(f.HasShearWarning("B"));
    EXPECT_FALSE(f.HasShearWarning("P"));
    f.ExpectSceneBoundsMatchHierarchy();
}

// Rest's vertex 2 has an explicit weight of 0 and its vertex 3 has none: both import with
// all-zero weights, so they follow the mesh instance's node, and neither is reported.
// Partial's vertex 2 has weight 0.5: the import reports it and normalises it to 1.
TEST(CanvasFbxTest, SkinWeightSums)
{
    ImportedFixture f;
    ASSERT_TRUE(f.Load("data:SkinWeightSums.fbx"));

    const auto FindMesh = [&](std::string_view name) -> const Fbx::ImportedMesh *
    {
        const auto it = std::find_if(f.Scene.Meshes.begin(), f.Scene.Meshes.end(),
            [&](const Fbx::ImportedMesh &m) { return m.Name == name; });
        return it == f.Scene.Meshes.end() ? nullptr : &*it;
    };
    const auto HasWeightWarning = [&](std::string_view meshName)
    {
        const std::string quoted = "'" + std::string(meshName) + "'";
        return std::any_of(f.Scene.Diagnostics.begin(), f.Scene.Diagnostics.end(), [&](const Fbx::ImportDiag &d)
            {
                return d.Level == Fbx::DiagLevel::Warning && d.Message.find("bone weights") != std::string::npos &&
                       d.Message.find(quoted) != std::string::npos;
            });
    };
    // Counts the corners of mesh whose weights sum to 0 and to 1; every corner must be one or the other.
    const auto CountSums = [](const Fbx::ImportedMesh &mesh, size_t *pZero, size_t *pOne)
    {
        *pZero = *pOne = 0;
        for (const Fbx::ImportedMeshPart &part : mesh.Parts)
        {
            ASSERT_EQ(part.GetVertexCount(), part.SkinVertices.size());
            for (const Fbx::ImportedSkinVertex &sv : part.SkinVertices)
            {
                const float sum = sv.Weights[0] + sv.Weights[1] + sv.Weights[2] + sv.Weights[3];
                if (sum == 0.0f)
                    ++*pZero;
                else if (std::abs(sum - 1.0f) < 1e-5f)
                    ++*pOne;
                else
                    ADD_FAILURE() << mesh.Name << ": corner weights sum to " << sum;
            }
        }
    };

    const Fbx::ImportedMesh *pRest = FindMesh("Rest");
    const Fbx::ImportedMesh *pPartial = FindMesh("Partial");
    ASSERT_NE(nullptr, pRest);
    ASSERT_NE(nullptr, pPartial);

    // Rest's triangles are (0, 1, 2) and (0, 2, 3): vertices 2 and 3 make 3 of its 6 corners.
    size_t zero = 0, one = 0;
    CountSums(*pRest, &zero, &one);
    EXPECT_EQ(3u, zero);
    EXPECT_EQ(3u, one);
    EXPECT_FALSE(HasWeightWarning("Rest"));

    CountSums(*pPartial, &zero, &one);
    EXPECT_EQ(0u, zero);
    EXPECT_EQ(3u, one);
    EXPECT_TRUE(HasWeightWarning("Partial"));
}

// Bone Far is bound 1000 m from the origin and saved 5 mm further out; clip "Move" leaves it
// unanimated. The clip must hold Far at its saved position: the pose comparison may not
// loosen with distance from the origin. (Checked directly: ExpectClipMatchesUfbx compares
// relative to matrix magnitude, which at 1000 m cannot see 5 mm.)
TEST(CanvasFbxTest, UnanimatedNodeFarFromOrigin)
{
    ImportedFixture f;
    ASSERT_TRUE(f.Load("data:FarBoneNearBindPose.fbx"));

    const auto itNode = std::find_if(f.Scene.Nodes.begin(), f.Scene.Nodes.end(),
        [](const Fbx::ImportedNode &n) { return n.Name == "Far"; });
    ASSERT_NE(f.Scene.Nodes.end(), itNode);
    const int32_t farIndex = static_cast<int32_t>(itNode - f.Scene.Nodes.begin());

    const auto itClip = std::find_if(f.Scene.AnimationClips.begin(), f.Scene.AnimationClips.end(),
        [](const Fbx::ImportedAnimationClip &c) { return c.Name == "Move"; });
    ASSERT_NE(f.Scene.AnimationClips.end(), itClip);
    const auto itTrack = std::find_if(itClip->Tracks.begin(), itClip->Tracks.end(),
        [farIndex](const Fbx::ImportedAnimationTrack &t)
        { return t.NodeIndex == farIndex && t.Property == Fbx::ImportedTransformProperty::Translation; });
    ASSERT_NE(itClip->Tracks.end(), itTrack) << "no track holds Far at its saved position";
    ASSERT_EQ(1u, itTrack->Values.size());

    const Math::FloatVector4 d = itTrack->Values[0] - itNode->LocalTransform.Translation;
    EXPECT_NEAR(std::sqrt(Math::DotProduct(d, d)), 0.005f, 0.001f);
}

// Clip "Raise" animates only bone A and clip "Turn" only bone C; both are saved at bind.
// The animation controller playing Raise and then switching to Turn must leave A where Turn
// holds it: its stored pose, not Raise's last pose.
TEST(CanvasFbxTest, SwitchingClipsResetsNodesTheyShare)
{
    ImportedFixture f;
    ASSERT_TRUE(f.Load("data:SwitchClipsDisjointBones.fbx"));
    f.ExpectBuiltTemplateMatches("Turn", "Raise");
    f.ExpectBuiltTemplateMatches("Raise", "Turn");
}

// The tick's clips animate different properties of its bones. After each switch, the animation
// controller must pose every bone as ufbx evaluates the new clip.
TEST(CanvasFbxTest, SwitchingTickClipsMatchesUfbx)
{
    ImportedFixture f;
    if (!f.Load("Tick.fbx"))
        GTEST_SKIP() << "FBX asset not available";
    f.ExpectBuiltTemplateMatches("Bite", "Walk");
    f.ExpectBuiltTemplateMatches("Walk", "Idle");
    f.ExpectBuiltTemplateMatches("Idle", "Bite");
}

// A clip leaves bone C unanimated, and C's stored rotation is 0.25 degrees from bind.
// Playing the clip must hold C at the stored rotation; the small difference is not the
// bind pose.
TEST(CanvasFbxTest, UnanimatedNodeNearBindPose)
{
    ImportedFixture f;
    ASSERT_TRUE(f.Load("data:UnanimatedBoneNearBindPose.fbx"));
    f.ExpectClipMatchesUfbx("Move");
}

// Unit conversion must not leave scale on any node: every local and global scale is 1,
// whether the file came from Blender (x100 object scale folded away) or Maya.
TEST(CanvasFbxTest, NodesHaveUnitScale)
{
    bool anyLoaded = false;
    for (const char *asset : kAllAssets)
    {
        SCOPED_TRACE(asset);
        ImportedFixture f;
        if (!f.Load(asset))
            continue;
        anyLoaded = true;
        for (size_t i = 0; i < f.NodeIndices.size(); ++i)
        {
            const Math::FloatVector4 s = f.Scene.Nodes[i].LocalTransform.Scale;
            EXPECT_NEAR(s.X, 1.0f, 1e-4f) << f.Scene.Nodes[i].Name;
            EXPECT_NEAR(s.Y, 1.0f, 1e-4f) << f.Scene.Nodes[i].Name;
            EXPECT_NEAR(s.Z, 1.0f, 1e-4f) << f.Scene.Nodes[i].Name;

            const Math::FloatMatrix4x4 world = f.NodeGlobal(i);
            for (int row = 0; row < 3; ++row)
            {
                const Math::FloatVector4 axis(world[row][0], world[row][1], world[row][2], 0.0f);
                EXPECT_NEAR(std::sqrt(Math::DotProduct(axis, axis)), 1.0f, 1e-4f)
                    << f.Scene.Nodes[i].Name << " row " << row;
            }
        }
    }
    if (!anyLoaded)
        GTEST_SKIP() << "No FBX assets available";
}

// SceneBounds must describe the hierarchy as imported (the bind pose), not the stored file pose.
TEST(CanvasFbxTest, SceneBoundsMatchImportedHierarchy)
{
    bool anyLoaded = false;
    for (const char *asset : kAllAssets)
    {
        SCOPED_TRACE(asset);
        ImportedFixture f;
        if (!f.Load(asset))
            continue;
        anyLoaded = true;
        f.ExpectSceneBoundsMatchHierarchy();
    }
    if (!anyLoaded)
        GTEST_SKIP() << "No FBX assets available";
}

// Blocky is a roughly 1 m tall character exported from Blender in centimeters.
TEST(CanvasFbxTest, BlenderGeometryIsInMeters)
{
    ImportedFixture f;
    if (!f.Load("Blocky.fbx"))
        GTEST_SKIP() << "FBX asset not available";
    const Math::AABB &bounds = f.Scene.SceneBounds;
    const float height = bounds.Max.Z - bounds.Min.Z;
    EXPECT_GT(height, 0.5f);
    EXPECT_LT(height, 2.0f);
}

// Imported characters must face +X with their left on +Y (the Canvas local basis): the left
// hand sits on the +Y side of the right hand. Both assets face their file's front axis.
static void ExpectLeftHandOnPositiveY(const ImportedFixture &f, std::string_view leftHand, std::string_view rightHand)
{
    const Math::FloatVector4 toLeft = f.NodePosition(leftHand) - f.NodePosition(rightHand);
    EXPECT_GT(toLeft.Y, 0.0f) << "right-to-left hand (" << toLeft.X << ", " << toLeft.Y << ")";
    EXPECT_GT(toLeft.Y, 4.0f * std::abs(toLeft.X)) << "right-to-left hand (" << toLeft.X << ", " << toLeft.Y << ")";
}

// Maya HumanIK character. A second, independent cue: the toes sit on the +X side of the head.
TEST(CanvasFbxTest, MayaCharacterFacesPositiveX)
{
    ImportedFixture f;
    if (!f.Load("ufbx:maya_character_7500_binary.fbx"))
        GTEST_SKIP() << "FBX asset not available";

    ExpectLeftHandOnPositiveY(f, "Character1_LeftHand", "Character1_RightHand");

    const Math::FloatVector4 toes = (f.NodePosition("Character1_LeftToeBase") + f.NodePosition("Character1_RightToeBase")) * 0.5f;
    const Math::FloatVector4 toToes = toes - f.NodePosition("Character1_Head");
    EXPECT_GT(toToes.X, 0.0f) << "head-to-toes (" << toToes.X << ", " << toToes.Y << ")";
    EXPECT_GT(toToes.X, 4.0f * std::abs(toToes.Y)) << "head-to-toes (" << toToes.X << ", " << toToes.Y << ")";
}

// Blender-authored character, modeled facing Blender's Front view (-Y).
TEST(CanvasFbxTest, BlenderCharacterFacesPositiveX)
{
    ImportedFixture f;
    if (!f.Load("Blocky.fbx"))
        GTEST_SKIP() << "FBX asset not available";

    ExpectLeftHandOnPositiveY(f, "Bone.LHand", "Bone.RHand");
}

TEST(CanvasFbxTest, AnimatedSkinMatchesUfbx)
{
    ImportedFixture f;
    if (!f.Load("Blocky.fbx"))
        GTEST_SKIP() << "FBX asset not available";

    f.ExpectClipMatchesUfbx("Walk");
}

// BuildWorldObjectTemplate's template nodes, skeletons, sockets, and skins reproduce the imported bind pose.
TEST(CanvasFbxTest, BuiltTemplateMatchesBindPose)
{
    std::vector<const char *> assets(std::begin(kAllAssets), std::end(kAllAssets));
    assets.insert(assets.end(), std::begin(kSkinnedAssets), std::end(kSkinnedAssets));

    bool anyLoaded = false;
    for (const char *asset : assets)
    {
        SCOPED_TRACE(asset);
        ImportedFixture f;
        if (!f.Load(asset))
            continue;
        anyLoaded = true;
        f.ExpectBuiltTemplateMatches();
    }
    if (!anyLoaded)
        GTEST_SKIP() << "No FBX assets available";
}

// Clips played by a built template's animation controller, on its bones and template nodes,
// pose the instance as ufbx evaluates the clip.
TEST(CanvasFbxTest, BuiltTemplateClipMatchesUfbx)
{
    const std::pair<const char *, const char *> clips[] = {
        { "data:ClipHoldsBindPose.fbx",           "Hold" },
        { "data:PoseClipHoldsUnanimatedBone.fbx", "Pose" },
        { "data:UnanimatedBoneNearBindPose.fbx",  "Move" },
        { "Blocky.fbx",                           "Walk" },
        { "Tick.fbx",                             "Bite" },
        { "Tick.fbx",                             "Idle" },
        { "Tick.fbx",                             "Walk" },
    };
    for (const auto &[asset, clip] : clips)
    {
        SCOPED_TRACE(asset);
        ImportedFixture f;
        if (!f.Load(asset))
            continue;
        f.ExpectBuiltTemplateMatches(clip);
    }
}

} // namespace CanvasUnitTest
