#include <minvex/Scene.h>
#include "SurfaceIndex.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace lv {
namespace {
struct Vector {
    double X, Y, Z;
    Vector operator+(Vector b) const { return {X+b.X, Y+b.Y, Z+b.Z}; }
    Vector operator-(Vector b) const { return {X-b.X, Y-b.Y, Z-b.Z}; }
    Vector operator*(double s) const { return {X*s, Y*s, Z*s}; }
    double Dot(Vector b) const { return X*b.X + Y*b.Y + Z*b.Z; }
    Vector Cross(Vector b) const { return {Y*b.Z-Z*b.Y, Z*b.X-X*b.Z, X*b.Y-Y*b.X}; }
    double Length() const { return std::hypot(X,Y,Z); }
    bool Finite() const { return std::isfinite(X) && std::isfinite(Y) && std::isfinite(Z); }
    Vec3 ToVec3() const {
        Vec3 result{static_cast<float>(X),static_cast<float>(Y),static_cast<float>(Z)};
        if (!std::isfinite(result.X) || !std::isfinite(result.Y) || !std::isfinite(result.Z)) {
            throw std::invalid_argument("Coordinate exceeds the supported float range.");
        }
        return result;
    }
};
Vector ToVector(Vec3 p) { return {p.X,p.Y,p.Z}; }

Vector WorldPoint(const Mat4& transform, Vec3 position) {
    const auto world = ToVector(transform.TransformPoint(position));
    if (!world.Finite()) { throw std::invalid_argument("Surface vertex exceeds the supported coordinate range."); }
    return world;
}

using Index = detail::SurfaceIndexCache;
void Expand(Bounds& box, Vec3 p) {
    box.Min = {std::min(box.Min.X,p.X),std::min(box.Min.Y,p.Y),std::min(box.Min.Z,p.Z)};
    box.Max = {std::max(box.Max.X,p.X),std::max(box.Max.Y,p.Y),std::max(box.Max.Z,p.Z)};
}

// Preorder layout: a subtree covering n leaves occupies exactly 2*n-1 slots.
Bounds BuildIndex(const MeshData& mesh, Bounds* node, std::size_t first, std::size_t count) {
    if (count == 1) {
        const auto start = first * Index::TrianglesPerLeaf * 3;
        const auto end = std::min(start + Index::TrianglesPerLeaf * 3, mesh.Indices.size());
        const auto& initial = mesh.Vertices.at(mesh.Indices[start]).Position;
        node->Min = node->Max = {initial[0],initial[1],initial[2]};
        for (auto i=start; i<end; ++i) {
            const auto& p = mesh.Vertices.at(mesh.Indices[i]).Position;
            if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) {
                throw std::invalid_argument("Surface vertex is not finite.");
            }
            Expand(*node,{p[0],p[1],p[2]});
        }
    } else {
        const auto left = count / 2;
        *node = BuildIndex(mesh,node+1,first,left);
        const auto right = BuildIndex(mesh,node+2*left,first+left,count-left);
        Expand(*node,right.Min);
        Expand(*node,right.Max);
    }
    return *node;
}

// Intersect conservative world-space slabs. The error budget covers float
// TransformPoint rounding even when a large translation cancels a local offset.
bool Overlaps(const Bounds& box, const Mat4& world, Vector origin, Vector direction, double near, double far) {
    const auto& m = world.Elements;
    const double start[]{origin.X,origin.Y,origin.Z}, delta[]{direction.X,direction.Y,direction.Z};
    for (int axis=0; axis<3; ++axis) {
        double low=m[12+axis], high=low, magnitude=std::abs(low);
        const auto add = [&](double scale, double a, double b) {
            a *= scale;
            b *= scale;
            low += std::min(a,b);
            high += std::max(a,b);
            magnitude += std::max(std::abs(a),std::abs(b));
        };
        add(m[axis],box.Min.X,box.Max.X);
        add(m[4+axis],box.Min.Y,box.Max.Y);
        add(m[8+axis],box.Min.Z,box.Max.Z);
        const double pad = 8 * (std::numeric_limits<float>::epsilon() * magnitude +
                                std::numeric_limits<float>::min());
        low -= pad;
        high += pad;
        if (delta[axis] == 0) {
            if (start[axis] < low || start[axis] > high) { return false; }
        } else {
            const auto a = (low-start[axis])/delta[axis], b = (high-start[axis])/delta[axis];
            near = std::max(near,std::min(a,b));
            far = std::min(far,std::max(a,b));
            if (near > far) { return false; }
        }
    }
    return true;
}

