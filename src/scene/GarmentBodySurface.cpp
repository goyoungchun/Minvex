#include "GarmentBodySurface.h"
#include "ClothWork.h"
#include "core/TriangleClosest.h"

#include <algorithm>
#include <bit>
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

bool RayHitsBounds(Vec3 origin, Vec3 direction, const Bounds& box, float first, float last) {
    for (auto axis : {&Vec3::X,&Vec3::Y,&Vec3::Z}) {
        const float o=origin.*axis,d=direction.*axis,lo=box.Min.*axis,hi=box.Max.*axis;
        if (std::abs(d)<1e-7f) {
            if (o<lo || o>hi) { return false; }
            continue;
        }
        const auto a=(lo-o)/d,b=(hi-o)/d;
        first=std::max(first,std::min(a,b));
        last=std::min(last,std::max(a,b));
        if (first>last) { return false; }
    }
    return true;
}

std::optional<float> RayTriangleDistance(Vec3 origin, Vec3 direction, Vec3 a, Vec3 b, Vec3 c,
                                         float frontOrientation) {
    const auto ab=b-a,ac=c-a;
    const auto p=Cross(direction,ac);
    const auto determinant=Dot(ab,p);
    // Zero orientation accepts both sides. The signed value selects a front face.
    const auto facing=frontOrientation==0 ? std::abs(determinant) : determinant*frontOrientation;
    if (facing<1e-9f) { return std::nullopt; }
    const auto relative=origin-a;
    const auto q=Cross(relative,ab);
    const auto u=Dot(relative,p)/determinant,v=Dot(direction,q)/determinant;
    if (u<-.00001f || v<-.00001f || u+v>1.00001f) { return std::nullopt; }
    return Dot(ac,q)/determinant;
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

SkirtEnvelope GarmentContactSurface::FitSkirtEnvelope(Vec3 hip,Vec3 up,Vec3 side,float legLength,float gap,bool longHem) const {
    SkirtEnvelope shell{};
    shell.Origin=hip;
    shell.Up=up;
    shell.Side=side;
    shell.Forward=Cross(side,up);
    shell.Bottom=(longHem ? -2.35f : -1.65f)*legLength;
    shell.Step=(.75f*legLength-shell.Bottom)/(shell.Rows-1);
    shell.Gap=gap;
    for (auto& row:shell.Support) { row.fill(-std::numeric_limits<float>::infinity()); }
    ExtendSkirtEnvelope(shell);
    return shell;
}

void GarmentContactSurface::ExtendSkirtEnvelope(SkirtEnvelope& shell,unsigned extraRows) const {
    // Intersect actual body triangles with each plane. Interpolating the convex
    // sections keeps neighbouring pleats on the same side of a raised knee.
    for (const auto& face:faces_) {
        if (face.Arm) { continue; }
        const std::array p{face.A-shell.Origin,face.B-shell.Origin,face.C-shell.Origin};
        for (unsigned i=0;i<3;++i) {
            const auto a=p[i],b=p[(i+1)%3];
            const float h0=(Dot(a,shell.Up)-shell.Bottom)/shell.Step,h1=(Dot(b,shell.Up)-shell.Bottom)/shell.Step;
            if (std::abs(h1-h0)<1e-6f) { continue; }
            const int first=std::max(0,static_cast<int>(std::ceil(std::min(h0,h1))));
            const int last=std::min(int(shell.Rows)-1,static_cast<int>(std::floor(std::max(h0,h1))));
            for (int row=first;row<=last;++row) {
                const auto q=a+(b-a)*((row-h0)/(h1-h0));
                const float x=Dot(q,shell.Side),z=Dot(q,shell.Forward);
                const int adjacent=static_cast<int>(extraRows);
                for (unsigned j=0;j<shell.Sectors;++j) {
                    const auto [nx,nz]=SkirtDirections[j];
                    const float radius=x*nx+z*nz;
                    for (int section=std::max(0,row-adjacent);section<=std::min(int(shell.Rows)-1,row+adjacent);++section) {
                        shell.Support[section][j]=std::max(shell.Support[section][j],radius);
                    }
                }
            }
        }
    }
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

void GarmentContactSurface::RefitLayer(const ClothSurface& surface) {
    mirrored_=surface.Mirrored;
    Refit([&](auto i){return Point(surface.Vertices[i]);});
}

void GarmentContactSurface::RefitMesh(const MeshData& mesh,const Mat4& world,std::span<const Mat4> palette) {
    const auto points=GarmentPoints(mesh,nullptr,world,palette);
    mirrored_=world.LinearDeterminant()<0;
    Refit([&](auto index){return points[index];});
}

void GarmentContactSurface::RefitBody(const ModelAsset& body,std::span<const Mat4> palette,const Mat4& world) {
    const auto& vertices=body.Meshes.front().Primitives.front().Geometry.Vertices;
    std::vector<Vec3> points(vertices.size());
    for (std::size_t i=0;i<points.size();++i) {
        const auto p=world.TransformPoint(GarmentSkinPoint(vertices[i],palette));
        if (!std::isfinite(p.X) || !std::isfinite(p.Y) || !std::isfinite(p.Z)) {
            throw std::invalid_argument("Posed garment body exceeds the supported coordinate range.");
        }
        points[i]=p;
    }
    Refit([&](auto i){return points[i];});
}

template<class PointAt> void GarmentContactSurface::Refit(const PointAt& point) {
    columns_.clear();
    columnFaces_.clear();
    for (auto& f:faces_) {
        f.A=point(f.Triangle[0]); f.B=point(f.Triangle[1]); f.C=point(f.Triangle[2]);
        f.Box={Min(f.A,Min(f.B,f.C)),Max(f.A,Max(f.B,f.C))};
    }
    for (auto it=nodes_.rbegin();it!=nodes_.rend();++it) {
        auto& n=*it;
        if (n.Left) {
            const auto& a=nodes_[n.Left].Box;
            const auto& b=nodes_[n.Right].Box;
            n.Box={Min(a.Min,b.Min),Max(a.Max,b.Max)};
        } else if (n.First<n.End) {
            n.Box=faces_[n.First].Box;
            for (auto j=n.First+1;j<n.End;++j) {
                n.Box={Min(n.Box.Min,faces_[j].Box.Min),Max(n.Box.Max,faces_[j].Box.Max)};
            }
        }
    }
}

GarmentContactSurface::GarmentContactSurface(std::span<const std::uint32_t> indices, std::span<const Vec3> points, bool mirrored)
    : mirrored_(mirrored) {
    Initialize(indices,points);
}

GarmentContactSurface::GarmentContactSurface(const MeshData& mesh,const Mat4& world,std::span<const Mat4> palette)
    : mirrored_(world.LinearDeterminant()<0) {
    Initialize(mesh.Indices,GarmentPoints(mesh,nullptr,world,palette));
}

GarmentContactSurface::GarmentContactSurface(std::span<const std::array<std::uint32_t,3>> triangles,
                                           std::span<const Vec3> points, bool mirrored, Bounds region)
    : mirrored_(mirrored) {
    faces_.reserve(triangles.size());
    for (const auto triangle : triangles) { AddFace(triangle,points,&region); }
    Build();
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
    Build();
}

void GarmentContactSurface::Build() {
    if (faces_.empty()) { return; }
    const auto leaves=std::bit_ceil((faces_.size()+7)/8);
    nodes_.resize(2*leaves-1);
    Build(0,0,faces_.size());
}

void GarmentContactSurface::Build(std::size_t index,std::size_t begin,std::size_t end) {
    Bounds box = faces_[begin].Box;
    for (auto i = begin+1; i < end; ++i) {
        box = {Min(box.Min,faces_[i].Box.Min),Max(box.Max,faces_[i].Box.Max)};
    }
    nodes_[index]={box,begin,end};
    if (end-begin > 8) {
        const auto extent = box.Max-box.Min;
        const auto axis = extent.X > extent.Y && extent.X > extent.Z ? &Vec3::X : extent.Y > extent.Z ? &Vec3::Y : &Vec3::Z;
        const auto middle = begin+(end-begin)/2;
        std::nth_element(faces_.begin()+begin,faces_.begin()+middle,faces_.begin()+end,[axis](const Face& a, const Face& b) {
            return a.Box.Min.*axis+a.Box.Max.*axis < b.Box.Min.*axis+b.Box.Max.*axis;
        });
        // Median splits bound the tree height. Preassigned child slots let
        // the two partitions build concurrently without changing face order.
        const auto left=2*index+1,right=left+1;
        nodes_[index].Left=left;
        nodes_[index].Right=right;
        if (end-begin>=2048) {
            cloth::RunJobs(2,[&](std::size_t side) {
                if (side==0) { Build(left,begin,middle); }
                else { Build(right,middle,end); }
            });
        } else {
            Build(left,begin,middle);
            Build(right,middle,end);
        }
    }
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

bool GarmentContactSurface::OverlapsBounds(Bounds region) const {
    return !nodes_.empty() && Overlaps(nodes_.front().Box,region);
}

void GarmentContactSurface::PrepareDenseContact() {
    if (nodes_.empty() || !columns_.empty()) { return; }
    columns_.resize(GridX*GridY);
    const auto& [lo,hi]=nodes_.front().Box;
    // Exact projected bounds suffice for winding. A second range contains
    // the halo of faces that can be closest to a shallow contact in this cell.
    nearRadius_=std::min(.005f,.5f*std::max((hi.X-lo.X)/GridX,(hi.Y-lo.Y)/GridY));
    const auto visit=[&](auto emit) {
        for (std::uint32_t index=0;index<faces_.size();++index) {
            const auto& [min,max]=faces_[index].Box;
            const auto x=[&](float v){return ContactColumn(v,lo.X,hi.X,GridX);};
            const auto y=[&](float v){return ContactColumn(v,lo.Y,hi.Y,GridY);};
            const int left=x(min.X),right=x(max.X),bottom=y(min.Y),top=y(max.Y);
            const int lastX=x(max.X+nearRadius_),lastY=y(max.Y+nearRadius_);
            for (int row=y(min.Y-nearRadius_);row<=lastY;++row) {
                for (int col=x(min.X-nearRadius_);col<=lastX;++col) {
                    emit(columns_[row*GridX+col],index,col>=left && col<=right && row>=bottom && row<=top);
                }
            }
        }
    };
    visit([](Column& column,std::uint32_t,bool exact) {
        if (exact) { ++column.End; }
        ++column.NearEnd;
    });
    std::size_t count=0;
    for (auto& column:columns_) {
        const auto size=column.NearEnd;
        column.First=count;
        column.NearEnd=count+column.End;
        column.End=count;
        count+=size;
    }
    columnFaces_.resize(count);
    visit([&](Column& column,std::uint32_t face,bool exact) {
        columnFaces_[exact ? column.End++ : column.NearEnd++]=face;
        if (exact) {
            column.MinZ=std::min(column.MinZ,faces_[face].Box.Min.Z);
            column.MaxZ=std::max(column.MaxZ,faces_[face].Box.Max.Z);
        }
    });
}

const GarmentContactSurface::Column& GarmentContactSurface::ColumnAt(Vec3 point) const {
    const auto& [lo,hi]=nodes_.front().Box;
    return columns_[ContactColumn(point.Y,lo.Y,hi.Y,GridY)*GridX+ContactColumn(point.X,lo.X,hi.X,GridX)];
}

int GarmentContactSurface::Winding(Vec3 point) const {
    const auto& [lo,hi]=nodes_.front().Box;
    if (point.X<lo.X || point.X>hi.X || point.Y<lo.Y || point.Y>hi.Y || point.Z<lo.Z || point.Z>hi.Z) { return 0; }
    if (columns_.empty()) { return Crossings(0,point); }
    const auto& column=ColumnAt(point);
    if (point.Z<column.MinZ || point.Z>column.MaxZ) { return 0; }
    int winding=0;
    for (auto i=column.First;i<column.End;++i) { winding+=Crossing(faces_[columnFaces_[i]],point); }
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
    if (!columns_.empty()) {
        const auto& column=ColumnAt(point);
        distanceSquared=std::min(limit,nearRadius_*nearRadius_);
        bool tied=false;
        for (auto i=column.First;i<column.NearEnd;++i) {
            const auto& face=faces_[columnFaces_[i]];
            const auto dz=std::max(point.Z-face.Box.Max.Z,face.Box.Min.Z-point.Z);
            if (dz>0 && dz*dz>distanceSquared) { continue; }
            if (DistanceSquared(point,face.Box)>distanceSquared) { continue; }
            const auto w=ClosestTriangleWeights(point,face.A,face.B,face.C);
            const auto candidate=face.A+(face.B-face.A)*w[1]+(face.C-face.A)*w[2];
            const auto delta=candidate-point;
            const auto d=Dot(delta,delta);
            if (d<distanceSquared) {
                distanceSquared=d;
                surface=candidate;
                nearest=&face;
                tied=false;
            } else if (d==distanceSquared && nearest && (candidate.X!=surface.X || candidate.Y!=surface.Y || candidate.Z!=surface.Z)) {
                tied=true;
            }
        }
        // Equal-distance features must retain the normal BVH traversal order.
        if (nearest && !tied) {
            if (distanceSquared<=tolerance*tolerance) { return std::nullopt; }
            return BodyContact{surface,std::sqrt(distanceSquared)};
        }
        nearest=nullptr;
        distanceSquared=limit;
    }
    Closest(0,point,distanceSquared,surface,nearest);
    if (!nearest || distanceSquared <= tolerance*tolerance) { return std::nullopt; }
    return BodyContact{surface,std::sqrt(distanceSquared)};
}

std::optional<BodyEntry> GarmentContactSurface::FirstEntry(Vec3 start,Vec3 end) const {
    const auto delta=end-start;
    const auto length=std::sqrt(Dot(delta,delta));
    if (nodes_.empty() || length<1e-6f) { return std::nullopt; }
    const auto direction=delta*(1/length);
    auto distance=length;
    Vec3 normal;
    FirstEntry(0,start,direction,distance,normal);
    if (distance==length || Winding(start)!=0) { return std::nullopt; }
    return BodyEntry{start+direction*distance,normal};
}

void GarmentContactSurface::FirstEntry(std::size_t index,Vec3 start,Vec3 direction,float& distance,Vec3& normal) const {
    const auto& node=nodes_[index];
    if (!RayHitsBounds(start,direction,node.Box,0,distance)) { return; }
    if (node.Left) {
        FirstEntry(node.Left,start,direction,distance,normal);
        FirstEntry(node.Right,start,direction,distance,normal);
        return;
    }
    const auto orientation=mirrored_ ? -1.f : 1.f;
    for (auto i=node.First;i<node.End;++i) {
        const auto& face=faces_[i];
        const auto hit=RayTriangleDistance(start,direction,face.A,face.B,face.C,orientation);
        if (hit && *hit>=0 && *hit<distance) {
            distance=*hit;
            const auto cross=Cross(face.B-face.A,face.C-face.A);
            normal=cross*(orientation/std::sqrt(Dot(cross,cross)));
        }
    }
}

float GarmentContactSurface::OutermostDistance(Vec3 origin,Vec3 direction,float reach,bool ignoreArms) const {
    float distance=0;
    if (!nodes_.empty()) { Outermost(0,origin,direction,reach,ignoreArms,distance); }
    return distance;
}

void GarmentContactSurface::Outermost(std::size_t index,Vec3 origin,Vec3 direction,float reach,bool ignoreArms,float& distance) const {
    const auto& node=nodes_[index];
    if (!RayHitsBounds(origin,direction,node.Box,distance,reach)) { return; }
    if (node.Left) {
        Outermost(node.Left,origin,direction,reach,ignoreArms,distance);
        Outermost(node.Right,origin,direction,reach,ignoreArms,distance);
        return;
    }
    for (auto i=node.First;i<node.End;++i) {
        const auto& face=faces_[i];
        if (ignoreArms && face.Arm) { continue; }
        const auto hit=RayTriangleDistance(origin,direction,face.A,face.B,face.C,0);
        if (hit && *hit<=reach) { distance=std::max(distance,*hit); }
    }
}

std::optional<LayerContact> GarmentContactSurface::NearestPatch(Vec3 point,float radius) const {
    if (nodes_.empty()) { return std::nullopt; }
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
    return LayerContact{surface,normal,nearest->Triangle,ClosestTriangleWeights(surface,nearest->A,nearest->B,nearest->C)};
}

std::optional<LayerContact> GarmentContactSurface::ContactWithOuterLayer(Vec3 point, float thickness, bool outside) const {
    // A local, one-sided contact band also works with open hems and cuffs.
    const auto patch=NearestPatch(point,std::max(thickness,.025f));
    if (!patch) { return std::nullopt; }
    const auto normal=patch->Normal*(outside ? 1.f : -1.f);
    const auto offset = point-patch->Surface;
    const auto height = Dot(offset,normal);
    constexpr float edgeSlop = .003f;
    if (height >= thickness || Dot(offset,offset)-height*height > edgeSlop*edgeSlop) { return std::nullopt; }
    return LayerContact{point+normal*(thickness-height),normal,patch->Triangle,patch->Weights};
}

template<class Visitor>
bool GarmentContactSurface::VisitCrossings(std::size_t index, const Face& face, const Visitor& visit) const {
    const auto& node=nodes_[index];
    if (!Overlaps(node.Box,face.Box)) { return false; }
    if (node.Left) {
        return VisitCrossings(node.Left,face,visit) || VisitCrossings(node.Right,face,visit);
    }
    for (auto i=node.First;i<node.End;++i) {
        const auto& other=faces_[i];
        if (!Overlaps(other.Box,face.Box)) { continue; }
        if (const auto crossing=TriangleCrossing({face.A,face.B,face.C},{other.A,other.B,other.C})) {
            if (visit(other,*crossing)) { return true; }
        }
    }
    return false;
}

std::optional<Vec3> GarmentContactSurface::CrossingNormal(const std::array<Vec3,3>& positions) const {
    if (nodes_.empty()) { return {}; }
    const auto [a,b,c]=positions;
    const Face face{a,b,c,{Min(a,Min(b,c)),Max(a,Max(b,c))},{}};
    std::optional<Vec3> crossed;
    VisitCrossings(0,face,[&](const Face& inner,const GarmentLayerCrossing&) {
        const auto n=Cross(inner.B-inner.A,inner.C-inner.A);
        crossed=n*(1/std::sqrt(Dot(n,n)));
        return true;
    });
    return crossed;
}

Vec3 GarmentContactSurface::SeparateOuterFace(const std::array<Vec3,3>& positions,float gap) const {
    if (nodes_.empty()) { return {}; }
    const auto [a,b,c]=positions;
    const Face face{a,b,c,{Min(a,Min(b,c)),Max(a,Max(b,c))},{}};
    Vec3 offset;
    float depth=0;
    VisitCrossings(0,face,[&](const Face& other,const GarmentLayerCrossing&) {
        const auto cross=Cross(other.B-other.A,other.C-other.A);
        const auto length=std::sqrt(Dot(cross,cross));
        if (length<1e-10f) { return false; }
        const auto normal=cross*((mirrored_ ? -1.f : 1.f)/length);
        const auto needed=gap-std::min({Dot(face.A-other.A,normal),Dot(face.B-other.A,normal),Dot(face.C-other.A,normal)});
        if (needed>depth) {
            depth=needed;
            offset=normal*std::min(needed,.022f);
        }
        return false;
    });
    return offset;
}

GarmentLayerContactReport GarmentContactSurface::Intersections(const GarmentContactSurface& other) const {
    GarmentLayerContactReport report;
    if (!nodes_.empty()) {
        const auto record=[&](const Face&,const GarmentLayerCrossing& crossing) {
            ++report.CrossingCount;
            if (report.Crossings.size()<256) { report.Crossings.push_back(crossing); }
            return false;
        };
        for (const auto& face : other.faces_) { VisitCrossings(0,face,record); }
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
