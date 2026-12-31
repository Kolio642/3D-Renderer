#include "BVH.h"

#include <algorithm>
#include <chrono>
#include <iostream>
#include <limits>

#include <glm/glm.hpp>

namespace 
{
    inline float HalfSurfaceArea(const glm::vec3 &bMin, const glm::vec3 &bMax)
    {
        glm::vec3 d = glm::max(bMax - bMin, glm::vec3(0.0f));
        return d.x * d.y + d.y * d.z + d.z * d.x;
    }
}

void BVH::Clear()
{
    nodeCount.store(0, std::memory_order_relaxed);
    nodes.clear();
    sortedIndices.clear();
}

void BVH::Build(const std::vector<app::RTTriangle> &tris,
                const std::atomic<bool> &cancel,
                std::atomic<float> &progress)
{
    Clear();

    const size_t total = tris.size();
    if (total == 0)
    {
        progress.store(1.0f, std::memory_order_relaxed);
        return;
    }

    auto startTime = std::chrono::steady_clock::now();

    nodes.reserve(total * 2);
    sortedIndices.resize(total);

    BuildContext ctx{tris, {}, {}, {}, cancel, progress, 0, 0};
    ctx.triMin.resize(total);
    ctx.triMax.resize(total);
    ctx.triCentroid.resize(total);

    // Precompute per-triangle AABB and centroid once so recursion never re-reads all 3 vertices
    for (uint32_t i = 0; i < total; i++)
    {
        if (cancel.load(std::memory_order_relaxed))
        {
            Clear();
            return;
        }

        const auto &t = tris[i];
        ctx.triMin[i] = glm::min(glm::min(t.v0, t.v1), t.v2);
        ctx.triMax[i] = glm::max(glm::max(t.v0, t.v1), t.v2);
        ctx.triCentroid[i] = (t.v0 + t.v1 + t.v2) / 3.0f;
        sortedIndices[i] = static_cast<uint32_t>(i);
    }

    BuildRecursive(ctx, 0, static_cast<uint32_t>(total));

    if (cancel.load(std::memory_order_relaxed))
    {
        Clear();
        return;
    }

    progress.store(1.0f, std::memory_order_relaxed);

    auto endTime = std::chrono::steady_clock::now();
    double ms = std::chrono::duration<double, std::milli>(endTime - startTime).count();
    std::cout << "[BVH] Built " << nodes.size() << " nodes for "
              << total << " triangles in " << ms << " ms\n";
}

