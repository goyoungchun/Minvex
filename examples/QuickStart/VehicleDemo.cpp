#include "VehicleScene.h"

#ifndef MINVEX_VEHICLE_STATIC
#include "PhysicsGeometry.h"
#include <minvex/VehicleSimulation.h>
#endif

#include <charconv>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <span>
#include <system_error>
#include <vector>

namespace {
using Path=std::filesystem::path;

template<class T> T Require(lv::Result<T> result) {
    if (!result) { throw std::runtime_error(result.Error().Message); }
    return std::move(result).Value();
}
void Check(bool ok,const char* message) { if (!ok) { throw std::runtime_error(message); } }

struct ModelInput {
    Path File;
    bool Bundled=false;
};

#ifndef MINVEX_VEHICLE_STATIC
ModelInput ResolveModel(const Path& executable,bool bike,const Path& requested) {
    const Path name=bike ? "VehicleMotorcycle.xml" : "VehicleCar.xml";
    const Path installed="share/minvex/examples/assets";
    const auto parent=std::filesystem::absolute(executable).parent_path().parent_path();
    for (const Path& root : {parent/installed,parent.parent_path()/installed,
                            std::filesystem::current_path()/installed,
#ifdef MINVEX_VEHICLE_ASSETS
                            Path(MINVEX_VEHICLE_ASSETS),
#endif
                            Path("examples/assets")}) {
        const auto file=root/name;
        std::error_code error;
        if (requested.empty()) {
            if (std::filesystem::is_regular_file(file,error)) { return {file,true}; }
        } else if (std::filesystem::equivalent(requested,file,error)) { return {requested,true}; }
    }
    if (!requested.empty()) { return {requested,false}; }
    throw std::runtime_error("Vehicle model not found. Pass an MJCF file or install the example assets.");
}

// Custom MJCF models can change the wheel axes, dimensions, obstacles and road.
// Keep an index for every physics geometry, including hidden or unsupported ones.
class GeometryView {
    std::vector<lv::ObjectId> objects_;
    float radius_=.1f;
public:
    void Build(lv::Scene& scene,const lv::VehicleSimulation& drive) {
        studio::Lighting(scene);
        const auto centre=drive.Chassis().Pose.Position;
        const auto poses=drive.World().GeometryPoses();
        for (const auto& shape:drive.World().Geometries()) {
            const auto i=objects_.size();
            objects_.push_back(lv::NoObject);
            if (shape.Color[3]<=0) { continue; }
            auto model=physics_view::MakeGeometry(shape);
            if (!model) { continue; }
            // Frame just the vehicle, even if its ground plane spans kilometres.
            if (shape.Body=="chassis" || shape.Name.ends_with("_tire")) {
                const auto p=poses[i].Position;
                const auto& [lo,hi]=model->ModelBounds;
                const auto extent=std::hypot(std::max(-lo.X,hi.X),std::max(-lo.Y,hi.Y),std::max(-lo.Z,hi.Z));
                radius_=std::max(radius_,std::hypot(p.X-centre.X,p.Y-centre.Y,p.Z-centre.Z)+extent);
            }
            objects_.back()=scene.AddModel(std::move(model));
            scene.SetName(objects_.back(),shape.Name);
        }
    }

    void Update(lv::Scene& scene,const lv::Transform& chassis,std::span<const lv::Transform> poses,bool chase) const {
        for (std::size_t i=0;i<objects_.size();++i) {
            if (objects_[i]) { scene.SetTransform(objects_[i],poses[i]); }
        }
        const auto forward=lv::Mat4::Rotation(chassis.Rotation).TransformPoint({1,0,0});
        const auto frame=lv::Mat4::Translation(chassis.Position)*lv::Mat4::RotationY(std::atan2(-forward.Z,forward.X));
        lv::Camera camera;
        camera.Target=frame.TransformPoint({chase ? .35f*radius_ : 0,0,0});
        camera.Position=frame.TransformPoint(chase ? lv::Vec3{-2.9f*radius_,1.32f*radius_,1.1f*radius_}
                                                  : lv::Vec3{2.1f*radius_,1.28f*radius_,2.4f*radius_});
        camera.VerticalFovRadians=.72f;
        camera.NearPlane=.02f*radius_;
        camera.FarPlane=90*radius_;
        scene.MainCamera=camera;
    }
};
#endif

class DrivingDemo {
    lv::Viewer& viewer_;
    bool bike_;
    vehicle::Display display_;
    lv::UiId speed_{},mode_{},detail_{};
    bool forward_=false,reverse_=false,left_=false,right_=false,brake_=false;
    bool chase_=false,inspecting_=false,exerciseDone_=false;
    double exerciseSpeed_=0;
#ifdef MINVEX_VEHICLE_STATIC
    vehicle::Preview drive_;
#else
    lv::VehicleSimulation drive_;
    std::optional<GeometryView> geometry_;
    std::array<std::size_t,4> tyres_{};
    double elapsed_=0;
#endif

