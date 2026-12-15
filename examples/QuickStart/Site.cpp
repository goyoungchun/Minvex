#include "PluginBenchmark.h"
#include "SiteScene.h"
#include <minvex/Exchange.h>
#include <cstdio>
#include <filesystem>

namespace {
using namespace lv;
template<class T> T Require(Result<T> value) {
    if (!value) throw std::runtime_error(value.Error().Message);
    return std::move(value).Value();
}
void Check(bool ok,const char* message) {
    if (!ok) throw std::runtime_error(message);
}
UiId Label(Viewer& viewer, const std::string& text, UiLayout layout={24,24,326,76}, bool bright=true) {
    UiElement item;
    item.Text=text;
    item.Layout=layout;
    item.Typography.Size=bright?16.f:14.f;
    item.Typography.Weight=550;
    item.Normal.Fill.fill({.018f,.036f,.064f,.96f});
    item.Normal.Radius.fill(8);
    item.Normal.Text=bright?studio::Color{.38f,1,.84f,1}:studio::Color{.82f,.9f,1,1};
    item.BlocksInput=false;
    return Require(viewer.GetUi().Add(item));
}
std::string Meter(const site::Microgrid& time,bool paused) {
    const auto flow=time.Sample();
    char text[384];
    std::snprintf(text,sizeof(text),
        "%02d:%02d    /    %s    /    %s\n"
        "PV   %.2f kW       Load   %.2f kW\n"
        "Battery   %.2f / %.0f kWh    %s\n"
        "%s   %.2f kW\n"
        "Grid %s   %.2f kW     EV   %s",
        time.minute/60,time.minute%60,time.cloudy?"CLOUDY":"CLEAR",paused?"PAUSED":"30 min/s",
        flow.solar,flow.demand,time.energy,time.Capacity,time.storage?"AUTO":"OFF",
        flow.battery<0?"Discharging":flow.battery>0?"Charging":"Idle",std::abs(flow.battery),
        flow.grid<-.005?"export":flow.grid>.005?"import":"balanced",std::abs(flow.grid),time.charging?"3.6 kW":"off");
    return text;
}
}
#if defined(_WIN32)
int wmain(int argc,wchar_t** argv) try {
#else
int main(int argc,char** argv) try {
#endif
    const auto mode=argc>1?std::filesystem::path(argv[1]):std::filesystem::path{};
    const bool imported=(argc==3 || argc==4) && mode=="--model";
    const bool exercise=(argc==2 || (imported && argc==4)) && std::filesystem::path(argv[argc-1])=="--exercise";
    const bool benchmark=argc==3 && mode=="--benchmark";
    Check(argc==1 || exercise || benchmark || (imported && argc==3),
          "Usage: minvex_site [--exercise | --model converted.json [--exercise] | --benchmark output.json]");
    auto options=studio::Options();
    options.Title=imported?"Minvex | Site review":"Minvex | Solar pavilion";
    if (benchmark) plugin_benchmark::Configure(options);
    Viewer viewer(options);
    auto& scene=viewer.GetScene();
    std::optional<site::Pavilion> building;
    UiId meter=NoUi;
    site::Microgrid time;
    bool paused=false;
    double fraction=0;
    if (imported) {
        const auto model=Require(LoadExchange(argv[2]));
        AddExchange(scene,model);
        studio::Lighting(scene);
        scene.MainCamera.Position={3,2,5};
        scene.MainCamera.NearPlane=.001f;
        Require(viewer.FrameScene());
        Label(viewer,model.Source+"    /    "+model.Unit+"\n"+std::to_string(model.Nodes.size())+" nodes    /    Y up, metres");
    } else {
        building=site::Build(scene,std::filesystem::path(argv[0]).parent_path()/"site.geojson");
        Label(viewer,"SOLAR PAVILION    /    5.6 kWp",{24,24,312,44});
        meter=Label(viewer,Meter(time,paused),{24,74,312,124});
        Label(viewer,"C    Clouds        E    EV charging\nB    Battery        N    Advance 6 hours\nSpace    Pause      R    Reset",
              {24,204,312,80},false);
        Label(viewer,building->credit,{24,-58,326,38,0,1},false);
    }
    ViewerRunOptions run;
    run.OnInput=[&](auto&,const ViewerInputEvent& event) {
        if (!building || benchmark || event.Type!=ViewerInputType::KeyDown || event.Repeat) return false;
        switch(event.Key) {
        case ViewerKey::E: time.charging=!time.charging; break;
        case ViewerKey::C: time.cloudy=!time.cloudy; break;
        case ViewerKey::B: time.storage=!time.storage; break;
        case ViewerKey::N: time.Advance(360); break;
        case ViewerKey::Space: paused=!paused; break;
        case ViewerKey::R: time={}; fraction=0; paused=false; break;
        default: return false;
        }
        return true;
    };
    if (exercise) run.FrameLimit=imported?5:7;
    if (benchmark) run.FrameLimit = plugin_benchmark::Frames;
    std::uint64_t frames=0;
    run.OnFrame=[&](auto&,const auto& f) {
        const auto frame=f.FrameNumber;
        if (building) {
            if (exercise) {
                constexpr ViewerKey actions[]{ViewerKey::Space,ViewerKey::N,ViewerKey::C,ViewerKey::E,
                                              ViewerKey::B,ViewerKey::N,ViewerKey::R};
                ViewerInputEvent key;
                key.Key=actions[frame];
                for (auto type:{ViewerInputType::KeyDown,ViewerInputType::KeyUp}) {
                    key.Type=type;
                    Require(viewer.ProcessInput(key));
                }
            } else if (!paused) {
                fraction+=benchmark?3.:30.*f.DeltaTimeSeconds;
                const auto minutes=int(fraction);
                fraction-=minutes;
                time.Advance(minutes);
            }
            building->Apply(scene,time);
            Require(viewer.GetUi().SetRuntimeText(meter,Meter(time,paused)));
            if (exercise) {
                const auto flow=time.Sample();
                if (frame==0) Check(paused,"Pause failed.");
                if (frame==1) Check(time.minute==840 && flow.grid<0 && flow.shade>.8,"Solar export failed.");
                if (frame==2) Check(time.cloudy && flow.shade==0 && flow.battery<0,"Cloud response failed.");
                if (frame==3) Check(time.charging && flow.grid>0 && flow.battery==-3,"EV dispatch failed.");
                if (frame==4) Check(!time.storage && flow.battery==0,"Battery bypass failed.");
                if (frame==5) Check(flow.solar==0 && scene.PointLights.front().Intensity>0,"Dusk response failed.");
                if (frame==6) Check(time.minute==time.Start && time.energy==2 && !paused,"Reset failed.");
            }
        }
        if (exercise && frame==4) {
            const auto debug=Require(viewer.GetRenderDebugInfo());
            for (auto name:{"Scene","UI overlay"})
                Check(std::ranges::any_of(debug.Passes,[&](const auto& p){return p.Name==name && p.DrawCalls;}),
                      "Missing scene or UI draw calls.");
        }
        ++frames;
    };
    Require(viewer.Run(run));
    if (run.FrameLimit) Check(frames==run.FrameLimit,"Viewer closed early.");
    if (exercise) std::puts(imported?"Imported model and UI drawn.":"Solar, EV, storage, facade and UI passed.");
    if (benchmark) plugin_benchmark::Save(Require(viewer.GetTelemetry()),argv[2]);
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr,"%s\n",e.what());
    return 1;
}
