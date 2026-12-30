//================================================================================================
// BundleLayout - a bundle's local assets in append order, and the names they refer to
//================================================================================================

#include "Stages.h"

namespace CpkgTool
{

using Canvas::AssetType;

//------------------------------------------------------------------------------------------------
CBundleLayout::CBundleLayout(const SourceBundle &bundle) :
    m_Bundle(bundle)
{
    m_FirstIndex = int32_t(bundle.Images.size() + bundle.Skyboxes.size() + bundle.Materials.size() + bundle.Meshes.size()
        + bundle.Skins.size() + bundle.SkeletalAnimations.size());

    // The hierarchy assets, in pre-order.
    for (const SourceNode &node : bundle.Nodes)
        AddNode(node, -1);
    for (const SourcePlacement &placement : bundle.Placements)
        AddPlacement(placement, -1);

    // The attachments, each kind in the order of the nodes they attach to.
    for (const Owner &owner : m_Owners)
    {
        for (const SourceMeshInstance &instance : owner.pAttachments->MeshInstances)
            Add(AssetType::MeshInstance, &instance, std::nullopt, owner.Node);
    }
    for (const Owner &owner : m_Owners)
    {
        for (const SourceMeshField &field : owner.pAttachments->MeshFields)
            Add(AssetType::MeshField, &field, field.Name, owner.Node);
    }
    for (const SourceMeshField &field : bundle.MeshFields)
        Add(AssetType::MeshField, &field, field.Name, -1);
    for (const Owner &owner : m_Owners)
    {
        if (owner.pAttachments->Camera)
            Add(AssetType::Camera, &*owner.pAttachments->Camera, std::nullopt, owner.Node);
    }
    for (const Owner &owner : m_Owners)
    {
        if (owner.pAttachments->Light)
            Add(AssetType::Light, &*owner.pAttachments->Light, std::nullopt, owner.Node);
    }

    for (const SourceNamed<SourceClip> &clip : bundle.Clips)
        Add(AssetType::AnimationClip, &clip.Value, &clip.Name, -1);
    if (bundle.World)
        Add(AssetType::WorldSettings, &*bundle.World, std::nullopt, -1);
}

const LocalAsset *CBundleLayout::FindNamed(std::string_view name) const
{
    const auto found = m_Names.find(name);
    return found == m_Names.end() ? nullptr : &GetAsset(found->second);
}

int32_t CBundleLayout::CameraOf(int32_t node) const
{
    for (const LocalAsset &asset : m_Assets)
    {
        if (asset.Type == AssetType::Camera && asset.Reference == node)
            return asset.Index;
    }
    return -1;
}

//------------------------------------------------------------------------------------------------
LocalAsset &CBundleLayout::Add(AssetType type, LocalAsset::Source pSource, const SourceString *pName, int32_t reference)
{
    LocalAsset &asset = m_Assets.emplace_back();
    asset.Type = type;
    asset.pSource = pSource;
    asset.Index = m_FirstIndex + int32_t(m_Assets.size() - 1);
    asset.Reference = reference;
    if (pName)
    {
        asset.pName = pName;
        m_Names.emplace(pName->Text, asset.Index);
    }
    return asset;
}

LocalAsset &CBundleLayout::Add(AssetType type, LocalAsset::Source pSource, const std::optional<SourceString> &name, int32_t reference)
{
    return Add(type, pSource, name ? &*name : nullptr, reference);
}

// Adds a node, then what it holds: its placements and its children.
void CBundleLayout::AddNode(const SourceNode &node, int32_t parent)
{
    const int32_t index = Add(AssetType::TransformNode, &node, node.Name, parent).Index;
    AddAttachments(index, node.Attachments);
}

void CBundleLayout::AddAttachments(int32_t node, const SourceAttachments &attachments)
{
    m_Owners.push_back({ node, &attachments });
    for (const SourcePlacement &placement : attachments.Placements)
        AddPlacement(placement, node);
    for (const SourceNode &child : attachments.Children)
        AddNode(child, node);
}

// Adds a placement, relative to the node or placement at asset index reference, then the
// placements that attach into its nested instance.
void CBundleLayout::AddPlacement(const SourcePlacement &placement, int32_t reference)
{
    const int32_t index = Add(AssetType::Placement, &placement, placement.Name, reference).Index;
    for (const SourcePlacement &attached : placement.Placements)
        AddPlacement(attached, index);
}

} // namespace CpkgTool
