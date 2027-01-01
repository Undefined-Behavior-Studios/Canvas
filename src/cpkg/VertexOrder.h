//================================================================================================
// VertexOrder - orders a triangle list's triangles and vertices for the GPU
//================================================================================================

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace CpkgTool
{

// Reorders the triangles of indices, each three consecutive indices naming vertices below
// vertexCount, so that triangles sharing vertices are close together and the GPU reuses their
// shaded vertices. Each triangle keeps its indices and their order, and so its winding.
void OrderTrianglesForVertexReuse(std::span<uint32_t> indices, size_t vertexCount);

// Renumbers the vertices below vertexCount in the order indices first use them, rewriting
// indices, so the GPU fetches vertices in the order it reads them. Returns each vertex's new
// number; vertices no index uses follow the others, in their order.
std::vector<uint32_t> OrderVerticesByFirstUse(std::span<uint32_t> indices, size_t vertexCount);

} // namespace CpkgTool
