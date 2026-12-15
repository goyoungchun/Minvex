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
    rack::Hall hall_;
    ObjectId rack_;
    SceneSelection selection_;
    TransformGizmo tool_;
    PluginRegistry plugins_;
    GizmoMode mode_ = GizmoMode::Translate;
    UiId readout_ = NoUi, capacity_ = NoUi;
    bool selected_ = false, failedFeed_ = false, peak_ = false;
    double elapsed_ = 0, rejection_ = 0;
    float phase_ = 0;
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
        : viewer_(viewer), scene_(viewer.GetScene()), hall_(rack::Build(scene_)), rack_(hall_.rack),
          selection_(scene_), tool_(scene_), plugins_(scene_) {
        Label(24,42,"RACK CAPACITY    /    10 BLADES",true);
        capacity_=Label(72,115,"",true);
        Label(193,83,"Pads predict capacity at this load\nTeal    Full      Amber    Cooling limit\nRed    Power limit",false);
        Label(282,42,"Select the rack",false,"status");
        readout_=Label(330,64,"");
        Label(400,143,"1 / 2 / 3    Dock in a bay\nP    Peak load     F    Drop or restore feed\nW / E / R    Move, rotate, scale preview\nShift    Snap      Esc    Cancel drag\nZ / Y    Undo, redo      Home    Reset");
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
            } else if (e.Type == MouseUp && e.Button == ViewerMouseButton::Left) {
                const int bay=rack::Dock(scene_.GetObject(rack_).LocalTransform);
                if (bay<0) {
                    tool_.Cancel();
                    rejection_=2.;
                } else {
                    if (mode_==GizmoMode::Translate) tool_.SnapToPoint({(bay-1)*rack::Pitch,0,0});
                    tool_.Commit();
                    rejection_=0;
                }
            }
            return true;
        }
        if (e.Type == MouseDown && e.Button == ViewerMouseButton::Left) {
            if (selected_ && Grab(e.X,e.Y)) return true;
            auto event = selection_.Pick(Require(viewer_.ScreenRay(e.X,e.Y)));
            auto picked=selection_.Objects().empty()?NoObject:selection_.Objects().front();
            selected_=event && picked && (picked==rack_ || scene_.GetObject(picked).Parent==rack_);
            if (selected_) {
                event->ObjectKey="rack";
                Require(plugins_.Post(*event));
            }
            return true;
        }
        if (e.Type != KeyDown || e.Repeat) return false;
        switch (e.Key) {
        case Digit1: case Digit2: case Digit3:
            tool_.Begin(rack_,GizmoMode::Translate,GizmoAxis::X);
            tool_.SnapToPoint({(int(e.Key)-int(Digit2))*rack::Pitch,0,0});
            tool_.Commit();
            rejection_=0;
            break;
        case F: failedFeed_=!failedFeed_; break;
        case P: peak_=!peak_; break;
        case W: mode_ = GizmoMode::Translate; break;
        case E: mode_ = GizmoMode::Rotate; break;
        case R: mode_ = GizmoMode::Scale; break;
        case Z: tool_.Undo(); break;
        case Y: tool_.Redo(); break;
        case Home:
            tool_.Reset();
            scene_.SetTransform(rack_,{});
            failedFeed_=peak_=false;
            elapsed_=rejection_=0;
            phase_=0;
            mode_=GizmoMode::Translate;
            Require(plugins_.Post({"reset","rack",0}));
            break;
        case Escape: viewer_.RequestClose(); break;
        default: return false;
        }
        return true;
    }

    void Frame(double dt) {
        Require(plugins_.Tick(dt));
        elapsed_=std::fmod(elapsed_+dt,12.);
        rejection_=std::max(0.,rejection_-dt);
        const int requests=peak_?10:7+int(std::round(3.*std::cos(elapsed_*std::numbers::pi/6.)));
        const int bay=rack::Dock(scene_.GetObject(rack_).LocalTransform);
        const auto state=rack::Allocate(bay,requests,failedFeed_);
        phase_=std::fmod(phase_+float(dt)*(1.6f+.45f*state.active),2*studio::Pi);
        hall_.Apply(scene_,requests,failedFeed_,phase_);
        const char* limit=state.limit==rack::Limit::None ? "ONLINE" :
                          state.limit==rack::Limit::Cooling ? "COOLING LIMIT" : "POWER LIMIT";
        char label[256];
        if (bay<0) {
            std::snprintf(label,sizeof(label),"DISCONNECTED    /    0 of %d\nAlign rack within 7.5 cm\nKeep original size and rotation\nFeet must touch deck",requests);
        } else {
            std::snprintf(label,sizeof(label),"BAY %d    /    %s\n%d of %d online     %.1f kW\nFeed  %.1f kW    Cooling  %.1f kW\n%s    /    %s",
                          bay+1,limit,state.active,requests,state.active*rack::BladeWatts*.001,
                          state.feed*.001,state.cooling*.001,failedFeed_?"ONE FEED":"DUAL FEED",peak_?"PEAK":"CYCLING");
        }
        Require(viewer_.GetUi().SetRuntimeText(capacity_,label));
        const auto p = scene_.GetWorldTransform(rack_).TransformPoint({});
        const auto travel = (p.X != 0 || p.Y != 0 || p.Z != 0) ? Measure({MeasurementKind::Distance,{{},p},"Origin"}) : 0.;
        const char* mode = mode_ == GizmoMode::Translate ? "MOVE" : mode_ == GizmoMode::Rotate ? "ROTATE" : "SCALE";
        if (rejection_>0) std::snprintf(label,sizeof(label),"Invalid fit. Restored last placement.\nUse 1 / 2 / 3 for a precise fit.");
        else std::snprintf(label,sizeof(label),"%s     /     %.2f m from center\nX %.2f    Y %.2f    Z %.2f",mode,travel,p.X,p.Y,p.Z);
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
        } else if (frame >= 2 && frame <= 7) {
            constexpr ViewerKey actions[]{ViewerKey::Z,ViewerKey::Y,ViewerKey::P,ViewerKey::F,ViewerKey::Digit1,ViewerKey::Home};
            ViewerInputEvent key;
            key.Type = KeyDown;
            key.Key = actions[frame-2];
            Require(viewer_.ProcessInput(key));
            const int bay=rack::Dock(scene_.GetObject(rack_).LocalTransform);
            constexpr int bays[]{1,2,2,2,0,1};
            constexpr int blades[]{7,10,10,6,2,7};
            Check(bay==bays[frame-2] && rack::Allocate(bay,10,failedFeed_).active==blades[frame-2],
                  "Incorrect bay capacity after edit or power transfer.");
            Check(peak_==(frame>=4 && frame<7),"Incorrect workload mode.");
        } else if (frame == 8) {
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
    options.Title = "Minvex | Rack capacity";
    options.EnableDefaultInput = false;
    lv::Viewer viewer(options);
    Layout layout(viewer,std::filesystem::path(argv[0]).parent_path()/"rack.behavior.json");
    lv::ViewerRunOptions run;
    if (exercise) run.FrameLimit = 9;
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
        std::puts("Rack docking, undo, redo, peak load, supply failure, reset and UI passed.");
    }
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr,"%s\n",e.what());
    return 1;
}
