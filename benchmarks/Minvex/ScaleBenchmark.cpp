#include "ScaleWorkloads.h"
#include "NativeReadback.h"
#include "platform/FrameProfiling.h"
#include <minvex/Version.h>
#include <cstdlib>
#include <iostream>
#include <new>

// Count ordinary C++ allocations on the calling thread only. Excludes aligned
// new, malloc, driver internals and GPU buffers. Never linked into the SDK.
namespace {
struct Allocations {std::size_t Calls=0,Bytes=0;};
thread_local Allocations* counter=nullptr;
}
void* operator new(std::size_t bytes) {
    if (void* p=std::malloc(bytes ? bytes:1)) {
        if (counter) {++counter->Calls;counter->Bytes+=bytes;}
        return p;
    }
    throw std::bad_alloc();
}
void* operator new[](std::size_t bytes) {return ::operator new(bytes);}
void operator delete(void* p) noexcept {std::free(p);}
void operator delete[](void* p) noexcept {std::free(p);}
void operator delete(void* p,std::size_t) noexcept {std::free(p);}
void operator delete[](void* p,std::size_t) noexcept {std::free(p);}

namespace scale {
QualityProfile Quality(bool mixed,bool optimize=true) {
    auto q=MakeQualityProfile(QualityPreset::Low);
    auto& o=q.Overrides;
    o.TargetFps=0;o.OnDemand=OnDemandMode::Off;
    o.FrustumCulling=o.Instancing=optimize;
    if (mixed) {
        o.Lighting=LightingMode::Advanced;
        o.Shadow=ShadowMode::Basic;
        o.ShadowResolution=512;
    }
    return q;
}

struct Host {
    capture::NativeReadback Target{Width,Height};
    EmbeddedRenderer Renderer;
    std::uint64_t MaxRss=0,MaxGpu=0,MaxResident=0;
    explicit Host(bool mixed) {
        if (mixed) {detail::FrameProfile::EmbeddedBufferPoolSize=1536;}
        Take(Renderer.Initialize(Target.Context(),{Quality(mixed)}));
    }
    void Draw(const Scene& scene) {
        EmbeddedFrameOptions options;
        options.ForceRedraw=true;
        const auto frame=Take(Renderer.Render(scene,Target.Target(),options));
        Check(frame.SceneRendered && frame.Presented && frame.RenderWidth==Width &&
              frame.RenderHeight==Height,"Frame skipped or resized");
    }
    void Drain() {Take(Renderer.WaitIdle(30000));}
    void Sample(Json& report) {
        const auto t=Take(Renderer.GetTelemetry());
        MaxGpu=std::max(MaxGpu,t.System.GpuMemoryUsage.Value.value_or(0));
        MaxRss=std::max(MaxRss,Rss());
        MaxResident=std::max(MaxResident,t.Resident.TotalBytes);
        report["rssSampleMaxBytes"]=MaxRss;
        if (MaxGpu) {report["gpuSampleMaxBytes"]=MaxGpu;}
        report["residentMaxBytes"]=MaxResident;
        const auto& h=t.Hardware;
        report["hardware"]={{"cpu",h.CpuName},{"gpu",h.GpuName},{"os",h.OperatingSystem},
                            {"version",h.OsVersion},{"backend",int(h.Backend)},{"memorySource",t.System.GpuMemoryUsage.Source}};
        Check(t.Quality.Applied && t.Quality.Effective.has_value(),"Quality not committed");
        const auto& q=*t.Quality.Effective;
        Check(q.FrustumCulling && q.Instancing && q.TargetFps==0 && q.OnDemand==OnDemandMode::Off,"Wrong effective quality");
        report["input"]["quality"]={{"msaa",q.MsaaSamples},{"lighting",int(q.Lighting)},{"shadow",int(q.Shadow)},
                                    {"shadowSize",q.ShadowResolution},{"lod",q.Lod},{"pbr",q.Pbr},{"post",q.PostProcessing}};
    }
};

using Image=std::vector<std::uint8_t>;
void Compare(const Image& pixels,const Image& reference,Json& report) {
    Check(reference.size()==Width*Height*4 && pixels.size()==reference.size(),"Readback size");
    int maxError=0,errors=0;
    for (std::size_t p=0;p<pixels.size();p+=4) {
        const auto error=std::abs(int(pixels[p])-reference[p])+std::abs(int(pixels[p+1])-reference[p+1])+
                         std::abs(int(pixels[p+2])-reference[p+2]);
        if (error>20 && ++errors<=6) {
            std::cerr<<"pixel "<<p/4%Width<<","<<p/4/Width<<" rgb "<<int(pixels[p])<<","<<int(pixels[p+1])<<","<<int(pixels[p+2])
                     <<" ref "<<int(reference[p])<<","<<int(reference[p+1])<<","<<int(reference[p+2])<<'\n';
        }
        maxError=std::max(maxError,error);
    }
    report["maxRgbErrors"].push_back(maxError);
    if (maxError>20) {throw std::runtime_error(std::to_string(errors)+" different pixels, maximum RGB error "+std::to_string(maxError));}
}

std::uint64_t Pass(const RenderDebugInfo& info,const char* name) {
    for (const auto& pass:info.Passes) {if (pass.Name==name) {return pass.DrawCalls;}}
    return 0;
}

void Reference(Host& host,Scene& scene,const Case& test,Json& report) {
    const auto ids=scene.ObjectIds();
    auto& renderer=host.Renderer;
    for (int view=0;view<3;++view) {
        const float shift=test.Mixed() ? (view==0 ? 0.f:(view==1 ? -.8f:.8f))*test.Columns():0.f;
        scene.MainCamera=test.View(shift);
        if (!test.Mixed()) {Advance(scene,test,ids,view*8);}
        const auto items=scene.CollectRenderItems();
        Check(items.size()==ids.size(),"Full collection lost objects");
        for (std::size_t i=0;i<ids.size();++i) {Check(items[i].Object==ids[i],"Collection order changed");}
        const int col=test.Mixed() ? (view==1 ? 2:view==2 ? test.Columns()-3:test.Columns()/2):0;
        const int probe=(test.Count/test.Columns()/2+view+3)*test.Columns()+col;
        CheckPick(scene,ids[probe],report);
        // Drawing without shadows between variants evicts both cached maps.
        // Otherwise the reference could silently reuse the optimized shadow pass.
        const auto withoutShadows=[&](bool optimize) {
            auto q=Quality(true,optimize);
            q.Overrides.Shadow=ShadowMode::Off;
            Take(renderer.SetQuality(q,scene));host.Draw(scene);
            auto image=host.Target.Pixels(renderer);
            Take(renderer.SetQuality(Quality(true,optimize),scene));
            return image;
        };
        Image unshadowed;
        if (test.Mixed()) {unshadowed=withoutShadows(true);}
        host.Draw(scene);
        const auto pixels=host.Target.Pixels(renderer);
        const auto stats=Take(renderer.GetTelemetry()).Optimization;
        const auto info=Take(renderer.GetRenderDebugInfo());
        const auto draws=Pass(info,"Scene");
        if (!test.Mixed()) {
            Check(draws==1 && stats.InstancedObjects==std::uint64_t(test.Count*test.Visible/100),"Wrong visible instance count");
        } else if (!view) {
            Check(Pass(info,"Water reflection")>0,"Missing reflection");
            const auto p=WorldToScreen(scene.MainCamera,Viewport,{0,2.5f,0});
            const auto offset=4*(int(p.Y)*Width+int(p.X));
            Check(pixels[offset]>pixels[offset+2] && pixels[offset+2]>pixels[offset+1],"Transparent depth order");
        }
        if (test.Mixed()) {Compare(unshadowed,withoutShadows(false),report);}
        else {Take(renderer.SetQuality(Quality(false,false),scene));}
        host.Draw(scene);
        const auto reference=host.Target.Pixels(renderer);
        const auto fullInfo=Take(renderer.GetRenderDebugInfo());
        const auto full=Pass(fullInfo,"Scene");
        if (test.Mixed()) {
            // Both the directional shadow and reflection omit blended geometry.
            Check(Pass(fullInfo,"Sun shadow") && Pass(fullInfo,"Local shadows") &&
                  Pass(fullInfo,"Water reflection")==Pass(fullInfo,"Sun shadow"),"Incomplete reference passes");
        }
        Check(full>=std::uint64_t(test.Count) && full>draws,"Reference did not submit all objects");
        Compare(pixels,reference,report);
        std::ofstream file("scene/view"+std::to_string(view)+".rgba",std::ios::binary);
        file.write(reinterpret_cast<const char*>(reference.data()),std::streamsize(reference.size()));
        file.close();Check(bool(file),"Cannot save reference");
        report["views"].push_back({{"draws",draws},{"fullDraws",full},{"instances",stats.InstancedObjects},
                                   {"reflection",Pass(info,"Water reflection")},{"localShadows",Pass(info,"Local shadows")},
                                   {"sunShadow",Pass(info,"Sun shadow")}});
        Take(renderer.SetQuality(Quality(test.Mixed()),scene));
    }
}

void RenderCases(const Case& test,Scene& scene,Host& host,Json& report,Clock::time_point beginScene) {
    const auto ids=scene.ObjectIds();
    auto start=Clock::now();
    host.Draw(scene);host.Drain();
    report["firstFrameMs"]=Ms(start);
    report["firstThroughFrameMs"]=Ms(beginScene);
    host.Sample(report);
    if (test.Mixed()) {
        const auto info=Take(host.Renderer.GetRenderDebugInfo());
        Check(Pass(info,"Sun shadow") && Pass(info,"Local shadows"),"Missing initial shadows");
        report["firstShadowDraws"]={Pass(info,"Sun shadow"),Pass(info,"Local shadows")};
        const auto first=host.Target.Pixels(host.Renderer);
        Take(SaveScene(scene,Archive));
        AssetRegistry assets;
        start=Clock::now();
        auto reopened=Take(LoadScene(Archive,assets));
        report["reloadMs"]=Ms(start);
        Check(reopened.World.Size()==ids.size() && reopened.Assets.size()==100,"Mixed archive mismatch");
        host.Draw(reopened.World);host.Drain();
        report["reloadThroughFrameMs"]=Ms(start);
        Compare(host.Target.Pixels(host.Renderer),first,report);
        host.Sample(report);
    }
    for (int i=0;i<test.Warmup;++i) {Advance(scene,test,ids,i);host.Draw(scene);}
    host.Drain();
    const auto firstFrame=detail::FrameProfile::Active->Rows.size();
    report["sampleBegin"]=firstFrame;
    std::vector<Allocations> allocations(test.Samples);
    std::vector<double> latency(test.Samples);
    start=Clock::now();
    for (int i=0;i<test.Samples;++i) {
        const auto begin=Clock::now();
        struct Count {
            explicit Count(Allocations& a) {counter=&a;}
            ~Count() {counter=nullptr;}
        } count(allocations[i]);
        Advance(scene,test,ids,i+test.Warmup);
        host.Draw(scene);
        latency[i]=Ms(begin);
    }
    host.Drain();
    report["batchMs"]=Ms(start);
    Check(detail::FrameProfile::Active->Rows.size()==firstFrame+test.Samples,"Incomplete sample trace");
    host.Sample(report);
    const auto pools=Take(host.Renderer.GetRenderDebugInfo()).GpuPools;
    report["input"]["bufferCapacity"]=pools.Buffers.Capacity;
    report["peakBuffers"]=pools.Buffers.Peak;
    report["updateRenderMs"]=latency;
    for (const auto& a:allocations) {
        report["newBytes"].push_back(a.Bytes);
        report["newCalls"].push_back(a.Calls);
    }
    Reference(host,scene,test,report);
}
std::string Bytes(const char* path) {
    std::ifstream file(path,std::ios::binary);
    Check(bool(file),"Missing archive");
    return {std::istreambuf_iterator<char>(file),{}};
}

void Edit(const Case& test,Scene& scene,Host& host,Json& report) {
    Take(SaveScene(scene,Archive));
    scene=Scene{};
    EditorDocument doc;
    auto start=Clock::now();
    Take(doc.Open(Archive));
    report["openMs"]=Ms(start);
    host.Draw(doc.GetScene());host.Drain();
    report["openThroughFrameMs"]=Ms(start);
    host.Sample(report);
    const auto last=test.Count-1;
    const auto name="Unit "+std::to_string(last),key="u"+std::to_string(last);
    const auto id=doc.GetScene().FindObjectByUserKey(key);
    const auto parent=doc.GetScene().FindObjectByUserKey("u"+std::to_string(test.Count/2+test.Columns()/2));
    Check(id && parent && id!=parent,"Missing Editor keys");
    const auto before=Rss();
    for (int i=0;i<32;++i) {
        const auto& world=doc.GetScene();
        start=Clock::now();
        auto found=NoObject;
        for (auto object:world.ObjectIds()) {
            if (world.GetObject(object).Name.find(name)!=std::string::npos) {found=object;}
        }
        report["searchMs"].push_back(Ms(start));
        Check(found==id,"Editor search mismatch");
        const auto click=Clock::now();
        CheckPick(world,id,report);
        Take(doc.Select(id));
        const double selected=Ms(click);
        host.Draw(world);host.Drain();
        report["clickThroughFrameMs"].push_back(Ms(click));
        report["clickMs"].push_back(selected);
        start=Clock::now();
        Take(doc.BeginEdit());
        auto t=world.GetObject(id).LocalTransform;
        t.Position.X+=.01f;
        Take(doc.SetTransform(id,t));
        const auto next=i%2 ? NoObject:parent;
        Take(doc.SetParent(id,next));
        Take(doc.CommitEdit());
        report["editMs"].push_back(Ms(start));
        Check(doc.IsDirty() && doc.Selection()==id && world.GetObject(id).Parent==next,"Edit was lost");
    }
    const auto after=Rss();
    if (before && after) {report["historyRssDeltaBytes"]=std::int64_t(after)-std::int64_t(before);}
    for (int i=0;i<32;++i) {
        start=Clock::now();Take(doc.Undo());report["undoMs"].push_back(Ms(start));
    }
    Check(!doc.CanUndo() && doc.CanRedo() && !doc.IsDirty() && doc.Selection()==id,"Undo state mismatch");
    Take(SaveScene(doc.GetScene(),"scene/undo.json"));
    Check(Bytes("scene/undo.json")==Bytes(Archive),"Undone archive differs");
    for (int i=0;i<32;++i) {Take(doc.Redo());}
    Check(!doc.CanRedo() && doc.IsDirty() && doc.Selection()==id,"Redo state mismatch");
    // Keep a non-root parent in the saved result as well.
    Take(doc.SetParent(id,parent));
    constexpr auto saved="scene/saved.json";
    start=Clock::now();Take(doc.Save(saved));report["saveMs"]=Ms(start);
    const auto expected=Bytes(saved);
    Check(!doc.IsDirty() && expected!=Bytes(Archive),"Save state mismatch");
    report["checks"]["saveBytes"]=expected.size();
    for (int i=0;i<3;++i) {
        start=Clock::now();Take(doc.Open(saved));report["reopenMs"].push_back(Ms(start));
        const auto& world=doc.GetScene();
        const auto& child=world.GetObject(world.FindObjectByUserKey(key));
        Check(!doc.CanUndo() && !doc.CanRedo() && !doc.IsDirty() && doc.Selection()==NoObject &&
              world.Size()==std::size_t(test.Count) && child.Parent && world.GetObject(child.Parent).UserKey==
              "u"+std::to_string(test.Count/2+test.Columns()/2) &&
              std::abs(child.LocalTransform.Position.X-test.Point(last).X-.32f)<.001f,"Reopen state differs");
        Take(doc.Save("scene/copy.json"));
        Check(expected==Bytes("scene/copy.json"),"Resaved archive differs");
    }
    host.Sample(report);
}

void Run(const Case& test) {
    Check(fs::create_directory("scene"),"Use an empty working directory for each run");
    const auto& build=GetBuildInfo();
    Json report={{"engine",build.Version},{"compiler",build.Compiler},{"configuration",build.Configuration}};
    report["input"]={{"kind",test.Kind},{"count",test.Count},{"visible",test.Visible},{"moving",test.Moving},
                     {"warmup",test.Warmup},{"samples",test.Samples},{"width",Width},{"height",Height}};
    if (test.Kind=="cloud") {
        Cloud(report);
    } else {
        const auto begin=Clock::now();
        auto scene=Generate(test,report["input"]);
        report["generateMs"]=Ms(begin);
        const auto init=Clock::now();
        Host host(test.Mixed());
        Check(detail::FrameProfile::Active!=nullptr,"Set MINVEX_FRAME_TRACE to a CSV filename");
        report["initializeMs"]=Ms(init);
        if (test.Kind=="edit") {Edit(test,scene,host,report);}
        else {RenderCases(test,scene,host,report,begin);}
        host.Drain();
        (void)Take(host.Renderer.GetTelemetry());
        Take(host.Renderer.Shutdown());
    }
    std::cout<<report.dump()<<'\n';
}
}

int main(int argc,char** argv) {
    try {
        scale::Check(argc==7,"Usage: minvex_scale_benchmark repeat|mixed|edit|cloud count visible moving warmup samples");
        scale::Case test{argv[1],std::stoi(argv[2]),std::stoi(argv[3]),std::stoi(argv[4]),std::stoi(argv[5]),std::stoi(argv[6])};
        scale::Check((test.Kind=="cloud" ? test.Count==65536 :
                       (test.Kind=="edit" || test.Mixed() || test.Kind=="repeat") && (test.Count==1000 || test.Count==10000)) &&
                     (test.Visible==100 || (test.Kind=="repeat" && test.Visible==10)) &&
                     (test.Moving==0 || (test.Kind=="repeat" && (test.Moving==10 || test.Moving==100))) &&
                     test.Warmup>=1 && test.Warmup<=1000 && test.Samples>=1 && test.Samples<=10000,"Invalid scale input");
        capture::GraphicsScope([&] {scale::Run(test);});
        return 0;
    } catch (const std::exception& error) {
        std::cerr<<error.what()<<'\n';return 1;
    }
}
