#pragma once

#include "Studio.h"
#include "WardrobeFittingScene.h"

namespace fitting {
using namespace lv;

inline float GroundHeight(const Scene& scene,ObjectId wearer,ObjectId shoes) {
    return .001f-scene.GetModelBounds(shoes ? shoes : wearer).Min.Y;
}

// Start the hanging bag upright in the hand, then leave the handle constraint
// and swing to the scene's handbag simulation. Keep the clip's arm swing.
inline void HoldBag(Scene& scene,ObjectId wearer,ObjectId bag,bool standing) {
    const auto& skeleton=scene.GetObject(wearer).Model->Skeleton;
    const auto rest=ComposePose(skeleton,ReferencePoseBuffer(skeleton));
    const auto rotate=[&](const std::string& name,float pitch,float roll,float yaw=0.f) {
        const wardrobe_fitting::JointRotation joint(skeleton,rest,name.c_str());
        auto local=joint.Rest;
        local.Rotation=joint.At(pitch,roll,yaw);
        scene.GetAnimation(wearer).SetJointOverride(joint.Id,local);
    };
    if (standing) {
        rotate("UpperArm.R",-4,71);
        rotate("Forearm.R",0,0,11);
    }
    for (const auto finger:{"Index","Middle","Ring","Pinky"}) {
        for (int i:{1,2,3}) { rotate(std::string(finger)+std::to_string(i)+".R",0,i==1?50.f:76.f); }
    }
    const auto pose=scene.EvaluatePose(wearer);
    const auto palm=FindSkeletonJoint(skeleton,"Palm.R");
    const auto knuckle=pose.Global[FindSkeletonJoint(skeleton,"Middle1.R")].TransformPoint({});
    const auto& [lo,hi]=scene.GetObject(bag).Model->ModelBounds;
    const auto offset=Mat4::Translation({-.5f*(lo.X+hi.X),-hi.Y,-.5f*(lo.Z+hi.Z)});
    const auto desired=Mat4::Translation(knuckle)*Mat4::RotationY(studio::Pi*.5f)*offset;
    scene.SetTransform(bag,DecomposeTRS(desired*rest.Global[palm]*pose.Global[palm].InverseAffine()));
}

// Only B moves. Keep the reference mannequin and its cloth out of the simulation.
class FittingMotion {
    wardrobe::BodyRig rig_{};
    unsigned motion_=0;
    double time_=0,duration_=0;
    bool playing_=false;
    std::array<bool,3> local_{};
    ObjectId stool_=NoObject,bag_=NoObject;

