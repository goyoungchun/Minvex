#include "../ExampleQuality.h"
#include "../QuickStart/LiveGraph.h"
#include <minvex/Viewer.h>

#include <charconv>
#include <cstdio>
#include <string_view>

namespace {
struct ViewControl { std::string_view Name; lv::CameraView View; lv::ViewerKey Key; };
constexpr ViewControl views[] = {
    {"perspective", lv::CameraView::Perspective, lv::ViewerKey::Digit1},
    {"front", lv::CameraView::Front, lv::ViewerKey::Digit2}, {"back", lv::CameraView::Back, lv::ViewerKey::Digit3},
    {"left", lv::CameraView::Left, lv::ViewerKey::Digit4}, {"right", lv::CameraView::Right, lv::ViewerKey::Digit5},
    {"top", lv::CameraView::Top, lv::ViewerKey::Digit6}, {"bottom", lv::CameraView::Bottom, lv::ViewerKey::Digit7}
};

void PrintError(const lv::Error& error) {
    std::fprintf(stderr,"Minvex: %s\n%s\n",error.Message.c_str(),error.Hint.c_str());
}
}

int main(int argc, char* argv[]) {
    auto path = std::filesystem::absolute(argv[0]).parent_path() / "assets" / "SharedBox.glb";
    lv::ViewerRunOptions run;
    bool hasPath = false;
    bool showGraph = false;
    std::optional<std::size_t> animation;
    std::optional<lv::CameraView> initialView;
    std::optional<int> targetFps;
    auto quality = lv::MakeDefaultQualityProfile();
    std::optional<std::string_view> environment;
    std::filesystem::path telemetryJson,telemetryCsv;
    for (int i = 1; i < argc; ++i) {
        const std::string_view argument(argv[i]);
        if (argument == "--help") {
            std::puts("Usage: minvex_standalone [model.glb|model.gltf] [--frames N] [--animation clip-index]\n"
                "  [--view perspective|front|back|left|right|top|bottom]\n"
                "  [--preset low|medium|high] [--quality profile.mvxquality.json] [--target-fps 0..240]\n"
                "  [--environment studio|off|panorama.hdr] [--graph]\n"
                "  [--allow-fallback] [--telemetry-json path] [--telemetry-csv path]\n"
                "Presets target 60 FPS. Target FPS 0 lets VSync pace rendering at the display refresh rate.\n"
                "Left drag: orbit | Right/middle/Shift+left drag: pan | Wheel: zoom | F: frame | Esc: close\n"
                "1: Perspective | 2: Front | 3: Back | 4: Left | 5: Right | 6: Top | 7: Bottom\n"
                "G: Live frame intervals (ms) | T: Chart type | W: Window | A: Average | P: Palette");
            return 0;
        }
        if (argument == "--frames" && i + 1 < argc) {
            const std::string_view value(argv[++i]);
            const auto [end,error] = std::from_chars(value.data(),value.data()+value.size(),run.FrameLimit);
            if (error != std::errc{} || end != value.data()+value.size() || value.empty()) {
                std::fputs("--frames requires a nonnegative integer (0 = unlimited).\n",stderr); return 2;
            }
        } else if (argument == "--view" && i+1 < argc) {
            const std::string_view name(argv[++i]);
            initialView.reset();
            for (const auto& view : views) { if (view.Name == name) { initialView = view.View; break; } }
            if (!initialView) { std::fputs("Unknown camera view. See --help for the available views.\n",stderr); return 2; }
        } else if (argument == "--animation" && i+1 < argc) {
            const std::string_view value(argv[++i]); std::size_t clip=0;
            const auto [end,error] = std::from_chars(value.data(),value.data()+value.size(),clip);
            if (error != std::errc{} || end != value.data()+value.size()) { std::fputs("--animation requires a clip index.\n",stderr); return 2; } animation = clip;
        } else if (argument == "--target-fps" && i+1 < argc) {
            const std::string_view value(argv[++i]); int fps = 0;
            const auto [end,error] = std::from_chars(value.data(),value.data()+value.size(),fps);
            if (error != std::errc{} || end != value.data()+value.size() || fps < 0 || fps > 240) {
                std::fputs("--target-fps requires an integer in [0, 240].\n",stderr); return 2;
            }
            targetFps = fps;
        } else if (argument == "--quality" && i+1 < argc) {
            auto loaded=lv::LoadQuality(argv[++i]);if (!loaded) {PrintError(loaded.Error());return 1;}quality=std::move(loaded).Value();
        } else if (argument == "--preset" && i+1 < argc) {
            const std::string_view preset(argv[++i]);if (preset != "low" && preset != "medium" && preset != "high") {std::fputs("Unknown quality preset.\n",stderr);return 2;}
            quality=minvex_examples::Quality(preset == "low" ? lv::QualityPreset::Low:preset == "high" ? lv::QualityPreset::High:lv::QualityPreset::Medium);
        } else if (argument == "--environment" && i+1 < argc) {environment=argv[++i];}
        else if (argument == "--allow-fallback") {quality.AllowFallback=true;}
        else if (argument == "--graph") {showGraph=true;}
        else if (argument == "--telemetry-json" && i+1 < argc) {telemetryJson=argv[++i];}
        else if (argument == "--telemetry-csv" && i+1 < argc) {telemetryCsv=argv[++i];}
        else if (!argument.starts_with("--") && !hasPath) { path = argv[i]; hasPath = true; }
        else { std::fprintf(stderr,"Unknown or incomplete argument: %s\n",argv[i]); return 2; }
    }
    if (targetFps) {quality.Overrides.TargetFps=*targetFps;}
    lv::ViewerOptions options;
    options.Quality=quality;
    options.AutoStudioLighting=!environment.has_value();
    lv::Viewer viewer(options);
    if (environment == "studio") {
        viewer.GetScene().SetEnvironmentLighting({.Studio=true});
    } else if (environment && *environment != "off") {
        const auto loaded=lv::LoadEnvironmentMap(std::filesystem::path(*environment));
        if (!loaded) {PrintError(loaded.Error());return 1;}
        viewer.GetScene().SetEnvironmentLighting({.Map=loaded.Value()});
    }
    const auto model = viewer.AddModel(path);
    if (!model) { PrintError(model.Error()); return 1; }
    if (animation) { const auto playing = viewer.PlayAnimation(model.Value(),*animation); if (!playing) { PrintError(playing.Error()); return 1; } }
    if (initialView) {
        const auto changed = viewer.SetCameraView(*initialView);
        if (!changed) { PrintError(changed.Error()); return 1; }
        const auto framed = viewer.FrameScene();
        if (!framed) { PrintError(framed.Error()); return 1; }
    }
    studio::FrameGraph graph(viewer);
    if (showGraph) graph.Toggle();
    run.OnSubmitted = [&] {
        if (!graph.Visible()) return;
        for (auto id:viewer.GetUi().PollActivations().Value()) graph.Activate(id);
        graph.Submitted();
    };
    run.OnInput = [&](lv::Viewer& current, const lv::ViewerInputEvent& event) {
        if (event.Type != lv::ViewerInputType::KeyDown || event.Repeat || event.Shortcut) { return false; }
        if (event.Key==lv::ViewerKey::G) {graph.Toggle();return true;}
        if (graph.Key(event.Key)) return true;
        for (const auto& view : views) {
            if (event.Key == view.Key) {
                const auto changed = current.SetCameraView(view.View);
                if (!changed) { PrintError(changed.Error()); }
                return true;
            }
        }
        return false;
    };
    const auto result = viewer.Run(run);
    if (!result) { PrintError(result.Error()); return 1; }
    if (!telemetryJson.empty() || !telemetryCsv.empty()) {
        auto snapshot=viewer.GetTelemetry();if (!snapshot) {PrintError(snapshot.Error());return 1;}
        for (const auto& item:{std::pair{telemetryJson,lv::TelemetryFormat::Json},std::pair{telemetryCsv,lv::TelemetryFormat::Csv}}) {
            if (item.first.empty()) {continue;}const auto saved=lv::SaveTelemetry(snapshot.Value(),item.first,item.second);if (!saved) {PrintError(saved.Error());return 1;}
        }
    }
    return 0;
}
