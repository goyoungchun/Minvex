#include "CameraScene.h"
#include "ProceduralScene.h"
#include "SkinningScene.h"
#include "SurveyScene.h"
#include "FitStudio.h"
#include "VehicleScene.h"
#ifdef MINVEX_CHECK_LAB
#include "LabScene.h"
#endif
#ifdef MINVEX_CHECK_SITE
#include "SiteScene.h"
#endif
#ifdef MINVEX_CHECK_DATACENTER
#include "DataCenterScene.h"
#endif
#ifdef MINVEX_CHECK_GEOMETRY
#include "GeometryScene.h"
#include <set>
#endif
#ifdef MINVEX_CHECK_RACK
#include "RackScene.h"
#endif
#ifdef MINVEX_CHECK_ROUTE
#include "RouteScene.h"
#endif
#ifdef MINVEX_CHECK_PHYSICS
#include "PhysicsLab.h"
#endif
#include "NativeReadback.h"
#include "SavePng.h"
#include <minvex/Version.h>

#include <cstdio>
#include <iomanip>
#include <map>
#include <sstream>

// Capture the same scene builders as the live viewers, without their UI or
// wall-clock timing. Every declared rule must have exactly one measurement.
namespace {
constexpr int Width=1280, Height=720;
using Pixels=std::vector<std::uint8_t>;
using Path=std::filesystem::path;
using Key=std::pair<std::string,std::string>;
struct Rule { const char* Scene; const char* Name; const char* Unit; double Min,Max; };
constexpr Rule Rules[]{
#include "MinvexSceneRules.inc"
};
constexpr std::string_view Html=
#include "MinvexSceneReport.inc"
;
constexpr std::string_view Marker="@RESULTS@";
static_assert(Html.find(Marker)!=std::string_view::npos);
template<class T> T Require(lv::Result<T> result) {
    if (!result) { throw std::runtime_error(result.Error().Message + "\n" + result.Error().Hint); }
    return std::move(result).Value();
}
double Distance(lv::Vec3 a,lv::Vec3 b) { return std::hypot(a.X-b.X,a.Y-b.Y,a.Z-b.Z); }

// The product consists of rigid, single-part meshes. Exclude the floor and
// backdrop and check actual projected vertices, including the detached lens.
float FrameMargin(const lv::Scene& scene,lv::ObjectId root) {
    float margin=Height;
    for (const auto id:scene.ObjectIds()) {
        auto parent=id;
        while (parent!=root && parent!=lv::NoObject) { parent=scene.GetObject(parent).Parent; }
        const auto& model=scene.GetObject(id).Model;
        if (parent!=root || !model) { continue; }
        const auto world=scene.GetWorldTransform(id);
        for (const auto& primitive:model->Meshes.front().Primitives) {
            for (const auto& vertex:primitive.Geometry.Vertices) {
                const auto& p=vertex.Position;
                const auto point=lv::WorldToScreen(scene.MainCamera,{Width,Height},world.TransformPoint({p[0],p[1],p[2]}));
                margin=std::min({margin,point.X,point.Y,Width-point.X,Height-point.Y});
            }
        }
    }
    return margin;
}
std::size_t Changed(const Pixels& a,const Pixels& b) {
    std::size_t count=0;
    for (std::size_t i=0;i<a.size();i+=4) {
        if (std::max({std::abs(a[i]-b[i]),std::abs(a[i+1]-b[i+1]),std::abs(a[i+2]-b[i+2])})>=16) { ++count; }
    }
    return count;
}

class Checks {
    Path directory_;
    capture::NativeReadback target_{Width,Height,true,true};
    lv::EmbeddedRenderer renderer_;
    lv::EmbeddedFrameOptions frame_;
    std::map<Key,double> samples_;
    std::string current_;
public:
    explicit Checks(Path directory) : directory_(std::move(directory)) {
        const auto options=studio::Options();
        Require(renderer_.Initialize(target_.Context(),{options.Quality}));
        frame_.ClearColor=options.ClearColor;
        frame_.ForceRedraw=true;
    }
    void Measure(const std::string& name,double value) {
        if (!std::isfinite(value) || !samples_.emplace(Key{current_,name},value).second) {
            throw std::runtime_error("Invalid or duplicate measurement: "+current_+"."+name);
        }
    }
    Pixels Capture(lv::Scene& scene,const std::string& name) {
        const auto result=Require(renderer_.Render(scene,target_.Target(),frame_));
        if (!result.Presented || !result.SceneRendered || result.RenderWidth!=Width || result.RenderHeight!=Height) {
            throw std::runtime_error("Expected a new 1280x720 frame: "+name);
        }
        auto pixels=target_.Pixels(renderer_);
        capture::SavePng(directory_/(name+".png"),Width,Height,pixels,true);
        // Existing quantitative checks specify linear 8-bit channel thresholds.
        for (std::size_t i=0;i<pixels.size();i+=4) {
            for (int c=0;c<3;++c)
                pixels[i+c]=static_cast<std::uint8_t>(std::lround(255.f*capture::LinearChannel(pixels[i+c])));
        }
        // Require real spatial contrast in every image, even if two different
        // blank frames would otherwise pass the before/after difference test.
        std::size_t contrast=0;
        for (std::size_t i=0;i<pixels.size();i+=4) {
            contrast+=std::max({std::abs(pixels[i]-pixels[0]),std::abs(pixels[i+1]-pixels[1]),
                                std::abs(pixels[i+2]-pixels[2])})>=16;
        }
        Measure(name,contrast>=Width*Height/50);
        return pixels;
    }

