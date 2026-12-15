#include <minvex/SceneIO.h>
#include "NativeReadback.h"
#include <chrono>
#include <fstream>
#include <iostream>
using namespace lv;
using Clock=std::chrono::steady_clock;
int main(int argc,char** argv) try {
    if (argc!=3) throw std::invalid_argument("Expected lake starter and output folders.");
    const std::filesystem::path input(argv[1]),output(argv[2]);
    std::filesystem::create_directories(output);
    AssetRegistry assets;
    auto scene=LoadScene(input/"AlpineLake.mvxscene.json",assets);
    if(!scene)throw std::runtime_error(scene.Error().Message);
    auto& world=scene.Value().World;
    auto q=LoadQuality(input/"High.mvxquality.json").Value();
    q.AllowFallback=false;q.Overrides.TargetFps=0;q.Overrides.OnDemand=OnDemandMode::Off;
    capture::NativeReadback host(1600,900);
    EmbeddedRenderer renderer;renderer.Initialize(host.Context(),{q}).Value();
    EmbeddedFrameOptions frame;frame.ForceRedraw=true;
    std::ofstream out(output/"lake.csv");
    out.exceptions(std::ios::failbit|std::ios::badbit);
    out<<"run,mode,completedMeanMs,shadowCalls,skyDraws,waterReflectionDraws,waterReflectionTriangles,renderTargetBytes\n";
    for (int i=0;i<5;++i) {
        auto draw=[&]{
            world.AdvanceAtmosphere(1./60);
            world.AdvanceWater(1./60);
            auto result=renderer.Render(world,host.Target(),frame);
            if(!result)throw std::runtime_error(result.Error().Message);
            if(!result.Value().SceneRendered||result.Value().RenderWidth!=1600||result.Value().RenderHeight!=900) throw std::runtime_error("unexpected target");
        };
        for(int k=0;k<60;k++) draw();
        renderer.WaitIdle().Value();
        auto start=Clock::now();
        for(int k=0;k<180;k++) draw();
        renderer.WaitIdle().Value();
        double ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count()/180;
        const auto info=renderer.GetRenderDebugInfo().Value();
        const auto tel=renderer.GetTelemetry().Value();
        const auto e=tel.Quality.Effective.value();
        DebugPass sh{},sk{},wr{};
        for (const auto& pass:info.Passes) {
            if (pass.Name=="Sun shadow") sh=pass;
            if (pass.Name=="Sky reflection") sk=pass;
            if (pass.Name=="Water reflection") wr=pass;
        }
        if (e.MsaaSamples!=4 || !e.PostProcessing || !e.Fxaa || e.Shadow!=ShadowMode::Pcss ||
            world.GetAtmosphereSky().value().Clouds.Coverage<=0 || !wr.DrawCalls || !sk.DrawCalls)
            throw std::runtime_error("Unexpected lake quality.");
        if (!i) {
            const auto pixels=host.Pixels(renderer);
            std::ofstream file(output/"lake.rgba",std::ios::binary);
            file.exceptions(std::ios::badbit|std::ios::failbit);
            file.write(reinterpret_cast<const char*>(pixels.data()),static_cast<std::streamsize>(pixels.size()));
        }
        std::cout<<i+1<<" full "<<ms<<" ms "<<tel.Hardware.GpuName<<" MSAA "<<e.MsaaSamples
                 <<" HDR "<<e.PostProcessing<<" shadow "<<static_cast<int>(e.Shadow)
                 <<" FXAA "<<e.Fxaa<<" fps "<<e.TargetFps<<std::endl;
        out<<i+1<<",full,"<<ms<<","<<sh.DrawCalls<<","<<sk.DrawCalls<<","<<wr.DrawCalls
           <<","<<wr.Triangles<<","<<tel.Resident.RenderTargetBytes<<std::endl;
    }
    renderer.Shutdown().Value();
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
