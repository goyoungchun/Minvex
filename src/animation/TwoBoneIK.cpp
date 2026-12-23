#include "AnimationEvaluation.h"

#include <algorithm>
#include <cmath>

namespace lv {
namespace {

void Require(bool ok,const char* message) {
    if (!ok) { throw std::invalid_argument(message); }
}

// Use double precision for the triangle solve near straight and folded poses.
struct Direction {
    double X,Y,Z;
    Direction operator+(Direction b) const { return {X+b.X,Y+b.Y,Z+b.Z}; }
    Direction operator-(Direction b) const { return {X-b.X,Y-b.Y,Z-b.Z}; }
    Direction operator*(double s) const { return {X*s,Y*s,Z*s}; }
    double Dot(Direction b) const { return X*b.X+Y*b.Y+Z*b.Z; }
    Direction Cross(Direction b) const { return {Y*b.Z-Z*b.Y,Z*b.X-X*b.Z,X*b.Y-Y*b.X}; }
    double Length() const { return std::sqrt(Dot(*this)); }
    Direction Unit() const { return *this*(1/Length()); }
    Direction Rotated(const Mat4& m) const {
        const auto& e=m.Elements;
        return {X*e[0]+Y*e[4]+Z*e[8],X*e[1]+Y*e[5]+Z*e[9],X*e[2]+Y*e[6]+Z*e[10]};
    }
};

Direction Vector(Vec3 p) {
    Require(std::isfinite(p.X) && std::isfinite(p.Y) && std::isfinite(p.Z),"IK point must be finite.");
    return {p.X,p.Y,p.Z};
}

Direction Perpendicular(Direction axis) {
    return axis.Cross(std::abs(axis.X)<.8 ? Direction{1,0,0} : Direction{0,1,0}).Unit();
}

Mat4 Align(Direction from,Direction to) {
    from=from.Unit();
    to=to.Unit();
    auto n=from.Cross(to);
    auto w=1+std::clamp(from.Dot(to),-1.,1.);
    if (w<1e-12) { n=Perpendicular(from); w=0; }
    const double s=1/std::sqrt(n.Dot(n)+w*w);
    return Mat4::Rotation({float(n.X*s),float(n.Y*s),float(n.Z*s),float(w*s)});
}

Transform Local(const SkeletonAsset& skeleton,const PoseBuffer& pose,JointId id) {
    auto t=skeleton.Joints[id].ReferenceLocal;
    const auto& sample=pose.LocalTransforms[id];
    const auto mask=pose.Channels[id];
    if ((mask&PoseChannels::Translation)!=PoseChannels::None) { t.Position=sample.Position; }
    if ((mask&PoseChannels::Rotation)!=PoseChannels::None) { t.Rotation=sample.Rotation; }
    if ((mask&PoseChannels::Scale)!=PoseChannels::None) { t.Scale=sample.Scale; }
    return t;
}

void Solve(const SkeletonAsset& skeleton,PoseBuffer& pose,const TwoBoneIKTarget& goal) {
    const auto a=goal.Root,b=goal.Middle,c=goal.Tip;
    const auto& joints=skeleton.Joints;
    Require(a<joints.size() && b<joints.size() && c<joints.size() &&
            joints[b].Parent==a && joints[c].Parent==b,"IK requires a direct root, middle and tip chain.");
    Require(joints[a].Editable && joints[b].Editable && joints[c].Editable,"IK requires editable TRS joints.");
    Require(goal.Weight>=0 && goal.Weight<=1,"IK weight must be in [0,1].");
    const auto root=Local(skeleton,pose,a),mid=Local(skeleton,pose,b),tip=Local(skeleton,pose,c);
    const auto uniform=[](Vec3 scale) {
        return scale.X>0 && std::abs(scale.Y-scale.X)<=scale.X*1e-5f && std::abs(scale.Z-scale.X)<=scale.X*1e-5f;
    };
    Require(uniform(root.Scale) && uniform(mid.Scale),"IK root and middle need positive uniform local scales.");
    // Solve in the root parent's frame. This also handles a transformed model
    // hierarchy without assuming that node indices are topologically sorted.
    auto parent=Mat4::Identity();
    for (auto id=joints[a].Parent;id!=NoJoint;id=joints[id].Parent) {
        parent=(joints[id].Editable ? Local(skeleton,pose,id).Matrix() : joints[id].ReferenceMatrix)*parent;
    }
    const auto inverse=parent.InverseAffine();
    const auto relative=[&](Vec3 p){return Vector(inverse.TransformPoint(p))-Vector(root.Position);};
    const auto target=relative(goal.Target);
    const auto ra=Mat4::Rotation(root.Rotation),rb=Mat4::Rotation(mid.Rotation);
    const auto upper=Vector(mid.Position).Rotated(ra)*root.Scale.X;
    const auto lower=Vector(tip.Position).Rotated(rb).Rotated(ra)*(double(root.Scale.X)*mid.Scale.X);
    const auto l1=upper.Length(),l2=lower.Length();
    Require(l1>1e-9 && l2>1e-9,"IK segments must have nonzero length.");
    const auto reach=target.Length();
    const auto current=upper+lower;
    const auto axis=reach>1e-10 ? target.Unit() : current.Length()>1e-10 ? current.Unit() : Perpendicular(upper.Unit());
    const auto project=[&](Direction p){return p-axis*axis.Dot(p);};
    // Transport the animation's bend plane with the reach direction. Projecting
    // the old elbow directly can flip it when a nearly straight arm swings.
    auto bend=project(current.Length()>1e-10 ? upper.Rotated(Align(current,axis)) : upper);
    if (goal.Pole) {
        const auto hint=project(relative(*goal.Pole));
        if (hint.Length()>1e-7*l1) { bend=hint; }
    }
    if (goal.Weight==0) { return; }
    bend=bend.Length()>1e-7*l1 ? bend.Unit() : Perpendicular(axis);
    const double distance=std::clamp(reach,std::abs(l1-l2),l1+l2);
    const double along=distance>0 ? .5*(distance+(l1-l2)*(l1+l2)/distance) : 0;
    const double height=std::sqrt(std::max(0.,(l1-along)*(l1+along)));
    const auto elbow=axis*along+bend*height;
    const auto swing=Align(upper,elbow);
    const auto solvedRoot=swing*ra;
    const auto solvedMiddle=solvedRoot.InverseAffine()*Align(lower.Rotated(swing),axis*distance-elbow)*swing*ra*rb;
    const auto set=[&](JointId id,Quaternion q) {
        pose.LocalTransforms[id].Rotation=q;
        pose.Channels[id]=pose.Channels[id]|PoseChannels::Rotation;
    };
    const auto qa=Slerp(root.Rotation,DecomposeTRS(solvedRoot).Rotation,goal.Weight);
    const auto qb=Slerp(mid.Rotation,DecomposeTRS(solvedMiddle).Rotation,goal.Weight);
    set(a,qa);
    set(b,qb);
    if (goal.PreserveTipRotation) {
        const auto correction=(Mat4::Rotation(qa)*Mat4::Rotation(qb)).InverseAffine()*ra*rb;
        set(c,DecomposeTRS(correction*Mat4::Rotation(tip.Rotation)).Rotation);
    }
}

} // namespace

PoseBuffer SolveTwoBoneIK(const SkeletonAsset& skeleton,const PoseBuffer& pose,std::span<const TwoBoneIKTarget> targets) {
    return detail::SolveTwoBoneIK(detail::ValidateRig(skeleton),pose,targets);
}
PoseBuffer detail::SolveTwoBoneIK(Rig rig,const PoseBuffer& pose,std::span<const TwoBoneIKTarget> targets) {
    ValidatePoseBuffer(rig,pose);
    auto result=pose;
    for (const auto& goal:targets) { Solve(rig.Skeleton,result,goal); }
    return result;
}
} // namespace lv