    void Camera() {
        current_="camera";
        lv::Scene scene;
        product::CameraScene camera;
        camera.Build(scene);
        const auto root=scene.FindObjectByUserKey("camera.root");
        const auto lens=scene.FindObjectByUserKey("camera.glass");
        const auto focus=scene.FindObjectByUserKey("camera.focus");
        const auto aperture=scene.FindObjectByUserKey("camera.aperture");
        const auto center=scene.GetWorldTransform(lens).TransformPoint({});
        const lv::ViewportSize viewport{Width,Height};
        const auto screen=lv::WorldToScreen(scene.MainCamera,viewport,center);
        const auto hit=scene.PickSurface(lv::ScreenRay(scene.MainCamera,viewport,screen.X,screen.Y));
        Measure("frontPick",hit && hit->Object==lens);
        const auto first=Capture(scene,"studio-camera");
        const auto initialMargin=FrameMargin(scene,root);
        camera.Update(scene,1);
        Measure("spinAfter1s",2*std::asin(scene.GetObject(root).LocalTransform.Rotation.Y));
        camera.Reset(scene);
        camera.Explode();
        camera.Update(scene,.8);
        // Root-relative displacement in dm converted to mm.
        Measure("apertureTravel",100*scene.GetObject(aperture).LocalTransform.Position.Z);
        Measure("focusTravel",100*scene.GetObject(focus).LocalTransform.Position.Z);
        const auto open=Capture(scene,"camera-open");
        Measure("frameMargin",std::min(initialMargin,FrameMargin(scene,root)));
        camera.Finish(scene);
        const auto finish=Capture(scene,"camera-amber");
        Measure("finishPixels",static_cast<double>(Changed(open,finish)));
        Measure("changedPixels",static_cast<double>(Changed(first,finish)));
        camera.Reset(scene);
        Measure("resetError",100*Distance(center,scene.GetWorldTransform(lens).TransformPoint({})));
    }

    void Robot() {
        current_="robot";
        lv::Scene scene;
        ProceduralScene robot;
        robot.Initialize(scene);
        const auto load=scene.FindObjectByUserKey("robot.payload");
        const auto position=[&] { return scene.GetWorldTransform(load).TransformPoint({}); };
        const auto start=position();
        const auto ready=Capture(scene,"robot-ready");
        robot.Transfer();
        robot.Update(scene,2);
        Measure("liftAt2s",position().Y-start.Y);
        Measure("gapAt2s",robot.Gap());
        Measure("yawAt2s",robot.Angle());
        Measure("attachedAt2s",robot.Transferring() && scene.GetObject(load).Parent!=lv::NoObject);
        Capture(scene,"studio-robot");
        Measure("bufferSlots",Require(renderer_.GetRenderDebugInfo()).GpuPools.Buffers.Used);
        robot.Update(scene,3);
        Measure("releasedAtB",!robot.Transferring() && robot.Station()==1 && scene.GetObject(load).Parent==lv::NoObject);
        const lv::Vec3 stationB{-.70f+1.55f*std::cos(.45f),.31f,.33f-1.55f*std::sin(.45f)};
        Measure("placementError",1000*Distance(position(),stationB));
        Measure("changedPixels",static_cast<double>(Changed(ready,Capture(scene,"robot-placed"))));
        robot.Transfer();
        for (int i=0;i<240;++i) { robot.Update(scene,1./60); }
        Measure("returnError",1000*Distance(position(),start));
    }

