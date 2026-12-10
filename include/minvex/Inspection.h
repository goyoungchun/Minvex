#pragma once

#include <minvex/Scene.h>

namespace lv {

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