struct ScreenCamera {
    Mat4 Projection;
    Vector Eye, Right, Up, Back;
    bool Perspective;

    ScreenCamera(const Camera& camera, ViewportSize size)
        : Eye(ToVector(camera.Position)), Perspective(camera.Projection == CameraProjection::Perspective) {
        if (!std::isfinite(size.Width) || !std::isfinite(size.Height) || size.Width <= 0 || size.Height <= 0) {
            throw std::invalid_argument("Screen coordinates require a positive finite viewport.");
        }
        Projection = camera.ProjectionMatrix(size.Width / size.Height);
        const auto view = Mat4::LookAt(camera.Position,camera.Target,camera.Up).Elements;
        Right = {view[0],view[4],view[8]};
        Up = {view[1],view[5],view[9]};
        Back = {view[2],view[6],view[10]};
    }

    Vector Offset(ViewportSize size, float x, float y) const {
        if (!std::isfinite(x) || !std::isfinite(y)) { throw std::invalid_argument("Screen coordinates must be finite."); }
        return Right*((2.0*x/size.Width-1)/Projection.Elements[0]) +
               Up*((1-2.0*y/size.Height)/Projection.Elements[5]);
    }
};
} // namespace

const std::vector<Bounds>& detail::SurfaceIndexCache::Get(const ModelHandle& owner, const MeshData& mesh) {
    if (const auto it = entries_.find(&mesh); it != entries_.end()) {
        if (it->second.Owner.lock() == owner) {
            it->second.LastUse = ++sequence_;
            return it->second.Nodes;
        }
        // A replacement model can reuse the old allocation and AssetId.
        used_ -= it->second.Nodes.size();
        entries_.erase(it);
    }
    const auto leaves = Leaves(mesh.Indices.size()/3);
    const auto size = 2*leaves-1;
    while (used_+size > MaxBounds || entries_.size() >= MaxEntries) {
        auto oldest = entries_.begin();
        for (auto it=entries_.begin(); it!=entries_.end(); ++it) {
            if (it->second.Owner.expired()) { oldest = it; break; }
            if (it->second.LastUse < oldest->second.LastUse) { oldest = it; }
        }
        used_ -= oldest->second.Nodes.size();
        entries_.erase(oldest);
    }
    Entry entry{owner, std::vector<Bounds>(size), ++sequence_};
    BuildIndex(mesh,entry.Nodes.data(),0,leaves);
    auto it = entries_.emplace(&mesh,std::move(entry)).first;
    used_ += size;
    return it->second.Nodes;
}

ScreenPoint WorldToScreen(const Camera& camera, ViewportSize viewport, Vec3 world) {
    const ScreenCamera view(camera,viewport);
    const auto relative = ToVector(world)-view.Eye;
    const double z = relative.Dot(view.Back);
    if (view.Perspective && z >= 0) { throw std::invalid_argument("Point must be in front of the perspective camera."); }
    const auto& m = view.Projection.Elements;
    const double w = view.Perspective ? -z : 1;
    const double near = camera.NearPlane, far = camera.FarPlane;
    const double depth = view.Perspective ? far*(-z-near)/(w*(far-near)) : (-z-near)/(far-near);
    const auto point = Vector{(1+relative.Dot(view.Right)*m[0]/w)*viewport.Width/2,
                              (1-relative.Dot(view.Up)*m[5]/w)*viewport.Height/2,0}.ToVec3();
    if (!std::isfinite(depth)) { throw std::invalid_argument("Projected depth must be finite."); }
    return {point.X,point.Y,depth};
}

