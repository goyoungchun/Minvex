#pragma once

#include <minvex/Asset.h>

#include <unordered_map>

namespace lv::detail {

// One leaf covers a contiguous run of source triangles. Left-to-right traversal
// preserves the archive's triangle numbers and tie breaking on shared edges.
class SurfaceIndexCache {
public:
    static constexpr std::size_t TrianglesPerLeaf = 32;
    static constexpr std::size_t MaxBounds = (16 * 1024 * 1024) / sizeof(Bounds);
    static constexpr std::size_t MaxEntries = 1024;
    static std::size_t Leaves(std::size_t triangles) {
        return (triangles + TrianglesPerLeaf - 1) / TrianglesPerLeaf;
    }
    const std::vector<Bounds>& Get(const ModelHandle& owner, const MeshData& mesh);

private:
    struct Entry {
        std::weak_ptr<const ModelAsset> Owner;
        std::vector<Bounds> Nodes;
        std::uint64_t LastUse;
    };
    std::unordered_map<const MeshData*, Entry> entries_;
    std::size_t used_ = 0;
    std::uint64_t sequence_ = 0;
};

} // namespace lv::detail