    static ObjectId AddStool(Scene& scene) {
        studio::Parts parts;
        constexpr studio::Color brass{.76f,.44f,.16f,1},walnut{.26f,.119f,.056f,1};
        parts.Cylinder({0,.013f,0},.092f,.026f,brass,.75f,.31f,{},.009f);
        parts.Cylinder({0,.042f,0},.076f,.036f,walnut,.08f,.38f,{},.009f);
        parts.Cylinder({0,.195f,0},.039f,.288f,brass,.78f,.32f);
        parts.Cylinder({0,.316f,0},.088f,.044f,walnut,.04f,.44f,{},.008f);
        parts.Cylinder({0,.347f,0},.176f,.032f,walnut,.05f,.47f,{},.009f);
        parts.Cylinder({0,.365f,0},.181f,.008f,brass,.77f,.34f,{},.003f);
        parts.Cylinder({0,.394f,0},.184f,.052f,{.064f,.132f,.143f,1},0,.67f,{},.019f);
        const auto id=parts.Add(scene,"Walnut fitting stool");
        scene.SetUserKey(id,"studio.stool");
        return id;
    }
    // Measure the seated skin over the cushion in the final pose. The seat
    // stays still while the hips move backwards and down towards it.
    void PlaceStool(Scene& scene,ObjectId shoes) {
        if (!stool_) { stool_=AddStool(scene); }
        auto& player=scene.GetAnimation(rig_.Body);
        player.Play(2);
        player.Pause();
        player.Seek(duration_);
        const auto pose=scene.EvaluatePose(rig_.Body);
        const auto hip=pose.Global[rig_.Pelvis].TransformPoint({});
        const Vec3 center{hip.X,0,hip.Z+.12f*rig_.RestPelvis.Y};
        const auto& model=*scene.GetObject(rig_.Body).Model;
        const auto& skin=model.Skins.front();
        std::vector<Mat4> palette;
        for (std::size_t i=0;i<skin.Joints.size();++i) {
            palette.push_back(pose.Global[skin.Joints[i]]*skin.InverseBindMatrices[i]);
        }
        float height=rig_.RestPelvis.Y;
        for (const auto& v:model.Meshes.front().Primitives.front().Geometry.Vertices) {
            Vec3 p{};
            for (std::size_t i=0;i<v.Weights.size();++i) {
                if (v.Weights[i]==0) { continue; }
                const auto q=palette[v.Joints[i]].TransformPoint({v.Position[0],v.Position[1],v.Position[2]});
                p.X+=q.X*v.Weights[i];
                p.Y+=q.Y*v.Weights[i];
                p.Z+=q.Z*v.Weights[i];
            }
            if (std::hypot(p.X-center.X,p.Z-center.Z)<.17f) { height=std::min(height,p.Y); }
        }
        auto seat=rig_.Station;
        seat.Position=rig_.Station.Matrix().TransformPoint(center);
        seat.Scale.Y=(height+GroundHeight(scene,rig_.Body,shoes)+.004f)/.42f;
        scene.SetTransform(stool_,seat);
    }
    void Sample(Scene& scene,ObjectId shoes) const {
        auto& player=scene.GetAnimation(rig_.Body);
        if (player.Clip()!=motion_-1) { player.Play(motion_-1); player.Pause(); }
        player.Seek(time_);
        player.ClearIKTargets();
        // The stride's net travel was removed in model space. The sit keeps
        // its actual step back, including the turn and weight transfer.
        auto transform=rig_.Station;
        transform.Position.Y=GroundHeight(scene,rig_.Body,shoes);
        scene.SetTransform(rig_.Body,transform);
        if (motion_!=3) { return; }
        const auto& skeleton=scene.GetObject(rig_.Body).Model->Skeleton;
        if (!wardrobe::HasLapSupport(skeleton,player.Evaluate())) { return; }
        auto plan=wardrobe::PlanHandsOnLap(scene,rig_,wardrobe::HandContacts::SupportSampledHands,{},true);
        if (bag_) {
            const auto palm=FindSkeletonJoint(skeleton,"Palm.R");
            std::erase_if(plan.Targets,[&](const auto& target){ return target.Tip==palm; });
        }
        player.SetIKTargets(plan.Targets);
    }
public:
    ModelHandle AnimatedBody(const ModelHandle& body) {
        return wardrobe_fitting::playback::Prepare(body,true,local_);
    }
    bool Local(unsigned motion) const { return local_.at(motion-1); }
    void Place(Scene& scene,ObjectId wearer,ObjectId shoes,ObjectId bag,Transform station) {
        bag_=bag;
        const auto& model=*scene.GetObject(wearer).Model;
        const auto& skeleton=model.Skeleton;
        const auto pelvis=FindSkeletonJoint(skeleton,"Pelvis");
        const auto rest=ComposePose(skeleton,ReferencePoseBuffer(skeleton));
        rig_={wearer,station,pelvis,rest.Global[pelvis].TransformPoint({}),{}};
        duration_=model.Animations[motion_-1].Duration;
        scene.GetAnimation(wearer).ResetPose();
        if (motion_==3) { PlaceStool(scene,shoes); }
        Sample(scene,shoes);
    }
    unsigned Motion() const { return motion_; }
    bool Playing() const { return playing_; }
    bool Ended() const { return motion_==3 && time_>=duration_; }
    void Select(Scene& scene,unsigned motion) {
        if (motion>=wardrobe_fitting::MotionLabels.size()) { throw std::invalid_argument("Unknown fitting motion."); }
        if (stool_ && motion!=3) { scene.RemoveObject(stool_); stool_=NoObject; }
        motion_=motion;
        time_=0;
        playing_=motion!=0;
    }
    void Toggle(Scene& scene,ObjectId shoes) {
        if (!motion_) { return; }
        if (Ended()) {
            time_=0;
            Sample(scene,shoes);
            if (bag_) { HoldBag(scene,rig_.Body,bag_,false); }
            scene.ResetOutfitCloth(rig_.Body);
            if (bag_) { scene.UpdateOutfitCloth(rig_.Body,wardrobe::FrameSeconds); }
        }
        playing_=!playing_;
        if (!playing_) { scene.UpdateOutfitCloth(rig_.Body,wardrobe::FrameSeconds); }
    }
    void Tick(Scene& scene,ObjectId shoes,double elapsed) {
        if (!playing_ || !std::isfinite(elapsed) || elapsed<=0) { return; }
        // A slow render must not slow the recording. Bound the cloth step
        // independently, and discard long gaps after the window is suspended.
        const auto step=std::min(elapsed,2*wardrobe::FrameSeconds);
        time_+=std::min(elapsed,.25);
        if (motion_!=3) { time_=std::fmod(time_,duration_); }
        else if (time_+1e-6>=duration_) { time_=duration_; playing_=false; }
        Sample(scene,shoes);
        // Publish a precise frame on pause or arrival. Restore the scene policy
        // even if a cloth update fails, so later edits to A retain their quality.
        struct Restore {
            Scene& Owner;
            bool Refine;
            ~Restore() { Owner.SetClothRenderMeshRefinement(Refine); }
        } restore{scene,scene.GetClothRenderMeshRefinement()};
        if (playing_) { scene.SetClothRenderMeshRefinement(false); }
        scene.UpdateOutfitCloth(rig_.Body,step);
    }
};
} // namespace fitting
