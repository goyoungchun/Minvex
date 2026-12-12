#pragma once

#include <minvex/Scene.h>

#include <compare>
#include <span>

namespace lv {

struct AssemblyPartRef {
    ObjectId Object = NoObject;
    std::size_t Part = 0; // Occurrence index in ModelAsset::Parts.
    auto operator<=>(const AssemblyPartRef&) const = default;
};

struct AssemblyPartPair {
    AssemblyPartRef First, Second;
    auto operator<=>(const AssemblyPartPair&) const = default;
};

struct AssemblyCrossing { Vec3 Start, End; }; // World meters.

struct AssemblyInterference {
    AssemblyPartPair Parts;
    std::vector<AssemblyCrossing> Crossings;
    bool MoreCrossings = false;
};

inline constexpr std::size_t MaxAssemblyInspectionPairs = 32768;
inline constexpr std::size_t MaxAssemblyInspectionTriangles = 250000;
inline constexpr std::size_t MaxAssemblyCrossingsPerPair = 8;

struct AssemblyInterferenceOptions {
    double MinimumCrossingMeters = .0001;
    std::size_t MaxTrianglePairTests = 1000000;
};

// Read-only CPU query on the Scene owner thread. Tests noncoplanar LOD0 surface
// crossings at the current rigid placement. Visibility, section and isolation
// affect presentation only. Duplicates and reversed pairs are coalesced.
// Successful reports contain the crossing pairs in canonical order and own their
// witnesses. A work limit or unsupported geometry returns an error for the query.
Result<std::vector<AssemblyInterference>> InspectAssemblyInterference(
    const Scene& scene, std::span<const AssemblyPartPair> pairs,
    const AssemblyInterferenceOptions& options = {});

struct InspectionView {
    Camera CameraPose;
    std::optional<std::size_t> IsolatedPart;
    std::optional<SectionPlane> Section;
    std::array<Vec3,2> Points{};
    std::size_t PointCount = 0;
};

// Binds to one Scene object on the Scene owner thread. The caller owns the Scene.
// If the object is removed or its model is replaced, bind a new inspection.
class AssemblyInspection {
public:
    AssemblyInspection(Scene& scene, ObjectId object);
    std::size_t PartCount() const noexcept { return model_->Parts.size(); }
    std::string PartName(std::size_t part) const;
    void Isolate(std::optional<std::size_t> part);
    void SetSection(std::optional<SectionPlane> plane);

    std::optional<SurfaceHit> Pick(const Ray& ray) const;
    // A hit appends a point. The third hit starts a fresh measurement; misses keep it.
    std::optional<SurfaceHit> Measure(const Ray& ray);
    void ClearMeasurement() noexcept { pointCount_ = 0; }
    std::span<const Vec3> Points() const noexcept { return {points_.data(),pointCount_}; }
    std::optional<double> Distance() const noexcept;

    InspectionView Capture() const;
    void Restore(const InspectionView& view);
    // Versioned sidecar for the same imported model and instance world transform.
    Result<void> Save(const std::filesystem::path& path) const;
    Result<void> Load(const std::filesystem::path& path);

private:
    const SceneObject& Object() const;
    Scene& scene_;
    ObjectId object_;
    ModelHandle model_;
    std::array<Vec3,2> points_{};
    std::size_t pointCount_ = 0;
};

} // namespace lv
