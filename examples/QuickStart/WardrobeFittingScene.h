#pragma once

#include "WardrobeScene.h"
#include <minvex/HumanAnimation.h>

namespace wardrobe_fitting {
using namespace lv;
using Style=GarmentStyle;
inline constexpr std::string_view WearerKey="fitting.wearer";
inline constexpr std::array<const char*,4> SlotKeys{"fitting.top","fitting.bottom","fitting.shoes","fitting.accessory"};

struct Choice {
    const char* Label;
    const char* File;
    Style Pattern;
    GarmentFabric Fabric=GarmentFabric::Standard;
};

inline constexpr std::array Tops{
    Choice{"슬림 티","womens-fitted-t-shirt.glb",Style::FittedTee},
    Choice{"폴로","low-poly-blue-polo-shirt.glb",Style::CrewNeckTee},
    Choice{"후디","white-hoodie.glb",Style::Hoodie},
    Choice{"셔츠","black-dress-shirt.glb",Style::DressShirt}};
inline constexpr std::array Bottoms{
    Choice{"데님 치마","denim-mini-skirt.glb",Style::PleatedSkirt,GarmentFabric::BodyHugging},
    Choice{"와이드진","baggy-wide-leg-jeans.glb",Style::WideLegJeans},
    Choice{"데님 쇼츠","denim-shorts.glb",Style::GymShorts},
    Choice{"롱스커트","long-maxi-skirt.glb",Style::PleatedSkirt}};
inline constexpr std::array Shoes{
    Choice{"스니커즈","white-leather-sneaker.glb",Style::Sneaker},
    Choice{"하이힐","black-high-heel-shoe.glb",Style::HighHeel},
    Choice{"워크부츠","leather-work-boot.glb",Style::Sneaker},
    Choice{"맨발",nullptr,Style::Sneaker}};
inline constexpr std::array Accessories{
    Choice{"없음",nullptr,Style::BaseballCap},
    Choice{"야구 모자","black-baseball-cap.glb",Style::BaseballCap},
    Choice{"안경","black-frame-eyeglasses.glb",Style::Eyeglasses}};
inline constexpr std::array<std::span<const Choice>,4> Choices{Tops,Bottoms,Shoes,Accessories};
inline constexpr std::array<const char*,4> SlotNames{"상의","하의","신발","액세서리"};
inline constexpr std::array<const char*,4> MotionLabels{"서기","걷기","달리기","앉기"};
inline constexpr std::array<const char*,3> ClipNames{"Walking","Slow Run","Stand To Sit"};
inline constexpr std::array Presets{HumanPreset::Female,HumanPreset::Male};

inline Mat4 ParentTransform(const SkeletonAsset& skeleton,const EvaluatedPose& rest,JointId joint) {
    const auto parent=skeleton.Joints[joint].Parent;
    return parent==NoJoint ? Mat4::Identity() : rest.Global.at(parent);
}

// Sample rotations around the model's anatomical axes, then convert them
// into the local frame stored by the animation clip.
class JointRotation {
public:
    JointRotation(const SkeletonAsset& skeleton,const EvaluatedPose& rest,const char* name)
        : Id(FindSkeletonJoint(skeleton,name)), Rest(skeleton.Joints[Id].ReferenceLocal),
          Parent(ParentTransform(skeleton,rest,Id)), Inverse(Parent.InverseAffine()) {
        Parent.Elements[12]=Parent.Elements[13]=Parent.Elements[14]=0;
        Inverse.Elements[12]=Inverse.Elements[13]=Inverse.Elements[14]=0;
    }

    Quaternion At(float pitch,float roll,float yaw=0) const {
        const float radians=std::numbers::pi_v<float>/180.f;
        const float half=.5f*roll*radians;
        const auto z=Mat4::Rotation({0,0,std::sin(half),std::cos(half)});
        return DecomposeTRS(Inverse*Mat4::RotationX(pitch*radians)*z*Mat4::RotationY(yaw*radians)*
                            Parent*Mat4::Rotation(Rest.Rotation)).Rotation;
    }

