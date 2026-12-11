#pragma once

#include <minvex/Scene.h>
#include "LapContact.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace wardrobe {

inline constexpr int Width = 1280, Height = 720;
inline constexpr double FrameSeconds = 1.0/60.0;
inline constexpr std::array<float,4> Backdrop{.062f,.083f,.108f,1};
enum class Motion { Run, Sit, Walk };
enum class View { Pattern, Pose, Cloth };

inline double Duration(Motion motion) { return motion == Motion::Walk ? 5.5 : motion == Motion::Run ? 3.5 : 4.0; }

inline std::filesystem::path SourceDirectory(const std::filesystem::path& executable) {
    auto source=lv::FindGarmentSourceDirectory(executable);
    if (source.empty()) {
        const std::filesystem::path configured=
            std::filesystem::path(reinterpret_cast<const char8_t*>(MINVEX_WARDROBE_GARMENTS));
        if (std::filesystem::is_regular_file(configured/lv::GarmentSourceFilename(lv::GarmentStyle::Hoodie))) {
            source=configured;
        }
    }
    return source;
}

inline lv::Camera Camera(bool side, bool controls = false) {
    const float offset = controls ? .42f : 0.f;
    lv::Camera camera;
    camera.Target = {-offset, .91f, offset};
    camera.Position = side ? lv::Vec3{4,.91f,offset} : lv::Vec3{-offset,.91f,4};
    camera.Projection = lv::CameraProjection::Orthographic;
    camera.OrthographicHeight = 2.32f;
    return camera;
}

inline lv::Camera ThreeQuarterCamera(bool controls = false) {
    auto camera = Camera(false,controls);
    camera.Position = {camera.Target.X+1.65f,1.07f,camera.Target.Z+3.6f};
    if (controls) { camera.OrthographicHeight = 2.48f; }
    return camera;
}

struct BodyRig {
    lv::ObjectId Body;
    lv::Transform Station;
    lv::JointId Pelvis;
    lv::Vec3 RestPelvis;
    std::optional<lv::FullBodyIK> Avoidance;
};

inline BodyRig AddBody(lv::Scene& scene,lv::ModelHandle model,lv::HumanPreset preset,float station) {
    const lv::Transform transform{{station,0,-station}};
    const auto body=scene.AddModel(model ? std::move(model) : lv::MakeHumanModel(preset),transform);
    const auto& skeleton=scene.GetObject(body).Model->Skeleton;
    const auto pelvis=lv::FindSkeletonJoint(skeleton,"Pelvis");
    const auto rest=lv::ComposePose(skeleton,lv::ReferencePoseBuffer(skeleton));
    BodyRig rig{body,transform,pelvis,rest.Global[pelvis].TransformPoint({}),{}};
    // Imported bodies may expose only a subset of the Minvex joint chains.
    try { rig.Avoidance=lv::MakeHumanoidIK(skeleton); }
    catch (const std::invalid_argument&) { /* Keep any usable two-bone chains. */ }
    return rig;
}

struct Avatar : BodyRig {
    std::array<lv::ObjectId,2> Garments; // Bottom first so it is the inner layer.
};

struct Outfit {
    lv::GarmentStyle Bottom=lv::GarmentStyle::WideLegJeans;
    lv::GarmentStyle Top=lv::GarmentStyle::Hoodie;
};

inline void ResetBody(lv::Scene& scene,const BodyRig& avatar) {
    scene.GetAnimation(avatar.Body).ResetPose();
    scene.SetTransform(avatar.Body,avatar.Station);
}

enum class HandContacts { AvoidBody, SupportSampledHands, PlaceHandsOnLap };

