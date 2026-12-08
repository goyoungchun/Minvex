#include "GarmentBodySurface.h"
#include "core/TriangleClosest.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace lv {
namespace {

Vec3 Point(const Vertex& v) { return {v.Position[0],v.Position[1],v.Position[2]}; }
Vec3 operator+(Vec3 a, Vec3 b) { return {a.X+b.X,a.Y+b.Y,a.Z+b.Z}; }
Vec3 operator-(Vec3 a, Vec3 b) { return {a.X-b.X,a.Y-b.Y,a.Z-b.Z}; }
Vec3 operator*(Vec3 p, float s) { return {p.X*s,p.Y*s,p.Z*s}; }
float Dot(Vec3 a, Vec3 b) { return a.X*b.X+a.Y*b.Y+a.Z*b.Z; }
Vec3 Cross(Vec3 a, Vec3 b) { return {a.Y*b.Z-a.Z*b.Y,a.Z*b.X-a.X*b.Z,a.X*b.Y-a.Y*b.X}; }
Vec3 Min(Vec3 a, Vec3 b) { return {std::min(a.X,b.X),std::min(a.Y,b.Y),std::min(a.Z,b.Z)}; }
Vec3 Max(Vec3 a, Vec3 b) { return {std::max(a.X,b.X),std::max(a.Y,b.Y),std::max(a.Z,b.Z)}; }

float DistanceSquared(Vec3 p, Bounds box) {
    const auto delta = p-Max(box.Min,Min(p,box.Max));
    return Dot(delta,delta);
}

// Half-open edges count a crossing shared by two triangles once.
double Edge(Vec3 a, Vec3 b, Vec3 p) {
    return (double(b.X)-a.X)*(double(p.Y)-a.Y)-(double(b.Y)-a.Y)*(double(p.X)-a.X);
}
bool OnPositiveSide(double value, Vec3 a, Vec3 b) {
    return value > 0 || (value == 0 && (b.Y > a.Y || (b.Y == a.Y && b.X < a.X)));
}

} // namespace

