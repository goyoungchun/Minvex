#include "GarmentPatterns.h"
#include "../core/HeelStance.h"
#include "../core/SurfaceMath.h"
#include "../core/TriangleClosest.h"
#include <minvex/Skeleton.h>

#include <algorithm>
#include <limits>
#include <map>
#include <numbers>
#include <numeric>

namespace lv {

std::filesystem::path FindGarmentSourceDirectory(const std::filesystem::path& executable) {
    std::error_code error;
    const auto working=std::filesystem::current_path(error);
    auto executableDir=executable.empty() ? std::filesystem::path{} : std::filesystem::absolute(executable,error).parent_path();
    for (auto base : {executableDir,working}) {
        for (unsigned level=0;level<6 && !base.empty();++level) {
            for (const auto* candidate : {"garments","examples/assets/garments","share/minvex/examples/assets/garments"}) {
                const auto path=base/candidate;
                if (std::filesystem::is_regular_file(path/GarmentSourceFilename(GarmentStyle::Hoodie),error)) {
                    return path;
                }
            }
            const auto parent=base.parent_path();
            if (parent==base) { break; }
            base=parent;
        }
    }
    return {};
}

namespace detail {
namespace {

Vec3 Point(const Vertex& v) { return {v.Position[0],v.Position[1],v.Position[2]}; }
Vec3 Normal(const Vertex& v) { return {v.Normal[0],v.Normal[1],v.Normal[2]}; }
Vec3 Minimum(Vec3 a,Vec3 b) { return {std::min(a.X,b.X),std::min(a.Y,b.Y),std::min(a.Z,b.Z)}; }
Vec3 Maximum(Vec3 a,Vec3 b) { return {std::max(a.X,b.X),std::max(a.Y,b.Y),std::max(a.Z,b.Z)}; }
Vec3 CrossVector(Vec3 a,Vec3 b) { return {a.Y*b.Z-a.Z*b.Y,a.Z*b.X-a.X*b.Z,a.X*b.Y-a.Y*b.X}; }
Vec3 Unit(Vec3 p) { const auto length=DotVector(p,p); return length>1e-12f ? ScaleVector(p,1/std::sqrt(length)) : Vec3{0,1,0}; }

Bounds Measure(std::span<const Vec3> points,int side = 0) {
    const float end = std::numeric_limits<float>::max();
    Bounds bounds{{end,end,end},{-end,-end,-end}};
    for (const auto p : points) {
        if (p.X*side < 0) { continue; }
        bounds = {Minimum(bounds.Min,p),Maximum(bounds.Max,p)};
    }
    return bounds;
}

Quaternion Multiply(Quaternion a,Quaternion b) {
    return {a.W*b.X+a.X*b.W+a.Y*b.Z-a.Z*b.Y,a.W*b.Y-a.X*b.Z+a.Y*b.W+a.Z*b.X,
            a.W*b.Z+a.X*b.Y-a.Y*b.X+a.Z*b.W,a.W*b.W-a.X*b.X-a.Y*b.Y-a.Z*b.Z};
}

std::vector<Mat4> FittingPalette(const GarmentFigure& f,const ModelAsset& body,bool lowerArms,bool heels = false) {
    auto pose = f.Pose;
    if (lowerArms) {
        auto local = ReferencePoseBuffer(f.Skeleton);
        for (const int side : {-1,1}) {
            const auto rotate = [&](std::string_view name,Vec3 axis,float degrees) {
                const auto joint = FindSkeletonJoint(f.Skeleton,name);
                const auto parent = f.Skeleton.Joints[joint].Parent;
                const auto matrix = f.Pose.Global[parent].InverseAffine();
                const auto direction = Unit(SubtractVector(matrix.TransformPoint(axis),matrix.TransformPoint({})));
                const float angle = degrees*std::numbers::pi_v<float>/360;
                const auto s = std::sin(angle);
                auto& r = local.LocalTransforms[joint].Rotation;
                r = Multiply({s*direction.X,s*direction.Y,s*direction.Z,std::cos(angle)},r);
                local.Channels[joint]=local.Channels[joint]|PoseChannels::Rotation;
            };
            rotate(side > 0 ? "UpperArm.L" : "UpperArm.R",{0,0,1},-58.f*side);
            rotate(side > 0 ? "Forearm.L" : "Forearm.R",{0,1,0},-12.f*side);
        }
        pose = ComposePose(f.Skeleton,local);
    }
    if (heels) { ArticulateHeeledFeet(pose,body.Skeleton,0); }
    const auto& skin = body.Skins.front();
    std::vector<Mat4> palette;
    palette.reserve(skin.Joints.size());
    for (std::size_t i = 0; i < skin.Joints.size(); ++i) {
        palette.push_back(pose.Global[skin.Joints[i]]*skin.InverseBindMatrices[i]);
    }
    return palette;
}

Vec3 SkinPoint(const Vertex& vertex,std::span<const Mat4> palette) {
    Vec3 point;
    for (std::size_t i = 0; i < vertex.Joints.size(); ++i) {
        if (vertex.Weights[i] != 0) {
            point = AddVector(point,ScaleVector(palette[vertex.Joints[i]].TransformPoint(Point(vertex)),vertex.Weights[i]));
        }
    }
    return point;
}

class PatternSurface {
public:
    PatternSurface(const MeshData& mesh,std::span<const Vec3> points,std::span<const std::int8_t> sleeveSide={}) {
        faces_.reserve(mesh.Indices.size()/3);
        for (std::size_t i = 0; i < mesh.Indices.size(); i += 3) {
            const auto a = points[mesh.Indices[i]], b = points[mesh.Indices[i+1]], c = points[mesh.Indices[i+2]];
            int side=0;
            if (!sleeveSide.empty()) {
                const auto sum=sleeveSide[mesh.Indices[i]]+sleeveSide[mesh.Indices[i+1]]+sleeveSide[mesh.Indices[i+2]];
                side=sum>=2 ? 1 : sum<=-2 ? -1 : 0;
            }
            faces_.push_back({{a,b,c},{Minimum(a,Minimum(b,c)),Maximum(a,Maximum(b,c))},static_cast<std::uint32_t>(i/3),side});
        }
        nodes_.reserve(faces_.size());
        Build(0,faces_.size());
    }

    GarmentRenderAttachment Nearest(Vec3 point,int side=0,float mismatch=0) const {
        float distance = std::numeric_limits<float>::infinity();
        GarmentRenderAttachment hit{0,{1,0,0}};
        Query(0,point,side,mismatch*mismatch,distance,hit);
        return hit;
    }

    float UpperSurface(Vec3 point,float low,float high) const {
        QueryProjection(0,point,low,high,&Vec3::X,&Vec3::Z,&Vec3::Y,1);
        return low;
    }

    float ShoulderSurface(Vec3 point,float low,float direction) const {
        QueryProjection(0,point,low,direction*point.Z+.10f,&Vec3::X,&Vec3::Y,&Vec3::Z,direction);
        return low;
    }

    float FootSide(Vec3 point,float low,float high,float direction) const {
        QueryProjection(0,point,low,high,&Vec3::Y,&Vec3::Z,&Vec3::X,direction);
        return low;
    }

    float LowerSurface(Vec3 point,float low,float high,bool upwardFacing=false) const {
        float result=-high;
        QueryProjection(0,point,result,-low,&Vec3::X,&Vec3::Z,&Vec3::Y,-1,upwardFacing);
        return -result;
    }

private:
    struct Face { std::array<Vec3,3> Points; Bounds Box; std::uint32_t Triangle; int SleeveSide; };
    struct Node { Bounds Box; std::size_t Begin,End,Left=0,Right=0; };

    static float Distance(Vec3 p,Bounds box) {
        const auto d = SubtractVector(p,Maximum(box.Min,Minimum(p,box.Max)));
        return DotVector(d,d);
    }

