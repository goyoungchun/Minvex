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
    options.Title = "Minvex | Cooling module";
    if (benchmark) plugin_benchmark::Configure(options);
    Viewer viewer(options);
    auto& scene = viewer.GetScene();
    const auto unit = cooling::Build(scene);
    UiElement panel;
    panel.Layout = {24,24,264,89};
    panel.Typography.Size = 16;
    panel.Typography.Weight = 550;
    panel.Normal.Fill.fill({.018f,.036f,.064f,.96f});
    panel.Normal.Radius.fill(8);
    panel.Normal.Text = {.38f,1,.84f,1};
    panel.BlocksInput = false;
    panel.Text = "COOLING MODULE\nE    Lift loop       R    Reset";
    const auto label = Require(viewer.GetUi().Add(panel));
    bool raised = false;
    float t = 0;
    ViewerRunOptions run;
    run.OnInput = [&](auto&,const ViewerInputEvent& event) {
        if (benchmark || event.Type != ViewerInputType::KeyDown || event.Repeat) return false;
        if (event.Key == ViewerKey::E) raised = !raised;
        else if (event.Key == ViewerKey::R) raised = false;
        else return false;
        Require(viewer.GetUi().SetRuntimeText(label,raised ?
            "COOLING MODULE\nE    Seat loop       R    Reset" : panel.Text));
        return true;
    };
    if (exercise) run.FrameLimit = 5;
    if (benchmark) run.FrameLimit = plugin_benchmark::Frames;
    std::uint64_t frames = 0;
    run.OnFrame = [&](auto&,const auto& f) {
        const auto frame = f.FrameNumber;
        if (exercise && (frame == 0 || frame == 2)) {
            ViewerInputEvent key;
            key.Key = frame == 0 ? ViewerKey::E : ViewerKey::R;
            for (auto type : {ViewerInputType::KeyDown,ViewerInputType::KeyUp}) {
                key.Type = type;
                Require(viewer.ProcessInput(key));
            }
        }
        const float delta = exercise ? .5f : float(f.DeltaTimeSeconds)*2;
        t = std::clamp(t+(raised ? delta : -delta),0.f,1.f);
        if (benchmark) t = .5f-.5f*std::cos(studio::Pi*float(frame)/minvex_examples::TargetFps);
        unit.Lift(scene,t*t*(3-2*t));
        if (exercise && (frame == 1 || frame == 3)) {
            const auto y = scene.GetWorldTransform(unit.pipe).TransformPoint({}).Y;
            Check(std::abs(y-(frame == 1 ? .75f : 0.f))<1e-5f,"Incorrect loop height.");
        }
        if (exercise && frame == 4) {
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
        std::puts("Cooling loop lift, reseat and UI drawing passed.");
    }
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr,"%s\n",e.what());
    return 1;
}
