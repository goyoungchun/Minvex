#include "GarmentBodySurface.h"
#include "core/TriangleClosest.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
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

bool Overlaps(Bounds a, Bounds b) {
    return a.Min.X <= b.Max.X && b.Min.X <= a.Max.X && a.Min.Y <= b.Max.Y && b.Min.Y <= a.Max.Y &&
           a.Min.Z <= b.Max.Z && b.Min.Z <= a.Max.Z;
}

std::optional<GarmentLayerCrossing> TriangleCrossing(std::array<Vec3,3> a, std::array<Vec3,3> b) {
    const auto normal = [](const auto& triangle) { return Cross(triangle[1]-triangle[0],triangle[2]-triangle[0]); };
    const auto na = normal(a), nb = normal(b), axis = Cross(na,nb);
    if (Dot(axis,axis) <= 1e-10f*Dot(na,na)*Dot(nb,nb)) { return std::nullopt; }
    std::array<Vec3,6> points{};
    std::size_t count = 0;
    const auto sample = [&](const auto& edges, const auto& triangle, Vec3 n) {
        for (std::size_t i = 0; i < edges.size(); ++i) {
            const auto p = edges[i], q = edges[(i+1)%3];
            const float near = Dot(p-triangle[0],n), far = Dot(q-triangle[0],n);
            if ((near > 0 && far > 0) || (near < 0 && far < 0) || near == far) { continue; }
            const auto hit = p+(q-p)*(near/(near-far));
            const auto inside = [&](std::size_t j) {
                return Dot(Cross(triangle[(j+1)%3]-triangle[j],hit-triangle[j]),n) >= -1e-5f*Dot(n,n);
            };
            if (inside(0) && inside(1) && inside(2)) { points[count++] = hit; }
        }
    };
    sample(a,b,nb);
    sample(b,a,na);
    std::optional<GarmentLayerCrossing> crossing;
    float lengthSquared = .0001f*.0001f;
    for (std::size_t i = 0; i < count; ++i) {
        for (auto j = i+1; j < count; ++j) {
            const auto distance = points[j]-points[i];
            if (Dot(distance,distance) > lengthSquared) {
                lengthSquared = Dot(distance,distance);
                crossing = GarmentLayerCrossing{points[i],points[j]};
            }
        }
    }
    return crossing;
}

std::vector<Vec3> GarmentPoints(const MeshData& mesh, const ClothSurface* cloth, const Mat4& world,
                                std::span<const Mat4> palette) {
    std::vector<Vec3> points;
    points.reserve(mesh.Vertices.size());
    if (cloth) {
        for (const auto& vertex : cloth->Vertices) { points.push_back(Point(vertex)); }
    } else {
        for (const auto& vertex : mesh.Vertices) {
            const auto p = world.TransformPoint(detail::GarmentSkinPoint(vertex,palette));
            if (!std::isfinite(p.X) || !std::isfinite(p.Y) || !std::isfinite(p.Z)) {
                throw std::invalid_argument("Posed garment exceeds the supported coordinate range.");
            }
            points.push_back(p);
        }
    }
    return points;
}

} // namespace