// Fit the sampled hands to the posed thighs before the clothes see the body.
// Start from the sampled pose so a seek is independent of prior IK results.
inline lv::EvaluatedPose FitHandsToLap(lv::Scene& scene,const BodyRig& avatar,
                                      std::optional<lv::Bounds> obstacle={},HandContacts contacts=HandContacts::AvoidBody) {
    const auto wearer=avatar.Body;
    auto& player=scene.GetAnimation(wearer);
    const auto& model=*player.Model();
    const auto& skeleton=model.Skeleton;
    const auto local=player.EvaluatePoseBeforeIK();
    auto pose=lv::ComposePose(skeleton,local);
    const auto joint=[&](std::string_view name) {
        const auto it=std::ranges::find(skeleton.Joints,name,&lv::SkeletonJoint::Name);
        return it==skeleton.Joints.end() ? lv::NoJoint : static_cast<lv::JointId>(it-skeleton.Joints.begin());
    };
    const auto point=[&](lv::JointId id){return pose.Global[id].TransformPoint({});};
    const bool avoidBody=contacts==HandContacts::AvoidBody;
    const bool placeSeatedHands=contacts==HandContacts::PlaceHandsOnLap;
    const bool alignWithKnee=avoidBody || placeSeatedHands;
    auto rig=avoidBody ? avatar.Avoidance : std::nullopt;
    if (rig && obstacle) { rig->Boxes.push_back(*obstacle); }
    const auto canRotate=[&](lv::JointId id) {
        const auto& bone=skeleton.Joints[id];
        const auto scale=(local.Channels[id]&lv::PoseChannels::Scale)==lv::PoseChannels::None ?
            bone.ReferenceLocal.Scale : local.LocalTransforms[id].Scale;
        return bone.Editable && scale.X>0 && std::abs(scale.Y-scale.X)<=scale.X*1e-5f &&
               std::abs(scale.Z-scale.X)<=scale.X*1e-5f;
    };
    const auto smooth=[](float x) { x=std::clamp(x,0.f,1.f); return x*x*(3-2*x); };
    std::array<lv::TwoBoneIKTarget,2> goals{};
    std::optional<LapContact> lap;
    std::size_t count=0;
    for (const bool left:{true,false}) {
        const auto hip=joint(left ? "Hip.L":"Hip.R"), knee=joint(left ? "Shin.L":"Shin.R");
        const auto arm=joint(left ? "UpperArm.L":"UpperArm.R"), elbow=joint(left ? "Forearm.L":"Forearm.R");
        const auto hand=joint(left ? "Palm.L":"Palm.R");
        if (hip==lv::NoJoint || knee==lv::NoJoint || arm==lv::NoJoint || elbow==lv::NoJoint || hand==lv::NoJoint ||
            skeleton.Joints[hand].Parent!=elbow || skeleton.Joints[elbow].Parent!=arm ||
            !skeleton.Joints[hand].Editable || !canRotate(arm) || !canRotate(elbow)) { continue; }
        const auto a=point(hip),b=point(knee);
        const float dx=b.X-a.X,dz=b.Z-a.Z,span=dx*dx+dz*dz;
        if (span<1e-8f) { continue; }
        const float length=std::hypot(dx,b.Y-a.Y,dz);
        const float support=smooth((std::sqrt(span)/length-.48f)/.37f);
        const float radius=model.Human ? model.Human->Measurements.ThighCm/(200*std::numbers::pi_v<float>) : length*.22f;
        const auto wrist=point(hand);
        // A hanging sleeve needs room beside the hip before the hand moves
        // over the lap. Fade out sideways clearance as the thigh rises.
        auto target=wrist,pole=point(elbow);
        const auto other=joint(left ? "Hip.R":"Hip.L");
        if (avoidBody && support<1 && other!=lv::NoJoint) {
            const auto h=point(other);
            const float width=std::hypot(a.X-h.X,a.Z-h.Z);
            if (width>1e-6f) {
                const float x=(a.X-h.X)/width,z=(a.Z-h.Z)/width;
                const auto side=x*(wrist.X-a.X)+z*(wrist.Z-a.Z);
                const auto front=z*(wrist.X-a.X)-x*(wrist.Z-a.Z);
                const float weight=(1-support)*smooth((a.Y-wrist.Y)/radius)*smooth(side/radius)*
                                   smooth(2-std::abs(front)/radius);
                const float push=weight*std::max(0.f,radius+.29f*length-side);
                target.X+=x*push; target.Z+=z*push;
                // A straight arm can pinch a chest panel between the ribs
                // and upper arm even with a clear wrist. Make room to bend
                // only while the arm hangs close to the side of the trunk.
                const float elbowSide=x*(pole.X-a.X)+z*(pole.Z-a.Z);
                const auto shoulder=point(arm);
                const auto distance=[](lv::Vec3 p,lv::Vec3 q){return std::hypot(p.X-q.X,p.Y-q.Y,p.Z-q.Z);};
                const float reach=distance(wrist,shoulder)/std::max(.001f,distance(wrist,pole)+distance(pole,shoulder));
                const float room=weight*smooth((reach-.90f)/.075f)*std::clamp(2.25f*radius-elbowSide,0.f,.72f*radius);
                target.Y+=room*room/std::max(.001f,.65f*length);
                pole.X+=x*(push+room); pole.Z+=z*(push+room);
            }
        }
        float lift=0;
        // Include finger joints as well as the wrist. Keep the hand orientation
        // so the same lift clears every sample, even with curled fingers.
        for (lv::JointId id=0;avoidBody && support>0 && id<skeleton.Joints.size();++id) {
            auto ancestor=id;
            while (ancestor!=lv::NoJoint && ancestor!=hand) { ancestor=skeleton.Joints[ancestor].Parent; }
            if (ancestor!=hand) { continue; }
            const auto p=point(id);
            const float t=std::clamp(((p.X-a.X)*dx+(p.Z-a.Z)*dz)/span,0.f,1.f);
            const auto distance=std::hypot(p.X-a.X-t*dx,p.Z-a.Z-t*dz);
            const float clearance=radius*(id==hand ? 1.65f : 1.32f);
            if (distance>=clearance) { continue; }
            const float height=std::lerp(a.Y,b.Y,t)+std::sqrt(clearance*clearance-distance*distance);
            const float fade=smooth((clearance-distance)/(.28f*radius));
            lift=std::max(lift,(height-p.Y)*fade);
        }
        target.Y+=lift*support;
        // A passing hand in a running stride is not a resting hand. Require
        // both thighs to support a lap and the sampled wrist to be nearby.
        const auto otherKnee=joint(left ? "Shin.R":"Shin.L");
        if (other!=lv::NoJoint && otherKnee!=lv::NoJoint && support>0) {
            const auto h=point(other),k=point(otherKnee);
            const float seated=support*smooth((std::hypot(k.X-h.X,k.Z-h.Z)/length-.62f)/.28f);
            const auto finger=joint(left ? "Middle1.L":"Middle1.R");
            const auto knuckle=finger==lv::NoJoint ? wrist : point(finger);
            const auto palm=lv::Vec3{std::lerp(wrist.X,knuckle.X,.65f),std::lerp(wrist.Y,knuckle.Y,.65f),
                                     std::lerp(wrist.Z,knuckle.Z,.65f)};
            const auto contact=avoidBody ? wrist : palm;
            const float nearKnee=smooth((.55f*length-std::hypot(contact.X-b.X,contact.Z-b.Z))/(.23f*length))*
                                 smooth((.55f*length-std::abs(contact.Y-b.Y))/(.23f*length));
            const float weight=seated*(placeSeatedHands ? 1.f : nearKnee);
            if (weight>0) {
                const float reach=placeSeatedHands ? .74f : 1.f;
                const float x=alignWithKnee ? weight*(std::lerp(a.X,b.X,reach)-palm.X) : 0.f;
                const float z=alignWithKnee ? weight*(std::lerp(a.Z,b.Z,reach)-palm.Z) : 0.f;
                if (!lap) { lap.emplace(scene,wearer,pose); }
                if (auto correction=lap->Lift(hand,hip,x,z);correction && std::abs(*correction)<.65f*length) {
                    target.X=wrist.X+x;
                    target.Z=wrist.Z+z;
                    // A hand entering the fabric needs clearance as it
                    // arrives, even while the lap support is still fading in.
                    const float clearance=!alignWithKnee && *correction>0 ? smooth(weight/.78f) : weight;
                    target.Y=std::lerp(target.Y,wrist.Y+*correction,clearance);
                    // The real knee tapers much more than its thigh capsule.
                    // Use the measured surface instead of adding both gaps.
                    if (rig) {
                        for (auto& limb:rig->Segments) {
                            if (limb.Start!=elbow && limb.Start!=hand) { continue; }
                            for (const auto& leg:rig->Segments) {
                                if (leg.Start==hip || leg.Start==knee) { limb.Mask&=~leg.Group; }
                            }
                        }
                    }
                    // Keep the underside of the sleeve clear of the lap as
                    // the fingers settle. The wrist stays on its contact.
                    if (alignWithKnee) {
                        const auto slack=std::max(0.f,target.Y+.95f*radius-pole.Y);
                        pole.Y+=weight*slack;
                        pole.X+=weight*slack*(a.X-h.X)/std::max(.001f,std::hypot(a.X-h.X,a.Z-h.Z));
                    }
                }
            }
        }
        if (target.X!=wrist.X || target.Y!=wrist.Y || target.Z!=wrist.Z) {
            goals[count++]={arm,elbow,hand,target,alignWithKnee ? std::optional{pole} : std::nullopt};
        }
    }
    player.SetIKTargets(std::span(goals).first(count));
    if (rig) { player.SetFullBodyIK(*rig); }
    else { player.ClearFullBodyIK(); }
    return pose; // Root motion is sampled before the limb corrections.
}