    JointId Id;
    Transform Rest;
private:
    Mat4 Parent,Inverse;
};

inline PoseAsset Standing(const ModelAsset& model) {
    const auto& skeleton=model.Skeleton;
    const auto rest=ComposePose(skeleton,ReferencePoseBuffer(skeleton));
    PoseAsset pose;
    pose.Name="Standing fitting";
    pose.SkeletonSignature=skeleton.Signature;
    for (const bool left:{true,false}) {
        const JointRotation arm(skeleton,rest,left ? "UpperArm.L" : "UpperArm.R");
        auto local=arm.Rest;
        local.Rotation=arm.At(-4,left ? -71.f : 71.f);
        pose.Joints.push_back({arm.Id,local});
    }
    return pose;
}

inline AnimationClip DemoClip(const ModelAsset& model,unsigned motion) {
    const auto& skeleton=model.Skeleton;
    const auto rest=ComposePose(skeleton,ReferencePoseBuffer(skeleton));
    const bool seated=motion==2, run=motion==1;
    AnimationClip clip;
    clip.Name=ClipNames[motion];
    // The final key uses the same float representation as the clip duration.
    clip.Duration=seated ? 2.4f : run ? .68f : 1.16f;
    constexpr int samples=24;
    const auto pelvis=FindSkeletonJoint(skeleton,"Pelvis");
    const auto pelvisRest=skeleton.Joints[pelvis].ReferenceLocal;
    const auto hips=rest.Global[pelvis].TransformPoint({});
    const auto parent=ParentTransform(skeleton,rest,pelvis).InverseAffine();
    AnimationTrack height;
    height.Joint=pelvis;
    height.Path=AnimationPath::Translation;
    const auto bend=[](float phase) {
        const float t=std::clamp((phase-.12f)/.72f,0.f,1.f);
        return t*t*(3-2*t);
    };
    for (int i=0;i<=samples;++i) {
        const float phase=float(i)/samples;
        const float sink=seated ? -.38f*hips.Y*bend(phase) :
            (run ? .027f : .013f)*std::cos(phase*4*std::numbers::pi_v<float>);
        const auto position=parent.TransformPoint({hips.X,hips.Y+sink,hips.Z});
        height.Times.push_back(static_cast<float>(phase*clip.Duration));
        height.Values.push_back({pelvisRest.Position.X,position.Y,pelvisRest.Position.Z,0});
    }
    clip.Tracks.push_back(std::move(height));
    for (const bool left:{true,false}) {
        const std::array names=left ? std::array{"Hip.L","Shin.L","Foot.L","UpperArm.L","Forearm.L"}
                                   : std::array{"Hip.R","Shin.R","Foot.R","UpperArm.R","Forearm.R"};
        const float side=left ? 1.f : -1.f;
        for (std::size_t j=0;j<names.size();++j) {
            const JointRotation joint(skeleton,rest,names[j]);
            AnimationTrack track;
            track.Joint=joint.Id;
            track.Path=AnimationPath::Rotation;
            for (int i=0;i<=samples;++i) {
                const float phase=float(i)/samples;
                const float angle=phase*2*std::numbers::pi_v<float>;
                const float stride=side*std::cos(angle), lift=std::max(0.f,side*std::sin(angle));
                const float sit=bend(phase);
                const std::array pitch=seated ? std::array{-83*sit,92*sit,-9*sit,-4-18*sit,0.f} :
                    std::array{-(run ? 36.f : 23.f)*stride,5+(run ? 62.f : 37.f)*lift,
                               -lift*(run ? 23.f : 13.f),(run ? 27.f : 18.f)*stride-4,0.f};
                // Lower the upper arm before its sagittal swing. The forearm
                // reaches forward about the transverse axis of the T-pose,
                // which lowers with the shoulder and becomes the elbow hinge.
                const float adduction=seated ? 71+21*sit : (run ? 82.f : 79.f)-2*stride;
                const float flex=seated ? 9+40*sit : run ? 77-13*stride : 18-8*stride;
                const auto q=joint.At(pitch[j],j==3 ? -side*adduction : 0.f,j==4 ? -side*flex : 0.f);
                track.Times.push_back(static_cast<float>(phase*clip.Duration));
                track.Values.push_back({q.X,q.Y,q.Z,q.W});
            }
            clip.Tracks.push_back(std::move(track));
        }
        for (const std::string_view finger:{"Index","Middle","Ring","Pinky"}) {
            for (const int segment:{1,2,3}) {
                const auto name=std::string(finger)+std::to_string(segment)+(left ? ".L" : ".R");
                const JointRotation joint(skeleton,rest,name.c_str());
                const float curl=seated ? 7.f : run ? (segment==1 ? 28.f : 33.f) : 13.f;
                const auto q=joint.At(0,-side*curl);
                const std::array value{q.X,q.Y,q.Z,q.W};
                clip.Tracks.push_back({joint.Id,AnimationPath::Rotation,AnimationInterpolation::Linear,
                                       {0.f,static_cast<float>(clip.Duration)},{value,value}});
            }
        }
    }
    return clip;
}

inline ModelHandle BodyWithMotions(HumanPreset preset,bool useExternal,bool& authoredSitting,const HumanAnimationPackHandle& pack) {
    auto body=std::make_shared<ModelAsset>(*WithHumanAnimations(MakeHumanModel(preset),pack));
    std::vector<AnimationClip> clips;
    for (unsigned i=0;i<ClipNames.size();++i) {
        const auto source=std::ranges::find(body->Animations,ClipNames[i],&AnimationClip::Name);
        const bool authored=useExternal && source!=body->Animations.end() && source->Duration>0;
        if (i==2) { authoredSitting=authored; }
        clips.push_back(authored ? *source : DemoClip(*body,i));
    }
    body->Animations=std::move(clips);
    return body;
}

class FittingScene {
public:
    FittingScene(Scene& scene,std::filesystem::path sources,bool precise,bool useExternal,HumanAnimationPackHandle pack={})
        : scene_(scene),sources_(std::move(sources)),precise_(precise),
          bodies_{BodyWithMotions(Presets[0],useExternal,authoredSitting_[0],pack),
                  BodyWithMotions(Presets[1],useExternal,authoredSitting_[1],pack)},
          rig_(wardrobe::AddBody(scene_,bodies_[0],Presets[0],0)) {
        if (sources_.empty()) { throw std::runtime_error("The bundled garment directory could not be found."); }
        scene_.SetName(rig_.Body,"Fitting character");
        scene_.SetUserKey(rig_.Body,std::string(WearerKey));
        scene_.SetClothRenderMeshRefinement(precise);
        scene_.Sun={{-.39f,-.75f,-.54f},{1,.96f,.9f},1.27f,.48f};
        scene_.MainCamera=wardrobe::ThreeQuarterCamera();
        scene_.MainCamera.OrthographicHeight=2.18f;
        Stand();
        for (const auto slot:{1u,0u,2u,3u}) { Equip(slot,selected_[slot]); }
    }