    void Skin() {
        current_="skin";
        lv::Scene scene;
        const auto arm=skinning::Build(scene);
        const auto stats=lv::InspectBoneInfluences(*scene.GetObject(arm).Model);
        Measure("mixedVertices",static_cast<double>(stats.InfluenceCounts[2]));
        Measure("unweighted",static_cast<double>(stats.UnweightedVertices));
        Measure("maxWeightError",std::max(std::abs(stats.MinimumWeightSum-1),std::abs(stats.MaximumWeightSum-1)));
        auto& player=scene.GetAnimation(arm);
        player.Play(0);
        const auto tip=[&] { return scene.EvaluatePose(arm).Global.at(2).TransformPoint({1,0,0}); };
        const auto first=Capture(scene,"skin-straight");
        player.Seek(.5);
        Measure("tipError45",Distance(tip(),{1+std::sqrt(.5f),std::sqrt(.5f),0}));
        Capture(scene,"studio-skin");
        player.Seek(1);
        Measure("tipError90",Distance(tip(),{1,1,0}));
        Measure("changedPixels",static_cast<double>(Changed(first,Capture(scene,"skin-bent"))));
        player.Seek(2);
        Measure("loopError",Distance(tip(),{2,0,0}));
    }

    // Sample a full cycle without ticking the clothes or disturbing the live
    // character. Subtract the pelvis in model space so turning the stage or
    // removing root motion cannot reverse the measured direction.
    void Gait(const lv::AnimationPlayer& active,const std::string& name) {
        lv::AnimationPlayer sample;
        sample.Bind(active.Model());
        const auto index=active.Clip().value();
        sample.Play(index);
        const auto& skeleton=sample.Model()->Skeleton;
        const auto pelvis=lv::FindSkeletonJoint(skeleton,"Pelvis");
        const std::array feet{lv::FindSkeletonJoint(skeleton,"Foot.L"),lv::FindSkeletonJoint(skeleton,"Foot.R")};
        const double duration=sample.Model()->Animations.at(index).Duration;
        const auto steps=std::max(1L,std::lround(duration*30));
        std::array<float,2> previous{};
        double travel=0;
        int backward=0;
        for (long i=0;i<=steps;++i) {
            sample.Seek(duration*i/steps);
            const auto pose=sample.Evaluate();
            const auto ankle=[&](int side) { return pose.Global.at(feet[side]).TransformPoint({}); };
            const auto left=ankle(0),right=ankle(1);
            const auto z=pose.Global.at(pelvis).TransformPoint({}).Z;
            const std::array relative{left.Z-z,right.Z-z};
            if (i) {
                // Compare the same ankle across a change of supporting foot.
                const auto side=left.Y<=right.Y ? 0 : 1;
                const double delta=previous[side]-relative[side];
                travel+=delta;
                if (delta>0) { ++backward; }
            }
            previous=relative;
        }
        Measure(name+"Duration",duration);
        Measure(name+"BackwardTravel",travel);
        Measure(name+"BackwardShare",100.*backward/steps);
    }

