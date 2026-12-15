#include "GarmentPatterns.h"
#include "ImportCommon.h"
#include "../core/TriangleClosest.h"
#include "../core/HeelStance.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <set>

namespace lv {
namespace {
struct StyleInfo {
    const char* Name;
    const char* SourceFilename;
    GarmentRegion Region;
    bool Fabric;
};
constexpr StyleInfo Styles[]{
    {"Baseball cap","black-baseball-cap.glb",GarmentRegion::Head,false},
    {"Wide-leg jeans","baggy-wide-leg-jeans.glb",GarmentRegion::LowerBody,true},
    {"Hoodie","white-hoodie.glb",GarmentRegion::UpperBody,true},
    {"Leather sneakers","white-leather-sneaker.glb",GarmentRegion::Footwear,false},
    {"Pleated skirt","pleated-skirt.glb",GarmentRegion::LowerBody,true},
    {"Gym shorts","athletic-gym-shorts.glb",GarmentRegion::LowerBody,true},
    {"Fitted T-shirt","womens-fitted-t-shirt.glb",GarmentRegion::UpperBody,true},
    {"Crew-neck T-shirt","white-crew-neck-t-shirt.glb",GarmentRegion::UpperBody,true},
    {"Handbag","black-leather-handbag.glb",GarmentRegion::Hand,false},
    {"High heels","black-high-heel-shoe.glb",GarmentRegion::Footwear,false},
    {"Over-ear headphones","black-over-ear-headphones.glb",GarmentRegion::Head,false},
    {"Eyeglasses","black-frame-eyeglasses.glb",GarmentRegion::Head,false},
    {"Dress shirt","black-dress-shirt.glb",GarmentRegion::UpperBody,true},
    {"Custom garment","",GarmentRegion::UpperBody,false},
    {"Dress","vintage-athletic-dress-uniform.glb",GarmentRegion::UpperBody,true},
    {"Hooded cloak","black-hooded-cloak.glb",GarmentRegion::UpperBody,true}
};
static_assert(std::size(Styles)==static_cast<std::size_t>(GarmentStyle::HoodedCloak)+1);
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
    if (found == skeleton.Joints.end()) { throw std::invalid_argument("The body rig is missing fitting joint " + std::string(name) + "."); }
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
detail::GarmentSection SectionBounds(std::span<const Vec3> points, bool arm, Vec3 fallback,bool enclose=true) {
    if (points.empty()) { return {arm ? fallback.Y : fallback.X,fallback.Z,.024f,.024f}; }
    float a = std::numeric_limits<float>::max(), b = -a, c = a, d = b;
    for (const auto p : points) {
        const auto axis = arm ? p.Y : p.X;
        a = std::min(a,axis); b = std::max(b,axis);
        c = std::min(c,p.Z); d = std::max(d,p.Z);
    }
    detail::GarmentSection s{(a+b)*.5f,(c+d)*.5f,std::max((b-a)*.5f,.008f),std::max((d-c)*.5f,.008f)};
    if (!enclose) { return s; }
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
    if (pattern.PanelJoinY!=0) { pattern.PanelJoinY+=(left.Y+right.Y)*.5f; }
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
    detail::GarmentPattern result;
    result.Mesh = primitive.Geometry;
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
    int Side;
};

const BodyTriangle* ClosestBodyTriangle(Vec3 point,std::span<const BodyTriangle> triangles,int leg,
                                        std::array<float,3>& barycentric,bool frontPanel=false) {
    float best = std::numeric_limits<float>::infinity();
    const BodyTriangle* closest = nullptr;
    float frontDepth=-std::numeric_limits<float>::infinity();
    for (const auto& triangle : triangles) {
        if (leg && triangle.Side != leg) { continue; }
        const auto& [lo,hi] = triangle.Box;
        const bool projects=frontPanel && point.X>=lo.X && point.X<=hi.X && point.Y>=lo.Y && point.Y<=hi.Y;
        const Vec3 boxPoint{std::clamp(point.X,lo.X,hi.X),std::clamp(point.Y,lo.Y,hi.Y),std::clamp(point.Z,lo.Z,hi.Z)};
        if (!projects && DistanceSquared(point,boxPoint) >= best) { continue; }
        const auto& [first,second,third] = triangle.Vertices;
        const auto a = Point(*first), b = Point(*second), c = Point(*third);
        // Skin the front panel at the corresponding torso height, even on
        // a steep bust contour where the closest surface lies on another row.
        if (projects) {
            const auto u=Difference(b,a),v=Difference(c,a),d=Difference(point,a);
            const float det=u.X*v.Y-u.Y*v.X;
            if (det>1e-10f) {
                const float s=(d.X*v.Y-d.Y*v.X)/det,t=(u.X*d.Y-u.Y*d.X)/det;
                const float depth=a.Z+s*u.Z+t*v.Z;
                if (s>=0 && t>=0 && s+t<=1 && depth>frontDepth) {
                    frontDepth=depth;
                    barycentric={1-s-t,s,t};
                    closest=&triangle;
                    best=0;
                }
            }
        }
        if (best==0) { continue; }
        const auto weights = detail::ClosestTriangleWeights(point,a,b,c);
        const Vec3 surface{a.X*weights[0]+b.X*weights[1]+c.X*weights[2],
                           a.Y*weights[0]+b.Y*weights[1]+c.Y*weights[2],
                           a.Z*weights[0]+b.Z*weights[1]+c.Z*weights[2]};
        const auto distance = DistanceSquared(point,surface);
        if (distance < best) { best = distance; closest = &triangle; barycentric = weights; }
    }
    return closest;
}

void BindTrouserVertex(Vertex& vertex, std::span<const BodyTriangle> triangles, std::uint16_t pelvis, float legBlend,
                       int leg, float centerBlend, const std::array<std::array<std::uint16_t,4>,2>& legJoints) {
    std::array<float,3> barycentric{};
    const auto closest=ClosestBodyTriangle(Point(vertex),triangles,leg,barycentric);
    std::array<float,MaxSkinJoints> jointWeights{};
    jointWeights[pelvis] = 1-legBlend;
    if (closest) {
        for (std::size_t i = 0; i < barycentric.size(); ++i) {
            const auto& v = *closest->Vertices[i];
            for (std::size_t j = 0; j < v.Joints.size(); ++j) {
                jointWeights[v.Joints[j]] += barycentric[i]*v.Weights[j]*legBlend;
            }
        }
    }
    if (leg) {
        for (const auto joint : legJoints[leg < 0]) { jointWeights[joint] = 0; }
    } else if (centerBlend > 0) {
        // Distribute the shared panel over both hips. They pull in opposite directions in a
        // stride and bend together when sitting, so keep a pelvis contribution as well.
        for (std::size_t i = 0; i < legJoints[0].size(); ++i) {
            auto& right = jointWeights[legJoints[0][i]];
            auto& left = jointWeights[legJoints[1][i]];
            const auto mean = (left+right)*.5f;
            left = std::lerp(left,mean,centerBlend);
            right = std::lerp(right,mean,centerBlend);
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
    if (sum > 0) {
        for (auto& weight : vertex.Weights) { weight /= sum; }
    } else {
        vertex.Joints = {pelvis,0,0,0};
        vertex.Weights = {1,0,0,0};
    }
}

// Solve once in the shoe's reference frame. The supporting line touches
// the rear and front halves of the actual outsole, including any grading.
void MeasureHeels(GarmentData& data,const MeshData& mesh,const detail::GarmentFigure& figure) {
    for (unsigned side=0;side<2;++side) {
        const auto name=side ? "Foot.R" : "Foot.L";
        const auto joint=PaletteIndex(*data.Body,name);
        const auto ankle=figure.Joint(name);
        const float initial=data.Spec.Source ? detail::HeelPitch : 0.f;
        const auto pitch=Mat4::RotationX(initial);
        std::vector<Vec3> points;
        float back=0,front=0;
        for (const auto& v:mesh.Vertices) {
            if (v.Joints[0]!=joint) { continue; }
            const auto [x,y,z]=v.Position;
            const auto p=pitch.TransformPoint({x-ankle.X,y-ankle.Y,z-ankle.Z});
            points.push_back(p);
            back=std::min(back,p.Z);
            front=std::max(front,p.Z);
        }
        if (points.empty()) { continue; }
        const float split=.5f*(front+back);
        float lo=-.25f,hi=.25f;
        for (unsigned i=0;i<16;++i) {
            const auto slope=.5f*(lo+hi);
            float rear=std::numeric_limits<float>::max(),toe=rear;
            for (const auto p:points) {
                auto& low=p.Z<split ? rear : toe;
                low=std::min(low,p.Y-slope*p.Z);
            }
            if (rear>toe) { hi=slope; } else { lo=slope; }
        }
        const auto angle=std::atan(.5f*(lo+hi));
        auto& support=data.Heels[side];
        support.PitchRadians=initial+angle;
        const auto corrected=Mat4::RotationX(angle);
        auto& [a,b]=support.Extents;
        a=b=corrected.TransformPoint(points.front());
        for (const auto point:points) {
            const auto p=corrected.TransformPoint(point);
            a={std::min(a.X,p.X),std::min(a.Y,p.Y),std::min(a.Z,p.Z)};
            b={std::max(b.X,p.X),std::max(b.Y,p.Y),std::max(b.Z,p.Z)};
        }
        data.HeelLiftMeters=std::max(data.HeelLiftMeters,-a.Y-ankle.Y);
    }
}

void BindGarment(detail::GarmentPattern& pattern,const detail::GarmentFigure& figure,const GarmentData& data,GarmentRegion region) {
    auto& mesh = pattern.Mesh;
    const auto& body = *data.Body;
    const auto head = PaletteIndex(body,"Head"), hand = PaletteIndex(body,"Palm.R"), pelvis = PaletteIndex(body,"Pelvis");
    const auto left = PaletteIndex(body,"Foot.L"), right = PaletteIndex(body,"Foot.R");
    std::array<std::array<std::uint16_t,4>,2> legJoints{};
    if (!pattern.TrouserLegs.empty()) {
        legJoints[0] = {PaletteIndex(body,"Hip.R"),PaletteIndex(body,"Shin.R"),right,PaletteIndex(body,"Toes.R")};
        legJoints[1] = {PaletteIndex(body,"Hip.L"),PaletteIndex(body,"Shin.L"),left,PaletteIndex(body,"Toes.L")};
    }
    std::vector<const Vertex*> byHeight;
    const bool patternTop=region==GarmentRegion::UpperBody && data.Spec.Style!=GarmentStyle::Custom;
    const auto chest=patternTop ? PaletteIndex(body,"Chest") : 0;
    const auto belly=patternTop ? PaletteIndex(body,"Belly") : 0;
    const float bellyY=patternTop ? figure.Joint("Belly").Y : 0;
    const auto chestCenter=patternTop ? figure.Joint("Chest") : Vec3{};
    const bool skirt=data.Spec.Style==GarmentStyle::PleatedSkirt;
    const bool dress=data.Spec.Style==GarmentStyle::Dress;
    const bool cloak=data.Spec.Style==GarmentStyle::HoodedCloak;
    const bool hasSkirt=skirt || dress;
    const auto thighL=hasSkirt ? PaletteIndex(body,"Hip.L") : pelvis;
    const auto thighR=hasSkirt ? PaletteIndex(body,"Hip.R") : pelvis;
    const auto shinL=hasSkirt ? PaletteIndex(body,"Shin.L") : pelvis;
    const auto shinR=hasSkirt ? PaletteIndex(body,"Shin.R") : pelvis;
    const float kneeY=hasSkirt ? figure.Joint("Shin.L").Y : 0;
    const float neckY=cloak ? figure.Joint("Neck").Y : 0.f;
    if (region == GarmentRegion::UpperBody && !patternTop) {
        byHeight.reserve(figure.BodyMesh.Vertices.size());
        for (const auto& point : figure.BodyMesh.Vertices) { byHeight.push_back(&point); }
        std::stable_sort(byHeight.begin(),byHeight.end(),[](const Vertex* a,const Vertex* b) { return a->Position[1] < b->Position[1]; });
    }
    std::vector<BodyTriangle> triangles;
    if (patternTop || (region == GarmentRegion::LowerBody && !skirt)) {
        const auto& indices = figure.BodyMesh.Indices;
        const auto& vertices = figure.BodyMesh.Vertices;
        triangles.reserve(indices.size()/3);
        for (std::size_t i = 0; i < indices.size(); i += 3) {
            const auto& a = vertices[indices[i]], &b = vertices[indices[i+1]], &c = vertices[indices[i+2]];
            if (patternTop) {
                const auto onTorso=[&](const Vertex& v) {
                    if (v.Position[1]<bellyY || v.Position[1]>figure.Shoulder) { return false; }
                    float torso=0;
                    for (unsigned j=0;j<4;++j) {
                        if (v.Joints[j]==chest || v.Joints[j]==belly || v.Joints[j]==pelvis) { torso+=v.Weights[j]; }
                    }
                    return torso>.5f;
                };
                if (!onTorso(a) && !onTorso(b) && !onTorso(c)) { continue; }
            }
            Bounds box;
            const auto axes = {&Vec3::X,&Vec3::Y,&Vec3::Z};
            std::size_t axis = 0;
            for (const auto coordinate : axes) {
                box.Min.*coordinate = std::min({a.Position[axis],b.Position[axis],c.Position[axis]});
                box.Max.*coordinate = std::max({a.Position[axis],b.Position[axis],c.Position[axis]});
                ++axis;
            }
            triangles.push_back({{&a,&b,&c},box,a.Position[0]+b.Position[0]+c.Position[0] >= 0 ? 1 : -1});
        }
    }
    for (std::size_t i = 0; i < mesh.Vertices.size(); ++i) {
        auto& vertex = mesh.Vertices[i];
        const auto p = Point(vertex);
        auto joint = pelvis;
        if (cloak) {
            const float hood=std::clamp((p.Y-neckY)/(.062f*figure.Height),0.f,1.f);
            vertex.Joints={static_cast<std::uint16_t>(chest),head,0,0};
            vertex.Weights={1-hood,hood,0,0};
            continue;
        }
        const auto panel=dress && p.Y<pattern.PanelJoinY-.002f ? GarmentRegion::LowerBody : region;
        switch (panel) {
        case GarmentRegion::Head: joint = head; break;
        case GarmentRegion::Hand: joint = hand; break;
        case GarmentRegion::Footwear: joint = p.X >= 0 ? left : right; break;
        case GarmentRegion::LowerBody: {
            if (hasSkirt) {
                // The waistband follows the pelvis; the skirt below the hip crease
                // rides on both thighs. Blend across the lap without a crotch seam.
                const float t=std::clamp((figure.Waist-.028f-p.Y)/(.19f*figure.Height),0.f,1.f);
                const float side=std::clamp(.5f+p.X/(.22f*figure.Height),0.f,1.f);
                // Release the pelvis before blending both thighs into both shins.
                // This keeps the continuous skirt within four influences per vertex.
                const float bend=std::clamp((kneeY-p.Y)/(.10f*figure.Height),0.f,1.f);
                const float shin=bend*bend*(3-2*bend);
                if (shin<.16f) {
                    const auto leg=std::lerp(.84f*t*t*(3-2*t),1.f,shin/.16f);
                    vertex.Joints={pelvis,thighL,thighR,0};
                    vertex.Weights={1-leg,leg*side,leg*(1-side),0};
                } else {
                    const float calf=std::clamp((shin-.16f)/.84f,0.f,1.f);
                    vertex.Joints={thighL,thighR,shinL,shinR};
                    vertex.Weights={(1-calf)*side,(1-calf)*(1-side),calf*side,calf*(1-side)};
                }
                continue;
            }
            const float t = std::clamp((figure.Waist-.026f-p.Y)/.09f,0.f,1.f);
            if (triangles.empty() || t == 0) { break; }
            const int leg = i < pattern.TrouserLegs.size() ? pattern.TrouserLegs[i] : 0;
            // The front/back crotch seam is shared. Avoid pulling its center towards a single
            // thigh, and keep branch vertices on their authored leg even when they cross X=0.
            const float center = !leg && !pattern.TrouserLegs.empty() ?
                std::clamp(std::abs(p.X)/(.033f*figure.Height),0.f,1.f) : 1.f;
            const auto centerBlend = 1-center*center*(3-2*center);
            BindTrouserVertex(vertex,triangles,pelvis,t*t*(3-2*t)*(1-.45f*centerBlend),leg,centerBlend,legJoints);
            continue;
        }
        case GarmentRegion::UpperBody: {
            if (patternTop) {
                const float upper=std::clamp((p.Y-bellyY)/std::max(chestCenter.Y-bellyY,.02f),0.f,1.f);
                const float aboveHip=std::clamp((p.Y-figure.Hip+.025f)/std::max(bellyY-figure.Hip,.05f),0.f,1.f);
                vertex.Joints={pelvis,static_cast<std::uint16_t>(belly),static_cast<std::uint16_t>(chest),0};
                vertex.Weights={1-aboveHip,aboveHip*(1-upper),aboveHip*upper,0};
                if (p.Y>bellyY && p.Y<figure.Shoulder) {
                    std::array<float,3> bary{};
                    if (const auto face=ClosestBodyTriangle(p,triangles,0,bary,p.Z>chestCenter.Z)) {
                        std::array<float,3> skin{};
                        for (unsigned corner=0;corner<3;++corner) {
                            const auto& v=*face->Vertices[corner];
                            for (unsigned j=0;j<4;++j) {
                                for (unsigned k=0;k<3;++k) {
                                    if (vertex.Joints[k]==v.Joints[j]) { skin[k]+=bary[corner]*v.Weights[j]; }
                                }
                            }
                        }
                        const float sum=skin[0]+skin[1]+skin[2];
                        const float fraction=std::clamp((p.Y-bellyY)/(.06f*figure.Height),0.f,1.f);
                        if (sum>.01f) {
                            for (unsigned k=0;k<3;++k) { vertex.Weights[k]=std::lerp(vertex.Weights[k],skin[k]/sum,fraction); }
                        }
                    }
                }
                continue;
            }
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
        material.SurfaceDensity = .40f; material.BendCompliance = .85f; material.StretchCompliance = .00000022f;
    } else if (style == GarmentStyle::Hoodie) {
        material.SurfaceDensity = .32f; material.BendCompliance = 1.55f; material.Damping = 8.f;
        material.StretchCompliance = .0000011f; material.SolverIterations = 7;
    } else if (style == GarmentStyle::PleatedSkirt) {
        material.SurfaceDensity = .16f; material.BendCompliance = 1.22f; material.Damping = 3.4f;
    } else if (style == GarmentStyle::GymShorts) {
        material.SurfaceDensity = .115f; material.StretchCompliance = .00000063f; material.Damping = 3.4f;
        material.BendCompliance = 3.8f; material.Thickness = .002f;
    } else if (style == GarmentStyle::FittedTee || style == GarmentStyle::CrewNeckTee) {
        material.SurfaceDensity = .17f; material.BendCompliance = 3.2f; material.Damping = 4.f;
        material.StretchCompliance = .0000010f;
    } else if (style == GarmentStyle::DressShirt) {
        material.SurfaceDensity = .16f; material.BendCompliance = 1.35f; material.Damping = 4.f;
    }
    return material;
}

void BindSleeves(detail::GarmentPattern& pattern,const detail::GarmentFigure& figure,const ModelAsset& body,
                 GarmentStyle style) {
    if (pattern.Sleeves.empty()) { return; }
    const float capBlendLength=style==GarmentStyle::CrewNeckTee ? .082f : .105f;
    const auto chest=PaletteIndex(body,"Chest");
    const std::array upper{PaletteIndex(body,"UpperArm.L"),PaletteIndex(body,"UpperArm.R")};
    const std::array arm{PaletteIndex(body,"Forearm.L"),PaletteIndex(body,"Forearm.R")};
    const std::array palms{PaletteIndex(body,"Palm.L"),PaletteIndex(body,"Palm.R")};

    const std::array elbowX{figure.Joint("Forearm.L").X,figure.Joint("Forearm.R").X};
    const std::array wristX{figure.Joint("Palm.L").X,figure.Joint("Palm.R").X};
    const float stature=figure.Height/1.78f;
    const auto transition=[](float lo,float hi,float x) {
        const float t=std::clamp((x-lo)/(hi-lo),0.f,1.f);
        return t*t*(3-2*t);
    };
    for (const auto [index,side,armhole]:pattern.Sleeves) {
        auto& vertex=pattern.Mesh.Vertices[index];
        const auto i=side<0;
        const float x=side*vertex.Position[0];
        const float elbow=side*elbowX[i],wrist=side*wristX[i];
        // The underarm seam stays on the ribs. The sleeve crown follows the
        // deltoid; past the cap the inner sleeve travels with the upper arm.
        const auto seam=Point(pattern.Mesh.Vertices[armhole]);
        const auto distance=std::sqrt(DistanceSquared(Point(vertex),seam));
        const float crown=transition(figure.Shoulder-.045f*stature,figure.Shoulder+.023f*stature,seam.Y);
        const float root=.035f+.22f*crown;
        const float sleeve=std::lerp(root,1.f,transition(0,capBlendLength*stature,distance));
        const float forearm=transition(elbow-.065f*stature,elbow+.072f*stature,x);
        const float cuff=.14f*transition(wrist-.052f*stature,wrist+.013f*stature,x);
        vertex.Joints={chest,upper[i],arm[i],palms[i]};
        vertex.Weights={1-sleeve,sleeve*(1-forearm),sleeve*forearm*(1-cuff),sleeve*forearm*cuff};
    }
}

void AddFabricTexture(ModelAsset& model, MaterialAsset& material, MeshData& mesh, bool twill) {
    constexpr int size = 64;
    ImageAsset image{size,size,{}};
    image.Rgba.reserve(size*size*4);
    for (unsigned y = 0; y < size; ++y) {
        for (unsigned x = 0; x < size; ++x) {
            const unsigned thread = twill ? (x+2*y)%8 : (x/2+y/2)%2;
            const unsigned grain = ((x+41)*(y+79)*2791u >> 5) & 15u;
            const auto lightness = static_cast<std::uint8_t>(238+grain-(twill ? 2*thread : 6*thread));
            image.Rgba.insert(image.Rgba.end(),{lightness,lightness,lightness,255});
        }
    }
    // Use a continuous projection across the generated panels so their texture has no discontinuity at the ring wrap.
    for (auto& vertex : mesh.Vertices) {
        const auto [x,y,z] = vertex.Position;
        vertex.TexCoord = {9*(x+.33f*z),9*(y+.27f*z)};
    }
    material.BaseColorTexture = model.Textures.size();
    model.Textures.push_back({model.Images.size()});
    model.Images.push_back(std::move(image));
}
} // namespace

namespace detail {
GarmentFigure::GarmentFigure(const ModelAsset& body)
    : BodyMesh(body.Meshes.front().Primitives.front().Geometry),
      Pose(ComposePose(body.Skeleton,ReferencePoseBuffer(body.Skeleton))), Skeleton(body.Skeleton),
      Height(body.Human ? body.Human->Measurements.HeightCm*.01f : body.ModelBounds.Max.Y-body.ModelBounds.Min.Y),
      Shoulder(Joint("UpperArm.L").Y), Waist(Joint("Belly").Y+.01f),
      Hip(Joint("Pelvis").Y), Crotch(Hip-.087f*Height) {
    for (const auto& v : BodyMesh.Vertices) {
        const auto p = Point(v);
        if (std::abs(p.X) < .025f && p.Y < Hip && p.Y > Hip-.15f*Height) { Crotch = std::min(Crotch,p.Y+.015f); }
    }
}
Vec3 GarmentFigure::Joint(std::string_view name) const {
    return Pose.Global.at(JointIndex(Skeleton,name)).TransformPoint({});
}
std::vector<Vec3> GarmentFigure::LowerRing(float y,unsigned sides,float gap,float width) const {
    const auto points=Slice(BodyMesh,y,false);
    const auto section=SectionBounds(points,false,Joint("Pelvis"),false);
    // Skirts and trouser seats span both thighs. Offset the convex support
    // planes of the measured section, then intersect them with each panel ray.
    struct SupportPlane { float X,Z,Distance; };
    std::vector<SupportPlane> planes;
    planes.reserve(sides);
    for (unsigned i=0;i<sides;++i) {
        const float angle=2*std::numbers::pi_v<float>*i/sides;
        const float x=std::sin(angle),z=std::cos(angle);
        float support=0;
        for (const auto p:points) { support=std::max(support,(p.X-section.X)*x+(p.Z-section.Z)*z); }
        planes.push_back({x,z,GradedRadius(support,width,gap)});
    }
    std::vector<Vec3> ring;
    ring.reserve(sides);
    for (const auto ray:planes) {
        float radius=std::numeric_limits<float>::max();
        for (const auto plane:planes) {
            const float dot=ray.X*plane.X+ray.Z*plane.Z;
            if (dot>0) { radius=std::min(radius,plane.Distance/dot); }
        }
        ring.push_back({section.X+ray.X*radius,y,section.Z+ray.Z*radius});
    }
    return ring;
}

GarmentSection GarmentFigure::LowerBounds(float y,int side) const {
    auto points=Slice(BodyMesh,y,false);
    if (side) { std::erase_if(points,[=](Vec3 p) { return p.X*side<0; }); }
    return SectionBounds(points,false,Joint(side==0 ? "Pelvis" : side>0 ? "Hip.L" : "Hip.R"),false);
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
const char* GarmentSourceFilename(GarmentStyle style) { return Style(style).SourceFilename; }
std::span<const GarmentCatalogEntry> GarmentCatalog() noexcept {
    using enum GarmentStyle;
    static constexpr auto entries=[] {
        constexpr std::array variants{
            GarmentCatalogEntry{"Jogger sweatpants","jogger-sweatpants.glb",WideLegJeans},
            GarmentCatalogEntry{"Black ankle boots","black-ankle-boot.glb",Sneaker},
            GarmentCatalogEntry{"Leather work boots","leather-work-boot.glb",Sneaker},
            GarmentCatalogEntry{"Long maxi skirt","long-maxi-skirt.glb",PleatedSkirt},
            GarmentCatalogEntry{"Blue polo shirt","low-poly-blue-polo-shirt.glb",CrewNeckTee},
            GarmentCatalogEntry{"Crewneck sweatshirt","crewneck-sweatshirt.glb",Hoodie},
            GarmentCatalogEntry{"Denim mini skirt","denim-mini-skirt.glb",PleatedSkirt,GarmentFabric::BodyHugging},
            GarmentCatalogEntry{"Denim shorts","denim-shorts.glb",GymShorts}
        };
        std::array<GarmentCatalogEntry,std::size(Styles)-1+variants.size()> list{};
        std::size_t next=0;
        for (unsigned i=0;i<std::size(Styles);++i) {
            if (*Styles[i].SourceFilename) {
                list[next++]={Styles[i].Name,Styles[i].SourceFilename,static_cast<GarmentStyle>(i)};
            }
        }
        for (const auto& entry:variants) { list[next++]=entry; }
        return list;
    }();
    return entries;
}
GarmentRegion GetGarmentRegion(GarmentStyle style) { return Style(style).Region; }
bool IsFabricGarment(GarmentStyle style) { return Style(style).Fabric; }

bool CanFitGarments(const ModelAsset& body) noexcept {
    if (body.Human) { return true; }
    if (body.Garment || body.Parts.size()!=1 || body.Meshes.size()!=1 || body.Skins.size()!=1 ||
        body.Parts.front().MeshIndex!=0 || body.Parts.front().SkinIndex!=0 ||
        body.Parts.front().Transform.Elements!=Mat4::Identity().Elements) { return false; }
    const auto& primitives=body.Meshes.front().Primitives;
    if (primitives.size()!=1 || !primitives.front().HasSkinning || !primitives.front().MorphTargets.empty() ||
        primitives.front().Geometry.Vertices.empty() || primitives.front().Geometry.Indices.empty() ||
        primitives.front().Geometry.Indices.size()/3>50'000) { return false; }
    const auto& [lo,hi]=body.ModelBounds;
    if (!InRange(hi.Y-lo.Y,1.15f,2.45f) || std::abs(lo.Y)>.04f || std::abs(lo.X+hi.X)>.10f) { return false; }
    const auto& joints=body.Skins.front().Joints;
    for (const auto* name : {"Pelvis","Belly","Chest","Neck","Head","UpperArm.L","UpperArm.R","Forearm.L","Forearm.R",
                             "Palm.L","Palm.R","Hip.L","Hip.R","Shin.L","Shin.R","Foot.L","Foot.R","Toes.L","Toes.R"}) {
        if (std::ranges::count_if(joints,[&](JointId id) {
            return id<body.Skeleton.Joints.size() && body.Skeleton.Joints[id].Name==name;
        })!=1) { return false; }
    }
    return true;
}

ModelHandle MakeGarmentModel(const ModelHandle& body, const GarmentSpec& spec) {
    if (!body || !CanFitGarments(*body)) {
        throw std::invalid_argument("Fit to a Minvex figure or a centred one-part skinned human in metres with the fitting joint names.");
    }
    const auto& fit = spec.Fit;
    if (!InRange(fit.Size,-1,3) || !InRange(fit.ShoeLengthMm,230,290) ||
        !InRange(fit.WidthPercent,75,135) || !InRange(fit.LengthPercent,75,135)) {
        throw std::invalid_argument("Garment dimensions are outside the supported range.");
    }
    const bool custom = spec.Style == GarmentStyle::Custom;
    const auto region = custom ? spec.Region : GetGarmentRegion(spec.Style);
    const bool close=fit.Fabric==GarmentFabric::BodyHugging;
    const bool longGarment=spec.Style==GarmentStyle::Dress || spec.Style==GarmentStyle::HoodedCloak;
    if (longGarment && close) {
        throw std::invalid_argument("Dress and hooded cloak use the standard fabric fit.");
    }
    if ((fit.Fabric!=GarmentFabric::Standard && !close) ||
        (close && (!fit.FollowBody || (region!=GarmentRegion::UpperBody && region!=GarmentRegion::LowerBody)))) {
        throw std::invalid_argument("Choose a body-fitted fabric garment for the body-hugging preset.");
    }
    const bool authored = !custom && bool(spec.Source);
    const bool cloth = fit.SimulateCloth && (custom || IsFabricGarment(spec.Style));
    if (custom || authored) {
        if (custom) { spec.CustomFabric.Validate(); }
        const auto& source = spec.Source;
        if (!source || source->Garment || source->Human || source->Terrain) {
            throw std::invalid_argument("Select an imported static garment mesh.");
        }
        if (source->Parts.size() != 1) {
            throw std::invalid_argument("Custom garment has " + std::to_string(source->Parts.size()) +
                " mesh parts. Join the panels into one mesh before export.");
        }
        if (!source->Animations.empty() || source->Parts.front().SkinIndex) {
            throw std::invalid_argument("Bake the custom garment to the reference T-pose and remove its rig and animations before export.");
        }
        const auto& primitives = source->Meshes.at(source->Parts.front().MeshIndex).Primitives;
        if (primitives.size() != 1) {
            throw std::invalid_argument("Custom garment has " + std::to_string(primitives.size()) +
                " primitives. Export one triangle primitive with one material.");
        }
        if (primitives.front().HasSkinning || !primitives.front().MorphTargets.empty()) {
            throw std::invalid_argument("Bake the custom garment geometry before export. Remove skin weights and morph targets.");
        }
        if (custom && cloth && (primitives.front().Geometry.Vertices.size() > MaxClothVertices ||
                      primitives.front().Geometry.Indices.size()/3 > MaxClothTriangles)) {
            throw std::invalid_argument("Custom garment exceeds the cloth geometry budget. Simplify its mesh or disable simulation.");
        }
        if ((authored && !spec.CustomPins.empty()) || spec.CustomPins.size() > MaxClothVertices ||
            std::ranges::any_of(spec.CustomPins,[&](auto pin) {
                return pin >= MaxClothVertices || pin >= primitives.front().Geometry.Vertices.size();
            }) || std::set(spec.CustomPins.begin(),spec.CustomPins.end()).size() != spec.CustomPins.size()) {
            throw std::invalid_argument("Custom pins must name distinct vertices within the cloth geometry budget.");
        }
        if (authored && (!InRange(spec.SourceScale,.01f,3.f) ||
            !std::ranges::all_of(spec.OffsetMeters,[](float value) { return std::isfinite(value); }) ||
            !std::ranges::all_of(spec.RotationDegrees,[](float value) { return InRange(value,-3600.f,3600.f); }))) {
            throw std::invalid_argument("Invalid catalog garment adjustment.");
        }
    } else if (spec.Source || !spec.CustomPins.empty()) {
        throw std::invalid_argument("Source geometry and custom pins are only used for custom garments.");
    }

    const detail::GarmentFigure figure(*body);
    if (!body->Human) {
        const auto left=figure.Joint("UpperArm.L"), right=figure.Joint("UpperArm.R");
        const auto palmL=figure.Joint("Palm.L"), palmR=figure.Joint("Palm.R");
        if (!(left.X>0 && right.X<0 && palmL.X>left.X && palmR.X<right.X &&
              std::abs(palmL.Y-left.Y)<.085f*figure.Height && std::abs(palmR.Y-right.Y)<.085f*figure.Height &&
              figure.Joint("Toes.L").Z>figure.Joint("Foot.L").Z && figure.Joint("Toes.R").Z>figure.Joint("Foot.R").Z)) {
            throw std::invalid_argument("Export the human in a centred T-pose with +Y up and +Z forward.");
        }
    }
    const auto referencePreset=custom || !body->Human ? spec.ReferenceBody : body->Human->Preset;
    detail::GarmentPattern pattern;
    if (custom || !fit.FollowBody) {
        const auto reference = MakeHumanModel(referencePreset);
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
    if (close) {
        auto& fabric=data->Fabric;
        fabric.StretchCompliance=std::min(fabric.StretchCompliance,2e-7f);
        fabric.BendCompliance=std::min(fabric.BendCompliance,.8f);
        fabric.Damping=std::max(fabric.Damping,6.f);
        fabric.SolverIterations=std::max(fabric.SolverIterations,7u);
        if (!custom) { fabric.Thickness=.003f; }
        if (spec.Style!=GarmentStyle::PleatedSkirt) {
            detail::FitCloseFabric(pattern.Mesh,figure.BodyMesh,fabric.Thickness+.003f);
        }
    } else if (fit.FollowBody && !custom && !authored && region==GarmentRegion::LowerBody) {
        detail::ClearLowerPanels(pattern.Mesh,figure.BodyMesh,fit.Size);
    }
    data->FittedShoeLengthMm = pattern.ShoeLengthMm;
    auto& fitReport = data->FitReport;
    fitReport.Requested = fit;
    fitReport.PatternReference = referencePreset;
    fitReport.BodyAdapted = fit.FollowBody;
    if (region == GarmentRegion::Footwear) {
        const float length = fit.LengthPercent*.01f*(1+.025f*fit.Size);
        fitReport.ShoeLengthAfterGradingMm = fit.ShoeLengthMm*length;
        fitReport.AppliedShoeLengthMm = pattern.ShoeLengthMm;
        fitReport.ShoeLengthIncreasedForClearance = fit.FollowBody &&
            fitReport.AppliedShoeLengthMm > fitReport.ShoeLengthAfterGradingMm+.001f;
    }
    if (cloth) {
        Colliders(*data,figure,region);
        if (longGarment) { Colliders(*data,figure,GarmentRegion::LowerBody); }
    }
    BindGarment(pattern,figure,*data,region);
    BindSleeves(pattern,figure,*body,spec.Style);
    if (!pattern.ChestAnchors.empty()) {
        const auto chest = PaletteIndex(*body,"Chest");
        for (const auto index : pattern.ChestAnchors) {
            auto& vertex = pattern.Mesh.Vertices[index];
            vertex.Joints = {chest,0,0,0};
            vertex.Weights = {1,0,0,0};
        }
    }
    detail::FinishGarmentMesh(pattern.Mesh);
    if (authored) {
        auto proxy = cloth ? std::make_shared<GarmentSimulationMesh>() : nullptr;
        auto render = detail::FitAuthoredGarment(spec,figure,*body,pattern,proxy.get());
        if (proxy) {
            proxy->Geometry = std::move(pattern.Mesh);
            data->SimulationMesh = std::move(proxy);
        } else { data->Pins.clear(); }
        pattern.Mesh = std::move(render);
    }
    if (spec.Style==GarmentStyle::HighHeel) { MeasureHeels(*data,pattern.Mesh,figure); }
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
    if (custom || authored) {
        model->Materials = spec.Source->Materials;
        model->Textures = spec.Source->Textures;
        model->Images = spec.Source->Images;
        materialIndex = spec.Source->Meshes[spec.Source->Parts.front().MeshIndex].Primitives.front().MaterialIndex;
    } else {
        auto& material = model->Materials.emplace_back();
        material.Name = GarmentName(spec.Style);
        material.Shading = ShadingModel::Pbr;
        material.MetallicFactor = 0;
        material.RoughnessFactor = spec.Style==GarmentStyle::GymShorts ? .68f : IsFabricGarment(spec.Style) ? .92f : .58f;
        if (IsFabricGarment(spec.Style) || spec.Style == GarmentStyle::BaseballCap) {
            AddFabricTexture(*model,material,pattern.Mesh,spec.Style == GarmentStyle::WideLegJeans);
        }
    }
    // Generated patterns are single sheets. Imported meshes can have a
    // separate lining whose back faces overlap the outside at a folded hem.
    // Keep the source culling rule for those meshes.
    if (!custom && !authored) { model->Materials[materialIndex].DoubleSided = true; }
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