enum class MotionContacts { AvoidBody, PreserveArms };

inline void SampleInPlace(lv::Scene& scene,const BodyRig& avatar,std::size_t clip,double seconds,
                          MotionContacts contacts=MotionContacts::AvoidBody) {
    auto& player=scene.GetAnimation(avatar.Body);
    if (player.Clip()!=clip) { player.Play(clip); player.Pause(); }
    player.Seek(seconds);
    const bool preserve=contacts==MotionContacts::PreserveArms;
    if (preserve) {
        player.ClearIKTargets();
        player.ClearFullBodyIK();
    }
    const auto pose=preserve ? player.Evaluate() : FitHandsToLap(scene,avatar);
    const auto hips=pose.Global[avatar.Pelvis].TransformPoint({});
    auto transform=avatar.Station;
    transform.Position.X+=avatar.RestPelvis.X-hips.X;
    transform.Position.Z+=avatar.RestPelvis.Z-hips.Z;
    scene.SetTransform(avatar.Body,transform);
}

inline void ApplyMotion(lv::Scene& scene,const BodyRig& avatar,Motion motion,double seconds,bool bag=false) {
    const auto& clips=scene.GetObject(avatar.Body).Model->Animations;
    if (clips.empty()) { return; }
    const auto name=motion==Motion::Run ? "Slow Run" : motion==Motion::Sit ? "Stand To Sit" :
        bag ? "Walking With Shopping Bag" : "Walking";
    auto clip=std::ranges::find(clips,name,&lv::AnimationClip::Name);
    if (clip==clips.end()) { clip=clips.begin(); }
    if (motion!=Motion::Sit && clip->Duration>0) { seconds=std::fmod(seconds,clip->Duration); }
    SampleInPlace(scene,avatar,static_cast<std::size_t>(clip-clips.begin()),seconds);
}