    void ReleaseKeys() { forward_=reverse_=left_=right_=brake_=false; }

    lv::UiId Label(float x,float y,float width,float height,float size,std::string text) {
        lv::UiElement item;
        item.Text=std::move(text);
        item.Layout={x,y,width,height};
        item.Layout.AnchorX=item.Layout.PivotX=x<0 ? 1.f : 0.f;
        item.Layout.AnchorY=item.Layout.PivotY=y<0 ? 1.f : 0.f;
        item.Typography.Size=size;
        item.Typography.Weight=size>20 ? 650 : 500;
        item.Normal.Fill.fill({.013f,.024f,.04f,.84f});
        item.Normal.Radius.fill(7);
        item.BlocksInput=false;
        return Require(viewer_.GetUi().Add(item));
    }

    double Speed() const {
#ifdef MINVEX_VEHICLE_STATIC
        return drive_.Speed();
#elif defined(MINVEX_VEHICLE_TELEMETRY)
        return drive_.Telemetry().ForwardSpeed;
#else
        const auto body=drive_.Chassis();
        const auto forward=lv::Mat4::Rotation(body.Pose.Rotation).TransformPoint({1,0,0});
        return body.LinearVelocity.X*forward.X+body.LinearVelocity.Y*forward.Y+body.LinearVelocity.Z*forward.Z;
#endif
    }

