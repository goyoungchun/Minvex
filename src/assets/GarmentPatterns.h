#pragma once

#include <minvex/Garment.h>

namespace lv::detail {

struct GarmentSection {
    float X, Z, Width, Depth; // Centre and radii.
};

struct GarmentFigure {
    const MeshData& BodyMesh;
    EvaluatedPose Pose;
    const SkeletonAsset& Skeleton;
    float Height, Shoulder, Waist, Hip, Crotch;

    explicit GarmentFigure(const ModelAsset& body);
    Vec3 Joint(std::string_view name) const;
    GarmentSection Section(float y, int side = 0) const;
    GarmentSection Arm(float x) const;
    Bounds Foot(int side) const;
};

struct GarmentPattern {
    MeshData Mesh;
    std::vector<std::uint32_t> Pins;
    float ShoeLengthMm = 0;
};

GarmentPattern CutGarment(const GarmentFigure& figure, const GarmentSpec& spec);
void FinishGarmentMesh(MeshData& mesh);

} // namespace lv::detail
