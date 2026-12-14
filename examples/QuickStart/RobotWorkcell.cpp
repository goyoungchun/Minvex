#include "../ExampleQuality.h"
#include "PhysicsGeometry.h"
#include <minvex/RobotSimulation.h>
#include <minvex/Viewer.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <numbers>

namespace {
template<class T> T Require(lv::Result<T> result) {
    if (!result) { throw std::runtime_error(result.Error().Message); }
    return std::move(result).Value();
}

using physics_view::MakeGeometry;

struct Axis { const char* Joint; const char* Drive; double Min,Max; };
constexpr std::array Axes{Axis{"yaw","yaw_drive",-1.8,1.8},Axis{"shoulder","shoulder_drive",-1.5,1.3},
    Axis{"elbow","elbow_drive",-2.8,2.8},Axis{"wrist","wrist_drive",-1.75,1.75}};

class Workcell {
public:
    Workcell(lv::Viewer& viewer,lv::RobotSimulation simulation)
        : viewer_(viewer),robot_(std::move(simulation)) {
        auto& scene=viewer_.GetScene();
        for (const auto& shape : robot_.Geometries()) {
            const auto mesh=MakeGeometry(shape);
            const auto id=mesh ? scene.AddModel(mesh) : lv::NoObject;
            if (id) { scene.SetName(id,shape.Name); }
            objects_.push_back(id);
        }
        lv::Camera camera;
        camera.Position={2.15f,1.73f,2.69f};
        camera.Target={.40f,.47f,-.25f};
        camera.VerticalFovRadians=.69f;
        camera.NearPlane=.03f;
        camera.FarPlane=15;
        Require(viewer_.SetCamera(camera));

        lv::UiElement panel;
        panel.Kind=lv::UiKind::Panel;
        panel.Layout.AnchorX=panel.Layout.PivotX=1;
        panel.Layout.X=-16;
        panel.Layout.Y=16;
        panel.Layout.Width=320;
        panel.Layout.Height=570;
        panel.Container.Flow=lv::UiFlow::Column;
        panel.Container.Overflow=lv::UiOverflow::Scroll;
        panel.Container.Padding.fill(16);
        panel.Normal.Fill.fill({.035f,.055f,.074f,.98f});
        panel.Normal.Radius.fill(12);
        panel_=Require(viewer_.GetUi().Add(panel));
        Add(panel_,lv::UiKind::Text,"Robot workcell",23);
        auto row=Row();
        blocked_=Add(row,lv::UiKind::Button,"Blocked travel");
        clear_=Add(row,lv::UiKind::Button,"Free travel");
        row=Row();
        fold_=Add(row,lv::UiKind::Button,"Fold arm");
        gripper_=Add(row,lv::UiKind::Button,"Open gripper");
        auto pauseRow=Row();
        pause_=Add(pauseRow,lv::UiKind::Button,"Pause");
        reset_=Add(pauseRow,lv::UiKind::Button,"Reset");
        telemetry_=Add(panel_,lv::UiKind::Text,"");
        contact_=Add(panel_,lv::UiKind::Text,"");
        row=Row();
        previous_=Add(row,lv::UiKind::Button,"Previous joint");
        next_=Add(row,lv::UiKind::Button,"Next joint");
        row=Row();
        down_=Add(row,lv::UiKind::Button,"-10 deg");
        up_=Add(row,lv::UiKind::Button,"+10 deg");
        auto debug=Require(viewer_.GetDebugOptions());
        debug.DepthTest=false;
        Require(viewer_.SetDebugOptions(debug));
        Scenario(true,false);
        Present();
    }

    void Frame(double elapsed) {
        bool changed=false;
        for (const auto button : Require(viewer_.GetUi().PollActivations())) {
            if (button==blocked_ || button==clear_ || button==fold_ || button==reset_) {
                Scenario(button==blocked_ || button==reset_,button==fold_,button==reset_);
            } else if (button==pause_) {
                paused_=!paused_;
                Text(pause_,paused_ ? "Resume" : "Pause");
            } else if (button==gripper_) {
                open_=!open_;
                for (const auto finger : {"left_drive","right_drive"}) { Require(robot_.SetControl(finger,open_ ? .038 : 0)); }
                Text(gripper_,open_ ? "Close gripper" : "Open gripper");
            } else if (button==next_ || button==previous_) {
                selected_=(selected_+(button==next_ ? 1 : Axes.size()-1))%Axes.size();
            } else if (button==up_ || button==down_) {
                const auto& axis=Axes[selected_];
                Drive(selected_,std::clamp(commands_[selected_]+(button==up_ ? 1 : -1)*std::numbers::pi/18,axis.Min,axis.Max));
            }
            changed=true;
        }
        if (!paused_) {
            elapsed_+=std::min(elapsed,.05);
            const auto ticks=static_cast<std::size_t>(elapsed_/robot_.TimeStep());
            if (ticks) {
                Require(robot_.Step(ticks));
                elapsed_-=static_cast<double>(ticks)*robot_.TimeStep();
                changed=true;
            }
        }
        if (changed) { Present(); }
    }

private:
    void Drive(std::size_t index,double value) {
        Require(robot_.SetControl(Axes[index].Drive,value));
        commands_[index]=value;
    }

