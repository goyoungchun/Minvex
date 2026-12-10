#pragma once

#include <minvex/Asset.h>
#include <minvex/Result.h>

namespace lv {

enum class PartChange : std::uint8_t {
    None=0, Added=1, Removed=2, Moved=4, Mesh=8, Material=16, Unresolved=32
};
constexpr bool HasPartChange(PartChange value,PartChange flag) noexcept {
    return (static_cast<unsigned>(value)&static_cast<unsigned>(flag))!=0;
}

struct ComparedPart {
    std::size_t Index=0; // ModelAsset::Parts index in this revision.
    Bounds MeshBounds;  // LOD0 bounds in mesh space.
    Mat4 Transform;     // Imported placement in model space.
};

struct ModelPartComparison {
    std::string Name;
    std::optional<ComparedPart> Before,After;
    PartChange Changes=PartChange::None;
};

struct ModelComparisonOptions {
    float PositionTolerance=.0001f; // Per-axis absolute tolerance in model units.
    float LinearTolerance=.00001f;  // Basis matrix tolerance relative to max(1, |a|, |b|).
};

// CPU-only comparison of immutable, imported reference models. Part indices identify
// occurrences in the supplied revisions. Rows list After occurrences first, followed
// by unmatched Before occurrences. An unresolved row belongs to just one revision.
Result<std::vector<ModelPartComparison>> CompareModelVersions(const ModelAsset& before,const ModelAsset& after,
                                                             const ModelComparisonOptions& options={});

} // namespace lv
