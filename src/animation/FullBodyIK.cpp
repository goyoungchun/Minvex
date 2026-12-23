#include <minvex/Asset.h>
#include <minvex/Skeleton.h>
#include "AnimationEvaluation.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace lv {
namespace {
void Require(bool ok,const char* reason) {
    if (!ok) { throw std::invalid_argument(reason); }
}
bool Finite(Vec3 p) { return std::isfinite(p.X) && std::isfinite(p.Y) && std::isfinite(p.Z); }
Vec3 operator+(Vec3 a,Vec3 b) { return {a.X+b.X,a.Y+b.Y,a.Z+b.Z}; }
Vec3 operator-(Vec3 a,Vec3 b) { return {a.X-b.X,a.Y-b.Y,a.Z-b.Z}; }
Vec3 operator*(Vec3 a,float s) { return {a.X*s,a.Y*s,a.Z*s}; }
float Dot(Vec3 a,Vec3 b) { return a.X*b.X+a.Y*b.Y+a.Z*b.Z; }
Vec3 Cross(Vec3 a,Vec3 b) { return {a.Y*b.Z-a.Z*b.Y,a.Z*b.X-a.X*b.Z,a.X*b.Y-a.Y*b.X}; }
float Length(Vec3 v) { return std::sqrt(Dot(v,v)); }
float Saturate(float t) { return std::clamp(t,0.f,1.f); }

bool Ancestor(const SkeletonAsset& sk,JointId ancestor,JointId joint) {
    for (auto i=joint;i!=NoJoint;i=sk.Joints[i].Parent) { if (i==ancestor) { return true; } }
    return false;
}

struct Contact { Vec3 A,B,Normal; float Depth; };

// Closest points on two finite segments, including zero-length sphere axes.
Contact Capsules(Vec3 a,Vec3 b,Vec3 c,Vec3 d,float separation) {
    const auto u=b-a,v=d-c,r=a-c;
    const auto uu=Dot(u,u),vv=Dot(v,v),uv=Dot(u,v),ur=Dot(u,r),vr=Dot(v,r);
    const auto det=uu*vv-uv*uv;
    float s=0,t=0;
    if (vv<1e-14f) { if (uu>1e-14f) { s=Saturate(-ur/uu); } }
    else {
        if (det>1e-6f*uu*vv) { s=Saturate((uv*vr-ur*vv)/det); }
        t=Saturate((uv*s+vr)/vv);
        if (uu>1e-14f) { s=Saturate((uv*t-ur)/uu); }
    }
    const auto p=a+u*s,q=c+v*t;
    auto normal=p-q;
    const float distance=Length(normal);
    if (distance>=separation) { return {}; }
    if (distance<1e-7f) {
        normal=Cross(u,v);
        if (Length(normal)<1e-7f) {
            const auto axis=uu>vv ? u : v;
            normal=Cross(axis,std::abs(axis.X)>.8f*Length(axis) ? Vec3{0,1,0} : Vec3{1,0,0});
            if (Length(normal)<1e-7f) { normal={0,0,1}; }
        }
    }
    return {p,q,normal*(1/Length(normal)),separation-distance};
}

// Squared distance to the box is quadratic between successive slab boundaries.
Contact Box(Vec3 a,Vec3 b,Bounds box,float radius) {
    constexpr std::array axes{&Vec3::X,&Vec3::Y,&Vec3::Z};
    const auto u=b-a;
    std::array<float,8> cuts{0,1};
    std::size_t n=2;
    for (const auto k:axes) {
        if (std::max(a.*k,b.*k)<box.Min.*k-radius || std::min(a.*k,b.*k)>box.Max.*k+radius) { return {}; }
        if (std::abs(u.*k)<1e-8f) { continue; }
        for (auto edge:{box.Min.*k,box.Max.*k}) {
            const auto t=(edge-a.*k)/(u.*k);
            if (t>0 && t<1) { cuts[n++]=t; }
        }
    }
    std::sort(cuts.begin(),cuts.begin()+n);
    const auto nearest=[&](Vec3 p) {
        for (auto k:axes) { p.*k=std::clamp(p.*k,box.Min.*k,box.Max.*k); }
        return p;
    };
    Contact best{};
    for (std::size_t i=1;i<n;++i) {
        const float lo=cuts[i-1],hi=cuts[i],mid=(lo+hi)*.5f;
        const auto center=a+u*mid,delta=center-nearest(center);
        auto tangent=u;
        for (auto k:axes) { if (delta.*k==0) { tangent.*k=0; } }
        const auto t=std::clamp(mid-Dot(delta,tangent)/std::max(1e-14f,Dot(tangent,tangent)),lo,hi);
        const auto p=a+u*t,q=nearest(p);
        const auto distance=Length(p-q);
        if (distance<1e-7f) {
            // The axis enters the solid. Pick the shortest translation that
            // puts the entire segment outside one of the six planes.
            best.Depth=std::numeric_limits<float>::infinity();
            for (auto k:axes) {
                for (float sign:{-1.f,1.f}) {
                    const auto end=sign*(a.*k)<sign*(b.*k) ? a : b;
                    const float depth=radius+sign*((sign>0 ? box.Max.*k : box.Min.*k)-end.*k);
                    if (depth<best.Depth) {
                        best={end,{}, {},depth};
                        best.Normal.*k=sign;
                    }
                }
            }
            return best;
        }
        if (radius-distance>best.Depth) { best={p,q,(p-q)*(1/distance),radius-distance}; }
    }
    return best;
}

void Validate(const SkeletonAsset& sk,const FullBodyIK& rig) {
    Require(rig.Iterations>0 && rig.Iterations<=32 && rig.Clearance>=0 && std::isfinite(rig.Clearance),
            "Invalid IK iteration count or clearance.");
    Require(rig.Segments.size()<=256 && rig.Boxes.size()+rig.Obstacles.size()<=1024,"IK collider limit exceeded.");
    for (const auto& s:rig.Segments) {
        Require(s.Start<sk.Joints.size() && s.End<sk.Joints.size() && s.ChainRoot<sk.Joints.size() &&
                Ancestor(sk,s.ChainRoot,s.Start) && Ancestor(sk,s.Start,s.End),"Invalid IK collision chain.");
        Require(s.Radius>0 && std::isfinite(s.Radius) && s.Mobility>=0 && s.Mobility<=1,"Invalid IK radius or mobility.");
    }
    for (const auto& o:rig.Obstacles) {
        Require(Finite(o.Start) && Finite(o.End) && o.Radius>0 && std::isfinite(o.Radius),"Invalid IK obstacle.");
    }
    for (const auto& b:rig.Boxes) {
        Require(Finite(b.Min) && Finite(b.Max) && b.Min.X<=b.Max.X && b.Min.Y<=b.Max.Y && b.Min.Z<=b.Max.Z,
                "Invalid IK box.");
    }
}
} // namespace

