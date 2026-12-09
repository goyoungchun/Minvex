#include "HandbagDynamics.h"
#include "core/SurfaceMath.h"

#include <algorithm>
#include <cmath>

namespace lv::detail {
namespace {
Vec3 Cross(Vec3 a,Vec3 b) { return {a.Y*b.Z-a.Z*b.Y,a.Z*b.X-a.X*b.Z,a.X*b.Y-a.Y*b.X}; }
float Length(Vec3 v) { return std::sqrt(DotVector(v,v)); }
Vec3 Unit(Vec3 v) { return ScaleVector(v,1/std::max(Length(v),1e-8f)); }
Vec3 Mid(Vec3 a,Vec3 b) { return ScaleVector(AddVector(a,b),.5f); }
constexpr std::array<float,3> FreeMassInverse{8.f,3.6f,3.6f};
}

HandbagDynamics::HandbagDynamics(ModelHandle model,ObjectId wearer,const Mat4& initial)
    : Model(std::move(model)),Wearer(wearer),World(initial),Local(initial.InverseAffine()),PreviousWorld(initial) {
    Shell=Model->ModelBounds;
    const auto box=Shell;
    Shell.Max.Y=std::lerp(box.Min.Y,box.Max.Y,.59f);
    // The uppermost span is the graspable part of the handle, not the wrist joint.
    const auto& mesh=Model->Meshes.front().Primitives.front().Geometry;
    float nearest=std::numeric_limits<float>::max();
    const auto middle=Mid(box.Min,box.Max);
    for (const auto& v:mesh.Vertices) {
        const Vec3 p{v.Position[0],v.Position[1],v.Position[2]};
        const auto score=3*(box.Max.Y-p.Y)+std::abs(p.X-middle.X)+.2f*std::abs(p.Z-middle.Z);
        if (score<nearest) { nearest=score; Handle=p; }
    }
    // Trace each leather loop separately so cloth can pass through its opening.
    constexpr unsigned bins=12;
    std::array<std::array<Vec3,bins>,2> sums{};
    std::array<std::array<unsigned,bins>,2> counts{};
    for (const auto& v:mesh.Vertices) {
        const Vec3 p{v.Position[0],v.Position[1],v.Position[2]};
        if (p.Y<=Shell.Max.Y) { continue; }
        const auto u=std::clamp((p.X-box.Min.X)/std::max(.001f,box.Max.X-box.Min.X),0.f,.999f);
        const unsigned i=static_cast<unsigned>(u*bins),loop=p.Z>middle.Z;
        sums[loop][i]=AddVector(sums[loop][i],p); ++counts[loop][i];
    }
    for (unsigned loop=0;loop<2;++loop) {
        std::optional<Vec3> last;
        for (unsigned i=0;i<bins;++i) {
            if (!counts[loop][i]) { continue; }
            const auto p=ScaleVector(sums[loop][i],1.f/counts[loop][i]);
            const auto a=last.value_or(Vec3{p.X,Shell.Max.Y,p.Z});
            HandleSegments.emplace_back(a,p); last=p;
        }
        if (last) { HandleSegments.emplace_back(*last,Vec3{last->X,Shell.Max.Y,last->Z}); }
    }
    Points={initial.TransformPoint(Handle),
            initial.TransformPoint({Shell.Min.X,Mid(Shell.Min,Shell.Max).Y,Handle.Z}),
            initial.TransformPoint({Shell.Max.X,Mid(Shell.Min,Shell.Max).Y,Handle.Z})};
    Previous=Points;
    Target=PreviousTarget=Points[0];
    for (unsigned i=0;i<3;++i) { RestLengths[i]=Length(SubtractVector(Points[(i+1)%3],Points[i])); }
    FromFrame=Frame().InverseAffine()*initial;
    const auto& joints=Model->Garment->Body->Skeleton.Joints;
    Palm=FindSkeletonJoint(Model->Garment->Body->Skeleton,"Palm.R");
    constexpr std::array names{"Index","Middle"};
    for (unsigned i=0;i<2;++i) {
        for (unsigned j=0;j<3;++j) {
            const auto name=std::string(names[i])+std::to_string(j+1)+".R";
            const auto it=std::ranges::find(joints,name,&SkeletonJoint::Name);
            Fingers[i][j]=it==joints.end() ? NoJoint : static_cast<JointId>(it-joints.begin());
        }
    }
    UpdateTransform();
}

Mat4 HandbagDynamics::Frame() const {
    const auto x=Unit(SubtractVector(Points[2],Points[1]));
    const auto z=Unit(Cross(x,SubtractVector(Points[0],Mid(Points[1],Points[2]))));
    const auto y=Cross(z,x),p=Points[0];
    return {{x.X,x.Y,x.Z,0,y.X,y.Y,y.Z,0,z.X,z.Y,z.Z,0,p.X,p.Y,p.Z,1}};
}

void HandbagDynamics::ReadGrip(const EvaluatedPose& pose,const Mat4& wearerWorld) {
    Vec3 sum{};
    Closed=true;
    for (const auto& finger:Fingers) {
        if (std::ranges::find(finger,NoJoint)!=finger.end()) { Closed=false; return; }
        const auto joint=[&](int n){ return wearerWorld.TransformPoint(pose.Global[finger[n]].TransformPoint({})); };
        const auto a=joint(0),b=joint(1),c=joint(2);
        const auto bend=DotVector(Unit(SubtractVector(b,a)),Unit(SubtractVector(c,b)));
        Closed &= bend<(Held ? .85f : .70f);
        sum=AddVector(sum,Mid(a,c));
    }
    Target=ScaleVector(sum,.5f);
    const auto base=[&](unsigned i) { return wearerWorld.TransformPoint(pose.Global[Fingers[i][0]].TransformPoint({})); };
    const auto knuckles=Mid(base(0),base(1));
    const auto wrist=wearerWorld.TransformPoint(pose.Global[Palm].TransformPoint({}));
    const auto inward=Cross(SubtractVector(base(0),base(1)),SubtractVector(knuckles,wrist));
    const auto handedness=wearerWorld.LinearDeterminant()<0 ? -1.f : 1.f;
    Closed &= handedness*DotVector(SubtractVector(Target,knuckles),inward)>0;
}

void HandbagDynamics::Constrain(Vec3 anchor) {
    if (Held) { Points[0]=anchor; }
    for (unsigned i=0;i<3;++i) {
        const auto j=(i+1)%3;
        const float wi=Held && i==0 ? 0 : FreeMassInverse[i],wj=Held && j==0 ? 0 : FreeMassInverse[j];
        const auto d=SubtractVector(Points[j],Points[i]);
        const float length=Length(d);
        if (length<1e-7f) { continue; }
        const auto move=ScaleVector(d,(length-RestLengths[i])/(length*(wi+wj)));
        Points[i]=AddVector(Points[i],ScaleVector(move,wi));
        Points[j]=SubtractVector(Points[j],ScaleVector(move,wj));
    }
}

void HandbagDynamics::UpdateTransform() {
    World=Frame()*FromFrame;
    Local=World.InverseAffine();
    const auto& inv=Local.Elements;
    LocalScale=std::max({std::hypot(inv[0],inv[1],inv[2]),std::hypot(inv[4],inv[5],inv[6]),std::hypot(inv[8],inv[9],inv[10])});
    const auto c=World.TransformPoint(Mid(Shell.Min,Shell.Max));
    const auto h=ScaleVector(SubtractVector(Shell.Max,Shell.Min),.5f);
    const auto& m=World.Elements;
    const Vec3 extent{std::abs(m[0])*h.X+std::abs(m[4])*h.Y+std::abs(m[8])*h.Z,
                      std::abs(m[1])*h.X+std::abs(m[5])*h.Y+std::abs(m[9])*h.Z,
                      std::abs(m[2])*h.X+std::abs(m[6])*h.Y+std::abs(m[10])*h.Z};
    WorldBounds={SubtractVector(c,extent),AddVector(c,extent)};
    for (const auto& [a,b]:HandleSegments) {
        for (const auto p:{World.TransformPoint(a),World.TransformPoint(b)}) {
            const auto pad=.008f/LocalScale;
            auto& [lo,hi]=WorldBounds;
            lo={std::min(lo.X,p.X-pad),std::min(lo.Y,p.Y-pad),std::min(lo.Z,p.Z-pad)};
            hi={std::max(hi.X,p.X+pad),std::max(hi.Y,p.Y+pad),std::max(hi.Z,p.Z+pad)};
        }
    }
}

void HandbagDynamics::Step(Vec3 anchor,float dt) {
    PreviousWorld=World;
    const float reach=(Equipping ? .22f : .04f)*(RestLengths[0]+RestLengths[2]);
    Held=Closed && (Held || Length(SubtractVector(Points[0],anchor))<=reach);
    if (Equipping && Held) {
        const auto shift=SubtractVector(anchor,Points[0]);
        for (unsigned i=0;i<3;++i) { Points[i]=Previous[i]=AddVector(Points[i],shift); }
    }
    Equipping=false;
    for (unsigned i=0;i<3;++i) {
        const auto p=Points[i];
        const auto v=ScaleVector(SubtractVector(p,Previous[i]),.992f);
        Previous[i]=p;
        Points[i]=AddVector(AddVector(p,v),{0,-9.80665f*dt*dt,0});
    }
    Finish(anchor);
}

void HandbagDynamics::Finish(Vec3 anchor) {
    for (unsigned pass=0;pass<6;++pass) { Constrain(anchor); }
    UpdateTransform();
    const float lowest=std::min(WorldBounds.Min.Y,Points[0].Y);
    if (!Held && lowest<0) {
        const auto lift=-lowest;
        for (unsigned i=0;i<3;++i) {
            Points[i].Y+=lift;
            Previous[i].Y=Points[i].Y;
            Previous[i]=AddVector(Previous[i],ScaleVector(SubtractVector(Points[i],Previous[i]),.16f));
        }
        UpdateTransform();
    }
}

bool HandbagDynamics::Contact(Vec3 point,float thickness,float inverseMass,Vec3& displacement,Vec3& velocity) {
    const auto p=Local.TransformPoint(point);
    thickness*=LocalScale;
    auto q=p;
    float distance=std::numeric_limits<float>::max();
    bool leather=true;
    for (auto axis:{&Vec3::X,&Vec3::Y,&Vec3::Z}) {
        const float lo=p.*axis-Shell.Min.*axis,hi=Shell.Max.*axis-p.*axis;
        if (lo < -thickness || hi < -thickness) { leather=false; break; }
        if (std::min(lo,hi)<distance) {
            distance=std::min(lo,hi); q=p;
            q.*axis=lo<hi ? Shell.Min.*axis-thickness : Shell.Max.*axis+thickness;
        }
    }
    if (!leather) {
        if (p.Y<Shell.Max.Y-thickness) { return false; }
        const float radius=.006f+thickness;
        float best=radius;
        for (const auto& [a,b]:HandleSegments) {
            const auto axis=SubtractVector(b,a);
            const auto t=std::clamp(DotVector(SubtractVector(p,a),axis)/std::max(1e-8f,DotVector(axis,axis)),0.f,1.f);
            const auto on=AddVector(a,ScaleVector(axis,t)),delta=SubtractVector(p,on);
            const float d=Length(delta);
            if (d>=best) { continue; }
            best=d; q=AddVector(on,ScaleVector(d>1e-6f ? ScaleVector(delta,1/d) : Vec3{0,0,1},radius));
        }
        if (best==radius) { return false; }
    }
    const auto shift=SubtractVector(World.TransformPoint(q),point);
    const auto span=std::max(.001f,Shell.Max.X-Shell.Min.X);
    const float side=std::clamp((p.X-Shell.Min.X)/span,0.f,1.f);
    const float handle=leather ? 0.f : std::clamp((p.Y-Shell.Max.Y)/std::max(.001f,Handle.Y-Shell.Max.Y),0.f,1.f);
    const std::array<float,3> weights{handle,(1-side)*(1-handle),side*(1-handle)};
    const std::array<float,3> mass{Held ? 0.f : FreeMassInverse[0],FreeMassInverse[1],FreeMassInverse[2]};
    float total=inverseMass;
    for (unsigned i=0;i<3;++i) { total+=mass[i]*weights[i]*weights[i]; }
    if (total<=1e-8f) { return false; }
    displacement=ScaleVector(shift,inverseMass/total);
    for (unsigned i=0;i<3;++i) {
        Points[i]=SubtractVector(Points[i],ScaleVector(shift,weights[i]*mass[i]/total));
    }
    velocity=ScaleVector(SubtractVector(World.TransformPoint(q),PreviousWorld.TransformPoint(q)),120.f);
    return true;
}
} // namespace lv::detail