    std::size_t Build(std::size_t begin,std::size_t end) {
        auto box = faces_[begin].Box;
        for (auto i=begin+1;i<end;++i) { box={Minimum(box.Min,faces_[i].Box.Min),Maximum(box.Max,faces_[i].Box.Max)}; }
        const auto index = nodes_.size();
        nodes_.push_back({box,begin,end});
        if (end-begin > 8) {
            const auto span = SubtractVector(box.Max,box.Min);
            const auto axis = span.X > span.Y && span.X > span.Z ? &Vec3::X : span.Y > span.Z ? &Vec3::Y : &Vec3::Z;
            const auto mid = begin+(end-begin)/2;
            std::nth_element(faces_.begin()+begin,faces_.begin()+mid,faces_.begin()+end,[axis](const Face& a,const Face& b) {
                return a.Box.Min.*axis+a.Box.Max.*axis < b.Box.Min.*axis+b.Box.Max.*axis;
            });
            const auto left = Build(begin,mid), right = Build(mid,end);
            nodes_[index].Left=left;
            nodes_[index].Right=right;
        }
        return index;
    }

    void Query(std::size_t index,Vec3 p,int side,float mismatch,float& best,GarmentRenderAttachment& hit) const {
        const auto& node = nodes_[index];
        if (Distance(p,node.Box) > best) { return; }
        if (node.Left) {
            auto left = node.Left,right = node.Right;
            if (Distance(p,nodes_[left].Box) > Distance(p,nodes_[right].Box)) { std::swap(left,right); }
            Query(left,p,side,mismatch,best,hit);
            Query(right,p,side,mismatch,best,hit);
        } else {
            for (auto i=node.Begin;i<node.End;++i) {
                const auto& face=faces_[i];
                if (Distance(p,face.Box) > best) { continue; }
                const auto& [a,b,c]=face.Points;
                const auto w=ClosestTriangleWeights(p,a,b,c);
                const auto delta=SubtractVector(p,BlendPoint(a,b,c,w));
                const auto distance=DotVector(delta,delta)+(face.SleeveSide==side ? 0 : mismatch);
                if (distance < best) { best=distance; hit={face.Triangle,w}; }
            }
        }
    }

    void QueryProjection(std::size_t index,Vec3 p,float& best,float high,
                         float Vec3::*uAxis,float Vec3::*vAxis,float Vec3::*depth,float direction,bool upwardFacing=false) const {
        const auto& node=nodes_[index];
        const auto& [lo,hi]=node.Box;
        const float near=direction*(direction>0 ? hi.*depth : lo.*depth);
        const float far=direction*(direction>0 ? lo.*depth : hi.*depth);
        if (p.*uAxis<lo.*uAxis || p.*uAxis>hi.*uAxis || p.*vAxis<lo.*vAxis || p.*vAxis>hi.*vAxis ||
            near<best || far>high) { return; }
        if (node.Left) {
            QueryProjection(node.Left,p,best,high,uAxis,vAxis,depth,direction,upwardFacing);
            QueryProjection(node.Right,p,best,high,uAxis,vAxis,depth,direction,upwardFacing);
            return;
        }
        for (auto i=node.Begin;i<node.End;++i) {
            const auto& [a,b,c]=faces_[i].Points;
            const auto u=SubtractVector(b,a),v=SubtractVector(c,a),d=SubtractVector(p,a);
            const float area=(u.*uAxis)*(v.*vAxis)-(v.*uAxis)*(u.*vAxis);
            if (std::abs(area)<1e-10f || (upwardFacing && area>0)) { continue; }
            const float s=((d.*uAxis)*(v.*vAxis)-(v.*uAxis)*(d.*vAxis))/area;
            const float t=((u.*uAxis)*(d.*vAxis)-(d.*uAxis)*(u.*vAxis))/area;
            if (s<0 || t<0 || s+t>1) { continue; }
            const float coordinate=direction*(a.*depth+s*(u.*depth)+t*(v.*depth));
            if (coordinate<=high) { best=std::max(best,coordinate); }
        }
    }

    std::vector<Face> faces_;
    std::vector<Node> nodes_;
};

Vec3 FitClearance(Vec3 p,const MeshData& body,std::span<const Vec3> posed,const PatternSurface& surface,float clearance) {
    const auto nearest=surface.Nearest(p);
    const auto i=3*nearest.Triangle;
    const auto a=posed[body.Indices[i]],b=posed[body.Indices[i+1]],c=posed[body.Indices[i+2]];
    const auto q=BlendPoint(a,b,c,nearest.Weights);
    const auto delta=SubtractVector(p,q);
    const auto normal=Unit(CrossVector(SubtractVector(b,a),SubtractVector(c,a)));
    const auto height=DotVector(delta,normal);
    constexpr float maximum=.055f;
    if (height>=clearance || DotVector(delta,delta)>maximum*maximum) { return p; }
    return AddVector(p,ScaleVector(normal,std::min(maximum,clearance-height)));
}

void CopyWeights(Vertex& v,const MeshData& pattern,std::array<std::uint32_t,3> corners,std::array<float,3> blend) {
    std::array<float,MaxSkinJoints> weights{};
    for (std::size_t i=0;i<corners.size();++i) {
        const auto& source=pattern.Vertices[corners[i]];
        for (std::size_t j=0;j<source.Weights.size();++j) { weights[source.Joints[j]] += source.Weights[j]*blend[i]; }
    }
    float sum=0;
    for (std::size_t i=0;i<v.Weights.size();++i) {
        const auto max=std::ranges::max_element(weights);
        v.Joints[i]=static_cast<std::uint16_t>(max-weights.begin());
        v.Weights[i]=*max;
        sum+=*max;
        *max=0;
    }
    for (auto& weight:v.Weights) { weight /= sum; }
}

Mat4 BlendSkinMatrix(const Vertex& v,std::span<const Mat4> palette) {
    Mat4 result{};
    for (std::size_t j=0;j<v.Weights.size();++j) {
        const auto& matrix=palette[v.Joints[j]].Elements;
        for (std::size_t i=0;i<matrix.size();++i) { result.Elements[i]+=matrix[i]*v.Weights[j]; }
    }
    result.Elements[15]=1;
    return result;
}

struct FitAxis {
    float SourceCenter, TargetCenter, Scale;
    float Map(float value) const { return TargetCenter+(value-SourceCenter)*Scale; }
};

float Smooth(float low,float high,float value) {
    const auto t=std::clamp((value-low)/(high-low),0.f,1.f);
    return t*t*(3-2*t);
}

struct TopFit {
    float Hem, Shoulder, Neck, SleeveX, SleeveY, BodyRadius, Split, ArmEnd, Underarm;
};

struct SleeveClearance {
    std::array<GarmentSection,24> Sections;
    float First, Last;

    SleeveClearance(const GarmentFigure& figure,float first,float last) : First(first),Last(last) {
        for (std::size_t i=0;i<Sections.size();++i) {
            Sections[i]=figure.Arm(std::lerp(First,Last,static_cast<float>(i)/(Sections.size()-1)));
        }
    }

    GarmentSection At(float x) const {
        const float at=std::clamp((x-First)/(Last-First),0.f,1.f)*(Sections.size()-1);
        const auto i=std::min(static_cast<std::size_t>(at),Sections.size()-2);
        const auto a=Sections[i],b=Sections[i+1];
        const auto t=at-i;
        return {std::lerp(a.X,b.X,t),std::lerp(a.Z,b.Z,t),std::lerp(a.Width,b.Width,t),std::lerp(a.Depth,b.Depth,t)};
    }

    Vec3 Apply(Vec3 point) const {
        const float x=std::abs(point.X);
        if (x<First || x>Last+.01f) { return point; }
        const auto section=At(x);
        const float dy=point.Y-section.X,dz=point.Z-section.Z;
        const auto radius=std::hypot(dy/(section.Width+.012f),dz/(section.Depth+.012f));
        if (radius<.05f || radius>=1.f) { return point; }
        const float scale=std::min(2.f,1/radius);
        point.Y=section.X+dy*scale;
        point.Z=section.Z+dz*scale;
        return point;
    }
};

Bounds CrossSection(const MeshData& mesh,std::span<const Vec3> points,float y,int side,float inner=0);

struct SourceSleeves {
    std::array<Bounds,25> Sections;
    float First,Last;

    SourceSleeves(const MeshData& mesh,std::span<const Vec3> points,const TopFit& cut)
        : First(cut.SleeveY+.015f),Last(cut.Shoulder-.035f) {
        for (std::size_t i=0;i<Sections.size();++i) {
            const auto y=std::lerp(First,Last,static_cast<float>(i)/(Sections.size()-1));
            const auto inner=cut.Split+std::max(0.f,cut.Shoulder-y)*(cut.ArmEnd>.5f ? .051f : .019f);
            Sections[i]=CrossSection(mesh,points,y,1,inner);
        }
    }

