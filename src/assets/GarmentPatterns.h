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
    struct SleeveVertex { std::uint32_t Index; int Side; std::uint32_t Armhole; };
    MeshData Mesh;
    std::vector<std::uint32_t> Pins;
    float ShoeLengthMm = 0;
    std::vector<std::uint32_t> ChestAnchors;
    std::vector<std::int8_t> TrouserLegs; // Positive/negative leg ownership, zero for the shared waist and crotch.
    std::vector<SleeveVertex> Sleeves; // Armhole is the shared seam vertex on this lengthwise row.
};

GarmentPattern CutGarment(const GarmentFigure& figure, const GarmentSpec& spec);
void FinishGarmentMesh(MeshData& mesh,bool smoothSeams = false);
MeshData FitAuthoredGarment(const GarmentSpec& spec,const GarmentFigure& figure,const ModelAsset& body,
                            const GarmentPattern& pattern,GarmentSimulationMesh* simulation,float& heelLift);

} // namespace lv::detail
