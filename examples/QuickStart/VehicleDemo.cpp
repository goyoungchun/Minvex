#include "PhysicsGeometry.h"

#include <minvex/VehicleSimulation.h>
#include <minvex/Viewer.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>

namespace {
template<class T> T Require(lv::Result<T> result) {
    if (!result) { throw std::runtime_error(result.Error().Message); }
    return std::move(result).Value();
}

class DrivingDemo {
public:
    DrivingDemo(lv::Viewer& viewer,lv::VehicleSimulation vehicle) : viewer_(viewer),vehicle_(std::move(vehicle)) {
        auto& scene=viewer_.GetScene();
        for (const auto& geometry : vehicle_.World().Geometries()) {
            auto shape=physics_view::MakeGeometry(geometry);
            const auto id=shape && geometry.Color[3]>0 ? scene.AddModel(std::move(shape)) : lv::NoObject;
            if (id) { scene.SetName(id,geometry.Name); }
            objects_.push_back(id);
        }
        lv::DebugDraw paint;
        for (float x=-36;x<55;x+=3) {
            for (const float z : {-2.5f,0.f,2.5f}) {
                paint.DrawLine({x,.008f,z},{x+1.25f,.008f,z},{.48f,.53f,.55f,1});
            }
        }
        Require(viewer_.SetDebugDraw(paint));
        lv::UiElement panel;
        panel.Kind=lv::UiKind::Panel;
        panel.Layout.X=16;
        panel.Layout.Y=16;
        panel.Layout.Width=306;
        panel.Layout.Height=275;
        panel.Container.Flow=lv::UiFlow::Column;
        panel.Container.Padding.fill(12);
        panel.Normal.Fill.fill({.029f,.047f,.071f,.97f});
        panel.Normal.Radius.fill(10);
        panel.BlocksInput=false;
        const auto parent=Require(viewer_.GetUi().Add(panel));
        Label(parent,Car() ? "Vehicle test track" : "Motorcycle test track",22);
        status_=Label(parent,"",16);
        wheels_=Label(parent,"",15);
        Label(parent,"Arrows / WASD  Drive and steer\nSpace  Brake   G  Grip   R  Reset",14);
        Label(parent,Car() ? "T  Switch 2WD / 4WD" : "B  Toggle balance assist",14);
        Require(vehicle_.Step(250));
        Present();
    }

    bool Input(const lv::ViewerInputEvent& event) {
        if (event.Type==lv::ViewerInputType::FocusLost) {
            forward_=reverse_=left_=right_=brake_=false;
            return false;
        }
        if (event.Type!=lv::ViewerInputType::KeyDown && event.Type!=lv::ViewerInputType::KeyUp) { return false; }
        const bool down=event.Type==lv::ViewerInputType::KeyDown;
        using enum lv::ViewerKey;
        switch (event.Key) {
        case W: case Up: forward_=down; return true;
        case S: case Down: reverse_=down; return true;
        case A: case Left: left_=down; return true;
        case D: case Right: right_=down; return true;
        case Space: brake_=down; return true;
        default: break;
        }
        if (!down || event.Repeat || event.Shortcut) { return false; }
        if (event.Key==G) {
            Require(vehicle_.SetRoadGrip(vehicle_.RoadGrip()>.5 ? .10 : .95));
        } else if (event.Key==T && Car()) {
            Require(vehicle_.SetDrive(vehicle_.Drive()==lv::VehicleDrive::RearWheel ? lv::VehicleDrive::AllWheel : lv::VehicleDrive::RearWheel));
        } else if (event.Key==B && !Car()) {
            vehicle_.SetBalanceAssist(!vehicle_.BalanceAssist());
        } else if (event.Key==R) {
            vehicle_.Reset();
            elapsed_=0;
            forward_=reverse_=left_=right_=brake_=false;
        } else { return false; }
        return true;
    }