    void Tick(double elapsed) {
        const auto step=std::clamp(elapsed,0.,2*wardrobe::FrameSeconds);
        if ((!playing_ && !settling_) || step<=0) { return; }
        if (playing_) {
            const auto duration=bodies_[preset_]->Animations[motion_-1].Duration;
            time_+=step;
            if (motion_==3) {
                time_=std::min(time_,duration);
                if (time_>=duration) { playing_=false; settling_=12; }
            } else { time_=std::fmod(time_,duration); }
            Sample();
        }
        // Keep playback light. Once the character has stopped, publish one
        // precise contact frame so close-fitting shoulders can be inspected.
        const bool reviewPose=!precise_ && !playing_ && settling_==1;
        if (reviewPose) { scene_.SetClothRenderMeshRefinement(true); }
        if (motion_==3 && lapSupport_) {
            const auto hands=authoredSitting_[preset_] ? wardrobe::HandContacts::SupportSampledHands :
                wardrobe::HandContacts::PlaceHandsOnLap;
            scene_.UpdateClothWithArmIK(step,rig_.Body,[&](const Scene& scene) {
                return wardrobe::PlanHandsOnLap(scene,rig_,hands,{},true).Targets;
            });
        } else {
            scene_.UpdateCloth(step);
        }
        if (reviewPose) { scene_.SetClothRenderMeshRefinement(false); }
        if (settling_) { --settling_; }
    }

