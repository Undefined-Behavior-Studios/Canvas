//================================================================================================
// VertexOrder - orders a triangle list's triangles and vertices for the GPU
//
// See VertexOrder.h. The triangle order is Tom Forsyth's "Linear-Speed Vertex Cache
// Optimisation": it simulates a cache of recently used vertices, scores each vertex by its place
// in the cache and by how few triangles still use it, and emits next the triangle whose vertices
// score highest.
//================================================================================================

#include "VertexOrder.h"

namespace CpkgTool
{

namespace
{

// The vertices the simulated cache holds
constexpr size_t kCacheSize = 32;

// A vertex's score: higher in the cache, and with fewer triangles left to use it, scores higher.
// The last triangle's three vertices score alike, so the next triangle need not share an edge
// with it. A vertex no triangle still uses scores nothing.
float VertexScore(int32_t cachePosition, uint32_t remaining)
{
    if (remaining == 0)
        return -1.0f;
    float score = 0.0f;
    if (cachePosition >= 0)
    {
        if (cachePosition < 3)
            score = 0.75f;
        else
            score = std::pow(1.0f - float(cachePosition - 3) / float(kCacheSize - 3), 1.5f);
    }
    return score + 2.0f / std::sqrt(float(remaining));
}

} // namespace

//------------------------------------------------------------------------------------------------
void OrderTrianglesForVertexReuse(std::span<uint32_t> indices, size_t vertexCount)
{
    const size_t triangleCount = indices.size() / 3;
    if (triangleCount < 2)
        return;

    // Each vertex's triangles, those not yet emitted first: vertex v's are
    // triangles[first[v], first[v] + remaining[v]). A triangle is listed once per corner, so a
    // triangle that repeats a vertex is in that vertex's list once for each corner it names.
    std::vector<uint32_t> first(vertexCount + 1, 0);
    for (const uint32_t index : indices)
        ++first[index + 1];
    for (size_t v = 0; v < vertexCount; ++v)
        first[v + 1] += first[v];
    std::vector<uint32_t> remaining(vertexCount, 0);
    std::vector<uint32_t> triangles(indices.size());
    for (size_t t = 0; t < triangleCount; ++t)
    {
        for (size_t corner = 0; corner < 3; ++corner)
        {
            const uint32_t v = indices[t * 3 + corner];
            triangles[first[v] + remaining[v]++] = uint32_t(t);
        }
    }

    std::vector<int32_t> cachePosition(vertexCount, -1);
    std::vector<float> vertexScore(vertexCount);
    for (size_t v = 0; v < vertexCount; ++v)
        vertexScore[v] = VertexScore(-1, remaining[v]);
    auto triangleScore = [&](size_t t)
    {
        return vertexScore[indices[t * 3]] + vertexScore[indices[t * 3 + 1]] + vertexScore[indices[t * 3 + 2]];
    };

    std::vector<bool> emitted(triangleCount, false);
    size_t best = 0;
    float bestScore = -1.0f;
    for (size_t t = 0; t < triangleCount; ++t)
    {
        const float score = triangleScore(t);
        if (score > bestScore)
        {
            best = t;
            bestScore = score;
        }
    }

    std::vector<uint32_t> ordered;
    ordered.reserve(indices.size());
    std::vector<uint32_t> cache;
    std::vector<uint32_t> nextCache;
    size_t unemitted = 0;   // no triangle before it remains
    for (size_t emittedCount = 0; emittedCount < triangleCount; ++emittedCount)
    {
        emitted[best] = true;
        const uint32_t *pCorners = &indices[best * 3];
        ordered.insert(ordered.end(), pCorners, pCorners + 3);

        // The triangle leaves its vertices' lists of triangles left to emit
        for (size_t corner = 0; corner < 3; ++corner)
        {
            const uint32_t v = pCorners[corner];
            uint32_t *pFirst = &triangles[first[v]];
            uint32_t *pLast = pFirst + remaining[v] - 1;
            *std::find(pFirst, pLast + 1, uint32_t(best)) = *pLast;
            --remaining[v];
        }

        // Its vertices move to the front of the cache, and the vertices pushed past its end
        // leave it
        nextCache.clear();
        for (size_t corner = 0; corner < 3; ++corner)
        {
            if (std::find(nextCache.begin(), nextCache.end(), pCorners[corner]) == nextCache.end())
                nextCache.push_back(pCorners[corner]);
        }
        for (const uint32_t v : cache)
        {
            if (std::find(nextCache.begin(), nextCache.end(), v) == nextCache.end())
                nextCache.push_back(v);
        }
        for (size_t i = 0; i < nextCache.size(); ++i)
        {
            const uint32_t v = nextCache[i];
            cachePosition[v] = i < kCacheSize ? int32_t(i) : -1;
            vertexScore[v] = VertexScore(cachePosition[v], remaining[v]);
        }

        // The next triangle is the best that uses a vertex whose score changed, or else the
        // first one left
        bestScore = -1.0f;
        for (const uint32_t v : nextCache)
        {
            for (uint32_t i = first[v]; i < first[v] + remaining[v]; ++i)
            {
                const float score = triangleScore(triangles[i]);
                if (score > bestScore)
                {
                    best = triangles[i];
                    bestScore = score;
                }
            }
        }
        if (bestScore < 0.0f)
        {
            while (unemitted < triangleCount && emitted[unemitted])
                ++unemitted;
            best = unemitted;
        }

        nextCache.resize(std::min(nextCache.size(), kCacheSize));
        cache.swap(nextCache);
    }
    std::copy(ordered.begin(), ordered.end(), indices.begin());
}

//------------------------------------------------------------------------------------------------
std::vector<uint32_t> OrderVerticesByFirstUse(std::span<uint32_t> indices, size_t vertexCount)
{
    constexpr uint32_t kUnused = UINT32_MAX;
    std::vector<uint32_t> renumbered(vertexCount, kUnused);
    uint32_t next = 0;
    for (uint32_t &index : indices)
    {
        if (renumbered[index] == kUnused)
            renumbered[index] = next++;
        index = renumbered[index];
    }
    for (uint32_t &number : renumbered)
    {
        if (number == kUnused)
            number = next++;
    }
    return renumbered;
}

} // namespace CpkgTool