Vec3 ScreenToWorld(const Camera& camera, ViewportSize viewport, ScreenPoint point) {
    if (!std::isfinite(point.Depth) || point.Depth < 0 || point.Depth > 1) {
        throw std::invalid_argument("Screen depth must be in [0, 1].");
    }
    const ScreenCamera view(camera,viewport);
    const auto offset = view.Offset(viewport,point.X,point.Y);
    // Use the camera planes to avoid precision loss when a perspective matrix
    // rounds its far depth coefficient to -1.
    const double near = camera.NearPlane, far = camera.FarPlane;
    const double depth = view.Perspective ? near*far/(far*(1.0-point.Depth)+near*point.Depth)
                                          : near+(far-near)*point.Depth;
    return (view.Eye - view.Back*depth + offset*(view.Perspective ? depth : 1)).ToVec3();
}

Ray ScreenRay(const Camera& camera, ViewportSize viewport, float x, float y) {
    const ScreenCamera view(camera,viewport);
    const auto offset = view.Offset(viewport,x,y);
    const auto direction = view.Perspective ? offset-view.Back : view.Back*-1;
    const double length = direction.Length();
    return {(view.Perspective ? view.Eye : view.Eye+offset).ToVec3(), (direction*(1/length)).ToVec3(),
            camera.NearPlane*length, camera.FarPlane*length};
}

