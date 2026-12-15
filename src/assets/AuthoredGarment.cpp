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

std::vector<Mat4> FittingPalette(const GarmentFigure& f,const ModelAsset& body,bool heels=false) {
    auto pose=f.Pose;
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

    float FrontSurface(Vec3 point,float low,float high) const {
        QueryProjection(0,point,low,high,&Vec3::X,&Vec3::Y,&Vec3::Z,1);
        return low;
    }

    float BackSurface(Vec3 point,float low,float high) const {
        float result=-high;
        QueryProjection(0,point,result,-low,&Vec3::X,&Vec3::Y,&Vec3::Z,-1);
        return -result;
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

// Allow the flat triangles between fitted corners to span curved thighs
// even when simulation is disabled.
constexpr float LowerClearance(float size,bool close=false) {
    // Grading down pulls wider triangles across a curved surface. Leave
    // an extra millimetre at their corners to clear the skin between them.
    return (close ? .003f : .0055f)+.001f*std::clamp(-size,0.f,1.f);
}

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

void CopyWeights(Vertex& v,const MeshData& pattern,std::array<std::uint32_t,3> corners,std::array<float,3> blend,
                 std::uint16_t trimJoint=0,float trimWeight=0) {
    std::array<float,MaxSkinJoints> weights{};
    for (std::size_t i=0;i<corners.size();++i) {
        const auto& source=pattern.Vertices[corners[i]];
        for (std::size_t j=0;j<source.Weights.size();++j) {
            weights[source.Joints[j]]+=source.Weights[j]*blend[i]*(1-trimWeight);
        }
    }
    weights[trimJoint]+=trimWeight;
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


struct FitAxis {
    float SourceCenter, TargetCenter, Scale;
    float Map(float value) const { return TargetCenter+(value-SourceCenter)*Scale; }
};

float Smooth(float low,float high,float value) {
    const auto t=std::clamp((value-low)/(high-low),0.f,1.f);
    return t*t*(3-2*t);
}

struct CollarFit {
    FitAxis Width, Height, Depth;
    float Low,High,HalfWidth;
    float Front,FrontAllowance,SourceHalfDepth;

    float Weight(Vec3 p) const {
        const float lateral=std::abs(p.X-Width.SourceCenter)/HalfWidth;
        return Smooth(Low,High,p.Y)*(1-Smooth(.95f,1.56f,lateral));
    }

    Vec3 Map(Vec3 p,float stature) const {
        auto depth=Depth.Map(p.Z);
        if (depth>Front) {
            // Fit the forward fold beyond the measured neckline. Compress
            // its reach smoothly so the lining and outer face retain their order.
            const auto extension=depth-Front;
            depth=Front+extension/(1+extension/FrontAllowance);
        }
        Vec3 fitted{Width.Map(p.X),Height.Map(p.Y),depth};
        const float follows=Smooth(Depth.SourceCenter,Depth.SourceCenter+.55f*SourceHalfDepth,p.Z);
        if (follows>0) {
            // Roll the front fold down onto the chest from its neckline.
            // Rotate the facing and shell together to retain the fold.
            const float pivotY=Height.TargetCenter-.012f*stature;
            const float y=fitted.Y-pivotY,z=depth-Depth.TargetCenter;
            const float angle=.36f*follows;
            const float c=std::cos(angle),s=std::sin(angle);
            fitted.Y=pivotY+c*y-s*z;
            fitted.Z=Depth.TargetCenter+s*y+c*z;
        }
        return fitted;
    }
};

struct TopFit {
    float Hem, Shoulder, SleeveX, SleeveY, BodyRadius, ArmEnd, Underarm;
    bool DroppedSleeve=false;

    float SleeveSeam(float y) const {
        if (DroppedSleeve) { return 1.038f*BodyRadius+.12f*std::max(0.f,Underarm-y); }
        return BodyRadius+std::max(0.f,Shoulder-y)*(ArmEnd>.5f ? .051f : .019f);
    }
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
};

Bounds CrossSection(const MeshData& mesh,std::span<const Vec3> points,float y,int side,float inner=0);

struct SourceSleeves {
    std::array<Bounds,25> Sections;
    float First,Last;

    SourceSleeves(const MeshData& mesh,std::span<const Vec3> points,const TopFit& cut)
        : First(cut.SleeveY+.015f),Last(cut.Shoulder-.035f) {
        for (std::size_t i=0;i<Sections.size();++i) {
            const auto y=std::lerp(First,Last,static_cast<float>(i)/(Sections.size()-1));
            Sections[i]=CrossSection(mesh,points,y,1,cut.SleeveSeam(y));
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

TopFit MeasureTop(const MeshData& mesh,std::span<const Vec3> points,const Bounds& box,bool shortSleeves) {
    // Intersect the lower torso with a horizontal ray. A separate lowered sleeve
    // can be wider than the chest at this height, so take the first side wall.
    const float half=box.Max.X;
    const float y=std::lerp(box.Min.Y,box.Max.Y,.22f);
    const auto slice=CrossSection(mesh,points,y,0);
    const float z=(slice.Min.Z+slice.Max.Z)*.5f;
    float radius=half;
    for (std::size_t i=0;i<mesh.Indices.size();i+=3) {
        const auto a=points[mesh.Indices[i]],b=points[mesh.Indices[i+1]],c=points[mesh.Indices[i+2]];
        const auto u=SubtractVector(b,a),v=SubtractVector(c,a);
        const float det=u.Y*v.Z-u.Z*v.Y;
        if (std::abs(det)<1e-9f) { continue; }
        const float s=((y-a.Y)*v.Z-(z-a.Z)*v.Y)/det,t=(u.Y*(z-a.Z)-u.Z*(y-a.Y))/det;
        if (s<0 || t<0 || s+t>1) { continue; }
        const float x=a.X+s*u.X+t*v.X;
        if (x>.18f*half) { radius=std::min(radius,x); }
    }
    radius=std::clamp(radius,.30f*half,.85f*half);
    float hem=box.Max.Y,cuff=box.Max.Y,shoulder=box.Min.Y;
    for (const auto p:points) {
        if (p.Y<box.Min.Y) { continue; }
        const auto x=std::abs(p.X);
        if (x<.8f*radius) { hem=std::min(hem,p.Y); }
        if (x>std::lerp(radius,half,.18f)) { cuff=std::min(cuff,p.Y); }
        if (std::abs(x-radius)<.12f*radius) { shoulder=std::max(shoulder,p.Y); }
    }
    shoulder=std::clamp(shoulder,.3f,.92f);
    hem=std::min(hem,shoulder-.2f);
    cuff=std::min(cuff,shoulder-.16f);
    const auto end=CrossSection(mesh,points,cuff+.08f,1,radius);
    const float cuffX=end.Max.X>end.Min.X ? .5f*(end.Min.X+end.Max.X) : half;
    const auto underarm=std::clamp(shortSleeves ? cuff+.08f : std::lerp(cuff,shoulder,.58f),hem+.08f,shoulder-.06f);
    return {hem,shoulder,cuffX,cuff,radius,shortSleeves ? .30f : .94f,underarm};
}

Vec3 FitTop(Vec3 p,const Bounds& source,const Bounds& target,const GarmentFigure& figure,const TopFit& cut,float scale,
            const SourceSleeves& sourceSleeves,const SleeveClearance* targetSleeves,float& sleeveShare) {
    const float side=p.X<0 ? -1.f : 1.f;
    const float u=std::abs(p.X);
    const auto shoulder=figure.Joint(side>0 ? "UpperArm.L" : "UpperArm.R");
    const auto palm=figure.Joint(side>0 ? "Palm.L" : "Palm.R");
    const auto neck=figure.Joint("Neck");
    const float half=(target.Max.X-target.Min.X)*.5f;
    // The target already contains the independently graded sleeve. Limiting it
    // again to the M cuff would erase length changes on larger catalogue sizes.
    const float sleeveSpan=std::min(std::abs(palm.X-shoulder.X)*1.035f,half-std::abs(shoulder.X));
    const float neckY=neck.Y+.025f;
    const float shoulderY=shoulder.Y+.021f;
    const float hem=target.Min.Y;
    float torsoY=p.Y<cut.Shoulder ? std::lerp(hem,shoulderY,(p.Y-cut.Hem)/(cut.Shoulder-cut.Hem)) :
        std::lerp(shoulderY,neckY,(p.Y-cut.Shoulder)/(source.Max.Y-cut.Shoulder));
    const float atSide=Smooth(cut.BodyRadius-.15f,cut.BodyRadius+.012f,u);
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

    const float rootX=cut.BodyRadius+(cut.ArmEnd>.5f ? .091f : .024f);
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
    const float seam=cut.SleeveSeam(p.Y);
    const auto blend=cut.DroppedSleeve ? std::lerp(.012f,.145f,Smooth(cut.Underarm-.03f,cut.Underarm+.5f,p.Y)) : .074f;
    const float arm=Smooth(seam-blend+.006f,seam+blend+.006f,u)*(1-Smooth(cut.Shoulder+.21f,cut.Shoulder+.33f,p.Y));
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

    Vec3 Map(Vec3 p,float& aboveBed) const {
        const float t=Along(p.Z);
        const float sample=t*(Insole.size()-1);
        const auto i=std::min(static_cast<std::size_t>(sample),Insole.size()-2);
        const auto bed=std::lerp(Insole[i].Height,Insole[i+1].Height,sample-i);
        aboveBed=p.Y-bed;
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

Vec3 FitLower(Vec3 p,const LowerProfile& profile,float scale,bool splitLegs,bool foldedCuff=false) {
    const auto& src=profile.SourceBounds;
    const auto& dst=profile.TargetBounds;
    const float t=(p.Y-src.Min.Y)/(src.Max.Y-src.Min.Y);
    // Give the leg its extra length above the turned cuff. Stretching the
    // original facing uniformly turns the short fold into a broad white band.
    const auto leg=p.Y<profile.SourceFork ? std::max(0.f,(p.Y-src.Min.Y)/(profile.SourceFork-src.Min.Y)) : 1.f;
    const float y=p.Y<profile.SourceFork ?
        std::lerp(dst.Min.Y,profile.TargetFork,foldedCuff ? leg*(.12f+.88f*leg*std::sqrt(leg)) : leg) :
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
    const auto limb=map(p.X<0 ? 0 : 2);
    const float branch=1-Smooth(profile.SourceFork-.18f,profile.SourceFork+.04f,p.Y);
    const auto forkBlend=std::lerp(Smooth(0,.065f,std::abs(p.X)),1.f,
                                  1-Smooth(profile.SourceFork-.18f,profile.SourceFork-.045f,p.Y));
    return {std::lerp(torso.X,limb.X,branch*forkBlend),height,
            std::lerp(torso.Z,limb.Z,branch*forkBlend)};
}

// Some static preview meshes seal the openings with recessed faces. Find the
// faces on the opening axis and follow their connected caps across UV seams.
// A hollow opening has no hit in its end band and keeps its original triangles.
std::vector<bool> OpeningFaces(const MeshData& mesh,std::span<const Vec3> points,Bounds box,
                               const TopFit* top,GarmentStyle style,float fork,bool mirrored) {
    const auto count=mesh.Indices.size()/3;
    std::vector<bool> removed(count);
    if (!top && GetGarmentRegion(style)!=GarmentRegion::LowerBody && style!=GarmentStyle::Sneaker) { return removed; }
    std::map<std::array<float,3>,std::size_t> groups;
    std::vector<std::size_t> group;
    for (const auto p:points) {
        group.push_back(groups.try_emplace({p.X,p.Y,p.Z},groups.size()).first->second);
    }
    std::vector<std::vector<std::size_t>> incident(groups.size());
    std::vector<Vec3> normals(count),centers(count);
    for (std::size_t i=0;i<count;++i) {
        const auto a=points[mesh.Indices[3*i]],b=points[mesh.Indices[3*i+1]],c=points[mesh.Indices[3*i+2]];
        centers[i]=ScaleVector(AddVector(AddVector(a,b),c),1.f/3);
        normals[i]=ScaleVector(Unit(CrossVector(SubtractVector(b,a),SubtractVector(c,a))),mirrored ? -1.f : 1.f);
        for (unsigned j=0;j<3;++j) { incident[group[mesh.Indices[3*i+j]]].push_back(i); }
    }
    const auto open=[&](float x,float z,float radiusX,float radiusZ,float low,float high,int direction) {
        std::vector<std::size_t> pending;
        for (std::size_t i=0;i<count;++i) {
            if (removed[i] || normals[i].Y*direction<.40f) { continue; }
            const auto a=points[mesh.Indices[3*i]],b=points[mesh.Indices[3*i+1]],c=points[mesh.Indices[3*i+2]];
            const auto u=SubtractVector(b,a),v=SubtractVector(c,a);
            const float det=u.X*v.Z-u.Z*v.X;
            if (std::abs(det)<1e-12f) { continue; }
            const float s=((x-a.X)*v.Z-(z-a.Z)*v.X)/det,t=(u.X*(z-a.Z)-u.Z*(x-a.X))/det;
            if (s<0 || t<0 || s+t>1) { continue; }
            const float y=a.Y+u.Y*s+v.Y*t;
            if (y>=low && y<=high) {
                pending.push_back(i);
                removed[i]=true;
            }
        }
        while (!pending.empty()) {
            const auto face=pending.back();
            pending.pop_back();
            for (unsigned corner=0;corner<3;++corner) {
                for (const auto next:incident[group[mesh.Indices[3*face+corner]]]) {
                    const auto p=centers[next];
                    if (removed[next] || p.Y<low || p.Y>high || std::abs(p.X-x)>radiusX || std::abs(p.Z-z)>radiusZ ||
                        normals[next].Y*direction<.40f || DotVector(normals[face],normals[next])<.73f) { continue; }
                    removed[next]=true;
                    pending.push_back(next);
                }
            }
        }
    };
    const float dx=box.Max.X-box.Min.X,dy=box.Max.Y-box.Min.Y,dz=box.Max.Z-box.Min.Z;
    if (top) {
        const auto neck=CrossSection(mesh,points,.94f,0);
        const float neckZ=(neck.Min.Z+neck.Max.Z)*.5f;
        open(0,neckZ,.5f*top->BodyRadius,.37f*dz,top->Shoulder-.35f,box.Max.Y,1);
        if (style==GarmentStyle::Dress) {
            open(0,0,dx,dz,box.Min.Y,box.Min.Y+.045f*dy,-1);
        } else {
            open(0,0,top->BodyRadius*1.15f,dz,top->Hem-.04f,top->Hem+.38f,-1);
        }
        for (int side:{-1,1}) {
            const auto cuff=CrossSection(mesh,points,top->SleeveY+.10f,side,top->BodyRadius);
            if (cuff.Min.X<cuff.Max.X) {
                open((cuff.Min.X+cuff.Max.X)*.5f,(cuff.Min.Z+cuff.Max.Z)*.5f,
                     .26f*dx,.5f*dz,top->SleeveY-.02f,top->SleeveY+.35f,-1);
            }
        }
    } else if (style==GarmentStyle::Sneaker) {
        const auto collar=CrossSection(mesh,points,std::lerp(box.Min.Y,box.Max.Y,.85f),0);
        if (collar.Min.X<collar.Max.X) {
            open((collar.Min.X+collar.Max.X)*.5f,(collar.Min.Z+collar.Max.Z)*.5f,.4f*dx,.25f*dz,
                 box.Min.Y+.54f*dy,box.Max.Y,1);
        }
        // An inset display insole can turn up and close the throat under
        // the tongue. Require intact outer walls on both axes so folds
        // on the outside of a tall shaft cannot be mistaken for lining.
        const PatternSurface shell(mesh,points);
        for (std::size_t i=0;i<count;++i) {
            const auto p=centers[i];
            if (removed[i] || p.Y>box.Min.Y+.70f*dy || p.Z>box.Min.Z+.65f*dz ||
                (normals[i].Y<0 && normals[i].Z>-.65f) || normals[i].Z>.1f) { continue; }
            const auto below=shell.LowerSurface(p,box.Min.Y,p.Y);
            const auto above=shell.UpperSurface(p,p.Y,box.Max.Y);
            if (p.Y-below<=.05f*dy || above-p.Y<=.10f*dy) { continue; }
            const auto right=shell.FootSide(p,p.X,box.Max.X,1);
            const auto left=-shell.FootSide(p,-p.X,-box.Min.X,-1);
            if (right-p.X>.06f*dx && p.X-left>.06f*dx) { removed[i]=true; }
        }
    } else {
        open(0,0,dx,dz,.40f,box.Max.Y,1);
        if (style==GarmentStyle::PleatedSkirt) {
            open(0,0,dx,dz,.40f,box.Max.Y,-1);
            open(0,0,dx,dz,box.Min.Y,-.52f,-1);
        }
        else {
            for (int side:{-1,1}) {
                const auto end=Measure(points,side);
                const float height=end.Max.Y-end.Min.Y;
                if (height<=0) { continue; }
                const auto section=CrossSection(mesh,points,end.Min.Y+.025f*height,side);
                const auto [lo,hi]=section;
                if (hi.X<=lo.X || hi.Z<=lo.Z) { continue; }
                const auto center=ScaleVector(AddVector(lo,hi),.5f);
                const float rx=.57f*(hi.X-lo.X),rz=.57f*(hi.Z-lo.Z);
                // A shortened leg can have a recessed display cap behind the turned cuff.
                const float capBand=style==GarmentStyle::GymShorts ? .15f : .018f;
                const float ceiling=std::min(fork-.015f,end.Min.Y+capBand*height);
                // UV seams and decimation can leave a display cap in several islands.
                // Seed the flood from multiple points across the opening.
                for (const float x:{-.45f,0.f,.45f}) {
                    for (const float z:{-.45f,0.f,.45f}) {
                        open(center.X+x*rx,center.Z+z*rz,rx*(1+std::abs(x)),rz*(1+std::abs(z)),
                             end.Min.Y,ceiling,-1);
                    }
                }
                if (style==GarmentStyle::GymShorts) {
                    open(side*.26f*dx,0,.24f*dx,dz,box.Min.Y,fork-.015f,-1);
                }
            }
        }
    }
    return removed;
}

void RelaxFabric(MeshData& mesh,std::span<const std::uint32_t> seams,std::span<const float> trim,
                 std::span<const float> panelWeights) {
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
    // Preserve open edges. After a short seam relaxation, only the dropped
    // shoulder and torso need wider neighbourhoods across the stretched folds.
    for (int pass=0;pass<(panelWeights.empty() ? 2 : 11);++pass) {
        std::vector<Vec3> neighbor(mesh.Vertices.size());
        std::vector<float> weight(mesh.Vertices.size());
        for (const auto& [edge,count]:edges) {
            const auto [a,b]=edge;
            if (count>2) { continue; }
            const auto left=Point(mesh.Vertices[a]),right=Point(mesh.Vertices[b]);
            const auto delta=SubtractVector(left,right);
            const auto distance=std::sqrt(DotVector(delta,delta));
            if (distance>(pass<2 ? .036f : .12f)) { continue; }
            const auto w=pass<2 ? 1/std::max(.003f,distance) : 1.f;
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
            const float mobility=pass>=2 ? panelWeights[i] : trim.empty() ? 1.f : 1-trim[i];
            displacement[i]=ScaleVector(delta,mobility*std::min(pass<2 ? .40f : .60f,
                                                      (pass<2 ? .0019f : .006f)/std::max(length,1e-6f)));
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
MeshData FitSewnPattern(const GarmentSpec& spec,const GarmentPattern& pattern,GarmentSimulationMesh* simulation,
                        const GarmentFigure& figure) {
    const auto& fitted=pattern.Mesh;
    const auto referenceBody=MakeHumanModel(HumanPreset::Male);
    GarmentSpec referenceSpec=spec;
    referenceSpec.Fit={};
    referenceSpec.Fit.FollowBody=false;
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
    std::vector<bool> anchored(fitted.Vertices.size());
    for (const auto index:pattern.ChestAnchors) { anchored[index]=true; }
    for (auto& v:render.Vertices) {
        const auto p=part.Transform.TransformPoint(Point(v));
        auto hit=surface.Nearest(p);
        const auto first=3*hit.Triangle;
        const auto a=fitted.Indices[first], b=fitted.Indices[first+1], c=fitted.Indices[first+2];
        auto q=BlendPoint(Point(fitted.Vertices[a]),Point(fitted.Vertices[b]),Point(fitted.Vertices[c]),hit.Weights);
        const auto detail=SubtractVector(p,BlendPoint(points[a],points[b],points[c],hit.Weights));
        q=AddVector(q,detail);
        q=AddVector(AddVector(center,offset),rotation.TransformPoint(ScaleVector(SubtractVector(q,center),spec.SourceScale)));
        v.Position={q.X,q.Y,q.Z};
        CopyWeights(v,fitted,{a,b,c},hit.Weights);
        hit.SkinFollow=(anchored[a] ? hit.Weights[0] : 0.f)+(anchored[b] ? hit.Weights[1] : 0.f)+
                       (anchored[c] ? hit.Weights[2] : 0.f);
        if (simulation) { simulation->Attachments.push_back(hit); }
    }
    if (spec.Fit.FollowBody && GetGarmentRegion(spec.Style)==GarmentRegion::LowerBody) {
        ClearLowerPanels(render,figure.BodyMesh,spec.Fit.Size);
    }
    FinishGarmentMesh(render,true);
    return render;
}

} // namespace

void ClearLowerPanels(MeshData& mesh,const MeshData& body,float size) {
    std::vector<Vec3> points;
    points.reserve(body.Vertices.size());
    for (const auto& v:body.Vertices) { points.push_back(Point(v)); }
    const PatternSurface skin(body,points);
    for (auto& v:mesh.Vertices) {
        const auto q=FitClearance(Point(v),body,points,skin,LowerClearance(size));
        v.Position={q.X,q.Y,q.Z};
    }
}

void FitCloseFabric(MeshData& mesh,const MeshData& body,float gap) {
    std::vector<Vec3> points;
    points.reserve(body.Vertices.size());
    for (const auto& v:body.Vertices) { points.push_back(Point(v)); }
    const PatternSurface skin(body,points);
    for (auto& v:mesh.Vertices) {
        const auto p=Point(v);
        const auto hit=skin.Nearest(p);
        const auto start=3*hit.Triangle;
        const auto a=points[body.Indices[start]],b=points[body.Indices[start+1]],c=points[body.Indices[start+2]];
        const auto anchor=BlendPoint(a,b,c,hit.Weights);
        const auto normal=Unit(CrossVector(SubtractVector(b,a),SubtractVector(c,a)));
        const auto offset=SubtractVector(p,anchor);
        const auto distance=std::sqrt(DotVector(offset,offset));
        // Keep a small part of the cut so adjacent folds and trim retain
        // distinct positions even where they share the same closest point.
        const auto outward=DotVector(offset,normal)>0 ? Unit(offset) : normal;
        const auto q=AddVector(anchor,ScaleVector(outward,gap+.08f*distance));
        v.Position={q.X,q.Y,q.Z};
    }
}

SkirtCut MeasureSkirt(const ModelAsset& source,float waistWidth,SkirtCut fallback) {
    const auto& part=source.Parts.front();
    const auto& mesh=source.Meshes[part.MeshIndex].Primitives.front().Geometry;
    ValidateMesh(mesh);
    std::vector<Vec3> points;
    points.reserve(mesh.Vertices.size());
    for (const auto& v:mesh.Vertices) { points.push_back(part.Transform.TransformPoint(Point(v))); }
    const auto box=Measure(points);
    // The upper panel is less sensitive to a rolled waistband than the end
    // plane. Measure the hem separately so a straight cut keeps its silhouette.
    const auto width=[&](float t) {
        const auto slice=CrossSection(mesh,points,std::lerp(box.Min.Y,box.Max.Y,t),0);
        return slice.Max.X-slice.Min.X;
    };
    const float upper=width(.76f),hem=width(.10f);
    if (upper<=1e-6f || hem<=1e-6f) { return fallback; }
    return {waistWidth*(box.Max.Y-box.Min.Y)/upper,std::clamp((hem/upper-1)*3,.15f,1.f)};
}

float DressWaist(const MeshData& mesh,std::span<const Vec3> points,const Bounds& box) {
    // A dress cut has a single continuous skirt below the narrowest torso section.
    float waist=std::lerp(box.Min.Y,box.Max.Y,.58f);
    float narrowest=std::numeric_limits<float>::max();
    for (int i=0;i<=24;++i) {
        const float y=std::lerp(box.Min.Y,box.Max.Y,std::lerp(.37f,.69f,i/24.f));
        const auto [lo,hi]=CrossSection(mesh,points,y,0);
        const float width=hi.X-lo.X;
        if (width>0 && width<narrowest) { narrowest=width; waist=y; }
    }
    return waist;
}

float DressSkirtRatio(const ModelAsset& source) {
    const auto& part=source.Parts.front();
    const auto& mesh=source.Meshes[part.MeshIndex].Primitives.front().Geometry;
    std::vector<Vec3> points;
    points.reserve(mesh.Vertices.size());
    for (const auto& v:mesh.Vertices) { points.push_back(part.Transform.TransformPoint(Point(v))); }
    const auto box=Measure(points);
    const float waist=DressWaist(mesh,points,box);
    return (waist-box.Min.Y)/std::max(.0001f,box.Max.Y-waist);
}

MeshData FitAuthoredGarment(const GarmentSpec& spec,const GarmentFigure& figure,const ModelAsset& body,
                            const GarmentPattern& garmentPattern,GarmentSimulationMesh* simulation) {
    const auto& pattern=garmentPattern.Mesh;
    const auto& source=*spec.Source;
    const auto& part=source.Parts.front();
    const auto& original=source.Meshes[part.MeshIndex].Primitives.front().Geometry;
    ValidateMesh(original);
    if (source.Meshes[part.MeshIndex].Name==std::string("Minvex sewn ")+GarmentName(spec.Style)) {
        return FitSewnPattern(spec,garmentPattern,simulation,figure);
    }
    const auto region=GetGarmentRegion(spec.Style);
    const auto grade=GradePattern(spec);
    const bool close=spec.Fit.Fabric==GarmentFabric::BodyHugging;
    const bool dress=spec.Style==GarmentStyle::Dress,cloak=spec.Style==GarmentStyle::HoodedCloak;
    const bool upper=region==GarmentRegion::UpperBody && !cloak, footwear=region==GarmentRegion::Footwear;
    const auto transform=part.Transform;
    const bool shortTop=dress || spec.Style==GarmentStyle::FittedTee || spec.Style==GarmentStyle::CrewNeckTee;
    const auto palette=FittingPalette(figure,body);
    const bool heeled=spec.Style==GarmentStyle::HighHeel;
    const auto heelPalette=heeled ? FittingPalette(figure,body,true) : std::vector<Mat4>{};
    const auto sourceNormal=transform.NormalMatrix();
    const bool mirroredSource=transform.LinearDeterminant()<0;
    std::vector<Vec3> posed, sourcePoints;
    posed.reserve(pattern.Vertices.size());
    sourcePoints.reserve(original.Vertices.size());
    for(const auto& v:pattern.Vertices) { posed.push_back(Point(v)); }
    for(const auto& v:original.Vertices) { sourcePoints.push_back(transform.TransformPoint(Point(v))); }
    auto sourceBox=Measure(sourcePoints);
    if (IsFabricGarment(spec.Style)) {
        // Work in a centred, two-unit-high cut. Section and seam measurements
        // then agree for centimetre, metre and normalised preview meshes.
        const auto center=ScaleVector(AddVector(sourceBox.Min,sourceBox.Max),.5f);
        const float height=sourceBox.Max.Y-sourceBox.Min.Y;
        if (height<=1e-7f || sourceBox.Max.X<=sourceBox.Min.X) {
            throw std::invalid_argument("A fabric pattern needs an upright source with width and height.");
        }
        for (auto& p:sourcePoints) { p=ScaleVector(SubtractVector(p,center),2/height); }
        sourceBox=Measure(sourcePoints);
    }
    const auto full=Measure(posed);
    auto sourceTop=sourceBox,targetTop=full;
    std::optional<LowerProfile> continuousCut;
    if (dress) {
        sourceTop.Min.Y=DressWaist(original,sourcePoints,sourceBox);
        targetTop.Min.Y=garmentPattern.PanelJoinY;
        const auto [waistLow,waistHigh]=CrossSection(original,sourcePoints,sourceTop.Min.Y,0);
        const auto [skirtLow,skirtHigh]=CrossSection(original,sourcePoints,std::lerp(sourceBox.Min.Y,sourceTop.Min.Y,.25f),0);
        const auto [torsoLow,torsoHigh]=CrossSection(original,sourcePoints,std::lerp(sourceTop.Min.Y,sourceBox.Max.Y,.5f),0);
        const float waistWidth=waistHigh.X-waistLow.X;
        if (waistWidth<=0 || skirtHigh.X-skirtLow.X<.8f*waistWidth || torsoHigh.X-torsoLow.X<.95f*waistWidth) {
            throw std::invalid_argument("Dress pattern needs a torso above a continuous skirt and a visible waist.");
        }
        continuousCut.emplace(original,pattern,sourcePoints,posed,sourceBox,full,sourceTop.Min.Y,targetTop.Min.Y);
    } else if (cloak) {
        // The neckline sits near the transition from the flared mantle to the hood.
        float collar=std::lerp(sourceBox.Min.Y,sourceBox.Max.Y,.80f);
        float best=0;
        for (int i=0;i<=12;++i) {
            const float y=std::lerp(sourceBox.Min.Y,sourceBox.Max.Y,std::lerp(.70f,.88f,i/12.f));
            const auto [lo,hi]=CrossSection(original,sourcePoints,y-.035f,0);
            const auto [a,b]=CrossSection(original,sourcePoints,y+.035f,0);
            const float narrowing=(hi.X-lo.X)-(b.X-a.X);
            if (b.X>a.X && hi.X>lo.X && narrowing>best) { best=narrowing; collar=y; }
        }
        if (best<.025f*(sourceBox.Max.X-sourceBox.Min.X)) {
            throw std::invalid_argument("Hooded cloak pattern needs a narrower hood above a continuous mantle.");
        }
        continuousCut.emplace(original,pattern,sourcePoints,posed,sourceBox,full,collar,garmentPattern.PanelJoinY);
    }
    const auto chestY=upper ? figure.Joint("Chest").Y : 0.f;
    std::optional<TopFit> top;
    std::optional<SourceSleeves> sourceSleeves;
    std::optional<SleeveClearance> sleeves;
    std::optional<CollarFit> collarFit;
    std::uint16_t chestPaletteIndex=0;
    Vec3 shoulder;
    if (upper) {
        top=MeasureTop(original,sourcePoints,sourceTop,shortTop);
        if (grade.Sweatshirt) {
            // The drop sleeve on the catalogue crewneck separates from the body
            // about a third of the way up the original, lowered sleeve.
            top->DroppedSleeve=true;
            top->Underarm=std::lerp(top->SleeveY,top->Shoulder,.35f);
        }
        if (dress) { top->Hem=sourceTop.Min.Y; }
        shoulder=figure.Joint("UpperArm.L");
        sourceSleeves.emplace(original,sourcePoints,*top);
        const float last=std::min(full.Max.X,figure.Joint("Palm.L").X);
        if (spec.Fit.FollowBody && last>shoulder.X+.037f) { sleeves.emplace(figure,shoulder.X+.027f,last); }
        if (spec.Fit.FollowBody && !dress && (spec.Style!=GarmentStyle::Hoodie || grade.Sweatshirt)) {
            const float span=sourceTop.Max.Y-sourceTop.Min.Y;
            const float rimY=sourceTop.Max.Y-.029f*span;
            const auto [lo,hi]=CrossSection(original,sourcePoints,rimY,0);
            const float halfWidth=.5f*(hi.X-lo.X),halfDepth=.5f*(hi.Z-lo.Z);
            // A narrower, raised section identifies a neckline independently
            // of asset scale. Fit the layers together in this local frame.
            if (halfWidth>.08f*top->BodyRadius && halfWidth<.72f*top->BodyRadius && halfDepth>.025f*span &&
                sourceTop.Max.Y-top->Shoulder>.055f*span) {
                const auto neck=figure.Joint("Neck");
                const float targetY=neck.Y+(grade.Sweatshirt ? .012f : .030f)*figure.Height/1.78f;
                const auto section=figure.Section(targetY);
                const float width=grade.Width;
                const float useScale=spec.SourceScale*std::max(1.f,width);
                const float depth=useScale*(section.Depth+.008f);
                collarFit=CollarFit{
                    {(.5f*(lo.X+hi.X)),section.X,useScale*(section.Width+.008f)/halfWidth},
                    {rimY,targetY,useScale*.24f*figure.Height/span},
                    {(.5f*(lo.Z+hi.Z)),section.Z,depth/halfDepth},
                    sourceTop.Max.Y-.21f*span,sourceTop.Max.Y-.078f*span,halfWidth,
                    section.Z+depth,.21f*depth,halfDepth};
                const auto& joints=body.Skins.front().Joints;
                chestPaletteIndex=static_cast<std::uint16_t>(
                    std::ranges::find(joints,FindSkeletonJoint(body.Skeleton,"Chest"))-joints.begin());
            }
        }
    }
    std::optional<LowerProfile> lower;
    if (region==GarmentRegion::LowerBody) {
        const float middle=(full.Min.Y+full.Max.Y)*.5f;
        const float fork=garmentPattern.PanelJoinY;
        float srcFork=sourceBox.Max.Y;
        for (std::size_t i=0;i<original.Indices.size();i+=3) {
            for (unsigned j=0;j<3;++j) {
                const auto a=sourcePoints[original.Indices[i+j]],b=sourcePoints[original.Indices[i+(j+1)%3]];
                if ((a.X<0)!=(b.X<0)) { srcFork=std::min(srcFork,std::lerp(a.Y,b.Y,-a.X/(b.X-a.X))); }
            }
        }
        srcFork=spec.Style==GarmentStyle::PleatedSkirt ? 0.f : std::clamp(srcFork,-.90f,.90f);
        lower.emplace(original,pattern,sourcePoints,posed,sourceBox,full,srcFork,
                      spec.Style==GarmentStyle::PleatedSkirt ? middle : fork);
    }
    const auto openings=OpeningFaces(original,sourcePoints,sourceBox,top ? &*top : nullptr,spec.Style,
                                     lower ? lower->SourceFork : 0.f,mirroredSource);
    // Keep the inner seams bound to their own leg even when the two
    // trouser panels are closer together than the depth of a fold.
    const bool splitLegs=spec.Style==GarmentStyle::GymShorts || spec.Style==GarmentStyle::WideLegJeans;
    std::vector<std::int8_t> panels;
    if (upper) {
        panels.resize(pattern.Vertices.size());
        for (const auto& sleeve:garmentPattern.Sleeves) { panels[sleeve.Index]=static_cast<std::int8_t>(sleeve.Side); }
    } else if (splitLegs) {
        panels=garmentPattern.TrouserLegs;
        panels.resize(pattern.Vertices.size());
    }
    const PatternSurface surface(pattern,posed,panels);
    const auto& bodyMesh=body.Meshes[body.Parts.front().MeshIndex].Primitives.front().Geometry;
    std::vector<Vec3> posedBody;
    std::optional<PatternSurface> bodySurface;
    std::optional<PatternSurface> heelSurface,shoeSurface;
    if (spec.Fit.FollowBody && (IsFabricGarment(spec.Style) || spec.Style==GarmentStyle::Sneaker)) {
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
    const float clearance=upper || footwear ? .006f : lower ? LowerClearance(spec.Fit.Size,close) : .003f;
    const Vec3 userOffset{spec.OffsetMeters[0],spec.OffsetMeters[1],spec.OffsetMeters[2]};
    constexpr float degrees=std::numbers::pi_v<float>/180;
    const auto rz=spec.RotationDegrees[2]*degrees*.5f;
    const auto userRotation=Mat4::Rotation({0,0,std::sin(rz),std::cos(rz)})*
        Mat4::RotationY(spec.RotationDegrees[1]*degrees)*Mat4::RotationX(spec.RotationDegrees[0]*degrees);

    MeshData result;
    std::vector<std::uint32_t> stitched;
    std::vector<float> trim;
    result.Vertices.reserve(original.Vertices.size()*(footwear ? 2 : 1));
    result.Indices.reserve(original.Indices.size()*(footwear ? 2 : 1));
    const auto fitPiece=[&](int side) {
        const bool sew=IsFabricGarment(spec.Style);
        std::map<std::array<int,3>,std::uint32_t> seams;
        auto sourceFit=sourceBox;
        auto target=footwear ? Measure(posed,side) : full;
        if (spec.Style==GarmentStyle::Sneaker) {
            if (sourceFit.Max.Z<=sourceFit.Min.Z || sourceFit.Max.Y<=sourceFit.Min.Y) {
                throw std::invalid_argument("A shoe needs both length along Z and height along Y.");
            }
            const float lengthScale=(target.Max.Z-target.Min.Z)/(sourceFit.Max.Z-sourceFit.Min.Z);
            target.Max.Y=target.Min.Y+lengthScale*(sourceFit.Max.Y-sourceFit.Min.Y);
            if (spec.Fit.FollowBody) {
                const auto foot=figure.Foot(side);
                target.Min.X=std::max(target.Min.X,foot.Min.X-.013f);
                target.Max.X=std::min(target.Max.X,foot.Max.X+.013f);
            }
        }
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
        std::uint16_t footJoint=0,shinJoint=0,toeJoint=0;
        Vec3 ankle{};
        auto shaftX=x,shaftZ=z;
        if (footwear) {
            const auto& skin=body.Skins.front();
            const auto foot=FindSkeletonJoint(body.Skeleton,side>0 ? "Foot.L" : "Foot.R");
            const auto shin=FindSkeletonJoint(body.Skeleton,side>0 ? "Shin.L" : "Shin.R");
            const auto toes=FindSkeletonJoint(body.Skeleton,side>0 ? "Toes.L" : "Toes.R");
            footJoint=static_cast<std::uint16_t>(std::ranges::find(skin.Joints,foot)-skin.Joints.begin());
            shinJoint=static_cast<std::uint16_t>(std::ranges::find(skin.Joints,shin)-skin.Joints.begin());
            toeJoint=static_cast<std::uint16_t>(std::ranges::find(skin.Joints,toes)-skin.Joints.begin());
            ankle=figure.Pose.Global[foot].TransformPoint({});
            if (!heeled && spec.Fit.FollowBody && y.Map(sourceFit.Max.Y)>ankle.Y+.045f) {
                // Grade the shaft around the calf, independently of the sole.
                // Its centre is usually well behind the centre of the foot.
                const auto level=std::lerp(sourceFit.Min.Y,sourceFit.Max.Y,.82f);
                const auto [lo,hi]=CrossSection(original,sourcePoints,level,0);
                if (hi.X>lo.X && hi.Z>lo.Z) {
                    const auto leg=figure.Section(y.Map(level),side);
                    shaftX={x.SourceCenter+((lo.X+hi.X)*.5f-x.SourceCenter)*flip,leg.X,
                            std::max(x.Scale,2*(leg.Width+.009f)/(hi.X-lo.X))};
                    shaftZ={(lo.Z+hi.Z)*.5f,leg.Z,std::max(z.Scale,2*(leg.Depth+.009f)/(hi.Z-lo.Z))};
                }
            }
        }
        if (heeled) {
            const auto toes=FindSkeletonJoint(body.Skeleton,side>0 ? "Toes.L" : "Toes.R");
            fromHeel=heelPalette[footJoint].InverseAffine();
            const auto toe=heelPalette[toeJoint].TransformPoint(figure.Pose.Global[toes].TransformPoint({}));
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
            float aboveBed=0;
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
                    if (collarFit) {
                        const auto strength=trim[seam->second];
                        trim.push_back(strength);
                    }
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
            // Open the inward-tilted ear cups to the fitted head width. Keep the
            // outside edge of each cup fixed and blend back into the headband.
            if (spec.Style==GarmentStyle::Headphones && spec.Fit.FollowBody) {
                const float t=(p.Y-sourceFit.Min.Y)/(sourceFit.Max.Y-sourceFit.Min.Y);
                const float spread=.50f*(1-Smooth(.45f,.82f,t));
                const float edge=.5f*(target.Max.X-target.Min.X)*spec.SourceScale;
                q.X=std::lerp(q.X,center.X+std::copysign(edge,q.X-center.X),spread);
                xScale*=1-spread;
            }
            float sleeveShare=.5f;
            const bool bodice=upper && (!dress || p.Y>=sourceTop.Min.Y-.06f);
            float hemBand=0;
            if (bodice) {
                q=FitTop(p,sourceTop,targetTop,figure,*top,spec.SourceScale,*sourceSleeves,sleeves ? &*sleeves : nullptr,sleeveShare);
                if (!dress && spec.Fit.FollowBody) {
                    const float band=(1-Smooth(top->Hem+.022f,top->Hem+.10f,p.Y));
                    hemBand=band*(1-sleeveShare);
                }
                const auto armHeight=Smooth(shoulder.Y-.166f,shoulder.Y-.135f,q.Y);
                const auto reach=std::lerp(std::abs(shoulder.X)+.122f,std::max(-full.Min.X,full.Max.X),armHeight);
                q.X=std::copysign(std::min(std::abs(q.X),reach),q.X);
                const auto along=std::abs(p.X);
                const auto shoulderRoll=Smooth(.18f*top->BodyRadius,.68f*top->BodyRadius,along)*
                    (1-Smooth(top->BodyRadius+.19f,top->BodyRadius+.28f,along));
                const auto crown=Smooth(top->Shoulder-.18f,top->Shoulder+.05f,p.Y);
                if (spec.Fit.FollowBody && shoulderRoll>0) {
                    // Lift the sleeve crown before finding its nearest panel. An
                    // interior point can snap to either side of the upper arm.
                    const auto cap=surface.UpperSurface(q,q.Y,shoulder.Y+.12f);
                    q.Y=std::lerp(q.Y,cap,shoulderRoll*Smooth(top->Shoulder-.34f,top->Shoulder-.12f,p.Y));
                }
                q.Y+=(spec.Fit.FollowBody ? .002f : .047f)*(figure.Height/1.78f)*shoulderRoll*crown;
                if (dress) {
                    const auto skirt=FitLower(p,*continuousCut,1.f,false);
                    const float bodiceShare=std::max(sleeveShare,Smooth(sourceTop.Min.Y-.060f,sourceTop.Min.Y+.14f,p.Y));
                    q=AddVector(skirt,ScaleVector(SubtractVector(q,skirt),bodiceShare));
                }
            } else if (continuousCut) {
                q=FitLower(p,*continuousCut,1.f,false);
                q=AddVector(center,ScaleVector(SubtractVector(q,center),spec.SourceScale));
            } else if (lower) {
                q=FitLower(p,*lower,spec.SourceScale,spec.Style!=GarmentStyle::PleatedSkirt,grade.DenimShorts);
            } else if (heel) {
                q=heel->Map(p,aboveBed);
                xScale=heel->Width.Scale;
                zScale=(heel->Fitted.back()-heel->Fitted.front())/(heel->Source.back()-heel->Source.front());
            } else if (heeled) {
                // Keep the fixed pattern dimensions and place the shoe at the
                // new ankle. The foot still uses the articulated stance.
                q.Y-=.038f;
            } else if (footwear) {
                const auto blend=Smooth(ankle.Y,ankle.Y+.055f,q.Y);
                q.X=std::lerp(q.X,shaftX.Map(p.X),blend);
                q.Z=std::lerp(q.Z,shaftZ.Map(p.Z),blend);
            }
            const auto originalNormal=sourceNormal.TransformPoint(Normal(v));
            auto n=originalNormal;
            n=Unit(userRotation.TransformPoint({n.X*flip/xScale,n.Y/(heel ? heel->Height.Scale : y.Scale),n.Z/zScale}));
            float rimAllowance=0;
            if (grade.DenimShorts && lower && !close) {
                // The long triangles of the rolled cuff cut across the thigh
                // even when the two ends of the fold are both clear.
                rimAllowance=.004f*(1-Smooth(.035f,.095f,q.Y-lower->TargetBounds.Min.Y));
            }
            if (heel && spec.Fit.FollowBody) {
                const float along=heel->Along(p.Z);
                const auto direction=std::copysign(1.f,p.X-heel->Width.SourceCenter);
                // Keep the lining under the outer sidewall when both would
                // otherwise be projected onto the same clearance surface.
                rimAllowance=.002f*direction*originalNormal.X*flip*Smooth(.03f,.1f,aboveBed);
                const float sideOffset=std::abs(q.X-heel->Width.TargetCenter);
                const auto forefootSide=Smooth(.52f,.68f,along)*Smooth(.012f,.033f,sideOffset);
                const auto outer=std::max(forefootSide,Smooth(.16f,.68f,direction*originalNormal.X*flip))*
                    Smooth(.12f,.25f,along)*(1-Smooth(.94f,1.f,along));
                const float sideLimit=direction*heel->Width.TargetCenter+.095f;
                if (outer>0 && direction*q.X<sideLimit) {
                    const float current=direction*q.X;
                    const float skin=heelSurface->FootSide(q,current-.003f,sideLimit,direction);
                    q.X=direction*std::lerp(current,std::max(current,skin+.005f+rimAllowance),outer);
                }
                // Upward-facing triangles can also belong to the insole.
                // Keep them below the ball instead of lifting them over it.
                const auto upperShare=Smooth(.035f,.13f,aboveBed);
                if (upperShare<1 && along>.32f) {
                    const auto sole=heelSurface->LowerSurface(q,q.Y-.040f,q.Y+.012f);
                    q.Y=std::lerp(std::min(q.Y,sole-.0005f),q.Y,upperShare);
                }
                const float cap=Smooth(.69f,.82f,along)*Smooth(.24f,.62f,originalNormal.Y)*upperShare;
                if (cap>0) {
                    const float skin=heelSurface->UpperSurface(q,q.Y-.003f,q.Y+.043f);
                    q.Y=std::lerp(q.Y,std::max(q.Y,skin+.004f),cap);
                }
            }
            const int panel=splitLegs ? (p.Y<lower->SourceFork && p.X!=0 ? (p.X<0 ? -1 : 1) : 0) :
                sleeveShare>.5f ? (p.X<0 ? -1 : 1) : 0;
            const float confidence=std::abs(2*sleeveShare-1);
            const float mismatch=splitLegs ? (panel==0 ? .012f : .14f*Smooth(lower->SourceFork,lower->SourceFork-.21f,p.Y)) :
                .047f*confidence*confidence;
            if (spec.Fit.FollowBody && ((bodice && (!dress || p.Y>sourceTop.Min.Y+.14f)) ||
                (lower && (close || spec.Style!=GarmentStyle::PleatedSkirt)))) {
                // Project the shirt front along its depth axis. Euclidean
                // nearest points alone bunch rows together above the bust.
                if (upper && q.Z>center.Z && sleeveShare<.5f) {
                    const float front=surface.FrontSurface(q,center.Z,full.Max.Z);
                    const float chest=Smooth(figure.Waist,chestY,q.Y)*
                        (1-Smooth(shoulder.Y-.05f,shoulder.Y,q.Y))*
                        (1-Smooth(.55f,.93f,std::abs(q.X)/shoulder.X));
                    if (front>center.Z) { q.Z=std::lerp(q.Z,front+.002f,chest); }
                }
                const auto attachment=surface.Nearest(q,panel,mismatch);
                const auto start=3*attachment.Triangle;
                const auto a=pattern.Indices[start],b=pattern.Indices[start+1],c=pattern.Indices[start+2];
                const auto anchor=BlendPoint(posed[a],posed[b],posed[c],attachment.Weights);
                const auto guideNormal=Unit(BlendPoint(Normal(pattern.Vertices[a]),Normal(pattern.Vertices[b]),
                                                       Normal(pattern.Vertices[c]),attachment.Weights));
                auto delta=SubtractVector(q,anchor);
                const auto height=DotVector(delta,guideNormal);
                const float distance=std::sqrt(DotVector(delta,delta));
                // Preserve buttons and drawstrings above the seat, and keep
                // the source folds from adding a second allowance on the legs.
                const float detail=std::lerp(.008f,.018f,Smooth(figure.Hip,figure.Waist,q.Y));
                const float limit=std::lerp(close ? .003f : upper ? .005f : detail,.011f,hemBand);
                if (distance>limit) { delta=ScaleVector(delta,limit/distance); }
                const auto inset=DotVector(delta,guideNormal);
                // A hard clamp maps the lining and outer face to the same
                // depth. Preserve their ordering even on a close-fitting cut.
                const float bodyDepth=close ? .002f+.0025f*std::tanh(height/.014f) :
                    grade.Sweatshirt ? .003f+.002f*std::tanh(height/.010f) : std::max(.002f,inset);
                // Keep the turned edge thick where the facing and shell would
                // otherwise be flattened onto the same fitted panel.
                const float facing=std::clamp(DotVector(n,guideNormal),-1.f,1.f);
                const float edgeDepth=.0048f+.0025f*std::tanh(height/.009f)+.0016f*facing;
                const float depth=std::lerp(bodyDepth,edgeDepth,hemBand);
                const float vertical=q.Y-anchor.Y;
                delta=AddVector(delta,ScaleVector(guideNormal,depth-inset));
                q=AddVector(anchor,delta);
                q.Y=std::lerp(q.Y,anchor.Y+.016f*std::tanh(vertical/.016f),hemBand);
            }
            const float collarWeight=collarFit ? collarFit->Weight(p)*
                (grade.Sweatshirt ? std::lerp(.78f,.29f,Smooth(-.18f,.13f,p.Z)) : 1.f) : 0.f;
            if (collarWeight>0) {
                // Preserve the crease and the separation of inner and outer
                // faces, which both otherwise map to the same proxy panel.
                const auto collarPoint=collarFit->Map(p,figure.Height);
                q=AddVector(q,ScaleVector(SubtractVector(collarPoint,q),collarWeight));
            }
            const auto& skinSurface=heeled ? heelSurface : bodySurface;
            if (footwear && skinSurface) {
                const float along=(p.Z-sourceFit.Min.Z)/(sourceFit.Max.Z-sourceFit.Min.Z);
                if (along<.20f) {
                    const auto back=skinSurface->BackSurface(q,q.Z-.07f,q.Z+.015f);
                    const float cover=(1-Smooth(.14f,.20f,along))*(heel ? Smooth(.005f,.075f,aboveBed) : 1.f);
                    // Preserve separation between the lining and outer counter
                    // even when both faces need moving behind the heel.
                    const float inset=heeled ? .012f+.002f*std::tanh((back-q.Z)/.009f) : .012f;
                    q.Z=std::lerp(q.Z,std::min(q.Z,back-inset),cover);
                }
            }
            if (skinSurface && (!bodice || q.Y>shoulder.Y-.06f)) {
                // The insole supports the foot directly. The larger allowance
                // around the upper must not push it away from the sole.
                const float gap=heel ? std::lerp(.0005f,clearance,Smooth(.005f,.07f,aboveBed)) : clearance;
                q=FitClearance(q,bodyMesh,posedBody,*skinSurface,std::lerp(gap,.0025f,collarWeight)+rimAllowance);
            }
            float toeShare=0,shinShare=0;
            if (footwear && skinSurface) {
                // A rigid shank carries the forefoot and heel as a unit.
                // Only the upper rim may follow the lower leg on a high heel.
                const auto hit=skinSurface->Nearest(q);
                for (unsigned k=0;k<3;++k) {
                    const auto& point=bodyMesh.Vertices[bodyMesh.Indices[3*hit.Triangle+k]];
                    for (unsigned j=0;j<4;++j) {
                        if (point.Joints[j]==toeJoint && q.Z>ankle.Z) { toeShare+=point.Weights[j]*hit.Weights[k]; }
                        if (point.Joints[j]==shinJoint) { shinShare+=point.Weights[j]*hit.Weights[k]; }
                    }
                }
                toeShare=std::clamp(toeShare,0.f,1.f);
                if (heeled) { toeShare=0; }
                shinShare=std::clamp(shinShare,0.f,1-toeShare);
                shinShare*=heeled ? Smooth(ankle.Y-.1f,ankle.Y-.045f,q.Y) : Smooth(.022f,ankle.Y,q.Y);
            }
            q=AddVector(AddVector(center,userOffset),userRotation.TransformPoint(SubtractVector(q,center)));
            if (heeled) {
                auto inverse=fromHeel;
                if (shinShare>0) {
                    auto blend=heelPalette[footJoint];
                    for (unsigned k=0;k<16;++k) {
                        blend.Elements[k]=std::lerp(blend.Elements[k],heelPalette[shinJoint].Elements[k],shinShare);
                    }
                    inverse=blend.InverseAffine();
                }
                q=inverse.TransformPoint(q);
                n=Unit(inverse.NormalMatrix().TransformPoint(n));
            }
            GarmentRenderAttachment attachment{};
            if (footwear) {
                // A high shaft bends with the lower leg, away from the toe crease.
                if (!heeled) {
                    shinShare=std::max(shinShare,(1-toeShare)*Smooth(ankle.Y-.012f,ankle.Y+.055f,q.Y));
                }
                // Shoe contact planes use the dominant joint of each vertex.
                v.Joints={footJoint,shinJoint,toeJoint,0};
                v.Weights={1-toeShare-shinShare,shinShare,toeShare,0};
                for (unsigned k=1;k<3;++k) {
                    if (v.Weights[k]>v.Weights[0]) {
                        std::swap(v.Joints[0],v.Joints[k]);
                        std::swap(v.Weights[0],v.Weights[k]);
                    }
                }
            } else {
                attachment=surface.Nearest(q,panel,mismatch);
                const auto root=3*attachment.Triangle;
                const std::array corners{pattern.Indices[root],pattern.Indices[root+1],pattern.Indices[root+2]};
                CopyWeights(v,pattern,corners,attachment.Weights,chestPaletteIndex,collarWeight);
                attachment.SkinFollow=collarWeight;
            }
            v.Position={q.X,q.Y,q.Z};
            v.Normal={n.X,n.Y,n.Z};
            v.Tangent={1,0,0,0}; // The imported normal map follows the unchanged UVs.
            result.Vertices.push_back(v);
            if (collarFit) { trim.push_back(collarWeight); }
            if (simulation) { simulation->Attachments.push_back(attachment); }
        }
        const bool reverse=mirroredSource!=(flip<0);
        for (std::size_t i=0;i<original.Indices.size();i+=3) {
            if (openings[i/3]) { continue; }
            result.Indices.insert(result.Indices.end(),{first+original.Indices[i],first+original.Indices[i+(reverse?2:1)],
                                      first+original.Indices[i+(reverse?1:2)]});
        }
    };
    if (footwear) { fitPiece(1); fitPiece(-1); }
    else { fitPiece(0); }
    if (!stitched.empty()) {
        std::vector<float> panelWeights;
        if (grade.Sweatshirt && spec.Fit.FollowBody) {
            panelWeights.reserve(result.Vertices.size());
            for (const auto& v : result.Vertices) {
                const auto p=Point(v);
                const float arm=Smooth(.65f,.95f,std::abs(p.X)/shoulder.X)*
                    (1-Smooth(1.28f,1.85f,std::abs(p.X)/shoulder.X))*
                    Smooth(shoulder.Y-.17f*figure.Height,shoulder.Y-.09f*figure.Height,p.Y);
                const float torso=Smooth(full.Min.Y+.012f,full.Min.Y+.064f,p.Y)*
                    (1-Smooth(chestY,shoulder.Y-.075f,p.Y));
                panelWeights.push_back(std::max(arm,.54f*torso));
            }
        }
        RelaxFabric(result,stitched,trim,panelWeights);
        // The two relaxation passes can pull the inside of a graded pleat
        // back through a thigh. Restore clearance on the relaxed shape,
        // including duplicate seam vertices, before rebuilding the normals.
        if (bodySurface && spec.Style==GarmentStyle::PleatedSkirt && !close && spec.Fit.Size<0) {
            const float gradeWeight=std::clamp(-spec.Fit.Size,0.f,1.f);
            constexpr float foldMargin=.0038f; // two passes of at most 1.9 mm
            for (auto& vertex:result.Vertices) {
                const auto p=Point(vertex);
                const auto safe=FitClearance(p,bodyMesh,posedBody,*bodySurface,clearance+foldMargin);
                const auto q=AddVector(p,ScaleVector(SubtractVector(safe,p),gradeWeight));
                vertex.Position={q.X,q.Y,q.Z};
            }
        }
        // An authored drop sleeve can straddle the front and rear of the same
        // armhole. Rebind the relaxed patch to prevent a jump when the arm lowers.
        for (std::size_t i=0;i<panelWeights.size();++i) {
            if (panelWeights[i]==0) { continue; }
            auto& v=result.Vertices[i];
            const auto binding=surface.Nearest(Point(v));
            const auto k=3*binding.Triangle;
            CopyWeights(v,pattern,{pattern.Indices[k],pattern.Indices[k+1],pattern.Indices[k+2]},binding.Weights);
            if (simulation) { simulation->Attachments[i]=binding; }
        }
        FinishGarmentMesh(result,grade.Sweatshirt);
    }
    return result;
}

} // namespace detail
} // namespace lv
