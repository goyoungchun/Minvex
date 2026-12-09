#pragma once

#include <minvex/Scene.h>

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

inline float Ease(double time, double begin, double end) {
    const float t = static_cast<float>(std::clamp((time-begin)/(end-begin),0.0,1.0));
    return t*t*(3-2*t);
}

inline lv::Quaternion Rotation(lv::Vec3 axis, float degrees) {
    const float angle = degrees*(std::numbers::pi_v<float>/360);
    const float s = std::sin(angle);
    return {axis.X*s,axis.Y*s,axis.Z*s,std::cos(angle)};
}

inline lv::Quaternion Multiply(lv::Quaternion a, lv::Quaternion b) {
    return {a.W*b.X+a.X*b.W+a.Y*b.Z-a.Z*b.Y, a.W*b.Y-a.X*b.Z+a.Y*b.W+a.Z*b.X,
            a.W*b.Z+a.X*b.Y-a.Y*b.X+a.Z*b.W, a.W*b.W-a.X*b.X-a.Y*b.Y-a.Z*b.Z};
}

struct BodyRig {
    lv::ObjectId Body;
    lv::Transform Station;
    lv::EvaluatedPose Reference;
};

inline BodyRig AddBody(lv::Scene& scene,lv::ModelHandle model,lv::HumanPreset preset,float station) {
    const lv::Transform transform{{station,0,-station}};
    const auto body=scene.AddModel(model ? std::move(model) : lv::MakeHumanModel(preset),transform);
    const auto& skeleton=scene.GetObject(body).Model->Skeleton;
    return {body,transform,lv::ComposePose(skeleton,lv::ReferencePoseBuffer(skeleton))};
}

struct Avatar : BodyRig {
    std::array<lv::ObjectId,2> Garments; // Jeans first so they are the inner layer.
};

inline void ApplyMotion(lv::Scene& scene,const BodyRig& avatar,Motion motion,double seconds,float armsDown=1,bool grip=false) {
    const auto& skeleton=scene.GetObject(avatar.Body).Model->Skeleton;
    lv::PoseAsset pose;
    pose.SkeletonSignature=skeleton.Signature;
    pose.Joints.reserve(11);
    const auto rotate=[&](std::string_view name,float x,float y,float z) {
        const auto index=lv::FindSkeletonJoint(skeleton,name);
        const auto& joint=skeleton.Joints[index];
        const auto inverse=avatar.Reference.Global[joint.Parent].InverseAffine();
        const auto origin=inverse.TransformPoint({});
        const auto axis=[&](lv::Vec3 a) {
            const auto p=inverse.TransformPoint(a);
            return lv::Vec3{p.X-origin.X,p.Y-origin.Y,p.Z-origin.Z};
        };
        auto local=joint.ReferenceLocal;
        local.Rotation=Multiply(Multiply(Rotation(axis({1,0,0}),x),
            Multiply(Rotation(axis({0,1,0}),y),Rotation(axis({0,0,1}),z))),local.Rotation);
        pose.Joints.push_back({index,local});
    };
    const auto fade=[&](double ramp,double end) {
        return Ease(seconds,0,ramp)*(1-Ease(seconds,end,Duration(motion)));
    };
    const float walk=motion==Motion::Walk ? fade(.48,4.9) : 0;
    const float run=motion==Motion::Run ? fade(.42,2.95) : 0;
    const float sit=motion==Motion::Sit ? Ease(seconds,.15,1.25)*(1-Ease(seconds,2.7,3.95)) : 0;
    const float phase=static_cast<float>(seconds)*(2*std::numbers::pi_v<float>*(motion==Motion::Walk ? .92f : 1.62f));
    rotate("Chest",2*walk+13*run+13*sit+23*std::sin(std::numbers::pi_v<float>*sit),(5*walk+11*run)*std::sin(phase),0);
    constexpr std::array upper{"UpperArm.L","UpperArm.R"},forearm{"Forearm.L","Forearm.R"};
    constexpr std::array hip{"Hip.L","Hip.R"},shin{"Shin.L","Shin.R"},foot{"Foot.L","Foot.R"};
    for (std::size_t i=0;i<upper.size();++i) {
        const float sign=i==0 ? 1.f : -1.f;
        const float swing=sign*std::sin(phase);
        const float flex=std::max(0.f,-sign*std::cos(phase));
        const float thigh=walk*(-3-19*swing)+run*(-12-39*swing)-80*sit;
        const float knee=walk*(5+28*flex*flex)+run*(15+69*flex*flex)+91*sit;
        rotate(upper[i],14*walk*swing+run*(-7+34*swing)-37*sit,0,-sign*58*armsDown);
        rotate(forearm[i],0,-sign*(12*armsDown+walk*(9+6*swing)+run*(62+13*swing)+48*sit),0);
        rotate(hip[i],thigh,0,0);
        rotate(shin[i],knee,0,0);
        rotate(foot[i],-.42f*(thigh+knee),0,0);
    }
    auto& player=scene.GetAnimation(avatar.Body);
    if (grip) {
        // Curl towards the palm in the model's reference space. A rig without
        // articulated fingers can play the body animation with an open hand.
        for (const auto digit:{"Index","Middle","Ring","Pinky","Thumb"}) {
            const bool thumb=std::string_view(digit)=="Thumb";
            for (int n=1;n<=3;++n) {
                const auto name=std::string(digit)+std::to_string(n)+".R";
                if (std::ranges::find(skeleton.Joints,name,&lv::SkeletonJoint::Name)!=skeleton.Joints.end()) {
                    rotate(name,thumb ? 22.f : 0.f,thumb ? -24.f : 0.f,thumb ? 27.f : n==1 ? 50.f : 76.f);
                }
            }
        }
    }
    player.ApplyPose(pose);
    auto transform=avatar.Station;
    if (seconds>0) {
        const auto evaluated=player.Evaluate();
        const auto lowest=[&](const lv::EvaluatedPose& current) {
            const auto height=[&](std::string_view name) {
                return current.Global[lv::FindSkeletonJoint(skeleton,name)].TransformPoint({}).Y;
            };
            return std::min({height("Toes.L"),height("Toes.R"),height("Foot.L")-.085f,height("Foot.R")-.085f});
        };
        const float swing=std::sin(phase);
        transform.Position.Y=lowest(avatar.Reference)-lowest(evaluated)+(.016f*walk+.045f*run)*swing*swing;
    }
    if (transform.Position.Y!=scene.GetObject(avatar.Body).LocalTransform.Position.Y) {
        scene.SetTransform(avatar.Body,transform);
    }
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
            ApplyMotion(scene_,avatar,motion,0,0);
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
        if (view == View::Cloth) {
            for (int frame = 1; frame <= 42; ++frame) {
                Pose(motion,0,Ease(frame,0,27));
                scene_.UpdateCloth(FrameSeconds);
            }
        } else {
            Pose(motion,0,view == View::Pattern ? 0.f : 1.f);
        }
    }

    void Pose(Motion motion, double seconds, float armsDown = 1) {
        for (const auto& avatar : avatars_) { ApplyMotion(scene_,avatar,motion,seconds,armsDown); }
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