    void Frame(double delta) {
        const auto step=vehicle_.World().TimeStep();
        elapsed_+=std::min(delta,.05);
        const auto ticks=static_cast<std::size_t>(elapsed_/step);
        if (!ticks) { return; }
        elapsed_-=static_cast<double>(ticks)*step;
        Require(vehicle_.SetControls({.Throttle=forward_==reverse_ ? 0. : forward_ ? .65 : -.35,
            .Steering=double(int(left_)-int(right_))*.62,.Brake=brake_ ? 1. : 0.}));
        Require(vehicle_.Step(ticks));
        Present();
    }

    void Exercise(std::uint64_t frame) {
        const auto input=[&](lv::ViewerKey key,lv::ViewerInputType type=lv::ViewerInputType::KeyDown) {
            lv::ViewerInputEvent event;
            event.Type=type;
            event.Key=key;
            Require(viewer_.ProcessInput(event));
        };
        const auto check=[](bool condition,const char* message) {
            if (!condition) { throw std::runtime_error(message); }
        };
        using enum lv::ViewerKey;
        if (frame==0) {
            input(W);
            for (int i=0;i<20;++i) { Frame(.05); }
            exerciseSpeed_=vehicle_.Chassis().LinearVelocity.X;
            check(exerciseSpeed_>.5f,"The driving key must accelerate the vehicle.");
        } else if (frame==1) {
            input(W,lv::ViewerInputType::KeyUp);
            input(Space);
            for (int i=0;i<25;++i) { Frame(.05); }
            check(std::abs(vehicle_.Chassis().LinearVelocity.X)<exerciseSpeed_*.3f,"The brake key must slow the vehicle.");
            input(Space,lv::ViewerInputType::KeyUp);
            input(G);
            input(Car() ? T : B);
            check(vehicle_.RoadGrip()==.10 && (Car() ? vehicle_.Drive()==lv::VehicleDrive::AllWheel : !vehicle_.BalanceAssist()),
                "The grip and drivetrain or balance keys must change the simulation.");
        } else if (frame==2) {
            input(R);
            check(vehicle_.World().Time()==0,"Reset must restore the vehicle's starting clock and pose.");
            Frame(.002);
            exerciseDone_=true;
        }
    }

    bool ExerciseDone() const noexcept { return exerciseDone_; }

private:
    bool Car() const { return vehicle_.Layout()==lv::VehicleLayout::Car; }

    lv::UiId Label(lv::UiId parent,std::string text,float size) {
        lv::UiElement item;
        item.Parent=parent;
        item.Text=std::move(text);
        item.Layout.WidthSizing=lv::UiSizing::Fill;
        item.Layout.HeightSizing=lv::UiSizing::Hug;
        item.Typography.Size=size;
        item.Typography.Padding={3,2,3,2};
        item.BlocksInput=false;
        return Require(viewer_.GetUi().Add(item));
    }

    void Present() {
        auto& scene=viewer_.GetScene();
        const auto poses=vehicle_.World().GeometryPoses();
        for (std::size_t i=0;i<poses.size();++i) { if (objects_[i]) { scene.SetTransform(objects_[i],poses[i]); } }
        const auto chassis=vehicle_.Chassis();
        const auto forward=lv::Mat4::Rotation(chassis.Pose.Rotation).TransformPoint({1,0,0});
        const auto horizontal=std::hypot(forward.X,forward.Z);
        if (horizontal>0.01f) { heading_={forward.X/horizontal,0,forward.Z/horizontal}; }
        lv::Camera camera;
        camera.Target={chassis.Pose.Position.X+heading_.X*.6f,chassis.Pose.Position.Y*.25f+.4f,chassis.Pose.Position.Z+heading_.Z*.6f};
        const float distance=Car() ? 5.3f : 3.1f;
        const float side=Car() ? 3.5f : 2.3f;
        camera.Position={camera.Target.X-heading_.X*distance-heading_.Z*side,camera.Target.Y+(Car() ? 3.2f : 1.85f),
            camera.Target.Z-heading_.Z*distance+heading_.X*side};
        camera.VerticalFovRadians=.73f;
        camera.NearPlane=.05f;
        camera.FarPlane=150;
        Require(viewer_.SetCamera(camera));

        const auto speed=std::hypot(chassis.LinearVelocity.X,chassis.LinearVelocity.Z)*3.6;
        const char* mode=Car() ? vehicle_.Drive()==lv::VehicleDrive::AllWheel ? "4WD" : "2WD rear" :
            vehicle_.BalanceAssist() ? "Balance assist on" : "Balance assist off";
        char status[128];
        std::snprintf(status,sizeof(status),"%.1f km/h  |  %s\nRoad grip %.2f",speed,mode,vehicle_.RoadGrip());
        Require(viewer_.GetUi().SetRuntimeText(status_,status));
        std::string wheels;
        for (const auto& wheel : vehicle_.Wheels()) {
            char row[128];
            std::snprintf(row,sizeof(row),"%s  %+.0f mm  %.0f N\n",wheel.Name.c_str(),wheel.SuspensionTravel*1000,wheel.NormalLoad);
            wheels+=row;
        }
        if (!wheels.empty()) { wheels.pop_back(); }
        Require(viewer_.GetUi().SetRuntimeText(wheels_,wheels));
    }

