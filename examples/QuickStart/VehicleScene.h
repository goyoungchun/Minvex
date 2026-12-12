#pragma once

#include "VehicleModels.h"

namespace vehicle {
inline lv::ViewerOptions Options() {
    auto options=studio::Options();
    options.Title="Minvex | Proving ground";
    options.Quality.Overrides.ShadowSourceAngle=8.f;
    return options;
}

// World transforms, +X forward, +Y up, +Z to the driver's right. Wheel order
// is FL, FR, RL, RR for the coupe, front and rear for the motorcycle.
struct Pose {
    lv::Transform Chassis;
    std::array<lv::Transform,4> Wheels;
};
inline Pose Parked(bool bike) {
    Pose pose;
    pose.Chassis.Position.Y=bike ? .54f : .47f;
    if (bike) {
        pose.Wheels[0].Position={.69f,.31f,0};
        pose.Wheels[1].Position={-.69f,.31f,0};
    } else {
        for (int i=0;i<4;++i) { pose.Wheels[i].Position={i<2 ? 1.22f : -1.22f,.33f,i%2 ? .81f : -.81f}; }
    }
    return pose;
}

// A kinematic preview for installations without the dynamics module. It
// integrates a constant-curvature arc and has no tyre or load simulation.
class Preview {
    bool bike_;
    // Integrate the midpoint of the rear axle. Each wheel describes a
    // different arc about the same instantaneous centre of rotation.
    double wheelbase_,rearX_,rearZ_=0,yaw_=0,speed_=0;
    std::array<double,4> roll_{},steer_{};
public:
    explicit Preview(bool bike):bike_(bike),wheelbase_(2*Parked(bike).Wheels[0].Position.X),rearX_(-wheelbase_/2) {}
    void Reset() { *this=Preview(bike_); }
    double Speed() const { return speed_; }
    void Advance(double dt,double throttle,double steering,double brake) {
        const double before=speed_;
        if (speed_*throttle<0) { brake=std::max(brake,std::abs(throttle)); }
        const auto decel=(9*brake+.35)*dt;
        if (!brake) { speed_+=throttle*dt*(bike_ ? 4. : 5.); }
        speed_=std::clamp(speed_-std::clamp(speed_,-decel,decel),-5.,20.);
        const auto ds=(before+speed_)*.5*dt;
        const auto lock=steering*(bike_ ? .38 : .45)/(1+.007*speed_*speed_);
        const auto curvature=std::tan(lock)/wheelbase_;
        const auto turn=ds*curvature;
        const auto chord=std::abs(turn)<1.e-8 ? ds : 2*std::sin(turn*.5)/curvature;
        rearX_+=chord*std::cos(yaw_+turn*.5);
        rearZ_-=chord*std::sin(yaw_+turn*.5);
        yaw_+=turn;
        const auto rest=Parked(bike_);
        for (int i=0;i<(bike_ ? 2 : 4);++i) {
            const auto& p=rest.Wheels[i].Position;
            const auto forward=1+p.Z*curvature;
            const auto left=p.X>0 ? wheelbase_*curvature : 0.;
            steer_[i]=std::atan2(left,forward);
            roll_[i]=std::remainder(roll_[i]-ds*std::hypot(forward,left)/p.Y,2*std::numbers::pi);
        }
    }
    Pose Current() const {
        auto pose=Parked(bike_);
        const auto x=rearX_+wheelbase_*.5*std::cos(yaw_);
        const auto z=rearZ_-wheelbase_*.5*std::sin(yaw_);
        const auto base=lv::Mat4::Translation({float(x),0,float(z)})*lv::Mat4::RotationY(float(yaw_));
        pose.Chassis=lv::DecomposeTRS(base*pose.Chassis.Matrix());
        for (int i=0;i<(bike_ ? 2 : 4);++i) {
            auto& wheel=pose.Wheels[i];
            const auto roll=studio::Rotate({0,0,1},float(roll_[i]));
            wheel=lv::DecomposeTRS(base*wheel.Matrix()*lv::Mat4::RotationY(float(steer_[i]))*lv::Mat4::Rotation(roll));
        }
        return pose;
    }
};

// Keep the visible section of the infinite road near the vehicle, so the
// diagnostic lane repeats without stretching the directional shadow map.
class Course {
    lv::ObjectId floor_{},lane_{},bump_{};
public:
    void Build(lv::Scene& scene,bool bike,bool withBump) {
        using namespace model;
        Parts floor,lane,bump;
        constexpr Color Asphalt{.022f,.037f,.058f,1}, White{.42f,.49f,.56f,1};
        auto& mesh=floor.Batch(Asphalt,.09f,.94f);
        Surface(mesh,48,48,[](float u,float v){return Vec3{44*u-22,0,36*v-18};});
        for (auto& vertex:mesh.Vertices) {
            const auto& pos=vertex.Position;
            const float value=.15f+.85f*std::exp(-.016f*(pos[0]*pos[0]+pos[2]*pos[2]));
            vertex.Color={value,value,value,1};
        }
        // Fade the outer markings into the studio background well before
        // the road section is recycled. This sheet never casts a shadow.
        auto& fade=floor.Batch(studio::Background,0,1);
        Surface(fade,60,60,[](float u,float v){return Vec3{44*u-22,.008f,36*v-18};});
        for (auto& vertex:fade.Vertices) {
            const auto& pos=vertex.Position;
            const auto t=std::clamp((std::hypot(pos[0],pos[2])-4.8f)/8.4f,0.f,1.f);
            vertex.Color[3]=t*t*(3-2*t);
        }
        floor_=floor.Add(scene,"Skid pad");
        auto mist=scene.GetMaterial(floor_,1);
        mist.Shading=lv::ShadingModel::Unlit;
        mist.AlphaBlend=true;
        scene.SetMaterial(floor_,1,mist);
        if (withBump) {
            const float h=bike ? .055f : .06f;
            bump.Box({9,h*.5f,0},{1,h,3.8f},Carbon,.018f);
            for (int i=-4;i<=4;++i) { bump.Box({9,h,.406f*i},{.958f,.003f,.225f},Copper); }
            bump_=bump.Add(scene,"Suspension test");
        }
        for (float s : {-1.f,1.f}) {
            lane.Box({0,.001f,2.38f*s},{35,.002f,.055f},White);
            lane.Box({0,.001f,3.62f*s},{35,.002f,.148f},Blue);
            lane.Box({0,.001f,4*s},{35,.002f,.55f},Carbon);
            for (int i=-5;i<=5;++i) {
                const float x=3.f*i;
                lane.Box({x,.001f,1.78f*s},{1.2f,.002f,.063f},White);
                lane.Box({x,.003f,4*s},{1.50f,.004f,.55f},White);
                lane.Box({x,.001f,2.91f*s},{.074f,.002f,.77f},Copper);
            }
        }
        lane_=lane.Add(scene,"Test lane");
    }
    void Update(lv::Scene& scene,lv::Vec3 p) const {
        scene.SetTransform(floor_,{{p.X,0,p.Z}});
        scene.SetTransform(lane_,{{3*std::round(p.X/3),0,0}});
        scene.SetVisible(lane_,std::abs(p.Z)<13);
        if (bump_) { scene.SetVisible(bump_,std::abs(p.Z)<15 && std::abs(p.X-9)<21); }
    }
};

class Display {
    Course course_;
    lv::ObjectId chassis_{},fork_{};
    std::array<lv::ObjectId,4> wheels_{},calipers_{};
    bool bike_=false;
public:
    void Build(lv::Scene& scene,bool bike,bool withBump=true) {
        bike_=bike;
        studio::Lighting(scene);
        scene.Sun={{bike ? .63f : -.49f,-1,-.68f},{1,.931f,.824f},3.5f,.01f};
        scene.SetEnvironmentLighting({.Intensity=.47f,.Studio=true});
        course_.Build(scene,bike,withBump);
        chassis_=scene.CreateObject(bike ? "Motorcycle" : "Coupe");
        scene.SetUserKey(chassis_,"vehicle.chassis");
        studio::Parts body;
        if (bike) { model::Motorcycle(body); }
        else { model::Coupe(body); }
        const auto coach=body.Add(scene,bike ? "Trellis frame" : "Coachwork",chassis_,{{0,-Parked(bike).Chassis.Position.Y,0}});
        const auto lamps=[&](lv::ObjectId object) {
            const auto& materials=scene.GetObject(object).Model->Materials;
            for (std::size_t i=0;i<materials.size();++i) {
                auto light=materials[i];
                if (light.BaseColor==model::Ice && light.MetallicFactor==0) { light.EmissiveFactor={.64f,.87f,1}; }
                else if (light.BaseColor==model::Red) { light.EmissiveFactor={1,.012f,.001f}; }
                else { continue; }
                light.EmissiveStrength=3;
                scene.SetMaterial(object,i,light);
            }
        };
        lamps(coach);
        if (bike) {
            studio::Parts fork;
            model::Fork(fork);
            fork_=scene.CreateObject("Steering head");
            lamps(fork.Add(scene,"Fork and headlamp",fork_,{{-.69f,-.31f,0}}));
        }
        for (int i=0;i<(bike ? 2 : 4);++i) {
            wheels_[i]=i==0 ? model::Wheel(scene,bike) : scene.AddModel(scene.GetObject(wheels_[0]).Model);
            calipers_[i]=i==0 ? model::Caliper(scene,bike) : scene.AddModel(scene.GetObject(calipers_[0]).Model);
            scene.SetUserKey(wheels_[i],"vehicle.wheel."+std::to_string(i));
        }
        Update(scene,Parked(bike),false);
    }
    void Update(lv::Scene& scene,const Pose& pose,bool chase) const {
        scene.SetTransform(chassis_,pose.Chassis);
        const auto& p=pose.Chassis.Position;
        course_.Update(scene,p);
        const auto chassis=lv::Mat4::Rotation(pose.Chassis.Rotation);
        for (int i=0;i<(bike_ ? 2 : 4);++i) {
            scene.SetTransform(wheels_[i],pose.Wheels[i]);
            // The calipers and fork follow suspension and steering, never spin.
            const auto axle=lv::Mat4::Rotation(pose.Wheels[i].Rotation).TransformPoint({0,0,1});
            const auto local=chassis.InverseAffine().TransformPoint(axle);
            auto steering=lv::DecomposeTRS(chassis*lv::Mat4::RotationY(std::atan2(local.X,local.Z)));
            steering.Position=pose.Wheels[i].Position;
            scene.SetTransform(calipers_[i],steering);
            if (bike_ && i==0) { scene.SetTransform(fork_,steering); }
        }
        const auto dir=lv::Mat4::Rotation(pose.Chassis.Rotation).TransformPoint({1,0,0});
        const float yaw=std::atan2(-dir.Z,dir.X);
        const auto frame=lv::Mat4::Translation({p.X,p.Y,p.Z})*lv::Mat4::RotationY(yaw);
        for (auto& panel:scene.RectLights) {
            panel.Position={p.X-panel.Direction.X,p.Y-panel.Direction.Y,p.Z-panel.Direction.Z};
        }
        lv::Camera camera;
        camera.Cinematic.Vignette=.29f;
        camera.VerticalFovRadians=chase ? .78f : .495f;
        camera.Position=frame.TransformPoint(chase ? (bike_ ? lv::Vec3{-3.14f,1.39f,1.12f} : lv::Vec3{-5,1.91f,1.9f})
                                                  : (bike_ ? lv::Vec3{1.76f,.78f,2.78f} : lv::Vec3{4.18f,1.62f,4.89f}));
        camera.Target=frame.TransformPoint({chase ? .58f : .09f,bike_ ? .045f : .091f,0});
        camera.NearPlane=.04f;
        camera.FarPlane=160;
        scene.MainCamera=camera;
    }
};
} // namespace vehicle
