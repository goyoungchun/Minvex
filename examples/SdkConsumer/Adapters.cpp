#include <minvex/ReviewPlugins.h>
#ifdef MINVEX_ADAPTER_ROBOTICS
#include <minvex/DynamicsPlugins.h>
#endif
#include <array>
#include <cmath>
#include <iostream>
#include <numbers>
#include <stdexcept>

namespace {
using namespace lv;
void Check(bool ok,const char* message) {
    if (!ok) throw std::runtime_error(message);
}
void Near(double a,double b,double tolerance=1e-8) {
    Check(std::abs(a-b)<=tolerance,"Direct and registered outputs differ.");
}
template<class T> T Require(Result<T> result) {
    if (!result) throw std::runtime_error(result.Error().Message);
    return std::move(result).Value();
}

void Replay(const std::filesystem::path& assets) {
    // Rebind the two sample channels to the two editable bones in the small SDK rig.
    AssetRegistry models;
    const auto rig=models.LoadModel(assets/"AnimatedRibbon.gltf");
    auto data=Require(LoadRobotRecording(assets/"RobotArm.mvxreplay.json"));
    data.Joints.at(0).Node="Hip";
    data.Joints.at(1).Node="Tip";
    Scene direct,scene;
    auto a=direct.AddModel(rig),b=scene.AddModel(rig);
    direct.SetUserKey(a,"arm");
    scene.SetUserKey(b,"arm");
    RobotReplay reference(direct,data);
    const auto joint=FindSkeletonJoint(rig->Skeleton,"Tip");
    double seconds=0,current=0;
    std::optional<std::size_t> active;
    PluginRegistry registry(scene);
    Require(registry.Register(MakeRobotReplayPlugin("demo",data,[&](const RobotReplay& r) {
        seconds=r.Time();
        current=r.Sensors()[0];
        active=r.ActiveEvent();
    })));
    Require(registry.Start());
    const auto compare=[&](double time) {
        reference.Seek(time);
        Near(seconds,reference.Time());
        Near(current,reference.Sensors()[0]);
        Check(active==reference.ActiveEvent(),"Replay event mismatch.");
        auto pose=scene.GetAnimation(b).EvaluatePose().LocalTransforms[joint].Rotation;
        auto expected=direct.GetAnimation(a).EvaluatePose().LocalTransforms[joint].Rotation;
        Near(pose.Z,expected.Z);
        Near(pose.W,expected.W);
        return 360*std::atan2(pose.Z,pose.W)/std::numbers::pi;
    };
    Require(registry.Post({"pause","another",1}));
    Require(registry.Tick(.5));
    const auto angle=compare(.5);
    Near(angle,17.5,.001);
    std::cout<<"Replay at "<<seconds<<" s: "<<angle<<" deg, "<<current<<" A\n";
    Require(registry.Post({"pause","demo",1}));
    Require(registry.Tick(1));
    compare(.5);
    Require(registry.Post({"seek","demo",2}));
    Require(registry.Tick(.25));
    compare(2);
    Require(registry.Post({"pause","demo",0}));
    Require(registry.Tick(20));
    compare(5);
    Require(registry.Stop());
    Require(registry.Start());
    Require(registry.Tick(0));
    compare(0);
    scene.RemoveObject(b);
    Check(!registry.Tick(.1),"Removed replay target was accepted.");
    b=scene.AddModel(rig);
    scene.SetUserKey(b,"arm");
    Require(registry.Start());
    Require(registry.Tick(.5));
    compare(.5);
    Require(registry.Stop());
}

void Outfit() {
    Scene scene;
    auto body=scene.AddModel(MakeHumanModel(HumanPreset::Male));
    GarmentSpec spec;
    spec.Style=GarmentStyle::Hoodie;
    spec.Fit.SimulateCloth=false;
    auto top=scene.WearGarment(body,spec);
    spec.Style=GarmentStyle::WideLegJeans;
    auto bottom=scene.WearGarment(body,spec);
    scene.SetUserKey(top,"top");
    scene.SetUserKey(bottom,"bottom");
    FitReview report;
    int calls=0;
    PluginRegistry registry(scene);
    Require(registry.Register(MakeFitReviewPlugin("fit",{"top","bottom"},[&](const FitReview& r) {
        report=r;
        ++calls;
    })));
    const auto compare=[&] {
        auto reference=ReviewOutfit(scene,std::array{top,bottom});
        Check(report.Garments.size()==2 && report.Layers.size()==1,"Missing outfit.");
        for (int i=0;i<2;++i) {
            auto& a=report.Garments[i];
            auto& b=reference.Garments[i];
            Check(a.Garment==b.Garment && a.Contact.SampleCount>0 && a.Contact.SampleCount==b.Contact.SampleCount &&
                  a.Contact.Penetrations.size()==b.Contact.Penetrations.size(),"Fit sample mismatch.");
            Near(a.Contact.MaxDepth,b.Contact.MaxDepth);
            Near(a.Fit.RestBoundsMeters.Max.X,b.Fit.RestBoundsMeters.Max.X);
        }
        const auto crossings=report.Layers[0].Contact.CrossingCount;
        Check(crossings==reference.Layers[0].Contact.CrossingCount,"Layer mismatch.");
        std::cout<<"Outfit: "<<report.Garments[0].Contact.SampleCount<<" top samples, "<<crossings<<" crossings\n";
    };
    Require(registry.Start());
    Require(registry.Tick(0));
    compare();
    Require(registry.Post({"review","other",0}));
    Require(registry.Tick(.2));
    Check(calls==1,"Unexpected repeat review.");
    scene.SetHumanMeasurements(body,{.ChestCm=112});
    Require(registry.Post({"review","fit",0}));
    Require(registry.Post({"review","fit",0}));
    Require(registry.Tick(0));
    Check(calls==2,"Expected one review per frame.");
    compare();
    scene.SetUserKey(top,"moved");
    Require(registry.Post({"review","fit",0}));
    auto invalid=registry.Tick(0);
    Check(!invalid && invalid.Error().Code==ErrorCode::InvalidHandle && calls==2,"Stale outfit binding.");
}

#ifdef MINVEX_ADAPTER_ROBOTICS
void Robot(const std::filesystem::path& path) {
    auto direct=Require(RobotSimulation::Load(path));
    auto sim=Require(RobotSimulation::Load(path));
    const auto dt=sim.TimeStep();
    Scene scene;
    auto marker=scene.CreateObject("Yaw pivot");
    PluginRegistry registry(scene);
    Require(registry.Register(MakeRobotSimulationPlugin("arm",sim,[&](Scene& target,const RobotSimulation& w) {
        auto half=float(Require(w.Joint("yaw")).Position*.5);
        target.SetTransform(marker,{{},{0,std::sin(half),0,std::cos(half)}});
    })));
    Require(registry.Start());
    Require(direct.SetControl("yaw_drive",.85));
    Require(registry.Post({"control.yaw_drive","arm",.85}));
    Require(registry.Tick(dt*.25));
    Near(sim.Time(),0);
    Require(registry.Post({"pause","arm",1}));
    Require(registry.Tick(.5));
    Near(sim.Time(),0);
    Require(registry.Post({"pause","arm",0}));
    Require(registry.Tick(dt*999.75));
    Require(direct.Step(1000));
    Near(sim.Time(),direct.Time());
    auto a=Require(sim.Joint("yaw")),b=Require(direct.Joint("yaw"));
    Near(a.Position,b.Position);
    Near(a.Velocity,b.Velocity);
    Near(scene.GetObject(marker).LocalTransform.Rotation.Y,std::sin(b.Position*.5),1e-6);
    Check(sim.Contacts().size()==direct.Contacts().size(),"Contact mismatch.");
    std::cout<<"Arm: "<<a.Position<<" rad, "<<sim.Contacts().size()<<" contacts\n";
    Require(registry.Post({"reset","arm",0}));
    Require(registry.Tick(1));
    Near(sim.Time(),0);
    Check(!registry.Tick(dt*10001),"Oversized frame accepted.");
    Require(registry.Start());
    Require(registry.Post({"control.missing","arm",1}));
    Check(!registry.Tick(dt),"Unknown actuator accepted.");
    Near(sim.Time(),0);
}
#endif
#ifdef MINVEX_ADAPTER_VEHICLE
void Vehicle(const std::filesystem::path& path,VehicleLayout layout) {
    auto direct=Require(VehicleSimulation::Load(path,layout));
    auto sim=Require(VehicleSimulation::Load(path,layout));
    auto dt=sim.World().TimeStep();
    Scene scene;
    auto chassis=scene.CreateObject("Chassis");
    PluginRegistry registry(scene);
    Require(registry.Register(MakeVehicleSimulationPlugin("ride",sim,[&](Scene& target,const VehicleSimulation& state) {
        target.SetTransform(chassis,state.Chassis().Pose);
    })));
    Require(registry.Start());
    Require(direct.Step(450));
    Require(registry.Tick(450*dt));
    Require(direct.SetControls({.45,.1,0}));
    Require(registry.Post({"throttle","ride",.45}));
    Require(registry.Post({"steering","ride",.1}));
    for (int i=0;i<120;++i) Require(registry.Tick(5*dt));
    Require(direct.Step(600));
    auto a=sim.Telemetry(),b=direct.Telemetry();
    Near(a.ForwardSpeed,b.ForwardSpeed);
    Near(a.Distance,b.Distance);
    Near(a.NormalLoad,b.NormalLoad,1e-5);
    Near(scene.GetObject(chassis).LocalTransform.Position.X,direct.Chassis().Pose.Position.X);
    Check(a.Distance>0 && a.GroundedWheels==b.GroundedWheels,"No travel or different ground contact.");
    std::cout<<(layout==VehicleLayout::Car?"Car":"Motorcycle")<<": "<<a.Distance<<" m, "<<a.ForwardSpeed<<" m/s\n";
    Require(registry.Post({"brake","ride",1}));
    Require(registry.Tick(120*dt));
    Require(direct.SetControls({.45,.1,1}));
    Require(direct.Step(120));
    Near(sim.Telemetry().ForwardSpeed,direct.Telemetry().ForwardSpeed);
    Require(registry.Post({"reset","ride",0}));
    Require(registry.Tick(dt));
    Near(sim.Telemetry().Distance,0);
    Require(registry.Post({"brake","ride",2}));
    Check(!registry.Tick(dt),"Invalid brake accepted.");
    Near(sim.World().Time(),0);
}
#endif
}

#ifdef _WIN32
int wmain(int argc,wchar_t** argv) try {
#else
int main(int argc,char** argv) try {
#endif
    if (argc!=2) throw std::invalid_argument("Usage: minvex_sdk_adapters <examples/assets>");
    std::filesystem::path assets=argv[1];
    Replay(assets);
    Outfit();
#ifdef MINVEX_ADAPTER_ROBOTICS
    Robot(assets/"RobotWorkcell.xml");
#endif
#ifdef MINVEX_ADAPTER_VEHICLE
    Vehicle(assets/"VehicleCar.xml",lv::VehicleLayout::Car);
    Vehicle(assets/"VehicleMotorcycle.xml",lv::VehicleLayout::Motorcycle);
#endif
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