    Vec3 Radial(Vec3 p) const {
        const auto at=std::clamp((p.Y-First)/(Last-First),0.f,1.f)*(Sections.size()-1);
        const auto first=std::min(static_cast<std::size_t>(at),Sections.size()-2);
        const auto& a=Sections[first];
        const auto& b=Sections[first+1];
        const auto sample=[&](const Bounds& section) {
            if (section.Min.X>=section.Max.X || section.Min.Z>=section.Max.Z) { return Vec3{}; }
            const auto cx=(section.Min.X+section.Max.X)*.5f,cz=(section.Min.Z+section.Max.Z)*.5f;
            return Vec3{2*(std::abs(p.X)-cx)/(section.Max.X-section.Min.X),0,2*(p.Z-cz)/(section.Max.Z-section.Min.Z)};
        };
        const auto lo=sample(a),hi=sample(b);
        return AddVector(lo,ScaleVector(SubtractVector(hi,lo),at-first));
    }
};

TopFit TopProfile(GarmentStyle style) {
    // Landmarks measured on the supplied static GLBs. The shoulder and cuff
    // describe the sleeve axis in the original lowered-arm cut.
    switch (style) {
    case GarmentStyle::Hoodie: return {-.85f,.51f,.66f,.644f,-.925f,.443f,.445f,.94f,-.40f};
    case GarmentStyle::DressShirt: return {-.95f,.58f,.75f,.642f,-.72f,.424f,.445f,.94f,.14f};
    case GarmentStyle::CrewNeckTee: return {-.95f,.77f,.904f,.752f,.24f,.507f,.503f,.29f,.15f};
    case GarmentStyle::FittedTee: return {-.94f,.83f,.922f,.622f,.675f,.465f,.477f,.18f,.52f};
    default: throw std::invalid_argument("A top fitting profile requires an upper garment.");
    }
}

Vec3 FitTop(Vec3 p,const Bounds& source,const Bounds& target,const GarmentFigure& figure,const TopFit& cut,float scale,
            const SourceSleeves& sourceSleeves,const SleeveClearance* targetSleeves,float& sleeveShare) {
    const float side=p.X<0 ? -1.f : 1.f;
    const float u=std::abs(p.X);
    const auto shoulder=figure.Joint(side>0 ? "UpperArm.L" : "UpperArm.R");
    const auto palm=figure.Joint(side>0 ? "Palm.L" : "Palm.R");
    const auto neck=figure.Joint("Neck");
    const float half=(target.Max.X-target.Min.X)*.5f;
    const float sleeveSpan=std::min(std::abs(palm.X-shoulder.X)*cut.ArmEnd+.014f,half-std::abs(shoulder.X));
    const float neckY=neck.Y+.025f;
    const float shoulderY=shoulder.Y+.021f;
    const float hem=target.Min.Y;
    const float upperY=std::lerp(shoulderY,neckY,(p.Y-cut.Shoulder)/(cut.Neck-cut.Shoulder));
    float torsoY=p.Y<cut.Shoulder ? std::lerp(hem,shoulderY,(p.Y-cut.Hem)/(cut.Shoulder-cut.Hem)) :
        p.Y<=cut.Neck ? upperY : std::lerp(neckY,target.Max.Y,(p.Y-cut.Neck)/std::max(.018f,source.Max.Y-cut.Neck));
    const float atSide=Smooth(cut.Split-.15f,cut.Split+.012f,u);
    const float underarmY=shoulder.Y-.067f*figure.Height;
    if (p.Y<cut.Shoulder) {
        const float sideY=p.Y<cut.Underarm ? std::lerp(hem,underarmY,(p.Y-cut.Hem)/(cut.Underarm-cut.Hem)) :
            std::lerp(underarmY,shoulderY,(p.Y-cut.Underarm)/(cut.Shoulder-cut.Underarm));
        torsoY=std::lerp(torsoY,sideY,atSide);
    }
    const float bodyWidth=(std::abs(shoulder.X)+.013f)/cut.BodyRadius;
    const float depth=(target.Max.Z-target.Min.Z)/std::max(.001f,source.Max.Z-source.Min.Z);
    const float zCenter=(target.Min.Z+target.Max.Z)*.5f;
    const float rawZ=(source.Min.Z+source.Max.Z)*.5f;
    const Vec3 torso{p.X*bodyWidth*scale,neckY+(torsoY-neckY)*scale,zCenter+(p.Z-rawZ)*depth*scale};

    const float rootX=cut.Split+(cut.ArmEnd>.5f ? .091f : .024f);
    const float run=cut.SleeveX-rootX,drop=cut.Shoulder-cut.SleeveY;
    const float axisLength=std::hypot(run,drop);
    const float dx=u-rootX,dy=p.Y-cut.Shoulder;
    const auto rawT=std::clamp((dx*run-dy*drop)/(axisLength*axisLength),-.08f,1.05f);
    const auto across=(dx*drop+dy*run)/axisLength;
    const auto inner=1-Smooth(-.125f,-.026f,across);
    const auto innerRoot=(cut.Shoulder-cut.Underarm)/drop;
    const auto t=std::lerp(rawT,std::clamp((rawT-innerRoot)/std::max(.19f,1-innerRoot),-.075f,1.05f),inner);
    const float armY=std::lerp(shoulder.Y,palm.Y,std::max(0.f,t)*cut.ArmEnd);
    const float armZ=std::lerp(shoulder.Z,palm.Z,std::max(0.f,t)*cut.ArmEnd);
    const float sleeveRadius=(.15f-.024f*std::max(0.f,t))*figure.Height/1.78f;
    const float sleeveDepth=std::min(depth,.295f);
    Vec3 sleeve{shoulder.X+side*sleeveSpan*t*scale,
                      armY+across*sleeveRadius*3.1f*scale,
                      armZ+(p.Z-rawZ)*sleeveDepth*scale};
    const float seam=cut.Split+std::max(0.f,cut.Shoulder-p.Y)*(cut.ArmEnd>.5f ? .051f : .019f);
    const float arm=Smooth(seam-.068f,seam+.080f,u)*(1-Smooth(cut.Shoulder+.21f,cut.Shoulder+.33f,p.Y));
    sleeveShare=arm;
    if (targetSleeves && t>.12f && arm>.65f) {
        const auto radial=sourceSleeves.Radial(p);
        const auto radius=std::hypot(radial.X,radial.Z);
        if (radius>.12f) {
            const auto targetSection=targetSleeves->At(std::abs(sleeve.X));
            const float amount=Smooth(.12f,.27f,t)*Smooth(.65f,.95f,arm);
            const float fullness=std::clamp(radius,1.f,1.14f)/radius;
            const float ease=cut.ArmEnd>.5f ? .022f : .018f;
            sleeve.Y=std::lerp(sleeve.Y,targetSection.X+radial.X*fullness*(targetSection.Width+ease)*scale,amount);
            sleeve.Z=std::lerp(sleeve.Z,targetSection.Z+radial.Z*fullness*(targetSection.Depth+ease)*scale,amount);
        }
    }
    return {std::lerp(torso.X,sleeve.X,arm),std::lerp(torso.Y,sleeve.Y,arm),std::lerp(torso.Z,sleeve.Z,arm)};
}

Vec3 FitShortTop(Vec3 p,Bounds source,Bounds target,const GarmentFigure& figure,const TopFit& cut,
                 float scale,float& sleeveShare) {
    const auto shoulder=figure.Joint(p.X<0 ? "UpperArm.R" : "UpperArm.L");
    const auto neck=figure.Joint("Neck");
    const auto radius=std::abs(p.X);
    const auto tilt=Smooth(cut.Split-.11f,cut.Split+.065f,radius);
    sleeveShare=tilt*Smooth(cut.SleeveY-.18f,cut.SleeveY,p.Y);
    const float yAtShoulder=shoulder.Y+.043f;
    const float torsoY=p.Y<cut.Shoulder ? std::lerp(target.Min.Y,yAtShoulder,(p.Y-cut.Hem)/(cut.Shoulder-cut.Hem)) :
        std::lerp(yAtShoulder,neck.Y+.028f,(p.Y-cut.Shoulder)/(cut.Neck-cut.Shoulder));
    const float cuffDepth=.060f+.23f*cut.ArmEnd;
    const auto sleeveY=yAtShoulder+(p.Y-cut.Shoulder)*cuffDepth/(cut.Shoulder-cut.SleeveY);
    const auto extent=std::max(std::abs(target.Min.X),std::abs(target.Max.X));
    const auto width=std::abs(shoulder.X)+.016f;
    const auto flank=std::lerp(radius*width/cut.Split,
                               width+(radius-cut.Split)*std::max(.07f,extent-width)/(std::abs(source.Max.X)-cut.Split),sleeveShare);
    const float depth=(target.Max.Z-target.Min.Z+.020f)/std::max(.001f,source.Max.Z-source.Min.Z);
    const auto waist=1-Smooth(cut.Hem,cut.Hem+.38f,p.Y);
    const float z=(target.Min.Z+target.Max.Z)*.5f+.002f+
        (p.Z-(source.Min.Z+source.Max.Z)*.5f)*depth*scale*(1+.07f*sleeveShare+.13f*waist);
    return {std::copysign((flank*(1+.09f*waist)+.010f*sleeveShare)*scale,p.X),
            neck.Y+(std::lerp(torsoY,sleeveY+.008f,sleeveShare)-neck.Y)*scale,z};
}

Bounds CrossSection(const MeshData& mesh,std::span<const Vec3> points,float y,int side,float inner) {
    const float end=std::numeric_limits<float>::max();
    Bounds bounds{{end,y,end},{-end,y,-end}};
    for (std::size_t i=0;i<mesh.Indices.size();i+=3) {
        for (unsigned edge=0;edge<3;++edge) {
            const auto a=points[mesh.Indices[i+edge]],b=points[mesh.Indices[i+(edge+1)%3]];
            if ((a.Y<y)==(b.Y<y)) { continue; }
            const auto t=(y-a.Y)/(b.Y-a.Y);
            const Vec3 p{std::lerp(a.X,b.X,t),y,std::lerp(a.Z,b.Z,t)};
            if (p.X*side<inner) { continue; }
            bounds={Minimum(bounds.Min,p),Maximum(bounds.Max,p)};
        }
    }
    return bounds;
}

struct LowerProfile {
    std::array<std::array<Bounds,33>,3> Source, Target;
    Bounds SourceBounds, TargetBounds;
    float SourceFork, TargetFork;

