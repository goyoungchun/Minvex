#pragma once
#include "Studio.h"
#include "../SdkConsumer/LabData.h"
#ifdef MINVEX_PROFILE_LAB
#include "platform/FrameProfiling.h"
#endif

namespace lab {
using namespace lv;
using studio::Color;
inline constexpr Color Ink{.025f,.045f,.073f,1},White{.86f,.89f,.82f,1},Teal{.025f,.64f,.54f,1},
    Saffron{1,.42f,.04f,1},Blue{.033f,.27f,.61f,1},Coral{.95f,.095f,.043f,1};
inline ModelHandle Solid(MeshData mesh,Color tint,bool unlit=false) {
    MaterialAsset m;
    m.BaseColor=tint;
    m.Unlit=unlit;
    m.Shading=ShadingModel::Pbr;
    m.MetallicFactor=.04f;
    m.RoughnessFactor=.54f;
    return MakeGeometryModel(std::move(mesh),m);
}
inline ObjectId Car(Scene& scene,Color paint) {
    studio::Parts body;
    body.Box({0,.5f,0},{3.14f,.65f,1.55f},paint,.17f,.2f);
    body.Box({-.13f,.98f,0},{1.92f,.57f,1.35f},Ink,.15f,.32f);
    body.Box({-.15f,1.27f,0},{1.5f,.12f,1.23f},paint,.05f);
    for (float side:{-1.f,1.f}) {
        body.Box({1.56f,.55f,side*.46f},{.045f,.17f,.38f},White,.02f);
        body.Box({-1.56f,.58f,side*.48f},{.045f,.16f,.42f},Coral,.02f);
        for (float x:{-.96f,.96f}) {
            auto q=studio::Rotate({1,0,0},studio::Pi*.5f);
            body.Cylinder({x,.32f,side*.736f},.32f,.183f,Ink,0,.75f,q,.024f);
            body.Cylinder({x,.32f,side*.835f},.18f,.024f,White,.55f,.31f,q);
        }
    }
    body.BatchColors();
    return body.Add(scene,"Car");
}

inline constexpr Color Lake{.03f,.42f,.86f,1},Plum{.63f,.14f,.63f,1};
inline ObjectId Shuttle(Scene& scene,Color paint) {
    // Open passenger bay so both seats remain visible from above.
    studio::Parts bus;
    bus.Box({0,.37f,0},{4.28f,.43f,1.86f},paint,.14f,.18f);
    bus.Box({0,.595f,0},{3.81f,.075f,1.71f},Ink,.035f);
    bus.Box({1.63f,.95f,0},{.95f,1.12f,1.82f},paint,.15f);
    bus.Box({1.58f,1.76f,0},{.89f,.91f,1.67f},Ink,.11f,.2f);
    bus.Box({1.56f,2.25f,0},{1.16f,.14f,1.94f},White,.06f);
    bus.Box({-1.85f,1.1f,0},{.48f,1.14f,1.79f},paint,.075f);
    bus.Box({-.24f,1.03f,-.86f},{3.12f,.85f,.11f},paint,.045f);
    bus.Box({-.24f,1.49f,-.86f},{3.16f,.085f,.13f},White,.028f);
    for (float side:{-1.f,1.f}) {
        bus.Box({2.108f,.84f,side*.61f},{.05f,.18f,.39f},White,.024f);
        bus.Box({-2.1f,.44f,side*.56f},{.08f,.16f,.33f},Coral,.03f);
        bus.Box({side*.71f,.82f,-.13f},{.61f,.39f,.64f},Blue,.056f);
        bus.Box({side*.71f,1.21f,-.48f},{.64f,.69f,.11f},White,.04f);
        bus.Box({side*.71f,.31f,.99f},{.88f,.12f,.28f},White,.035f);
        for (float x:{-1.48f,1.48f}) {
            auto q=studio::Rotate({1,0,0},studio::Pi*.5f);
            bus.Cylinder({x,.35f,side*.86f},.36f,.21f,Ink,0,.72f,q,.025f);
            bus.Cylinder({x,.35f,side*.975f},.22f,.025f,White,.5f,.32f,q);
        }
    }
    bus.BatchColors();
    return bus.Add(scene,"City shuttle");
}

inline void Station(studio::Parts& site,int route,float along,Color line) {
    auto box=[&](float x,float y,float z,float w,float h,float d,Color c) {
        const Vec3 p=route?Vec3{-z,y,x}:Vec3{x,y,z};
        site.Box(p,route?Vec3{d,h,w}:Vec3{w,h,d},c,.02f);
    };
    box(along,.121f,2.88f,4.92f,.025f,.43f,line);
    for (int i=-4;i<=4;++i) box(along+.5f*i,.14f,2.88f,.16f,.015f,.25f,White);
    for (auto sign:{-1.f,1.f}) box(along+1.72f*sign,1.26f,5.37f,.11f,2.34f,.11f,Ink);
    box(along,2.47f,5.56f,3.8f,.19f,.67f,line);
    box(along,2.36f,5.56f,3.92f,.09f,.73f,White);
    box(along,.62f,5.39f,2.95f,.16f,.52f,Ink);
    box(along,1.34f,5.43f,3.46f,.9f,.12f,line);
    for (int j=0;j<3;++j) box(along-1.23f+.56f*j,2.58f,5.56f,.34f,.04f,.4f,White);
}

struct Junction {
    Transit transit;
    // Keep the discrete stop, lights and counts fixed until the next 100 ms tick.
    // The simulation can be one tick ahead for rendering between samples.
    unsigned tick=0,aboard=0,arrived=0;
    bool motor=false;
    std::array<Vec3,4> vehicles{};
    std::array<bool,4> riding{};
    std::vector<ObjectId> cars,walkers,feet;
    std::array<ObjectId,6> lamps{},stops{};
    std::array<Vec3,8> last{};
    std::array<float,8> yaw{},stride{};
    ModelHandle green=Solid(MakeSphere(.285f,16,6),{.01f,1,.32f,1},true);
    ModelHandle red=Solid(MakeSphere(.285f,16,6),{1,.04f,.012f,1},true);
    static constexpr std::array<Vec3,6> poles{{{-5.7f,0,2.98f},{-2.96f,0,-5.67f},
        {5.7f,0,-2.96f},{2.98f,0,5.7f},{3.22f,0,-3.11f},{-3.15f,0,3.18f}}};
    explicit Junction(Scene& scene) {
        studio::Lighting(scene);
        scene.MainCamera.Position={10,37,26};
        scene.MainCamera.Target={0,-5.3f,0};
        scene.MainCamera.VerticalFovRadians=.82f;
        studio::Backdrop(scene,{0,-.76f,0},55);
        studio::Parts site;
        site.Box({0,-.44f,0},{30,.62f,30},Ink,.16f,.25f);
        site.Box({0,-.08f,0},{29.9f,.14f,29.9f},{.075f,.097f,.128f,1},.05f);
        const auto crown=Solid(MakeSphere(1,12,4),{.068f,.37f,.226f,1});
        for (float sx:{-1.f,1.f}) for (float sz:{-1.f,1.f}) {
            site.Box({sx*8.75f,0,sz*8.75f},{12.3f,.22f,12.3f},{.53f,.56f,.56f,1},.07f);
            site.Box({sx*10.f,.16f,sz*10.f},{8.22f,.14f,8.22f},{.13f,.32f,.21f,1},.06f);
            for (int i=0;i<6;++i) {
                site.Box({sx*(3.75f+2*i),.111f,sz*4.24f},{.031f,.003f,3.1f},Ink);
                site.Box({sx*4.24f,.111f,sz*(6.75f+1.5f*i)},{3.1f,.003f,.031f},Ink);
            }
            for (int i=0;i<4;++i) {
                const float x=sx*(7+i*1.97f),z=sz*(7+(i%2)*.57f);
                site.Cylinder({x,.87f,z},.14f,1.4f,{.24f,.095f,.037f,1});
                scene.AddModel(crown,{{x,2.05f,z},{},{.83f,1.21f+i*.09f,.83f}});
            }
            for (int j=0;j<2;++j) {
                const auto x=sx*(8.28f+3.74f*j),z=sz*11.6f;
                const float h=sx*sz>0 ? 2.15f+j*1.18f : 1.62f+j*.83f;
                site.Box({x,.22f+h*.5f,z},{3.24f,h,4.22f},White,.085f);
                site.Box({x,.33f+h,z},{3.39f,.19f,4.37f},Ink,.04f);
                site.Box({x,.48f+h,z},{2.71f,.15f,3.55f},Blue,.02f,.4f);
                for (int k=-2;k<=2;++k) {
                    site.Box({x+k*.56f,.9f,z-sz*2.12f},{.42f,1.09f,.07f},Ink,.023f);
                    site.Box({x,.56f+h,z+k*.7f},{2.71f,.016f,.018f},White);
                }
            }
        }
        for (float sign:{-1.f,1.f}) {
            for (int i=0;i<8;++i) {
                float t=sign*(3.4f+1.5f*i);
                site.Box({sign*2.25f,.002f,t},{.08f,.014f,1.11f},White);
                site.Box({t,.002f,sign*2.25f},{1.11f,.014f,.08f},White);
            }
            for (int j=0;j<=2;++j) {
                site.Box({sign*(2.5f+1.65f*j),.013f,0},{.92f,.015f,.085f},White);
                site.Box({0,.013f,sign*(2.5f+1.65f*j)},{.085f,.015f,.92f},White);
            }
            for (int j=0;j<5;++j) {
                site.Box({sign*(8.1f+1.42f*j),.009f,0},{.79f,.019f,.075f},White);
                site.Box({0,.009f,sign*(8.1f+1.42f*j)},{.075f,.019f,.79f},White);
            }
        }
        for (int i=-4;i<=4;++i) {
            site.Box({4.4f,.026f,i*.53f},{1.71f,.014f,.29f},White);
            site.Box({i*.53f,.026f,4.4f},{.29f,.014f,1.71f},White);
        }
        // Each marked lane has its own stop line, not a stripe across the opposing lane.
        for (float s:{-1.f,1.f}) {
            site.Box({s*5.18f,.01f,-s*1.25f},{.105f,.016f,2.09f},White);
            site.Box({s*1.25f,.01f,s*5.18f},{2.09f,.016f,.105f},White);
            Station(site,0,s*9,Saffron);
            Station(site,1,s*9,Lake);
        }
        for (int j=0;j<13;++j) {
            const float p=-7.5f+j*.87f;
            if (p<-2.8f || p>2.8f) site.Cylinder({p,.123f,4.4f},.087f,.02f,Plum);
            site.Cylinder({4.4f,.123f,3.19f+j*.81f},.087f,.02f,Teal);
        }
        for (std::size_t i=0;i<poles.size();++i) {
            auto p=poles[i];
            const float h=i>=4?1.76f:2.52f;
            site.Cylinder({p.X,h*.5f,p.Z},.08f,h,Ink,.38f);
            site.Box({p.X,h,p.Z},{.69f,.78f,.66f},Ink,.07f);
            lamps[i]=scene.AddModel(green);
            stops[i]=scene.AddModel(red);
        }
        site.BatchColors();
        district=site.Add(scene,"District");
        cars={Shuttle(scene,Saffron),Shuttle(scene,Lake),Car(scene,White),Car(scene,Coral)};
        const auto head=Solid(MakeSphere(.196f,12,4),{.84f,.53f,.33f,1});
        const auto legs=Solid(MakeCapsule(.098f,.72f,10,3),Ink);
        const auto hair=Solid(MakeSphere(.199f,12,4),{.082f,.037f,.018f,1});
        for (auto color:{Saffron,Lake,Teal,Plum}) {
            const auto coat=Solid(MakeCapsule(.232f,.79f,12,4),color);
            for (int i=0;i<2;++i) {
                auto walker=scene.CreateObject("Commuter");
                walkers.push_back(walker);
                scene.AddModel(head,{{0,1.42f,0}},walker);
                scene.AddModel(hair,{{-.032f,1.525f,0},{},{1,.7f,1}},walker);
                scene.AddModel(coat,{{0,.92f,0}},walker);
                for (float side:{-1.f,1.f}) {
                    feet.push_back(scene.AddModel(legs,{},walker));
                    scene.AddModel(coat,{{0,.9f,side*.242f},{},{.3f,.75f,.3f}},walker);
                }
            }
        }
        Update(scene);
    }
    ObjectId district=NoObject;
    void Update(Scene& scene,double fraction=1.) {
#ifdef MINVEX_PROFILE_LAB
        lv::detail::ProfileScope update(lv::detail::FramePhase::SceneUpdate);
#endif
        using Stage=Transit::Stage;
        const bool commit=fraction>=1.;
        auto between=[&](Vec3 a,Vec3 b) {
            return commit?b:Vec3{std::lerp(a.X,b.X,float(fraction)),0,std::lerp(a.Z,b.Z,float(fraction))};
        };
        for (std::size_t i=0;i<cars.size();++i) {
            const auto p=between(vehicles[i],transit.Roads.Vehicles()[i].Position);
            if (commit) vehicles[i]=p;
            scene.SetTransform(cars[i],{p,studio::Rotate({0,1,0},-float(i)*studio::Pi*.5f)});
        }
        for (std::size_t i=0;i<walkers.size();++i) {
            auto& g=transit.Groups[i/2];
            auto p=between(last[i],g.Positions[i%2]);
            if (commit) riding[i/2]=g.Mode==Stage::Riding;
            const bool seated=riding[i/2];
            const auto dx=p.X-last[i].X,dz=p.Z-last[i].Z;
            auto moved=std::hypot(dx,dz);
            float facing=yaw[i],phase=stride[i];
            if (!transit.Tick) {
                facing=i<2?0:i<4?-studio::Pi*.5f:studio::Pi;
                phase=0;
                moved=0;
            } else if (seated) facing=i<2?-studio::Pi*.5f:studio::Pi;
            else if (moved>.001f) {
                facing=std::atan2(-dz,dx);
                phase+=moved*5.4f;
            }
            if (commit) { last[i]=p; yaw[i]=facing; stride[i]=phase; }
            const auto across=i<2 || (i>=4 && i<6)?std::abs(p.Z):std::abs(p.X);
            p.Y=across>=2.6f?.113f:.028f;
            if (i<4 && across<2.6f) p.Y=.11f+.47f*std::clamp((2.6f-across)/1.35f,0.f,1.f);
            scene.SetTransform(walkers[i],{p,studio::Rotate({0,1,0},facing)});
            for (int j=0;j<2;++j) {
                const auto side=j?1.f:-1.f;
                const float angle=seated?1.14f:moved<.001f?0:side*.38f*std::sin(phase);
                scene.SetTransform(feet[2*i+j],{{.33f*std::sin(angle),seated?.48f:.36f,side*.11f},
                                                studio::Rotate({0,0,1},angle)});
            }
        }
        if (!commit) return;
        tick=transit.Tick;
        aboard=transit.Count(Stage::Riding);
        arrived=transit.Count(Stage::Done);
        motor=transit.Departed && !transit.Roads.Vehicles()[0].ArrivalTick;
        for (unsigned i=0;i<poles.size();++i) {
            const auto p=poles[i];
            bool go=i<4?transit.Go(i%2):transit.WalkLight(int(i)-2);
            const float h=i>=4?1.76f:2.52f;
            scene.SetTransform(lamps[i],{{p.X,h+(go?.38f:0.f),p.Z}});
            scene.SetTransform(stops[i],{{p.X,h+(go?0.f:.38f),p.Z}});
        }
    }
    void StepTransit() {
        if (tick!=transit.Tick) return;
#ifdef MINVEX_PROFILE_LAB
        lv::detail::ProfileScope simulation(lv::detail::FramePhase::Simulation);
#endif
        transit.Step();
    }
    void Step(Scene& scene) {
        StepTransit();
        Update(scene);
    }
    double elapsed=0;
    void Advance(Scene& scene,double seconds) {
        elapsed+=seconds;
        while (elapsed>=.1-1e-10) {
            if (tick==Transit::EndTick) { transit=Transit{}; Update(scene); }
            else Step(scene);
            elapsed=std::max(0.,elapsed-.1);
        }
        if (elapsed>1e-10 && tick<Transit::EndTick) {
            StepTransit();
            Update(scene,elapsed/.1);
        }
    }
    void Reset(Scene& scene) { elapsed=0; transit=Transit{}; Update(scene); }
};

struct Thermal {
    ObjectId solid,display;
    ModelHandle body[2],plot[2];
    double center=0,boundaryError=0;
    std::size_t count=0,pixels=0;
    const ColorScale palette{300,400,{.014f,.032f,.119f,1},{.021f,.725f,.72f,1},{1,.19f,.025f,1}};
    static FieldFrame Heat() {
        FieldFrame frame;
        frame.Width=frame.Height=frame.Depth=65;
        frame.Origin={-3.2f,-3.2f,-3.2f};
        frame.Spacing={.1f,.1f,.1f};
        for (int z=-32;z<=32;++z) for (int y=-32;y<=32;++y) for (int x=-32;x<=32;++x) {
            const auto sq=[](double v){return v*v;};
            const auto hot=std::exp(-sq((x-.55*y)/12)-sq(y/19.)-sq(z/13.));
            const auto side=std::exp(-sq((x+16)/8.)-sq((y-11)/10.)-sq((z-8)/10.));
            const auto lobe=std::exp(-sq((x-16)/9.)-sq((y+11)/9.)-sq((z+10)/12.));
            frame.Values.push_back(float(300+100*std::max({hot,side*.84,lobe*.94})));
        }
        return frame;
    }
    ModelHandle Panel(const ImageAsset& image) const {
        const float pitch=6.f/image.Width;
        std::vector<double> samples(std::size_t(image.Width)*image.Height);
        auto quad=MakeHeatmap(samples,unsigned(image.Width),{},pitch,pitch);
        for (int y=0;y<image.Height;++y) for (int x=0;x<image.Width;++x) {
            const auto src=4*((image.Height-1-y)*image.Width+x);
            Color color=palette.Low;
            for (int k=0;k<3;++k) color[k]=std::lerp(color[k],image.Rgba[src+k]/255.f,image.Rgba[src+3]/255.f);
            for (int j=0;j<4;++j) quad.Vertices[4*(x+y*image.Width)+j].Color=color;
        }
        return Solid(std::move(quad),{1,1,1,1},true);
    }
    explicit Thermal(Scene& scene) {
        studio::Lighting(scene);
        scene.MainCamera.Position={1.8f,6.75f,18};
        scene.MainCamera.Target={0,3.52f,0};
        scene.MainCamera.VerticalFovRadians=.545f;
        studio::Backdrop(scene,{0,-.28f,0},38);
        auto original=Heat();
        auto frame=Diffuse(original,.01,.12);
        const auto grid=frame.Grid();
        count=grid.Values.size();
        center=grid.Values[count/2];
        for (std::size_t i=0;i<count;++i) {
            const auto edge=[](std::size_t n){return n%65==0 || n%65==64;};
            if (edge(i) || edge(i/65) || edge(i/4225))
                boundaryError=std::max(boundaryError,std::abs(double(grid.Values[i])-original.Values[i]));
        }
        auto projection=RenderVolume(grid,VolumeAxis::Z,.48,palette);
        auto slice=SliceVolume(grid,VolumeAxis::Z,32,palette);
        pixels=slice.Image.Rgba.size()/4;
        plot[0]=Panel(projection.Image);
        plot[1]=Panel(slice.Image);
        for (int cut=0;cut<=1;++cut) {
            if (cut) std::fill(frame.Values.begin()+65*65*33,frame.Values.end(),300.f);
            auto surface=MakeVoxelSurface(grid,325);
            if (!surface) throw std::runtime_error("Expected a temperature isoset.");
            for (auto& vertex:surface->Vertices) {
                auto coord=[&](int i){return std::clamp(int(std::round((vertex.Position[i]-.05f*vertex.Normal[i])*10))+32,0,64);};
                auto v=grid.Values[coord(0)+65*(coord(1)+65*coord(2))];
                vertex.Color=MapColor(v,palette);
            }
            body[cut]=Solid(std::move(*surface),{1,1,1,1});
        }
        studio::Parts console;
        console.Cylinder({-3.74f,0,0},3.44f,.39f,Ink,.53f,.38f,{},.065f);
        console.Cylinder({-3.74f,.22f,0},3.17f,.12f,Teal,.26f,.48f,{},.026f,3.11f);
        for (int i=0;i<48;++i) {
            const float t=2*studio::Pi*i/48;
            console.Box({-3.74f+2.94f*std::sin(t),.22f,2.94f*std::cos(t)},
                        {.025f,.05f,i%4?.091f:.22f},White,0,0,.4f,studio::Rotate({0,1,0},t));
        }
        console.Box({3.41f,3.65f,-.21f},{6.45f,6.73f,.37f},Ink,.12f,.32f);
        console.Box({3.41f,.08f,-.21f},{5.5f,.45f,1.68f},Ink,.08f,.33f);
        for (int i=0;i<=10;++i)
            console.Box({.41f+.6f*i,.77f,.009f},{.019f,.079f,.021f},White);
        console.Add(scene,"Temperature scale");
        std::array<double,65> legend{};
        for (int i=0;i<65;++i) legend[i]=300+100.*i/64;
        scene.AddModel(Solid(MakeHeatmap(legend,65,palette,6.f/65,.145f),{1,1,1,1},true),{{.41f,.55f,0}});
        solid=scene.AddModel(body[0],{{-3.74f,3.44f,0},studio::Rotate({0,1,0},-.48f)});
        display=scene.AddModel(plot[0],{{.41f,.86f,0}});
    }
    void Section(Scene& scene,bool cut) const {
        scene.SetModel(solid,body[cut]);
        scene.SetModel(display,plot[cut]);
    }
};
} // namespace lab
