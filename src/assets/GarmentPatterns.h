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
    GarmentSection LowerBounds(float y,int side=0) const;
    std::vector<Vec3> LowerRing(float y,unsigned sides,float gap,float width=1.f) const;
    GarmentSection Arm(float x) const;
    Bounds Foot(int side) const;
};

float GradedRadius(float bodyRadius,float width,float ease);

struct GarmentPattern {
    struct SleeveVertex { std::uint32_t Index; int Side; std::uint32_t Armhole; };
    MeshData Mesh;
    std::vector<std::uint32_t> Pins;
    float ShoeLengthMm = 0;
    std::vector<std::uint32_t> ChestAnchors;
    std::vector<std::int8_t> TrouserLegs; // Positive/negative leg ownership, zero for the shared waist and crotch.
    std::vector<SleeveVertex> Sleeves; // Armhole is the shared seam vertex on this lengthwise row.
    float PanelJoinY = 0; // Dress waist, trouser fork or cloak neckline.
};

struct PatternScale {
    float Width, Length, Sleeve;
    bool Sweatshirt, Joggers, DenimShorts;
};
PatternScale GradePattern(const GarmentSpec& spec);

inline float CloakCollarY(const GarmentFigure& figure) { return figure.Joint("Neck").Y+.008f*figure.Height; }
float DressWaist(const MeshData& mesh,std::span<const Vec3> points,const Bounds& bounds);
float DressSkirtRatio(const ModelAsset& source);
GarmentPattern CutGarment(const GarmentFigure& figure, const GarmentSpec& spec);
struct SkirtCut { float Length, Flare; };
SkirtCut MeasureSkirt(const ModelAsset& source,float waistWidth,SkirtCut fallback);
void FinishGarmentMesh(MeshData& mesh,bool smoothSeams = false);
void FitCloseFabric(MeshData& mesh,const MeshData& body,float gap);
void ClearLowerPanels(MeshData& mesh,const MeshData& body,float size);
MeshData FitAuthoredGarment(const GarmentSpec& spec,const GarmentFigure& figure,const ModelAsset& body,
                            const GarmentPattern& pattern,GarmentSimulationMesh* simulation);

} // namespace lv::detail
