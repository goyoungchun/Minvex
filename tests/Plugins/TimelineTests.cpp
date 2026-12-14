#include <minvex/Timeline.h>
#include <minvex/Scene.h>
#include <cmath>
#include <fstream>
#include <iostream>

namespace {
using namespace lv;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)
template<class F> void Reject(F f) {
    try { f(); } catch (const std::invalid_argument&) {return;}
    throw std::runtime_error("Invalid timeline accepted.");
}
void Playback() {
    Timeline t;
    t.AddTrack("x",{{0,0},{2,8}});
    t.AddTrack("y",{{0,1},{1,3}},TrackInterpolation::Step);
    t.AddTrack("z",{{1,2},{3,10}},TrackInterpolation::SmoothStep);
    CHECK(!t.Playing() && t.Duration()==3 && t.Advance(4).Time==0);
    t.Record({"pick","A"});
    t.Seek(1);
    t.Record({"pick","B"});
    t.Record({"pick","C"});
    t.Seek(.5);
    t.Record({"show","A"});
    CHECK(t.Inputs().size()==4 && t.Inputs()[1].Event.Name=="show");
    t.Seek(-5);
    t.SetRate(2);
    t.Play();
    auto f=t.Advance(.5);
    CHECK(f.Time==1 && f.Events.size()==3 && f.Latest.at("pick").ObjectKey=="C");
    CHECK(f.Values.at("x")==4 && f.Values.at("y")==3 && f.Values.at("z")==2);
    CHECK(t.Advance(0).Events.empty() && t.Advance(.25).Values.at("z")==3.25);
    CHECK(t.Seek(1).Events.empty() && t.Seek(1).Values==f.Values);
    t.Pause();
    CHECK(t.Advance(9).Time==1);
    t.SetRate(-.5);
    t.Play();
    auto reverse=t.Advance(1);
    CHECK(reverse.Time==.5 && reverse.Latest.at("pick").ObjectKey=="A" && reverse.Events.empty());
    CHECK(t.Advance(4).Time==0 && !t.Playing());
    t.SetRate(1);
    t.Play();
    CHECK(t.Advance(10).Events.size()==3 && !t.Playing() && t.Time()==3);
    t.SetInterpolation("x",TrackInterpolation::Step);
    CHECK(t.Seek(1).Values.at("x")==0);
    Reject([&]{t.AddTrack("x",{{1,2}});});
    Reject([&]{t.AddTrack("bad",{{1,2},{1,3}});});
    Reject([&]{t.SetInputs({{4,{"event"}}});});
    Reject([&]{t.SetInputs({{2,{"event"}},{1,{"event"}}});});
    Reject([&]{t.SetRate(0);});
    Reject([&]{t.Advance(-1);});
    Reject([&]{t.Seek(NAN);});
    Reject([&]{t.Record({"",{},1});});
    CHECK(t.Inputs().size()==4);
}
void Outputs() {
    Scene scene;
    const auto id=scene.CreateObject();
    scene.SetUserKey(id,"fan");
    Timeline t;
    t.AddTrack("x",{{0,0},{2,4}});
    TimelineBindings b;
    b.Objects={{"x",{"fan",SceneProperty::PositionX}}};
    b.CameraTarget[0]="x";
    double sim=-1,label=-1;
    b.SampleSimulation=[&](double s){sim=2*s;};
    b.UpdateUi=[&](const TimelineFrame& f){CHECK(sim==f.Time*2); label=f.Values.at("x");};
    for (auto time : {1.,2.,0.,1.}) {
        CHECK(ApplyTimelineFrame(scene,t.Seek(time),b));
        CHECK(sim==label && label==time*2 && scene.MainCamera.Target.X==label &&
              scene.GetObject(id).LocalTransform.Position.X==label);
    }
    b.CameraPosition[1]="absent";
    CHECK(!ApplyTimelineFrame(scene,t.Seek(0),b));
    CHECK(scene.GetObject(id).LocalTransform.Position.X==2 && label==2);
    b.CameraPosition[1].clear();
    b.UpdateUi=[](const auto&){throw std::runtime_error("Adapter failure");};
    CHECK(ApplyTimelineFrame(scene,t.Sample(),b).Error().Code==ErrorCode::CallbackFailure);
}
void Files() {
    const std::filesystem::path path="test.timeline.inputs.json";
    std::vector<TimedInput> inputs={{0,{"pick","rack",1}},{.5,{"step","",2}}};
    CHECK(SaveTimelineInputs(path,inputs));
    const auto result=LoadTimelineInputs(path);
    CHECK(result && result.Value().size()==2 && result.Value()[1].Event.Value==2);
    inputs[1].Time=-1;
    CHECK(!SaveTimelineInputs(path,inputs) && LoadTimelineInputs(path));
    for (auto json : {R"({"format":"MinvexTimelineInputs","version":2,"inputs":[]})",
                      R"({"format":"MinvexTimelineInputs","version":1,"inputs":[{"time":0}]})",
                      R"({"format":"MinvexTimelineInputs","version":1,"inputs":[],"extra":0})"}) {
        std::ofstream(path)<<json;
        CHECK(LoadTimelineInputs(path).Error().Code==ErrorCode::InvalidData);
    }
}
}
int main() try {
    Playback();
    Outputs();
    Files();
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
