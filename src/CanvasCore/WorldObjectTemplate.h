//================================================================================================
// WorldObjectTemplate
//
// TemplateContent       : the tables of one world object template - shared device resources,
//                         template nodes, the elements on them, skeletons, sockets, and
//                         animation clips.  CreateWorldObjectTemplate validates every index
//                         between tables, so a template's content is always consistent.
//
// CWorldObjectTemplate  : an immutable template.  Its content is fixed when it is created, so
//                         any number of instances (and threads) may read it at once.
//================================================================================================

#pragma once

#include "pch.h"
#include "Engine.h"
#include "Object.h"
#include "Animation.h"
#include "Skeleton.h"

namespace Canvas
{

class CWorldObject;

//------------------------------------------------------------------------------------------------
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable: 4324) // structure padded due to alignment specifier
#endif
struct TemplateNodeData
{
    std::string         Name;
    uint32_t            ParentIndex = InvalidIndex;   // less than the node's own index
    Transform           LocalTransform;               // for a socket, at its bone's rest pose
};

struct TemplateSocketData
{
    uint32_t            NodeIndex     = InvalidIndex;
    uint32_t            SkeletonIndex = InvalidIndex;
    uint32_t            BoneIndex     = InvalidIndex;
    Transform           LocalTransform;               // relative to the bone
};
#ifdef _MSC_VER
#pragma warning(pop)
#endif

struct TemplateMeshData
{
    std::string                         Name;
    uint32_t                            NodeIndex     = InvalidIndex;
    uint32_t                            MeshDataIndex = InvalidIndex;
    uint32_t                            SkeletonIndex = InvalidIndex;
    std::vector<uint32_t>               SkeletonBoneIndices;
    std::vector<Math::FloatMatrix4x4>   InvBindPoses;
};

struct TemplateCameraData
{
    std::string         Name;
    uint32_t            NodeIndex = InvalidIndex;
    CameraDesc          Camera;
};

struct TemplateLightData
{
    std::string         Name;
    uint32_t            NodeIndex = InvalidIndex;
    LightDesc           Light;
};

struct TemplateContent
{
    std::vector<Gem::TGemPtr<XGfxMeshData>> MeshData;
    std::vector<Gem::TGemPtr<XGfxMaterial>> Materials;
    std::vector<Gem::TGemPtr<XGfxSurface>>  Textures;

    std::vector<TemplateNodeData>       Nodes;          // parents first
    std::vector<TemplateMeshData>       Meshes;
    std::vector<TemplateCameraData>     Cameras;
    std::vector<TemplateLightData>      Lights;
    std::vector<TemplateSkeletonData>   Skeletons;
    std::vector<TemplateSocketData>     Sockets;        // one per socket node, in node order
    std::vector<AnimTarget>             AnimTargets;
    std::vector<CAnimationClip>         AnimClips;

    Math::AABB                          Bounds;     // meshes at rest, relative to the instance root
};

//------------------------------------------------------------------------------------------------
class CWorldObjectTemplate :
    public TObject<XWorldObjectTemplate>
{
    TemplateContent m_Content;     // immutable after construction

public:
    BEGIN_GEM_INTERFACE_MAP()
        GEM_INTERFACE_ENTRY(XObject)
        GEM_INTERFACE_ENTRY(XWorldObjectTemplate)
    END_GEM_INTERFACE_MAP()

    // Moves content into the template.
    CWorldObjectTemplate(XEngine *pEngine, TemplateContent &content) :
        TObject(pEngine),
        m_Content(std::move(content))
    {}

    void Initialize() {}
    void Uninitialize() {}

    // Validates desc, copies it into a new template named name, and registers the template with
    // pEngine.  Logs the entry at fault on failure.  ppTemplate is not nullptr.
    static Gem::Result Create(XEngine *pEngine, const WorldObjectTemplateDesc &desc, const char *name,
        XWorldObjectTemplate **ppTemplate);

public: // XWorldObjectTemplate methods
    GEMMETHOD_(uint32_t, GetMeshDataCount)() final
    {
        return static_cast<uint32_t>(m_Content.MeshData.size());
    }

    GEMMETHOD_(XGfxMeshData *, GetMeshData)(uint32_t index) final
    {
        return (index < m_Content.MeshData.size()) ? m_Content.MeshData[index].Get() : nullptr;
    }

    GEMMETHOD_(uint32_t, GetMaterialCount)() final
    {
        return static_cast<uint32_t>(m_Content.Materials.size());
    }

    GEMMETHOD_(XGfxMaterial *, GetMaterial)(uint32_t index) final
    {
        return (index < m_Content.Materials.size()) ? m_Content.Materials[index].Get() : nullptr;
    }

    GEMMETHOD_(uint32_t, GetTextureCount)() final
    {
        return static_cast<uint32_t>(m_Content.Textures.size());
    }

    GEMMETHOD_(XGfxSurface *, GetTexture)(uint32_t index) final
    {
        return (index < m_Content.Textures.size()) ? m_Content.Textures[index].Get() : nullptr;
    }

    GEMMETHOD_(uint32_t, GetNodeCount)() final
    {
        return static_cast<uint32_t>(m_Content.Nodes.size());
    }

    GEMMETHOD_(const char *, GetNodeName)(uint32_t index) final
    {
        return (index < m_Content.Nodes.size()) ? m_Content.Nodes[index].Name.c_str() : nullptr;
    }

    GEMMETHOD_(uint32_t, GetNodeParent)(uint32_t index) final
    {
        return (index < m_Content.Nodes.size()) ? m_Content.Nodes[index].ParentIndex : InvalidIndex;
    }

    GEMMETHOD(GetNodeTransform)(uint32_t index, Transform *pTransform) final
    {
        if (!pTransform)
            return Gem::Result::BadPointer;
        if (index >= m_Content.Nodes.size())
            return Gem::Result::InvalidArg;
        *pTransform = m_Content.Nodes[index].LocalTransform;
        return Gem::Result::Success;
    }

    GEMMETHOD_(uint32_t, GetSkeletonCount)() final
    {
        return static_cast<uint32_t>(m_Content.Skeletons.size());
    }

    GEMMETHOD_(uint32_t, GetCameraCount)() final
    {
        return static_cast<uint32_t>(m_Content.Cameras.size());
    }

    GEMMETHOD_(uint32_t, GetAnimationClipCount)() final
    {
        return static_cast<uint32_t>(m_Content.AnimClips.size());
    }

    GEMMETHOD_(const char *, GetAnimationClipName)(uint32_t index) final
    {
        return (index < m_Content.AnimClips.size()) ? m_Content.AnimClips[index].Name.c_str() : nullptr;
    }

    GEMMETHOD_(Math::AABB, GetBounds)() final
    {
        return m_Content.Bounds;
    }

    // Makes an instance in pObject, a world object with its root node alone, the instance root:
    // the nodes and elements of the template, template node i as its node i + 1, and, when the
    // template has clips, the instance's animation controller, which pObject holds.
    Gem::Result Instantiate(CWorldObject *pObject);
};

}
