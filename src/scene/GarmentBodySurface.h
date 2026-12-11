#pragma once

#include <minvex/Scene.h>

namespace lv::detail {

std::vector<Mat4> GarmentSkinPalette(const ModelAsset& body, const EvaluatedPose& pose);
Vec3 GarmentSkinPoint(const Vertex& vertex, std::span<const Mat4> palette);

struct BodyContact {
    Vec3 Surface;
    float Depth;
};

struct BodyEntry {
    Vec3 Position, Normal;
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
    float WaistHold=0;
    std::array<std::array<float,Sectors>,Rows> Support;
    Vec3 Project(Vec3 point) const;
};

class GarmentContactSurface {
public:
    GarmentContactSurface(const ModelAsset& body, std::span<const Mat4> palette, const Mat4& world);
    GarmentContactSurface(const MeshData& mesh, const ClothSurface& surface);
    GarmentContactSurface(const MeshData& mesh, const Mat4& world, std::span<const Mat4> palette);
    GarmentContactSurface(std::span<const std::uint32_t> indices, std::span<const Vec3> points, bool mirrored = false);
    GarmentContactSurface(std::span<const std::array<std::uint32_t,3>> triangles, std::span<const Vec3> points,
                          bool mirrored, Bounds region);
    void PrepareDenseContact();
    // Update the bounds of every triangle without sorting unchanged topology.
    void RefitLayer(const ClothSurface& surface);
    void RefitMesh(const MeshData& mesh,const Mat4& world,std::span<const Mat4> palette);
    void RefitBody(const ModelAsset& body,std::span<const Mat4> palette,const Mat4& world);
    bool ContainsPoint(Vec3 point) const { return !nodes_.empty() && Winding(point)!=0; }
    bool OverlapsBounds(Bounds region) const;
    SkirtEnvelope FitSkirtEnvelope(Vec3 hip,Vec3 up,Vec3 side,float legLength,float gap,bool longHem=false) const;
    void ExtendSkirtEnvelope(SkirtEnvelope& envelope, unsigned extraRows=0) const;
    std::optional<BodyContact> Penetration(Vec3 point, float maxSearchDistance, float tolerance = 0) const;
    std::optional<BodyEntry> FirstEntry(Vec3 start,Vec3 end) const;
    float OutermostDistance(Vec3 origin, Vec3 direction, float reach, bool ignoreArms = false) const;
    std::optional<LayerContact> NearestPatch(Vec3 point,float radius) const;
    std::optional<LayerContact> ContactWithOuterLayer(Vec3 point, float thickness, bool outside = true) const;
    std::optional<Vec3> CrossingNormal(const std::array<Vec3,3>& positions) const;
    Vec3 SeparateOuterFace(const std::array<Vec3,3>& positions,float gap) const;
    GarmentLayerContactReport Intersections(const GarmentContactSurface& other) const;

private:
    struct Face { Vec3 A, B, C; Bounds Box; std::array<std::uint32_t,3> Triangle; bool Arm = false; };
    struct Node {
        Bounds Box;
        std::size_t First, End, Left = 0, Right = 0;
    };
    std::vector<Face> faces_;
    std::vector<Node> nodes_;
    static constexpr int GridX=48, GridY=96;
    struct Column {
        std::size_t First=0,End=0,NearEnd=0;
        float MinZ=std::numeric_limits<float>::infinity(),MaxZ=-std::numeric_limits<float>::infinity();
    };
    std::vector<Column> columns_;
    std::vector<std::uint32_t> columnFaces_;
    float nearRadius_=0;
    const Column& ColumnAt(Vec3 point) const;
    bool mirrored_ = false;
    void Initialize(std::span<const std::uint32_t> indices, std::span<const Vec3> positions);
    void AddFace(std::array<std::uint32_t,3> triangle,std::span<const Vec3> points,const Bounds* region = nullptr);
    void Build();
    void Build(std::size_t index,std::size_t begin,std::size_t end);
    template<class PointAt> void Refit(const PointAt& point);
    int Crossing(const Face& face,Vec3 point) const;
    int Winding(Vec3 point) const;
    int Crossings(std::size_t index, Vec3 point) const;
    void Closest(std::size_t index, Vec3 point, float& distanceSquared, Vec3& surface, const Face*& face) const;
    void Outermost(std::size_t index, Vec3 origin, Vec3 direction, float reach, bool ignoreArms, float& distance) const;
    void FirstEntry(std::size_t index,Vec3 start,Vec3 direction,float& distance,Vec3& normal) const;
    template<class Visitor>
    bool VisitCrossings(std::size_t index, const Face& face, const Visitor& visit) const;
};

} // namespace lv::detail
