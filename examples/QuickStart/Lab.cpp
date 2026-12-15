#include "PluginBenchmark.h"
#include "LabScene.h"
#include <minvex/Audio.h>
#include <cstdio>
#include <filesystem>
#include <optional>

namespace {
using namespace lv;
template<class T> T Require(Result<T> value) {
    if (!value) throw std::runtime_error(value.Error().Message);
    return std::move(value).Value();
}
void Check(bool ok,const char* message) {
    if (!ok) throw std::runtime_error(message);
}
UiId Label(Viewer& viewer,bool footer) {
    UiElement item;
    item.Layout=footer?UiLayout{20,-56,620,36,0,1}:UiLayout{20,20,366,86};
    item.Typography.Size=footer?14.f:16.f;
    item.Typography.Weight=550;
    item.Normal.Fill.fill({.012f,.023f,.046f,.94f});
    item.Normal.Text=footer?studio::Color{.81f,.89f,1,1}:studio::Color{.28f,.98f,.82f,1};
    item.Normal.Radius.fill(8);
    item.BlocksInput=false;
    return Require(viewer.GetUi().Add(item));
}
AudioVoice Motor() {
    std::vector<float> pcm(48000);
    for (int i=0;i<48000;++i) {
        const auto t=2*studio::Pi*i/48000;
        pcm[i]=.13f*std::sin(110*t)+.06f*std::sin(220*t);
    }
    AudioVoice voice(std::move(pcm),48000,true);
    voice.Pause(true);
    return voice;
}
}
#if defined(_WIN32)
int wmain(int argc,wchar_t** argv) try {
#else
int main(int argc,char** argv) try {
#endif
    const auto mode=argc>1?std::filesystem::path(argv[1]):std::filesystem::path{};
    const bool exercise=argc==2 && mode=="--exercise";
    const bool benchmark=argc==3 && (mode=="--benchmark" || mode=="--benchmark-thermal");
    bool thermal=mode=="--thermal" || mode=="--benchmark-thermal";
    Check(argc==1 || exercise || benchmark || (argc==2 && mode=="--thermal"),
          "Usage: minvex_lab [--exercise | --thermal | --benchmark file.json | --benchmark-thermal file.json]");
    auto options=studio::Options();
    options.Title="Minvex | Junction and temperature lab";
    if (benchmark) plugin_benchmark::Configure(options);
    Viewer viewer(options);
    auto& scene=viewer.GetScene();
    std::optional<lab::Junction> city;
    using View=lab::Junction::View;
    std::optional<lab::Thermal> heat;
    AudioDevice device;
    bool paused=false,section=false,unavailable=false;
    const auto title=Label(viewer,false),help=Label(viewer,true);
    auto text=[&](UiId id,const std::string& message){
        auto result=viewer.GetUi().SetRuntimeText(id,message);
        if (!result) throw std::runtime_error(result.Error().Message);
    };
    auto labels=[&] {
        if (thermal) {
            text(title,std::string(section?"Z SECTION   /   32 of 64":"VOLUME   /   Z projection")+"\n325 K surface     300 - 400 K");
            text(help,"E   Section / volume            V   Return to junction");
        } else {
            const char* views[]={"TRANSFER","CURB","DISTRICT"};
            const char* phase[]={"STOP","AMBER","GO"};
            text(title,std::string(views[int(city->view)])+"    /    "+(paused?"Paused":"Live")+
                "     "+FormatDataLabel(city->tick*.1,"s",1)+"\n"+
                std::to_string(city->aboard)+" aboard     "+
                std::to_string(city->arrived)+" arrived     Audio "+
                (device.IsOpen()?"on":unavailable?"unavailable":"off")+"\n"+
                "Hub   E-W  "+phase[int(city->signals.main[0])]+"      N-S  "+phase[int(city->signals.main[1])]);
            text(help,"Space   Pause/play     C   View     N   Next     R   Reset     A   Audio     V   Heat");
        }
    };
    auto build=[&] {
        device.Close();
        heat.reset();
        city.reset();
        paused=section=unavailable=false;
        scene=Scene{};
        if (thermal) heat.emplace(scene);
        else city.emplace(scene);
        labels();
    };
    build();
    ViewerRunOptions run;
    run.OnInput=[&](auto&,const ViewerInputEvent& event) {
        if (city && (event.Type==ViewerInputType::MouseDown || event.Type==ViewerInputType::Scroll))
            city->autoFrame=false;
        if (benchmark || event.Type!=ViewerInputType::KeyDown || event.Repeat) return false;
        if (event.Key==ViewerKey::V) {thermal=!thermal; build();}
        else if (thermal && event.Key==ViewerKey::E) {section=!section; heat->Section(scene,section);}
        else if (city && event.Key==ViewerKey::Space) paused=!paused;
        else if (city && event.Key==ViewerKey::C)
            city->SetView(scene,city->view==View::Transfer?View::Curb:city->view==View::Curb?View::District:View::Transfer);
        else if (city && event.Key==ViewerKey::N) {
            paused=true;
            city->elapsed=0;
            if (city->tick==lab::Transit::EndTick) city->Reset(scene);
            else for (unsigned milestone:{25u,55u,95u,125u,163u,200u,243u,290u,334u,
                                          373u,405u,448u,lab::Transit::EndTick}) {
                if (milestone<=city->tick) continue;
                while (city->tick<milestone) city->Step(scene);
                break;
            }
        }
        else if (city && event.Key==ViewerKey::R) {city->Reset(scene); paused=true;}
        else if (city && event.Key==ViewerKey::A) {
            if (device.IsOpen()) device.Close();
            else unavailable=!device.Open(Motor());
        } else return false;
        labels();
        return true;
    };
    if (exercise) run.FrameLimit=9;
    if (benchmark) run.FrameLimit = plugin_benchmark::Frames;
    unsigned frames=0;
    run.OnFrame=[&](auto&,const auto& f) {
        if (exercise) {
            auto press=[&](ViewerKey key) {
                ViewerInputEvent event;
                event.Key=key;
                for (auto action:{ViewerInputType::KeyDown,ViewerInputType::KeyUp}) {
                    event.Type=action;
                    Require(viewer.ProcessInput(event));
                }
            };
            if (frames==1) {
                press(ViewerKey::Space);
                Check(paused,"Pause failed.");
                press(ViewerKey::C);
                Check(city && city->view==View::Curb,"Curb camera failed.");
                press(ViewerKey::N);
                press(ViewerKey::N);
                Check(city && city->aboard==4 && city->tick==55,"Missing passengers.");
            }
            if (frames==2) {
                press(ViewerKey::C);
                Check(city && city->view==View::District,"District camera failed.");
                press(ViewerKey::C);
                while (city->tick<lab::Transit::EndTick) {
                    const auto before=city->tick;
                    press(ViewerKey::N);
                    Check(city->tick>before,"Route milestone did not advance.");
                    if (city->tick==200) Check(city->vehicles[0].X>30,"Park turn failed.");
                    if (city->tick==243) Check(city->vehicles[1].Z<-28,"Tower turn failed.");
                }
                Check(city->arrived==8 && !city->aboard,"Incomplete shuttle journey.");
                press(ViewerKey::R);
                Check(city && !city->tick,"Reset failed.");
            }
            if (frames==3 || frames==6) press(ViewerKey::V);
            if (frames==4 || frames==5) press(ViewerKey::E);
            if (frames==4) Check(heat && section,"Section failed.");
            if (frames==5) Check(heat && !section,"Projection failed.");
            if (frames==8) Check(city && city->tick,"Traffic did not resume.");
            if (frames==2 || frames==5 || frames==8) {
                auto info=Require(viewer.GetRenderDebugInfo());
                for (auto pass:{"Scene","UI overlay"})
                    Check(std::ranges::any_of(info.Passes,[&](auto& p){return p.Name==pass && p.DrawCalls;}),
                          "Missing scene/UI pass.");
            }
        }
        if (city && !paused) {
            const auto tick=city->tick;
            const double delta=benchmark?plugin_benchmark::Step:std::min(double(f.DeltaTimeSeconds),.25);
            city->Advance(scene,exercise?(frames==0?1./60:.1):delta);
            if (tick!=city->tick) labels();
        }
        if (device.IsOpen() && city) {
            device.Place(scene.GetObject(city->cars[0]).LocalTransform.Position,{0,1,2});
            device.Pause(paused || !city->motor);
        }
        ++frames;
    };
    Require(viewer.Run(run));
    if (run.FrameLimit) Check(frames==run.FrameLimit,"Viewer closed early.");
    if (exercise) std::puts("Traffic, pause, reset, heat projection, slice and UI passed.");
    if (benchmark) plugin_benchmark::Save(Require(viewer.GetTelemetry()),argv[2]);
    return 0;
} catch (const std::exception& ex) {
    std::fprintf(stderr,"%s\n",ex.what());
    return 1;
}