namespace detail {

namespace {
const auto SkirtDirections=[] {
    std::array<std::array<float,2>,SkirtEnvelope::Sectors> result{};
    for (unsigned i=0;i<result.size();++i) {
        const auto a=2*std::numbers::pi_v<float>*i/result.size();
        result[i]={std::cos(a),std::sin(a)};
    }
    return result;
}();
}

SkirtEnvelope GarmentContactSurface::FitSkirtEnvelope(Vec3 hip,Vec3 up,Vec3 side,float legLength,float gap) const {
    SkirtEnvelope shell{};
    shell.Origin=hip;
    shell.Up=up;
    shell.Side=side;
    shell.Forward=Cross(side,up);
    shell.Bottom=-1.65f*legLength;
    shell.Step=2.4f*legLength/(shell.Rows-1);
    shell.Gap=gap;
    for (auto& row:shell.Support) { row.fill(-std::numeric_limits<float>::infinity()); }
    // Intersect actual body triangles with each plane. Interpolating the convex
    // sections keeps neighbouring pleats on the same side of a raised knee.
    for (const auto& face:faces_) {
        if (face.Arm) { continue; }
        const std::array p{face.A-hip,face.B-hip,face.C-hip};
        for (unsigned i=0;i<3;++i) {
            const auto a=p[i],b=p[(i+1)%3];
            const float h0=(Dot(a,up)-shell.Bottom)/shell.Step,h1=(Dot(b,up)-shell.Bottom)/shell.Step;
            if (std::abs(h1-h0)<1e-6f) { continue; }
            const int first=std::max(0,static_cast<int>(std::ceil(std::min(h0,h1))));
            const int last=std::min(int(shell.Rows)-1,static_cast<int>(std::floor(std::max(h0,h1))));
            for (int row=first;row<=last;++row) {
                const auto q=a+(b-a)*((row-h0)/(h1-h0));
                const float x=Dot(q,side),z=Dot(q,shell.Forward);
                for (unsigned j=0;j<shell.Sectors;++j) {
                    const auto [nx,nz]=SkirtDirections[j];
                    shell.Support[row][j]=std::max(shell.Support[row][j],x*nx+z*nz);
                }
            }
        }
    }
    return shell;
}

Vec3 SkirtEnvelope::Project(Vec3 point) const {
    const auto local=point-Origin;
    const float h=(Dot(local,Up)-Bottom)/Step;
    if (h<0 || h>=Rows-1) { return point; }
    const auto i=static_cast<unsigned>(h);
    const auto& a=Support[i];
    const auto& b=Support[i+1];
    if (!std::isfinite(a[0]) || !std::isfinite(b[0])) { return point; }
    const auto extent=[&](unsigned j) { return std::lerp(a[j],b[j],h-i); };
    const float cx=.5f*(extent(0)-extent(Sectors/2));
    const float cz=.5f*(extent(Sectors/4)-extent(3*Sectors/4));
    const float x=Dot(local,Side)-cx,z=Dot(local,Forward)-cz;
    float scale=std::numeric_limits<float>::infinity();
    for (unsigned j=0;j<Sectors;++j) {
        const auto [nx,nz]=SkirtDirections[j];
        const float radius=x*nx+z*nz;
        if (radius<=0) { continue; }
        const float clearance=extent(j)+Gap-cx*nx-cz*nz;
        if (radius>=clearance) { return point; }
        scale=std::min(scale,clearance/radius);
    }
    return std::isfinite(scale) ? point+(Side*x+Forward*z)*(scale-1) : point;
}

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
    const auto left=FindSkeletonJoint(body.Skeleton,"UpperArm.L"),right=FindSkeletonJoint(body.Skeleton,"UpperArm.R");
    std::vector<bool> armJoints(body.Skeleton.Joints.size());
    for (JointId i=0;i<armJoints.size();++i) {
        // glTF node indices need not be in parent-before-child order.
        for (auto ancestor=i;ancestor!=NoJoint;ancestor=body.Skeleton.Joints[ancestor].Parent) {
            if (ancestor==left || ancestor==right) { armJoints[i]=true; break; }
        }
    }
    const auto& bindings=body.Skins.front().Joints;
    std::vector<bool> armVertices;
    armVertices.reserve(geometry.Vertices.size());
    for (const auto& vertex:geometry.Vertices) {
        float weight=0;
        for (std::size_t i=0;i<vertex.Joints.size();++i) {
            if (vertex.Weights[i]>0 && armJoints[bindings[vertex.Joints[i]]]) { weight+=vertex.Weights[i]; }
        }
        armVertices.push_back(weight>.5f);
    }
    for (auto& face:faces_) {
        face.Arm=std::ranges::all_of(face.Triangle,[&](auto i) { return armVertices[i]; });
    }
}

GarmentContactSurface::GarmentContactSurface(const MeshData& mesh, const ClothSurface& surface)
    : mirrored_(surface.Mirrored) {
    std::vector<Vec3> points;
    points.reserve(surface.Vertices.size());
    for (const auto& vertex : surface.Vertices) { points.push_back(Point(vertex)); }
    Initialize(mesh.Indices,points);
}

GarmentContactSurface::GarmentContactSurface(std::span<const std::uint32_t> indices, std::span<const Vec3> points, bool mirrored)
    : mirrored_(mirrored) {
    Initialize(indices,points);
}

GarmentContactSurface::GarmentContactSurface(std::span<const std::array<std::uint32_t,3>> triangles,
                                           std::span<const Vec3> points, bool mirrored, Bounds region)
    : mirrored_(mirrored) {
    faces_.reserve(triangles.size());
    for (const auto triangle : triangles) { AddFace(triangle,points,&region); }
    nodes_.reserve(faces_.size());
    if (!faces_.empty()) { Build(0,faces_.size()); }
}

void GarmentContactSurface::AddFace(std::array<std::uint32_t,3> triangle,std::span<const Vec3> points,const Bounds* region) {
    const auto a = points[triangle[0]], b = points[triangle[1]], c = points[triangle[2]];
    const Bounds box{Min(a,Min(b,c)),Max(a,Max(b,c))};
    if (!region || Overlaps(*region,box)) { faces_.push_back({a,b,c,box,triangle}); }
}