    void Fitting(const Path& executable) {
        current_="fitting";
        lv::Scene scene;
        fitting::Studio room;
        room.Build(scene,executable);
        const auto& b=room.B();
        const auto medium=lv::MeasureGarment(scene.GetObject(b.Top).Model);
        const auto& initial=medium.Chest;
        Measure("bodyChest",initial.BodyCm);
        Measure("mediumEase",initial.EaseCm.value());
        Measure("hipEase",lv::MeasureGarment(scene.GetObject(b.Pants).Model).Hips.EaseCm.value());
        Measure("matchedPants",room.ClosestSize(scene,17,true).value());
        const auto first=Capture(scene,"studio-fitting");
        room.Pin(scene);
        const auto frozen=scene.GetClothSurface(room.A().Top);
        if (!frozen) { throw std::runtime_error("Missing cloth surface for the reference outfit."); }
        const auto revision=frozen->Revision;
        const auto match=room.ClosestSize(scene,18).value();
        Measure("matchedSize",match);
        auto look=b.Style;
        look.Size=match;
        room.Edit(scene,look);
        const auto larger=lv::MeasureGarment(scene.GetObject(b.Top).Model);
        Measure("lengthGain",larger.LengthCm.value()-medium.LengthCm.value());
        Measure("sleeveGain",larger.SleeveLengthCm.value()-medium.SleeveLengthCm.value());
        Measure("easeGain",larger.Chest.EaseCm.value()-initial.EaseCm.value());
        Measure("targetError",std::abs(larger.Chest.EaseCm.value()-18));
        Capture(scene,"fit-sized");
        look.Chest=96.5f;
        look.Top=1;
        look.Finish=2;
        room.Edit(scene,look);
        Measure("refitChest",lv::MeasureGarment(scene.GetObject(b.Top).Model).Chest.BodyCm);
        Measure("referenceFrozen",scene.GetClothSurface(room.A().Top)==frozen && frozen->Revision==revision);
        room.Turn(scene,.93f);
        Measure("changedPixels",static_cast<double>(Changed(first,Capture(scene,"fit-turn"))));
        room.Reset(scene);
        Measure("resetError",std::abs(lv::MeasureGarment(scene.GetObject(b.Top).Model).Chest.EaseCm.value()-initial.EaseCm.value()));
        room.Turn(scene,-.53f);
        const auto pelvis=lv::FindSkeletonJoint(scene.GetObject(b.Wearer).Model->Skeleton,"Pelvis");
        const auto hips=[&] { return scene.EvaluatePose(b.Wearer).Global.at(pelvis).TransformPoint({}); };
        const auto station=[&] { return scene.GetWorldTransform(b.Wearer).TransformPoint(hips()); };
        const auto origin=station();
        const float standing=hips().Y;
        const auto reference=scene.GetClothSurface(room.A().Top);
        double timeError=0,drift=0;
        const auto gait=[&](unsigned clip,int frames,const std::string& name) {
            room.SelectMotion(scene,clip);
            for (int i=0;i<frames;++i) {
                room.Tick(scene,1./30);
                const auto p=station();
                drift=std::max(drift,1000.*std::hypot(p.X-origin.X,p.Z-origin.Z));
            }
            const auto& active=scene.GetAnimation(b.Wearer);
            timeError=std::max(timeError,1000.*std::abs(active.Time()-frames/30.));
            Gait(active,name);
            Capture(scene,"fit-"+name);
        };
        gait(1,9,"walk");
        room.TogglePlayback(scene);
        const auto held=scene.GetClothSurface(b.Top);
        const auto pausedHeight=hips().Y;
        room.Tick(scene,1./30);
        Measure("pauseHeld",!room.Playing() && hips().Y==pausedHeight && scene.GetClothSurface(b.Top)==held);
        gait(2,18,"run");
        Measure("gaitTimeError",timeError);
        Measure("gaitStationDrift",drift);

        room.SelectMotion(scene,3);
        const auto& active=scene.GetAnimation(b.Wearer);
        const double duration=active.Model()->Animations.at(active.Clip().value()).Duration;
        Measure("sitDuration",duration);
        for (int i=0;i<std::ceil(duration*30) && !room.Ended();++i) { room.Tick(scene,1./30); }
        Capture(scene,"fit-sit");
        const auto& skeleton=active.Model()->Skeleton;
        const auto base=lv::ComposePose(skeleton,active.EvaluateBasePose());
        const auto seated=scene.EvaluatePose(b.Wearer);
        double wristDrift=0;
        for (const auto hand:{"Palm.L","Palm.R"}) {
            const auto joint=lv::FindSkeletonJoint(skeleton,hand);
            const auto a=base.Global.at(joint).TransformPoint({});
            const auto p=seated.Global.at(joint).TransformPoint({});
            wristDrift=std::max(wristDrift,1000.*std::hypot(p.X-a.X,p.Z-a.Z));
        }
        Measure("seatedWristDrift",wristDrift);
        Measure("seatedDrop",100*(standing-hips().Y));
        Measure("seatedHold",room.Ended() && !room.Playing() && std::abs(active.Time()-duration)<1.e-5 &&
                             scene.GetClothSurface(room.A().Top)==reference);
    }

