#include "PluginBenchmark.h"
#include "DataCenterScene.h"
#include <cmath>
#include <cstdio>
#include <filesystem>

namespace {
using namespace lv;
using datacenter::Require;
void Check(bool ok,const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void AddCloud(Scene& scene) {
    // Synthetic 64 x 32 x 32 volume, one mesh, colored by position.
    std::vector<CloudPoint> points;
    points.reserve(MaxCloudPoints);
    for (int z=0;z<32;++z) for (int y=0;y<32;++y) for (int x=0;x<64;++x) {
        const Vec3 p{(x-31.5f)*.125f,(y-15.5f)*.098f,(z-15.5f)*.104f};
        points.push_back({p,.5+.45*std::sin(p.X+p.Z)*std::cos(p.Y)});
    }
    MaterialAsset color;
    color.Unlit=true;
    scene.AddModel(MakeGeometryModel(MakePointCloud(points,.027f),color));
}

class Dashboard {
    Viewer& viewer_;
    datacenter::Room& room_;
    UiId status_,detail_;
    UiId Label(float x,float y,float w,float h,const std::string& text,float font,studio::Color ink,
               studio::Color fill={.013f,.027f,.051f,.94f}) {
        UiElement item;
        item.Layout={x,y,w,h};
        if (x<0) item.Layout.AnchorX=1;
        if (y<0) item.Layout.AnchorY=1;
        item.Text=text;
        item.Typography.Size=font;
        item.Typography.Weight=550;
        item.Typography.Padding={4,3,4,3};
        item.Typography.Horizontal=UiAlign::Center;
        item.Normal.Fill.fill(fill);
        item.Normal.Radius.fill(6);
        item.Normal.Text=ink;
        return Require(viewer_.GetUi().Add(item));
    }
public:
    Dashboard(Viewer& viewer,datacenter::Room& room) : viewer_(viewer),room_(room) {
        constexpr studio::Color mint{.27f,.99f,.86f,1}, paper{.84f,.91f,1,1};
        Label(24,22,248,37,"01    /    DATA CENTER",16,mint);
        detail_=Label(24,65,248,68,room.label,17,paper);
        status_=Label(284,22,290,37,"",15,mint);
        auto legend=ColorLegend(datacenter::Temperatures,5);
        for (int i=0;i<5;++i)
            Label(-272+i*51.f,65,44,30,FormatDataLabel(legend[i].Value,"",1),13,{0,0,0,1},legend[i].Color);
        Label(-272,22,248,37,"Temperature (C)    /    Alert 36",14,paper);
        Label(24,-68,666,44,"Click rack     Space  Play / pause     Left / right  Seek     Up / down  Speed     R  Reset",
              14,paper);
    }
    void Refresh() {
        auto& t=room_.clock;
        Require(viewer_.GetUi().SetRuntimeText(detail_,room_.label));
        const auto label=std::string(t.Playing()?"PLAY    ":"PAUSE    ")+FormatDataLabel(t.Time(),"s")+
            "  /  8.0 s      "+FormatDataLabel(t.Rate(),{},2)+"x";
        Require(viewer_.GetUi().SetRuntimeText(status_,label));
    }
    bool Input(const ViewerInputEvent& e) {
        if (e.Type==ViewerInputType::MouseDown && e.Button==ViewerMouseButton::Left)
            return room_.Pick(Require(viewer_.ScreenRay(e.X,e.Y)));
        if (e.Type!=ViewerInputType::KeyDown || e.Repeat) return false;
        auto& clock=room_.clock;
        using enum ViewerKey;
        switch (e.Key) {
        case Space:
            if (clock.Playing()) clock.Pause();
            else {
                if (clock.Time()>=clock.Duration()) clock.Seek(0);
                clock.Play();
            }
            break;
        case Up: clock.SetRate(std::min(4.,2*clock.Rate())); break;
        case Down: clock.SetRate(std::max(.25,.5*clock.Rate())); break;
        case R: clock.SetRate(1); clock.SetInputs({}); [[fallthrough]];
        case Home: clock.Pause(); clock.Seek(0); break;
        case End: clock.Pause(); clock.Seek(clock.Duration()); break;
        case Left: case Right: clock.Pause(); clock.Seek(clock.Time()+(e.Key==Right?1:-1)); break;
        default: return false;
        }
        room_.Apply(clock.Sample());
        return true;
    }
    void Exercise(std::uint64_t frame) {
        const auto send=[&](ViewerKey key) {
            ViewerInputEvent e;
            e.Key=key;
            for (auto type:{ViewerInputType::KeyDown,ViewerInputType::KeyUp}) {
                e.Type=type;
                Require(viewer_.ProcessInput(e));
            }
        };
        if (!frame) {
            auto aim=viewer_.GetScene().GetWorldTransform(room_.racks[3]).TransformPoint({0,0,.9f});
            auto p=Require(viewer_.WorldToScreen(aim));
            ViewerInputEvent e;
            e.X=p.X;
            e.Y=p.Y;
            e.Button=ViewerMouseButton::Left;
            for (auto type:{ViewerInputType::MouseDown,ViewerInputType::MouseUp}) {
                e.Type=type;
                Require(viewer_.ProcessInput(e));
            }
            Check(room_.selected==3 && room_.label.starts_with("RACK  D"),"Rack pick failed.");
            send(ViewerKey::Up);
            send(ViewerKey::Space);
        } else if (frame==2) {
            Check(room_.clock.Time()==4 && room_.Alert(),"Peak failed.");
            send(ViewerKey::Left);
            Check(!room_.clock.Playing() && room_.clock.Time()==3,"Seek failed.");
        } else if (frame==3) {
            send(ViewerKey::End);
            Check(!room_.Alert() && room_.clock.Time()==8,"Recovery failed.");
            send(ViewerKey::R);
            Check(room_.clock.Time()==0 && room_.selected==1,"Reset failed.");
        } else if (frame==4) {
            const auto debug=Require(viewer_.GetRenderDebugInfo());
            for (auto name:{"Scene","UI overlay"})
                Check(std::ranges::any_of(debug.Passes,[&](const auto& p){return p.Name==name && p.DrawCalls;}),
                      "Missing scene or UI draw calls.");
        }
    }
};
}

#if defined(_WIN32)
int wmain(int argc,wchar_t** argv) try {
#else
int main(int argc,char** argv) try {
#endif
    const auto mode=argc>1 ? std::filesystem::path(argv[1]) : std::filesystem::path{};
    const bool exercise=argc==2 && mode=="--exercise";
    const bool cloud=argc==3 && mode=="--cloud-benchmark";
    const bool benchmark=cloud || (argc==3 && mode=="--benchmark");
    const bool record=argc==3 && mode=="--record";
    const bool replay=argc==3 && mode=="--replay";
    Check(argc==1 || exercise || benchmark || record || replay,
          "Usage: minvex_datacenter [--exercise | --record file.json | --replay file.json | --benchmark file.json | --cloud-benchmark file.json]");
    if (record) Check(!std::filesystem::exists(argv[2]),"Choose a new input recording file.");
    auto options=studio::Options();
    options.Title="Minvex | Data center";
    options.EnableDefaultInput=false;
    if (benchmark) plugin_benchmark::Configure(options);
    Viewer viewer(options);
    auto& scene=viewer.GetScene();
    datacenter::Room room(scene);
    if (replay) {
        room.clock.SetInputs(Require(LoadTimelineInputs(argv[2])));
        room.Apply(room.clock.Sample());
        room.clock.Play();
    }
    Dashboard ui(viewer,room);
    if (cloud) AddCloud(scene);
    ViewerRunOptions run;
    if (exercise) run.FrameLimit=5;
    if (benchmark) run.FrameLimit = plugin_benchmark::Frames;
    run.OnInput=[&](auto&,const auto& e){return !benchmark && ui.Input(e);};
    std::uint64_t frames=0;
    run.OnFrame=[&](auto&,const auto& f) {
        if (exercise) ui.Exercise(f.FrameNumber);
        if (benchmark) room.Apply(room.clock.Seek(std::fmod(double(f.FrameNumber)/minvex_examples::TargetFps,room.clock.Duration())));
        else if (room.clock.Playing()) room.Apply(room.clock.Advance(exercise?1.:f.DeltaTimeSeconds));
        ui.Refresh();
        ++frames;
    };
    Require(viewer.Run(run));
    if (record) Require(SaveTimelineInputs(argv[2],room.clock.Inputs()));
    if (run.FrameLimit) Check(frames==run.FrameLimit,"Viewer closed early.");
    if (exercise) std::puts("Rack D pick, playback at 2x, alert, seek, reset and UI passed.");
    if (benchmark) plugin_benchmark::Save(Require(viewer.GetTelemetry()),argv[2]);
    return 0;
} catch(const std::exception& e) {
    std::fprintf(stderr,"%s\n",e.what());
    return 1;
}