int32_t BVH::BuildRecursive(BuildContext &ctx, uint32_t start, uint32_t count)
{
    if (ctx.cancel.load(std::memory_order_relaxed))
        return -1;

    // Pre-allocate the node before recursing so node[0] is always the root;
    // indexing by nodeIdx (never holding pointers/references) keeps recursion safe if nodes grows
    const int32_t nodeIdx = static_cast<int32_t>(nodes.size());
    nodes.push_back(app::GPUBVHNode{});
    nodeCount.store(nodes.size(), std::memory_order_relaxed);

    // Compute tight AABB enclosing all triangles in [start, start + count)
    glm::vec3 bMin(std::numeric_limits<float>::max());
    glm::vec3 bMax(std::numeric_limits<float>::lowest());
    glm::vec3 cMin(std::numeric_limits<float>::max());
    glm::vec3 cMax(std::numeric_limits<float>::lowest());
    for (uint32_t i = 0; i < count; i++)
    {
        const uint32_t triIdx = sortedIndices[start + i];
        bMin = glm::min(bMin, ctx.triMin[triIdx]);
        bMax = glm::max(bMax, ctx.triMax[triIdx]);
        cMin = glm::min(cMin, ctx.triCentroid[triIdx]);
        cMax = glm::max(cMax, ctx.triCentroid[triIdx]);
    }

    nodes[nodeIdx].boundsMin = glm::vec4(bMin, 0.0f);
    nodes[nodeIdx].boundsMax = glm::vec4(bMax, 0.0f);

    auto makeLeaf = [&]() -> int32_t
    {
        nodes[nodeIdx].leftChild = -1;
        nodes[nodeIdx].rightChild = -1;
        nodes[nodeIdx].triangleStart = static_cast<int32_t>(start);
        nodes[nodeIdx].triangleCount = static_cast<int32_t>(count);

        ctx.placedTriangles += count;
        const size_t total = ctx.tris.size();
        if(ctx.placedTriangles - ctx.lastReportedTriangles >= 256 || ctx.placedTriangles == total)
        {
            ctx.lastReportedTriangles = ctx.placedTriangles;
            ctx.progress.store(static_cast<float>(ctx.placedTriangles) / static_cast<float>(total), std::memory_order_relaxed);
        }
        
        return nodeIdx;
    };

    // Leaf node base case
    if (count <= MAX_LEAF_SIZE)
    {
        return makeLeaf();
    }

    // Evaluate 12-bin Surface Area Heuristic across all 3 axes (linear O(N) per node vs O(N log N) full sort)
    constexpr int NUM_BINS = 12;
    struct Bin
    {
        glm::vec3 bMin{std::numeric_limits<float>::max()};
        glm::vec3 bMax{std::numeric_limits<float>::lowest()};
        uint32_t count = 0;
    };

    int bestAxis = -1;
    int bestSplitBin = -1;
    float bestCost = std::numeric_limits<float>::max();
    float bestCMin = 0.0f;
    float bestScale = 0.0f;

    for(int axis = 0; axis < 3; axis++)
    {
        float axisExtent = cMax[axis] - cMin[axis];
        if(axisExtent <= 1e-6f)
            continue;

        Bin bins[NUM_BINS];
        float scale = static_cast<float>(NUM_BINS) / axisExtent;

        for(uint32_t i = 0; i < count; i++)
        {
            const uint32_t triIdx = sortedIndices[start + i];
            int binIdx = static_cast<int>((ctx.triCentroid[triIdx][axis] - cMin[axis]) * scale);
            binIdx = std::clamp(binIdx, 0, NUM_BINS - 1);
            bins[binIdx].bMin = glm::min(bins[binIdx].bMin, ctx.triMin[triIdx]);
            bins[binIdx].bMax = glm::max(bins[binIdx].bMax, ctx.triMax[triIdx]);
            bins[binIdx].count++;
        }

        // Prefix sweep: left bounds & area for splitting after bin k
        float leftArea[NUM_BINS - 1]{};
        uint32_t leftCount[NUM_BINS - 1]{};
        glm::vec3 runMin(std::numeric_limits<float>::max());
        glm::vec3 runMax(std::numeric_limits<float>::lowest());
        uint32_t runCount = 0;
        for(int k = 0; k < NUM_BINS - 1; k++)
        {
            if(bins[k].count > 0)
            {
                runMin = glm::min(runMin, bins[k].bMin);
                runMax = glm::max(runMax, bins[k].bMax);
                runCount += bins[k].count;
            }
            leftCount[k] = runCount;
            leftArea[k] = (runCount > 0) ? HalfSurfaceArea(runMin, runMax) : 0.0f;
        }

        // Suffix sweep: combine with right bounds & pick lowest SAH cost
        runMin = glm::vec3(std::numeric_limits<float>::max());
        runMax = glm::vec3(std::numeric_limits<float>::lowest());
        runCount = 0;
        for(int k = NUM_BINS - 2; k >= 0; k--)
        {
            const int rIdx = k + 1;
            if(bins[rIdx].count > 0)
            {
                runMin = glm::min(runMin, bins[rIdx].bMin);
                runMax = glm::max(runMax, bins[rIdx].bMax);
                runCount += bins[rIdx].count;
            }
            if(leftCount[k] == 0 || runCount == 0)
                continue;

            float cost = leftArea[k] * static_cast<float>(leftCount[k]) + HalfSurfaceArea(runMin, runMax) * static_cast<float>(runCount);
            if(cost < bestCost)
            {
                bestCost = cost;
                bestAxis = axis;
                bestSplitBin = k;
                bestCMin = cMin[axis];
                bestScale = scale;
            }
        }
    }

    // Stop early on small leaves when splitting (traversal overhead + child tests) costs more than testing directly
    float parentArea = HalfSurfaceArea(bMin, bMax);
    float leafCost = parentArea * static_cast<float>(count);
    float splitCost = 0.5f * parentArea + bestCost;
    if (bestAxis != -1 && count <= 8 && splitCost >= leafCost)
        return makeLeaf();

    uint32_t mid = start + count / 2;
    if (bestAxis != -1)
    {
        auto midIter = std::partition(
            sortedIndices.begin() + start,
            sortedIndices.begin() + start + count,
            [&](uint32_t triIdx)
            {
                int binIdx = static_cast<int>((ctx.triCentroid[triIdx][bestAxis] - bestCMin) * bestScale);
                binIdx = std::clamp(binIdx, 0, NUM_BINS - 1);
                return binIdx <= bestSplitBin;
            });
        mid = static_cast<uint32_t>(std::distance(sortedIndices.begin(), midIter));
        if (mid == start || mid == start + count)
            mid = start + count / 2;
    }
    else if (count <= 16)
    {
        return makeLeaf();
    }

    const uint32_t leftCount = mid - start;
    const uint32_t rightCount = count - leftCount;

    const int32_t leftChild = BuildRecursive(ctx, start, leftCount);
    if (leftChild < 0)
        return -1;

    const int32_t rightChild = BuildRecursive(ctx, mid, rightCount);
    if (rightChild < 0)
        return -1;

    nodes[nodeIdx].leftChild = leftChild;
    nodes[nodeIdx].rightChild = rightChild;
    nodes[nodeIdx].triangleStart = 0;
    nodes[nodeIdx].triangleCount = 0;

    return nodeIdx;
}