    LowerProfile(const MeshData& original,const MeshData& pattern,std::span<const Vec3> source,std::span<const Vec3> target,
                 Bounds src,Bounds dst,float sourceFork,float targetFork)
        : SourceBounds(src),TargetBounds(dst),SourceFork(sourceFork),TargetFork(targetFork) {
        for (unsigned side=0;side<Source.size();++side) {
            for (std::size_t i=0;i<Source[side].size();++i) {
                const float t=std::lerp(.014f,.986f,static_cast<float>(i)/(Source[side].size()-1));
                Source[side][i]=CrossSection(original,source,std::lerp(src.Min.Y,src.Max.Y,t),static_cast<int>(side)-1);
                Target[side][i]=CrossSection(pattern,target,std::lerp(dst.Min.Y,dst.Max.Y,t),static_cast<int>(side)-1);
            }
        }
    }
    static Bounds At(const std::array<Bounds,33>& sections,float t) {
        const auto sample=std::clamp((t-.014f)/.972f,0.f,1.f)*(sections.size()-1);
        const auto i=std::min(static_cast<std::size_t>(sample),sections.size()-2);
        const auto blend=sample-i;
        if (sections[i].Min.X>=sections[i].Max.X) { return sections[i+1]; }
        if (sections[i+1].Min.X>=sections[i+1].Max.X) { return sections[i]; }
        const auto mix=[&](Vec3 a,Vec3 b) { return Vec3{std::lerp(a.X,b.X,blend),std::lerp(a.Y,b.Y,blend),std::lerp(a.Z,b.Z,blend)}; };
        return {mix(sections[i].Min,sections[i+1].Min),mix(sections[i].Max,sections[i+1].Max)};
    }
};

FitAxis Axis(float lo,float hi,float targetLo,float targetHi,float scale) {
    return {(lo+hi)*.5f,(targetLo+targetHi)*.5f,(targetHi-targetLo)/std::max(.0001f,hi-lo)*scale};
}

struct HeelFit {
    struct BedSample { float Height, Correction; };
    std::array<BedSample,25> Insole;
    std::array<float,4> Source, Fitted, Slope;
    FitAxis Height, Width;
    float Sole;

    float Along(float z) const { return std::clamp((z-Source.front())/(Source.back()-Source.front()),0.f,1.f); }

    float Length(float z) const {
        const unsigned section=z<Source[1] ? 0 : z<Source[2] ? 1 : 2;
        const float span=Source[section+1]-Source[section];
        const float t=(z-Source[section])/span, t2=t*t;
        const float blend=t2*(3-2*t);
        return std::lerp(Fitted[section],Fitted[section+1],blend)+
            span*(Slope[section]*t*(1-t)*(1-t)+Slope[section+1]*t2*(t-1));
    }