void GarmentContactSurface::Initialize(std::span<const std::uint32_t> indices, std::span<const Vec3> points) {
    faces_.reserve(indices.size()/3);
    for (std::size_t i = 0; i < indices.size(); i += 3) {
        AddFace({indices[i],indices[i+1],indices[i+2]},points);
    }
    nodes_.reserve(faces_.size());
    if (!faces_.empty()) { Build(0,faces_.size()); }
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
        winding+=Crossing(faces_[i],point);
    }
    return winding;
}

int GarmentContactSurface::Crossing(const Face& face,Vec3 point) const {
    const auto& [min,max]=face.Box;
    if (point.X<min.X || point.X>max.X || point.Y<min.Y || point.Y>max.Y || point.Z>max.Z) { return 0; }
    const auto a=face.A;
    auto b=face.B,c=face.C;
    const auto area=Edge(a,b,c);
    if (area==0) { return 0; }
    if (area<0) { std::swap(b,c); }
    const auto wa=Edge(b,c,point),wb=Edge(c,a,point),wc=Edge(a,b,point);
    if (OnPositiveSide(wa,b,c) && OnPositiveSide(wb,c,a) && OnPositiveSide(wc,a,b) &&
        wa*(double(a.Z)-point.Z)+wb*(double(b.Z)-point.Z)+wc*(double(c.Z)-point.Z)>0) {
        return area>0 ? 1 : -1;
    }
    return 0;
}

namespace {
int ContactColumn(float coord,float low,float high,int size) {
    return std::clamp(static_cast<int>((coord-low)/std::max(high-low,1e-7f)*size),0,size-1);
}
}

void GarmentContactSurface::PrepareDenseContact() {
    if (nodes_.empty() || !columns_.empty()) { return; }
    columns_.resize(GridX*GridY);
    const auto& [lo,hi]=nodes_.front().Box;
    for (std::uint32_t index=0;index<faces_.size();++index) {
        const auto& [min,max]=faces_[index].Box;
        const int firstX=ContactColumn(min.X,lo.X,hi.X,GridX),lastX=ContactColumn(max.X,lo.X,hi.X,GridX);
        const int firstY=ContactColumn(min.Y,lo.Y,hi.Y,GridY),lastY=ContactColumn(max.Y,lo.Y,hi.Y,GridY);
        for (int y=firstY;y<=lastY;++y) {
            for (int x=firstX;x<=lastX;++x) { columns_[y*GridX+x].push_back(index); }
        }
    }
}

int GarmentContactSurface::Winding(Vec3 point) const {
    const auto& [lo,hi]=nodes_.front().Box;
    if (point.X<lo.X || point.X>hi.X || point.Y<lo.Y || point.Y>hi.Y || point.Z<lo.Z || point.Z>hi.Z) { return 0; }
    if (columns_.empty()) { return Crossings(0,point); }
    const auto column=ContactColumn(point.Y,lo.Y,hi.Y,GridY)*GridX+ContactColumn(point.X,lo.X,hi.X,GridX);
    int winding=0;
    for (const auto index:columns_[column]) { winding+=Crossing(faces_[index],point); }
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
    if (nodes_.empty() || Winding(point)==0) { return std::nullopt; }
    Vec3 surface;
    const auto limit = maxSearchDistance*maxSearchDistance;
    auto distanceSquared = limit;
    const Face* nearest = nullptr;
    Closest(0,point,distanceSquared,surface,nearest);
    if (!nearest || distanceSquared <= tolerance*tolerance) { return std::nullopt; }
    return BodyContact{surface,std::sqrt(distanceSquared)};
}

float GarmentContactSurface::OutermostDistance(Vec3 origin,Vec3 direction,float reach,bool ignoreArms) const {
    float distance=0;
    if (!nodes_.empty()) { Outermost(0,origin,direction,reach,ignoreArms,distance); }
    return distance;
}

