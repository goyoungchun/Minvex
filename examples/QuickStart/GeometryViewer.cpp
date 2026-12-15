#include "PluginBenchmark.h"
#include "GeometryScene.h"
#include <cstdio>
#include <filesystem>

namespace {
using namespace lv;
template<class T> T Require(Result<T> result) {
    if (!result) throw std::runtime_error(result.Error().Message);
    return std::move(result).Value();
}
void Check(bool ok,const char* message) {
    if (!ok) throw std::runtime_error(message);
}
}

#if defined(_WIN32)
int wmain(int argc,wchar_t** argv) try {
#else
int main(int argc,char** argv) try {
#endif
    const bool exercise = argc == 2 && std::filesystem::path(argv[1]) == "--exercise";
    const bool benchmark = argc == 3 && std::filesystem::path(argv[1]) == "--benchmark";
    Check(argc == 1 || exercise || benchmark,"Usage: minvex_geometry_viewer [--exercise | --benchmark output.json]");
    auto options = studio::Options();
    options.Title = "Minvex | Cooling circuit";
    if (benchmark) plugin_benchmark::Configure(options);
    Viewer viewer(options);
    auto& scene = viewer.GetScene();
    auto unit = cooling::Build(scene);
    auto& circuit = unit.state;
    UiElement panel;
    panel.Layout = {24,24,284,78};
    panel.Typography.Size = 16;
    panel.Typography.Weight = 550;
    panel.Typography.Horizontal=UiAlign::Center;
    panel.Normal.Fill.fill({.018f,.036f,.064f,.96f});
    panel.Normal.Radius.fill(8);
    panel.Normal.Text = {.38f,1,.84f,1};
    panel.BlocksInput = false;
    const auto status = Require(viewer.GetUi().Add(panel));
    panel.Layout = {-308,24,284,78};
    panel.Layout.AnchorX=1;
    panel.Normal.Text = {.83f,.92f,1,1};
    const auto readings = Require(viewer.GetUi().Add(panel));
    panel.Layout = {24,-66,574,42};
    panel.Layout.AnchorY=1;
    panel.Typography.Size = 14;
    panel.Text = "E   Pump on / off        L   Load 18 / 32 kW        Space   Pause        R   Reset";
    Require(viewer.GetUi().Add(panel));
    bool paused = false;
    const auto refresh=[&] {
        char text[160];
        const auto mode=paused ? "PAUSED" : circuit.tripped ? "LOAD CUT" : circuit.Alert() ? "OVERHEAT" :
                        circuit.pump ? "RUNNING" : "NO FLOW";
        std::snprintf(text,sizeof(text),"%s   /   %s\n%.0f kW     %.2f kg/s     Fan %.0f%%",
                      circuit.pump ? "PUMP ON" : "PUMP OFF",mode,circuit.Input(),circuit.flow,100*circuit.fan);
        Require(viewer.GetUi().SetRuntimeText(status,text));
        std::snprintf(text,sizeof(text),"HOT   %.1f C      COLD   %.1f C\nHeat rejected   %.1f kW",
                      circuit.hot,circuit.cold,circuit.Rejection());
        Require(viewer.GetUi().SetRuntimeText(readings,text));
    };
    ViewerRunOptions run;
    run.OnInput = [&](auto&,const ViewerInputEvent& event) {
        if (benchmark || event.Type != ViewerInputType::KeyDown || event.Repeat) return false;
        if (event.Key == ViewerKey::E) circuit.pump = !circuit.pump;
        else if (event.Key == ViewerKey::L) circuit.highLoad = !circuit.highLoad;
        else if (event.Key == ViewerKey::Space) paused = !paused;
        else if (event.Key == ViewerKey::R) { circuit={}; paused=false; }
        else return false;
        return true;
    };
    if (exercise) run.FrameLimit = 7;
    if (benchmark) run.FrameLimit = plugin_benchmark::Frames;
    std::uint64_t frames = 0;
    run.OnFrame = [&](auto&,const auto& f) {
        const auto frame = f.FrameNumber;
        if (exercise) {
            constexpr ViewerKey actions[]={ViewerKey::E,ViewerKey::Space,ViewerKey::Space,ViewerKey::E,
                                           ViewerKey::L,ViewerKey::R,ViewerKey::L};
            ViewerInputEvent key;
            key.Key = actions[frame];
            for (auto type : {ViewerInputType::KeyDown,ViewerInputType::KeyUp}) {
                key.Type = type;
                Require(viewer.ProcessInput(key));
            }
        }
        if (benchmark) {
            circuit.pump = frame<30 || frame>=150;
            circuit.highLoad = frame>=225;
        }
        const auto before=circuit.hot;
        if (!paused) circuit.Advance(exercise ? 6. : benchmark ? 4*plugin_benchmark::Step :
                                     std::min(.25,double(f.DeltaTimeSeconds)));
        unit.Update(scene);
        refresh();
        if (exercise) {
            if (frame==0) Check(circuit.Alert() && circuit.flow<.001,"Pump stall failed.");
            if (frame==1) Check(paused && circuit.hot==before,"Pause failed.");
            if (frame==2) Check(circuit.tripped && !circuit.Input(),"Thermal trip failed.");
            if (frame==3) Check(!circuit.tripped && circuit.flow>.54,"Restart failed.");
            if (frame==4 || frame==6) Check(circuit.Input()==32,"Load change failed.");
            if (frame==5) Check(circuit.Input()==18 && !circuit.Alert(),"Reset failed.");
        }
        if (exercise && frame == 6) {
            const auto debug = Require(viewer.GetRenderDebugInfo());
            for (auto name : {"Scene","UI overlay"})
                Check(std::ranges::any_of(debug.Passes,[&](const auto& p) { return p.Name == name && p.DrawCalls; }),
                      "Missing scene or UI draw calls.");
        }
        ++frames;
    };
    Require(viewer.Run(run));
    if (benchmark) plugin_benchmark::Save(Require(viewer.GetTelemetry()),argv[2]);
    if (exercise) {
        Check(frames == run.FrameLimit,"Exercise ended early.");
        std::puts("Cooling circuit stall, pause, trip, restart, load, reset and UI drawing passed.");
    }
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr,"%s\n",e.what());
    return 1;
}
