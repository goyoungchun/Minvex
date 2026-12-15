#include "CameraScene.h"
#include "ProceduralScene.h"
#include "SkinningScene.h"
#include "SurveyScene.h"
#include "FitStudio.h"
#include "VehicleScene.h"
#ifdef MINVEX_CHECK_LAB
#include "LabScene.h"
#endif
#ifdef MINVEX_CHECK_STOP
#include "SmartStop.h"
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

// Capture the live scene builders at fixed times. Only dedicated overlay
// captures include UI. Every declared rule must have exactly one measurement.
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
        Measure("matchedPants",room.ClosestSize(scene,fitting::HipEaseCm,true).value());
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
        const auto hall=rack::Build(scene);
        const auto id=hall.rack;
        const auto lit=[&] {
            return double(std::ranges::count_if(hall.blades,[&](auto led) {
                return scene.GetMaterial(led,0).BaseColor==rack::Ice;
            }));
        };
        Measure("centralBlades",lit());
        Measure("frameMargin",FrameMargin(scene,hall.deck));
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
        hall.Apply(scene,10,false,0);
        Measure("fullBlades",lit());
        const auto placed=Capture(scene,"rack-placed");
        Measure("changedPixels",double(Changed(first,placed)));
        hall.Apply(scene,10,true,0);
        Measure("failedFeedBlades",lit());
        Measure("faultPixels",double(Changed(placed,Capture(scene,"rack-failover"))));
        tool.Begin(id,lv::GizmoMode::Translate,lv::GizmoAxis::X);
        tool.SnapToPoint({-.75f,0,0});
        hall.Apply(scene,10,false,0);
        Measure("misalignedBlocked",lit()==0 && rack::Dock({{0,.1f,0}})<0 &&
                rack::Dock({{},studio::Rotate({0,1,0},studio::Pi)})<0 &&
                rack::Dock({{},{},{1.25f,1,1}})<0);
        tool.SnapToPoint({-1.5f,0,0});
        tool.Commit();
        hall.Apply(scene,10,false,0);
        Measure("leftFeedBlades",lit());
    }
#endif

#ifdef MINVEX_CHECK_GEOMETRY
    void Geometry() {
        current_="geometry";
        lv::Scene scene;
        auto unit=cooling::Build(scene);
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
        auto& circuit=unit.state;
        const auto initial=circuit.hot;
        circuit.Advance(4);
        unit.Update(scene);
        Measure("steadyError",std::abs(circuit.hot-initial));
        const auto first=Capture(scene,"geometry-ready");
        circuit.pump=false;
        circuit.Advance(8);
        unit.Update(scene);
        Measure("stallTemp",circuit.hot);
        Measure("stallFlow",circuit.flow);
        const auto indicators=[&](studio::Color color) {
            return std::ranges::all_of(unit.arrows,[&](auto id) {return scene.GetMaterial(id,0).BaseColor==color;});
        };
        Measure("stallAlarm",circuit.Alert() && indicators(unit.FlowOff));
        Measure("changedPixels",static_cast<double>(Changed(first,Capture(scene,"geometry-stall"))));
        auto prolonged=circuit;
        prolonged.Advance(4);
        Measure("cutoff",prolonged.tripped && prolonged.Input()==0 && prolonged.hot<=67.1);
        circuit.pump=true;
        circuit.Advance(16);
        unit.Update(scene);
        Measure("restoredTemp",circuit.hot);
        Measure("restoredFlow",circuit.flow);
        Measure("coolingRestored",!circuit.Alert() && indicators(unit.FlowOn));
        Capture(scene,"geometry-recovery");
    }
#endif