namespace detail {

std::vector<Mat4> GarmentSkinPalette(const ModelAsset& body, const EvaluatedPose& pose) {
    const auto& skin = body.Skins.front();
    std::vector<Mat4> palette;
    palette.reserve(skin.Joints.size());
    for (std::size_t i = 0; i < skin.Joints.size(); ++i) {
        palette.push_back(pose.Global.at(skin.Joints[i])*skin.InverseBindMatrices.at(i));
    }
    return palette;
}

Vec3 GarmentSkinPoint(const Vertex& vertex, std::span<const Mat4> palette) {
    if (palette.empty()) { return Point(vertex); }
    Vec3 point;
    for (std::size_t i = 0; i < vertex.Weights.size(); ++i) {
        if (vertex.Weights[i] > 0) { point = point+palette[vertex.Joints[i]].TransformPoint(Point(vertex))*vertex.Weights[i]; }
    }
    return point;
}

GarmentContactSurface::GarmentContactSurface(const ModelAsset& body, std::span<const Mat4> palette, const Mat4& world) {
    const auto& geometry = body.Meshes.front().Primitives.front().Geometry;
    std::vector<Vec3> points;
    points.reserve(geometry.Vertices.size());
    for (const auto& vertex : geometry.Vertices) {
        const auto point = world.TransformPoint(GarmentSkinPoint(vertex,palette));
        if (!std::isfinite(point.X) || !std::isfinite(point.Y) || !std::isfinite(point.Z)) {
            throw std::invalid_argument("Posed garment body exceeds the supported coordinate range.");
        }
        points.push_back(point);
    }
    Initialize(geometry.Indices,points);
}

GarmentContactSurface::GarmentContactSurface(const MeshData& mesh, const ClothSurface& surface)
    : mirrored_(surface.Mirrored) {
    std::vector<Vec3> points;
    points.reserve(surface.Vertices.size());
    for (const auto& vertex : surface.Vertices) { points.push_back(Point(vertex)); }
    Initialize(mesh.Indices,points);
}

void GarmentContactSurface::Initialize(std::span<const std::uint32_t> indices, std::span<const Vec3> points) {
    faces_.reserve(indices.size()/3);
    for (std::size_t i = 0; i < indices.size(); i += 3) {
        const auto a = points[indices[i]], b = points[indices[i+1]], c = points[indices[i+2]];
        faces_.push_back({a,b,c,{Min(a,Min(b,c)),Max(a,Max(b,c))}});
    }
    nodes_.reserve(faces_.size());
    Build(0,faces_.size());
}

std::size_t GarmentContactSurface::Build(std::size_t begin, std::size_t end) {
    Bounds box = faces_[begin].Box;
    for (auto i = begin+1; i < end; ++i) {
        box = {Min(box.Min,faces_[i].Box.Min),Max(box.Max,faces_[i].Box.Max)};
    }
    const auto index = nodes_.size();
    nodes_.push_back({box,begin,end});
    if (end-begin > 8) {
        const auto extent = box.Max-box.Min;
        const auto axis = extent.X > extent.Y && extent.X > extent.Z ? &Vec3::X : extent.Y > extent.Z ? &Vec3::Y : &Vec3::Z;
        const auto middle = begin+(end-begin)/2;
        std::nth_element(faces_.begin()+begin,faces_.begin()+middle,faces_.begin()+end,[axis](const Face& a, const Face& b) {
            return a.Box.Min.*axis+a.Box.Max.*axis < b.Box.Min.*axis+b.Box.Max.*axis;
        });
        nodes_[index].Left = Build(begin,middle);
        nodes_[index].Right = Build(middle,end);
    }
    return index;
}

int GarmentContactSurface::Crossings(std::size_t index, Vec3 point) const {
    const auto& node = nodes_[index];
    const auto& [lo,hi] = node.Box;
    if (point.X < lo.X || point.X > hi.X || point.Y < lo.Y || point.Y > hi.Y || point.Z > hi.Z) { return 0; }
    if (node.Left) { return Crossings(node.Left,point)+Crossings(node.Right,point); }
    int winding = 0;
    for (auto i = node.First; i < node.End; ++i) {
        const auto& face = faces_[i];
        const auto a = face.A;
        auto b = face.B, c = face.C;
        const auto area = Edge(a,b,c);
        if (area == 0) { continue; }
        if (area < 0) { std::swap(b,c); }
        const auto wa = Edge(b,c,point), wb = Edge(c,a,point), wc = Edge(a,b,point);
        if (OnPositiveSide(wa,b,c) && OnPositiveSide(wb,c,a) && OnPositiveSide(wc,a,b) &&
            wa*(double(a.Z)-point.Z)+wb*(double(b.Z)-point.Z)+wc*(double(c.Z)-point.Z) > 0) {
            winding += area > 0 ? 1 : -1;
        }
    }
    return winding;
}

void GarmentContactSurface::Closest(std::size_t index, Vec3 point, float& distanceSquared, Vec3& surface, const Face*& nearest) const {
    const auto& node = nodes_[index];
    if (node.Left) {
        const auto left = DistanceSquared(point,nodes_[node.Left].Box), right = DistanceSquared(point,nodes_[node.Right].Box);
        if (left <= right) {
            if (left < distanceSquared) { Closest(node.Left,point,distanceSquared,surface,nearest); }
            if (right < distanceSquared) { Closest(node.Right,point,distanceSquared,surface,nearest); }
        } else {
            if (right < distanceSquared) { Closest(node.Right,point,distanceSquared,surface,nearest); }
            if (left < distanceSquared) { Closest(node.Left,point,distanceSquared,surface,nearest); }
        }
        return;
    }
    for (auto i = node.First; i < node.End; ++i) {
        const auto& face = faces_[i];
        if (DistanceSquared(point,face.Box) >= distanceSquared) { continue; }
        const auto weights = ClosestTriangleWeights(point,face.A,face.B,face.C);
        const auto candidate = face.A+(face.B-face.A)*weights[1]+(face.C-face.A)*weights[2];
        const auto offset = candidate-point;
        const auto distance = Dot(offset,offset);
        if (distance < distanceSquared) { distanceSquared = distance; surface = candidate; nearest = &face; }
    }
}

std::optional<BodyContact> GarmentContactSurface::Penetration(Vec3 point, float maxSearchDistance, float tolerance) const {
    const auto& [lo,hi] = nodes_.front().Box;
    if (point.Z < lo.Z || point.Z > hi.Z || Crossings(0,point) == 0) { return std::nullopt; }
    Vec3 surface;
    const auto limit = maxSearchDistance*maxSearchDistance;
    auto distanceSquared = limit;
    const Face* nearest = nullptr;
    Closest(0,point,distanceSquared,surface,nearest);
    if (!nearest || distanceSquared <= tolerance*tolerance) { return std::nullopt; }
    return BodyContact{surface,std::sqrt(distanceSquared)};
}

std::optional<LayerContact> GarmentContactSurface::ContactWithOuterLayer(Vec3 point, float thickness) const {
    // A local, one-sided contact band also works with open hems and cuffs.
    const auto radius = std::max(thickness,.025f);
    auto distanceSquared = radius*radius;
    if (DistanceSquared(point,nodes_.front().Box) >= distanceSquared) { return std::nullopt; }
    Vec3 surface;
    const Face* nearest = nullptr;
    Closest(0,point,distanceSquared,surface,nearest);
    if (!nearest) { return std::nullopt; }
    const auto cross = Cross(nearest->B-nearest->A,nearest->C-nearest->A);
    const auto area = std::sqrt(Dot(cross,cross));
    if (area <= 1e-10f) { return std::nullopt; }
    const auto normal = cross*((mirrored_ ? -1.f : 1.f)/area);
    const auto offset = point-surface;
    const auto height = Dot(offset,normal);
    constexpr float edgeSlop = .003f;
    if (height >= thickness || distanceSquared-height*height > edgeSlop*edgeSlop) { return std::nullopt; }
    return LayerContact{point+normal*(thickness-height),normal};
}

} // namespace detail

