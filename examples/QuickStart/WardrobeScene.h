#pragma once

#include <minvex/Scene.h>

#include <algorithm>
#include <array>
#include <cmath>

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
};

inline BodyRig AddBody(lv::Scene& scene,lv::ModelHandle model,lv::HumanPreset preset,float station) {
    const lv::Transform transform{{station,0,-station}};
    const auto body=scene.AddModel(model ? std::move(model) : lv::MakeHumanModel(preset),transform);
    const auto& skeleton=scene.GetObject(body).Model->Skeleton;
    const auto pelvis=lv::FindSkeletonJoint(skeleton,"Pelvis");
    const auto rest=lv::ComposePose(skeleton,lv::ReferencePoseBuffer(skeleton));
    return {body,transform,pelvis,rest.Global[pelvis].TransformPoint({})};
}

struct Avatar : BodyRig {
    std::array<lv::ObjectId,2> Garments; // Jeans first so they are the inner layer.
};

inline void ResetBody(lv::Scene& scene,const BodyRig& avatar) {
    scene.GetAnimation(avatar.Body).ResetPose();
    scene.SetTransform(avatar.Body,avatar.Station);
}

inline void SampleInPlace(lv::Scene& scene,const BodyRig& avatar,std::size_t clip,double seconds) {
    auto& player=scene.GetAnimation(avatar.Body);
    if (player.Clip()!=clip) { player.Play(clip); player.Pause(); }
    player.Seek(seconds);
    const auto hips=player.Evaluate().Global[avatar.Pelvis].TransformPoint({});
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
    explicit Wardrobe(lv::Scene& scene,std::filesystem::path sources = {},std::array<lv::ModelHandle,2> bodies = {})
        : scene_(scene),sources_(std::move(sources)) {
        scene_.Sun = {{-.45f,-.65f,-.61f},{1,.94f,.85f},.88f,.36f};
        avatars_[0] = AddAvatar(lv::HumanPreset::Male,-.77f,std::move(bodies[0]));
        avatars_[1] = AddAvatar(lv::HumanPreset::Female,.77f,std::move(bodies[1]));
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
    Avatar AddAvatar(lv::HumanPreset preset, float station,lv::ModelHandle model) {
        auto rig=AddBody(scene_,std::move(model),preset,station);
        const auto body=rig.Body;
        auto spec=Spec(lv::GarmentStyle::WideLegJeans);
        spec.ReferenceBody=preset;
        spec.Fit.SimulateCloth = false;
        const auto jeans = scene_.WearGarment(body,spec);
        spec=Spec(lv::GarmentStyle::Hoodie);
        spec.ReferenceBody=preset;
        spec.Fit.SimulateCloth = false;
        const auto hoodie = scene_.WearGarment(body,spec);
        return {std::move(rig),{jeans,hoodie}};
    }

    lv::Scene& scene_;
    std::filesystem::path sources_;
    lv::AssetRegistry assets_;
    std::array<Avatar,2> avatars_{};
};
} // namespace wardrobe
