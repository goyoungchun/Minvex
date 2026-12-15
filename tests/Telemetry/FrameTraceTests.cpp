#include "CameraScene.h"
#include "GraphicsTestTarget.h"
#include "platform/FrameProfiling.h"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string_view>

namespace {
using namespace lv;
constexpr int Warmup=120, Changes=600;

void Expect(bool ok,const char* message) {
    if (!ok) {throw std::runtime_error(message);}
}

#if defined(MINVEX_FRAME_PROFILING)
using Record=std::map<std::string,std::string>;

std::vector<std::string> Fields(const std::string& line) {
    std::istringstream stream(line);
    std::vector<std::string> fields;
    for (std::string field;std::getline(stream,field,',');) {fields.push_back(field);}
    return fields;
}

Record Parse(const std::vector<std::string>& names,const std::string& line) {
    const auto fields=Fields(line);
    Expect(fields.size()==names.size(),"Incomplete trace row");
    Record row;
    for (std::size_t i=0;i<names.size();++i) {row.emplace(names[i],fields[i]);}
    return row;
}

// Exercise unavailable, invalid and delayed results without relying on driver faults.
void VerifyAccounting() {
    std::string path;
    {
        detail::FrameProfile trace;
        Expect(!trace.Path.empty(),"No CSV target");
        path=trace.Path;
        for (int i=0;i<4;++i) {
            detail::ProfileFrame tick(i==0 ? 0 : 1);
            if (i==1) {detail::FrameProfile::Submitted(true);continue;}
            detail::ProfileScope opaque(detail::FramePhase::Opaque);
            detail::FrameProfile::Rendered(100+i);
            detail::FrameProfile::Submitted(false);
        }
        trace.Rows[3].Discard("disjoint");
        trace.Rows[2].Missing("query_pool_full");
        trace.Rows[0].Measured(2.5);
    }
    std::ifstream file(path);
    std::string line;
    Expect(bool(std::getline(file,line)),"Missing CSV header");
    const auto names=Fields(line);
    const char* reasons[]={"","cached_present","query_pool_full","disjoint"};
    const char* statuses[]={"valid","missing","missing","discarded"};
    for (int i=0;i<4;++i) {
        Expect(bool(std::getline(file,line)),"Missing frame");
        const auto row=Parse(names,line);
        Expect(std::stoi(row.at("frameId"))==i+1 && row.at("gpuReason")==reasons[i] &&
               row.at("gpuStatus")==statuses[i],"Late result changed a different frame");
        Expect(row.at("gpuMs")== (i==0 ? "2.5" : "") && row.at("opaqueGpuMs").empty(),
               "Invalid GPU samples must not be reported as zero");
        if (!i) {Expect(row.at("opaqueGpuStatus")=="unsupported","Unsupported pass lacks a reason");}
    }
}

void Verify(const std::string& path,bool color) {
    std::ifstream file(path);
    std::string line;
    Expect(bool(std::getline(file,line)),"Missing frame trace");
    const auto names=Fields(line);
    int count=0,valid=0,missing=0,discarded=0;
    std::string lastAssets;
    while (std::getline(file,line)) {
        const auto row=Parse(names,line);
        Expect(std::stoi(row.at("frameId"))==++count,"Missing or repeated frame ID");
        Expect(std::stoi(row.at("frame"))==count-1,"Incorrect embedded frame number");
        const auto& status=row.at("gpuStatus");
        if (status=="valid") {
            Expect(row.at("gpuReason").empty() && std::stod(row.at("gpuMs"))>=0,"Invalid GPU measurement");
        } else {
            Expect((status=="missing" || status=="discarded") && !row.at("gpuReason").empty() &&
                   row.at("gpuMs").empty(),"GPU gap must have a reason and no duration");
        }
        if (!color && count==3) {
            Expect(row.at("kind")=="cached" && row.at("gpuReason")=="cached_present" &&
                   row.at("sceneIntervalMs").empty() && std::stod(row.at("cachePresentMs"))>0,
                   "Cache blit counted as a fresh render");
            continue;
        }
        Expect((count==1)==row.at("sceneIntervalMs").empty(),"Missing or fabricated scene interval");
        Expect(row.at("kind")=="rendered" && std::stod(row.at("workMs"))>0 &&
               std::stod(row.at("submittedMs"))>=std::stod(row.at("startMs")) &&
               std::stod(row.at("prepareMs"))>0 && std::stod(row.at("renderMs"))>0,
               "Incomplete CPU frame");
        if (count==1) {Expect(std::stod(row.at("uploadMs"))>0,"Initial mesh upload was not measured");}
        const auto pass=[&](std::string name) {
            Expect(std::stod(row.at(name+"Ms"))>0,"Pass missing from CPU trace");
            const auto& result=row.at(name+"GpuStatus");
            if (status!="valid") {
                Expect(result==row.at("gpuReason") && row.at(name+"GpuMs").empty(),"Invalid pass inherited timing");
                return;
            }
#if defined(_WIN32)
            Expect(result=="valid" && std::stod(row.at(name+"GpuMs"))>=0 &&
                   std::stod(row.at(name+"GpuMs"))<=std::stod(row.at("gpuMs")),"Invalid pass timestamp");
#elif defined(__APPLE__)
            Expect(row.at("gpuScope")=="metal_command_buffer" && result=="unsupported" &&
                   row.at(name+"GpuMs").empty(),"Metal command time must not be assigned to a pass");
#endif
        };
        pass("opaque");
        pass("post");
        if (color) {
            const auto& assets=row.at("assets");
            if (count>Warmup) {
                Expect(assets!=lastAssets,"Color change did not invalidate the resource signature");
                Expect(std::stod(row.at("hashMs"))>0 && std::stod(row.at("collectMs"))>0,"Missing resource CPU work");
                if (status=="valid") {++valid;}
                else if (status=="missing") {++missing;}
                else {++discarded;}
            }
            lastAssets=assets;
        } else if (count==1) {
            Expect(std::stod(row.at("simulationMs"))>0,"Embedded update not attributed to the next frame");
            for (const auto name:{"sunShadow","localShadow","skyReflection","sky","reflection","water","transparent"}) {pass(name);}
        } else {
            Expect(row.at("waterGpuStatus")=="not_executed" && row.at("reflectionGpuMs").empty() &&
                   std::stod(row.at("simulationMs"))==0,
                   "Inactive passes kept previous GPU values");
        }
    }
    Expect(count==(color ? Warmup+Changes : 3),"Unexpected number of trace rows");
    if (color) {
        std::printf("Changes: CPU %d, GPU valid %d, missing %d, discarded %d\n",count-Warmup,valid,missing,discarded);
        Expect(valid+missing+discarded==Changes,"Incomplete GPU accounting");
#if defined(_WIN32)
        Expect(valid>0,"No asynchronous GPU result survived workload changes");
#endif
    }
}
#endif

void Run(bool color) {
    const int width=color ? 1280 : 320,height=color ? 720 : 180;
    test::GraphicsTestTarget target(width,height);
    EmbeddedRenderer renderer;
    auto quality=studio::Options().Quality;
    quality.Overrides.TargetFps=0;
    quality.Overrides.OnDemand=color ? OnDemandMode::Off : OnDemandMode::On;
    renderer.Initialize(target.Context(),{quality}).Value();
#if defined(MINVEX_FRAME_PROFILING)
    Expect(detail::FrameProfile::Active!=nullptr,"Set MINVEX_FRAME_TRACE to a writable CSV path");
    const auto path=detail::FrameProfile::Active->Path;
#endif
    Scene scene;
    product::CameraScene model;
    model.Build(scene);
    model.Explode();
    model.Update(scene,.8);
    EmbeddedFrameOptions options;
    options.ClearColor=studio::Background;
    const auto draw=[&](bool force=true) {
        options.ForceRedraw=force;
        const auto frame=test::GraphicsScope([&] {return renderer.Render(scene,target.Target(),options).Value();});
        Expect(frame.SceneRendered==force && frame.RenderWidth==width && frame.RenderHeight==height,"Unexpected frame");
    };
    if (color) {
        for (int i=0;i<Warmup;++i) {draw();}
        renderer.WaitIdle().Value();
        (void)renderer.GetTelemetry().Value();
        const auto start=std::chrono::steady_clock::now();
        for (int i=0;i<Changes;++i) {model.Finish(scene);draw();}
        renderer.WaitIdle(30000).Value();
        const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        std::printf("%d color changes, batch %.3f ms, %.6f ms/frame\n",Changes,ms,ms/Changes);
    } else {
        scene.SetAtmospherePreset(AtmospherePreset::Day);
        WaterSurface water;
        water.Animate=false;
        scene.SetWaterSurface(water);
        PointLight point;
        point.Position={1,3,2};point.Intensity=3;point.Range=12;point.Shadow.Enabled=true;
        scene.LocalShadowResolution=256;
        scene.PointLights.push_back(point);
        renderer.Update(scene,1./60).Value();
        draw();
        scene.SetWaterSurface(std::nullopt);
        scene.SetAtmosphereSky(std::nullopt);
        draw();
        draw(false);
        renderer.WaitIdle().Value();
    }
    // Poll completed queries once after the batch fence. No per-frame waits.
    (void)renderer.GetTelemetry().Value();
    renderer.Shutdown().Value();
#if defined(MINVEX_FRAME_PROFILING)
    Verify(path,color);
#endif
}
}
int main(int argc,char** argv) {
    try {
        const std::string_view testCase=argc==2 ? argv[1] : "";
#if defined(MINVEX_FRAME_PROFILING)
        if (testCase=="accounting") {VerifyAccounting();return 0;}
#endif
        Expect(testCase=="color" || testCase=="passes","Expected color or passes");
        test::GraphicsScope([&] {Run(testCase=="color");});
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr,"%s\n",error.what());
        return 1;
    }
}
