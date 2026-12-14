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
void Label(Viewer& viewer, const std::string& text, bool footer=false) {
    UiElement item;
    item.Text=text;
    item.Layout=footer ? UiLayout{24,-58,326,38,0,1} : UiLayout{24,24,326,76};
    item.Typography.Size=footer?14.f:16.f;
    item.Typography.Weight=550;
    item.Normal.Fill.fill({.018f,.036f,.064f,.96f});
    item.Normal.Radius.fill(8);
    item.Normal.Text=footer?studio::Color{.82f,.9f,1,1}:studio::Color{.38f,1,.84f,1};
    item.BlocksInput=false;
    Require(viewer.GetUi().Add(item));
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
    options.Title="Minvex | Site review";
    if (benchmark) plugin_benchmark::Configure(options);
    Viewer viewer(options);
    auto& scene=viewer.GetScene();
    std::optional<site::Pavilion> building;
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
        Label(viewer,"PAVILION    /    2 STOREYS\nE    Separate floors       R    Reset");
        Label(viewer,building->credit,true);
    }
    ViewerRunOptions run;
    bool lift=false;
    float amount=0;
    run.OnInput=[&](auto&,const ViewerInputEvent& event) {
        if (!building || benchmark || event.Type!=ViewerInputType::KeyDown || event.Repeat) return false;
        if (event.Key==ViewerKey::E) lift=!lift;
        else if (event.Key==ViewerKey::R) lift=false;
        else return false;
        return true;
    };
    if (exercise) run.FrameLimit=5;
    if (benchmark) run.FrameLimit = plugin_benchmark::Frames;
    std::uint64_t frames=0;
    run.OnFrame=[&](auto&,const auto& f) {
        const auto frame=f.FrameNumber;
        if (building) {
            if (exercise && (frame==0 || frame==2)) {
                ViewerInputEvent key;
                key.Key=frame==0?ViewerKey::E:ViewerKey::R;
                for (auto type:{ViewerInputType::KeyDown,ViewerInputType::KeyUp}) {
                    key.Type=type;
                    Require(viewer.ProcessInput(key));
                }
            }
            const float step=exercise?.5f:float(f.DeltaTimeSeconds)*1.8f;
            amount=std::clamp(amount+(lift?step:-step),0.f,1.f);
            if (benchmark) amount=.5f-.5f*std::cos(studio::Pi*float(frame)/minvex_examples::TargetFps);
            building->Separate(scene,amount*amount*(3-2*amount));
            if (exercise && (frame==1 || frame==3)) {
                auto y=scene.GetWorldTransform(building->upper.Root).TransformPoint({}).Y;
                Check(std::abs(y-(frame==1?6.15f:3.65f))<1e-5f,"Incorrect storey position.");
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
    if (exercise) std::puts(imported?"Imported model and UI drawn.":"Storey separation, reset and UI passed.");
    if (benchmark) plugin_benchmark::Save(Require(viewer.GetTelemetry()),argv[2]);
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr,"%s\n",e.what());
    return 1;
}