    void Scenario(bool barrier,bool fold,bool reset=false) {
        robot_.Reset();
        paused_=open_=false;
        elapsed_=0;
        commands_.fill(0);
        Text(pause_,"Pause");
        Text(gripper_,"Open gripper");
        const float z=barrier ? -.30f : -1.75f;
        Require(robot_.SetMocapPosition("barrier",{.74f,.51f,z}));
        selected_=fold ? 2 : 0;
        if (!reset) { Drive(selected_,fold ? 2.65 : .85); }
        Require(robot_.Step(0));
    }

    lv::UiId Row() {
        lv::UiElement item;
        item.Parent=panel_;
        item.Kind=lv::UiKind::Panel;
        item.Layout.WidthSizing=lv::UiSizing::Fill;
        item.Layout.Height=38;
        item.Container.Flow=lv::UiFlow::Row;
        return Require(viewer_.GetUi().Add(item));
    }

    lv::UiId Add(lv::UiId parent,lv::UiKind kind,std::string text,float size=15) {
        lv::UiElement item;
        item.Parent=parent;
        item.Kind=kind;
        item.Text=std::move(text);
        item.Layout.WidthSizing=lv::UiSizing::Fill;
        item.Layout.HeightSizing=kind==lv::UiKind::Button ? lv::UiSizing::Fill : lv::UiSizing::Hug;
        item.Typography.Size=size;
        item.Typography.Padding={4,4,4,4};
        item.BlocksInput=kind==lv::UiKind::Button;
        if (item.BlocksInput) {
            item.Typography.Horizontal=lv::UiAlign::Center;
            item.Normal.Fill.fill({.115f,.25f,.34f,1});
            item.Normal.Radius.fill(5);
            item.Hover=item.Normal;
            item.Hover->Fill.fill({.19f,.36f,.44f,1});
        }
        return Require(viewer_.GetUi().Add(item));
    }

    void Text(lv::UiId id,std::string_view value) { Require(viewer_.GetUi().SetRuntimeText(id,value)); }

    void Present() {
        auto& scene=viewer_.GetScene();
        const auto poses=robot_.GeometryPoses();
        for (std::size_t i=0;i<poses.size();++i) { if (objects_[i]) { scene.SetTransform(objects_[i],poses[i]); } }
        const auto joint=Require(robot_.Joint(Axes[selected_].Joint));
        const auto degrees=180/std::numbers::pi;
        char text[180];
        std::snprintf(text,sizeof(text),"%s joint\nTarget %.1f deg  |  Actual %.1f deg\nMotor %.1f N m",Axes[selected_].Joint,
            commands_[selected_]*degrees,joint.Position*degrees,joint.ActuatorEffort);
        Text(telemetry_,text);
        const auto contacts=robot_.Contacts();
        lv::DebugDraw marks;
        const lv::RobotContact* strongest=nullptr;
        std::size_t arrows=0;
        for (const auto& contact : contacts) {
            if (contact.NormalForce<1) { continue; }
            if (!strongest || strongest->NormalForce<contact.NormalForce) { strongest=&contact; }
            if (arrows++>=16) { continue; }
            const auto from=contact.Position,n=contact.Normal;
            const auto length=static_cast<float>(std::clamp(contact.NormalForce*.004,.045,.22));
            marks.DrawArrow(from,{from.X+n.X*length,from.Y+n.Y*length,from.Z+n.Z*length},{1,.85f,.25f,1});
        }
        if (strongest) {
            const auto& geoms=robot_.Geometries();
            std::snprintf(text,sizeof(text),"%s / %s\nNormal force %.1f N",geoms[strongest->First].Name.c_str(),
                geoms[strongest->Second].Name.c_str(),strongest->NormalForce);
            Text(contact_,text);
        } else { Text(contact_,"No loaded contacts"); }
        Require(viewer_.SetDebugDraw(marks));
    }

    lv::Viewer& viewer_;
    lv::RobotSimulation robot_;
    std::vector<lv::ObjectId> objects_;
    std::array<double,Axes.size()> commands_{};
    std::size_t selected_=0;
    double elapsed_=0;
    bool paused_=false,open_=false;
    lv::UiId panel_{},blocked_{},clear_{},fold_{},gripper_{},pause_{},reset_{},telemetry_{},contact_{},previous_{},next_{},down_{},up_{};
};

int Run(std::span<const std::filesystem::path> args) {
    std::filesystem::path model;
    lv::ViewerRunOptions run;
    for (std::size_t i=0;i<args.size();++i) {
        if (args[i]=="--help") {
            std::puts("Usage: minvex_robot_workcell RobotWorkcell.xml [--frames N]");
            return 0;
        }
        if (args[i]=="--frames" && i+1<args.size()) {
            const auto value=args[++i].string();
            const auto [end,error]=std::from_chars(value.data(),value.data()+value.size(),run.FrameLimit);
            if (error!=std::errc{} || end!=value.data()+value.size() || !run.FrameLimit) { throw std::invalid_argument("Invalid frame limit."); }
        } else if (model.empty()) { model=args[i]; }
        else { throw std::invalid_argument("Unknown workcell argument."); }
    }
    if (model.empty()) { throw std::invalid_argument("Provide the RobotWorkcell.xml model. Use --help for usage."); }
    lv::ViewerOptions options;
    options.Title="Minvex | Robot Workcell";
    options.Quality=minvex_examples::Quality(lv::QualityPreset::Low);
    lv::Viewer viewer(options);
    Workcell workcell(viewer,Require(lv::RobotSimulation::Load(model)));
    run.OnFrame=[&](lv::Viewer&,const lv::ViewerFrameInfo& info) { workcell.Frame(info.DeltaTimeSeconds); };
    Require(viewer.Run(run));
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