#ifdef MINVEX_CHECK_DATACENTER
    void DataCenter() {
        current_="datacenter";
        lv::Scene scene;
        datacenter::Room room(scene);
        Measure("rackCount",static_cast<double>(room.racks.size()));
        Measure("idleTemp",room.temperature);
        Measure("idleSource",room.hottest==4 && room.maximum==25);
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
        // The red plume in the actual framebuffer must be centered on B.
        // Stay above the outlets to exclude the red power bar and fascia.
        const auto plumeError=[](const lv::Scene& view,lv::ObjectId rack,const Pixels& pixels) {
            const auto world=view.GetWorldTransform(rack);
            const auto project=[&](float y) {
                return lv::WorldToScreen(view.MainCamera,{Width,Height},world.TransformPoint({0,y,0}));
            };
            const int bottom=std::clamp(int(project(1.373f).Y),0,Height);
            int count=0;
            double sum=0;
            for (int y=0;y<bottom;++y) for (int x=0;x<Width;++x) {
                const auto i=4*(x+y*Width);
                if (pixels[i]>45 && pixels[i]>2*std::max(pixels[i+1],pixels[i+2])) {
                    sum+=x+.5;
                    ++count;
                }
            }
            return count>=120 ? std::abs(sum/count-project(1.94f).X) : double(Width);
        };
        const auto peakError=plumeError(scene,room.racks[1],peak);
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
        // Reposition B to rule out an emitter or alarm fixed to a world-space
        // pitch. Check all six attachments through both threshold crossings.
        auto transform=scene.GetObject(room.racks[1]).LocalTransform;
        transform.Position.Z+=.4f;
        scene.SetTransform(room.racks[1],transform);
        double alignment=0;
        bool sync=true;
        for (const auto time : {0.,1.,2.79,2.8,4.,5.5,5.51,8.,4.}) {
            const auto frame=room.clock.Seek(time);
            room.Apply(frame);
            const auto index=time==0 ? 4u : 1u;
            const auto alarm=scene.FindObjectByUserKey("alarm");
            sync&=room.hottest==index && scene.GetObject(alarm).Parent==room.racks[index] &&
                  room.Alert()==(time>=2.8 && time<=5.5);
            for (std::size_t i=0;i<room.racks.size();++i) {
                const auto actual=scene.GetWorldTransform(room.outlets[i]).TransformPoint({});
                const auto expected=scene.GetWorldTransform(room.racks[i]).TransformPoint({0,1.373f,0});
                alignment=std::max(alignment,Distance(actual,expected));
                const auto color=lv::MapColor(frame.Values.at("temp"+datacenter::Name(i)),datacenter::Temperatures);
                sync&=scene.GetMaterial(room.outlets[i],0).BaseColor==color &&
                      scene.GetMaterial(room.bars[i],0).BaseColor==color;
            }
        }
        Measure("outletError",alignment);
        Measure("thermalSync",sync);
        lv::Scene dense;
        datacenter::Room cloud(dense,true);
        cloud.Apply(cloud.clock.Seek(4));
        std::size_t points=0;
        for (auto outlet:cloud.outlets)
            points+=dense.GetObject(outlet).Model->Meshes.front().Primitives.front().Geometry.Vertices.size()/6;
        Measure("exhaustPoints",double(points));
        const auto denseError=plumeError(dense,cloud.racks[1],Capture(dense,"dc-dense"));
        Measure("plumeError",std::max(peakError,denseError));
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
        Measure("frameMargin",std::min(FrameMargin(scene,building.base),FrameMargin(scene,building.upper.Root)));
        site::Microgrid time;
        time.Advance(240);
        building.Apply(scene,time);
        Measure("noonPv",time.Sample().solar);
        Measure("noonExport",-time.Sample().grid);
        const auto first=Capture(scene,"site-noon");
        const auto shade=scene.GetObject(building.shades).LocalTransform.Scale.Z;
        time.cloudy=true;
        time.charging=true;
        building.Apply(scene,time);
        Measure("shadeRetraction",shade-scene.GetObject(building.shades).LocalTransform.Scale.Z);
        Measure("cloudImport",time.Sample().grid);
        Measure("batteryDelivery",-time.Sample().battery);
        Capture(scene,"site-charging");
        const auto initial=time.energy;
        double error=0;
        for (int step=0;step<480;++step) {
            const auto flow=time.Sample();
            const auto previous=time.energy;
            time.Advance(1);
            const double balance=flow.grid+flow.solar-flow.demand-(time.energy-previous)*60.;
            error=std::max(error,std::abs(balance));
        }
        Measure("balanceError",error);
        Measure("energyDelivered",initial-time.energy);
        building.Apply(scene,time);
        Measure("nightLighting",scene.GetMaterial(building.lamps,0).EmissiveStrength);
        Measure("changedPixels",double(Changed(first,Capture(scene,"site-night"))));
    }