GarmentContactReport Scene::InspectGarmentContact(ObjectId id, float toleranceMeters) const {
    const auto& object = GetObject(id);
    const auto wearer = GarmentWearer(object);
    if (!wearer || !std::isfinite(toleranceMeters) || toleranceMeters < 0) {
        throw std::invalid_argument("Garment contact requires a worn garment and a finite nonnegative tolerance.");
    }
    const auto& body = *GetObject(wearer).Model;
    const auto palette = detail::GarmentSkinPalette(body,EvaluatePose(wearer));
    const detail::GarmentContactSurface bodySurface(body,palette,GetWorldTransform(wearer));
    const auto& part = object.Model->Parts.front();
    const auto& mesh = object.Model->Meshes[part.MeshIndex].Primitives.front().Geometry;
    const auto world = GetWorldTransform(id);
    const auto cloth = GetClothSurface(id);
    std::vector<Vec3> points;
    points.reserve(mesh.Vertices.size());
    if (cloth) {
        for (const auto& vertex : cloth->Vertices) { points.push_back(Point(vertex)); }
    } else {
        const std::span<const Mat4> garmentPalette = part.SkinIndex ? std::span<const Mat4>(palette) : std::span<const Mat4>{};
        const auto transform = part.SkinIndex ? world : world*part.Transform;
        for (const auto& vertex : mesh.Vertices) {
            const auto p = transform.TransformPoint(detail::GarmentSkinPoint(vertex,garmentPalette));
            if (!std::isfinite(p.X) || !std::isfinite(p.Y) || !std::isfinite(p.Z)) {
                throw std::invalid_argument("Posed garment exceeds the supported coordinate range.");
            }
            points.push_back(p);
        }
    }
    std::vector<bool> seenVertices(points.size());
    std::set<std::pair<std::uint32_t,std::uint32_t>> seenEdges;
    GarmentContactReport report;
    const auto sample = [&](Vec3 point, std::size_t triangle) {
        ++report.SampleCount;
        if (const auto contact = bodySurface.Penetration(point,std::numeric_limits<float>::infinity(),toleranceMeters)) {
            report.MaxDepth = std::max(report.MaxDepth,contact->Depth);
            report.Penetrations.push_back({static_cast<std::uint32_t>(triangle),point,contact->Surface,contact->Depth});
        }
    };
    for (std::size_t i = 0; i < mesh.Indices.size(); i += 3) {
        Vec3 center;
        for (std::size_t corner = 0; corner < 3; ++corner) {
            const auto a = mesh.Indices[i+corner], b = mesh.Indices[i+(corner+1)%3];
            if (!seenVertices[a]) { sample(points[a],i/3); seenVertices[a] = true; }
            if (seenEdges.emplace(std::min(a,b),std::max(a,b)).second) { sample((points[a]+points[b])*.5f,i/3); }
            center = center+points[a];
        }
        sample(center*(1.f/3),i/3);
    }
    return report;
}

} // namespace lv
