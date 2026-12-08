#pragma once

#include <minvex/Scene.h>

namespace lv::detail {

std::vector<Mat4> GarmentSkinPalette(const ModelAsset& body, const EvaluatedPose& pose);
Vec3 GarmentSkinPoint(const Vertex& vertex, std::span<const Mat4> palette);

struct BodyContact {
    Vec3 Surface;
    float Depth;
};

struct LayerContact { Vec3 Surface, Normal; };

class GarmentContactSurface {
public:
    GarmentContactSurface(const ModelAsset& body, std::span<const Mat4> palette, const Mat4& world);
    GarmentContactSurface(const MeshData& mesh, const ClothSurface& surface);
    std::optional<BodyContact> Penetration(Vec3 point, float maxSearchDistance, float tolerance = 0) const;
    std::optional<LayerContact> ContactWithOuterLayer(Vec3 point, float thickness) const;

private:
    struct Face { Vec3 A, B, C; Bounds Box; };
    struct Node {
        Bounds Box;
        std::size_t First, End, Left = 0, Right = 0;
    };
    std::vector<Face> faces_;
    std::vector<Node> nodes_;
    bool mirrored_ = false;
    void Initialize(std::span<const std::uint32_t> indices, std::span<const Vec3> positions);
    std::size_t Build(std::size_t begin, std::size_t end);
    int Crossings(std::size_t index, Vec3 point) const;
    void Closest(std::size_t index, Vec3 point, float& distanceSquared, Vec3& surface, const Face*& face) const;
};

} // namespace lv::detail
