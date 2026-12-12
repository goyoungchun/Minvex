#pragma once

#include <minvex/HumanAnimation.h>
#include <minvex/Skeleton.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <initializer_list>

namespace wardrobe_fitting {
using namespace lv;
inline constexpr std::array<const char*,3> ClipNames{"Walking","Slow Run","Stand To Sit"};

namespace playback {
// The mannequin keeps the recorded lateral sway and vertical motion. Remove
// only the horizontal travel over a full stride, in the pelvis parent's frame.
inline void InPlace(const SkeletonAsset& skeleton,AnimationClip& clip) {
    const auto pelvis=FindSkeletonJoint(skeleton,"Pelvis");
    const auto rest=ComposePose(skeleton,ReferencePoseBuffer(skeleton));
    const auto parent=skeleton.Joints[pelvis].Parent;
    const auto frame=parent==NoJoint ? Mat4::Identity() : rest.Global[parent];
    for (auto& t:clip.Tracks) {
        if (t.Joint!=pelvis || t.Path!=AnimationPath::Translation || t.Values.size()<2) { continue; }
        const auto point=[&](const auto& v){ return frame.TransformPoint({v[0],v[1],v[2]}); };
        const auto a=point(t.Values.front()), b=point(t.Values.back());
        const auto inv=frame.InverseAffine();
        for (std::size_t i=0;i<t.Values.size();++i) {
            auto p=point(t.Values[i]);
            const auto u=static_cast<float>(t.Times[i]/clip.Duration);
            p=inv.TransformPoint({p.X-u*(b.X-a.X),p.Y,p.Z-u*(b.Z-a.Z)});
            t.Values[i]={p.X,p.Y,p.Z,0};
        }
    }
}

inline float LegHeight(const SkeletonAsset& skeleton,const EvaluatedPose& rest) {
    const auto y=[&](auto name){return rest.Global.at(FindSkeletonJoint(skeleton,name)).TransformPoint({}).Y;};
    return y("Pelvis")-.5f*(y("Toes.L")+y("Toes.R"));
}
// The portable fitting room uses a reduced harmonic fit to the retargeted
// mannequin. There are no source skeletons, forward paths or FBX keyframes.
inline AnimationClip Performance(const ModelAsset& body,unsigned motion) {
    const auto& skeleton=body.Skeleton;
    const auto rest=ComposePose(skeleton,ReferencePoseBuffer(skeleton));
    const float height=LegHeight(skeleton,rest);
    const int frames=std::array{29,22,67}.at(motion);
    AnimationClip clip;
    clip.Name=ClipNames.at(motion);
    clip.Duration=static_cast<float>(frames)/30.f;
    // Periodic gait cycles share their endpoints. The non-repeating sit
    // uses a cosine series so it can settle and hold the final pose.
    constexpr int terms=32;
    std::vector<std::array<float,terms>> basis(frames+1);
    for (int i=0;i<=frames;++i) {
        const double phase=std::numbers::pi*double(i)/frames;
        for (int k=0;k<terms;++k) {
            const auto value=motion==2 ? std::cos(k*phase) :
                k%2 ? std::sin((k+1)*phase) : std::cos(k*phase);
            basis[i][k]=static_cast<float>(value/8192.);
        }
    }
    using Series=std::initializer_list<short>;
    auto apply=[&](const char* bone,Series x,Series y,Series z) {
        const bool translate=bone==nullptr;
        const auto id=FindSkeletonJoint(skeleton,translate?"Pelvis":bone);
        const auto& joint=skeleton.Joints.at(id);
        const auto parent=joint.Parent==NoJoint?Mat4::Identity():rest.Global.at(joint.Parent);
        const auto inv=parent.InverseAffine();
        const auto bind=rest.Global.at(id);
        const auto origin=bind.TransformPoint({});
        auto& track=clip.Tracks.emplace_back();
        track.Joint=id;
        track.Path=translate?AnimationPath::Translation:AnimationPath::Rotation;
        track.Times.reserve(frames+1);
        track.Values.reserve(frames+1);
        for (int i=0;i<=frames;++i) {
            const auto sum=[&](Series coefficients) {
                float result=0;
                unsigned k=0;
                for (short a:coefficients) { result+=a*basis[i].at(k++); }
                return result;
            };
            const Vec3 v{sum(x),sum(y),sum(z)};
            track.Times.push_back(static_cast<float>(i)/30.f);
            if (translate) {
                const auto p=inv.TransformPoint({origin.X+height*v.X,origin.Y+height*v.Y,origin.Z+height*v.Z});
                track.Values.push_back({p.X,p.Y,p.Z,0});
            } else {
                const float angle=std::hypot(v.X,v.Y,v.Z);
                const float scale=angle<1e-6f?.5f:std::sin(angle*.5f)/angle;
                const auto rotation=Mat4::Rotation({v.X*scale,v.Y*scale,v.Z*scale,std::cos(.5f*angle)});
                const auto q=DecomposeTRS(inv*rotation*bind).Rotation;
                track.Values.push_back({q.X,q.Y,q.Z,q.W});
            }
        }
    };
#include "FitPlayback.inl"
    ValidateAnimation(skeleton,clip);
    return clip;
}

inline ModelHandle Prepare(const ModelHandle& model,bool useLocal,std::array<bool,3>& local) {
    auto result=std::make_shared<ModelAsset>(*model);
    std::vector<AnimationClip> selected;
    for (unsigned i=0;i<ClipNames.size();++i) {
        const auto it=std::ranges::find(result->Animations,ClipNames[i],&AnimationClip::Name);
        local[i]=useLocal && it!=result->Animations.end() && it->Duration>0 && !it->Tracks.empty();
        if (local[i]) {
            selected.push_back(std::move(*it));
            if (i!=2) { InPlace(result->Skeleton,selected.back()); }
        } else {
            selected.push_back(Performance(*model,i));
        }
    }
    result->Animations=std::move(selected);
    return result;
}
} // namespace playback
} // namespace wardrobe_fitting
