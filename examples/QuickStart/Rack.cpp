#include "RackScene.h"
#include "PluginBenchmark.h"
#include <minvex/Behavior.h>
#include <minvex/Interaction.h>
#include <cstdio>

namespace {
using namespace lv;
template<class T> T Require(Result<T> result) {
    if (!result) throw std::runtime_error(result.Error().Message);
    return std::move(result).Value();
}
void Check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
constexpr float HandleLength = 1.72f;
constexpr std::array<DebugColor,3> Colors{{{1,.23f,.1f,1},{.18f,1,.58f,1},{.16f,.58f,1,1}}};

class Layout {
    Viewer& viewer_;
    Scene& scene_;
    ObjectId rack_;
    SceneSelection selection_;
    TransformGizmo tool_;
    PluginRegistry plugins_;
    GizmoMode mode_ = GizmoMode::Translate;
    UiId readout_ = NoUi;
    bool selected_ = false;
    float x_ = 0, y_ = 0, dx_ = 0, dy_ = 0;
    float minimum_ = 0, maximum_ = 0;

    UiId Label(float y, float height, const std::string& text, bool bright = false, std::string key = {}) {
        UiElement item;
        item.Text = text;
        item.BindingKey = std::move(key);
        item.Layout = {24,y,316,height};
        item.Typography.Size = bright ? 17.f : 15.f;
        item.Typography.Weight = bright ? 650 : 450;
        item.Normal.Fill.fill({.018f,.036f,.064f,.96f});
        item.Normal.Radius.fill(7);
        if (bright) item.Normal.Text = {.38f,1.f,.84f,1};
        item.BlocksInput = false;
        return Require(viewer_.GetUi().Add(item));
    }

    bool Grab(float x, float y) {
        float best = 12;
        std::optional<GizmoAxis> axis;
        for (const auto& h : GizmoHandles(scene_,rack_,mode_,HandleLength)) {
            const auto a = Require(viewer_.WorldToScreen(h.Origin)), b = Require(viewer_.WorldToScreen(h.End));
            const float u = b.X-a.X, v = b.Y-a.Y, length2 = u*u+v*v;
            if (length2 < 1) continue;
            float t = std::clamp(((x-a.X)*u+(y-a.Y)*v)/length2,.2f,1.f);
            float distance = std::hypot(x-a.X-t*u, y-a.Y-t*v);
            if (distance >= best) continue;
            best = distance;
            axis = h.Axis;
            dx_ = u/length2;
            dy_ = v/length2;
        }
        if (!axis) return false;
        Require(viewer_.CapturePointer(ViewerMouseButton::Left));
        x_ = x;
        y_ = y;
        const auto& local = scene_.GetObject(rack_).LocalTransform;
        const auto component = [&](Vec3 v) {
            return *axis == GizmoAxis::X ? v.X : *axis == GizmoAxis::Y ? v.Y : v.Z;
        };
        if (mode_ == GizmoMode::Translate) {
            const float extent = *axis == GizmoAxis::X ? 2.f : 1.f;
            minimum_ = -extent - component(local.Position);
            maximum_ = extent - component(local.Position);
        } else if (mode_ == GizmoMode::Scale) {
            minimum_ = .25f / component(local.Scale) - 1;
            maximum_ = 2.f / component(local.Scale) - 1;
        }
        tool_.Begin(rack_,mode_,*axis);
        return true;
    }

public:
    Layout(Viewer& viewer, const std::filesystem::path& path)
        : viewer_(viewer), scene_(viewer.GetScene()), rack_(rack::Build(scene_)),
          selection_(scene_), tool_(scene_), plugins_(scene_) {
        Label(24,42,"01    /    RACK PLACEMENT",true);
        Label(72,62,"Select the rack",false,"status");
        readout_ = Label(140,62,"",true);
        Label(208,130,"W    Move      E    Rotate      R    Scale\nShift    Snap      Esc    Cancel drag\nZ    Undo      Y    Redo\nHome    Reset placement");
        Require(plugins_.Register(Require(LoadBehaviorScript("layout",path,&viewer_.GetUi()))));
        Require(plugins_.Start());
        Require(plugins_.Tick(0));
        DebugOptions debug;
        debug.DepthTest = false;
        Require(viewer_.SetDebugOptions(debug));
    }

