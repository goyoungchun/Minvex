#pragma once
#include "Studio.h"
#include <minvex/Architecture.h>
#include <minvex/Gis.h>

namespace site {
inline constexpr studio::Color Stone{.81f,.74f,.59f,1}, Trim{.024f,.048f,.062f,1},
    Timber{.58f,.205f,.063f,1}, Glass{.018f,.164f,.208f,1}, Leaf{.085f,.31f,.194f,1};
inline lv::MaterialAsset Finish(studio::Color color, float rough=.55f, float metal=.05f) {
    lv::MaterialAsset m;
    m.BaseColor=color;
    m.Shading=lv::ShadingModel::Pbr;
    m.MetallicFactor=metal;
    m.RoughnessFactor=rough;
    return m;
}

// Illustrative one-minute dispatch, using kW at the bus and kWh in storage.
// Positive storage power charges the battery. Positive grid power imports.
struct Microgrid {
    static constexpr int Start = 8*60;
    static constexpr double Capacity = 8;
    int minute=Start;
    bool cloudy=false, charging=false, storage=true;
    double energy=2;
    struct Flow {
        double day, sun, shade, lighting, solar, demand, battery, grid;
    };

    Flow Sample() const {
        const auto day=std::max(0.,std::sin((minute-360)*std::numbers::pi/720.));
        const auto sun=day*(cloudy?.23:1.);
        const auto shade=std::clamp((sun-.28)*1.6,0.,1.);
        const auto lights=std::clamp(1.-sun*4.,0.,1.);
        const auto pv=14*.4*sun;
        // Base load, occupancy, lights, solar gain through the glazing and EV.
        const auto demand=.45+(minute>=420 && minute<1080 ? 1.4 : 0.)+
                          .65*lights+1.15*sun*(1.-.65*shade)+(charging?3.6:0.);
        const auto power=storage ? std::clamp(pv-demand,-std::min(3.,energy*60.),
                                              std::min(3.,(Capacity-energy)*60.)) : 0.;
        return {day,sun,shade,lights,pv,demand,power,demand+power-pv};
    }
    void Advance(int minutes) {
        for (int i=0;i<minutes;++i) {
            energy=std::clamp(energy+Sample().battery/60.,0.,Capacity);
            minute=(minute+1)%1440;
        }
    }
};

struct Pavilion {
    lv::FloorInstance lower, upper;
    lv::ObjectId base, shades, lamps, plug, gauge;
    static constexpr lv::Vec3 Battery{-2.13f,0,2.74f};
    float width, depth;
    int trees=0;
    std::string credit;
    void Apply(lv::Scene& scene,const Microgrid& time) const {
        const auto flow=time.Sample();
        const float sun=float(flow.sun), day=float(flow.day), night=float(flow.lighting);
        const float azimuth=(time.minute-360)*studio::Pi/720;
        scene.Sun={{std::cos(azimuth),-std::max(day,.08f),-.58f},
                   {1,.62f+.34f*day,.36f+.54f*day},sun*4.2f,0};
        scene.Ambient={{.48f,.71f,1},.058f+.065f*day};
        scene.SetEnvironmentLighting({.Intensity=.094f+.26f*day,.Studio=true});
        for (auto& lamp:scene.PointLights) lamp.Intensity=night*3.3f;
        scene.SetTransform(shades,{{0,0,2.29f},{},{1,1,.12f+1.15f*float(flow.shade)}});
        // Facade lighting uses the same dimmer that contributes to demand.
        const auto illuminate=[&](lv::ObjectId id,lv::Vec3 rgb,float strength) {
            const auto& original=scene.GetMaterial(id,0);
            if (original.EmissiveStrength==strength && original.EmissiveFactor.X==rgb.X) return;
            auto material=original;
            material.EmissiveFactor=rgb;
            material.EmissiveStrength=strength;
            scene.SetMaterial(id,0,material);
        };
        for (const auto* floor:{&lower,&upper}) {
            for (std::size_t i=0;i<floor->Windows.size();++i)
                illuminate(floor->Windows[i],{1,.54f,.19f},night*((i+int(floor==&upper))%3?.95f:.22f));
        }
        illuminate(lamps,{1,.65f,.29f},night*4.f);
        illuminate(plug,{.03f,1,.64f},time.charging?3.f:0.f);
        scene.SetTransform(gauge,{{Battery.X,.31f,Battery.Z+.42f},{},{1,std::max(.005f,float(time.energy/Microgrid::Capacity)),1}});
        illuminate(gauge,{.02f,.89f,.8f},time.storage?1.5f:0.f);
    }
};

inline lv::ImageAsset Raster() {
    // Synthetic XYZ tile. No external basemap or network credentials.
    constexpr int size=512;
    lv::ImageAsset map{size,size,{}};
    for (int y=0;y<size;++y) for (int x=0;x<size;++x) {
        auto pixel=[&](int r,int g,int b) {
            for (int c:{r,g,b,255}) map.Rgba.push_back(static_cast<std::uint8_t>(c));
        };
        const int d=(x*37+y*71+x*y*23)%11;
        if (y>435) {
            if (y==442 || y==443 || (y>478 && y<482 && (x%65)<32)) pixel(201,206,189);
            else pixel(52+d,67+d,79+d);
        } else if (x<14 || x>=498 || y<14 || y>400 || (std::abs(x-256)<43 && y>320)
                   || (x>=299 && y>351) || (x>402 && x<441 && y>200)) {
            if (x%24==0 || y%24==0) pixel(155,162,157);
            else pixel(190+d,192+d,177+d);
        } else {
            const int stripe=((x+y)/18)%2*6;
            pixel(64+d+stripe,123+d+stripe,90+d);
        }
    }
    return map;
}

inline void Detail(lv::Scene& scene,const lv::FloorPlan& plan,const lv::FloorInstance& floor,bool upper) {
    for (std::size_t i=0;i<plan.Walls.size();++i) {
        studio::Parts framing;
        auto& wall=plan.Walls[i];
        for (auto& o:wall.Openings) {
            auto x=o.Offset+o.Width*.5f, y=o.Sill+o.Height*.5f;
            const bool door=o.Kind==lv::OpeningKind::Door;
            for (float sign:{-1.f,1.f}) {
                framing.Box({x+sign*o.Width*.5f,y,0},{.075f,o.Height+.1f,.29f},Trim);
                framing.Box({x,y+sign*o.Height*.5f,0},{o.Width+.1f,.09f,.31f},Trim);
            }
            if (door) {
                framing.Box({x+.41f,y,.114f},{.047f,.54f,.055f},Trim,.012f);
                for (int j=-3;j<=3;++j)
                    framing.Box({x+.16f*j,y,.054f},{.009f,o.Height,.009f},Trim);
            } else {
                framing.Box({x,y,0},{.048f,o.Height,.21f},Trim);
                framing.Box({x,y+.46f,0},{o.Width,.043f,.21f},Trim);
            }
        }
        framing.Add(scene,"Frames",floor.Walls[i]);
    }
    studio::Parts pieces;
    for (float side:{-1.f,1.f})
        for (int i=0;i<5;++i)
            pieces.Box({side*(.79f+i*.124f),1.5f,2.28f},{.073f,3,.16f},Timber);
    pieces.Box({0,-.16f,-.5f},{9.04f,.18f,5.47f},Trim,.025f);
    if (upper) {
        pieces.Box({0,3.12f,-.5f},{9.62f,.24f,6.0f},Trim,.043f,.4f);
        pieces.Box({0,3.27f,-.5f},{9.36f,.09f,5.78f},Stone,.025f);
        pieces.Box({0,3.33f,-.5f},{8.95f,.06f,5.36f},Trim);
        for (int x=-3;x<=3;++x) for (float z:{-1.57f,.57f}) {
            const float cx=1.12f*x;
            pieces.Box({cx,3.41f,z},{1.08f,.09f,1.98f},{.32f,.45f,.57f,1},0,.55f);
            pieces.Box({cx,3.455f,z},{1.04f,.01f,1.94f},{.016f,.059f,.15f,1},0,.35f,.19f);
            for (int j=-3;j<=3;++j)
                pieces.Box({cx,3.462f,z+j*.24f},{1.04f,.004f,.018f},{.08f,.16f,.29f,1});
            for (int j=-1;j<=1;++j)
                pieces.Box({cx+j*.26f,3.463f,z},{.014f,.005f,1.94f},{.08f,.16f,.29f,1});
        }
        pieces.Box({0,-.1f,2.85f},{8.93f,.22f,1.46f},Stone,.04f);
        pieces.Box({0,.96f,3.52f},{8.94f,.074f,.068f},Trim,.013f);
        for (int j=-15;j<=15;++j)
            pieces.Box({.293f*j,.47f,3.52f},{.034f,.96f,.04f},Trim);
        for (float x:{-4.42f,4.42f}) {
            pieces.Box({x,.96f,2.83f},{.08f,.078f,1.46f},Trim);
            for (int j=0;j<5;++j) pieces.Box({x,.47f,2.33f+j*.29f},{.04f,.96f,.04f},Trim);
        }
    } else {
        pieces.Box({0,-.092f,2.7f},{2.35f,.18f,1.15f},Stone,.03f);
        pieces.Box({0,-.26f,3.44f},{2.65f,.17f,.54f},Stone,.028f);
        for (float x:{-2.15f,2.15f}) {
            pieces.Box({x,.84f,-.3f},{2.25f,.11f,1.11f},Timber,.045f);
            pieces.Box({x,.41f,-.3f},{.25f,.82f,.71f},Trim);
        }
    }
    pieces.BatchColors();
    pieces.Add(scene,"Architectural details",floor.Root);
}

inline void Services(lv::Scene& scene,Pavilion& site,studio::Parts& lot) {
    constexpr studio::Color chalk{.85f,.9f,.85f,1}, jade{.018f,.72f,.51f,1},
                            cell{.009f,.022f,.04f,1}, orange{1,.29f,.03f,1};
    studio::Parts awnings,lights,charging,gauge;
    for (float y:{2.95f,6.25f}) {
        for (float x:{-2.745f,2.745f}) {
            awnings.Box({x,y,.5f},{2.6f,.055f,1},{.76f,.28f,.083f,1});
            for (int j=-4;j<=4;++j)
                awnings.Box({x+.28f*j,y+.03f,.5f},{.085f,.009f,.99f},Stone);
            awnings.Box({x,y-.034f,.99f},{2.63f,.13f,.04f},Trim);
            lot.Box({x,y,2.27f},{2.68f,.16f,.18f},Trim);
        }
        lights.Box({0,y+.05f,2.24f},{1.12f,.075f,.1f},chalk);
        scene.PointLights.push_back({{0,y-.32f,2.74f},{1,.62f,.3f},0,2.85f});
    }
    awnings.BatchColors();
    site.shades=awnings.Add(scene,"Solar awnings");
    for (float x:{-1.27f,1.27f}) for (float z:{3.95f,5.61f}) {
        lot.Box({x,.31f,z},{.145f,.62f,.145f},Trim,.021f);
        lot.Box({x,.77f,z},{.15f,.06f,.15f},Trim,.014f);
        lights.Box({x,.68f,z},{.135f,.13f,.135f},chalk);
        scene.PointLights.push_back({{x,.73f,z+.17f},{1,.62f,.34f},0,2.2f});
    }
    // Wall-mounted inverter and a battery with a bottom-anchored state-of-charge gauge.
    const auto battery=Pavilion::Battery;
    lot.Box({battery.X,.86f,battery.Z},{.8f,1.72f,.76f},chalk,.06f,.3f);
    lot.Box({battery.X,.86f,battery.Z+.391f},{.51f,1.27f,.05f},Trim,.021f);
    for (int i=0;i<9;++i)
        lot.Box({battery.X+.405f,.33f+.054f*i,battery.Z},{.018f,.024f,.51f},Trim);
    gauge.Box({0,.55f,0},{.34f,1.1f,.024f},cell);
    site.gauge=gauge.Add(scene,"Storage charge");
    lot.Box({4.28f,.03f,4.5f},{4.93f,.06f,2.52f},{.078f,.17f,.17f,1},.024f);
    for (float z:{3.32f,5.68f}) lot.Box({4.28f,.067f,z},{4.8f,.012f,.063f},chalk);
    lot.Box({1.95f,.79f,4.94f},{.39f,1.48f,.48f},chalk,.064f,.28f);
    lot.Box({1.95f,1.19f,5.183f},{.31f,.45f,.03f},Trim,.014f);
    charging.Box({1.95f,1.26f,5.201f},{.22f,.18f,.02f},cell);
    charging.Box({1.95f,.61f,5.19f},{.056f,.63f,.03f},cell);
    scene.PointLights.push_back({{2.45f,1.67f,5.42f},{.35f,.8f,1},0,3.75f});
    scene.PointLights.push_back({{-3.1f,1.82f,3.47f},{1,.64f,.36f},0,3.5f});
    // Compact EV, wheels and lead share the static lot's material batches.
    constexpr float cx=4.39f,cz=4.5f;
    lot.Box({cx,.54f,cz},{3.64f,.56f,1.52f},jade,.18f,.43f,.23f);
    lot.Box({cx,.31f,cz},{3.35f,.18f,1.49f},Trim,.08f);
    lot.Box({cx-.14f,.99f,cz},{1.96f,.68f,1.44f},cell,.19f,.28f,.2f);
    lot.Box({cx-.19f,1.31f,cz},{1.64f,.1f,1.29f},jade,.04f,.43f,.23f);
    for (float sign:{-1.f,1.f}) {
        lot.Box({cx-.14f+sign*1.01f,.99f,cz},{.21f,.74f,1.33f},cell,.064f,.28f,.2f,
                studio::Rotate({0,0,1},sign*.68f));
        lot.Box({cx-.24f,1.06f,cz+sign*.718f},{.063f,.46f,.038f},Trim);
        for (float x:{cx-1.13f,cx+1.13f}) {
            const auto axis=studio::Rotate({1,0,0},studio::Pi*.5f);
            lot.Cylinder({x,.377f,cz+sign*.695f},.316f,.218f,cell,0,.45f,axis,.021f);
            lot.Cylinder({x,.377f,cz+sign*.81f},.196f,.023f,chalk,.57f,.26f,axis);
        }
        lot.Box({cx+1.81f,.6f,cz+sign*.49f},{.04f,.11f,.31f},chalk);
        lot.Box({cx-1.81f,.6f,cz+sign*.49f},{.04f,.14f,.31f},orange);
    }
    for (int i=0;i<12;++i) {
        const auto point=[](int n) {
            const float t=n/12.f;
            return lv::Vec3{2.04f+.86f*t,1.02f-.37f*t-1.88f*t*(1-t),5.24f};
        };
        auto a=point(i), b=point(i+1);
        lot.Box({(a.X+b.X)*.5f,(a.Y+b.Y)*.5f,a.Z},{std::hypot(b.X-a.X,b.Y-a.Y)+.015f,.047f,.047f},
                orange,0,0,.45f,studio::Rotate({0,0,1},std::atan2(b.Y-a.Y,b.X-a.X)));
    }
    site.lamps=lights.Add(scene,"Entry lighting");
    site.plug=charging.Add(scene,"EV charge indicator");
}

inline Pavilion Build(lv::Scene& scene,const std::filesystem::path& file) {
    using namespace lv;
    scene.RectLights.clear();
    scene.PointLights.clear();
    scene.MainCamera.Position={12.5f,13.6f,21.5f};
    scene.MainCamera.Target={0,1.95f,0};
    scene.MainCamera.VerticalFovRadians=.73f;
    studio::Backdrop(scene,{0,-.63f,0},30);
    const MapFrame frame({126.97800636291504,37.56655532524055,0});
    auto geo=LoadGeoJson(file);
    if (!geo) throw std::runtime_error(geo.Error().Message);
    const auto& features=geo.Value();
    if (features.size()!=8 || features[0].Shape!=GeoShape::Polygon || features[0].Paths.size()!=1 ||
        features[0].Paths[0].size()!=5 || features.back().Shape!=GeoShape::LineString)
        throw std::invalid_argument("Expected the sample pavilion site.");
    auto tile=MakeMapTile(frame,{1788276,812126,21},Raster(),"Map: Minvex sample / synthetic XYZ",0);
    // Keep the supplied raster and attribution, but light this synthetic
    // ground plane with the same sun, shadows and path lights as the house.
    const auto ground=scene.AddModel(tile.Model);
    auto surface=Finish({1,1,1,1},.93f,0);
    surface.BaseColorTexture=scene.GetMaterial(ground,0).BaseColorTexture;
    scene.SetMaterial(ground,0,surface);
    Pavilion site{};
    site.credit=tile.Attribution;
    studio::Parts base;
    base.Box({0,-.32f,0},{15.22f,.62f,15.22f},Trim,.056f,.26f);
    auto crown=MakeGeometryModel(MakeSphere(1,12,5),Finish(Leaf));
    auto tips=MakeGeometryModel(MakeSphere(1,10,4),Finish({.17f,.43f,.2f,1}));
    for (std::size_t i=1;i<=6;++i) {
        if (features[i].Shape!=GeoShape::Point) throw std::invalid_argument("Missing sample tree.");
        const auto p=frame.Local(features[i].Paths[0][0]);
        float x=float(p.X),z=float(p.Z),h=1.55f+.28f*(i%3);
        base.Cylinder({x,.55f,z},.12f,1.1f,Timber);
        base.Cylinder({x,.055f,z},.61f,.11f,Trim,.26f,.43f,{},.02f,.52f);
        scene.AddModel(crown,{{x,h,z},{},{.85f,h*.66f,.83f}});
        for (int j=0;j<3;++j) {
            const float angle=j*2.1f+float(i);
            scene.AddModel(tips,{{x+.44f*std::cos(angle),h+.41f*j,z+.45f*std::sin(angle)},{},{.5f,.66f,.51f}});
        }
        ++site.trees;
    }
    const auto& approach=features.back().Paths.front();
    const auto start=frame.Local(approach.front()), end=frame.Local(approach.back());
    for (int i=0;i<4;++i) {
        float z=float(std::lerp(start.Z,end.Z,.34+i*.07));
        base.Box({float(start.X),.016f,z},{1.94f,.025f,.243f},Stone,.01f);
    }
    for (float x:{-4.25f,-2.42f}) {
        base.Box({x,.21f,4.37f},{1.7f,.42f,.83f},Stone,.06f);
        for (int j=-1;j<=1;++j)
            scene.AddModel(j ? tips : crown,{{x+j*.5f,.53f,4.37f},{},{.39f,.33f,.38f}});
    }
    Services(scene,site,base);
    base.BatchColors();
    site.base=base.Add(scene,"Lot");
    FloorPlan plan;
    for (std::size_t i=0;i<4;++i) {
        auto p=frame.Local(features[0].Paths[0][i]);
        plan.Boundary.push_back({float(p.X),float(p.Z)});
    }
    auto& p=plan.Boundary;
    site.width=p[1].X-p[0].X;
    site.depth=p[1].Z-p[2].Z;
    const auto window=[](float offset,float w){return WallOpening{OpeningKind::Window,offset,w,.52f,1.98f};};
    plan.Walls={{p[0],p[1],.22f,{window(.48f,2.35f),{OpeningKind::Door,3.8f,1.2f,0,2.53f},window(5.97f,2.35f)}},
                {p[1],p[2],.22f,{window(.44f,1.76f),window(3,1.76f)}},
                {p[2],p[3],.22f,{window(.76f,2.85f),window(5.19f,2.85f)}},
                {p[3],p[0],.22f,{window(.44f,1.76f),window(3,1.76f)}}};
    plan.Elevation=.35f;
    plan.SlabThickness=.3f;
    PlanMaterials materials{Finish(Stone),Finish(Stone),Finish(Timber),Finish(Glass,.18f,.35f)};
    site.lower=AddFloorPlan(scene,plan,materials);
    Detail(scene,plan,site.lower,false);
    plan.Elevation=3.65f;
    site.upper=AddFloorPlan(scene,plan,materials);
    Detail(scene,plan,site.upper,true);
    site.Apply(scene,{});
    return site;
}
} // namespace site
