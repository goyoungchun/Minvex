#include "TestHarness.h"
#include "GraphicsTestTarget.h"
#include <minvex/Terrain.h>
#include <algorithm>
#include <cstring>
#include <numeric>
#include <iomanip>
using namespace test;
namespace {
struct Host {
    int W,H;
    GraphicsTestTarget Target;
    lv::EmbeddedRenderer Renderer;lv::Scene Scene;
    lv::QualityProfile Quality=lv::MakeQualityProfile(lv::QualityPreset::Low);
    Host(int width=320,int height=240):W(width),H(height),Target(width,height){
        Quality.Overrides.Lighting=lv::LightingMode::Advanced;Quality.Overrides.TargetFps=0;Quality.Overrides.OnDemand=lv::OnDemandMode::Off;Quality.Overrides.Instancing=false;Quality.Overrides.Shadow=lv::ShadowMode::Basic;
        lv::EmbeddedOptions o;o.Quality=Quality;Renderer.Initialize(Target.Context(),o).Value();Scene.Sun.Intensity=Scene.Sun.Ambient=0;Scene.MainCamera.Position={0,0,6};Scene.MainCamera.Target={};Scene.MainCamera.Projection=lv::CameraProjection::Orthographic;Scene.MainCamera.OrthographicHeight=4;Scene.LocalShadowResolution=256;
    }
    auto Render(bool force=true){return GraphicsScope([&]{lv::EmbeddedFrameOptions f;f.ClearColor={0,0,0,1};f.ForceRedraw=force;return Renderer.Render(Scene,Target.Target(),f).Value();});}
    auto Pixels(){return Target.Pixels(Renderer);}
    std::uint64_t ShadowCalls(){const auto info=Renderer.GetRenderDebugInfo().Value();std::uint64_t calls=0;for(const auto& p:info.Passes){if(p.Name=="Sun shadow"||p.Name=="Local shadows"){calls+=p.DrawCalls;}}return calls;}
    lv::DebugResource Resource(const char* name){const auto info=Renderer.GetRenderDebugInfo().Value();for(const auto& r:info.Resources){if(r.Name==name){return r;}}throw std::runtime_error(std::string("Missing ")+name);}
    ~Host(){if(Renderer.IsInitialized()){Renderer.Shutdown().Value();}}
};
auto Model(lv::MeshData mesh){auto m=std::make_shared<lv::ModelAsset>();lv::MeshPrimitive p;p.Geometry=std::move(mesh);m->Meshes.push_back({"Lighting",{std::move(p)}});m->Parts.push_back({0});m->Materials.push_back({});m->Materials[0].DoubleSided=true;m->ModelBounds={{-3,-3,-3},{3,3,3}};return m;}
auto Floor(float half=3){lv::MeshData m;for(auto p:std::array<std::array<float,3>,4>{{{-half,-half,0},{half,-half,0},{half,half,0},{-half,half,0}}}){lv::Vertex v;v.Position=p;v.Normal={0,0,1};v.Color={1,1,1,1};m.Vertices.push_back(v);}m.Indices={0,1,2,0,2,3};return Model(std::move(m));}
std::uint64_t Energy(const std::vector<std::uint8_t>& p){std::uint64_t n=0;for(std::size_t i=0;i<p.size();i+=4){n+=p[i]+p[i+1]+p[i+2];}return n;}
std::size_t Changed(const auto& a,const auto& b){std::size_t n=0;for(std::size_t i=0;i<a.size();i+=4){n+=std::abs(int(a[i])-int(b[i]))+std::abs(int(a[i+1])-int(b[i+1]))+std::abs(int(a[i+2])-int(b[i+2]))>20;}return n;}
#include "LightingCoverage.h"
void TerrainSplatPixels() {
    Host h(96,64);
    auto& camera=h.Scene.MainCamera;
    camera.Position={2,7,2};
    camera.Target={2,0,2};
    camera.Up={0,0,-1};
    camera.OrthographicHeight=4;
    lv::TerrainGrid grid({3,3,2,2});
    auto surface=lv::MakeTerrainSurface(lv::TerrainSurfacePreset::Woodland,4,2);
    constexpr std::array<lv::TerrainSplatTexel,4> bands{{{255,0,0,0},{0,128,127,0},{0,0,0,255},{0,255,0,0}}};
    constexpr std::array<std::array<std::uint8_t,4>,4> colors{{{255,0,0,0},{0,255,0,0},{0,0,255,0},{255,255,255,0}}};
    for (std::size_t i=0;i<bands.size();++i) {
        surface.Splat.Weights[i]=surface.Splat.Weights[i+4]=bands[i];
        std::vector<std::uint8_t> pixels;
        for (int j=0;j<4;++j) { pixels.insert(pixels.end(),colors[i].begin(),colors[i].end()); }
        surface.Layers[i].Image=std::make_shared<const lv::ImageAsset>(lv::ImageAsset{2,2,std::move(pixels)});
        surface.Layers[i].Variation=surface.Layers[i].NormalStrength=0;
    }
    grid.SetSurface(std::move(surface));
    const auto id=h.Scene.AddModel(lv::MakeTerrainModel(grid));
    auto material=h.Scene.GetMaterial(id,0);
    material.Unlit=true;
    h.Scene.SetMaterial(id,0,material);
    h.Render();
    const auto pixels=h.Pixels();
    const auto at=[&](int x) {return pixels.data()+4*(32*96+x);};
    const auto red=at(23),mix=at(40),white=at(56),green=at(72);
    Check(red[0]>245 && red[1]<10 && red[2]<10 && green[0]<15 && green[1]>245 && green[2]<15,
          "terrain renders painted R and G as different tiles");
    Check(mix[0]<16 && std::abs(int(mix[1])-128)<16 && std::abs(int(mix[2])-127)<16,
          "terrain blends linear G/B mask weights");
    Check(white[0]>225 && white[1]>225 && white[2]>225,"the mask alpha channel paints the fourth opaque tile");
    const auto telemetry=h.Renderer.GetTelemetry().Value();
    const auto estimate=lv::EstimateQualityResources(h.Quality,telemetry.Quality.Capabilities,h.Scene,h.W,h.H).Value();
    Check(estimate.Cost.TextureBytes==telemetry.Resident.TextureBytes && telemetry.Resident.TextureBytes>4,
          "terrain weight and tile residency are included in the texture budget");

    constexpr std::array<double,9> rise{0,6,12,0,6,12,0,6,12};
    lv::TerrainGrid cliff({3,3,2,2},rise);
    surface=lv::MakeTerrainSurface(lv::TerrainSurfacePreset::Woodland,2,2);
    std::ranges::fill(surface.Splat.Weights,lv::TerrainSplatTexel{0,0,255,0});
    surface.Layers[2].TileMeters=4;
    surface.Layers[2].Variation=0;
    surface.Layers[2].Image=std::make_shared<const lv::ImageAsset>(lv::ImageAsset{
        2,2,{255,0,0,255,255,0,0,255,0,0,255,255,0,0,255,255}});
    cliff.SetSurface(std::move(surface));
    h.Scene.SetModel(id,lv::MakeTerrainModel(cliff));
    h.Scene.SetMaterial(id,0,material);
    camera.Position.Y=20;
    h.Render();
    const auto ramp=h.Pixels();
    const auto low=4*(32*96+21),high=4*(32*96+31);
    Check(ramp[low]>215 && ramp[low+2]<40 && ramp[high]<40 && ramp[high+2]>215,
          "the cliff tile repeats by local height on a steep face");

    const auto tile=[](std::array<std::uint8_t,4> a,std::array<std::uint8_t,4> b) {
        std::vector<std::uint8_t> data;
        for (const auto& color:{a,b,a,b}) {data.insert(data.end(),color.begin(),color.end());}
        return std::make_shared<const lv::ImageAsset>(lv::ImageAsset{2,2,std::move(data)});
    };
    surface=lv::MakeTerrainSurface(lv::TerrainSurfacePreset::Woodland,2,2);
    for (auto& layer:surface.Layers) {layer.Variation=layer.NormalStrength=0;}
    surface.Layers[0].TileMeters=1;
    surface.Layers[0].Image=tile({24,24,24,255},{255,255,255,255});
    camera.Position.Y=7;
    const auto renderSurface=[&](bool unlit) {
        grid.SetSurface(surface);
        h.Scene.SetModel(id,lv::MakeTerrainModel(grid));
        material.Unlit=unlit;
        h.Scene.SetMaterial(id,0,material);
        h.Render();
        return h.Pixels();
    };
    const auto repeating=renderSurface(true);
    surface.Layers[0].Variation=1;
    const auto varied=renderSurface(true);
    const auto periodicDifference=[](const auto& image) {
        int difference=0;
        for (int y=4;y<60;++y) {
            for (int x=19;x<58;++x) {difference+=std::abs(int(image[4*(y*96+x)])-int(image[4*(y*96+x+16)]));}
        }
        return difference;
    };
    Check(periodicDifference(repeating)<180 && periodicDifference(varied)>10000,
          "anti-tiling breaks one-metre repetition at the same local positions");

    surface.Splat.Weights={{255,0,0,0},{0,255,0,0},{255,0,0,0},{0,255,0,0}};
    surface.Layers[0].Variation=0;
    surface.Layers[0].Image=surface.Layers[1].Image=tile({255,255,255,255},{255,255,255,255});
    surface.Layers[0].NormalImage=tile({230,128,204,255},{230,128,204,255});
    surface.Layers[1].NormalImage=tile({24,128,204,255},{24,128,204,255});
    h.Scene.Sun.Direction={-.9f,-.42f,0};
    h.Scene.Sun.Intensity=1;
    h.Quality.Overrides.Shadow=lv::ShadowMode::Off;
    h.Renderer.SetQuality(h.Quality,h.Scene).Value();
    const auto flat=renderSurface(false);
    surface.Layers[0].NormalStrength=surface.Layers[1].NormalStrength=1;
    const auto relief=renderSurface(false);
    const auto left=4*(32*96+23),right=4*(32*96+72);
    Check(std::abs(int(flat[left])-flat[right])<=2 && relief[left]>flat[left]+45 && relief[right]+45<flat[right],
          "the splat blends separate linear normal maps with opposite directions under the same light");
    const auto normalTelemetry=h.Renderer.GetTelemetry().Value();
    const auto normalEstimate=lv::EstimateQualityResources(h.Quality,normalTelemetry.Quality.Capabilities,h.Scene,h.W,h.H).Value();
    Check(h.Resource("Terrain layer normals").Bytes==80 && normalTelemetry.Resident.TextureBytes==normalEstimate.Cost.TextureBytes,
          "the normal texture array and its mip levels match the resource budget");
}
void SectionAndIsolationPixels() {
    Host h(96,64);
    h.Quality.Overrides.OnDemand=lv::OnDemandMode::On;
    h.Scene.MainCamera.OrthographicHeight=2;
    h.Scene.Sun.Intensity=1;
    auto model=Floor(.4f);
    model->Materials[0].Unlit=true;
    model->Parts[0].Transform=lv::Mat4::Translation({-.75f,0,0});
    model->Parts.push_back({0,lv::Mat4::Translation({.75f,0,0})});
    const auto object=h.Scene.AddModel(model);
    h.Renderer.SetQuality(h.Quality,h.Scene).Value();
    constexpr std::size_t left=4*(32*96+23),right=4*(32*96+71),edge=4*(32*96+79);
    Check(h.Render(false).SceneRendered && h.Pixels()[left]>240 && h.Pixels()[right]>240,
        "both occurrences of a shared mesh render before isolation");
    h.Scene.SetIsolatedPart(object,1);
    Check(h.Render(false).SceneRendered && h.ShadowCalls()>0 && h.Pixels()[left]<5 && h.Pixels()[right]>240,
        "isolation updates color and cached shadow passes");
    h.Scene.SetSectionPlane(lv::SectionPlane{{1,0,0},.75f});
    Check(h.Render(false).SceneRendered && h.ShadowCalls()>0 && h.Pixels()[right]<5 && h.Pixels()[edge]>240,
        "the section removes only the discarded half and refreshes the cached shadow pass");
    Check(!h.Render(false).SceneRendered,"unchanged inspection preserves the On-Demand frame");
    h.Scene.SetSectionPlane(std::nullopt);
    h.Scene.SetIsolatedPart(object,std::nullopt);
    Check(h.Render(false).SceneRendered && h.Pixels()[left]>240 && h.Pixels()[right]>240,
        "clearing inspection restores the uncut model");
}

void EnvironmentLightingPixels() {
    Host h(96,64);
    h.Quality = lv::MakeQualityProfile(lv::QualityPreset::Low);
    h.Quality.Overrides.TargetFps = 0;
    h.Quality.Overrides.OnDemand = lv::OnDemandMode::On;
    auto panel = Floor();
    auto& material = panel->Materials.front();
    material.Shading = lv::ShadingModel::Pbr;
    material.MetallicFactor = 1;
    material.RoughnessFactor = .08f;
    const auto object = h.Scene.AddModel(panel);
    h.Renderer.SetQuality(h.Quality,h.Scene).Value();
    constexpr std::size_t center = 4*(32*96+48);
    const auto effective = h.Renderer.GetQuality().Value().Effective.value();
    Check(!effective.PostProcessing && effective.MsaaSamples == 1 && effective.Shadow == lv::ShadowMode::Off,
        "Low uses no HDR attachment, MSAA, or shadow pass for environment lighting");

    std::array<lv::Vec3,64*32> pixels;
    for (int y=0; y<32; ++y) {
        for (int x=0; x<64; ++x) {
            pixels[y*64+x] = x<8 || x>=56 ? lv::Vec3{8,.05f,.05f}
                : x>=24 && x<40 ? lv::Vec3{.05f,.05f,4} : lv::Vec3{.1f,.1f,.1f};
        }
    }
    const auto map = lv::MakeEnvironmentMap(64,32,pixels);
    h.Render(false);
    const auto unlitBytes = h.Renderer.GetTelemetry().Value().Resident;
    Check(h.Pixels()[center] < 5,"a metal has no lighting with all sources off");

    h.Scene.SetEnvironmentLighting({.Map=map});
    Check(h.Render(false).SceneRendered,"changing the environment source invalidates On-Demand rendering");
    const auto bright = h.Pixels();
    Check(bright[center]>220 && bright[center+2]<20,"a Low metallic material reflects HDR radiance across the panorama seam");
    const auto radiance = h.Resource("HDR environment radiance");
    const auto litTelemetry = h.Renderer.GetTelemetry().Value();
    const auto estimate = lv::EstimateQualityResources(h.Quality,litTelemetry.Quality.Capabilities,h.Scene,h.W,h.H).Value();
    Check(radiance.Bytes == 2731*8 && litTelemetry.Resident.RenderTargetBytes == unlitBytes.RenderTargetBytes &&
        litTelemetry.Resident.TextureBytes == unlitBytes.TextureBytes+radiance.Bytes &&
        estimate.Cost.TextureBytes == litTelemetry.Resident.TextureBytes,
        "Low adds one small HDR texture and reports its actual and estimated footprint");
    Check(!h.Render(false).SceneRendered,"an unchanged environment reuses the On-Demand frame");

    h.Scene.SetEnvironmentLighting({.Map=map,.RotationRadians=3.14159265f});
    Check(h.Render(false).SceneRendered,"environment rotation invalidates On-Demand rendering");
    const auto rotated = h.Pixels();
    Check(rotated[center]<20 && rotated[center+2]>215 &&
        h.Resource("HDR environment radiance").Id == radiance.Id,"rotation changes reflections without reuploading the texture");
    auto rough = h.Scene.GetMaterial(object,0);
    rough.RoughnessFactor = 1;
    h.Scene.SetMaterial(object,0,rough);
    Check(h.Render(false).SceneRendered && h.Pixels()[center]>40,"rough metal samples a broadened environment reflection");
    rough.MetallicFactor = 0;
    h.Scene.SetMaterial(object,0,rough);
    h.Render(false);
    Check(h.Pixels()[center+2]>75,"a nonmetal receives directional diffuse irradiance with no direct lights");

    h.Scene.SetEnvironmentLighting({.Studio=true});
    h.Render(false);
    Check(h.Pixels()[center]>40,"the built-in studio illuminates the model without an external file");
    auto full = h.Quality;
    full.Overrides.Lighting = lv::LightingMode::Advanced;
    full.Overrides.Pbr = true;
    full.Overrides.PostProcessing = true;
    full.Overrides.Textures = lv::TextureQuality::High;
    h.Renderer.SetQuality(full,h.Scene).Value();
    h.Render(false);
    Check(h.Pixels()[center]>20,"the studio remains visible in the full HDR PBR pipeline");
    Check(h.Resource("HDR environment radiance").Width == 128,
        "the higher texture tier retains more detail in sharp reflections");
    h.Scene.SetEnvironmentLighting({});
    h.Render(false);
    Check(h.Pixels()[center]<5,"disabling the environment removes its lighting");
}

void AtmospherePixels() {
    Host h(240,160);
    h.Quality.Overrides.OnDemand = lv::OnDemandMode::On;
    h.Scene.SetAtmospherePreset(lv::AtmospherePreset::Day);
    auto& camera = h.Scene.MainCamera;
    camera.Position = {0,12,0};
    camera.Target = {0,12.3f,-1};
    camera.Projection = lv::CameraProjection::Perspective;
    h.Scene.Sun.Direction = {0,-.3f,1};
    auto sky = *h.Scene.GetAtmosphereSky();
    sky.Clouds.Coverage = 0;
    h.Scene.SetAtmosphereSky(sky);
    h.Renderer.SetQuality(h.Quality, h.Scene).Value();
    h.Render(false);
    constexpr auto center = 4*(80*240+120);
    const auto sun = h.Pixels();
    sky.SunVisible = false;
    h.Scene.SetAtmosphereSky(sky);
    Check(h.Render(false).SceneRendered,"changing the Sun disc invalidates On-Demand");
    const auto clearDay = h.Pixels();
    const auto offSun = 4*(55*240+13);
    Check(sun[center] > clearDay[center]+70 && clearDay[offSun+2] > clearDay[offSun],
          "the sun disc follows the directional light against a blue scattering sky");
    sky.Clouds.Coverage = .75f;
    h.Scene.SetAtmosphereSky(sky);
    h.Render(false);
    const auto cloudy = h.Pixels();
    Check(Changed(clearDay,cloudy)>500,"volumetric clouds alter a region of the clear sky");
    Check(!h.Render(false).SceneRendered,"static atmosphere reuses the On-Demand frame");
    sky.Clouds.TimeSeconds = 850;
    h.Scene.SetAtmosphereSky(sky);
    Check(h.Render(false).SceneRendered && Changed(cloudy,h.Pixels())>500,"clouds advect with wind and host time");
    h.Scene.SetAtmospherePreset(lv::AtmospherePreset::Night);
    sky = *h.Scene.GetAtmosphereSky();
    sky.Clouds.Coverage = 0;
    sky.MoonDirection = {0,.3f,-1};
    sky.MoonAngularDiameterDegrees = 4;
    sky.MoonPhase = 1;
    h.Scene.SetAtmosphereSky(sky);
    h.Render(false);
    const auto full = h.Pixels();
    sky.MoonPhase = 0;
    h.Scene.SetAtmosphereSky(sky);
    h.Render(false);
    Check(full[center+2] > h.Pixels()[center+2]+80 && Energy(h.Pixels()) < Energy(clearDay)/3,
          "moon phase changes the disc luminance against a dark night sky");
}
void LiveSkyPixels() {
    Host h(160,120);
    h.Quality.Overrides.OnDemand = lv::OnDemandMode::On;
    h.Quality.Overrides.Shadow = lv::ShadowMode::Off;
    h.Scene.SetAtmospherePreset(lv::AtmospherePreset::Day);
    h.Scene.Sun.Direction = {.18f,-.74f,-.86f};
    h.Scene.Sun.Intensity = .72f;
    h.Scene.Sun.Ambient = .03f;
    h.Scene.Ambient.Intensity = 0;
    auto sky = *h.Scene.GetAtmosphereSky();
    sky.Clouds.Coverage = .72f;
    sky.Clouds.Density = 1.4f;
    sky.Clouds.BaseHeightMeters = 58;
    sky.Clouds.ThicknessMeters = 120;
    sky.Clouds.ScaleMeters = 55;
    sky.Clouds.ShadowStrength = 0;
    sky.ReflectionIntensity = 0;
    h.Scene.SetAtmosphereSky(sky);
    const auto receiver=h.Scene.AddModel(Floor(.9f));
    h.Renderer.SetQuality(h.Quality,h.Scene).Value();
    h.Render(false);
    const auto bright=h.Pixels();
    const auto skybox=h.Renderer.GetRenderDebugInfo().Value();
    Check(std::ranges::any_of(skybox.Passes,[](const auto& pass) {
        return pass.Name=="Environment" && pass.Pipeline.find("skybox")!=std::string::npos;
    }),"Low Auto selects the skybox cloud layer");
    constexpr auto center=4*(60*160+80);
    sky.Clouds.ShadowStrength=1;
    h.Scene.SetAtmosphereSky(sky);
    Check(h.Render(false).SceneRendered,"cloud visibility invalidates the cached frame");
    const auto shadow=h.Pixels();
    int darkest=shadow[center],lightest=shadow[center];
    bool advanced=false;
    for (int i=0;i<8;++i) {
        h.Scene.AdvanceAtmosphere(7);
        advanced |= h.Render(false).SceneRendered;
        const int pixel=h.Pixels()[center];
        darkest=std::min(darkest,pixel);
        lightest=std::max(lightest,pixel);
    }
    Check(advanced && bright[center]-darkest>22 && lightest-darkest>15,
          "animated world-space cloud shadows move on a lit surface independently of mesh shadow maps");

    auto& camera=h.Scene.MainCamera;
    camera.Position={0,-1.32f,6};
    camera.Target={0,0,0};
    auto metal=h.Scene.GetMaterial(receiver,0);
    metal.Shading=lv::ShadingModel::Pbr;
    metal.MetallicFactor=1;
    metal.RoughnessFactor=.046f;
    h.Scene.SetMaterial(receiver,0,metal);
    h.Scene.SetAtmospherePreset(lv::AtmospherePreset::Night);
    sky=*h.Scene.GetAtmosphereSky();
    sky.Clouds.Coverage=0;
    sky.MoonDirection={0,.22f,1};
    sky.MoonAngularDiameterDegrees=4;
    sky.MoonPhase=1;
    h.Scene.SetAtmosphereSky(sky);
    h.Render(false);
    const auto full=h.Pixels();
    h.Render();
    const auto cached=h.Renderer.GetRenderDebugInfo().Value();
    Check(std::ranges::any_of(cached.Passes,[](const auto& pass) {
        return pass.Name=="Sky reflection" && pass.DrawCalls==0;
    }),"a static sky probe reuses its rendered radiance");
    sky.MoonPhase=0;
    h.Scene.SetAtmosphereSky(sky);
    Check(h.Render(false).SceneRendered && full[center+2]>h.Pixels()[center+2]+45,
          "polished metal reflects the current celestial disc through the LDR probe on Low");
    const auto telemetry=h.Renderer.GetTelemetry().Value();
    const auto estimate=lv::EstimateQualityResources(h.Quality,telemetry.Quality.Capabilities,h.Scene,h.W,h.H).Value();
    Check(estimate.SkyReflectionWidth==128 && estimate.Cost.RenderTargetBytes==telemetry.Resident.RenderTargetBytes &&
          lv::EstimateQualityResources(h.Quality,telemetry.Quality.Capabilities,h.Scene,h.W,h.H,&estimate).Value().AdditionalBytes==0,
          "reflection attachment residency and reuse match the quality estimate");
}
struct WaterFrame {
    std::vector<std::uint8_t> Pixels;
    lv::DebugPass Main,Reflection;
};
WaterFrame CaptureWater(Host& h) {
    h.Render();
    WaterFrame result;
    result.Pixels=h.Pixels();
    const auto info=h.Renderer.GetRenderDebugInfo().Value();
    for (const auto& pass:info.Passes) {
        if (pass.Name=="Water reflection") result.Reflection=pass;
        if (pass.Name=="Scene") result.Main=pass;
    }
    return result;
}
void SetWaterCamera(lv::Camera& camera) {
    camera.Projection=lv::CameraProjection::Perspective;
    camera.Position={0,1.8f,8};
    camera.Target={};
    camera.VerticalFovRadians=.36f;
}
void WaterInstancePixels() {
    Host h(1280,720);
    SetWaterCamera(h.Scene.MainCamera);
    h.Quality=lv::MakeQualityProfile(lv::QualityPreset::Low);
    h.Quality.Overrides.OnDemand=lv::OnDemandMode::Off;
    h.Quality.Overrides.TargetFps=0;

    auto cube=Model(lv::MakeCube());
    auto& paint=cube->Materials.front();
    paint.DoubleSided=false;
    paint.Unlit=true;
    paint.BaseColor={1,.025f,.025f,1};
    // The center cube is outside the main frustum but visible in the mirror.
    for (auto position:{lv::Vec3{-2,.8f,-1},lv::Vec3{2,.8f,-1},lv::Vec3{0,2.25f,-3}}) {
        lv::Transform transform;
        transform.Position=position;
        h.Scene.AddModel(cube,transform);
    }
    lv::WaterSurface water;
    water.Animate=false;
    water.RippleStrength=0;
    h.Scene.SetWaterSurface(water);

    std::vector<std::uint8_t> reference;
    for (bool cull:{true,false}) {
        for (bool instance:{false,true}) {
            h.Quality.Overrides.FrustumCulling=cull;
            h.Quality.Overrides.Instancing=instance;
            h.Renderer.SetQuality(h.Quality,h.Scene).Value();
            const auto frame=CaptureWater(h);
            if (reference.empty()) reference=frame.Pixels;
            const auto changed=Changed(reference,frame.Pixels);
            const auto& main=frame.Main;
            const auto& reflection=frame.Reflection;
            std::printf("Water cull=%d instances=%d main=%llu reflection=%llu changed=%zu\n",
                cull,instance,static_cast<unsigned long long>(main.Triangles),
                static_cast<unsigned long long>(reflection.Triangles),changed);
            Check(reflection.Triangles==36 && reflection.DrawCalls==(instance ? 1u:3u),
                  "reflection batches all three cubes independently of main visibility");
            const unsigned visible=cull ? 2:3;
            Check(main.Triangles==visible*12 && main.DrawCalls==(instance ? 1u:visible),
                  "main camera keeps its own visible instance batch");
            Check(changed==0,"water matches individual draws with and without frustum culling");
        }
    }

    // Toggle reflection visibility without changing quality or rebuilding the renderer.
    h.Quality.Overrides.FrustumCulling=true;
    h.Renderer.SetQuality(h.Quality,h.Scene).Value();
    const auto wet=CaptureWater(h);
    const auto wetStats=h.Renderer.GetTelemetry().Value().Optimization;
    Check(wetStats.InstancedObjects==2 && wetStats.InstanceDraws==1 && wetStats.SavedDrawCalls==1,
          "reflection statistics do not inflate main view instancing");
    water.Center.X=1000;
    h.Scene.SetWaterSurface(water);
    const auto dry=CaptureWater(h);
    Check(dry.Reflection.Name.empty() && dry.Main.DrawCalls==1 && dry.Main.Triangles==24,
          "offscreen water leaves only the main batch");
    const auto stats=h.Renderer.GetTelemetry().Value().Optimization;
    Check(stats.InstanceBufferBytes==2*sizeof(lv::Mat4) && stats.InstancedObjects==2,
          "offscreen water retires the reflection instance buffer");
    water.Center.X=0;
    h.Scene.SetWaterSurface(water);
    const auto restored=CaptureWater(h);
    Check(restored.Reflection.DrawCalls==1 && restored.Reflection.Triangles==36 &&
          Changed(wet.Pixels,restored.Pixels)==0 && Changed(reference,restored.Pixels)==0,
          "returning water restores the reflection batch and its pixels");

    // The two front cubes straddle the 256 px LOD threshold between the
    // main and mirrored cameras. The rear pair is only visible in the mirror.
    h.Scene=lv::Scene{};
    SetWaterCamera(h.Scene.MainCamera);
    h.Scene.SetWaterSurface(water);
    auto masked=Model(lv::MakeCube());
    masked->Materials.front()=paint;
    masked->Materials.front().AlphaCutoff=.5f;
    auto& primitive=masked->Meshes.front().Primitives.front();
    for (auto& vertex:primitive.Geometry.Vertices) vertex.Color[3]=vertex.Position[0]+.5f;
    // Keep only the front face at LOD1 so a wrong camera choice is observable.
    primitive.Lods.emplace_back().Indices.assign(primitive.Geometry.Indices.begin(),primitive.Geometry.Indices.begin()+6);
    for (float side:{-1.f,1.f}) {
        lv::Transform transform;
        transform.Position={side*2,.8f,-1};
        transform.Scale.X=-1;
        h.Scene.AddModel(masked,transform);
        transform.Position={side,2.25f,-3};
        transform.Scale.X=1;
        h.Scene.AddModel(masked,transform);
    }
    h.Quality.Overrides.LodBias=1.55f;
    h.Quality.Overrides.Instancing=false;
    h.Renderer.SetQuality(h.Quality,h.Scene).Value();
    const auto individual=CaptureWater(h);
    Check(individual.Main.Triangles==24 && individual.Reflection.Triangles==8,
          "individual draws use LOD0 in the main view and LOD1 in the reflection");
    h.Quality.Overrides.Instancing=true;
    h.Renderer.SetQuality(h.Quality,h.Scene).Value();
    const auto batched=CaptureWater(h);
    Check(batched.Main.DrawCalls==1 && batched.Main.Triangles==24 &&
          batched.Reflection.DrawCalls==2 && batched.Reflection.Triangles==8,
          "reflection separates opposite windings and selects the mirror camera LOD");
    Check(Changed(individual.Pixels,batched.Pixels)==0,
          "instanced alpha masks and negative scales match individual draws");
}
void WaterPixels() {
    Host h(200,146);
    h.Quality.Overrides.MsaaSamples=2;
    h.Quality.AllowFallback=true;
    h.Quality.Overrides.OnDemand=lv::OnDemandMode::On;
    auto& camera=h.Scene.MainCamera;
    camera.Position={0,1.42f,6};
    camera.Target={0,.12f,0};
    camera.Projection=lv::CameraProjection::Perspective;
    lv::Transform transform;
    transform.Position={0,1.05f,-2};
    const auto wall=h.Scene.AddModel(Floor(.92f),transform);
    auto red=h.Scene.GetMaterial(wall,0);
    red.Unlit=true;
    red.BaseColor={.95f,.04f,.024f,1};
    h.Scene.SetMaterial(wall,0,red);
    transform.Position={0,-.15f,0};
    transform.Rotation={.70710678f,0,0,.70710678f};
    const auto bed=h.Scene.AddModel(Floor(6),transform);
    auto bottom=h.Scene.GetMaterial(bed,0);
    bottom.Unlit=true;
    bottom.BaseColor={.52f,.42f,.23f,1};
    h.Scene.SetMaterial(bed,0,bottom);
    lv::WaterSurface water;
    water.HalfSizeMeters={4,4};
    water.ClarityMeters=1.8f;
    water.RippleStrength=.5f;
    h.Scene.SetWaterSurface(water);
    h.Renderer.SetQuality(h.Quality,h.Scene).Value();
    h.Render(false);
    const auto earlier=h.Pixels();
    h.Scene.SetVisible(wall,false);
    h.Render(false);
    const auto shallow=h.Pixels();
    h.Scene.SetWaterSurface(std::nullopt);
    h.Render(false);
    const auto withoutWall=h.Pixels();
    h.Scene.SetVisible(wall,true);
    h.Render(false);
    const auto withoutWater=h.Pixels();
    int reflected=0;
    for (int y=64;y<144;++y) {
        for (int x=48;x<152;++x) {
            const auto i=4*(y*200+x);
            reflected+=earlier[i]>shallow[i]+13 && std::abs(int(withoutWall[i])-int(withoutWater[i]))<=3;
        }
    }
    Check(reflected>50,"a reflected object reaches water pixels below the visible geometry");
    h.Scene.SetVisible(wall,false);
    water.TimeSeconds=2;
    h.Scene.SetWaterSurface(water);
    Check(h.Render(false).SceneRendered,"water animation invalidates the cached frame");
    transform.Position.Y=-3.2f;
    h.Scene.SetTransform(bed,transform);
    h.Render(false);
    const auto deep=h.Pixels();
    constexpr auto sample=4*(110*200+145);
    Check(deep[sample]<shallow[sample]-20 && Changed(deep,shallow)>500,
        "deeper water absorbs the underlying scene color");
    const auto stats=h.Renderer.GetTelemetry().Value();
    const auto estimate=lv::EstimateQualityResources(h.Quality,stats.Quality.Capabilities,h.Scene,h.W,h.H).Value();
    Check(estimate.WaterRenderTargetBytes>0 && estimate.Cost.RenderTargetBytes==stats.Resident.RenderTargetBytes &&
          lv::EstimateQualityResources(h.Quality,stats.Quality.Capabilities,h.Scene,h.W,h.H,&estimate).Value().AdditionalBytes==0,
          "planar reflection, opaque copy and depth are included in residency and reuse");
}
void PanoramaAndTransparentMeshes() {
    Host h(96,64);
    constexpr auto center = 4 * (32 * 96 + 48);
    auto sky = std::make_shared<lv::ImageAsset>();
    sky->Width = 64;
    sky->Height = 32;
    for (int y = 0; y < sky->Height; ++y) {
        for (int x = 0; x < sky->Width; ++x) {
            const bool red = x >= 24 && x < 40;
            sky->Rgba.insert(sky->Rgba.end(), {static_cast<std::uint8_t>(red ? 128 : 0), 0,
                static_cast<std::uint8_t>(red ? 0 : 255), 255});
        }
    }
    h.Quality.Overrides.OnDemand = lv::OnDemandMode::On;
    h.Renderer.SetQuality(h.Quality, h.Scene).Value();
    h.Scene.SetEnvironmentPanorama({sky});
    Check(h.Render(false).SceneRendered, "setting the panorama invalidates an on-demand frame");
    const auto original = h.Pixels();
    Check(std::abs(int(original[center]) - 55) <= 4 && original[center+2] < 5,
        "the panorama center decodes sRGB into the linear host target");
    const auto telemetry = h.Renderer.GetTelemetry().Value();
    const auto estimate = lv::EstimateQualityResources(h.Quality, telemetry.Quality.Capabilities, h.Scene, h.W, h.H).Value();
    Check(estimate.Cost.TextureBytes == telemetry.Resident.TextureBytes && telemetry.Resident.TextureBytes == sky->Rgba.size(),
        "panorama residency matches the texture estimate");
    auto& camera = h.Scene.MainCamera;
    camera.Position = {100, 200, 300};
    camera.Target = {100, 200, 299};
    camera.Projection = lv::CameraProjection::Perspective;
    camera.FarPlane = 5;
    h.Render(false);
    Check(h.Pixels() == original, "camera translation, clipping and projection mode do not move the sky");
    camera.Target = {100, 200, 301};
    h.Render(false);
    Check(h.Pixels()[center+2] > 240, "camera rotation turns toward a different part of the panorama");
    h.Scene.SetEnvironmentPanorama({sky, 3.14159265359f, .5f});
    Check(h.Render(false).SceneRendered && std::abs(int(h.Pixels()[center]) - 28) <= 4,
        "sky rotation and linear intensity update an on-demand frame");
    auto high = h.Quality;
    high.Overrides.PostProcessing = true;
    high.Overrides.MsaaSamples = 4;
    high.AllowFallback = true;
    h.Renderer.SetQuality(high, h.Scene).Value();
    h.Render();
    Check(h.Pixels()[center] > 20, "the panorama survives HDR and MSAA changes");
    h.Scene.SetEnvironmentPanorama({});
    h.Render();
    Check(h.Pixels()[center] == 0, "clearing the sky restores the frame clear color");

    camera = {};
    camera.Position = {0,0,6};
    camera.Projection = lv::CameraProjection::Orthographic;
    camera.OrthographicHeight = 4;
    h.Quality.Overrides.Instancing = true;
    h.Renderer.SetQuality(h.Quality, h.Scene).Value();
    const auto panel = [](std::array<float,4> color, bool transparent) {
        auto model = Floor();
        auto& material = model->Materials.front();
        material.Unlit = true;
        material.AlphaBlend = transparent;
        material.BaseColor = color;
        return model;
    };
    lv::Transform placement;
    placement.Position.Z = 1;
    const auto nearPanel = h.Scene.AddModel(panel({1,0,0,.5f}, true), placement);
    h.Scene.AddModel(panel({0,1,0,.5f}, true));
    h.Render();
    const auto mixed = h.Pixels();
    Check(std::abs(int(mixed[center]) - 128) <= 4 && std::abs(int(mixed[center+1]) - 64) <= 4 &&
          mixed[center+2] < 5 && h.ShadowCalls() == 0,
        "alpha blended geometry sorts by depth and skips the shadow pass");
    placement.Position.Z = .5f;
    h.Scene.AddModel(panel({0,0,1,1}, false), placement);
    h.Render();
    const auto occluded = h.Pixels();
    Check(std::abs(int(occluded[center]) - 128) <= 4 && occluded[center+1] < 5 &&
          std::abs(int(occluded[center+2]) - 128) <= 4 && h.ShadowCalls() == 1,
        "opaque depth occludes a far blended panel and leaves the nearer panel visible");
    h.Renderer.SetQuality(high, h.Scene).Value();
    h.Render();
    const auto highPixels = h.Pixels();
    Check(highPixels[center] > 75 && highPixels[center+2] > 75, "alpha blended meshes survive a quality change");
    h.Renderer.SetQuality(h.Quality, h.Scene).Value();
    h.Scene.AddModel(h.Scene.GetObject(nearPanel).Model, placement);
    h.Render();
    Check(h.Renderer.GetTelemetry().Value().Optimization.InstancedObjects == 0, "shared transparent models retain individual draws");
}
void CasterVariants(Host& h) {
    for(auto id:h.Scene.ObjectIds()){if(h.Scene.Contains(id)){h.Scene.RemoveObject(id);}}
    h.Scene.RectLights.clear();h.Scene.SpotLights.clear();h.Scene.Ambient.Intensity=0;
    lv::PointLight light;light.Position={-1,1,3};light.Intensity=8;light.Range=10;light.Shadow.Enabled=true;h.Scene.PointLights={light};
    h.Quality.Overrides.OnDemand=lv::OnDemandMode::Off;h.Quality.Overrides.Instancing=true;h.Renderer.SetQuality(h.Quality,h.Scene).Value();h.Scene.AddModel(Floor());
    auto cube=Model(lv::MakeCube());lv::Transform t;t.Position={0,0,1};const auto a=h.Scene.AddModel(cube,t);t.Position.X=1;const auto b=h.Scene.AddModel(cube,t);h.Render();const auto opaque=h.Pixels();
    auto mask=h.Scene.GetMaterial(a,0);mask.AlphaCutoff=.5f;mask.BaseColor[3]=0;h.Scene.SetMaterial(a,0,mask);h.Scene.SetMaterial(b,0,mask);h.Render();
    Check(h.ShadowCalls()>0&&Energy(h.Pixels())>Energy(opaque),"alpha-mask edits refresh and remove point-shadow occlusion");
    h.Scene.ResetMaterial(a,0);h.Scene.ResetMaterial(b,0);h.Render();const auto instanced=h.Pixels();h.Quality.Overrides.Instancing=false;h.Renderer.SetQuality(h.Quality,h.Scene).Value();h.Render();
    Check(Changed(instanced,h.Pixels())<10,"instanced local-shadow projection matches individual draws");h.Scene.RemoveObject(a);h.Scene.RemoveObject(b);
    lv::AssetRegistry assets;auto rig=std::make_shared<lv::ModelAsset>(*assets.LoadModel(Fixture("MorphRibbon.gltf")));rig->Parts.resize(1);rig->Materials[0].Unlit=false;rig->Materials[0].DoubleSided=true;
    t.Position={0,0,1};const auto id=h.Scene.AddModel(rig,t);const std::array<float,2> weights{.8f,.2f};auto& player=h.Scene.GetAnimation(id);player.SetMorphWeights(3,weights);player.Play(0);player.Seek(.5);player.Pause();h.Render();const auto gpu=h.Pixels();h.Render();Check(h.ShadowCalls()==0,"paused Morph and Skin point shadows remain cached");
    auto reference=std::make_shared<lv::ModelAsset>(*rig);reference->Meshes[0].Primitives[0].Geometry=lv::EvaluateMorph(rig->Meshes[0].Primitives[0],weights);reference->Meshes[0].Primitives[0].MorphTargets.clear();reference->Meshes[0].MorphWeights.clear();for(auto& node:reference->Nodes){node.MorphWeights.clear();}for(auto& clip:reference->Animations){clip.MorphTracks.clear();}
    h.Scene.SetModel(id,reference);auto& expected=h.Scene.GetAnimation(id);expected.Play(0);expected.Seek(.5);expected.Pause();h.Render();Check(Changed(gpu,h.Pixels())<20,"Morph-before-Skin point shadow pixels match CPU-deformed geometry");
    h.Scene.PointLights[0].Shadow.DepthBias=20;h.Render();Check(Changed(gpu,h.Pixels())>30,"Morph and Skin geometry actually occludes the point-lit receiver");
    h.Scene.SetModel(id,rig);auto& animated=h.Scene.GetAnimation(id);animated.Play(0);animated.Seek(.5);animated.Pause();h.Scene.PointLights[0].Shadow.DepthBias=.005f;h.Render();const auto before=h.Pixels();animated.SetMorphWeights(3,std::array<float,2>{0,0});h.Render();Check(h.ShadowCalls()>0&&Changed(before,h.Pixels())>20,"Morph edits invalidate cached local shadows and change pixels");
}
}
void Benchmark(const char* output){
    Host h(1280,720);h.Scene.LocalShadowResolution=512;h.Scene.MainCamera.OrthographicHeight=12;h.Scene.MainCamera.Position={0,0,10};h.Scene.Ambient.Intensity=.05f;auto floor=Floor(),cube=Model(lv::MakeCube());for(auto m:{floor,cube}){m->Materials[0].Shading=lv::ShadingModel::Pbr;m->Materials[0].MetallicFactor=.2f;m->Materials[0].RoughnessFactor=.6f;}h.Scene.AddModel(floor);for(int i=0;i<100;++i){lv::Transform t;t.Position={float(i%10)-4.5f,float(i/10)-4.5f,.75f};h.Scene.AddModel(cube,t);}
    for(int i=0;i<4;++i){lv::PointLight p;p.Position={i&1 ? 3.0f:-3.0f,i&2 ? 3.0f:-3.0f,4};p.Intensity=8;p.Range=12;h.Scene.PointLights.push_back(p);lv::RectLight r;r.Position={p.Position.X,p.Position.Y,5};r.Direction={0,0,-1};r.Up={0,1,0};r.Width=2;r.Height=1.5f;r.Range=12;h.Scene.RectLights.push_back(r);}
    h.Quality.Overrides.Pbr=true;h.Quality.Overrides.Instancing=true;h.Renderer.SetQuality(h.Quality,h.Scene).Value();std::ofstream out(output);out<<std::setprecision(12)<<"{\"format\":\"MinvexLightingBenchmark\",\"version\":1,\"width\":1280,\"height\":720,\"cubeInstances\":100,\"pointLights\":4,\"rectLights\":4,\"shadowFaceSize\":512,\"frames\":600,\"scope\":\"completed offscreen batch includes WaitIdle, not displayed FPS\",\"cases\":[";
    for(int mode=0;mode<4;++mode){for(auto& p:h.Scene.PointLights){p.Shadow.Enabled=mode>0;}unsigned frame=0;const auto render=[&]{if(mode>=2){const int lights=mode==2 ? 1:4;for(int i=0;i<lights;++i){h.Scene.PointLights[i].Position.X=(i&1 ? 3.0f:-3.0f)+std::sin(float(frame)*.02f)*.5f;}}++frame;h.Render();};const auto warm=std::chrono::steady_clock::now();do{render();}while(frame<120||std::chrono::steady_clock::now()-warm<std::chrono::seconds(1));h.Renderer.WaitIdle().Value();const auto start=std::chrono::steady_clock::now();for(int f=0;f<600;++f){render();}h.Renderer.WaitIdle().Value();const double mean=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()/600;const auto calls=h.ShadowCalls();const auto telemetry=h.Renderer.GetTelemetry().Value();const char* names[]={"no-local-shadows","static-cached","one-moving-point","four-moving-points"};if(mode){out<<',';}out<<"{\"name\":\""<<names[mode]<<"\",\"completedMeanMs\":"<<mean<<",\"lastFrameShadowDrawCalls\":"<<double(calls)<<",\"logicalBytes\":"<<telemetry.Resident.TotalBytes<<'}';std::printf("%s: %.3f ms, %.1f shadow calls/frame\n",names[mode],mean,double(calls));}
    out<<"]}\n";out.close();if(!out){throw std::runtime_error("Cannot save lighting benchmark");}
}
int RunLightingPixels(int argc,char** argv){try{if(argc==2&&std::string_view(argv[1])=="--write-references"){PcssAndHdr(true);return Finish();}if(argc==3&&std::string_view(argv[1])=="--shader-variants"){ShaderVariants(argv[2]);return Finish();}if(argc==2){Benchmark(argv[1]);return 0;}{
    Host h;const auto floor=h.Scene.AddModel(Floor());h.Render();const auto dark=h.Pixels();h.Scene.Ambient={{1,0,0},.4f};h.Render();const auto ambient=h.Pixels();Check(ambient[(120*320+160)*4]>100&&ambient[(120*320+160)*4+1]<5,"independent colored ambient produces real pixels with the Sun disabled");h.Scene.Ambient.Intensity=0;
    lv::PointLight point;point.Position={-1,1,3};point.Intensity=8;point.Range=10;h.Scene.PointLights={point};lv::Transform t;t.Position={0,0,1};const auto cube=h.Scene.AddModel(Model(lv::MakeCube()),t);h.Render();const auto lit=h.Pixels();h.Scene.PointLights[0].Shadow.Enabled=true;h.Render();const auto shadow=h.Pixels();Check(Changed(lit,shadow)>100&&Energy(shadow)<Energy(lit),"point shadows occlude the receiver");const float q=.70710678118f;
    for(const auto rotation:std::array<lv::Quaternion,6>{{{0,0,0,1},{0,q,0,q},{0,-q,0,q},{0,1,0,0},{q,0,0,q},{-q,0,0,q}}}) {
        const auto matrix=lv::Mat4::Rotation(rotation);lv::Transform plane;plane.Rotation=rotation;h.Scene.SetTransform(floor,plane);lv::Transform box;box.Rotation=rotation;box.Position=matrix.TransformPoint({0,0,1});h.Scene.SetTransform(cube,box);h.Scene.MainCamera.Position=matrix.TransformPoint({0,0,6});h.Scene.MainCamera.Up=matrix.TransformPoint({0,1,0});auto& light=h.Scene.PointLights[0];light.Position=matrix.TransformPoint(point.Position);light.Shadow.DepthBias=20;h.Render();const auto reference=h.Pixels();light.Shadow.DepthBias=.005f;h.Render();const auto occluded=h.Pixels();Check(Changed(reference,occluded)>100&&Energy(occluded)<Energy(reference),"point shadows cover all six world directions");
    }
    h.Scene.SetTransform(floor,{});h.Scene.SetTransform(cube,t);h.Scene.MainCamera.Position={0,0,6};h.Scene.MainCamera.Up={0,1,0};h.Scene.PointLights[0].Position=point.Position;h.Render();
    const auto atlas=h.Resource("Local shadow atlas");h.Render();Check(h.ShadowCalls()==0&&h.Pixels()==shadow,"unchanged Sun and point shadow maps are reused");
    auto finish=h.Scene.GetMaterial(cube,0);
    finish.BaseColor={.8f,.1f,.2f,1};
    h.Scene.SetMaterial(cube,0,finish);
    h.Render();
    const auto painted=h.Pixels();
    Check(h.ShadowCalls()==0 && Changed(shadow,painted)>100,"first exterior paint override reuses sun and local depth");
    finish.AlphaCutoff=.5f;
    h.Scene.SetMaterial(cube,0,finish);
    h.Render();
    Check(h.ShadowCalls()>0 && h.Pixels()==painted,"explicit mask rebuild agrees with cached opaque depth");
    finish.BaseColor[3]=.1f;
    h.Scene.SetMaterial(cube,0,finish);
    h.Render();
    Check(h.ShadowCalls()>0 && Changed(painted,h.Pixels())>100,"changing masked coverage refreshes shadows immediately");
    h.Scene.ResetMaterial(cube,0);
    h.Render();
    Check(h.ShadowCalls()>0 && h.Pixels()==shadow,"resetting masked coverage restores original pixels");
    finish=h.Scene.GetMaterial(cube,0);
    finish.BaseColor[0]=.1f;
    h.Scene.SetMaterial(cube,0,finish);
    h.Render();
    h.Scene.ResetMaterial(cube,0);
    h.Render();
    Check(h.ShadowCalls()==0 && h.Pixels()==shadow,"removing a paint override preserves cached depth");
    const auto validQuality=h.Renderer.GetQuality().Value();
    h.Scene.PointLights[0].Range=-1;const auto badLight=h.Renderer.SetQuality(h.Quality,h.Scene);h.Scene.PointLights[0].Range=point.Range;
    Check(!badLight&&badLight.Error().Code==lv::ErrorCode::InvalidArgument,"quality application reports invalid lighting as an input error");
    h.Scene.LocalShadowResolution=777;const auto badResolution=h.Renderer.SetQuality(h.Quality,h.Scene);h.Scene.LocalShadowResolution=256;
    Check(!badResolution&&badResolution.Error().Code==lv::ErrorCode::InvalidArgument,"quality application rejects invalid scene shadow resolution as an input error");
    const auto afterFailure=h.Renderer.GetQuality().Value();h.Render();
    Check(afterFailure.Requested==validQuality.Requested&&afterFailure.Effective==validQuality.Effective&&h.Resource("Local shadow atlas").Id==atlas.Id&&h.Pixels()==shadow,"invalid lighting leaves active quality, shadow allocation and pixels intact");
    h.Scene.PointLights[0].Color={.3f,1,.3f};h.Render();Check(h.ShadowCalls()==0&&Changed(shadow,h.Pixels())>100,"changing light color updates lighting without rebuilding shadows");h.Scene.MainCamera.Position.X=.2f;h.Render();Check(h.ShadowCalls()==0,"camera movement does not rebuild shadow maps");h.Scene.MainCamera.Position.X=0;
    const auto sunDirection = h.Scene.Sun.Direction;
    h.Scene.Sun.Direction = {-1,-1,-1};
    h.Render();
    const auto directional = h.Renderer.GetRenderDebugInfo().Value();
    const auto sunPass = std::ranges::find(directional.Passes, "Sun shadow", &lv::DebugPass::Name);
    const auto localPass = std::ranges::find(directional.Passes, "Local shadows", &lv::DebugPass::Name);
    Check(sunPass != directional.Passes.end() && sunPass->DrawCalls > 0 &&
          localPass != directional.Passes.end() && localPass->DrawCalls == 0,
          "changing the Sun direction rebuilds its projection without redrawing local shadows");
    h.Scene.Sun.Direction = sunDirection;
    h.Render();
    t.Position.X=.5f;h.Scene.SetTransform(cube,t);h.Render();Check(h.ShadowCalls()>0&&h.Resource("Local shadow atlas").Id==atlas.Id,"moving a caster refreshes existing shadow resources");
    h.Quality.Overrides.Anisotropy=2;h.Renderer.SetQuality(h.Quality,h.Scene).Value();h.Render();Check(h.ShadowCalls()>0&&h.Resource("Local shadow atlas").Id==atlas.Id,"alpha sampling quality changes refresh shadow contents while preserving atlas allocation");
    const auto originalPoint=h.Scene.PointLights[0];auto secondPoint=originalPoint;secondPoint.Position={1,1,3};h.Scene.PointLights.push_back(secondPoint);h.Render();h.Render();Check(h.ShadowCalls()==0,"two unchanged local shadow maps stay cached");h.Scene.PointLights[0].Position.X-=.1f;h.Render();const auto partial=h.ShadowCalls();h.Scene.PointLights[0].Position.X-=.1f;h.Scene.PointLights[1].Position.X+=.1f;h.Render();Check(partial>0&&h.ShadowCalls()>partial,"moving one light updates fewer atlas tiles than moving both");h.Scene.PointLights={originalPoint};
    h.Scene.PointLights.clear();lv::SpotLight spot;spot.Position={-1,1,3};spot.Direction={1,-1,-3};spot.Intensity=12;spot.InnerConeRadians=.4f;spot.OuterConeRadians=.7f;h.Scene.SpotLights={spot};h.Render();const auto spotLit=h.Pixels();h.Scene.SpotLights[0].Shadow.Enabled=true;h.Render();Check(Changed(spotLit,h.Pixels())>50&&Energy(h.Pixels())<Energy(spotLit),"spot shadow projection and cone illuminate/occlude correctly");
    h.Scene.SpotLights.clear();h.Scene.RemoveObject(cube);lv::RectLight rect;rect.Position={0,0,2};rect.Direction={0,0,-1};rect.Up={0,1,0};rect.Intensity=2;rect.Width=rect.Height=2;rect.Range=10;h.Scene.RectLights={rect};h.Render();const auto area=h.Pixels();Check(Energy(area)>Energy(dark)+100000,"LTC rectangle produces area illumination");h.Scene.RectLights[0].Direction={0,0,1};h.Render();Check(Energy(h.Pixels())<Energy(area)/10,"one-sided rectangle rejects the back face");h.Scene.RectLights[0].TwoSided=true;h.Render();Check(Changed(area,h.Pixels())<10,"two-sided rectangle restores back-side illumination");
    h.Scene.RectLights[0].Width=.2f;h.Render();Check(Energy(h.Pixels())<Energy(area),"rectangle dimensions affect integrated energy");h.Scene.RectLights[0]=rect;h.Quality.Overrides.Pbr=true;auto material=h.Scene.GetMaterial(floor,0);material.Shading=lv::ShadingModel::Pbr;material.MetallicFactor=.8f;material.RoughnessFactor=.15f;h.Scene.SetMaterial(floor,0,material);h.Renderer.SetQuality(h.Quality,h.Scene).Value();h.Render();const auto glossy=h.Pixels();Check(Energy(glossy)>100000,"LTC GGX specular and diffuse paths render in PBR");material.RoughnessFactor=.8f;h.Scene.SetMaterial(floor,0,material);h.Render();Check(Changed(glossy,h.Pixels())>100,"LTC GGX lookup responds to material roughness");Check(h.Resource("Rect LTC matrix").Bytes==64*64*8,"rectangle lookup textures use binary16 coefficients");
    h.Quality.Overrides.OnDemand=lv::OnDemandMode::On;h.Renderer.SetQuality(h.Quality,h.Scene).Value();h.Render(false);Check(!h.Render(false).SceneRendered,"unchanged lighting keeps the On-Demand image");h.Scene.Ambient.Intensity=.1f;Check(h.Render(false).SceneRendered,"ambient edits invalidate On-Demand");h.Scene.RectLights[0].Position.X+=.5f;Check(h.Render(false).SceneRendered,"rectangle edits invalidate On-Demand");h.Scene.PointLights={point};h.Render(false);h.Scene.PointLights[0].Shadow.Enabled=true;Check(h.Render(false).SceneRendered,"local shadow enable invalidates On-Demand");
    CasterVariants(h);}
    PointFaceBoundaries();PcssAndHdr();PanoramaAndTransparentMeshes();EnvironmentLightingPixels();AtmospherePixels();
    LiveSkyPixels();WaterPixels();WaterInstancePixels();SectionAndIsolationPixels();TerrainSplatPixels();
}catch(const std::exception& e){Check(false,e.what());}return Finish();}
int main(int argc,char** argv){return GraphicsScope([&]{return RunLightingPixels(argc,argv);});}
