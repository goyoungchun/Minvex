#pragma once
#include "Studio.h"
#include <minvex/Measurement.h>
#include <minvex/TransformGizmo.h>

namespace rack {
inline constexpr float Pitch=1.5f;
inline constexpr int BladeWatts=800;
inline constexpr studio::Color Ink{.012f,.024f,.044f,1}, Shell{.083f,.132f,.184f,1},
    Silver{.41f,.51f,.6f,1}, Teal{.04f,.83f,.65f,1}, Gold{1,.4f,.062f,1},
    Red{1,.065f,.025f,1}, Ice{.04f,.53f,1,1};

// Dual feeds supply equal shares. Blade requests are admitted in priority
// order while both the supply and the available heat rejection permit it.
enum class Limit { None, Feed, Cooling, Undocked };
struct Dispatch {
    int feed=0, cooling=0, active=0;
    Limit limit=Limit::Undocked;
};
inline Dispatch Allocate(int bay,int requests,bool failedFeed) {
    constexpr int supply[]{4200,8400,9600}, cooling[]{6800,5600,8800};
    if (bay<0 || bay>=3) return {};
    const int power=supply[bay]/(failedFeed?2:1);
    const auto count=std::min({power/BladeWatts,cooling[bay]/BladeWatts,requests});
    const auto reason=count==requests ? Limit::None : power<cooling[bay] ? Limit::Feed : Limit::Cooling;
    return {power,cooling[bay],count,reason};
}
inline int Dock(const lv::Transform& t) {
    const auto p=t.Position;
    // No power connection until the four feet are on the deck and the
    // rear connectors and side clearances fit the selected bay.
    if (std::abs(p.Y)>.001f || std::abs(p.Z)>.075f || std::abs(p.X)>Pitch+.075f ||
        std::abs(t.Scale.X-1)>.001f || std::abs(t.Scale.Y-1)>.001f || std::abs(t.Scale.Z-1)>.001f ||
        std::hypot(t.Rotation.X,t.Rotation.Y,t.Rotation.Z)>.001f) return -1;
    const int bay=int(std::round(p.X/Pitch))+1;
    return std::abs(p.X-(bay-1)*Pitch)<=.075f ? bay : -1;
}

struct Hall {
    lv::ObjectId rack, header, deck;
    std::array<lv::ObjectId,3> pads;
    std::array<lv::ObjectId,10> blades;
    std::array<lv::ObjectId,2> fans;
    void Apply(lv::Scene& scene,int requests,bool failedFeed,float phase) const {
        const int bay=Dock(scene.GetObject(rack).LocalTransform);
        const auto state=Allocate(bay,requests,failedFeed);
        const auto signal=[&](lv::ObjectId id,studio::Color color,float strength) {
            const auto& original=scene.GetMaterial(id,0);
            if (original.BaseColor==color && original.EmissiveStrength==strength) return;
            auto m=original;
            m.BaseColor=color;
            m.EmissiveFactor={color[0],color[1],color[2]};
            m.EmissiveStrength=strength;
            scene.SetMaterial(id,0,m);
        };
        const auto color=[](Limit reason) {
            return reason==Limit::None ? Teal : reason==Limit::Cooling ? Gold : Red;
        };
        for (int i=0;i<3;++i)
            signal(pads[i],color(Allocate(i,requests,failedFeed).limit),i==bay ? 1.9f : .45f);
        signal(header,color(state.limit),1.6f);
        for (int i=0;i<10;++i) {
            const bool on=i<state.active, queued=i<requests;
            signal(blades[i],on ? Ice : queued ? color(state.limit) : Ink,on ? 1.2f : queued ? .5f : 0.f);
        }
        for (int i=0;i<2;++i)
            scene.SetTransform(fans[i],{{i?2.29f:-2.29f,.53f,-1.78f},
                                       studio::Rotate({0,0,1},i?phase:-phase)});
    }
};

inline void Infrastructure(lv::Scene& scene,Hall& hall,studio::Parts& base) {
    const studio::Color ivory{.69f,.78f,.83f,1};
    const auto across=studio::Rotate({0,0,1},studio::Pi*.5f);
    const auto forward=studio::Rotate({1,0,0},studio::Pi*.5f);
    // Cable tray, redundant busways, chilled-water headers and their drops.
    for (float x:{-2.8f,2.8f}) {
        base.Box({x,.31f,-2.23f},{.1f,3.16f,.13f},Silver,0,.52f);
        base.Box({x,1.85f,-2.16f},{.135f,.1f,1.22f},Silver,0,.52f);
    }
    for (float z:{-2.57f,-1.79f})
        base.Box({0,1.83f,z},{5.74f,.095f,.06f},Silver,0,.52f);
    for (int i=-15;i<=15;++i)
        base.Box({.18f*i,1.81f,-2.18f},{.052f,.04f,.82f},Silver,0,.52f);
    for (int i=0;i<4;++i) {
        const float z=-2.48f+.196f*i;
        const studio::Color line[]{Ice,Gold,Teal,ivory};
        base.Cylinder({0,1.93f,z},.057f,5.52f,line[i],.36f,.28f,across);
        for (float x:{-2.46f,-.86f,.86f,2.46f})
            base.Cylinder({x,1.93f,z},.078f,.085f,Silver,.52f,.45f,across);
    }
    for (int i=0;i<4;++i) {
        const auto x=(i-1.5f)*.84f;
        base.Box({x,.066f,-2.25f},{.796f,2.606f,.84f},Shell,.035f,.36f);
        base.Box({x,.045f,-1.813f},{.71f,2.43f,.051f},Ink,.02f);
        base.Box({x,1.142f,-1.778f},{.65f,.117f,.032f},i%2?Teal:Ice);
        for (int j=0;j<16;++j) {
            const float y=.963f-.131f*j;
            base.Box({x,y,-1.778f},{.63f,.104f,.04f},Shell,0,.36f);
            for (int k=0;k<6;++k)
                base.Box({x-.258f+.074f*k,y,-1.752f},{.061f,.072f,.017f},Ink);
            base.Box({x+.249f,y,-1.75f},{.083f,.03f,.014f},(j+3*i)%7?Teal:Gold);
        }
        for (float side:{-1.f,1.f})
            base.Cylinder({x+.19f*side,1.64f,-2.18f+.098f*side},.035f,.56f,side<0?Gold:Teal);
    }
    studio::Parts rotor;
    rotor.Cylinder({0,0,.055f},.106f,.08f,Silver,.52f,.3f,forward);
    for (int i=0;i<7;++i) {
        const auto angle=2*studio::Pi*i/7;
        rotor.Box({.236f*std::cos(angle),.236f*std::sin(angle),.012f},{.26f,.11f,.045f},
                  Silver,0,.52f,.3f,studio::Rotate({0,0,1},angle+.48f));
    }
    rotor.BatchColors();
    for (int i=0;i<2;++i) {
        const float x=i?2.29f:-2.29f;
        base.Box({x,.066f,-2.25f},{.982f,2.606f,.84f},ivory,.042f,.36f);
        base.Cylinder({x,.53f,-1.81f},.423f,.068f,Ink,0,.45f,forward);
        base.Cylinder({x,.53f,-1.75f},.439f,.128f,Shell,.36f,.45f,forward,.016f,.396f);
        base.Box({x,-.549f,-1.81f},{.817f,1.054f,.073f},Ink,.015f);
        for (int v=0;v<14;++v)
            base.Box({x,-1.015f+.071f*v,-1.757f},{.78f,.029f,.086f},Silver,0,.52f);
        base.Box({x,1.18f,-1.817f},{.773f,.095f,.048f},Ice);
        hall.fans[i]=i ? scene.AddModel(scene.GetObject(hall.fans[0]).Model) : rotor.Add(scene,"Cooling fan");
    }
}

inline Hall Build(lv::Scene& scene) {
    using studio::Color;
    Hall hall{};
    studio::Lighting(scene);
    scene.MainCamera.Position = {2.14f,3.5f,6.34f};
    scene.MainCamera.Target = {-.99f,-.81f,-.12f};
    scene.MainCamera.VerticalFovRadians = .95f;
    const Color ink=Ink, shell=Shell, silver=Silver;
    studio::Backdrop(scene,{0,-1.54f,0},12);
    studio::Parts base;
    base.Box({0,-1.42f,-.645f},{6.16f,.22f,4.91f},ink,.085f,.48f);
    base.Box({0,-1.29f,-.645f},{6.09f,.09f,4.84f},shell,.04f,.28f);
    for (int x=-4;x<=4;++x) for (int z=-3;z<=2;++z)
        base.Box({.657f*x,-1.241f,.757f*z-.264f},{.646f,.011f,.744f},{.16f,.22f,.28f,1});
    Infrastructure(scene,hall,base);
    studio::Parts outline;
    for (float sign : {-1.f,1.f}) {
        outline.Box({sign*.66f,-1.196f,0},{.029f,.008f,1.72f},ink);
        outline.Box({0,-1.196f,sign*.86f},{1.34f,.008f,.029f},ink);
    }
    outline.Box({0,-1.35f,1.81f},{1.28f,.058f,.017f},ink);
    for (int i=-1;i<=1;++i) {
        const float x = i*Pitch;
        base.Box({x,-1.225f,0},{1.4f,.05f,1.86f},ink,.02f,.35f);
        hall.pads[i+1]=i<0 ? outline.Add(scene,"Capacity forecast",lv::NoObject,{{x,0,0}}) :
                             scene.AddModel(scene.GetObject(hall.pads[0]).Model,{{x,0,0}});
        for (int j=-6;j<=6;++j)
            base.Box({x,-1.196f,j*.121f},{1.16f,.008f,.029f},shell);
        for (int j=0;j<=i+1;++j)
            base.Box({x+(j-(i+1)*.5f)*.16f,-1.224f,1.26f},{.084f,.018f,.33f},silver);
    }
    for (float side:{-1.f,1.f}) for (int i=-5;i<=5;++i)
        base.Box({2.65f*side,-1.225f,i*.217f},{.35f,.015f,.086f},Gold,0,0,.45f,
                 studio::Rotate({0,1,0},-.51f*side));
    base.BatchColors();
    hall.deck=base.Add(scene,"Electrical and cooling plant");

    studio::Parts unit;
    unit.Box({},{1.12f,2.4f,1.35f},{.68f,.77f,.83f,1},.045f,.48f,.3f);
    unit.Box({0,0,.68f},{1.035f,2.28f,.045f},ink,.018f);
    for (float side : {-1.f,1.f}) {
        unit.Box({side*.53f,0,.698f},{.042f,2.22f,.055f},silver,.01f,.62f);
        unit.Box({side*.565f,0,0},{.015f,2.13f,1.15f},ink,.006f,.4f);
        for (int v=0;v<18;++v)
            unit.Box({side*.577f,.32f+v*.036f,0},{.015f,.012f,.84f},shell,0,.25f);
    }
    for (int i=0;i<10;++i) {
        const float y = .855f-i*.205f;
        unit.Box({0,y,.715f},{.954f,.184f,.063f},shell,.014f,.44f);
        for (int j=0;j<7;++j)
            unit.Box({-.312f+j*.106f,y,.751f},{.088f,.118f,.022f},ink);
        unit.Box({-.414f,y,.76f},{.018f,.112f,.024f},silver,0,.6f);
    }
    unit.Box({0,1.043f,.716f},{.94f,.112f,.036f},ink,.009f);
    for (int i=0;i<3;++i)
        unit.Box({.269f+i*.06f,1.04f,.742f},{.025f,.025f,.015f},silver);
    for (int i=-5;i<=5;++i)
        unit.Box({i*.072f,1.2f,0},{.034f,.007f,.87f},ink);
    unit.BatchColors();
    hall.rack=unit.Add(scene,"Server rack");
    scene.SetUserKey(hall.rack,"rack");
    studio::Parts header,led;
    header.Box({-.119f,1.043f,.742f},{.625f,.057f,.015f},ink);
    header.Box({0,1.194f,.596f},{1.006f,.034f,.088f},ink);
    hall.header=header.Add(scene,"Rack status",hall.rack);
    led.Box({.394f,0,.758f},{.065f,.065f,.023f},ink);
    led.Box({.579f,0,.019f},{.015f,.046f,.68f},ink);
    for (int i=0;i<10;++i) {
        lv::Transform row{{0,.855f-i*.205f,0}};
        hall.blades[i]=i ? scene.AddModel(scene.GetObject(hall.blades[0]).Model,row,hall.rack) :
                           led.Add(scene,"Blade status",hall.rack,row);
    }
    hall.Apply(scene,10,false,0);
    return hall;
}
} // namespace rack