    // The portable viewer integrates a kinematic arc. Contact and tyre loads
    // are tested separately by the optional MuJoCo simulation suite.
    void Vehicle(bool bike) {
        current_=bike?"bike":"car";
        lv::Scene scene;
        vehicle::Display display;
        display.Build(scene,bike,false);
        vehicle::Preview drive(bike);
        const auto options=vehicle::Options();
        Require(renderer_.SetQuality(options.Quality,scene));
        frame_.ClearColor=options.ClearColor;
        const auto wheel=[&](int i) {
            return scene.GetWorldTransform(scene.FindObjectByUserKey("vehicle.wheel."+std::to_string(i))).TransformPoint({});
        };
        const auto start=wheel(0);
        Measure("wheelbase",Distance(start,wheel(bike?1:2)));
        const auto first=Capture(scene,"studio-"+current_);
        for (int i=0;i<100;++i) { drive.Advance(.01,1,.2,0); }
        display.Update(scene,drive.Current(),true);
        Measure("speedAt1s",drive.Speed());
        const auto moving=drive.Current();
        Measure("turnOffset",-moving.Chassis.Position.Z);
        if (!bike) {
            const auto heading=[&](int i) {
                const auto axle=lv::Mat4::Rotation(moving.Wheels[i].Rotation).TransformPoint({0,0,1});
                return std::atan2(axle.X,axle.Z);
            };
            Measure("steerDifference",heading(0)-heading(1));
        }
        Measure("changedPixels",static_cast<double>(Changed(first,Capture(scene,current_+"-chase"))));
        for (int i=0;i<100;++i) { drive.Advance(.01,0,0,1); }
        Measure("brakingSpeed",std::abs(drive.Speed()));
        for (int i=0;i<50;++i) { drive.Advance(.01,-1,0,0); }
        Measure("reverseSpeed",drive.Speed());
        drive.Reset();
        display.Update(scene,drive.Current(),false);
        Measure("resetError",1000*Distance(start,wheel(0)));
    }

#ifdef MINVEX_CHECK_ROUTE
    void Route() {
        current_="route";
        lv::Scene scene;
        route::RouteScene port;
        port.Build(scene);
        const auto options=route::Options();
        Require(renderer_.SetQuality(options.Quality,scene));
        frame_.ClearColor=options.ClearColor;
        Measure("direct",port.Distance());
        const auto ready=Capture(scene,"studio-route");
        port.Advance(scene,1.);
        const auto atGate=port.State().Position;
        Measure("firstMetres",Distance(route::Start,atGate));
        const auto before=port.Distance();
        port.SetGate(scene,true);
        Measure("extraDistance",port.Distance()-before);
        port.Advance(scene,1./60);
        const auto state=port.State();
        Measure("replanned",state.LastPlanReason==lv::AgentReason::SolidBlocked && Distance(atGate,state.Position)<1.e-5);
        Measure("changedPixels",static_cast<double>(Changed(ready,Capture(scene,"route-detour"))));
        port.SetGate(scene,true,1);
        port.Advance(scene,.2);
        Measure("unreachable",port.State().Status==lv::AgentStatus::Unreachable && port.Path().empty());
        port.SetGate(scene,false,1);
        port.Advance(scene,9.);
        Measure("arrived",port.State().Status==lv::AgentStatus::Arrived);
        Measure("goalError",1000*Distance(port.State().Position,route::Goal));
        Capture(scene,"route-arrival");
        port.Reset(scene);
        Measure("resetError",1000*Distance(port.State().Position,route::Start));
    }
#endif

#ifdef MINVEX_CHECK_PHYSICS
    void PhysicsLab() {
        current_="physics";
        lv::Scene scene;
        const auto options=physics_lab::Options();
        // With simulation disabled this follows the motorcycle directly.
        // Release that session's GPU buffers before uploading the lab meshes.
        Require(renderer_.Shutdown());
        Require(renderer_.Initialize(target_.Context(),{options.Quality}));
        frame_.ClearColor=options.ClearColor;
        physics_lab::Lab lab;
        lab.Build(scene);
        const auto first=Capture(scene,"studio-physics");
        lab.Advance(scene,2.);
        const auto normal=lab.Read();
        Measure("dropTime",normal.DropTime);
        Measure("impactTime",normal.ImpactTime);
        Measure("momentumError",normal.MomentumError);
        Measure("smooth",normal.SmoothTravel);
        Measure("rough",normal.RoughTravel);
        Measure("changedPixels",static_cast<double>(Changed(first,Capture(scene,"physics-stop"))));
        lab.Reset(scene,true);
        lab.Advance(scene,2.);
        const auto low=lab.Read();
        Measure("halfGravityDrop",low.DropTime);
        Measure("extraTravel",low.SmoothTravel-normal.SmoothTravel);
        Capture(scene,"physics-half");
    }
#endif

#ifdef MINVEX_CHECK_RACK
    void Rack() {
        current_="rack";
        lv::Scene scene;
        const auto id=rack::Build(scene);
        const auto position=[&] { return scene.GetWorldTransform(id).TransformPoint({}); };
        const auto start=position();
        const auto first=Capture(scene,"rack-ready");
        lv::TransformGizmo tool(scene);
        tool.Begin(id,lv::GizmoMode::Translate,lv::GizmoAxis::X);
        tool.Drag(1.47f,.1f);
        tool.Commit();
        Measure("rackTravel",lv::Measure({lv::MeasurementKind::Distance,{start,position()},"Travel"}));
        if (!tool.Undo()) throw std::runtime_error("Missing rack edit.");
        Measure("returnError",Distance(position(),start));
        if (!tool.Redo()) throw std::runtime_error("Missing rack redo.");
        Measure("placementError",Distance(position(),{1.5f,0,0}));
        Measure("changedPixels",static_cast<double>(Changed(first,Capture(scene,"rack-placed"))));
    }
#endif

#ifdef MINVEX_CHECK_GEOMETRY
    void Geometry() {
        current_="geometry";
        lv::Scene scene;
        const auto unit=cooling::Build(scene);
        std::set<lv::ModelHandle> models;
        float pitchError=0;
        const auto position=[&](lv::ObjectId id) { return scene.GetWorldTransform(id).TransformPoint({}); };
        for (std::size_t i=0;i<unit.fins.size();++i) {
            const auto id=unit.fins[i];
            models.insert(scene.GetObject(id).Model);
            if (i) {
                const auto delta=position(id).X-position(unit.fins[i-1]).X;
                pitchError=std::max(pitchError,std::abs(delta-.2f));
            }
        }
        Measure("finCount",static_cast<double>(unit.fins.size()));
        Measure("finModels",static_cast<double>(models.size()));
        Measure("finPitchError",pitchError);
        const auto start=position(unit.pipe);
        const auto first=Capture(scene,"geometry-ready");
        unit.Lift(scene,1);
        Measure("loopLift",position(unit.pipe).Y-start.Y);
        Measure("changedPixels",static_cast<double>(Changed(first,Capture(scene,"geometry-open"))));
        unit.Lift(scene,0);
        Measure("reseatError",Distance(position(unit.pipe),start));
    }
#endif

#ifdef MINVEX_CHECK_DATACENTER
    void DataCenter() {
        current_="datacenter";
        lv::Scene scene;
        datacenter::Room room(scene);
        Measure("rackCount",static_cast<double>(room.racks.size()));
        Measure("idleTemp",room.temperature);
        const auto start=Capture(scene,"dc-idle");
        room.clock.Seek(1);
        room.clock.Record({"pick","D",1});
        room.clock.Seek(2);
        room.clock.Record({"pick","B",1});
        auto path=directory_/"dc-inputs.json";
        Require(lv::SaveTimelineInputs(path,room.clock.Inputs()));
        room.clock.SetInputs(Require(lv::LoadTimelineInputs(path)));
        room.clock.Seek(0);
        room.clock.Play();
        auto forward=room.clock.Advance(4);
        if (forward.Events.size()!=2 || forward.Events[0].ObjectKey!="D" || forward.Events[1].ObjectKey!="B")
            throw std::runtime_error("Selection replay order changed.");
        room.Apply(forward);
        const auto camera=scene.MainCamera.Position;
        const auto phase=room.FanAngle();
        const auto label=room.label;
        Measure("peakTemp",room.temperature);
        Measure("peakPower",room.power);
        Measure("peakAlarm",room.Alert());
        Measure("peakBar",scene.GetObject(room.bars[1]).LocalTransform.Scale.Y);
        const auto peak=Capture(scene,"dc-peak");
        Measure("changedPixels",static_cast<double>(Changed(start,peak)));
        room.Apply(room.clock.Advance(4));
        Measure("recoveryTemp",room.temperature);
        Measure("alarmCleared",!room.Alert());
        Capture(scene,"dc-recovery");
        auto back=room.clock.Seek(4);
        room.Apply(back);
        if (room.label!=label || !room.Alert()) throw std::runtime_error("Timeline state diverged.");
        Measure("seekEvents",static_cast<double>(back.Events.size()));
        Measure("cameraError",Distance(scene.MainCamera.Position,camera));
        Measure("simulationError",std::abs(phase-room.FanAngle()));
        Measure("rewindPixels",static_cast<double>(Changed(peak,Capture(scene,"dc-rewind"))));
    }
#endif

#ifdef MINVEX_CHECK_SITE
    void Site(const Path& executable) {
        current_="site";
        lv::Scene scene;
        const auto building=site::Build(scene,executable.parent_path()/"site.geojson");
        Measure("siteWidth",building.width);
        Measure("siteDepth",building.depth);
        Measure("windows",double(building.upper.Windows.size()+building.lower.Windows.size()));
        Measure("doors",double(building.upper.Doors.size()+building.lower.Doors.size()));
        Measure("treeCount",building.trees);
        Measure("tileCredit",!building.credit.empty());
        const auto position=[&]{return scene.GetWorldTransform(building.upper.Windows.front()).TransformPoint({});};
        auto start=position();
        const auto first=Capture(scene,"site-assembled");
        auto margin=std::min(FrameMargin(scene,building.base),FrameMargin(scene,building.upper.Root));
        building.Separate(scene,1);
        Measure("frameMargin",std::min(margin,FrameMargin(scene,building.upper.Root)));
        Measure("storeyLift",position().Y-start.Y);
        Measure("changedPixels",double(Changed(first,Capture(scene,"site-separated"))));
        building.Separate(scene,0);
        Measure("siteReset",Distance(start,position()));
    }
#endif

#ifdef MINVEX_CHECK_LAB
    void Junction() {
        current_="junction";
        lv::Scene scene;
        lab::Junction city(scene);
        Measure("frameMargin",FrameMargin(scene,city.district));
        auto& trip=city.transit;
        const auto first=Capture(scene,"junction-start");
        unsigned frames=0,moving=0;
        auto until=[&](unsigned tick) {
            while (frames<tick*6) {
                auto walker=[&] {return scene.GetObject(city.walkers.front()).LocalTransform.Position.X;};
                const auto x=walker();
                city.Advance(scene,1./60);
                if (frames<60 && walker()>x) ++moving;
                ++frames;
                if (city.tick!=frames/6) throw std::runtime_error("Transit simulation clock drifted.");
            }
        };
        until(25);
        Capture(scene,"junction-board");
        until(55);
        Measure("changedPixels",double(Changed(first,Capture(scene,"junction-crossing"))));
        until(95);
        Capture(scene,"junction-transfer");
        until(lab::Transit::EndTick);
        Capture(scene,"junction-arrival");
        Measure("population",double(city.walkers.size()));
        Measure("travelGroups",double(trip.Groups.size()));
        Measure("peakPassengers",trip.PeakPassengers);
        Measure("rideDistance",std::min(trip.Groups[0].MetersRidden,trip.Groups[1].MetersRidden));
        Measure("pedestrianCrossings",trip.Crossed);
        Measure("completedTrips",trip.Count(lab::Transit::Stage::Done));
        Measure("walkingFramesInFirstSecond",moving);
        Measure("roadConflicts",trip.Conflicts);
        Measure("crossings",double(std::ranges::count_if(trip.Roads.Crossings(),
            [](auto c){return c.Node%3==1;})));
        city.Reset(scene);
        Measure("rewindPixels",double(Changed(first,Capture(scene,"junction-reset"))));
    }
    void Thermal() {
        current_="thermal";
        lv::Scene scene;
        lab::Thermal heat(scene);
        Measure("temperature",heat.center);
        Measure("boundaryError",heat.boundaryError);
        Measure("volumeSamples",double(heat.count));
        Measure("slicePixels",double(heat.pixels));
        const auto volume=Capture(scene,"thermal-volume");
        heat.Section(scene,true);
        Measure("changedPixels",double(Changed(volume,Capture(scene,"thermal-slice"))));
    }
#endif
    void Survey() {
        current_="survey";
        lv::Scene scene;
        const auto terrain=survey::Build(scene);
        const auto& grid=*scene.GetObject(terrain).Model->Terrain;
        const auto options=survey::Options();
        Require(renderer_.SetQuality(options.Quality,scene));
        frame_.ClearColor=options.ClearColor;
        Measure("width",grid.Width());
        Measure("depth",grid.Depth());
        Measure("waterLevel",scene.GetWaterSurface().value().Center.Y);
        Measure("terrainLayers",static_cast<double>(grid.Surface().value().Layers.size()));
        const auto view=Capture(scene,"alpine-survey");
        scene.MainCamera=survey::Camera(grid,true,true);
        const auto ray=lv::ScreenRay(scene.MainCamera,{Width,Height},Width/2,Height/2);
        const auto hit=scene.PickSurface(ray,terrain);
        if (!hit) { throw std::runtime_error("Map center missed the terrain."); }
        const auto expected=grid.Sample(grid.Width()/2,grid.Depth()/2).value();
        Measure("heightError",std::abs(grid.Layout().Origin.Elevation+hit->Position.Y-expected.Elevation));
        Measure("mapPickError",std::hypot(hit->Position.X-grid.Width()/2,hit->Position.Z-grid.Depth()/2));
        Measure("changedPixels",static_cast<double>(Changed(view,Capture(scene,"survey-map"))));
    }