std::optional<SurfaceHit> Scene::PickSurface(const Ray& ray, ObjectId object) const {
    const auto origin = ToVector(ray.Origin);
    const auto heading = ToVector(ray.Direction);
    const auto length = heading.Length();
    if (!origin.Finite() || !std::isfinite(length) || length <= 0 || !std::isfinite(ray.MinDistance) || ray.MinDistance < 0 ||
        std::isnan(ray.MaxDistance) || ray.MaxDistance < ray.MinDistance) {
        throw std::invalid_argument("Invalid surface ray or distance interval.");
    }
    const auto direction = heading*(1/length);
    const auto& section = GetSectionPlane();
    const auto sectionNormal = section ? ToVector(section->Normal) : Vector{};
    std::optional<SurfaceHit> hit;
    double closest = ray.MaxDistance;
    std::vector<Vector> points;
    for (const auto& item : CollectRenderItems(nullptr, object)) {
        for (std::size_t partIndex=0; partIndex<item.Model->Parts.size(); ++partIndex) {
            if (item.IsolatedPart && *item.IsolatedPart != partIndex) { continue; }
            const auto& part = item.Model->Parts[partIndex];
            const auto& mesh = item.Model->Meshes.at(part.MeshIndex);
            const auto weights = mesh.MorphWeights.empty() ? std::vector<float>{} : item.Animation->EvaluateMorphWeights(part.Node);
            auto transform = item.WorldTransform * (item.Pose && part.Node != NoJoint ? item.Pose->Global.at(part.Node) : part.Transform);
            if (item.Cloth) { transform = Mat4::Identity(); }
            std::vector<Mat4> palette;
            if (part.SkinIndex) {
                if (!item.Pose) { throw std::logic_error("Skinned instances require evaluated pose state."); }
                const auto& skin = item.Model->Skins.at(*part.SkinIndex);
                for (std::size_t joint=0; joint<skin.Joints.size(); ++joint) {
                    palette.push_back(item.Pose->Global.at(skin.Joints[joint])*skin.InverseBindMatrices.at(joint));
                }
                transform = item.WorldTransform;
            }
            for (std::size_t primitiveIndex=0; primitiveIndex<mesh.Primitives.size(); ++primitiveIndex) {
                const auto& primitive = mesh.Primitives[primitiveIndex];
                const auto morph = weights.empty() ? MeshData{} : EvaluateMorph(primitive,weights);
                const auto& geometry = weights.empty() ? primitive.Geometry : morph;
                if (geometry.Indices.size()%3 != 0) { throw std::invalid_argument("Surface picking requires a triangle list."); }
                const auto test = [&](std::size_t index, Vector a, Vector b, Vector c) {
                    const auto ab = b-a;
                    const auto ac = c-a;
                    const auto p = direction.Cross(ac);
                    const double determinant = ab.Dot(p);
                    if (std::abs(determinant) <= 1e-14*ab.Length()*p.Length()) { return; }
                    const auto fromA = origin-a;
                    const auto q = fromA.Cross(ab);
                    const double u = fromA.Dot(p)/determinant;
                    const double v = direction.Dot(q)/determinant;
                    const double distance = ac.Dot(q)/determinant;
                    constexpr double edgeTolerance = 1e-12;
                    if (u < -edgeTolerance || v < -edgeTolerance || u+v > 1+edgeTolerance ||
                        !std::isfinite(distance) || distance < ray.MinDistance || distance > closest ||
                        (hit && distance == closest)) { return; }
                    const auto position = origin+direction*distance;
                    if (section && sectionNormal.Dot(position) < section->Offset) { return; }
                    closest = distance;
                    hit = SurfaceHit{item.Object,position.ToVec3(),distance,
                                     partIndex,primitiveIndex,index/3,{1-u-v,u,v}};
                };
                const auto leaves = Index::Leaves(geometry.Indices.size()/3);
                if (!item.Cloth && !part.SkinIndex && weights.empty() && leaves >= 4 && 2*leaves-1 <= Index::MaxBounds) {
                    if (!surfaceIndices_) { surfaceIndices_ = std::make_unique<Index>(); }
                    const auto& nodes = surfaceIndices_->Get(item.Model,geometry);
                    const auto point = [&](std::size_t i) {
                        const auto& v = geometry.Vertices[geometry.Indices[i]].Position;
                        return WorldPoint(transform,{v[0],v[1],v[2]});
                    };
                    const auto visit = [&](auto& self, const Bounds* node, std::size_t first, std::size_t count) -> void {
                        if (!Overlaps(*node,transform,origin,direction,ray.MinDistance,closest)) { return; }
                        if (count == 1) {
                            const auto start = first * Index::TrianglesPerLeaf * 3;
                            const auto end = std::min(start + Index::TrianglesPerLeaf * 3, geometry.Indices.size());
                            for (auto i=start; i<end; i+=3) { test(i,point(i),point(i+1),point(i+2)); }
                        } else {
                            const auto left = count / 2;
                            self(self,node+1,first,left);
                            self(self,node+2*left,first+left,count-left);
                        }
                    };
                    visit(visit,nodes.data(),0,leaves);
                    continue;
                }
                points.clear();
                const auto& vertices = item.Cloth ? item.Cloth->Vertices : geometry.Vertices;
                points.reserve(vertices.size());
                for (const auto& vertex : vertices) {
                    Vec3 position{vertex.Position[0],vertex.Position[1],vertex.Position[2]};
                    if (!palette.empty()) {
                        Vector skinned{};
                        double weightSum = 0;
                        for (std::size_t j=0; j<vertex.Weights.size(); ++j) {
                            if (vertex.Weights[j] != 0) {
                                skinned = skinned + ToVector(palette.at(vertex.Joints[j]).TransformPoint(position))*vertex.Weights[j];
                                weightSum += vertex.Weights[j];
                            }
                        }
                        position = (skinned*(1/weightSum)).ToVec3();
                    }
                    points.push_back(WorldPoint(transform,position));
                }
                for (std::size_t index=0; index<geometry.Indices.size(); index+=3) {
                    test(index,points.at(geometry.Indices[index]),points.at(geometry.Indices[index+1]),
                         points.at(geometry.Indices[index+2]));
                }
            }
        }
    }
    return hit;
}
} // namespace lv