#endif

#ifdef MINVEX_CHECK_LAB
    void Junction() {
        current_="junction";
        lv::Scene scene;
        lab::Junction city(scene);
        using View=lab::Junction::View;
        Measure("frameMargin",FrameMargin(scene,city.signals.platforms));
        Measure("signalHeads",double(city.signals.headCount));
        Measure("outerVehicles",double(city.express.size()));
        auto& trip=city.transit;
        const auto first=Capture(scene,"junction-start");
        auto opening=[&](int i) {
            return (i%2?1.f:-1.f)*scene.GetObject(city.doors.panels[i]).LocalTransform.Position.X-.71f;
        };
        auto bus=[&](int i) {return scene.GetObject(city.cars[i]).LocalTransform.Position;};
        float closureError=0;
        float routeMargin=Height;
        double seatError=0;
        unsigned frames=0,moving=0;
        auto until=[&](unsigned tick) {
            while (frames<tick*6) {
                auto walker=[&] {return scene.GetObject(city.walkers.front()).LocalTransform.Position.X;};
                const auto previousX=walker();
                const std::array before{bus(0),bus(1)};
                const std::array doorBefore{opening(0),opening(1),opening(2),opening(3)};
                city.Advance(scene,1./60);
                for (int i=0;i<2;++i) {
                    const auto world=scene.GetWorldTransform(city.cars[i]);
                    if (city.view==View::Transfer) {
                        for (float x:{-2.16f,2.16f}) for (float z:{-1.f,1.f}) for (float y:{0.f,2.5f}) {
                            const auto p=lv::WorldToScreen(scene.MainCamera,{Width,Height},world.TransformPoint({x,y,z}));
                            routeMargin=std::min({routeMargin,p.X,p.Y,Width-p.X,Height-p.Y});
                        }
                    }
                    if (city.riding[i]) for (int j=0;j<2;++j) {
                        const auto p=scene.GetObject(city.walkers[2*i+j]).LocalTransform.Position;
                        seatError=std::max(seatError,Distance(p,world.TransformPoint({j?.71f:-.71f,.58f,0})));
                    }
                    if (Distance(before[i],bus(i))>.001)
                        closureError=std::max({closureError,std::abs(doorBefore[2*i]),std::abs(doorBefore[2*i+1]),
                                             std::abs(opening(2*i)),std::abs(opening(2*i+1))});
                    if (city.tick==trip.Tick && trip.Go(i)!=(city.signals.main[i]==lab::street::Aspect::Go))
                        throw std::runtime_error("Signal head and route permission differ.");
                }
                if (frames<60 && walker()>previousX) ++moving;
                if (city.tick==trip.Tick) {
                    for (const auto& group:city.signals.circuits) {
                        const auto phase=unsigned(group.current.value());
                        if (scene.GetMaterial(group.lamps,0).BaseColor!=lab::street::Signals::tints[phase] ||
                            scene.GetObject(group.lamps).LocalTransform.Position.Y!=(1-int(phase))*.55f)
                            throw std::runtime_error("Signal lamp tint or position differs from its phase.");
                    }
                    for (int i=0;i<4;++i) {
                        const auto& sign=city.signals.walkers[i];
                        const int walk=trip.WalkLight(i/2+2);
                        if (Distance(scene.GetObject(sign.icons[walk]).LocalTransform.Position,sign.face)>.001 ||
                            Distance(scene.GetObject(sign.icons[!walk]).LocalTransform.Position,sign.inside)>.001)
                            throw std::runtime_error("Pedestrian signal differs from crossing permission.");
                    }
                }
                ++frames;
                if (city.tick!=frames/6) throw std::runtime_error("Transit simulation clock drifted.");
            }
        };
        until(25);
        Measure("doorOpening",std::min({opening(0),opening(1),opening(2),opening(3)}));
        city.SetView(scene,View::Curb);
        Capture(scene,"junction-board");
        until(45);
        Capture(scene,"junction-curb");
        city.SetView(scene,View::Transfer);
        until(55);
        Measure("changedPixels",double(Changed(first,Capture(scene,"junction-crossing"))));
        city.SetView(scene,View::District);
        Measure("gridMargin",FrameMargin(scene,city.district));
        Capture(scene,"junction-grid");
        city.SetView(scene,View::Transfer);
        until(95);
        Capture(scene,"junction-split");
        until(200);
        Capture(scene,"junction-park");
        until(243);
        Capture(scene,"junction-tower");
        until(373);
        Capture(scene,"junction-return");
        until(405);
        Capture(scene,"junction-transfer");
        until(lab::Transit::EndTick);
        Capture(scene,"junction-arrival");
        Measure("population",double(city.walkers.size()));
        Measure("travelGroups",double(trip.Groups.size()));
        Measure("peakPassengers",trip.PeakPassengers);
        Measure("parkRide",trip.Groups[0].MetersRidden);
        Measure("towerRide",trip.Groups[1].MetersRidden);
        Measure("routeMargin",routeMargin);
        Measure("seatError",seatError);
        Measure("pedestrianCrossings",trip.Crossed);
        Measure("completedTrips",trip.Count(lab::Transit::Stage::Done));
        Measure("walkingFramesInFirstSecond",moving);
        Measure("roadConflicts",trip.Conflicts);
        Measure("outerCrossings",trip.Outer.Passed());
        Measure("sidewalkArrivals",trip.Sidewalks.Stats().Arrived);
        Measure("doorTravelError",closureError);
        Measure("crossings",trip.Passed());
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
#ifdef MINVEX_CHECK_STOP
    void SmartStop(const Path& executable) {
        current_="smartstop";
        const auto folder=executable.parent_path()/"stop";
        using enum lv::RuleState;
        using Look=lab::StopLook;
        std::array<Pixels,2> previous;
        unsigned matched=0,events=0,arrivals=0,conflicts=0,loads=0,readable=0,colors=0,alerts=0;
        for (const auto look : {Look::A,Look::B,Look::C,Look::D}) {
            lv::Scene scene;
            stop::Station station(scene);
            station.Appearance(look,folder/"surfaces.glb");
            auto& city=*station.city;
            if (city.look!=look) throw std::runtime_error("Missing stop appearance: "+city.lookError);
            if (look==Look::A) Measure("lightPackLoads",city.surfaces!=lv::NoObject);
            loads+=city.surfaces!=lv::NoObject;
            station.Open(folder/"temperature.csv",false);
            const auto lamp=scene.FindObjectByUserKey("stop.warning");
            const std::string variant(1,char('A'+int(look)));
            // Decode actual linear RGB samples at each segment centre. Merely
            // inspecting the material would miss occlusion by a misplaced lamp.
            auto readSign=[&](const Pixels& pixels,std::array<int,3> expected) {
                const auto body=scene.GetWorldTransform(scene.FindObjectByUserKey("stop.temperature"));
                auto pixel=[&](float x,float y) {
                    const auto p=lv::WorldToScreen(scene.MainCamera,{Width,Height},body.TransformPoint({x,y,.114f}));
                    if (p.X<1 || p.Y<1 || p.X>=Width-1 || p.Y>=Height-1)
                        throw std::runtime_error("Temperature display out of view.");
                    return (int(p.Y)*Width+int(p.X))*4;
                };
                auto lit=[&](float x,float y) {
                    const auto index=pixel(x,y);
                    return std::max(pixels[index],pixels[index+1])>40;
                };
                // Check the red plaque and the white stem, gap and dot of '!'.
                auto red=[&](float x,float y) {
                    const auto j=pixel(x,y);
                    return pixels[j]>60 && pixels[j]>3*pixels[j+1] && pixels[j]>3*pixels[j+2];
                };
                auto white=[&](float x,float y) {
                    const auto j=pixel(x,y);
                    return std::min({pixels[j],pixels[j+1],pixels[j+2]})>120;
                };
                const bool plaque=red(-.43f,.46f) && red(.35f,.46f);
                if (station.state==Warning ?
                    plaque && white(-.534f,.502f) && red(-.534f,.416f) && white(-.534f,.376f) :
                    !plaque) ++alerts;
                if (lit(-.538f,0)!=(station.state!=Normal)) return;
                if (lit(.027f,-.145f)!=(station.state!=Unknown)) return;
                // The middle bar of the first digit is lit for 2, 3 and '-'.
                const auto center=pixel(-.305f,0);
                const int r=pixels[center],g=pixels[center+1],b=pixels[center+2];
                if (station.state==Warning ? r>2*g && r>2*b :
                    station.state==Normal ? g>2*r && b>2*r : r>g && 2*g>=r && g>2*b) ++colors;
                for (int digit=0;digit<3;++digit) {
                    const float x=-.305f+.206f*digit+(digit==2?.043f:0);
                    int mask=0;
                    constexpr int dx[]{0,1,1,0,-1,-1,0},dy[]{2,1,-1,-2,-1,1,0};
                    for (int bit=0;bit<7;++bit)
                        if (lit(x+.073f*dx[bit],.073f*dy[bit])) mask|=1<<bit;
                    if (mask!=expected[digit]) return;
                }
                ++readable;
            };
            unsigned frame=0;
            auto until=[&](unsigned end,lv::RuleState expected,double temperature) {
                while (frame<end) {
                    city.Advance(scene,1./60);
                    ++frame;
                }
                station.Poll(frame/60.);
                const float strength=scene.GetMaterial(lamp,0).EmissiveStrength;
                if (station.state==expected && station.sample.TempC==temperature &&
                    strength==(expected==Warning?3.f:expected==Normal?0.f:1.1f)) ++matched;
            };
            until(0,Normal,29.8);
            until(60,Warning,30);
            until(120,Warning,31.2);
            for (int i=0;i<2;++i) {
                if (!i) until(150,Warning,31.2);
                else until(270,Normal,29.4);
                const auto label=variant+(i?"-normal":"-hot");
                auto image=Capture(scene,"stop-"+label);
                readSign(image,i?std::array{91,111,102}:std::array{79,6,91}); // 29.4 / 31.2
                if (look!=Look::A) Measure(label+"-delta",double(Changed(previous[i],image)));
                previous[i]=std::move(image);
            }
            until(366,Unknown,29.4);
            readSign(Capture(scene,"stop-"+variant+"-late"),{64,64,64});
            until(426,Warning,30.4);
            readSign(Capture(scene,"stop-"+variant+"-recovered"),{79,63,102});
            events+=unsigned(station.transitions);
            while (frame++<lab::Transit::EndTick*6) city.Advance(scene,1./60);
            arrivals+=city.arrived;
            conflicts+=city.transit.Conflicts;
            if (look==Look::D) {
                // Hold the street still and deliver multiple samples in one poll.
                // Compare the plot itself, excluding its title, value and axes.
                auto& ui=renderer_.GetUi();
                studio::LiveGraph graph(ui,stop::TemperatureGraphOptions(),3);
                station.Open(folder/"temperature.csv",false);
                stop::BindTemperatureGraph(station,graph);
                station.Poll(2.5);
                const auto hot=Capture(scene,"stop-graph-hot");
                station.Poll(4.5);
                const auto normal=Capture(scene,"stop-graph-normal");
                const auto layout=Require(ui.ResolveLayout(Width,Height));
                const auto box=layout.at(0);
                if (box.Id!=graph.Panel() || box.Transform[4]<0 || box.Transform[5]<0 ||
                    box.Transform[4]+box.Width>Width || box.Transform[5]+box.Height>Height)
                    throw std::runtime_error("Expected a single graph inside the viewport.");
                auto changed=[&](const Pixels& before,const Pixels& after) {
                    unsigned count=0;
                    for (int y=48;y<int(box.Height)-30;++y) {
                        for (int x=69;x<int(box.Width)-16;++x) {
                            const auto i=((int(box.Transform[5])+y)*Width+int(box.Transform[4])+x)*4;
                            if (std::abs(before[i+1]-after[i+1])>=64) ++count;
                        }
                    }
                    return count;
                };
                Measure("graphUpdate",changed(hot,normal));
                auto click=[&](std::size_t index) {
                    const auto b=Require(ui.ResolveLayout(Width,Height)).at(index+1);
                    for (auto type:{lv::UiInputType::Down,lv::UiInputType::Up})
                        Require(ui.ProcessInput({type,b.Transform[4]+b.Width/2,b.Transform[5]+b.Height/2},Width,Height));
                    const auto actions=Require(ui.PollActivations());
                    if (actions.size()!=1 || !graph.Activate(actions.front()))
                        throw std::runtime_error("Graph toolbar did not respond.");
                    Require(ui.ProcessInput({lv::UiInputType::Cancel},Width,Height));
                };
                // No new reading between captures. Each view must use the same history.
                click(0);
                const auto curve=Capture(scene,"stop-graph-curve");
                click(4);click(4);
                if (graph.Options().CurveStrength!=.5f) throw std::runtime_error("Expected 50% curve strength.");
                Measure("graphCurveStrength",changed(curve,Capture(scene,"stop-graph-curve-half")));
                click(4);click(4);click(0);
                const auto curveArea=Capture(scene,"stop-graph-curve-area");
                click(1);click(1);click(2);click(3);
                Capture(scene,"stop-graph-curve-average");
                click(1);click(2);click(3);click(3);
                click(0);
                const auto step=Capture(scene,"stop-graph-step");
                click(0);
                const auto bars=Capture(scene,"stop-graph-bars");
                click(0);
                const auto dots=Capture(scene,"stop-graph-points");
                click(0);
                const auto line=Capture(scene,"stop-graph-line");
                Measure("graphCurve",std::min(changed(line,curve),changed(normal,curveArea)));
                Measure("graphStyles",std::min({changed(step,bars),changed(bars,dots),changed(dots,line),changed(line,step)}));
                click(0);
                click(1);click(1);click(2);click(3);click(3);
                if (graph.Options().WindowSeconds!=5 || !graph.Options().Overlays[0].Visible)
                    throw std::runtime_error("Expected the average over a five-second plot.");
                Capture(scene,"stop-graph-average");
                click(1);click(2);click(3);
                Measure("graphRestore",changed(normal,Capture(scene,"stop-graph-restored")));
                station.Poll(7.1);
                const auto recovered=Capture(scene,"stop-graph-recovered");
                Measure("graphReconnect",changed(normal,recovered));
                station.OnReading={};
                graph.Close();
            }
        }
        Measure("packLoads",loads);
        Measure("matchedStates",matched);
        Measure("readableSigns",readable);
        Measure("stateColors",colors);
        Measure("heatAlerts",alerts);
        Measure("events",events);
        Measure("arrivals",arrivals);
        Measure("conflicts",conflicts);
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
#ifdef MINVEX_CHECK_STOP
        checks.SmartStop(executable);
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