    lv::Viewer& viewer_;
    lv::VehicleSimulation vehicle_;
    std::vector<lv::ObjectId> objects_;
    lv::UiId status_{},wheels_{};
    lv::Vec3 heading_{1,0,0};
    double elapsed_=0;
    float exerciseSpeed_=0;
    bool forward_=false,reverse_=false,left_=false,right_=false,brake_=false,exerciseDone_=false;
};

int Run(std::span<const std::filesystem::path> args) {
    std::filesystem::path path;
    auto layout=lv::VehicleLayout::Car;
    lv::ViewerRunOptions run;
    bool exercise=false;
    for (std::size_t i=0;i<args.size();++i) {
        if (args[i]=="--help") {
            std::puts("Usage: minvex_vehicle_demo VehicleCar.xml | VehicleMotorcycle.xml --bike [--frames N]");
            return 0;
        }
        if (args[i]=="--bike") { layout=lv::VehicleLayout::Motorcycle; }
        else if (args[i]=="--exercise") { exercise=true; }
        else if (args[i]=="--frames" && i+1<args.size()) {
            const auto value=args[++i].string();
            const auto [end,error]=std::from_chars(value.data(),value.data()+value.size(),run.FrameLimit);
            if (error!=std::errc{} || end!=value.data()+value.size() || !run.FrameLimit) { throw std::invalid_argument("Invalid frame count."); }
        } else if (path.empty() && !args[i].native().starts_with(std::filesystem::path("--").native())) { path=args[i]; }
        else { throw std::invalid_argument("Unknown vehicle argument. Use --help for usage."); }
    }
    if (path.empty()) { throw std::invalid_argument("Provide a car or motorcycle MJCF file."); }
    lv::ViewerOptions options;
    options.Title="Minvex | Vehicle Test Track";
    options.AutoFrame=false;
    options.Quality=lv::MakeQualityProfile(lv::QualityPreset::Low);
    lv::Viewer viewer(options);
    DrivingDemo demo(viewer,Require(lv::VehicleSimulation::Load(path,layout)));
    if (exercise) { run.FrameLimit=3; }
    run.OnFrame=[&](lv::Viewer&,const lv::ViewerFrameInfo& frame) {
        if (exercise) { demo.Exercise(frame.FrameNumber); }
        else { demo.Frame(frame.DeltaTimeSeconds); }
    };
    run.OnInput=[&](lv::Viewer&,const lv::ViewerInputEvent& input) { return demo.Input(input); };
    Require(viewer.Run(run));
    if (exercise && !demo.ExerciseDone()) { throw std::runtime_error("The vehicle exercise ended before reset."); }
    return 0;
}
} // namespace

#if defined(_WIN32)
int wmain(int argc,wchar_t** argv) try {
#else
int main(int argc,char** argv) try {
#endif
    return Run(std::vector<std::filesystem::path>(argv+1,argv+argc));
} catch (const std::exception& error) {
    std::fprintf(stderr,"%s\n",error.what());
    return 1;
}