void AnimationPlayer::SetFullBodyIK(const FullBodyIK& rig) {
    Require(bool(model_),"Bind a model before setting collision IK.");
    // Bind validates the hierarchy. Moving obstacles only need a rig check,
    // not another animation sample and a discarded collision solve.
    Validate(model_->Skeleton,rig);
    fullBodyIK_=std::make_shared<const FullBodyIK>(rig);
}

FullBodyIKResult SolveFullBodyIK(const SkeletonAsset& skeleton,const PoseBuffer& input,const FullBodyIK& rig) {
    return detail::SolveFullBodyIK(detail::ValidateRig(skeleton),input,rig);
}
FullBodyIKResult detail::SolveFullBodyIK(Rig bound,const PoseBuffer& input,const FullBodyIK& rig) {
    const auto& sk=bound.Skeleton;
    auto pose=ComposePose(bound,input);
    Validate(sk,rig);
    FullBodyIKResult result{input};
    auto current=input;
    std::vector<Vec3> turns(sk.Joints.size());
    std::vector<unsigned> counts(sk.Joints.size());
    struct Gradient { JointId Joint; Vec3 Axis; float Mobility; };
    std::vector<Gradient> gradients;
    double bestCost=std::numeric_limits<double>::infinity();
    for (unsigned pass=0;pass<=rig.Iterations;++pass) {
        if (pass) { pose=ComposePose(bound,current); }
        const auto point=[&](JointId id){return pose.Global[id].TransformPoint({});};
        std::ranges::fill(turns,Vec3{});
        std::ranges::fill(counts,0u);
        float deepest=0;
        double cost=0;
        const auto resolve=[&](const Contact& hit,const IKBodySegment& a,const IKBodySegment* b) {
            if (hit.Depth<=0) { return; }
            deepest=std::max(deepest,hit.Depth);
            cost+=double(hit.Depth)*hit.Depth;
            if (hit.Depth<=1e-5f || pass==rig.Iterations) { return; }
            gradients.clear();
            float sum=0;
            // The contact Jacobian of a rotating chain is lever x normal.
            // Common ancestors rotate both shapes together and cannot separate them.
            const auto add=[&](const IKBodySegment& seg,Vec3 p,Vec3 normal,const IKBodySegment* other) {
                if (seg.Mobility==0) { return; }
                for (auto j=seg.Start;;j=sk.Joints[j].Parent) {
                    if (other && Ancestor(sk,j,other->Start)) { break; }
                    if (sk.Joints[j].Editable) {
                        const auto axis=Cross(p-point(j),normal);
                        if (Dot(axis,axis)>1e-12f) {
                            gradients.push_back({j,axis,seg.Mobility});
                            sum+=Dot(axis,axis)*seg.Mobility;
                        }
                    }
                    if (j==seg.ChainRoot) { break; }
                }
            };
            add(a,hit.A,hit.Normal,b);
            if (b) { add(*b,hit.B,hit.Normal*(-1),&a); }
            // A radial hit on a fully extended chain has zero first-order
            // leverage. Break the tie consistently and retain the pose only
            // if this tangent step actually improves the collision score.
            if (gradients.empty()) {
                const auto tangent=Cross(hit.Normal,std::abs(hit.Normal.X)<.8f ? Vec3{1,0,0} : Vec3{0,1,0});
                add(a,hit.A,tangent,b);
                if (b) { add(*b,hit.B,tangent*(-1),&a); }
            }
            if (sum<=1e-12f) { return; }
            for (const auto& g:gradients) {
                turns[g.Joint]=turns[g.Joint]+g.Axis*(g.Mobility*hit.Depth/sum);
                ++counts[g.Joint];
            }
        };
        for (std::size_t i=0;i<rig.Segments.size();++i) {
            const auto& a=rig.Segments[i];
            const auto start=point(a.Start),end=point(a.End);
            const auto radius=a.Radius+rig.Clearance;
            for (const auto& box:rig.Boxes) { resolve(Box(start,end,box,radius),a,nullptr); }
            for (const auto& o:rig.Obstacles) { resolve(Capsules(start,end,o.Start,o.End,radius+o.Radius),a,nullptr); }
            if (!rig.SelfCollision) { continue; }
            for (std::size_t j=0;j<i;++j) {
                const auto& b=rig.Segments[j];
                if (!(a.Mask&b.Group) || !(b.Mask&a.Group) || a.Start==b.Start || a.Start==b.End ||
                    a.End==b.Start || a.End==b.End) { continue; }
                resolve(Capsules(start,end,point(b.Start),point(b.End),radius+b.Radius),a,&b);
            }
        }
        if (pass==0) { result.InitialDepth=deepest; }
        if (pass==0 || deepest<result.RemainingDepth || (deepest==result.RemainingDepth && cost<bestCost)) {
            bestCost=cost;
            result.RemainingDepth=deepest;
            if (pass) { result.Pose=current; }
        }
        result.Iterations=pass;
        if (deepest<=1e-5f || pass==rig.Iterations) { break; }
        bool changed=false;
        for (JointId i=0;i<turns.size();++i) {
            const auto length=Length(turns[i]);
            if (length<1e-8f) { continue; }
            const auto half=.5f*std::min(length/counts[i],.2f);
            const auto v=turns[i]*(std::sin(half)/length);
            const auto rotation=Mat4::Rotation({v.X,v.Y,v.Z,std::cos(half)});
            const auto parent=sk.Joints[i].Parent;
            auto basis=Mat4::Identity();
            if (parent!=NoJoint) {
                const auto frame=DecomposeTRS(pose.Global[parent]);
                const auto s=frame.Scale;
                Require(s.X>0 && std::abs(s.X-s.Y)<s.X*1e-4f && std::abs(s.X-s.Z)<s.X*1e-4f,
                        "Collision IK requires a positive uniform parent scale.");
                basis=Mat4::Rotation(frame.Rotation);
            }
            auto& local=current.LocalTransforms[i];
            const auto original=(current.Channels[i]&PoseChannels::Rotation)!=PoseChannels::None ?
                local.Rotation : sk.Joints[i].ReferenceLocal.Rotation;
            local.Rotation=DecomposeTRS(basis.InverseAffine()*rotation*basis*Mat4::Rotation(original)).Rotation;
            current.Channels[i]=current.Channels[i]|PoseChannels::Rotation;
            changed=true;
        }
        if (!changed) { break; }
    }
    return result;
}