class Wardrobe {
public:
    explicit Wardrobe(lv::Scene& scene,std::filesystem::path sources = {},std::array<lv::ModelHandle,2> bodies = {},
                      Outfit left={},Outfit right={})
        : scene_(scene),sources_(std::move(sources)) {
        scene_.Sun = {{-.45f,-.65f,-.61f},{1,.94f,.85f},.88f,.36f};
        avatars_[0] = AddAvatar(lv::HumanPreset::Male,-.77f,std::move(bodies[0]),left);
        avatars_[1] = AddAvatar(lv::HumanPreset::Female,.77f,std::move(bodies[1]),right);
    }

    void Reset(Motion motion, View view, bool sharedLayers = true) {
        for (const auto& avatar : avatars_) {
            ResetBody(scene_,avatar);
            for (const auto id : avatar.Garments) {
                auto spec = scene_.GetObject(id).Model->Garment->Spec;
                spec.Fit.SimulateCloth = view == View::Cloth;
                scene_.SetGarment(id,spec);
                if (view == View::Cloth) {
                    scene_.ResetCloth(id);
                    lv::ClothEnvironment environment;
                    environment.GroundHeight = 0.f;
                    environment.CollideWithInnerGarments = id == avatar.Garments[1];
                    environment.ShareLayerCorrection = sharedLayers;
                    scene_.SetClothEnvironment(id,environment);
                }
            }
        }
        if (view != View::Pattern) { Pose(motion,0); }
        if (view == View::Cloth) {
            for (int frame = 0; frame < 42; ++frame) { scene_.UpdateCloth(FrameSeconds); }
        }
    }

    void Pose(Motion motion, double seconds) {
        for (const auto& avatar : avatars_) { ApplyMotion(scene_,avatar,motion,seconds); }
    }

    const std::array<Avatar,2>& Avatars() const { return avatars_; }

    lv::GarmentSpec Spec(lv::GarmentStyle style) {
        lv::GarmentSpec spec;
        spec.Style=style;
        if (!sources_.empty()) { spec.Source=assets_.LoadModel(sources_/lv::GarmentSourceFilename(style)); }
        return spec;
    }

private:
    Avatar AddAvatar(lv::HumanPreset preset, float station,lv::ModelHandle model,Outfit outfit) {
        auto rig=AddBody(scene_,std::move(model),preset,station);
        const auto body=rig.Body;
        auto spec=Spec(outfit.Bottom);
        spec.ReferenceBody=preset;
        spec.Fit.SimulateCloth = false;
        const auto bottom = scene_.WearGarment(body,spec);
        spec=Spec(outfit.Top);
        spec.ReferenceBody=preset;
        spec.Fit.SimulateCloth = false;
        const auto top = scene_.WearGarment(body,spec);
        return {std::move(rig),{bottom,top}};
    }

    lv::Scene& scene_;
    std::filesystem::path sources_;
    lv::AssetRegistry assets_;
    std::array<Avatar,2> avatars_{};
};
} // namespace wardrobe
