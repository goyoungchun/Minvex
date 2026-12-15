#pragma once
#include "TransitStreet.h"
#include "StopVehicle.h"
#ifdef MINVEX_PROFILE_LAB
#include "platform/FrameProfiling.h"
#endif

namespace lab {
inline ObjectId Car(Scene& scene,Color paint) {
    studio::Parts body;
    // Each paint is shared by a whole fleet. A common finish keeps the
    // complete car in one instanced draw, including trim and wheels.
    body.Box({0,.5f,0},{3.14f,.65f,1.55f},paint,.17f);
    body.Box({-.13f,.98f,0},{1.92f,.57f,1.35f},Ink,.15f);
    body.Box({-.15f,1.27f,0},{1.5f,.12f,1.23f},paint,.05f);
    for (float side:{-1.f,1.f}) {
        body.Box({1.56f,.55f,side*.46f},{.045f,.17f,.38f},White);
        body.Box({-1.56f,.58f,side*.48f},{.045f,.16f,.42f},Coral);
        for (float x:{-.96f,.96f}) {
            auto q=studio::Rotate({1,0,0},studio::Pi*.5f);
            body.Cylinder({x,.32f,side*.736f},.32f,.183f,Ink,0,.45f,q,.024f);
            body.Cylinder({x,.32f,side*.835f},.18f,.024f,White,0,.45f,q);
        }
    }
    body.BatchColors();
    return body.Add(scene,"Car");
}

inline ObjectId Shuttle(Scene& scene,Color paint,int route,bool detailed=false) {
    // Full roof perimeter and a glazed observation panel above the seats.
    studio::Parts bus;
    if (detailed) coach::Body(bus,paint);
    else bus.Box({0,.37f,0},{4.28f,.43f,1.86f},paint,.14f);
    bus.Box({0,.595f,0},{3.81f,.075f,1.71f},Ink,.035f);
    bus.Box({1.65f,.87f,0},{.9f,.96f,1.82f},paint,.105f);
    bus.Box({1.66f,1.69f,0},{.85f,1.12f,1.75f},Ink,.08f,detailed?.18f:.2f,detailed?.24f:.45f);
    bus.Box({2.082f,1.6f,0},{.06f,.89f,1.55f},street::Glass,.023f);
    bus.Box({2.105f,.64f,0},{.036f,.23f,1.096f},Ink);
    bus.Box({1.62f,2.42f,0},{1.02f,.16f,1.88f},paint,.074f);
    bus.Box({-1.86f,2.42f,0},{.53f,.16f,1.88f},paint,.074f);
    if (!detailed) {
        bus.Box({-1.9f,.82f,0},{.409f,.73f,1.79f},paint,.067f);
        bus.Box({-2.098f,.66f,0},{.04f,.142f,.46f},White);
    }
    bus.Box({-.24f,.86f,-.86f},{3.12f,.68f,.11f},paint);
    bus.Box({0,1.45f,.856f},{.326f,1.82f,.088f},Ink);
    bus.Box({0,1.08f,.906f},{.27f,1.11f,.05f},paint);
    for (float side:{-1.f,1.f}) {
        bus.Box({-.25f,2.42f,.857f*side},{2.81f,.16f,.17f},paint);
        bus.Box({0,2.28f,side*.881f},{4.14f,.15f,.088f},paint);
        bus.Box({-2.f,1.74f,side*.831f},{.19f,1.32f,.16f},paint);
        bus.Box({side*1.39f,1.45f,.854f},{.35f,1.85f,.119f},paint);
        bus.Box({side*1.36f,1.72f,-.847f},{.093f,1.07f,.116f},White);
        bus.Box({2.108f,.84f,side*.61f},{.05f,.18f,.39f},White,.024f);
        if (!detailed) {
            bus.Box({side*2.099f,2.186f,0},{.073f,.361f,1.61f},Ink);
            // High contrast LED-style route boards on both ends.
            const auto digit=[&](float u,float v,float w,float h) {
                bus.Box({side*2.145f,2.187f+v,-side*u},{.023f,h,w},street::Yellow);
            };
            for (float offset:{-.071f,.071f}) digit(route?offset:0,offset,.041f,.124f);
            if (route) for (float dy:{-.114f,0.f,.114f}) digit(0,dy,.16f,.032f);
            for (float u:{-.58f,.58f}) digit(u,0,.52f,.033f);
            bus.Box({-2.1f,.83f,side*.696f},{.06f,.26f,.175f},Coral,.021f);
            bus.Box({-2.1f,1.035f,side*.696f},{.06f,.104f,.175f},street::Yellow);
        }
        bus.Box({side*.71f,.82f,-.13f},{.61f,.39f,.64f},Blue,.056f);
        bus.Box({side*.71f,1.21f,-.48f},{.64f,.69f,.11f},White,.04f);
        bus.Box({side*.71f,.31f,.99f},{.88f,.12f,.28f},White,.035f);
        if (!detailed) for (float x:{-1.48f,1.48f}) {
            auto q=studio::Rotate({1,0,0},studio::Pi*.5f);
            bus.Cylinder({x,.35f,side*.86f},.36f,.21f,Ink,0,.45f,q,.025f);
            bus.Cylinder({x,.35f,side*.975f},.22f,.025f,White,0,.45f,q);
        }
    }
    bus.Box({0,1.74f,-.845f},{.064f,1.05f,.1f},White);
    if (!detailed) bus.Box({-.2f,2.443f,0},{.088f,.061f,1.68f},White);
    bus.BatchColors();
    const auto id=bus.Add(scene,"City shuttle");
    if (detailed) scene.AddModel(coach::Destination(route),{},id);
    return id;
}

struct Doors {
    std::array<ObjectId,4> panels{};
    static constexpr float Travel=.92f;
    void Install(Scene& scene,const std::vector<ObjectId>& cars,bool detailed=false) {
        MaterialAsset tint;
        tint.BaseColor={.08f,.31f,.4f,.24f};
        tint.Shading=ShadingModel::Pbr;
        tint.RoughnessFactor=.21f;
        tint.MetallicFactor=.05f;
        tint.AlphaBlend=true;
        if (detailed) {
            tint.BaseColor={.045f,.117f,.155f,.38f};
            tint.RoughnessFactor=.085f;
        }
        const auto glass=MakeGeometryModel(MakeBox({1,1,1}),tint);
        studio::Parts frame;
        for (float s:{-1.f,1.f}) {
            frame.Box({s*.482f,1.42f,0},{.05f,1.78f,.057f},Ink);
            frame.Box({0,1.42f+.861f*s,0},{1,.06f,.061f},Ink);
        }
        frame.Box({0,.743f,0},{.97f,.31f,.055f},White);
        frame.Box({0,1.16f,0},{.97f,.045f,.058f},Ink);
        if (detailed) coach::DoorTrim(frame);
        frame.BatchColors();
        for (int route=0;route<2;++route) {
            const auto bus=cars[route];
            scene.AddModel(glass,{{-2.046f,1.59f,0},{},{.032f,.96f,1.65f}},bus);
            scene.AddModel(glass,{{-.23f,1.67f,-.853f},{},{3.46f,1.07f,.031f}},bus);
            scene.AddModel(glass,{{-.23f,2.409f,0},{},{2.81f,.035f,1.58f}},bus);
            for (int i=2*route;i<2*route+2;++i) {
                panels[i]=i?scene.AddModel(scene.GetObject(panels[0]).Model,{},bus):
                            frame.Add(scene,"Passenger door",bus);
                scene.AddModel(glass,{{0,1.581f,0},{},{.93f,1.39f,.03f}},panels[i]);
            }
        }
    }
    void Update(Scene& scene,const Transit& t,double fraction) const {
        const auto now=t.Tick+fraction-1;
        for (int i=0;i<2;++i) {
            // Open before the first step onto the platform. Close only after
            // both people have cleared the doorway, before the traffic step.
            const auto arrival=t.Roads.Vehicles()[i].ArrivalTick;
            const auto atStop=arrival?double(t.Roads.Tick()-arrival)+fraction-1:now-15;
            // The departure tick already interpolates toward the next stop.
            // Finish closing at tick 34, then lock both leaves in transit.
            const double open=arrival ? std::min(atStop/3.,(19-atStop)/4.) :
                              t.Departed ? 0. : std::min(atStop/5.,(19-atStop)/4.);
            const float slide=Travel*float(std::clamp(open,0.,1.));
            for (int j=0;j<2;++j)
                scene.SetTransform(panels[i*2+j],{{(j?1.f:-1.f)*(.71f+slide),0,.968f}});
        }
    }
};

// In the lightweight appearance the upper body is rigid and only the legs
// animate. Detailed passengers also have sleeves, knees and planted shoes.
inline ModelHandle Commuter(Color coat,int style,bool detailed=false) {
    constexpr Color skin[]={{.84f,.53f,.33f,1},{.56f,.278f,.143f,1},
                            {.92f,.61f,.38f,1},{.41f,.19f,.105f,1}};
    constexpr Color hair[]={{.082f,.037f,.018f,1},{.025f,.019f,.016f,1},
                            {.26f,.103f,.039f,1},{.031f,.021f,.032f,1}};
    if (detailed) return coach::Passenger(coat,skin[style],hair[style],style);
    MeshData body;
    auto part=[&](MeshData mesh,Vec3 p,Color color) {
        const auto start=std::uint32_t(body.Vertices.size());
        for (auto v:mesh.Vertices) {
            v.Position[0]+=p.X; v.Position[1]+=p.Y; v.Position[2]+=p.Z;
            v.Color=color;
            body.Vertices.push_back(v);
        }
        for (auto i:mesh.Indices) body.Indices.push_back(i+start);
    };
    part(MakeCapsule(.215f,.74f,12,4),{0,.919f,0},coat);
    part(MakeSphere(.183f,12,4),{0,1.426f,0},skin[style]);
    part(MakeSphere(.184f,12,4),{-.029f,1.502f,0},hair[style]);
    part(MakeBox({.119f,.423f,.314f}),{-.211f,.953f,0},Ink);
    for (float side:{-1.f,1.f}) {
        part(MakeCapsule(.069f,.492f,8,3),{0,.948f,side*.221f},coat);
        part(MakeSphere(.073f,8,3),{.024f,.699f,side*.221f},skin[style]);
        part(MakeSphere(.018f,6,2),{.168f,1.418f,side*.063f},Ink);
    }
    return Solid(std::move(body),{1,1,1,1});
}

struct Junction {
    Transit transit;
    StopLook look=StopLook::A;
    std::string lookError;
    ObjectId surfaces=NoObject;
    // Keep the discrete stop, lights and counts fixed until the next 100 ms tick.
    // The simulation can be one tick ahead for rendering between samples.
    unsigned tick=0,aboard=0,arrived=0;
    bool motor=false;
    std::array<Vec3,4> vehicles{};
    std::array<float,2> headings{};
    Doors doors;
    std::array<bool,4> riding{};
    std::vector<ObjectId> cars,walkers,feet;
    std::array<coach::Gait,8> gait{};
    street::Signals signals;
    std::array<Vec3,8> last{};
    std::array<float,8> yaw{},stride{};
    std::array<ObjectId,Boulevards::Vehicles> express{};
    std::array<Vec3,Boulevards::Vehicles> positions{};
    struct Local {
        ObjectId body,legs[2];
        coach::Gait gait;
        Vec3 last{};
        float distance=0,heading=0;
    };
    std::array<Local,Transit::Locals> locals{};
    ObjectId backdrop=NoObject,skyline=NoObject;
    enum class View { Transfer, Curb, District };
    View view=View::Transfer;
    bool autoFrame=true;
    // Rise over the rooftops as the routes split, then ease back down
    // for the two drop-offs. The curb and district cameras stay fixed.
    static void FrameRoutes(Camera& camera,double sceneTick) {
        const auto t=float(std::clamp(std::min((sceneTick-55)/65,(390-sceneTick)/80),0.,1.));
        const float wide=t*t*(3-2*t);
        camera.Position={13*(1-wide),21+82*wide,24-17*wide};
        camera.Target={0,1,0};
        camera.VerticalFovRadians=.83f;
    }
    void SetView(Scene& scene,View selected) {
        view=selected;
        autoFrame=true;
        auto& camera=scene.MainCamera;
        camera.Projection=CameraProjection::Perspective;
        scene.SetVisible(backdrop,selected!=View::Curb);
        if (skyline!=NoObject) scene.SetVisible(skyline,selected==View::Curb);
        if (selected==View::Curb) {
            AtmosphereSky sky;
            sky.MoonVisible=false;
            sky.Clouds.Coverage=.23f;
            sky.Clouds.Mode=CloudRenderMode::Skybox;
            sky.Clouds.Animate=false;
            sky.Clouds.ShadowStrength=0;
            if (look==StopLook::D) {
                sky.Haze=.16f;
                sky.Exposure=1.14f;
                sky.ReflectionIntensity=1.28f;
            }
            scene.SetAtmosphereSky(sky);
        } else scene.SetAtmosphereSky(std::nullopt);
        switch (view) {
        case View::Transfer:
            FrameRoutes(camera,tick+elapsed*10);
            break;
        case View::Curb:
            camera.Position={-17.3f,4.22f,5.02f};
            camera.Target={-5.2f,1.24f,.51f};
            camera.VerticalFovRadians=.73f;
            break;
        case View::District:
            camera.Position={33,158,102};
            camera.Target={0,0,0};
            camera.VerticalFovRadians=.79f;
            break;
        }
    }
    explicit Junction(Scene& scene,StopLook requested=StopLook::A,
                      const std::filesystem::path& pack=DefaultStopPack()) {
        ModelHandle surfaceModel;
        if (requested!=StopLook::A) {
            try {
                surfaceModel=CheckStopPack(pack);
                look=requested;
            } catch (const std::exception& e) {
                lookError=e.what();
            }
        }
        studio::Lighting(scene);
        scene.RectLights.clear();
        scene.Sun={{.48f,-1,-.55f},{1,.935f,.8f},3.07f,.055f};
        scene.SetEnvironmentLighting({.Intensity=.48f,.Studio=true});
        if (look==StopLook::D) {
            // Late afternoon from the camera's left. AtmosphereSky supplies
            // specular reflections at the curb, Studio supplies diffuse fill.
            scene.Sun={{.69f,-.87f,.39f},{1,.86f,.68f},4.1f,.033f};
            scene.SetEnvironmentLighting({.Intensity=.55f,.Studio=true});
            scene.Ambient={{.55f,.73f,1},.06f};
        }
        studio::Backdrop(scene,{0,-.91f,0},112);
        backdrop=scene.ObjectIds().back();
        SetView(scene,View::Transfer);
        district=street::Streets(scene,look);
        signals.Build(scene,look);
        scene.SetUserKey(signals.platforms,"street.platforms");
        const bool detailed=look>=StopLook::C;
        cars={Shuttle(scene,Saffron,0,detailed),Shuttle(scene,Lake,1,detailed),Car(scene,White),Car(scene,Coral)};
        doors.Install(scene,cars,detailed);
        for (int route=0;route<2;++route) {
            const auto key="shuttle."+std::to_string(route+1);
            scene.SetUserKey(cars[route],key);
            for (int j=0;j<2;++j) {
                const auto side=j?".right":".left";
                scene.SetUserKey(doors.panels[2*route+j],key+".door"+side);
                const auto seat=scene.CreateObject("Seat anchor",cars[route]);
                scene.SetTransform(seat,{{j?.71f:-.71f,.58f,0}});
                scene.SetUserKey(seat,key+".seat"+side);
            }
        }
        const auto taxi=Car(scene,street::Yellow),van=Car(scene,Blue);
        // Reuse four immutable paints, including the two downtown cars.
        const std::array<ObjectId,4> paint{taxi,van,cars[2],cars[3]};
        for (unsigned i=0;i<express.size();++i) {
            express[i]=i<2?paint[i]:scene.AddModel(scene.GetObject(paint[(i+i/4)%4]).Model);
        }
        std::optional<coach::Outfit> outfit;
        ModelHandle legs;
        if (detailed) outfit.emplace();
        else legs=Solid(MakeCapsule(.098f,.72f,10,3),Ink);
        const std::array coats{Commuter(Saffron,0,detailed),Commuter(Lake,1,detailed),
                              Commuter(Teal,2,detailed),Commuter(Plum,3,detailed)};
        for (std::size_t group=0;group<coats.size();++group) {
            for (int i=0;i<2;++i) {
                const auto& coat=coats[(group+(detailed && i?2:0))%coats.size()];
                const auto walker=detailed?scene.CreateObject("Commuter"):scene.AddModel(coat);
                if (detailed) {
                    auto& pose=gait[walkers.size()];
                    pose.Attach(scene,walker,coat,*outfit);
                    for (auto shoe:pose.shoes) feet.push_back(shoe);
                } else {
                    scene.SetName(walker,"Commuter");
                    for (int j=0;j<2;++j) feet.push_back(scene.AddModel(legs,{},walker));
                }
                walkers.push_back(walker);
                scene.SetUserKey(walker,"passenger."+std::to_string(walkers.size()));
            }
        }
        for (unsigned i=0;i<locals.size();++i) {
            auto& local=locals[i];
            const auto& coat=coats[i%coats.size()];
            if (detailed) {
                local.body=scene.CreateObject("Sidewalk pedestrian");
                local.gait.Attach(scene,local.body,coat,*outfit);
            } else {
                local.body=scene.AddModel(coat);
                scene.SetName(local.body,"Sidewalk pedestrian");
                for (auto& foot:local.legs) foot=scene.AddModel(legs,{},local.body);
            }
        }
        if (surfaceModel) {
            surfaces=scene.AddModel(std::move(surfaceModel));
            scene.SetUserKey(surfaces,"street.surfaces");
        }
        if (detailed) {
            skyline=street::Skyline(scene);
            scene.SetVisible(skyline,false);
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
        if (autoFrame && view==View::Transfer) FrameRoutes(scene.MainCamera,transit.Tick+fraction-1);
        std::array<Transit::Pair,2> seats;
        auto busHeadings=headings;
        for (unsigned i=0;i<cars.size();++i) {
            const auto& vehicle=transit.Roads.Vehicles()[i];
            const auto p=between(vehicles[i],vehicle.Position);
            float heading=transit.Heading(i);
            if (i<2) {
                heading=std::lerp(headings[i],heading,float(fraction));
                busHeadings[i]=heading;
                seats[i]=Transit::Seats(p,heading);
            } else if (commit && scene.GetObject(cars[i]).Visible==bool(vehicle.ArrivalTick))
                scene.SetVisible(cars[i],!vehicle.ArrivalTick);
            if (commit) vehicles[i]=p;
            scene.SetTransform(cars[i],{p,studio::Rotate({0,1,0},-heading)});
        }
        doors.Update(scene,transit,fraction);
        for (unsigned i=0;i<express.size();++i) {
            const auto& car=transit.Outer.Roads.Vehicles()[i];
            const auto p=between(positions[i],car.Position);
            if (commit) {
                positions[i]=p;
                if (scene.GetObject(express[i]).Visible==bool(car.ArrivalTick))
                    scene.SetVisible(express[i],!car.ArrivalTick);
            }
            const float dir=Boulevards::Direction(i);
            const float heading=Boulevards::Vertical(i)?-dir*studio::Pi*.5f:dir<0?studio::Pi:0;
            scene.SetTransform(express[i],{p,studio::Rotate({0,1,0},heading)});
        }
        for (unsigned i=0;i<locals.size();++i) {
            auto& local=locals[i];
            auto p=between(local.last,transit.Sidewalks.People()[i].Position);
            const auto dx=p.X-local.last.X,dz=p.Z-local.last.Z;
            const auto delta=transit.Tick?std::hypot(dx,dz):0.f;
            const auto heading=!transit.Tick?0.f:delta>.0001f?std::atan2(-dz,dx):local.heading;
            const auto distance=transit.Tick?local.distance+delta:0.f;
            if (commit) { local.last=p; local.distance=distance; local.heading=heading; }
            p.Y=.113f;
            const float size=.87f+.035f*(i%5);
            scene.SetTransform(local.body,{p,studio::Rotate({0,1,0},heading),{size,size,size}});
            if (look>=StopLook::C) {
                local.gait.Pose(scene,distance*5.4f/size,delta>=.0001f,false);
                continue;
            }
            for (int j=0;j<2;++j) {
                const float side=j?1.f:-1.f;
                const float angle=delta<.0001f?0:side*.38f*std::sin(distance*5.4f);
                scene.SetTransform(local.legs[j],{{.33f*std::sin(angle),.36f,side*.11f},
                                   studio::Rotate({0,0,1},angle)});
            }
        }
        for (std::size_t i=0;i<walkers.size();++i) {
            auto& g=transit.Groups[i/2];
            if (commit) riding[i/2]=g.Mode==Stage::Riding;
            const bool seated=riding[i/2];
            auto p=seated?seats[i/2][i%2]:between(last[i],g.Positions[i%2]);
            const auto dx=p.X-last[i].X,dz=p.Z-last[i].Z;
            auto moved=std::hypot(dx,dz);
            float facing=yaw[i],phase=stride[i];
            if (!transit.Tick) {
                facing=i<2?0:i<4?-studio::Pi*.5f:studio::Pi;
                phase=0;
                moved=0;
            } else if (seated) facing=-busHeadings[i/2]-Transit::Quarter;
            else if (moved>.001f) {
                facing=std::atan2(-dz,dx);
                phase+=moved*5.4f;
            }
            if (commit) { last[i]=p; yaw[i]=facing; stride[i]=phase; }
            // The drop-off platform is perpendicular to the boarding one.
            const bool droppedOff=i<4 && transit.Roads.Vehicles()[i/2].ArrivalTick;
            const bool horizontal=i<4?(i<2)!=droppedOff:i<6;
            const auto across=horizontal?std::abs(p.Z):std::abs(p.X);
            p.Y=across>=2.6f?.113f:.028f;
            if (seated) p.Y=.58f;
            else if (i<4 && across<2.6f) p.Y=.11f+.47f*std::clamp((2.6f-across)/1.35f,0.f,1.f);
            scene.SetTransform(walkers[i],{p,studio::Rotate({0,1,0},facing)});
            if (look>=StopLook::C) {
                gait[i].Pose(scene,phase,moved>=.001f,seated);
                continue;
            }
            for (int j=0;j<2;++j) {
                const auto side=j?1.f:-1.f;
                const float angle=seated?1.14f:moved<.001f?0:side*.38f*std::sin(phase);
                scene.SetTransform(feet[2*i+j],{{.33f*std::sin(angle),seated?.48f:.36f,side*.11f},
                                                studio::Rotate({0,0,1},angle)});
            }
        }
        if (!commit) return;
        headings=busHeadings;
        tick=transit.Tick;
        aboard=transit.Count(Stage::Riding);
        arrived=transit.Count(Stage::Done);
        motor=transit.Departed && !transit.Roads.Vehicles()[0].ArrivalTick;
        signals.Update(scene,transit);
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
            if (tick==Transit::EndTick) { transit.Reset(); Update(scene); }
            else Step(scene);
            elapsed=std::max(0.,elapsed-.1);
        }
        if (elapsed>1e-10 && tick<Transit::EndTick) {
            StepTransit();
            Update(scene,elapsed/.1);
        }
    }
    void Reset(Scene& scene) { elapsed=0; autoFrame=true; transit.Reset(); Update(scene); }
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