    bool Input(const ViewerInputEvent& e) {
        using enum ViewerInputType;
        using enum ViewerKey;
        if (tool_.Active()) {
            if (e.Type == FocusLost || (e.Type == KeyDown && e.Key == Escape)) {
                tool_.Cancel();
                if (e.Type != FocusLost) Require(viewer_.ReleasePointer());
            } else if (e.Type == MouseMove) {
                const float amount = (e.X-x_)*dx_ + (e.Y-y_)*dy_;
                if (mode_ == GizmoMode::Rotate) {
                    tool_.Drag(amount*studio::Pi, e.Shift ? studio::Pi/12 : 0.f);
                } else {
                    float delta = mode_ == GizmoMode::Translate ? amount*HandleLength : amount;
                    if (e.Shift) delta = std::round(delta*10.f)/10.f;
                    tool_.Drag(std::clamp(delta,minimum_,maximum_));
                }
            } else if (e.Type == MouseUp && e.Button == ViewerMouseButton::Left) tool_.Commit();
            return true;
        }
        if (e.Type == MouseDown && e.Button == ViewerMouseButton::Left) {
            if (selected_ && Grab(e.X,e.Y)) return true;
            auto event = selection_.Pick(Require(viewer_.ScreenRay(e.X,e.Y)));
            selected_ = event && event->ObjectKey == "rack";
            if (selected_) Require(plugins_.Post(*event));
            return true;
        }
        if (e.Type != KeyDown || e.Repeat) return false;
        switch (e.Key) {
        case W: mode_ = GizmoMode::Translate; break;
        case E: mode_ = GizmoMode::Rotate; break;
        case R: mode_ = GizmoMode::Scale; break;
        case Z: tool_.Undo(); break;
        case Y: tool_.Redo(); break;
        case Home:
            tool_.Reset();
            scene_.SetTransform(rack_,{});
            Require(plugins_.Post({"reset","rack",0}));
            break;
        case Escape: viewer_.RequestClose(); break;
        default: return false;
        }
        return true;
    }

    void Frame(double dt) {
        Require(plugins_.Tick(dt));
        const auto p = scene_.GetWorldTransform(rack_).TransformPoint({});
        const auto travel = (p.X != 0 || p.Y != 0 || p.Z != 0) ? Measure({MeasurementKind::Distance,{{},p},"Origin"}) : 0.;
        char label[160];
        const char* mode = mode_ == GizmoMode::Translate ? "MOVE" : mode_ == GizmoMode::Rotate ? "ROTATE" : "SCALE";
        std::snprintf(label,sizeof(label),"%s     /     %.2f m from center\nX %.2f    Y %.2f    Z %.2f",mode,travel,p.X,p.Y,p.Z);
        Require(viewer_.GetUi().SetRuntimeText(readout_,label));
        DebugDraw draw;
        if (selected_) {
            for (const auto& h : GizmoHandles(scene_,rack_,mode_,HandleLength)) {
                const auto color = Colors[static_cast<std::size_t>(h.Axis)];
                draw.DrawArrow(h.Origin,h.End,color);
                draw.DrawSphere(h.End,.048f,color,12);
            }
        }
        Require(viewer_.SetDebugDraw(draw));
    }

    void Benchmark(std::uint64_t frame) {
        if (frame == 0) {
            const auto center = Require(viewer_.WorldToScreen({}));
            lv::ViewerInputEvent pick;
            pick.Type = lv::ViewerInputType::MouseDown;
            pick.Button = lv::ViewerMouseButton::Left;
            pick.X = center.X;
            pick.Y = center.Y;
            Check(Input(pick) && selected_,"Rack benchmark selection failed.");
            tool_.Begin(rack_,GizmoMode::Translate,GizmoAxis::X);
        }
        // Same two-second out-and-back motion on every machine, with live handles and readout.
        const float distance = .75f*(1.f-std::cos(studio::Pi*float(frame)/minvex_examples::TargetFps));
        tool_.Drag(distance);
        if (frame == minvex_examples::TargetFps) {
            Check(std::abs(scene_.GetObject(rack_).LocalTransform.Position.X-1.5f)<1e-5f,
                  "The benchmark did not move the rack.");
        }
        if (frame+1 == plugin_benchmark::Frames) tool_.Commit();
    }