    Vec3 Map(Vec3 p) const {
        const float t=Along(p.Z);
        const float sample=t*(Insole.size()-1);
        const auto i=std::min(static_cast<std::size_t>(sample),Insole.size()-2);
        const auto bed=std::lerp(Insole[i].Height,Insole[i+1].Height,sample-i);
        const auto correction=std::lerp(Insole[i].Correction,Insole[i+1].Correction,sample-i);
        const auto forefoot=Smooth(.46f,.87f,t);
        const auto vamp=Smooth(-.08f,.13f,p.Y-bed)*forefoot;
        const float keepOutsole=Smooth(Sole+.032f,Sole+.104f,p.Y);
        const float x=Width.TargetCenter+(Width.Map(p.X)-Width.TargetCenter)*(1+.12f*forefoot);
        const float edge=1-.80f*Smooth(.052f,.30f,p.Y-bed)*(1-forefoot);
        const float heelSupport=.0021f*Smooth(.065f,.12f,t)*(1-Smooth(.18f,.29f,t));
        const float ballSupport=.004f*Smooth(.33f,.45f,t)*(1-Smooth(.55f,.67f,t));
        return {x,Height.Map(p.Y)+(correction*edge+heelSupport+ballSupport)*keepOutsole+.028f*vamp,Length(p.Z)};
    }
};

HeelFit FitHeel(const Bounds& source,const PatternSurface& shoe,const PatternSurface& body,
                const Bounds& foot,Vec3 ankle,Vec3 toe,float scale) {
    HeelFit fit{};
    const auto& [lo,hi]=source;
    const auto x=(lo.X+hi.X)*.5f;
    fit.Sole=lo.Y;
    // The heel seat, beginning of the flat forefoot and tip are separate
    // landmarks. Matching them places the ball of the foot on the flat insole.
    fit.Source={lo.Z,std::lerp(lo.Z,hi.Z,.126f),std::lerp(lo.Z,hi.Z,.47f),hi.Z};
    const float heel=foot.Min.Z+.017f;
    const float ball=std::clamp(toe.Z,heel+.042f,std::max(heel+.043f,foot.Max.Z-.024f));
    const auto middle=(foot.Min.Z+foot.Max.Z)*.5f;
    const auto grade=[&](float z) { return middle+(z-middle)*scale; };
    fit.Fitted={grade(foot.Min.Z-.012f),grade(heel),grade(ball),grade(foot.Max.Z+.022f)};
    std::array<float,3> slopes;
    for (std::size_t i=0;i<slopes.size();++i) {
        slopes[i]=(fit.Fitted[i+1]-fit.Fitted[i])/(fit.Source[i+1]-fit.Source[i]);
    }
    const auto tangent=[](float a,float b) { return 2*a*b/(a+b); };
    fit.Slope={slopes.front(),tangent(slopes[0],slopes[1]),tangent(slopes[1],slopes[2]),slopes.back()};
    fit.Width=Axis(lo.X,hi.X,foot.Min.X-.012f,foot.Max.X+.012f,scale);
    const auto shoeBed=[&](float z) {
        const auto sample=std::clamp(z,fit.Source[1],std::lerp(lo.Z,hi.Z,.632f));
        return shoe.LowerSurface({x,0,sample},lo.Y-.002f,hi.Y+.002f,true);
    };
    const auto footBed=[&](float z) {
        const auto t=Smooth(heel,ball,z);
        const auto lateral=std::lerp(ankle.X,toe.X,t);
        const auto sample=std::clamp(z,foot.Min.Z+.012f,foot.Max.Z-.014f);
        return body.LowerSurface({lateral,0,sample},foot.Min.Y-.006f,ankle.Y+.014f);
    };
    const auto ballBed=shoeBed(fit.Source[2]);
    const auto heelBed=std::max(ballBed+.15f,shoeBed(fit.Source[1]));
    const float floor=footBed(ball)-.0015f;
    const float rise=std::clamp(footBed(heel)-floor,.047f,.135f);
    fit.Height=Axis(ballBed,heelBed,floor,floor+rise,1);
    for (std::size_t i=0;i<fit.Insole.size();++i) {
        const auto z=std::lerp(lo.Z,hi.Z,static_cast<float>(i)/(fit.Insole.size()-1));
        const auto bed=shoeBed(z);
        const auto support=footBed(fit.Length(z))-.0015f;
        fit.Insole[i]={bed,std::clamp(support-fit.Height.Map(bed),-.033f,.041f)};
    }
    // Remove narrow jumps at triangulated cross sections while keeping the
    // broad changes in slope that support the heel, arch and ball.
    for (int pass=0;pass<2;++pass) {
        const auto previous=fit.Insole;
        for (std::size_t i=1;i+1<fit.Insole.size();++i) {
            const auto smooth=[](float a,float b,float c) { return .18f*a+.64f*b+.18f*c; };
            fit.Insole[i]={smooth(previous[i-1].Height,previous[i].Height,previous[i+1].Height),
                          smooth(previous[i-1].Correction,previous[i].Correction,previous[i+1].Correction)};
        }
    }
    return fit;
}

Vec3 FitLower(Vec3 p,const LowerProfile& profile,float scale,bool splitLegs) {
    const auto& src=profile.SourceBounds;
    const auto& dst=profile.TargetBounds;
    const float t=(p.Y-src.Min.Y)/(src.Max.Y-src.Min.Y);
    const float y=p.Y<profile.SourceFork ?
        std::lerp(dst.Min.Y,profile.TargetFork,(p.Y-src.Min.Y)/(profile.SourceFork-src.Min.Y)) :
        std::lerp(profile.TargetFork,dst.Max.Y,(p.Y-profile.SourceFork)/(src.Max.Y-profile.SourceFork));
    const float targetT=(y-dst.Min.Y)/(dst.Max.Y-dst.Min.Y);
    const auto map=[&](unsigned side) {
        const auto a=LowerProfile::At(profile.Source[side],t),b=LowerProfile::At(profile.Target[side],targetT);
        if (a.Min.X>=a.Max.X || a.Min.Z>=a.Max.Z || b.Min.X>=b.Max.X || b.Min.Z>=b.Max.Z) {
            return Vec3{Axis(src.Min.X,src.Max.X,dst.Min.X,dst.Max.X,scale).Map(p.X),y,
                        Axis(src.Min.Z,src.Max.Z,dst.Min.Z,dst.Max.Z,scale).Map(p.Z)};
        }
        return Vec3{Axis(a.Min.X,a.Max.X,b.Min.X,b.Max.X,scale).Map(p.X),y,
                    Axis(a.Min.Z,a.Max.Z,b.Min.Z,b.Max.Z,scale).Map(p.Z)};
    };
    const auto torso=map(1);
    const auto height=dst.Max.Y+(y-dst.Max.Y)*scale;
    if (!splitLegs) { return {torso.X,height,torso.Z}; }
    const auto leg=map(p.X<0 ? 0 : 2);
    const float branch=1-Smooth(profile.SourceFork-.18f,profile.SourceFork+.04f,p.Y);
    const auto forkBlend=std::lerp(Smooth(0,.065f,std::abs(p.X)),1.f,
                                  1-Smooth(profile.SourceFork-.18f,profile.SourceFork-.045f,p.Y));
    return {std::lerp(torso.X,leg.X,branch*forkBlend),height,
            std::lerp(torso.Z,leg.Z,branch*forkBlend)};
}

bool CoversOpening(GarmentStyle style,std::span<const Vec3> points,std::span<const std::uint32_t,3> triangle) {
    const auto a=points[triangle[0]],b=points[triangle[1]],c=points[triangle[2]];
    const auto center=ScaleVector(AddVector(AddVector(a,b),c),1.f/3);
    const auto normal=Unit(CrossVector(SubtractVector(b,a),SubtractVector(c,a)));
    // The supplied files include flat closure surfaces across several wear openings.
    // Keep the sloped rim, seams and folds around each opening.
    switch (style) {
    case GarmentStyle::WideLegJeans:
        return std::min({a.Y,b.Y,c.Y})>.938f && normal.Y>.95f;
    case GarmentStyle::Hoodie:
        return (center.Y>-.690f && center.Y<-.681f && std::abs(center.X)<.415f && normal.Y<-.95f) ||
               (center.Y>.622f && center.Y<.708f && std::abs(center.X)<.196f &&
                center.Z>-.203f && center.Z<.162f && std::abs(normal.Y)>.58f);
    case GarmentStyle::PleatedSkirt:
        return (center.Y>.943f && normal.Y>.95f) || (center.Y<-.938f && normal.Y<-.95f) ||
               (center.Y>.826f && center.Y<.835f && normal.Y<-.95f);
    case GarmentStyle::DressShirt:
        return (center.Y>-.752f && center.Y<-.721f && std::abs(center.X)<.425f && normal.Y<-.95f) ||
               (center.Y>.683f && center.Y<.748f && std::abs(center.X)<.155f &&
                std::abs(center.Z)<.135f && normal.Y>.78f);
    default: return false;
    }
}

void RelaxFabric(MeshData& mesh,std::span<const std::uint32_t> seams) {
    using Edge=std::pair<std::uint32_t,std::uint32_t>;
    std::map<Edge,unsigned> edges;
    for (std::size_t i=0;i<mesh.Indices.size();i+=3) {
        for (std::size_t j=0;j<3;++j) {
            const auto a=seams[mesh.Indices[i+j]],b=seams[mesh.Indices[i+(j+1)%3]];
            if (a!=b) { ++edges[std::minmax(a,b)]; }
        }
    }
    std::vector<bool> boundary(mesh.Vertices.size());
    for (const auto& [edge,count]:edges) {
        if (count==1) { boundary[edge.first]=boundary[edge.second]=true; }
    }
    for (int pass=0;pass<2;++pass) {
        std::vector<Vec3> neighbor(mesh.Vertices.size());
        std::vector<float> weight(mesh.Vertices.size());
        for (const auto& [edge,count]:edges) {
            const auto [a,b]=edge;
            if (count>2) { continue; }
            const auto left=Point(mesh.Vertices[a]),right=Point(mesh.Vertices[b]);
            const auto delta=SubtractVector(left,right);
            const auto distance=std::sqrt(DotVector(delta,delta));
            if (distance>.036f) { continue; }
            const auto w=1/std::max(.003f,distance);
            neighbor[a]=AddVector(neighbor[a],ScaleVector(right,w));
            neighbor[b]=AddVector(neighbor[b],ScaleVector(left,w));
            weight[a]+=w;
            weight[b]+=w;
        }
        std::vector<Vec3> displacement(mesh.Vertices.size());
        for (std::size_t i=0;i<mesh.Vertices.size();++i) {
            if (weight[i]==0 || boundary[i]) { continue; }
            const auto delta=SubtractVector(ScaleVector(neighbor[i],1/weight[i]),Point(mesh.Vertices[i]));
            const auto length=std::sqrt(DotVector(delta,delta));
            displacement[i]=ScaleVector(delta,std::min(.40f,.0019f/std::max(length,1e-6f)));
        }
        for (std::size_t i=0;i<mesh.Vertices.size();++i) {
            const auto p=AddVector(Point(mesh.Vertices[i]),displacement[seams[i]]);
            mesh.Vertices[i].Position={p.X,p.Y,p.Z};
        }
    }
}

// The sewn catalog is authored on the medium male T-pose pattern. Locate a
// render point on that undistorted pattern once, then carry its coordinates
// to the same panel on the wearer's graded pattern, including at the armpit.
MeshData FitSewnPattern(const GarmentSpec& spec,const MeshData& fitted,GarmentSimulationMesh* simulation) {
    const auto referenceBody=MakeHumanModel(HumanPreset::Male);
    GarmentSpec referenceSpec=spec;
    referenceSpec.Fit={};
    const auto reference=CutGarment(GarmentFigure(*referenceBody),referenceSpec);
    if (reference.Mesh.Indices!=fitted.Indices) { throw std::logic_error("Incompatible graded pattern."); }
    std::vector<Vec3> points;
    for (const auto& vertex:reference.Mesh.Vertices) { points.push_back(Point(vertex)); }
    const PatternSurface surface(reference.Mesh,points);
    const auto& part=spec.Source->Parts.front();
    auto render=spec.Source->Meshes[part.MeshIndex].Primitives.front().Geometry;
    const auto degrees=std::numbers::pi_v<float>/180;
    const float rz=spec.RotationDegrees[2]*degrees*.5f;
    const auto rotation=Mat4::Rotation({0,0,std::sin(rz),std::cos(rz)})*
        Mat4::RotationY(spec.RotationDegrees[1]*degrees)*Mat4::RotationX(spec.RotationDegrees[0]*degrees);
    Vec3 center{};
    for (const auto& v:fitted.Vertices) { center=AddVector(center,Point(v)); }
    center=ScaleVector(center,1.f/fitted.Vertices.size());
    const Vec3 offset{spec.OffsetMeters[0],spec.OffsetMeters[1],spec.OffsetMeters[2]};
    for (auto& v:render.Vertices) {
        const auto p=part.Transform.TransformPoint(Point(v));
        const auto hit=surface.Nearest(p);
        const auto first=3*hit.Triangle;
        const auto a=fitted.Indices[first], b=fitted.Indices[first+1], c=fitted.Indices[first+2];
        auto q=BlendPoint(Point(fitted.Vertices[a]),Point(fitted.Vertices[b]),Point(fitted.Vertices[c]),hit.Weights);
        const auto detail=SubtractVector(p,BlendPoint(points[a],points[b],points[c],hit.Weights));
        q=AddVector(q,detail);
        q=AddVector(AddVector(center,offset),rotation.TransformPoint(ScaleVector(SubtractVector(q,center),spec.SourceScale)));
        v.Position={q.X,q.Y,q.Z};
        CopyWeights(v,fitted,{a,b,c},hit.Weights);
        if (simulation) { simulation->Attachments.push_back(hit); }
    }
    FinishGarmentMesh(render,true);
    return render;
}

} // namespace

MeshData FitAuthoredGarment(const GarmentSpec& spec,const GarmentFigure& figure,const ModelAsset& body,
                            const GarmentPattern& garmentPattern,GarmentSimulationMesh* simulation,float& heelLift) {
    const auto& pattern=garmentPattern.Mesh;
    const auto& source=*spec.Source;
    const auto& part=source.Parts.front();
    const auto& original=source.Meshes[part.MeshIndex].Primitives.front().Geometry;
    ValidateMesh(original);
    if (source.Meshes[part.MeshIndex].Name==std::string("Minvex sewn ")+GarmentName(spec.Style)) {
        return FitSewnPattern(spec,pattern,simulation);
    }
    const auto region=GetGarmentRegion(spec.Style);
    const bool upper=region==GarmentRegion::UpperBody, footwear=region==GarmentRegion::Footwear;
    const auto transform=part.Transform;
    const bool catalogFile=source.SourcePath.filename()==GarmentSourceFilename(spec.Style);
    const bool tailoredTop=upper && catalogFile;
    const bool shortTop=tailoredTop && (spec.Style==GarmentStyle::FittedTee || spec.Style==GarmentStyle::CrewNeckTee);
    const bool loweredBind=upper && (!tailoredTop || shortTop);
    const auto palette=FittingPalette(figure,body,loweredBind);
    const bool heeled=spec.Style==GarmentStyle::HighHeel;
    const auto heelPalette=heeled ? FittingPalette(figure,body,false,true) : std::vector<Mat4>{};
    const auto sourceNormal=transform.NormalMatrix();
    const bool mirroredSource=transform.LinearDeterminant()<0;
    std::vector<Vec3> posed, sourcePoints;
    posed.reserve(pattern.Vertices.size());
    sourcePoints.reserve(original.Vertices.size());
    for(const auto& v:pattern.Vertices) { posed.push_back(loweredBind ? SkinPoint(v,palette) : Point(v)); }
    for(const auto& v:original.Vertices) { sourcePoints.push_back(transform.TransformPoint(Point(v))); }
    const auto sourceBox=Measure(sourcePoints);
    const auto full=Measure(posed);
    std::optional<TopFit> top;
    std::optional<SourceSleeves> sourceSleeves;
    std::optional<SleeveClearance> sleeves;
    Vec3 shoulder;
    if (tailoredTop) {
        top=TopProfile(spec.Style);
        shoulder=figure.Joint("UpperArm.L");
        if (!shortTop) {
            sourceSleeves.emplace(original,sourcePoints,*top);
            const float last=std::min(full.Max.X,figure.Joint("Palm.L").X);
            if (spec.Fit.FollowBody && last>shoulder.X+.037f) { sleeves.emplace(figure,shoulder.X+.027f,last); }
        }
    }
    std::optional<LowerProfile> lower;
    if (catalogFile && region==GarmentRegion::LowerBody) {
        const float middle=(full.Min.Y+full.Max.Y)*.5f;
        const float fork=std::clamp(figure.Crotch-.025f,full.Min.Y+.035f,full.Max.Y-.035f);
        const float srcFork=spec.Style==GarmentStyle::WideLegJeans ? .25f : spec.Style==GarmentStyle::GymShorts ? -.195f : 0.f;
        lower.emplace(original,pattern,sourcePoints,posed,sourceBox,full,srcFork,
                      spec.Style==GarmentStyle::PleatedSkirt ? middle : fork);
    }
    const float chestTarget=upper ? std::max(.13f,figure.Section(figure.Shoulder-.065f*figure.Height).Width+.026f) : 0.f;
    const bool shorts=catalogFile && spec.Style==GarmentStyle::GymShorts;
    std::vector<std::int8_t> panels;
    if (tailoredTop) {
        panels.resize(pattern.Vertices.size());
        for (const auto& sleeve:garmentPattern.Sleeves) { panels[sleeve.Index]=static_cast<std::int8_t>(sleeve.Side); }
    } else if (shorts) {
        panels=garmentPattern.TrouserLegs;
        panels.resize(pattern.Vertices.size());
    }
    const PatternSurface surface(pattern,posed,panels);
    const auto& bodyMesh=body.Meshes[body.Parts.front().MeshIndex].Primitives.front().Geometry;
    std::vector<Vec3> posedBody;
    std::optional<PatternSurface> bodySurface;
    std::optional<PatternSurface> heelSurface,shoeSurface;
    if (spec.Fit.FollowBody && IsFabricGarment(spec.Style)) {
        posedBody.reserve(bodyMesh.Vertices.size());
        for (const auto& v:bodyMesh.Vertices) { posedBody.push_back(SkinPoint(v,palette)); }
        bodySurface.emplace(bodyMesh,posedBody);
    }
    if (heeled && spec.Fit.FollowBody) {
        posedBody.reserve(bodyMesh.Vertices.size());
        for (const auto& v:bodyMesh.Vertices) { posedBody.push_back(SkinPoint(v,heelPalette)); }
        heelSurface.emplace(bodyMesh,posedBody);
        shoeSurface.emplace(original,sourcePoints);
    }
    const float clearance=spec.Style==GarmentStyle::DressShirt ? .024f : tailoredTop ? .012f : .003f;
    const Vec3 userOffset{spec.OffsetMeters[0],spec.OffsetMeters[1],spec.OffsetMeters[2]};
    constexpr float degrees=std::numbers::pi_v<float>/180;
    const auto rz=spec.RotationDegrees[2]*degrees*.5f;
    const auto userRotation=Mat4::Rotation({0,0,std::sin(rz),std::cos(rz)})*
        Mat4::RotationY(spec.RotationDegrees[1]*degrees)*Mat4::RotationX(spec.RotationDegrees[0]*degrees);

    MeshData result;
    std::vector<std::uint32_t> stitched;
    result.Vertices.reserve(original.Vertices.size()*(footwear ? 2 : 1));
    result.Indices.reserve(original.Indices.size()*(footwear ? 2 : 1));
    const auto fitPiece=[&](int side) {
        const bool sew=catalogFile && IsFabricGarment(spec.Style);
        std::map<std::array<int,3>,std::uint32_t> seams;
        auto sourceFit=sourceBox;
        auto target=footwear ? Measure(posed,side) : full;
        if (spec.Style==GarmentStyle::BaseballCap) {
            target.Min.X-=.007f; target.Max.X+=.007f;
            target.Min.Z-=.005f; target.Max.Z+=.004f;
            target.Min.Y+=.004f; target.Max.Y+=.006f;
        }
        if (spec.Style==GarmentStyle::Headphones) { sourceFit.Min.Y=std::max(sourceFit.Min.Y,-.64f); }
        const auto x=Axis(sourceFit.Min.X,sourceFit.Max.X,target.Min.X,target.Max.X,spec.SourceScale);
        const auto y=Axis(sourceFit.Min.Y,sourceFit.Max.Y,target.Min.Y,target.Max.Y,spec.SourceScale);
        const auto z=Axis(sourceFit.Min.Z,sourceFit.Max.Z,target.Min.Z,target.Max.Z,spec.SourceScale);
        const Vec3 center{x.TargetCenter,y.TargetCenter,z.TargetCenter};
        const float flip=footwear && side<0 ? -1.f : 1.f;
        std::optional<HeelFit> heel;
        auto fromHeel=Mat4::Identity();
        std::uint16_t footJoint=0;
        if (heeled) {
            const auto& skin=body.Skins.front();
            const auto foot=FindSkeletonJoint(body.Skeleton,side>0 ? "Foot.L" : "Foot.R");
            const auto toes=FindSkeletonJoint(body.Skeleton,side>0 ? "Toes.L" : "Toes.R");
            footJoint=static_cast<std::uint16_t>(std::ranges::find(skin.Joints,foot)-skin.Joints.begin());
            const auto toeIndex=std::ranges::find(skin.Joints,toes)-skin.Joints.begin();
            fromHeel=heelPalette[footJoint].InverseAffine();
            const auto ankle=figure.Pose.Global[foot].TransformPoint({});
            const auto toe=heelPalette[toeIndex].TransformPoint(figure.Pose.Global[toes].TransformPoint({}));
            Bounds bounds{ankle,ankle};
            for (std::size_t i=0;i<posedBody.size();++i) {
                const auto p=Point(bodyMesh.Vertices[i]);
                if (p.X*side<=0 || p.Y>ankle.Y+.010f) { continue; }
                bounds={Minimum(bounds.Min,posedBody[i]),Maximum(bounds.Max,posedBody[i])};
            }
            if (heelSurface) { heel=FitHeel(sourceFit,*shoeSurface,*heelSurface,bounds,ankle,toe,spec.SourceScale); }
        }
        const auto first=static_cast<std::uint32_t>(result.Vertices.size());
        for (std::size_t i=0;i<original.Vertices.size();++i) {
            auto v=original.Vertices[i];
            auto p=sourcePoints[i];
            if (sew) {
                const auto axis=[](float a) { return static_cast<int>(std::lround(a*100000)); };
                const auto [seam,inserted]=seams.try_emplace({axis(p.X),axis(p.Y),axis(p.Z)},
                                                            static_cast<std::uint32_t>(result.Vertices.size()));
                stitched.push_back(seam->second);
                if (!inserted) {
                    // The source duplicates seam positions for UVs and normals. Both
                    // sides of the seam must share the fitted position and animation.
                    const auto& binding=result.Vertices[seam->second];
                    v.Position=binding.Position;
                    v.Joints=binding.Joints;
                    v.Weights=binding.Weights;
                    result.Vertices.push_back(v);
                    if (simulation) {
                        const auto attachment=simulation->Attachments[seam->second];
                        simulation->Attachments.push_back(attachment);
                    }
                    continue;
                }
            }
            p.X=x.SourceCenter+(p.X-x.SourceCenter)*flip;
            auto q=Vec3{x.Map(p.X),y.Map(p.Y),z.Map(p.Z)};
            float xScale=x.Scale,zScale=z.Scale;
            float sleeveShare=.5f;
            if (shortTop) {
                q=FitShortTop(p,sourceBox,target,figure,*top,spec.SourceScale,sleeveShare);
            } else if (tailoredTop) {
                q=FitTop(p,sourceBox,target,figure,*top,spec.SourceScale,*sourceSleeves,sleeves ? &*sleeves : nullptr,sleeveShare);
                const auto armHeight=Smooth(shoulder.Y-.166f,shoulder.Y-.135f,q.Y);
                const auto reach=std::lerp(std::abs(shoulder.X)+.122f,std::max(-full.Min.X,full.Max.X),armHeight);
                q.X=std::copysign(std::min(std::abs(q.X),reach),q.X);
                const auto along=std::abs(p.X);
                const auto shoulderRoll=Smooth(top->Split-.27f,top->Split-.08f,along)*
                    (1-Smooth(top->Split+.19f,top->Split+.28f,along));
                const auto crown=Smooth(top->Shoulder-.18f,top->Shoulder+.05f,p.Y)*
                    (1-Smooth(top->Neck+.03f,top->Neck+.18f,p.Y));
                q.Y+=.047f*(figure.Height/1.78f)*shoulderRoll*crown;
                if (spec.Style==GarmentStyle::Hoodie && spec.Fit.FollowBody && std::abs(p.X)<top->Split) {
                    const float hem=1-Smooth(full.Min.Y+.035f,full.Min.Y+.13f,q.Y);
                    q.X=center.X+(q.X-center.X)*(1+.16f*hem);
                    q.Z=center.Z+(q.Z-center.Z)*(1+.16f*hem);
                }
            } else if (lower) {
                q=FitLower(p,*lower,spec.SourceScale,spec.Style!=GarmentStyle::PleatedSkirt);
            } else if (upper) {
                const float chestSource=spec.Style==GarmentStyle::FittedTee ? .63f : .60f;
                const auto normalized=(p.X-x.SourceCenter)/std::max(.0001f,(sourceFit.Max.X-sourceFit.Min.X)*.5f);
                const auto half=(target.Max.X-target.Min.X)*.5f;
                const auto chest=std::min(chestTarget,.91f*half)*spec.SourceScale;
                const float u=std::abs(normalized);
                const auto radius=u<=chestSource ? chest*u/chestSource : std::lerp(chest,half*spec.SourceScale,(u-chestSource)/(1-chestSource));
                q.X=x.TargetCenter+std::copysign(radius,normalized);
                xScale=(u<=chestSource ? chest/chestSource : (half*spec.SourceScale-chest)/(1-chestSource)) /
                    std::max(.0001f,(sourceFit.Max.X-sourceFit.Min.X)*.5f);
                const float shoulderEase=std::clamp((p.Y-.32f)/.45f,0.f,1.f)*std::clamp((.92f-u)/.48f,0.f,1.f);
                q.Y+=.036f*shoulderEase;
                const float depth=1+.10f*shoulderEase;
                q.Z=z.TargetCenter+(q.Z-z.TargetCenter)*depth;
                zScale*=depth;
                if (spec.Style==GarmentStyle::Hoodie && spec.Fit.FollowBody) {
                    const float hem=std::clamp((-.32f-p.Y)/.34f,0.f,1.f)*std::clamp((.76f-u)/.22f,0.f,1.f);
                    const float ease=1+.14f*hem;
                    q.X=x.TargetCenter+(q.X-x.TargetCenter)*ease;
                    q.Z=z.TargetCenter+(q.Z-z.TargetCenter)*ease;
                    xScale*=ease;
                    zScale*=ease;
                }
            } else if (region==GarmentRegion::LowerBody) {
                const auto t=std::clamp((p.Y-sourceFit.Min.Y)/std::max(.0001f,sourceFit.Max.Y-sourceFit.Min.Y),0.f,1.f);
                const auto taper=std::clamp((t-.55f)/.45f,0.f,1.f);
                const auto width=1+(spec.Style==GarmentStyle::PleatedSkirt ? .62f : .28f)*taper;
                const auto depth=1+(spec.Style==GarmentStyle::PleatedSkirt ? .37f : .10f)*taper;
                q.X=x.TargetCenter+(q.X-x.TargetCenter)*width;
                q.Z=z.TargetCenter+(q.Z-z.TargetCenter)*depth;
                xScale*=width;
                zScale*=depth;
                if (spec.Style==GarmentStyle::WideLegJeans) { q.Y+=.041f*std::pow(1-t,8.f); }
            } else if (heel) {
                q=heel->Map(p);
                xScale=heel->Width.Scale;
                zScale=(heel->Fitted.back()-heel->Fitted.front())/(heel->Source.back()-heel->Source.front());
            } else if (heeled) {
                // Keep the fixed pattern dimensions and place the shoe at the
                // new ankle. The foot still uses the articulated stance.
                q.Y-=.038f;
            }
            const auto originalNormal=sourceNormal.TransformPoint(Normal(v));
            auto n=originalNormal;
            n=Unit(userRotation.TransformPoint({n.X*flip/xScale,n.Y/(heel ? heel->Height.Scale : y.Scale),n.Z/zScale}));
            if (heel && spec.Fit.FollowBody) {
                const float along=heel->Along(p.Z);
                const auto direction=std::copysign(1.f,p.X-heel->Width.SourceCenter);
                const auto outer=Smooth(.16f,.68f,direction*originalNormal.X*flip)*
                    Smooth(.12f,.25f,along)*(1-Smooth(.94f,1.f,along));
                const float sideLimit=direction*heel->Width.TargetCenter+.095f;
                if (outer>0 && direction*q.X<sideLimit) {
                    const float current=direction*q.X;
                    const float skin=heelSurface->FootSide(q,current-.003f,sideLimit,direction);
                    q.X=direction*std::lerp(current,std::max(current,skin+.005f),outer);
                }
                const float cap=Smooth(.69f,.82f,along)*Smooth(.24f,.62f,originalNormal.Y);
                if (cap>0) {
                    const float skin=heelSurface->UpperSurface(q,q.Y-.003f,q.Y+.043f);
                    q.Y=std::lerp(q.Y,std::max(q.Y,skin+.004f),cap);
                }
            }
            const int panel=shorts ? (p.Y<lower->SourceFork && p.X!=0 ? (p.X<0 ? -1 : 1) : 0) :
                sleeveShare>.5f ? (p.X<0 ? -1 : 1) : 0;
            const float confidence=std::abs(2*sleeveShare-1);
            const float mismatch=shorts ? (panel==0 ? .012f : .14f*Smooth(lower->SourceFork,lower->SourceFork-.21f,p.Y)) :
                .047f*confidence*confidence;
            if (spec.Fit.FollowBody && lower && spec.Style!=GarmentStyle::PleatedSkirt) {
                const auto attachment=surface.Nearest(q,panel,mismatch);
                const auto start=3*attachment.Triangle;
                const auto a=pattern.Indices[start],b=pattern.Indices[start+1],c=pattern.Indices[start+2];
                const auto anchor=BlendPoint(posed[a],posed[b],posed[c],attachment.Weights);
                const auto guideNormal=Unit(BlendPoint(Normal(pattern.Vertices[a]),Normal(pattern.Vertices[b]),
                                                       Normal(pattern.Vertices[c]),attachment.Weights));
                auto delta=SubtractVector(q,anchor);
                const float distance=std::sqrt(DotVector(delta,delta));
                constexpr float limit=.018f;
                if (distance>limit) { delta=ScaleVector(delta,limit/distance); }
                const auto inset=DotVector(delta,guideNormal);
                if (inset<.002f) { delta=AddVector(delta,ScaleVector(guideNormal,.002f-inset)); }
                q=AddVector(anchor,delta);
            }
            if (bodySurface) {
                if (sleeves) { q=sleeves->Apply(q); }
                if (tailoredTop && std::abs(originalNormal.Z)>.34f) {
                    // Preserve which side of the shoulder owns the panel, even
                    // when the initial projection is closer to the opposite skin.
                    const auto ax=std::abs(q.X);
                    const auto across=Smooth(.63f*shoulder.X,.86f*shoulder.X,ax)*
                        (1-Smooth(shoulder.X+.095f,shoulder.X+.16f,ax));
                    const auto height=Smooth(shoulder.Y-.143f,shoulder.Y-.075f,q.Y)*
                        (1-Smooth(shoulder.Y+.07f,shoulder.Y+.12f,q.Y));
                    const auto amount=across*height*Smooth(.34f,.54f,std::abs(originalNormal.Z));
                    if (amount>0) {
                        const auto direction=std::copysign(1.f,originalNormal.Z);
                        const auto skin=bodySurface->ShoulderSurface(q,q.Z*direction-.010f,direction);
                        q.Z=std::lerp(q.Z,direction*std::max(q.Z*direction,skin+.011f),amount);
                    }
                }
                if (!tailoredTop) { q=FitClearance(q,bodyMesh,posedBody,*bodySurface,clearance); }
                if (tailoredTop && !shortTop && p.Y>top->Shoulder-.054f && q.Y<shoulder.Y+.080f) {
                    const float radius=std::abs(q.X);
                    const auto atShoulder=Smooth(.63f*shoulder.X,.96f*shoulder.X,radius)*
                                          (1-Smooth(shoulder.X+.095f,shoulder.X+.155f,radius));
                    const auto crest=Smooth(.05f,.48f,originalNormal.Y)*Smooth(top->Shoulder-.054f,top->Shoulder+.065f,p.Y);
                    if (atShoulder*crest>0) {
                        // In the crease near the armhole the nearest skin can be
                        // in front or behind it. Keep the upper panel above the deltoid.
                        const auto skin=bodySurface->UpperSurface(q,shoulder.Y-.095f,shoulder.Y+.096f);
                        q.Y=std::lerp(q.Y,std::max(q.Y,skin+.027f),atShoulder*crest);
                    }
                }
            }
            q=AddVector(AddVector(center,userOffset),userRotation.TransformPoint(SubtractVector(q,center)));
            if (heeled) {
                heelLift=std::max(heelLift,-q.Y);
                q=fromHeel.TransformPoint(q);
                n=Unit(fromHeel.NormalMatrix().TransformPoint(n));
            }
            GarmentRenderAttachment attachment{};
            if (heeled) {
                v.Joints={footJoint,0,0,0};
                v.Weights={1,0,0,0};
            } else {
                attachment=surface.Nearest(q,panel,mismatch);
                const auto root=3*attachment.Triangle;
                const std::array corners{pattern.Indices[root],pattern.Indices[root+1],pattern.Indices[root+2]};
                CopyWeights(v,pattern,corners,attachment.Weights);
            }
            if (loweredBind) {
                // Undo the fitting pose with the same skin weights used to replay it. This
                // preserves the sleeve wrinkles across simulation triangle boundaries.
                const auto inverse=BlendSkinMatrix(v,palette).InverseAffine();
                q=inverse.TransformPoint(q);
                n=Unit(inverse.NormalMatrix().TransformPoint(n));
            }
            v.Position={q.X,q.Y,q.Z};
            v.Normal={n.X,n.Y,n.Z};
            v.Tangent={1,0,0,0}; // The imported normal map follows the unchanged UVs.
            result.Vertices.push_back(v);
            if (simulation) { simulation->Attachments.push_back(attachment); }
        }
        const bool reverse=mirroredSource!=(flip<0);
        for (std::size_t i=0;i<original.Indices.size();i+=3) {
            if (catalogFile && CoversOpening(spec.Style,sourcePoints,std::span<const std::uint32_t,3>{original.Indices.data()+i,3})) {
                continue;
            }
            result.Indices.insert(result.Indices.end(),{first+original.Indices[i],first+original.Indices[i+(reverse?2:1)],
                                      first+original.Indices[i+(reverse?1:2)]});
        }
    };
    if (footwear) { fitPiece(1); fitPiece(-1); }
    else { fitPiece(0); }
    if (!stitched.empty()) {
        RelaxFabric(result,stitched);
        FinishGarmentMesh(result);
    }
    return result;
}

} // namespace detail
} // namespace lv
