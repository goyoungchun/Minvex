#include "CameraScene.h"
#include "GraphicsTestTarget.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <stdexcept>

namespace {
using namespace lv;
using test::GraphicsTestTarget;
using Pixels=std::vector<std::uint8_t>;

void Expect(bool value,const char* message) {
    if (!value) {throw std::runtime_error(message);}
}

auto Slots(const GpuPoolDebugInfo& pools) {
    return std::array{pools.Buffers.Used,pools.Images.Used,pools.Samplers.Used,
                      pools.Shaders.Used,pools.Pipelines.Used,pools.Views.Used};
}

void Print(const char* name,const GpuPoolDebugInfo& pools) {
    std::printf("%s (live/peak/capacity)",name);
    const auto print=[](const char* type,GpuPoolUsage usage) {
        std::printf(" %s=%u/%u/%u",type,usage.Used,usage.Peak,usage.Capacity);
    };
    print("buffers",pools.Buffers);print("views",pools.Views);print("pipelines",pools.Pipelines);
    print("images",pools.Images);print("samplers",pools.Samplers);print("shaders",pools.Shaders);
    std::puts("");
}

auto MeshBuffers(const RenderDebugInfo& info) {
    std::vector<std::uint32_t> ids;
    for (const auto& resource:info.Resources) {
        if (resource.Name=="Mesh vertices" || resource.Name=="Mesh triangle indices" ||
            resource.Name=="LOD indices" || resource.Name=="Morph deltas") {
            Expect(resource.State==DebugResourceState::Valid,"Invalid mesh buffer");
            ids.push_back(resource.Id);
        }
    }
    std::sort(ids.begin(),ids.end());
    Expect(!ids.empty(),"Missing mesh buffers");
    return ids;
}

void Compare(const Pixels& pixels,const Pixels& reference) {
    Expect(pixels.size()==reference.size() && !pixels.empty(),"Missing image");
    for (std::size_t i=0;i<pixels.size();i+=4) {
        const int difference=std::abs(int(pixels[i])-reference[i])+
            std::abs(int(pixels[i+1])-reference[i+1])+std::abs(int(pixels[i+2])-reference[i+2]);
        Expect(difference<=20,"Frame differs from direct initialization");
    }
}

void Draw(EmbeddedRenderer& renderer,GraphicsTestTarget& target,const Scene& scene,bool force=true) {
    EmbeddedFrameOptions options;
    options.ClearColor=studio::Background;
    options.ForceRedraw=force;
    const auto frame=renderer.Render(scene,target.Target(),options).Value();
    Expect(frame.Presented && frame.SceneRendered==force,"Unexpected scene redraw or cached presentation");
}

void CameraTransitions() {
    GraphicsTestTarget target(1280,720);
    EmbeddedRenderer renderer;
    const auto studioQuality=studio::Options().Quality;
    const auto standard=MakeDefaultQualityProfile();
    Scene scene;
    product::CameraScene camera;
    camera.Build(scene);
    camera.Explode();
    camera.Update(scene,.8);
    camera.Finish(scene);

    renderer.Initialize(target.Context(),{standard}).Value();
    Draw(renderer,target,scene);
    const auto standardImage=target.Pixels(renderer);
    const auto standardPools=renderer.GetRenderDebugInfo().Value().GpuPools;
    Print("Default baseline",standardPools);
    renderer.Shutdown().Value();

    renderer.Initialize(target.Context(),{studioQuality}).Value();
    Draw(renderer,target,scene);
    const auto studioImage=target.Pixels(renderer);
    const auto start=renderer.GetRenderDebugInfo().Value();
    const auto ids=MeshBuffers(start);
    Print("Studio baseline",start.GpuPools);
    const auto change=[&](const QualityProfile& quality,const GpuPoolDebugInfo& pools,const Pixels& image,int cycle) {
        const auto result=renderer.SetQuality(quality,scene);
        if (!result) {
            Print("Transition failed",renderer.GetRenderDebugInfo().Value().GpuPools);
            throw std::runtime_error(result.Error().Message);
        }
        Draw(renderer,target,scene);
        const auto state=renderer.GetQuality().Value();
        Expect(state.Applied && state.Requested==quality && !state.LastError,"Quality was not committed");
        const auto info=renderer.GetRenderDebugInfo().Value();
        if (cycle==1 || cycle==100) {Print(quality.Name.c_str(),info.GpuPools);}
        Expect(Slots(info.GpuPools)==Slots(pools),"Live GPU slots differ from direct initialization");
        Expect(info.GpuPools.Buffers.Peak==start.GpuPools.Buffers.Peak,"Transient duplicate mesh buffer allocation");
        Expect(MeshBuffers(info)==ids,"Unchanged camera mesh buffers were replaced");
        if (cycle==1 || cycle==100) {Compare(target.Pixels(renderer),image);}
    };
    for (int cycle=1;cycle<=100;++cycle) {
        test::GraphicsScope([&] {
            change(standard,standardPools,standardImage,cycle);
            change(studioQuality,start.GpuPools,studioImage,cycle);
        });
    }
    std::printf("100 round trips, %zu stable mesh buffers, no slot growth\n",ids.size());
    renderer.Shutdown().Value();
}

void Exhaustion() {
    GraphicsTestTarget target(320,180);
    EmbeddedRenderer renderer;
    auto current=studio::Options().Quality;
    current.Overrides.TargetFps=0;
    current.Overrides.OnDemand=OnDemandMode::On;
    current.Overrides.Lod=false;
    renderer.Initialize(target.Context(),{current}).Value();
    // Two buffers per primitive fit. A third LOD buffer exceeds the actual pool
    // even if the backend can reuse every base buffer during the transition.
    const auto capacity=renderer.GetRenderDebugInfo().Value().GpuPools.Buffers.Capacity;
    auto model=std::make_shared<ModelAsset>();
    MeshPrimitive part;
    part.Geometry=MakeCube();
    part.Lods.emplace_back().Indices.assign(part.Geometry.Indices.end()-6,part.Geometry.Indices.end());
    model->Meshes.push_back({"Transition",std::vector<MeshPrimitive>(capacity/3+2,part)});
    // The candidate borrows this first mesh before it runs out of room for
    // the following LOD layouts. Rollback must not destroy the borrowed buffers.
    model->Meshes.front().Primitives.front().Lods.clear();
    model->Parts.push_back({0});
    model->Materials.emplace_back().Unlit=true;
    model->ModelBounds={{-.5f,-.5f,-.5f},{.5f,.5f,.5f}};
    Scene scene;
    scene.MainCamera.Position={0,0,3};scene.MainCamera.Target={};
    const auto object=scene.AddModel(model);
    Draw(renderer,target,scene);
    const auto image=target.Pixels(renderer);
    const auto state=renderer.GetQuality().Value();
    const auto before=renderer.GetRenderDebugInfo().Value();
    Print("Before forced failure",before.GpuPools);
    auto next=MakeDefaultQualityProfile();
    next.Overrides.Lod=true;
    for (int attempt=0;attempt<3;++attempt) {
        const auto failure=renderer.SetQuality(next,scene);
        Expect(!failure && failure.Error().Code==ErrorCode::InsufficientResource &&
               failure.Error().Message.find("buffer pool exhausted")!=std::string::npos,"Expected buffer pool failure");
        const auto restored=renderer.GetQuality().Value();
        Expect(restored.Applied && restored.LastError && restored.LastError->Code==ErrorCode::InsufficientResource &&
               restored.Requested==state.Requested && restored.Effective==state.Effective &&
               restored.RenderWidth==state.RenderWidth && restored.RenderHeight==state.RenderHeight,
               "Failed switch replaced the active quality");
        const auto after=renderer.GetRenderDebugInfo().Value();
        if (!attempt) {Print("After forced failure",after.GpuPools);}
        Expect(Slots(before.GpuPools)==Slots(after.GpuPools) && MeshBuffers(before)==MeshBuffers(after),
               "Partial allocation leaked slots or invalidated the original mesh");
        Compare(target.Pixels(renderer),image);
        Draw(renderer,target,scene,false);
        Compare(target.Pixels(renderer),image);
        Draw(renderer,target,scene);
        Compare(target.Pixels(renderer),image);
    }
    scene.RemoveObject(object);
    auto smaller=std::make_shared<ModelAsset>(*model);
    smaller->Meshes.front().Primitives={part};
    scene.AddModel(smaller);
    renderer.SetQuality(next,scene).Value();
    Draw(renderer,target,scene);
    const auto lodBuffers=MeshBuffers(renderer.GetRenderDebugInfo().Value());
    Expect(!renderer.GetQuality().Value().LastError && lodBuffers.size()==3,
           "Failed to retry with a smaller scene and LOD enabled");
    next.Overrides.MsaaSamples=1;
    renderer.SetQuality(next,scene).Value();
    Draw(renderer,target,scene);
    Expect(MeshBuffers(renderer.GetRenderDebugInfo().Value())==lodBuffers,"Unchanged LOD buffers were replaced");
    next.Overrides.Lod=false;
    renderer.SetQuality(next,scene).Value();
    Draw(renderer,target,scene);
    const auto base=MeshBuffers(renderer.GetRenderDebugInfo().Value());
    Expect(base.size()==2 && std::none_of(base.begin(),base.end(),[&](auto id) {
        return std::binary_search(lodBuffers.begin(),lodBuffers.end(),id);
    }),"A different optimized vertex order reused LOD buffers");
    renderer.Shutdown().Value();
    std::puts("3 forced failures preserved the cached image, redraw and settings. Retry passed.");
}

void MorphTransition() {
    GraphicsTestTarget target(320,180);
    EmbeddedRenderer renderer;
    AssetRegistry assets;
    const auto model=assets.LoadModel(std::filesystem::path(MINVEX_FIXTURE_DIR)/"MorphRibbon.gltf");
    Scene scene;
    const auto id=scene.AddModel(model);
    scene.MainCamera.Position={0,1,5};
    scene.MainCamera.Target={0,1,0};
    auto& player=scene.GetAnimation(id);
    player.SetMorphWeights(3,std::array<float,2>{.8f,.2f});
    const auto standard=MakeDefaultQualityProfile();
    renderer.Initialize(target.Context(),{standard}).Value();
    Draw(renderer,target,scene);
    const auto initial=renderer.GetRenderDebugInfo().Value();
    const auto image=target.Pixels(renderer);
    Expect(std::any_of(initial.Resources.begin(),initial.Resources.end(),[](const auto& resource) {
        return resource.Name=="Morph deltas";
    }),"Missing morph storage");
    for (const auto& quality:{studio::Options().Quality,standard}) {
        renderer.SetQuality(quality,scene).Value();
        Draw(renderer,target,scene);
        Expect(MeshBuffers(renderer.GetRenderDebugInfo().Value())==MeshBuffers(initial),"Morph buffer was replaced");
    }
    Compare(target.Pixels(renderer),image);
    player.SetMorphWeights(3,std::array<float,2>{0,0});
    Draw(renderer,target,scene);
    Expect(target.Pixels(renderer)!=image,"Shared immutable buffers froze per-instance morph weights");
    renderer.Shutdown().Value();
    std::puts("Morph storage retained, weight updates visible.");
}
}
int main() {
    try {
        test::GraphicsScope([] {Exhaustion();});
        test::GraphicsScope([] {CameraTransitions();});
        test::GraphicsScope([] {MorphTransition();});
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr,"FAIL: %s\n",e.what());
        return 1;
    }
}