    void Exercise(std::uint64_t frame) {
        using enum ViewerInputType;
        const auto send = [&](ViewerInputType type, ScreenPoint p) {
            ViewerInputEvent e;
            e.Type = type;
            e.Button = ViewerMouseButton::Left;
            e.X = p.X;
            e.Y = p.Y;
            e.Shift = true;
            Require(viewer_.ProcessInput(e));
        };
        if (frame == 0) {
            const auto center = Require(viewer_.WorldToScreen({}));
            send(MouseDown,center);
            send(MouseUp,center);
            Check(selected_,"Rack pick failed.");
        } else if (frame == 1) {
            const auto a = Require(viewer_.WorldToScreen({}));
            const auto b = Require(viewer_.WorldToScreen({HandleLength,0,0}));
            send(MouseDown,b);
            ScreenPoint c{b.X+(b.X-a.X)*1.47f/HandleLength,b.Y+(b.Y-a.Y)*1.47f/HandleLength};
            send(MouseMove,c);
            send(MouseUp,c);
            Check(!tool_.Active() && std::abs(scene_.GetObject(rack_).LocalTransform.Position.X-1.5f)<1e-5f,
                  "Axis drag failed.");
        } else if (frame == 2 || frame == 3) {
            ViewerInputEvent key;
            key.Type = KeyDown;
            key.Key = frame == 2 ? ViewerKey::Z : ViewerKey::Y;
            Require(viewer_.ProcessInput(key));
            Check(std::abs(scene_.GetObject(rack_).LocalTransform.Position.X-(frame==2 ? 0.f : 1.5f))<1e-5f,
                  "Undo or redo failed.");
        } else if (frame == 4) {
            const auto debug = Require(viewer_.GetRenderDebugInfo());
            for (auto name : {"Scene","UI overlay"})
                Check(std::ranges::any_of(debug.Passes,[&](const auto& p) { return p.Name == name && p.DrawCalls; }),
                      "Missing scene or UI draw calls.");
        }
    }
};
}

#if defined(_WIN32)
int wmain(int argc, wchar_t** argv) try {
#else
int main(int argc, char** argv) try {
#endif
    const bool exercise = argc == 2 && std::filesystem::path(argv[1]) == "--exercise";
    const bool benchmark = argc == 3 && std::filesystem::path(argv[1]) == "--benchmark";
    Check(argc == 1 || exercise || benchmark,"Usage: minvex_rack [--exercise | --benchmark output.json]");
    auto options = studio::Options();
    if (benchmark) plugin_benchmark::Configure(options);
    options.Title = "Minvex | Rack placement";
    options.EnableDefaultInput = false;
    lv::Viewer viewer(options);
    Layout layout(viewer,std::filesystem::path(argv[0]).parent_path()/"rack.behavior.json");
    lv::ViewerRunOptions run;
    if (exercise) run.FrameLimit = 5;
    if (benchmark) run.FrameLimit = plugin_benchmark::Frames;
    std::uint64_t frames = 0;
    if (!benchmark) run.OnInput = [&](auto&, const auto& e) { return layout.Input(e); };
    run.OnFrame = [&](auto&, const auto& f) {
        if (exercise) layout.Exercise(f.FrameNumber);
        if (benchmark) layout.Benchmark(f.FrameNumber);
        layout.Frame(benchmark ? plugin_benchmark::Step : exercise ? .25 : f.DeltaTimeSeconds);
        ++frames;
    };
    Require(viewer.Run(run));
    if (benchmark) plugin_benchmark::Save(Require(viewer.GetTelemetry()),argv[2]);
    if (exercise) {
        Check(frames == run.FrameLimit,"Exercise ended early.");
        std::puts("Rack pick, snapped 1.5 m drag, undo, redo and UI drawing passed.");
    }
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr,"%s\n",e.what());
    return 1;
}
