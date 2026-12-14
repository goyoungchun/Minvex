#pragma once
#include "../ExampleQuality.h"
#include <minvex/Terrain.h>
#include <minvex/Viewer.h>

#include <algorithm>
#include <cmath>

namespace survey {
inline lv::ViewerOptions Options() {
    lv::ViewerOptions options;
    options.Title = "Minvex | Alpine survey";
    options.AutoFrame = false;
    options.Quality = minvex_examples::Quality(lv::QualityPreset::High);
    options.Quality.AllowFallback = true;
    return options;
}

#ifndef MINVEX_SURVEY_LEGACY_LANDSCAPE
namespace detail {
// Interpolated value noise. Integer hashing makes the terrain independent of
// the host's random number generator and of the order in which it is sampled.
inline double Noise(double x,double z) {
    const auto sample = [](int a,int b) {
        auto n=std::uint32_t(a)*0x9e3779b9u ^ std::uint32_t(b)*0x85ebca6bu ^ 42u;
        n=(n^(n>>16))*0x7feb352du;
        n=(n^(n>>15))*0x846ca68bu;
        return (n^(n>>16))/2147483647.5-1;
    };
    const int i=static_cast<int>(std::floor(x)),j=static_cast<int>(std::floor(z));
    const auto smooth=[](double t) { return t*t*(3-2*t); };
    const auto u=smooth(x-i),v=smooth(z-j);
    return std::lerp(std::lerp(sample(i,j),sample(i+1,j),u),
                     std::lerp(sample(i,j+1),sample(i+1,j+1),u),v);
}

inline double Elevation(double x,double z) {
    // Warp the ridgelines, then add progressively smaller gullies. Measurements
    // use this same heightfield, including the bed below the water surface.
    const double a=x+22*Noise(x/73,z/78)+6*Noise(x/15,z/22);
    const double b=z+14*Noise(x/42,z/67)+4*Noise(x/13,z/8);
    constexpr lv::Vec3 peaks[]{
        {8,108,100},{69,84,175},{90,119,48},{154,86,30},{218,122,72},
        {256,91,124},{286,138,54},{336,84,58},{415,104,110},{500,92,152},
        {485,86,256},{10,65,312},{449,44,366}
    };
    double ridge=0;
    for (const auto& p : peaks) {
        ridge=std::max(ridge,p.Y-std::hypot((a-p.X)*.89,(b-p.Z)*.83));
    }
    const double gullies = std::abs(Noise((a+.31*b)/12,b/46));
    const double relief = 9*Noise(a/35,b/32) + 5*Noise(x/12,z/19) + 2.3*Noise(x/7,z/9)
                        + 1.3*Noise(x/3,z/4) + 12*(.3-gullies);
    const double basin = std::hypot((a-255)/135,(b-278-27*std::sin(a/39))/84);
    const double shore = std::clamp(25*(basin-1),-15.,15.);
    const double meadow = 4*Noise(x/47,z/52)+.6*Noise(x/7,z/5);
    const double foot = std::clamp(ridge/60,0.,1.);
    return 18+shore+meadow+ridge*foot*(2-foot)+relief*foot;
}
} // namespace detail
#endif

inline lv::TerrainGrid Landscape() {
#ifdef MINVEX_SURVEY_LEGACY_LANDSCAPE
    lv::TerrainGrid grid({129,97,1,1,{3500000,7200000,1000}});
    grid.GenerateMountain({28,.8,42});
#else
    const lv::TerrainLayout layout{257,225,2,2,{3500000,7200000,1000}};
    lv::TerrainGrid grid(layout);
    for (std::size_t r=0;r<layout.Rows;++r) {
        for (std::size_t c=0;c<layout.Columns;++c) {
            grid.SetHeight(c,r,std::round(detail::Elevation(c*layout.SpacingX,r*layout.SpacingZ)*100)/100);
        }
    }
    auto surface=lv::MakeTerrainSurface(lv::TerrainSurfacePreset::Alpine,256,224);
    surface.Layers[0].Tint = {.84f,.92f,1.36f};
    surface.Layers[2].Tint = {.63f,.69f,.78f};
    for (auto& layer : surface.Layers) { layer.TileMeters *= 3; }
    grid.SetSurface(std::move(surface));
    grid.GenerateSplatMap({.RockSlopeDegrees=61,.HighElevation=.60,.PatchMeters=18,.Noise=.24,.Seed=42});
    // Gravel follows the shoreline. A broken snow line leaves streaks of
    // exposed rock in the gullies even at high elevations.
    auto map=grid.Surface()->Splat;
    for (int row=0;row<map.Height;++row) {
        for (int col=0;col<map.Width;++col) {
            const double x=2*col+1,z=2*row+1;
            const double h=grid.Sample(x,z)->Elevation-layout.Origin.Elevation;
            auto& weight=map.Weights[row*map.Width+col];
            if (h<20) { weight={0,255,0,0}; }
            else if (h>91) {
                const auto exposure=std::abs(detail::Noise((x-.22*z)/9,z/16));
                const auto snow=std::round(255*std::clamp((h-92-35*exposure)/28,0.,1.));
                weight={0,0,static_cast<std::uint8_t>(255-snow),static_cast<std::uint8_t>(snow)};
            }
        }
    }
    grid.SetSplatMap(std::move(map));
#endif
    return grid;
}

inline lv::Camera Camera(const lv::TerrainGrid& grid,bool landscape,bool map) {
    const auto [low,high] = std::ranges::minmax(grid.Heights());
    const auto width = static_cast<float>(grid.Width()), depth = static_cast<float>(grid.Depth());
    const float span = std::max({width,depth,static_cast<float>(high-low)});
    lv::Camera camera;
    camera.Target = {width/2,static_cast<float>((low+high)/2),depth/2};
    camera.Projection = map ? lv::CameraProjection::Orthographic : lv::CameraProjection::Perspective;
    camera.Up = map ? lv::Vec3{0,0,-1} : lv::Vec3{0,1,0};
    camera.Position = map ? lv::Vec3{camera.Target.X,camera.Target.Y+2*span,camera.Target.Z}
                          : lv::Vec3{camera.Target.X-.9f*span,camera.Target.Y+1.1f*span,camera.Target.Z+1.4f*span};
    if (landscape && !map) {
#ifdef MINVEX_SURVEY_LEGACY_LANDSCAPE
        camera.Position = {.19f*width,static_cast<float>(high)*.67f,.99f*depth};
#else
        camera.Position = {160,76,430};
        camera.Target = {289,50,151};
        camera.VerticalFovRadians = .885f;
        camera.Cinematic.Vignette = .22f;
#endif
    }
    camera.OrthographicHeight = landscape ? 1.16f*depth : 1.5f*span;
    camera.NearPlane = span*.001f;
    camera.FarPlane = span*6;
    return camera;
}

inline lv::ObjectId Build(lv::Scene& scene,const lv::TerrainGrid& grid,bool landscape) {
    const auto id=scene.AddModel(lv::MakeTerrainModel(grid));
    scene.MainCamera=Camera(grid,landscape,false);
#ifndef MINVEX_SURVEY_LEGACY_LANDSCAPE
    if (landscape) {
        scene.SetName(id,"Alpine basin");
        scene.SetUserKey(id,"survey.terrain");
        scene.SetAtmospherePreset(lv::AtmospherePreset::Day);
        auto sky=*scene.GetAtmosphereSky();
        sky.Haze=.07f;
        sky.MoonVisible=false;
        sky.Clouds.Coverage=.18f;
        sky.Clouds.Density=.62f;
        sky.Clouds.ShadowStrength=.4f;
        scene.SetAtmosphereSky(sky);
        scene.Sun={{-.91f,-.39f,-.42f},{1,.78f,.56f},4.2f,.068f};
        scene.Ambient={{.38f,.55f,.81f},.41f};
        lv::WaterSurface lake;
        lake.Center={256,18,224};
        lake.HalfSizeMeters={256,224};
        lake.ShallowColor={.028f,.45f,.49f};
        lake.DeepColor={.004f,.066f,.14f};
        lake.ClarityMeters=6;
        lake.RippleStrength=.25f;
        scene.SetWaterSurface(lake);
    }
#endif
    return id;
}

inline lv::ObjectId Build(lv::Scene& scene) { return Build(scene,Landscape(),true); }
} // namespace survey
