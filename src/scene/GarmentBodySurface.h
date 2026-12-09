#pragma once

#include <minvex/Scene.h>

namespace lv::detail {

std::vector<Mat4> GarmentSkinPalette(const ModelAsset& body, const EvaluatedPose& pose);
Vec3 GarmentSkinPoint(const Vertex& vertex, std::span<const Mat4> palette);

struct BodyContact {
    Vec3 Surface;
    float Depth;
};

struct LayerContact {
    Vec3 Surface, Normal;
    std::array<std::uint32_t,3> Triangle;
    std::array<float,3> Weights;
};

// Cross sections enclose both thighs, including the span between them.
struct SkirtEnvelope {
    static constexpr unsigned Sectors=32, Rows=40;
    Vec3 Origin, Up, Side, Forward;
    float Bottom, Step, Gap;
    std::array<std::array<float,Sectors>,Rows> Support;
    Vec3 Project(Vec3 point) const;
};

class GarmentContactSurface {
public:
    GarmentContactSurface(const ModelAsset& body, std::span<const Mat4> palette, const Mat4& world);
    GarmentContactSurface(const MeshData& mesh, const ClothSurface& surface);
    GarmentContactSurface(std::span<const std::uint32_t> indices, std::span<const Vec3> points, bool mirrored = false);
    GarmentContactSurface(std::span<const std::array<std::uint32_t,3>> triangles, std::span<const Vec3> points,
                          bool mirrored, Bounds region);
    void PrepareDenseContact();
    SkirtEnvelope FitSkirtEnvelope(Vec3 hip,Vec3 up,Vec3 side,float legLength,float gap) const;
    std::optional<BodyContact> Penetration(Vec3 point, float maxSearchDistance, float tolerance = 0) const;
    float OutermostDistance(Vec3 origin, Vec3 direction, float reach, bool ignoreArms = false) const;
    std::optional<LayerContact> ContactWithOuterLayer(Vec3 point, float thickness, bool outside = true) const;
    GarmentLayerContactReport Intersections(const GarmentContactSurface& other) const;

private:
    struct Face { Vec3 A, B, C; Bounds Box; std::array<std::uint32_t,3> Triangle; bool Arm = false; };
    struct Node {
        Bounds Box;
        std::size_t First, End, Left = 0, Right = 0;
    };
    std::vector<Face> faces_;
    std::vector<Node> nodes_;
    static constexpr int GridX=32, GridY=64;
    std::vector<std::vector<std::uint32_t>> columns_;
    bool mirrored_ = false;
    void Initialize(std::span<const std::uint32_t> indices, std::span<const Vec3> positions);
    void AddFace(std::array<std::uint32_t,3> triangle,std::span<const Vec3> points,const Bounds* region = nullptr);
    std::size_t Build(std::size_t begin, std::size_t end);
    int Crossing(const Face& face,Vec3 point) const;
    int Winding(Vec3 point) const;
    int Crossings(std::size_t index, Vec3 point) const;
    void Closest(std::size_t index, Vec3 point, float& distanceSquared, Vec3& surface, const Face*& face) const;
    void Outermost(std::size_t index, Vec3 origin, Vec3 direction, float reach, bool ignoreArms, float& distance) const;
    void Intersections(std::size_t index, const Face& face, GarmentLayerContactReport& report) const;
};

} // namespace lv::detail
