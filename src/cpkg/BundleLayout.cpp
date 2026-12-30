//================================================================================================
// BundleLayout - the tables of a bundle's model, and the names they refer to
//================================================================================================

#include "Stages.h"

namespace CpkgTool
{

//------------------------------------------------------------------------------------------------
CBundleLayout::CBundleLayout(const SourceBundle &bundle) :
    m_Bundle(bundle)
{
    // The nodes in pre-order, and the placements in the order the nodes and the bundle hold them,
    // each followed by the placements that attach into its nested instance.
    for (const SourceNode &node : bundle.Nodes)
        AddNode(node, -1);
    for (const SourcePlacement &placement : bundle.Placements)
        AddPlacement(placement, -1);

    // The attachments, each kind in the order of the nodes they attach to.
    for (const Owner &owner : m_Owners)
    {
        for (const SourceMeshInstance &instance : owner.pAttachments->MeshInstances)
            Add(ModelTable::MeshInstances, &instance, nullptr, owner.Node);
    }
    for (const Owner &owner : m_Owners)
    {
        for (const SourceMeshField &field : owner.pAttachments->MeshFields)
            Add(ModelTable::MeshFields, &field, field.Name, owner.Node);
    }
    for (const SourceMeshField &field : bundle.MeshFields)
        Add(ModelTable::MeshFields, &field, field.Name, -1);
    for (const Owner &owner : m_Owners)
    {
        if (owner.pAttachments->Camera)
            Add(ModelTable::Cameras, &*owner.pAttachments->Camera, nullptr, owner.Node);
    }
    for (const Owner &owner : m_Owners)
    {
        if (owner.pAttachments->Light)
            Add(ModelTable::Lights, &*owner.pAttachments->Light, nullptr, owner.Node);
    }

    for (const SourceNamed<SourceClip> &clip : bundle.Clips)
        Add(ModelTable::Clips, &clip.Value, &clip.Name, -1);
}

bool CBundleLayout::HasModel() const
{
    return std::any_of(m_Tables.begin(), m_Tables.end(), [](const std::vector<ModelEntry> &table) { return !table.empty(); });
}

const ModelEntry *CBundleLayout::FindNamed(std::string_view name) const
{
    const auto found = m_Names.find(name);
    return found == m_Names.end() ? nullptr : &GetEntry(found->second.first, found->second.second);
}

int32_t CBundleLayout::CameraOf(int32_t node) const
{
    for (const ModelEntry &camera : GetTable(ModelTable::Cameras))
    {
        if (camera.Reference == node)
            return camera.Index;
    }
    return -1;
}

//------------------------------------------------------------------------------------------------
ModelEntry &CBundleLayout::Add(ModelTable table, ModelEntry::Source pSource, const SourceString *pName, int32_t reference)
{
    std::vector<ModelEntry> &entries = m_Tables[size_t(table)];
    ModelEntry &entry = entries.emplace_back();
    entry.Table = table;
    entry.pSource = pSource;
    entry.Index = int32_t(entries.size() - 1);
    entry.Reference = reference;
    if (pName)
    {
        entry.pName = pName;
        m_Names.emplace(pName->Text, std::pair(table, entry.Index));
    }
    return entry;
}

ModelEntry &CBundleLayout::Add(ModelTable table, ModelEntry::Source pSource, const std::optional<SourceString> &name, int32_t reference)
{
    return Add(table, pSource, name ? &*name : nullptr, reference);
}

// Adds a node, then what it holds: its placements and its children.
void CBundleLayout::AddNode(const SourceNode &node, int32_t parent)
{
    const int32_t index = Add(ModelTable::Nodes, &node, node.Name, parent).Index;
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

// Adds a placement, relative to the node or placement at index reference, then the placements
// that attach into its nested instance.
void CBundleLayout::AddPlacement(const SourcePlacement &placement, int32_t reference)
{
    const int32_t index = Add(ModelTable::Placements, &placement, placement.Name, reference).Index;
    for (const SourcePlacement &attached : placement.Placements)
        AddPlacement(attached, index);
}

} // namespace CpkgTool