void GarmentContactSurface::Outermost(std::size_t index,Vec3 origin,Vec3 direction,float reach,bool ignoreArms,float& distance) const {
    const auto& node=nodes_[index];
    auto first=distance,last=reach;
    for (auto axis:{&Vec3::X,&Vec3::Y,&Vec3::Z}) {
        const float o=origin.*axis,d=direction.*axis;
        const float lo=node.Box.Min.*axis,hi=node.Box.Max.*axis;
        if (std::abs(d)<1e-7f) {
            if (o<lo || o>hi) { return; }
            continue;
        }
        const auto a=(lo-o)/d,b=(hi-o)/d;
        first=std::max(first,std::min(a,b));
        last=std::min(last,std::max(a,b));
        if (first>last) { return; }
    }
    if (node.Left) {
        Outermost(node.Left,origin,direction,reach,ignoreArms,distance);
        Outermost(node.Right,origin,direction,reach,ignoreArms,distance);
        return;
    }
    for (auto i=node.First;i<node.End;++i) {
        const auto& face=faces_[i];
        if (ignoreArms && face.Arm) { continue; }
        const auto ab=face.B-face.A,ac=face.C-face.A;
        const auto p=Cross(direction,ac);
        const auto determinant=Dot(ab,p);
        if (std::abs(determinant)<1e-9f) { continue; }
        const auto relative=origin-face.A;
        const auto q=Cross(relative,ab);
        const auto u=Dot(relative,p)/determinant,v=Dot(direction,q)/determinant;
        if (u<-.00001f || v<-.00001f || u+v>1.00001f) { continue; }
        const auto t=Dot(ac,q)/determinant;
        if (t<=reach) { distance=std::max(distance,t); }
    }
}

std::optional<LayerContact> GarmentContactSurface::ContactWithOuterLayer(Vec3 point, float thickness, bool outside) const {
    if (nodes_.empty()) { return std::nullopt; }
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
    const auto normal = cross*((mirrored_ == outside ? -1.f : 1.f)/area);
    const auto offset = point-surface;
    const auto height = Dot(offset,normal);
    constexpr float edgeSlop = .003f;
    if (height >= thickness || distanceSquared-height*height > edgeSlop*edgeSlop) { return std::nullopt; }
    return LayerContact{point+normal*(thickness-height),normal,nearest->Triangle,
                        ClosestTriangleWeights(surface,nearest->A,nearest->B,nearest->C)};
}

void GarmentContactSurface::Intersections(std::size_t index, const Face& face, GarmentLayerContactReport& report) const {
    const auto& node = nodes_[index];
    if (!Overlaps(node.Box,face.Box)) { return; }
    if (node.Left) {
        Intersections(node.Left,face,report);
        Intersections(node.Right,face,report);
        return;
    }
    for (auto i = node.First; i < node.End; ++i) {
        const auto& other = faces_[i];
        if (!Overlaps(other.Box,face.Box)) { continue; }
        if (const auto crossing = TriangleCrossing({face.A,face.B,face.C},{other.A,other.B,other.C})) {
            ++report.CrossingCount;
            if (report.Crossings.size() < 256) { report.Crossings.push_back(*crossing); }
        }
    }
}

GarmentLayerContactReport GarmentContactSurface::Intersections(const GarmentContactSurface& other) const {
    GarmentLayerContactReport report;
    if (!nodes_.empty()) {
        for (const auto& face : other.faces_) { Intersections(0,face,report); }
    }
    return report;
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
    const auto wornPalette=HandbagWorld(id) ? detail::GarmentSkinPalette(body,EvaluatePose(id)) : std::vector<Mat4>{};
    const auto points = GarmentPoints(mesh,GetClothSurface(id).get(),part.SkinIndex ? world : world*part.Transform,
                                      part.SkinIndex ? std::span<const Mat4>(wornPalette.empty() ? palette : wornPalette) : std::span<const Mat4>{});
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

GarmentLayerContactReport Scene::InspectGarmentLayerContact(ObjectId first, ObjectId second) const {
    const auto wearer = GarmentWearer(GetObject(first));
    if (first == second || !wearer || wearer != GarmentWearer(GetObject(second))) {
        throw std::invalid_argument("Layer contact requires distinct garments on the same wearer.");
    }
    const auto palette = detail::GarmentSkinPalette(*GetObject(wearer).Model,EvaluatePose(wearer));
    const auto makeSurface = [&](ObjectId id) {
        const auto& model = *GetObject(id).Model;
        const auto& part = model.Parts.front();
        const auto& mesh = model.Meshes[part.MeshIndex].Primitives.front().Geometry;
        const auto world = GetWorldTransform(id);
        const auto wornPalette=HandbagWorld(id) ? detail::GarmentSkinPalette(*model.Garment->Body,EvaluatePose(id)) : std::vector<Mat4>{};
        const auto points = GarmentPoints(mesh,GetClothSurface(id).get(),part.SkinIndex ? world : world*part.Transform,
                                          part.SkinIndex ? std::span<const Mat4>(wornPalette.empty() ? palette : wornPalette) : std::span<const Mat4>{});
        return detail::GarmentContactSurface(mesh.Indices,points);
    };
    return makeSurface(first).Intersections(makeSurface(second));
}

} // namespace lv