    bool Report(std::ostream& out) {
        Require(renderer_.Shutdown());
        bool ok=true;
        std::ostringstream rows;
        rows<<std::setprecision(12);
        for (const auto& rule:Rules) {
            const auto sample=samples_.find({rule.Scene,rule.Name});
            const bool found=sample!=samples_.end();
            const bool pass=found && sample->second>=rule.Min && sample->second<=rule.Max;
            if (!pass) {
                ok=false;
                std::fprintf(stderr,"FAIL %s.%s (required %.9g to %.9g %s)\n",
                             rule.Scene,rule.Name,rule.Min,rule.Max,rule.Unit);
            }
            if (&rule!=Rules) { rows<<",\n"; }
            rows<<"    {\"scene\":\""<<rule.Scene<<"\",\"name\":\""<<rule.Name<<"\",\"unit\":\""<<rule.Unit
                <<"\",\"min\":"<<rule.Min<<",\"max\":"<<rule.Max<<",\"actual\":";
            if (found) { rows<<sample->second; samples_.erase(sample); }
            else { rows<<"null"; }
            if (std::string_view(rule.Unit)=="image") { rows<<",\"file\":\""<<rule.Name<<".png\""; }
            rows<<",\"pass\":"<<(pass?"true":"false")<<"}";
        }
        if (!samples_.empty()) { throw std::runtime_error("No rule for "+samples_.begin()->first.second); }
        out<<"{\n  \"format\":\"MinvexSceneResults\",\"version\":1,\"engineVersion\":\""<<lv::Version
           <<"\",\n  \"backend\":\""<<(target_.Context().Backend==lv::GraphicsBackend::D3D11 ? "D3D11":"Metal")
           <<"\",\"width\":"<<Width<<",\"height\":"<<Height<<",\"status\":\""<<(ok?"PASS":"FAIL")
           <<"\",\n  \"checks\":[\n"<<rows.str()<<"\n  ]\n}\n";
        return ok;
    }
};

int Run(const Path& output,const Path& executable) {
    std::filesystem::create_directories(output);
    std::ofstream file(output/"results.json",std::ios::trunc);
    file.exceptions(std::ios::failbit|std::ios::badbit);
    try {
        // Invalidate the previous report before rendering into the same folder.
        std::ofstream page(output/"index.html",std::ios::trunc);
        page.exceptions(std::ios::failbit|std::ios::badbit);
        Checks checks(output);
        checks.Camera();
        checks.Robot();
        checks.Skin();
#ifdef MINVEX_CHECK_RACK
        checks.Rack();
#endif
#ifdef MINVEX_CHECK_GEOMETRY
        checks.Geometry();
#endif
#ifdef MINVEX_CHECK_DATACENTER
        checks.DataCenter();
#endif
#ifdef MINVEX_CHECK_SITE
        checks.Site(executable);
#endif
#ifdef MINVEX_CHECK_LAB
        checks.Junction();
        checks.Thermal();
#endif
        checks.Fitting(executable);
        checks.Vehicle(false);
        checks.Vehicle(true);
#ifdef MINVEX_CHECK_ROUTE
        checks.Route();
#endif
#ifdef MINVEX_CHECK_PHYSICS
        checks.PhysicsLab();
#endif
        checks.Survey();
        std::ostringstream json;
        const bool ok=checks.Report(json);
        const auto data=json.str();
        constexpr auto split=Html.find(Marker);
        // Only the validated ASCII identifiers and numeric values are embedded.
        page<<Html.substr(0,split)<<data<<Html.substr(split+Marker.size());
        page.close();
        file<<data;
        file.close();
        std::printf("Minvex scene checks: %s (%zu rules). See index.html and results.json.\n",ok?"PASS":"FAIL",std::size(Rules));
        return ok ? 0 : 1;
    } catch (...) {
        if (file) { file<<"{\"format\":\"MinvexSceneResults\",\"version\":1,\"status\":\"ERROR\"}\n"; }
        throw;
    }
}
} // namespace

#if defined(_WIN32)
int wmain(int argc,wchar_t** argv) {
#else
int main(int argc,char** argv) {
#endif
    if (argc!=2 || !*argv[1]) { std::fputs("Usage: minvex_scene_check <output-directory>\n",stderr); return 2; }
    return capture::GraphicsScope([&] {
        try { return Run(argv[1],argv[0]); }
        catch (const std::exception& e) { std::fprintf(stderr,"%s\n",e.what()); return 1; }
    });
}