    void Present() {
        auto& scene=viewer_.GetScene();
        const auto camera=scene.MainCamera;
#ifdef MINVEX_VEHICLE_STATIC
        display_.Update(scene,drive_.Current(),chase_);
#else
        const auto chassis=drive_.Chassis().Pose;
        const auto transforms=drive_.World().GeometryPoses();
        if (geometry_) {
            geometry_->Update(scene,chassis,transforms,chase_);
        } else {
            vehicle::Pose pose;
            pose.Chassis=chassis;
            // The example MJCF cylinders rotate their Y axes onto the Z axle.
            const auto undoCylinder=lv::Mat4::RotationX(-studio::Pi/2);
            for (int i=0;i<(bike_ ? 2 : 4);++i) {
                pose.Wheels[i]=lv::DecomposeTRS(transforms[tyres_[i]].Matrix()*undoCylinder);
            }
            display_.Update(scene,pose,chase_);
        }
        const auto mode=bike_ ? drive_.BalanceAssist() ? "Balance on" : "Balance off" :
                        drive_.Drive()==lv::VehicleDrive::AllWheel ? "4WD" : "2WD rear";
        char label[196];
#ifdef MINVEX_VEHICLE_TELEMETRY
        const auto telemetry=drive_.Telemetry();
        std::snprintf(label,sizeof label,"%s    Grip %.2f    TC %s\n%.1f m    %zu grounded%s",mode,drive_.RoadGrip(),
                      drive_.TractionAssist() ? "on" : "off",telemetry.Distance,telemetry.GroundedWheels,
                      telemetry.ChangingDirection ? "    Braking" : "");
#else
        std::snprintf(label,sizeof label,"%s    Grip %.2f",mode,drive_.RoadGrip());
#endif
        Require(viewer_.GetUi().SetRuntimeText(mode_,label));
        std::string wheels;
        for (const auto& wheel:drive_.Wheels()) {
#ifdef MINVEX_VEHICLE_TELEMETRY
            std::snprintf(label,sizeof label,"%s    %+.0f mm    %.0f N    %.2f m/s",wheel.Name.c_str(),
                          wheel.SuspensionTravel*1000,wheel.RoadLoad,wheel.SlipSpeed);
#else
            std::snprintf(label,sizeof label,"%s    %+.0f mm    %.0f N",wheel.Name.c_str(),
                          wheel.SuspensionTravel*1000,wheel.NormalLoad);
#endif
            if (!wheels.empty()) { wheels+='\n'; }
            wheels+=label;
        }
        Require(viewer_.GetUi().SetRuntimeText(detail_,wheels));
#endif
        if (inspecting_) { scene.MainCamera=camera; }
        char value[48];
        const double speed=Speed()*3.6;
        std::snprintf(value,sizeof value,"%.1f km/h",std::abs(speed)<.05 ? 0 : speed);
        Require(viewer_.GetUi().SetRuntimeText(speed_,value));
    }

public:
    DrivingDemo(lv::Viewer& viewer,bool bike,const ModelInput& model) : viewer_(viewer),bike_(bike),
#ifdef MINVEX_VEHICLE_STATIC
        drive_(bike) {
        Check(model.File.empty(),"This kinematic preview has no MJCF loader. Build with the vehicle module to use XML.");
        display_.Build(viewer_.GetScene(),bike,false);
        Label(-16,16,235,39,15,bike ? "Motorcycle   /   Kinematic" : "Coupe   /   Kinematic");
#else
        drive_(Require(lv::VehicleSimulation::Load(model.File,bike ? lv::VehicleLayout::Motorcycle : lv::VehicleLayout::Car))) {
        Require(drive_.Step(450));
        if (model.Bundled) {
            const auto& shapes=drive_.World().Geometries();
            std::size_t i=0;
            for (const auto& wheel:drive_.Wheels()) {
                const auto tyre=std::ranges::find(shapes,wheel.Name+"_tire",&lv::RobotGeometry::Name);
                Check(tyre!=shapes.end(),"Vehicle wheel geometry is missing.");
                tyres_[i++]=std::size_t(tyre-shapes.begin());
            }
            display_.Build(viewer_.GetScene(),bike);
        } else { geometry_.emplace().Build(viewer_.GetScene(),drive_); }
        mode_=Label(16,76,274,58,14,"");
        detail_=Label(-16,16,325,bike ? 58.f : 98.f,14,"");
        std::string switches=bike ? "B   Balance" : "T   2WD / 4WD";
#ifdef MINVEX_VEHICLE_TELEMETRY
        switches+="     L   Traction";
#endif
        Label(-16,-16,328,38,14,"G   Grip     "+switches);
#endif
        speed_=Label(16,16,202,54,26,"");
        Label(16,-16,470,38,14,"WASD / Arrows   Drive     Space   Brake     C   View     R   Reset");
        Present();
    }

    bool Input(const lv::ViewerInputEvent& event) {
        using enum lv::ViewerInputType;
        using enum lv::ViewerKey;
        if (event.Type==FocusLost) { ReleaseKeys(); return false; }
        // Keep the default viewer orbit and zoom usable while parked.
        if ((event.Type==MouseDown || event.Type==Scroll) && !chase_ && std::abs(Speed())<.1) {
            inspecting_=true;
        }
        const bool down=event.Type==KeyDown;
        if (!down && event.Type!=KeyUp) { return false; }
        if (down && (event.Repeat || event.Shortcut)) { return false; }
        switch (event.Key) {
        case W: case Up: forward_=down; if (down) { chase_=true; inspecting_=false; } return true;
        case S: case Down: reverse_=down; if (down) { chase_=true; inspecting_=false; } return true;
        case A: case Left: left_=down; return true;
        case D: case Right: right_=down; return true;
        case Space: brake_=down; return true;
        default: break;
        }
        if (!down) { return false; }
        if (event.Key==C) { chase_=!chase_; inspecting_=false; }
        else if (event.Key==R) {
            drive_.Reset();
            ReleaseKeys();
            chase_=inspecting_=false;
#ifndef MINVEX_VEHICLE_STATIC
            elapsed_=0;
#endif
        }
#ifndef MINVEX_VEHICLE_STATIC
        else if (event.Key==G) { Require(drive_.SetRoadGrip(drive_.RoadGrip()>.5 ? .10 : .95)); }
        else if (event.Key==T && !bike_) {
            Require(drive_.SetDrive(drive_.Drive()==lv::VehicleDrive::RearWheel ? lv::VehicleDrive::AllWheel : lv::VehicleDrive::RearWheel));
        }
        else if (event.Key==B && bike_) { drive_.SetBalanceAssist(!drive_.BalanceAssist()); }
#ifdef MINVEX_VEHICLE_TELEMETRY
        else if (event.Key==L) { drive_.SetTractionAssist(!drive_.TractionAssist()); }
#endif
#endif
        else { return false; }
        Present();
        return true;
    }

    void Frame(double delta) {
        const double throttle=forward_==reverse_ ? 0 : forward_ ? .65 : -.35;
        const double steer=double(int(left_)-int(right_))*.62;
        const double brake=brake_ ? 1. : 0.;
        const double seconds=std::min(delta,.05);
#ifdef MINVEX_VEHICLE_STATIC
        drive_.Advance(seconds,throttle,steer,brake);
#else
        elapsed_+=seconds;
        const auto step=drive_.World().TimeStep();
        const auto ticks=static_cast<std::size_t>(elapsed_/step);
        if (!ticks) { return; }
        elapsed_-=double(ticks)*step;
        Require(drive_.SetControls({throttle,steer,brake}));
        Require(drive_.Step(ticks));
#endif
        Present();
    }

    void Exercise(std::uint64_t frame) {
        const auto key=[&](lv::ViewerKey code,bool down=true) {
            lv::ViewerInputEvent event;
            event.Type=down ? lv::ViewerInputType::KeyDown : lv::ViewerInputType::KeyUp;
            event.Key=code;
            Require(viewer_.ProcessInput(event));
        };
        using enum lv::ViewerKey;
        if (frame==0) {
            key(W);
            for (int i=0;i<20;++i) { Frame(.05); }
            exerciseSpeed_=Speed();
            Check(exerciseSpeed_>.5 && chase_,"The driving key must accelerate the vehicle and engage chase view.");
            key(C);
            Check(!chase_,"The camera key must restore the product view.");
        } else if (frame==1) {
            key(W,false);
            key(Space);
            for (int i=0;i<25;++i) { Frame(.05); }
            Check(std::abs(Speed())<exerciseSpeed_*.3,"The brake key must slow the vehicle.");
            key(Space,false);
#ifndef MINVEX_VEHICLE_STATIC
            key(G);
            key(bike_ ? B : T);
            Check(drive_.RoadGrip()==.10 && (bike_ ? !drive_.BalanceAssist() : drive_.Drive()==lv::VehicleDrive::AllWheel),
                  "The grip and drivetrain or balance keys must change the simulation.");
#ifdef MINVEX_VEHICLE_TELEMETRY
            key(L);
            Check(!drive_.TractionAssist(),"The traction key must disable assistance.");
#endif
#endif
        } else if (frame==2) {
            key(R);
#ifndef MINVEX_VEHICLE_STATIC
            Check(drive_.World().Time()==0,"Reset must restore the simulation clock.");
#endif
            Check(!chase_ && std::abs(Speed())<.001,"Reset must restore the view and speed.");
            std::printf("%s reached %.3f m/s in 1 s, braked and reset.\n",bike_ ? "Motorcycle" : "Coupe",exerciseSpeed_);
            Frame(.002);
            exerciseDone_=true;
        }
    }
    bool ExerciseDone() const noexcept { return exerciseDone_; }
};

int Run(const Path& executable,std::span<const Path> args) {
    Path path;
    lv::ViewerRunOptions run;
    bool bike=false,exercise=false;
    for (std::size_t i=0;i<args.size();++i) {
        if (args[i]=="--help") {
#ifdef MINVEX_VEHICLE_STATIC
            std::puts("Usage: minvex_vehicle_preview [--bike] [--frames N] [--exercise]\nKinematic preview without MuJoCo.");
#else
            std::puts("Usage: minvex_vehicle_demo [model.xml] [--bike] [--frames N] [--exercise]\nMuJoCo driving simulation.");
#endif
            return 0;
        }
        if (args[i]=="--bike") { bike=true; }
        else if (args[i]=="--exercise") { exercise=true; }
        else if (args[i]=="--frames" && i+1<args.size()) {
            const auto value=args[++i].string();
            const auto [end,error]=std::from_chars(value.data(),value.data()+value.size(),run.FrameLimit);
            if (error!=std::errc{} || end!=value.data()+value.size() || !run.FrameLimit) { throw std::invalid_argument("Invalid frame count."); }
        } else if (path.empty() && !args[i].native().starts_with(Path("--").native())) { path=args[i]; }
        else { throw std::invalid_argument("Unknown vehicle argument. Use --help for usage."); }
    }
    auto options=vehicle::Options();
#ifdef MINVEX_VEHICLE_STATIC
    (void)executable;
    const ModelInput model{path};
    options.Title+=" | Kinematic preview";
#else
    const auto model=ResolveModel(executable,bike,path);
    options.Title+=model.Bundled ? " | MuJoCo" : " | MuJoCo geometry";
#endif
    lv::Viewer viewer(options);
    DrivingDemo demo(viewer,bike,model);
    if (exercise) { run.FrameLimit=3; }
    run.OnFrame=[&](lv::Viewer&,const lv::ViewerFrameInfo& frame) {
        if (exercise) { demo.Exercise(frame.FrameNumber); }
        else { demo.Frame(frame.DeltaTimeSeconds); }
    };
    run.OnInput=[&](lv::Viewer&,const lv::ViewerInputEvent& input) { return demo.Input(input); };
    Require(viewer.Run(run));
    Check(!exercise || demo.ExerciseDone(),"The vehicle exercise ended before reset.");
    return 0;
}
} // namespace

#if defined(_WIN32)
int wmain(int argc,wchar_t** argv) try {
#else
int main(int argc,char** argv) try {
#endif
    return Run(argv[0],std::vector<Path>(argv+1,argv+argc));
} catch (const std::exception& error) {
    std::fprintf(stderr,"%s\n",error.what());
    return 1;
}