    ObjectId Wearer() const { return rig_.Body; }
    const auto& Garments() const { return garments_; }
    const auto& Selections() const { return selected_; }
    unsigned Preset() const { return preset_; }
    unsigned Motion() const { return motion_; }
    bool Playing() const { return playing_; }
    bool Ended() const { return motion_==3 && time_>=bodies_[preset_]->Animations[2].Duration; }
    bool Precise() const { return precise_; }
    const auto& AuthoredSitting() const { return authoredSitting_; }

    void SelectBody(unsigned preset) {
        if (preset>=Presets.size()) { throw std::invalid_argument("Unknown fitting body."); }
        ChangeBody(preset);
        ResetFabric();
    }

    void SelectGarment(unsigned slot,unsigned option) {
        if (slot>=Choices.size() || option>=Choices[slot].size()) {
            throw std::invalid_argument("Unknown fitting garment.");
        }
        if (selected_[slot]!=option) { Equip(slot,option); }
    }

    void SelectMotion(unsigned motion) {
        if (motion>=MotionLabels.size()) { throw std::invalid_argument("Unknown fitting motion."); }
        motion_=motion;
        time_=0;
        playing_=motion!=0;
        Stand();
        if (playing_) { Sample(); }
        ResetFabric();
    }

    void TogglePlayback() {
        if (!motion_) { return; }
        if (!playing_ && Ended()) { time_=0; }
        playing_=!playing_;
        if (!playing_) { settling_=12; }
    }

    void SetPrecise(bool enabled) {
        precise_=enabled;
        scene_.SetClothRenderMeshRefinement(enabled);
        settling_=12;
    }

private:
    void Stand() {
        wardrobe::ResetBody(scene_,rig_);
        scene_.GetAnimation(rig_.Body).ApplyPose(Standing(*bodies_[preset_]));
    }

    void Sample() {
        auto& player=scene_.GetAnimation(rig_.Body);
        if (player.Clip()!=motion_-1) { player.ClearOverrides(); }
        const auto pose=wardrobe::SampleInPlace(scene_,rig_,motion_-1,time_,wardrobe::MotionContacts::PreserveArms);
        lapSupport_=motion_==3 && wardrobe::HasLapSupport(bodies_[preset_]->Skeleton,pose);
    }

    void Equip(unsigned slot,unsigned option) {
        const auto& choice=Choices[slot][option];
        auto& id=garments_[slot];
        if (!choice.File) {
            if (id) { scene_.RemoveObject(id); id=NoObject; }
        } else {
            GarmentSpec spec;
            spec.Style=choice.Pattern;
            spec.Source=assets_.LoadModel(sources_/choice.File);
            spec.Fit.Fabric=choice.Fabric;
            if (id) { scene_.SetGarment(id,spec); }
            else {
                id=scene_.WearGarment(rig_.Body,spec);
                scene_.SetUserKey(id,SlotKeys[slot]);
            }
            scene_.SetName(id,choice.Label);
        }
        selected_[slot]=option;
        settling_=32;
    }

    void ChangeBody(unsigned preset) {
        if (preset==preset_) { return; }
        scene_.SetModel(rig_.Body,bodies_[preset]);
        preset_=preset;
        const auto& skeleton=bodies_[preset_]->Skeleton;
        const auto rest=ComposePose(skeleton,ReferencePoseBuffer(skeleton));
        rig_.Pelvis=FindSkeletonJoint(skeleton,"Pelvis");
        rig_.RestPelvis=rest.Global[rig_.Pelvis].TransformPoint({});
        rig_.Avoidance=MakeHumanoidIK(skeleton);
        Stand();
        if (motion_) {
            time_=std::min(time_,bodies_[preset_]->Animations[motion_-1].Duration);
            Sample();
        }
    }

    void ResetFabric() {
        for (auto id:garments_) {
            if (id && scene_.GetClothSurface(id)) { scene_.ResetCloth(id); }
        }
        settling_=32;
    }

    Scene& scene_;
    std::filesystem::path sources_;
    bool precise_;
    AssetRegistry assets_;
    std::array<bool,2> authoredSitting_{};
    std::array<ModelHandle,2> bodies_;
    wardrobe::BodyRig rig_;
    std::array<ObjectId,4> garments_{};
    std::array<unsigned,4> selected_{0,0,0,0};
    unsigned preset_=0,motion_=0,settling_=0;
    double time_=0;
    bool playing_=false;
    bool lapSupport_=false;
};
} // namespace wardrobe_fitting