FullBodyIK MakeHumanoidIK(const SkeletonAsset& sk) {
    const auto rest=ComposePose(sk,ReferencePoseBuffer(sk));
    const auto id=[&](const char* name){return FindSkeletonJoint(sk,name);};
    const auto pelvis=id("Pelvis"),belly=id("Belly"),chest=id("Chest"),neck=id("Neck"),head=id("Head");
    const auto length=[&](JointId a,JointId b) {return Length(rest.Global[a].TransformPoint({})-rest.Global[b].TransformPoint({}));};
    const float unit=length(pelvis,head);
    Require(unit>1e-5f,"Degenerate humanoid IK skeleton.");
    FullBodyIK rig;
    // Mask only intentional anatomical overlap, e.g. the shoulders in the chest.
    constexpr unsigned trunk=1,skull=2,upper=4,arms=8,thighs=16,legs=32;
    rig.Segments={{pelvis,belly,pelvis,.125f*unit,.25f,trunk,arms|legs},
                  {belly,chest,belly,.14f*unit,.35f,trunk,arms|legs},
                  {chest,neck,belly,.115f*unit,.4f,trunk,arms|legs},
                  {neck,head,belly,.105f*unit,.5f,skull,upper|arms|thighs|legs}};
    for (bool left:{true,false}) {
        const auto arm=id(left?"UpperArm.L":"UpperArm.R"),elbow=id(left?"Forearm.L":"Forearm.R");
        const auto wrist=id(left?"Palm.L":"Palm.R"),hip=id(left?"Hip.L":"Hip.R");
        const auto knee=id(left?"Shin.L":"Shin.R"),foot=id(left?"Foot.L":"Foot.R");
        const auto finger=std::ranges::find(sk.Joints,left?"Middle3.L":"Middle3.R",&SkeletonJoint::Name);
        const auto toe=std::ranges::find(sk.Joints,left?"Toes.L":"Toes.R",&SkeletonJoint::Name);
        rig.Segments.push_back({arm,elbow,arm,.15f*length(arm,elbow),1,upper});
        rig.Segments.push_back({elbow,wrist,arm,.12f*length(elbow,wrist),1,arms});
        const auto hand=finger==sk.Joints.end() ? wrist : static_cast<JointId>(finger-sk.Joints.begin());
        rig.Segments.push_back({wrist,hand,arm,.065f*length(elbow,wrist),1,arms});
        rig.Segments.push_back({hip,knee,hip,.145f*length(hip,knee),.6f,thighs});
        rig.Segments.push_back({knee,foot,hip,.102f*length(knee,foot),.6f,legs});
        const auto toes=toe==sk.Joints.end() ? foot : static_cast<JointId>(toe-sk.Joints.begin());
        rig.Segments.push_back({foot,toes,hip,.083f*length(knee,foot),.6f,legs});
    }
    // Give every segment its own filter bit so a controller can replace a
    // specific proxy pair by a more precise contact (e.g. a hand on a leg).
    const auto groups=rig.Segments;
    for (std::size_t i=0;i<groups.size();++i) {
        auto& segment=rig.Segments[i];
        segment.Group=1u<<i;
        segment.Mask=0;
        for (std::size_t j=0;j<groups.size();++j) {
            if (groups[i].Mask&groups[j].Group) { segment.Mask|=1u<<j; }
        }
    }
    Validate(sk,rig);
    return rig;
}
} // namespace lv
