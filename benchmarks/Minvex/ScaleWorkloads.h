#pragma once
#include <minvex/EditorDocument.h>
#include <minvex/Visualization.h>
#include <minvex/SystemInfo.h>
#include <json.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <stdexcept>

// Fixed spatial inputs shared by the renderer, picking and editing probes.
namespace scale {
using namespace lv;
using Json=nlohmann::json;
using Clock=std::chrono::steady_clock;
namespace fs=std::filesystem;
constexpr int Width=1280,Height=720;
constexpr ViewportSize Viewport{Width,Height};
constexpr auto Archive="scene/input.json";

inline void Check(bool ok,const char* message) {
    if (!ok) {throw std::runtime_error(message);}
}
template<class T> T Take(Result<T> result) {
    if (!result) {throw std::runtime_error(result.Error().Message+" "+result.Error().Hint);}
    return std::move(result).Value();
}
inline double Ms(Clock::time_point start) {
    return std::chrono::duration<double,std::milli>(Clock::now()-start).count();
}
inline std::uint64_t Rss() {
    SystemMonitor monitor;
    return monitor.Sample(0).ProcessResidentMemory.Value.value_or(0);
}

struct Case {
    std::string Kind;
    int Count,Visible,Moving,Warmup,Samples;
    bool Mixed() const {return Kind=="mixed";}
    int Columns() const {return Count==1000 ? 40:100;}
    Vec3 Point(int i) const {
        const auto row=i/Columns(),col=i%Columns();
        // Every tenth column remains visible in sparse mode.
        return {float(col)-.5f*(Columns()-1)+(col%10>=Visible/10 ? 300.f:0.f),1,
                float(row)-.5f*(Count/Columns()-1)};
    }
    Camera View(float shift=0) const {
        Camera c;
        c.Position={shift,150,Mixed()?30.f:0.f};
        c.Target={shift,0,0};
        c.Up={0,0,-1};
        c.Projection=CameraProjection::Orthographic;
        c.OrthographicHeight=Count==1000 ? 28.f:104.f;
        return c;
    }
};

// File-backed boxes let the mixed scene and the Editor exercise the real archive
// and model loaders. The top face is at y=.35 for analytic picking checks.
inline ModelHandle Box(AssetRegistry& assets,int index) {
    auto path=fs::absolute("scene/box"+std::to_string(index)+".obj");
    std::ofstream out(path);
    const float radius=.28f+.0009f*index;
    for (auto y:{-.35f,.35f}) for (auto z:{-.32f,.32f}) for (auto x:{-radius,radius}) {
        out<<"v "<<x<<' '<<y<<' '<<z<<'\n';
    }
    out<<"f 1 2 4 3\nf 5 7 8 6\nf 1 5 6 2\nf 3 4 8 7\nf 1 3 7 5\nf 2 6 8 4\n";
    out.close();
    Check(bool(out),"Cannot write box fixture");
    return assets.LoadModel(path);
}

inline Scene Generate(const Case& test,Json& input) {
    AssetRegistry assets;
    Scene scene;
    scene.MainCamera=test.View();
    std::vector<ModelHandle> models;
    if (test.Kind=="repeat") {
        models.push_back(MakeGeometryModel(MakeBox({.7f,.7f,.7f})));
    } else {
        for (int i=0;i<(test.Mixed()?99:1);++i) {models.push_back(Box(assets,i));}
    }
    if (test.Mixed()) {
        models.push_back(assets.LoadModel(fs::path(MINVEX_FIXTURE_DIR)/"AnimatedRibbon.gltf"));
        Check(!models.back()->Skins.empty() && !models.back()->Animations.empty(),"Invalid skinned fixture");
        WaterSurface water;
        water.Animate=false;
        water.RippleStrength=0;
        water.HalfSizeMeters={60,60};
        scene.SetWaterSurface(water);
        scene.LocalShadowResolution=256;
        for (auto x:{-6.f,6.f}) {
            SpotLight light;
            light.Position={x,12,0};light.Shadow.Enabled=true;light.Range=25;light.Intensity=15;
            scene.SpotLights.push_back(light);
        }
    }
    for (const auto& model:models) {input["models"].push_back(model->ContentHash);}
    for (int i=0;i<test.Count;++i) {
        Transform t{test.Point(i)};
        if (test.Mixed() && i%7==3) {t.Scale.X=-1;}
        const auto id=scene.AddModel(models[i%models.size()],t);
        if (test.Kind=="edit") {
            scene.SetName(id,"Unit "+std::to_string(i));
            scene.SetUserKey(id,"u"+std::to_string(i));
        } else if (test.Mixed()) {
            if (i%100==99) {scene.GetAnimation(id).Play(0);}
            else if (i%11==5) {
                auto material=scene.GetMaterial(id,0);
                material.AlphaBlend=i%2!=0;
                material.BaseColor={.25f,.6f,.9f,material.AlphaBlend?.45f:1.f};
                scene.SetMaterial(id,0,material);
            }
        }
    }
    if (test.Mixed()) {
        // Near red is inserted before far blue. Both must remain visible when
        // the transparent queue is reordered. Keep the patch clear of neighbours.
        const auto ids=scene.ObjectIds();
        for (int i=0;i<2;++i) {
            const auto id=ids[i];
            scene.SetTransform(id,{{0,3.f-i,0}});
            auto m=scene.GetMaterial(id,0);
            m.AlphaBlend=m.Unlit=true;
            m.BaseColor={float(1-i),0,float(i),.65f};
            scene.SetMaterial(id,0,m);
        }
    }
    Check(scene.Size()==std::size_t(test.Count),"Wrong scene size");
    return scene;
}

inline void Advance(Scene& scene,const Case& test,const std::vector<ObjectId>& ids,int frame) {
    if (test.Mixed()) {
        scene.MainCamera=test.View(test.Columns()*.85f*std::sin(frame*.067f));
        if (frame%10==0) {
            // Change the hierarchy without cycling or changing object count.
            scene.SetParent(ids[8],frame%20 ? NoObject:ids[9]);
        }
        scene.UpdateAnimations(1./60);
    } else if (test.Moving) {
        const auto step=test.Moving==10 ? 10:1;
        for (int i=0;i<test.Count;i+=step) {
            // Rotate the offset per group of ten so 10% of either visible set moves.
            const int index=i+(i/10)%step;
            auto p=test.Point(index);
            p.X+=.09f*std::sin(.13f*frame);
            scene.SetTransform(ids[index],{p});
        }
    }
}

inline void CheckPick(const Scene& scene,ObjectId expected,Json& result) {
    const auto center=scene.GetWorldTransform(expected).TransformPoint({});
    const auto screen=WorldToScreen(scene.MainCamera,Viewport,center);
    Check(screen.X>=0 && screen.X<Width && screen.Y>=0 && screen.Y<Height,"Probe outside viewport");
    const auto ray=ScreenRay(scene.MainCamera,Viewport,screen.X,screen.Y);
    const auto start=Clock::now();
    const auto hit=scene.PickSurface(ray);
    result["pickMs"].push_back(Ms(start));
    const double distance=(center.Y+.35-ray.Origin.Y)/ray.Direction.Y;
    Check(hit && hit->Object==expected && std::abs(hit->Distance-distance)<.002,"Wrong surface ID or distance");
    result["checks"]["hits"].push_back({hit->Object,hit->Distance});
}

inline void Cloud(Json& result) {
    std::vector<CloudPoint> points;
    for (int z=0;z<32;++z) for (int y=0;y<32;++y) for (int x=0;x<64;++x) {
        const Vec3 p{(x-31.5f)*.125f,(y-15.5f)*.098f,(z-15.5f)*.104f};
        points.push_back({p,.5+.45*std::sin(p.X+p.Z)*std::cos(p.Y)});
    }
    Check(points.size()==MaxCloudPoints,"Unexpected cloud size");
    Scene scene;
    auto start=Clock::now();
    const auto id=scene.AddModel(MakeGeometryModel(MakePointCloud(points,.027f)));
    result["cloudBuildMs"]=Ms(start);
    start=Clock::now();
    const auto bounds=scene.GetModelBounds(id);
    result["boundsMs"]=Ms(start);
    Check(bounds.Min.X<points.front().Position.X && bounds.Max.X>points.back().Position.X,"Cloud bounds");
    result["checks"]["cloud"]={points.size(),bounds.Min.X,bounds.Max.X};
    const auto p=points.back().Position;
    for (int i=0;i<=32;++i) {
        start=Clock::now();
        const auto hit=scene.PickSurface({{p.X,p.Y,10},{0,0,-1}});
        const auto ms=Ms(start);
        if (i==0) {result["cloudFirstPickMs"]=ms;} else {result["cloudPickMs"].push_back(ms);}
        Check(hit && hit->Object==id && std::abs(hit->Position.Z-p.Z-.027f)<.001f,"Cloud nearest point");
    }
    result["cloudRssBytes"]=Rss();
}
} // namespace scale
