#include "GarmentPatterns.h"
#include "ImportCommon.h"
#include "../core/TriangleClosest.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <set>

namespace lv {
namespace {
struct StyleInfo { const char* Name; GarmentRegion Region; bool Fabric; };
constexpr StyleInfo Styles[]{
    {"Baseball cap",GarmentRegion::Head,false}, {"Wide-leg jeans",GarmentRegion::LowerBody,true},
    {"Hoodie",GarmentRegion::UpperBody,true}, {"Leather sneakers",GarmentRegion::Footwear,false},
    {"Pleated skirt",GarmentRegion::LowerBody,true}, {"Gym shorts",GarmentRegion::LowerBody,true},
    {"Fitted T-shirt",GarmentRegion::UpperBody,true}, {"Crew-neck T-shirt",GarmentRegion::UpperBody,true},
    {"Handbag",GarmentRegion::Hand,false}, {"High heels",GarmentRegion::Footwear,false},
    {"Over-ear headphones",GarmentRegion::Head,false}, {"Eyeglasses",GarmentRegion::Head,false},
    {"Dress shirt",GarmentRegion::UpperBody,true}, {"Custom garment",GarmentRegion::UpperBody,false}
};
const StyleInfo& Style(GarmentStyle style) {
    const auto i = static_cast<std::size_t>(style);
    if (i >= std::size(Styles)) { throw std::invalid_argument("Unknown garment style."); }
    return Styles[i];
}
bool InRange(float x, float low, float high) { return x >= low && x <= high; }
Vec3 Point(const Vertex& v) { return {v.Position[0],v.Position[1],v.Position[2]}; }
Vec3 Difference(Vec3 a, Vec3 b) { return {a.X-b.X,a.Y-b.Y,a.Z-b.Z}; }
float DistanceSquared(Vec3 a, Vec3 b) {
    const auto d = Difference(a,b);
    return d.X*d.X + d.Y*d.Y + d.Z*d.Z;
}
JointId JointIndex(const SkeletonAsset& skeleton,std::string_view name) {
    const auto found = std::ranges::find(skeleton.Joints,name,&SkeletonJoint::Name);
    if (found == skeleton.Joints.end()) { throw std::invalid_argument("The garment requires a built-in human rig."); }
    return static_cast<JointId>(found-skeleton.Joints.begin());
}
std::vector<Vec3> Slice(const MeshData& mesh, float cut, bool arm) {
    std::vector<Vec3> points;
    for (std::size_t i = 0; i < mesh.Indices.size(); i += 3) {
        for (std::size_t j = 0; j < 3; ++j) {
            const auto a = Point(mesh.Vertices[mesh.Indices[i+j]]);
            const auto b = Point(mesh.Vertices[mesh.Indices[i+(j+1)%3]]);
            const auto x = arm ? a.X : a.Y, y = arm ? b.X : b.Y;
            if ((x < cut) == (y < cut)) { continue; }
            const auto t = (cut-x)/(y-x);
            points.push_back({std::lerp(a.X,b.X,t),std::lerp(a.Y,b.Y,t),std::lerp(a.Z,b.Z,t)});
        }
    }
    return points;
}
detail::GarmentSection SectionBounds(std::span<const Vec3> points, bool arm, Vec3 fallback) {
    if (points.empty()) { return {arm ? fallback.Y : fallback.X,fallback.Z,.024f,.024f}; }
    float a = std::numeric_limits<float>::max(), b = -a, c = a, d = b;
    for (const auto p : points) {
        const auto axis = arm ? p.Y : p.X;
        a = std::min(a,axis); b = std::max(b,axis);
        c = std::min(c,p.Z); d = std::max(d,p.Z);
    }
    detail::GarmentSection s{(a+b)*.5f,(c+d)*.5f,std::max((b-a)*.5f,.008f),std::max((d-c)*.5f,.008f)};
    float expand = 1;
    for (auto p : points) {
        expand = std::max(expand,std::hypot(((arm ? p.Y : p.X)-s.X)/s.Width,(p.Z-s.Z)/s.Depth));
    }
    s.Width *= expand;
    s.Depth *= expand;
    return s;
}

float MapHeight(const detail::GarmentFigure& from, const detail::GarmentFigure& to, float y) {
    if (y < from.Hip) { return y*to.Hip/from.Hip; }
    if (y < from.Shoulder) { return std::lerp(to.Hip,to.Shoulder,(y-from.Hip)/(from.Shoulder-from.Hip)); }
    return std::lerp(to.Shoulder,to.Height,(y-from.Shoulder)/(from.Height-from.Shoulder));
}
Vec3 Anchor(const detail::GarmentFigure& figure, GarmentRegion region, float x) {
    switch (region) {
    case GarmentRegion::UpperBody: return figure.Joint("Chest");
    case GarmentRegion::LowerBody: return figure.Joint("Pelvis");
    case GarmentRegion::Footwear: return figure.Joint(x >= 0 ? "Foot.L" : "Foot.R");
    case GarmentRegion::Head: return figure.Joint("Head");
    case GarmentRegion::Hand: return figure.Joint("Palm.R");
    }
    throw std::invalid_argument("Unknown garment fit region.");
}
void Place(detail::GarmentPattern& pattern, const detail::GarmentFigure& from,
           const detail::GarmentFigure& to, GarmentRegion region) {
    const auto left = Difference(Anchor(to,region,1),Anchor(from,region,1));
    const auto right = Difference(Anchor(to,region,-1),Anchor(from,region,-1));
    for (auto& vertex : pattern.Mesh.Vertices) {
        auto& p = vertex.Position;
        const auto offset = p[0] >= 0 ? left : right;
        p = {p[0]+offset.X,p[1]+offset.Y,p[2]+offset.Z};
    }
}

detail::GarmentPattern CustomPattern(const GarmentSpec& spec, const detail::GarmentFigure& from,
                                     const detail::GarmentFigure& to, bool cloth) {
    const auto& source = *spec.Source;
    const auto& part = source.Parts.front();
    const auto& primitive = source.Meshes.at(part.MeshIndex).Primitives.front();
    detail::GarmentPattern result{primitive.Geometry,{},0};
    ValidateMesh(result.Mesh);
    const auto& angles = spec.RotationDegrees;
    if (!InRange(spec.SourceScale,.00001f,100.f) ||
        !std::ranges::all_of(spec.OffsetMeters,[](float p) { return std::isfinite(p); }) ||
        !std::ranges::all_of(angles,[](float a) { return InRange(a,-3600.f,3600.f); })) {
        throw std::invalid_argument("Invalid imported garment alignment.");
    }
    constexpr float radians = std::numbers::pi_v<float>/180.f;
    const auto offset = spec.OffsetMeters;
    const float scale = spec.SourceScale, z = angles[2]*radians*.5f;
    const auto sourceTransform = Mat4::Translation({offset[0],offset[1],offset[2]}) *
        Mat4::Rotation({0,0,std::sin(z),std::cos(z)}) * Mat4::RotationY(angles[1]*radians) *
        Mat4::RotationX(angles[0]*radians) * Mat4::Scale({scale,scale,scale}) * part.Transform;
    if (sourceTransform.LinearDeterminant() < 0) {
        for (std::size_t i = 0; i < result.Mesh.Indices.size(); i += 3) {
            std::swap(result.Mesh.Indices[i+1],result.Mesh.Indices[i+2]);
        }
    }
    const float width = spec.Fit.WidthPercent*.01f*(1+.075f*spec.Fit.Size);
    const float length = spec.Fit.LengthPercent*.01f*(1+.025f*spec.Fit.Size);
    float minY = std::numeric_limits<float>::max(), maxY = -minY;
    std::vector<float> authoredY;
    authoredY.reserve(result.Mesh.Vertices.size());
    for (const auto& v : result.Mesh.Vertices) {
        const auto p = sourceTransform.TransformPoint(Point(v));
        minY = std::min(minY,p.Y); maxY = std::max(maxY,p.Y);
        authoredY.push_back(p.Y);
    }
    // Sample the body profile once per height band. Imported apparel may have thousands of vertices.
    constexpr unsigned Samples = 64;
    struct Band { detail::GarmentSection From, To; };
    std::array<std::array<Band,Samples+1>,3> bands{};
    const bool torso = spec.Region == GarmentRegion::UpperBody || spec.Region == GarmentRegion::LowerBody;
    if (spec.Fit.FollowBody && torso) {
        for (unsigned i = 0; i <= Samples; ++i) {
            const float y = std::lerp(minY,maxY,float(i)/Samples);
            const auto destY = MapHeight(from,to,y);
            for (int side : {-1,0,1}) {
                const int section = spec.Region == GarmentRegion::LowerBody && y < from.Crotch-.02f ? side : 0;
                bands[side+1][i] = {from.Section(y,section),to.Section(destY,section)};
            }
        }
    }
    const std::array sourceAnchor{Anchor(from,spec.Region,-1),Anchor(from,spec.Region,1)};
    const std::array targetAnchor{Anchor(to,spec.Region,-1),Anchor(to,spec.Region,1)};
    const auto sourceShoulder = from.Joint("UpperArm.L"), targetShoulder = to.Joint("UpperArm.L");
    const auto sourceReach = from.Joint("Palm.L").X-sourceShoulder.X, targetReach = to.Joint("Palm.L").X-targetShoulder.X;
    const bool footwear = spec.Region == GarmentRegion::Footwear;
    const std::array sourceFeet{footwear ? from.Foot(-1) : Bounds{},footwear ? from.Foot(1) : Bounds{}};
    const std::array targetFeet{footwear ? to.Foot(-1) : Bounds{},footwear ? to.Foot(1) : Bounds{}};
    std::array<float,2> toe{}, heel{};
    if (footwear) {
        toe.fill(-std::numeric_limits<float>::max());
        heel.fill(std::numeric_limits<float>::max());
        for (const auto& vertex : result.Mesh.Vertices) {
            const auto p = sourceTransform.TransformPoint(Point(vertex));
            const auto side = p.X >= 0 ? 1 : 0;
            heel[side] = std::min(heel[side],p.Z);
            toe[side] = std::max(toe[side],p.Z);
        }
    }
    for (auto& vertex : result.Mesh.Vertices) {
        const auto p = sourceTransform.TransformPoint(Point(vertex));
        const auto side = p.X >= 0 ? 1 : 0;
        const auto a = sourceAnchor[side], b = targetAnchor[side];
        Vec3 q{b.X+(p.X-a.X)*width,b.Y+(p.Y-a.Y)*length,b.Z+(p.Z-a.Z)*width};
        if (spec.Fit.FollowBody && torso) {
            const float band = std::clamp((p.Y-minY)/std::max(maxY-minY,1e-5f),0.f,1.f)*Samples;
            const auto i = std::min(static_cast<unsigned>(band),Samples-1);
            const auto& sections = bands[p.X >= 0 ? 2 : 0];
            const float t = band-i;
            const auto fit = [&](float value, float detail::GarmentSection::* center,
                                 float detail::GarmentSection::* radius) {
                const auto start = std::lerp(sections[i].From.*center,sections[i+1].From.*center,t);
                const auto end = std::lerp(sections[i].To.*center,sections[i+1].To.*center,t);
                const auto fromRadius = std::lerp(sections[i].From.*radius,sections[i+1].From.*radius,t);
                const auto toRadius = std::lerp(sections[i].To.*radius,sections[i+1].To.*radius,t);
                return end+(value-start)*width*std::clamp(toRadius/fromRadius,.60f,1.65f);
            };
            q.X = fit(p.X,&detail::GarmentSection::X,&detail::GarmentSection::Width);
            q.Z = fit(p.Z,&detail::GarmentSection::Z,&detail::GarmentSection::Depth);
            q.Y = b.Y+(MapHeight(from,to,p.Y)-b.Y)*length;
            if (spec.Region == GarmentRegion::UpperBody) {
                const auto s = sourceShoulder, d = targetShoulder;
                const float blend = std::clamp((std::abs(p.X)-s.X+.02f)/.08f,0.f,1.f);
                const float arm = (std::abs(p.X)-s.X)*targetReach/sourceReach;
                q.X = std::lerp(q.X,std::copysign(d.X+arm*length,p.X),blend);
                q.Y = std::lerp(q.Y,d.Y+(p.Y-s.Y)*width,blend);
                q.Z = std::lerp(q.Z,d.Z+(p.Z-s.Z)*width,blend);
            }
        } else if (footwear) {
            const auto sourceFoot = sourceFeet[side], targetFoot = targetFeet[side];
            const float original = toe[side]-heel[side];
            if (original <= .0001f) { throw std::invalid_argument("A footwear mesh requires a length along Z."); }
            const float size = std::max(spec.Fit.ShoeLengthMm*.001f*length,spec.Fit.FollowBody ?
                targetFoot.Max.Z-targetFoot.Min.Z+.012f : .10f);
            q.Z = b.Z+(p.Z-a.Z)*size/original;
            if (spec.Fit.FollowBody) {
                q.X = b.X+(q.X-b.X)*(targetFoot.Max.X-targetFoot.Min.X)/(sourceFoot.Max.X-sourceFoot.Min.X);
            }
            result.ShoeLengthMm = std::max(result.ShoeLengthMm,size*1000);
        } else if (spec.Fit.FollowBody) {
            const float statureRatio = to.Height/from.Height;
            q = {b.X+(q.X-b.X)*statureRatio,b.Y+(q.Y-b.Y)*statureRatio,b.Z+(q.Z-b.Z)*statureRatio};
        }
        vertex.Position = {q.X,q.Y,q.Z};
    }
    if (cloth) {
        result.Pins = spec.CustomPins;
        if (result.Pins.empty()) {
            std::set<std::array<float,3>> welded;
            for (std::size_t i = 0; i < authoredY.size(); ++i) {
                if (authoredY[i] >= maxY-(maxY-minY)*.08f &&
                    (!spec.CustomFabric.WeldSeams || welded.insert(result.Mesh.Vertices[i].Position).second)) {
                    result.Pins.push_back(static_cast<std::uint32_t>(i));
                }
            }
        }
        if (result.Pins.size() == result.Mesh.Vertices.size() && spec.CustomPins.empty()) {
            throw std::invalid_argument("Choose custom pin vertices for this garment.");
        }
    }
    return result;
}

std::uint16_t PaletteIndex(const ModelAsset& body, std::string_view name) {
    const auto joint = JointIndex(body.Skeleton,name);
    const auto& indices = body.Skins.front().Joints;
    const auto found = std::ranges::find(indices,joint);
    if (found == indices.end()) { throw std::invalid_argument("The garment requires a deform joint."); }
    return static_cast<std::uint16_t>(found-indices.begin());
}

struct BodyTriangle {
    std::array<const Vertex*,3> Vertices;
    Bounds Box;
};

void BindTrouserVertex(Vertex& vertex, std::span<const BodyTriangle> triangles, std::uint16_t pelvis, float legBlend) {
    const auto point = Point(vertex);
    float best = std::numeric_limits<float>::infinity();
    const BodyTriangle* closest = nullptr;
    std::array<float,3> barycentric{};
    for (const auto& triangle : triangles) {
        const auto& [lo,hi] = triangle.Box;
        const Vec3 boxPoint{std::clamp(point.X,lo.X,hi.X),std::clamp(point.Y,lo.Y,hi.Y),std::clamp(point.Z,lo.Z,hi.Z)};
        if (DistanceSquared(point,boxPoint) >= best) { continue; }
        const auto& [first,second,third] = triangle.Vertices;
        const auto a = Point(*first), b = Point(*second), c = Point(*third);
        const auto weights = detail::ClosestTriangleWeights(point,a,b,c);
        const Vec3 surface{a.X*weights[0]+b.X*weights[1]+c.X*weights[2],
                           a.Y*weights[0]+b.Y*weights[1]+c.Y*weights[2],
                           a.Z*weights[0]+b.Z*weights[1]+c.Z*weights[2]};
        const auto distance = DistanceSquared(point,surface);
        if (distance < best) { best = distance; closest = &triangle; barycentric = weights; }
    }
    std::array<float,MaxSkinJoints> jointWeights{};
    jointWeights[pelvis] = 1-legBlend;
    for (std::size_t i = 0; i < barycentric.size(); ++i) {
        const auto& v = *closest->Vertices[i];
        for (std::size_t j = 0; j < v.Joints.size(); ++j) {
            jointWeights[v.Joints[j]] += barycentric[i]*v.Weights[j]*legBlend;
        }
    }
    float sum = 0;
    for (std::size_t i = 0; i < vertex.Joints.size(); ++i) {
        const auto max = std::ranges::max_element(jointWeights);
        vertex.Joints[i] = static_cast<std::uint16_t>(max-jointWeights.begin());
        vertex.Weights[i] = *max;
        sum += *max;
        *max = 0;
    }
    for (auto& weight : vertex.Weights) { weight /= sum; }
}

void BindGarment(MeshData& mesh, const detail::GarmentFigure& figure, const GarmentData& data, GarmentRegion region) {
    const auto& body = *data.Body;
    const auto head = PaletteIndex(body,"Head"), hand = PaletteIndex(body,"Palm.R"), pelvis = PaletteIndex(body,"Pelvis");
    const auto left = PaletteIndex(body,"Foot.L"), right = PaletteIndex(body,"Foot.R");
    std::vector<const Vertex*> byHeight;
    if (region == GarmentRegion::UpperBody) {
        byHeight.reserve(figure.BodyMesh.Vertices.size());
        for (const auto& point : figure.BodyMesh.Vertices) { byHeight.push_back(&point); }
        std::stable_sort(byHeight.begin(),byHeight.end(),[](const Vertex* a,const Vertex* b) { return a->Position[1] < b->Position[1]; });
    }
    std::vector<BodyTriangle> triangles;
    if (region == GarmentRegion::LowerBody && data.Spec.Style != GarmentStyle::PleatedSkirt) {
        const auto& indices = figure.BodyMesh.Indices;
        const auto& vertices = figure.BodyMesh.Vertices;
        triangles.reserve(indices.size()/3);
        for (std::size_t i = 0; i < indices.size(); i += 3) {
            const auto& a = vertices[indices[i]], &b = vertices[indices[i+1]], &c = vertices[indices[i+2]];
            Bounds box;
            const auto axes = {&Vec3::X,&Vec3::Y,&Vec3::Z};
            std::size_t axis = 0;
            for (const auto coordinate : axes) {
                box.Min.*coordinate = std::min({a.Position[axis],b.Position[axis],c.Position[axis]});
                box.Max.*coordinate = std::max({a.Position[axis],b.Position[axis],c.Position[axis]});
                ++axis;
            }
            triangles.push_back({{&a,&b,&c},box});
        }
    }
    for (auto& vertex : mesh.Vertices) {
        const auto p = Point(vertex);
        auto joint = pelvis;
        switch (region) {
        case GarmentRegion::Head: joint = head; break;
        case GarmentRegion::Hand: joint = hand; break;
        case GarmentRegion::Footwear: joint = p.X >= 0 ? left : right; break;
        case GarmentRegion::LowerBody: {
            const float t = std::clamp((figure.Waist-.026f-p.Y)/.09f,0.f,1.f);
            if (triangles.empty() || t == 0) { break; }
            BindTrouserVertex(vertex,triangles,pelvis,t*t*(3-2*t));
            continue;
        }
        case GarmentRegion::UpperBody: {
            const Vertex* nearest = nullptr;
            float distance = std::numeric_limits<float>::max();
            const auto middle = std::ranges::lower_bound(byHeight,p.Y,{},[](const Vertex* v) { return v->Position[1]; });
            const auto search = [&](auto from,auto end) {
                for (auto i = from; i != end; ++i) {
                    const auto candidate = *i;
                    const float dy = candidate->Position[1]-p.Y;
                    if (dy*dy > distance) { break; }
                    const auto d = DistanceSquared(p,Point(*candidate));
                    if (d < distance) { distance = d; nearest = candidate; }
                }
            };
            search(middle,byHeight.end());
            search(std::make_reverse_iterator(middle),byHeight.rend());
            vertex.Joints = nearest->Joints;
            vertex.Weights = nearest->Weights;
            continue;
        }
        }
        vertex.Joints = {joint,joint,joint,joint};
        vertex.Weights = {1,0,0,0};
    }
}
void Colliders(GarmentData& data, const detail::GarmentFigure& f, GarmentRegion region) {
    const auto add = [&](Vec3 from, Vec3 to, float radius, std::string_view joint) {
        data.RestColliders.push_back({from,to,std::max(radius,.014f)});
        data.ColliderJoints.push_back(PaletteIndex(*data.Body,joint));
    };
    if (region == GarmentRegion::UpperBody || region == GarmentRegion::LowerBody) {
        const float bottom = region == GarmentRegion::UpperBody ? f.Hip : f.Crotch+.021f;
        const float top = region == GarmentRegion::UpperBody ? f.Shoulder-.064f : f.Waist-.028f;
        const auto shape = f.Section((bottom+top)*.5f);
        const float radius = shape.Depth*.71f;
        for (float side : {0.f,-1.f,1.f}) {
            const float x = side*std::max(shape.Width-radius,.012f)*.89f;
            add({x,bottom,shape.Z},{x,top,shape.Z},radius*(side == 0 ? 1.f : .77f),
                region == GarmentRegion::UpperBody ? "Belly" : "Pelvis");
        }
        for (int side : {-1,1}) {
            const char* start, *mid, *end;
            if (region == GarmentRegion::UpperBody) {
                start = side > 0 ? "UpperArm.L" : "UpperArm.R";
                mid = side > 0 ? "Forearm.L" : "Forearm.R";
                end = side > 0 ? "Palm.L" : "Palm.R";
            } else {
                start = side > 0 ? "Hip.L" : "Hip.R";
                mid = side > 0 ? "Shin.L" : "Shin.R";
                end = side > 0 ? "Foot.L" : "Foot.R";
            }
            const auto a = f.Joint(start), b = f.Joint(mid), c = f.Joint(end);
            const auto s = region == GarmentRegion::UpperBody ? f.Arm(std::abs(a.X+b.X)*.5f) : f.Section((a.Y+b.Y)*.5f,side);
            const auto t = region == GarmentRegion::UpperBody ? f.Arm(std::abs(b.X+c.X)*.5f) : f.Section((b.Y+c.Y)*.5f,side);
            add(a,b,std::min(s.Width,s.Depth)*.73f,start);
            add(b,c,std::min(t.Width,t.Depth)*.73f,mid);
        }
    }
}
ClothMaterial Fabric(GarmentStyle style) {
    ClothMaterial material;
    material.Thickness = .0035f;
    material.SolverIterations = 5;
    material.StretchCompliance = .0000007f;
    material.BendCompliance = 1.8f;
    material.Damping = 2.5f;
    if (style == GarmentStyle::WideLegJeans) {
        material.SurfaceDensity = .40f; material.BendCompliance = .65f; material.StretchCompliance = .00000015f;
    } else if (style == GarmentStyle::Hoodie) {
        material.SurfaceDensity = .32f; material.BendCompliance = 1.15f;
    } else if (style == GarmentStyle::PleatedSkirt) {
        material.SurfaceDensity = .16f; material.BendCompliance = .95f;
    } else if (style == GarmentStyle::GymShorts) {
        material.SurfaceDensity = .14f; material.StretchCompliance = .00000045f;
    }
    return material;
}
} // namespace

namespace detail {
GarmentFigure::GarmentFigure(const ModelAsset& body)
    : BodyMesh(body.Meshes.front().Primitives.front().Geometry),
      Pose(ComposePose(body.Skeleton,ReferencePoseBuffer(body.Skeleton))), Skeleton(body.Skeleton),
      Height(body.Human->Measurements.HeightCm*.01f), Shoulder(Joint("UpperArm.L").Y), Waist(Joint("Belly").Y+.01f),
      Hip(Joint("Pelvis").Y), Crotch(Hip-.087f*Height) {
    for (const auto& v : BodyMesh.Vertices) {
        const auto p = Point(v);
        if (std::abs(p.X) < .025f && p.Y < Hip && p.Y > Hip-.15f*Height) { Crotch = std::min(Crotch,p.Y+.015f); }
    }
}
Vec3 GarmentFigure::Joint(std::string_view name) const {
    return Pose.Global.at(JointIndex(Skeleton,name)).TransformPoint({});
}
GarmentSection GarmentFigure::Section(float y, int side) const {
    auto points = Slice(BodyMesh,y,false);
    if (side) {
        std::erase_if(points,[=](Vec3 p) { return p.X*side < 0; });
    } else if (y > Shoulder-.050f*Height) {
        const auto reach = Joint("UpperArm.L").X + .015f;
        std::erase_if(points,[=](Vec3 p) { return std::abs(p.X) > reach; });
    }
    const auto fallback = side ? Joint(side > 0 ? "Hip.L" : "Hip.R") : Joint("Pelvis");
    return SectionBounds(points,false,fallback);
}
GarmentSection GarmentFigure::Arm(float x) const {
    auto points = Slice(BodyMesh,x,true);
    const auto shoulder = Joint("UpperArm.L");
    const auto hand = Joint("Palm.L");
    const float t = std::clamp((x-shoulder.X)/(hand.X-shoulder.X),0.f,1.f);
    const float y = std::lerp(shoulder.Y,hand.Y,t);
    std::erase_if(points,[=](Vec3 p) { return std::abs(p.Y-y) > .105f; });
    return SectionBounds(points,true,{x,y,std::lerp(shoulder.Z,hand.Z,t)});
}
Bounds GarmentFigure::Foot(int side) const {
    const auto ankle = Joint(side > 0 ? "Foot.L" : "Foot.R");
    Bounds bounds{ankle,ankle};
    for (const auto& v : BodyMesh.Vertices) {
        const auto p = Point(v);
        if (p.X*side <= 0 || p.Y > ankle.Y+.015f) { continue; }
        bounds.Min = {std::min(bounds.Min.X,p.X),std::min(bounds.Min.Y,p.Y),std::min(bounds.Min.Z,p.Z)};
        bounds.Max = {std::max(bounds.Max.X,p.X),std::max(bounds.Max.Y,p.Y),std::max(bounds.Max.Z,p.Z)};
    }
    return bounds;
}
} // namespace detail

const char* GarmentName(GarmentStyle style) { return Style(style).Name; }
GarmentRegion GetGarmentRegion(GarmentStyle style) { return Style(style).Region; }
bool IsFabricGarment(GarmentStyle style) { return Style(style).Fabric; }

ModelHandle MakeGarmentModel(const ModelHandle& body, const GarmentSpec& spec) {
    if (!body || !body->Human || body->Skins.empty()) { throw std::invalid_argument("Fit a garment to a built-in human model."); }
    const auto& fit = spec.Fit;
    if (!InRange(fit.Size,-1,3) || !InRange(fit.ShoeLengthMm,230,290) ||
        !InRange(fit.WidthPercent,75,135) || !InRange(fit.LengthPercent,75,135)) {
        throw std::invalid_argument("Garment dimensions are outside the supported range.");
    }
    const bool custom = spec.Style == GarmentStyle::Custom;
    const auto region = custom ? spec.Region : GetGarmentRegion(spec.Style);
    const bool cloth = fit.SimulateCloth && (custom || IsFabricGarment(spec.Style));
    if (custom) {
        spec.CustomFabric.Validate();
        const auto& source = spec.Source;
        if (!source || source->Parts.size() != 1 || !source->Animations.empty() || source->Garment ||
            source->Human || source->Terrain || source->Parts.front().SkinIndex) {
            throw std::invalid_argument("Custom garment requires one static triangle primitive in the reference pose.");
        }
        const auto& primitives = source->Meshes.at(source->Parts.front().MeshIndex).Primitives;
        if (primitives.size() != 1 || primitives.front().HasSkinning || !primitives.front().MorphTargets.empty()) {
            throw std::invalid_argument("Custom garment requires one primitive without skinning or morph targets.");
        }
        if (cloth && (primitives.front().Geometry.Vertices.size() > MaxClothVertices ||
                      primitives.front().Geometry.Indices.size()/3 > MaxClothTriangles)) {
            throw std::invalid_argument("Custom garment exceeds the cloth geometry budget. Simplify its mesh or disable simulation.");
        }
        if (spec.CustomPins.size() > MaxClothVertices ||
            std::ranges::any_of(spec.CustomPins,[&](auto pin) {
                return pin >= MaxClothVertices || pin >= primitives.front().Geometry.Vertices.size();
            }) || std::set(spec.CustomPins.begin(),spec.CustomPins.end()).size() != spec.CustomPins.size()) {
            throw std::invalid_argument("Custom pins must name distinct vertices within the cloth geometry budget.");
        }
    } else if (spec.Source || !spec.CustomPins.empty()) {
        throw std::invalid_argument("Source geometry and custom pins are only used for custom garments.");
    }

    const detail::GarmentFigure figure(*body);
    detail::GarmentPattern pattern;
    if (custom || !fit.FollowBody) {
        const auto reference = MakeHumanModel(custom ? spec.ReferenceBody : body->Human->Preset);
        const detail::GarmentFigure original(*reference);
        if (custom) {
            pattern = CustomPattern(spec,original,figure,cloth);
            ValidateMesh(pattern.Mesh);
        }
        else {
            pattern = detail::CutGarment(original,spec);
            Place(pattern,original,figure,region);
        }
    } else {
        pattern = detail::CutGarment(figure,spec);
    }

    auto data = std::make_shared<GarmentData>();
    data->Spec = spec;
    data->Body = body;
    data->Pins = std::move(pattern.Pins);
    data->UsesCloth = cloth;
    data->Fabric = custom ? spec.CustomFabric : Fabric(spec.Style);
    data->FittedShoeLengthMm = pattern.ShoeLengthMm;
    auto& fitReport = data->FitReport;
    fitReport.Requested = fit;
    fitReport.PatternReference = custom ? spec.ReferenceBody : body->Human->Preset;
    fitReport.BodyAdapted = fit.FollowBody;
    if (region == GarmentRegion::Footwear) {
        const float length = fit.LengthPercent*.01f*(1+.025f*fit.Size);
        fitReport.ShoeLengthAfterGradingMm = fit.ShoeLengthMm*length;
        fitReport.AppliedShoeLengthMm = pattern.ShoeLengthMm;
        fitReport.ShoeLengthIncreasedForClearance = fit.FollowBody &&
            fitReport.AppliedShoeLengthMm > fitReport.ShoeLengthAfterGradingMm+.001f;
    }
    if (cloth) { Colliders(*data,figure,region); }
    BindGarment(pattern.Mesh,figure,*data,region);
    detail::FinishGarmentMesh(pattern.Mesh);
    auto model = std::make_shared<ModelAsset>();
    model->Format = AssetFormat::Custom;
    model->Nodes = body->Nodes;
    model->Skeleton = body->Skeleton;
    model->Skins = body->Skins;
    auto part = body->Parts.front();
    if (cloth) {
        part.SkinIndex.reset(); part.Node = NoJoint;
        model->Nodes.clear(); model->Skeleton = {}; model->Skins.clear();
    }
    model->Parts.push_back(part);
    std::size_t materialIndex = 0;
    if (custom) {
        model->Materials = spec.Source->Materials;
        model->Textures = spec.Source->Textures;
        model->Images = spec.Source->Images;
        materialIndex = spec.Source->Meshes[spec.Source->Parts.front().MeshIndex].Primitives.front().MaterialIndex;
    } else {
        auto& material = model->Materials.emplace_back();
        material.Name = GarmentName(spec.Style);
        material.Shading = ShadingModel::Pbr;
        material.MetallicFactor = 0;
        material.RoughnessFactor = IsFabricGarment(spec.Style) ? .95f : .58f;
    }
    if (cloth || !custom) { model->Materials[materialIndex].DoubleSided = true; }
    const auto p = Point(pattern.Mesh.Vertices.front());
    model->ModelBounds = {p,p};
    for (const auto& v : pattern.Mesh.Vertices) {
        const auto q = Point(v);
        auto& bounds = model->ModelBounds;
        bounds.Min = {std::min(bounds.Min.X,q.X),std::min(bounds.Min.Y,q.Y),std::min(bounds.Min.Z,q.Z)};
        bounds.Max = {std::max(bounds.Max.X,q.X),std::max(bounds.Max.Y,q.Y),std::max(bounds.Max.Z,q.Z)};
    }
    fitReport.RestBoundsMeters = model->ModelBounds;
    model->Garment = std::move(data);
    model->Meshes.push_back({GarmentName(spec.Style),{{std::move(pattern.Mesh),materialIndex,!cloth}}});
    ValidateModel(*model);
    return model;
}
} // namespace lv
