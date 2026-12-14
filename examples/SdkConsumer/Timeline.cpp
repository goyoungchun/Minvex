#include <minvex/Timeline.h>
#include <minvex/Visualization.h>
#include <iostream>

namespace {
template<class T> T Require(lv::Result<T> result) {
    if (!result) throw std::runtime_error(result.Error().Message);
    return std::move(result).Value();
}
}
#if defined(_WIN32)
int wmain(int argc,wchar_t** argv) try {
#else
int main(int argc,char** argv) try {
#endif
    using namespace lv;
    if (argc!=3) throw std::invalid_argument("Usage: minvex_sdk_timeline rack.csv inputs.json");
    Timeline clock(Require(LoadDataRecording(argv[1])),TrackInterpolation::Linear);
    clock.AddTrack("eye",{{0,0},{2,2}},TrackInterpolation::SmoothStep);
    clock.Seek(.5);
    clock.Record({"pick","rack",1});
    Require(SaveTimelineInputs(argv[2],clock.Inputs()));
    clock.SetInputs(Require(LoadTimelineInputs(argv[2])));
    Scene scene;
    auto bar=scene.AddModel(MakeGeometryModel(MakeBox({1,1,1})));
    scene.SetUserKey(bar,"rack");
    TimelineBindings outputs;
    outputs.Objects={{"powerW",{"rack",SceneProperty::ScaleY},.001}};
    outputs.CameraPosition[0]="eye";
    outputs.UpdateUi=[&](const TimelineFrame& f) {
        auto material=scene.GetMaterial(bar,0);
        material.BaseColor=MapColor(f.Values.at("tempC"),{20,30});
        scene.SetMaterial(bar,0,material);
        std::cout<<FormatDataLabel(f.Time,"s")<<"  "<<FormatDataLabel(f.Values.at("tempC"),"C")
                 <<"  "<<FormatDataLabel(f.Values.at("powerW"),"W",0)<<"\n";
    };
    clock.Seek(0);
    clock.Play();
    const auto peak=clock.Advance(1);
    Require(ApplyTimelineFrame(scene,peak,outputs));
    Require(ApplyTimelineFrame(scene,clock.Advance(1),outputs));
    const auto back=clock.Seek(1);
    Require(ApplyTimelineFrame(scene,back,outputs));
    if (peak.Events.size()!=1 || !back.Events.empty() || back.Latest.at("pick").ObjectKey!="rack" ||
        scene.MainCamera.Position.X!=1 || scene.GetObject(bar).LocalTransform.Scale.Y!=2.5f ||
        scene.GetMaterial(bar,0).BaseColor!=ColorScale{}.High)
        throw std::runtime_error("Timeline state diverged.");
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
