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

struct Pavilion {
    lv::FloorInstance lower, upper;
    lv::ObjectId base;
    float width, depth;
    int trees=0;
    std::string credit;
    void Separate(lv::Scene& scene, float t) const {
        scene.SetTransform(upper.Root,{{0,3.65f+2.5f*t,0}});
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
        } else if (x<14 || x>=498 || y<14 || y>400 || (std::abs(x-256)<43 && y>320)) {
            if (x%24==0 || y%24==0) pixel(155,162,157);
            else pixel(190+d,192+d,177+d);
        } else pixel(65+d,121+d,92+d);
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
                framing.Box({x+sign*o.Width*.5f,y,0},{.075f,o.Height+.1f,.29f},Trim,.009f);
                framing.Box({x,y+sign*o.Height*.5f,0},{o.Width+.1f,.09f,.31f},Trim,.009f);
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
            pieces.Box({side*(.79f+i*.124f),1.5f,2.28f},{.073f,3,.16f},Timber,.008f);
    pieces.Box({0,-.16f,-.5f},{9.04f,.18f,5.47f},Trim,.025f);
    if (upper) {
        pieces.Box({0,3.12f,-.5f},{9.62f,.24f,6.0f},Trim,.043f,.4f);
        pieces.Box({0,3.27f,-.5f},{9.36f,.09f,5.78f},Stone,.025f);
        pieces.Box({0,3.33f,-.5f},{8.95f,.06f,5.36f},Trim);
        for (int x=-3;x<=3;++x) for (float z:{-1.57f,.57f}) {
            pieces.Box({1.12f*x,3.41f,z},{1.07f,.09f,1.92f},{.024f,.096f,.175f,1},.024f,.55f);
            for (int j=-2;j<=2;++j)
                pieces.Box({1.12f*x,3.46f,z+j*.33f},{1.04f,.007f,.016f},{.16f,.29f,.4f,1});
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
    pieces.Add(scene,"Architectural details",floor.Root);
}

inline Pavilion Build(lv::Scene& scene,const std::filesystem::path& file) {
    using namespace lv;
    studio::Lighting(scene);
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
    scene.AddModel(tile.Model);
    Pavilion site{};
    site.credit=tile.Attribution;
    studio::Parts base;
    base.Box({0,-.32f,0},{15.22f,.62f,15.22f},Trim,.056f,.26f);
    auto crown=MakeGeometryModel(MakeSphere(1,12,4),Finish(Leaf));
    for (std::size_t i=1;i<=6;++i) {
        if (features[i].Shape!=GeoShape::Point) throw std::invalid_argument("Missing sample tree.");
        const auto p=frame.Local(features[i].Paths[0][0]);
        float x=float(p.X),z=float(p.Z),h=1.55f+.28f*(i%3);
        base.Cylinder({x,.55f,z},.12f,1.1f,Timber);
        base.Cylinder({x,.055f,z},.61f,.11f,Trim,.26f,.43f,{},.02f,.52f);
        scene.AddModel(crown,{{x,h,z},{},{.8f,h*.64f,.8f}});
        ++site.trees;
    }
    const auto& approach=features.back().Paths.front();
    const auto start=frame.Local(approach.front()), end=frame.Local(approach.back());
    for (int i=0;i<4;++i) {
        float z=float(std::lerp(start.Z,end.Z,.34+i*.07));
        base.Box({float(start.X),.016f,z},{1.94f,.025f,.243f},Stone,.01f);
    }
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
    return site;
}
} // namespace site
