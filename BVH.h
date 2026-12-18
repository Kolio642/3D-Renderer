#pragma once

#include "Types.h"

#include <atomic>
#include <cstdint>
#include <vector>

class BVH
{
public:
    static constexpr uint32_t MAX_LEAF_SIZE = 4;

    void Build(const std::vector<app::RTTriangle> &tris,
               const std::atomic<bool>& cancel,
               std::atomic<float>& progress);

    void Clear();

    const std::vector<app::GPUBVHNode>& GetNodes() const {return nodes; }
    const std::vector<uint32_t>& GetSortedIndices() const { return sortedIndices; }
    size_t GetNodeCount() const { return nodeCount.load(std::memory_order_relaxed); }

private:
    struct BuildContext
    {
        const std::vector<app::RTTriangle>& tris;
        std::vector<glm::vec3> triMin;
        std::vector<glm::vec3> triMax;
        std::vector<glm::vec3> triCentroid;

        const std::atomic<bool>& cancel;
        std::atomic<float>& progress;
        size_t placedTriangles = 0;
        size_t lastReportedTriangles = 0;
    };
    
    int32_t BuildRecursive(BuildContext& ctx, uint32_t start, uint32_t count);

    std::vector<app::GPUBVHNode> nodes;
    std::vector<uint32_t> sortedIndices;
    std::atomic<size_t> nodeCount{0};
};