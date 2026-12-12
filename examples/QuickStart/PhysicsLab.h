#pragma once

#include "Studio.h"
#include <minvex/Physics.h>

#include <array>
#include <cmath>
#include <utility>
#include <vector>

namespace physics_lab {
inline constexpr double Tick=1./240, Duration=2.;
inline constexpr float Gravity=9.80665f;

// Positions are in metres. The nine keyed models have the same local bounds
// as their rigid boxes, so an editor can reconstruct this setup from the keys.
struct Body {
    const char* Key;
    lv::RigidBox Box;
};
enum Index { Pad, Drop, ImpactTrack, Striker, Target, SmoothTrack, Smooth, RoughTrack, Rough, Count };
inline constexpr std::array<Body,Count> Setup() {
    constexpr lv::Vec3 track{2.14f,.04f,.365f}, sled{.24f,.155f,.254f};
    return {{
        {"lab.pad",{{-2.29f,-.04f,0},{},{.41f,.04f,.41f},0}},
        {"lab.drop",{{-2.29f,1.49f,0},{},{.24f,.24f,.24f},1}},
        {"lab.impact.track",{{.68f,-.04f,-1.05f},{},track,0,0}},
        {"lab.striker",{{-1.04f,sled.Y,-1.05f},{},sled,1,0,{2,0,0}}},
        {"lab.target",{{.60f,sled.Y,-1.05f},{},sled,2,0}},
        {"lab.smooth.track",{{.68f,-.04f,0},{},track,0,.10f}},
        {"lab.smooth",{{-1.04f,sled.Y,0},{},sled,1,.10f,{2.2f,0,0}}},
        {"lab.rough.track",{{.68f,-.04f,1.05f},{},track,0,.50f}},
        {"lab.rough",{{-1.04f,sled.Y,1.05f},{},sled,1,.50f,{2.2f,0,0}}}
    }};
}

inline lv::ViewerOptions Options() {
    auto options=studio::Options();
    options.Title="Minvex | Dynamics lab";
    options.Quality.Overrides.ShadowSourceAngle=5.f;
    return options;
}

inline lv::Camera Camera(int view=0) {
    lv::Camera camera;
    camera.Position={2.85f,5.75f,8.55f};
    camera.Target={-.02f,.23f,0};
    camera.VerticalFovRadians=.497f;
    camera.Cinematic.Vignette=.26f;
    if (view==1) {
        camera.Position={-1.47f,1.65f,4.88f};
        camera.Target={-2.29f,.91f,0};
        camera.VerticalFovRadians=.568f;
    } else if (view==2) {
        camera.Position={.98f,2.4f,3.18f};
        camera.Target={.65f,.1f,-1.05f};
        camera.VerticalFovRadians=.59f;
    } else if (view==3) {
        camera.Position={.68f,4.9f,2.1f};
        camera.Target={.68f,0,.53f};
        camera.VerticalFovRadians=.57f;
    }
    camera.NearPlane=.035f;
    camera.FarPlane=48.f;
    return camera;
}

namespace detail {
using studio::Parts;
using studio::Color;
using studio::Rotate;
using studio::Pi;
constexpr Color Alloy{.54f,.61f,.69f,1}, Ice{.81f,.91f,.99f,1}, Base{.056f,.088f,.14f,1};
constexpr Color Black{.009f,.017f,.027f,1}, Steel{.16f,.215f,.283f,1}, Orange{1,.234f,.025f,1};
constexpr Color Red{.96f,.064f,.028f,1}, Cyan{.01f,.60f,.93f,1}, Mint{.015f,.78f,.50f,1};
inline constexpr std::array<Color,Count> Paint{Steel,Orange,Red,Red,Ice,Cyan,Cyan,Mint,Mint};
inline constexpr std::array<const char*,Count> Name{"Landing pad","Drop mass / 1 kg","Impact rail",
    "Striker / 1 kg","Target / 2 kg","Smooth rail","Low friction sled","Rough rail","High friction sled"};

inline void Screw(Parts& p,float x,float y,float z) {
    p.Cylinder({x,y,z},.022f,.007f,Alloy,.81f,.31f);
    p.Cylinder({x,y+.004f,z},.009f,.003f,Black);
}

// Seven-segment engravings lie on the table, oriented toward the operator.
inline void Digit(Parts& p,int number,float x,float y,float z,float scale,Color ink) {
    constexpr int segments[]{63,6,91,79,102,109,125,7,127,111};
    const float u=.025f*scale;
    for (int i=0;i<7;++i) {
        if (!(segments[number]&(1<<i))) { continue; }
        const bool horizontal=i==0 || i==3 || i==6;
        const int dx=horizontal ? 0 : i<3 ? 1 : -1;
        const int dz=i==0 ? -2 : i==3 ? 2 : i==6 ? 0 : i==1 || i==5 ? -1 : 1;
        p.Box({x+dx*u,y,z+dz*u},{(horizontal ? 1.77f : .39f)*u,.002f,(horizontal ? .39f : 1.77f)*u},ink);
    }
}

inline void Bench(lv::Scene& scene) {
    Parts p;
    p.Box({0,-.235f,0},{6.27f,.32f,3.53f},Base,.107f,.42f,.33f);
    p.Box({0,-.10f,0},{6.21f,.114f,3.46f},Alloy,.05f,.74f,.28f);
    p.Box({0,-.07f,0},{6.11f,.087f,3.36f},Steel,.035f,.52f,.37f);
    p.Box({0,-.252f,1.761f},{5.80f,.055f,.02f},Black,.007f);
    p.Box({-.053f,-.251f,1.771f},{4.84f,.011f,.004f},Cyan);
    for (float x:{-2.8f,2.8f}) {
        for (float z:{-1.43f,1.43f}) {
            p.Cylinder({x,-.417f,z},.197f,.078f,Black,0,.57f,{},.012f);
            p.Cylinder({x,-.366f,z},.209f,.044f,Alloy,.75f,.28f,{},.009f);
        }
        for (int i=0;i<5;++i) {
            p.Box({x*.936f+.048f*(i-2),-.25f,1.777f},{.019f,.066f,.006f},Ice);
        }
    }
    for (float z:{-1.59f,1.59f}) {
        for (int i=-4;i<=4;++i) { Screw(p,i*.73f,-.024f,z); }
    }
    p.Box({-1.559f,-.017f,0},{.017f,.035f,3.1f},Black);
    p.Box({-1.59f,-.017f,0},{.006f,.035f,3.1f},Alloy,.001f,.74f,.28f);
    p.Add(scene,"Anodized test bed");
    studio::Backdrop(scene,{0,-.457f,0},3.5f);
}

inline void Tower(lv::Scene& scene) {
    Parts p;
    const auto front=Rotate({1,0,0},Pi/2);
    // A pair of guide columns and an optical scale flank the drop path.
    p.Box({0,-.023f,0},{1.24f,.034f,1.4f},Base,.016f,.42f,.34f);
    for (float s:{-1.f,1.f}) {
        p.Box({s*.524f,.055f,0},{.186f,.132f,1.31f},Alloy,.042f,.79f,.26f);
        p.Box({0,.017f,s*.487f},{.85f,.063f,.108f},Black,.012f);
        p.Box({0,.048f,s*.487f},{.59f,.008f,.025f},Orange);
        for (float z:{-.55f,.55f}) { Screw(p,s*.524f,.122f,z); }
        p.Cylinder({s*.493f,1.018f,0},.051f,1.8f,Alloy,.86f,.19f);
        p.Cylinder({s*.493f,.21f,0},.101f,.23f,Steel,.66f,.3f,{},.013f);
        p.Cylinder({s*.493f,.29f,0},.103f,.05f,Orange,.23f,.33f);
        p.Cylinder({s*.493f,1.80f,0},.097f,.195f,Steel,.66f,.3f,{},.013f);
        p.Cylinder({s*.493f,1.75f,0},.099f,.034f,Orange,.23f,.33f);
        p.Cylinder({s*.493f,2.006f,0},.078f,.041f,Alloy,.86f,.19f,{},.008f);
        p.Cylinder({s*.493f,2.028f,0},.029f,.014f,Black);
        p.Cylinder({s*.493f,1.926f,.138f},.033f,.012f,Alloy,.86f,.19f,front);
        p.Cylinder({s*.493f,1.926f,.147f},.014f,.008f,Black,0,.45f,front);
        p.Box({s*.54f,1.011f,-.116f},{.118f,1.8f,.088f},Base,.013f,.42f,.34f);
    }
    p.Box({-.367f,.917f,-.093f},{.127f,1.65f,.045f},Black,.006f);
    for (int j=0;j<=32;++j) {
        const bool major=j%5==0;
        p.Box({major ? -.368f : -.344f,.1f+j*.05f,-.065f},{major ? .105f : .057f,.011f,.008f},major ? Orange : Ice);
    }
    p.Box({0,1.919f,0},{1.244f,.16f,.27f},Base,.035f,.42f,.34f);
    p.Box({0,1.942f,.14f},{.75f,.029f,.015f},Orange,.004f);
    p.Box({0,1.835f,0},{.56f,.042f,.364f},Alloy,.012f,.79f,.26f);
    p.Cylinder({0,1.776f,0},.146f,.087f,Black,0,.45f,{},.012f);
    p.Cylinder({0,1.748f,0},.148f,.021f,Orange,.23f,.33f);
    p.Box({0,-.011f,.97f},{1.15f,.043f,.446f},Black,.018f);
    for (int i=0;i<6;++i) {
        p.Box({-.413f+.166f*i,.013f,.97f},{.079f,.006f,.36f},Orange,0,0,.45f,Rotate({0,1,0},-.38f));
    }
    p.Box({0,.019f,1.337f},{1.08f,.095f,.226f},Base,.024f,.42f,.34f);
    p.Box({0,.074f,1.337f},{.917f,.018f,.062f},Orange);
    p.Add(scene,"Drop tower",lv::NoObject,{{-2.29f,0,0}});
}

inline void Tracks(lv::Scene& scene) {
    Parts p;
    for (int i:{ImpactTrack,SmoothTrack,RoughTrack}) {
        const auto z=Setup()[i].Box.Position.Z;
        const auto color=Paint[i];
        for (float side:{-1.f,1.f}) {
            const float edge=z+side*.401f;
            p.Box({.68f,.018f,edge},{4.34f,.071f,.068f},Base,.009f,.42f,.33f);
            p.Box({.68f,.056f,edge},{4.28f,.012f,.025f},Alloy,.004f,.72f,.28f);
            for (float x:{-1.423f,2.78f}) { Screw(p,x,.062f,edge); }
        }
        for (float x:{-1.411f,2.774f}) {
            p.Box({x,.048f,z},{.08f,.143f,.697f},Base,.012f,.42f,.33f);
            p.Box({x,.123f,z},{.058f,.009f,.41f},color);
        }
        p.Box({2.914f,.02f,z},{.131f,.09f,.874f},Black,.013f);
        for (int k=-2;k<=2;++k) {
            p.Box({2.914f,.068f,z+k*.127f},{.086f,.009f,.059f},color);
        }
        for (int k=0;k<=35;++k) {
            const auto x=-1.04f+k*.1f;
            const bool major=k%5==0;
            p.Box({x,.003f,z+.325f},{major ? .016f : .009f,.006f,major ? .076f : .042f},Ice);
            if (k%10==0 && k>0) { Digit(p,k/10,x,.007f,z-.286f,1.16f,Ice); }
        }
        if (i==RoughTrack) {
            for (int j=0;j<62;++j) {
                const float x=-1.311f+.065f*j;
                p.Box({x,.0005f,z},{.022f,.002f,.435f},Steel);
            }
        } else {
            for (float side:{-1.f,1.f}) {
                p.Box({.67f,.0005f,z+side*.182f},{4.045f,.002f,.018f},i==ImpactTrack ? Black : Steel);
            }
        }
        if (i!=ImpactTrack) {
            // Mark the sliding friction of the two matched sled and bed pairs.
            p.Box({.65f,.002f,z},{.627f,.005f,.27f},Black);
            Digit(p,0,.471f,.007f,z,1.87f,color);
            p.Box({.571f,.007f,z+.088f},{.026f,.002f,.026f},color);
            Digit(p,i==SmoothTrack ? 1 : 5,.657f,.007f,z,1.87f,color);
            Digit(p,0,.822f,.007f,z,1.87f,color);
        }
        // Start gate and graphic direction arrows on the stationary bed.
        for (float side:{-1.f,1.f}) {
            p.Box({-1.04f,.019f,z+side*.29f},{.042f,.04f,.13f},color);
            for (int j=0;j<3;++j) {
                p.Box({1.968f+.179f*j,.002f,z+side*.076f},{.047f,.004f,.182f},
                      color,0,0,.45f,Rotate({0,1,0},-.57f*side));
            }
        }
    }
    p.Add(scene,"Metre scales and guide rails");
}

inline void BuildShape(Parts& p,Index id,const lv::RigidBox& body) {
    const auto h=body.HalfExtents;
    if (!body.Mass) {
        p.Box({},{2*h.X,2*h.Y,2*h.Z},id==Pad ? Black : Base,.012f,.29f,id==RoughTrack ? .78f : .31f);
        return;
    }
    const auto color=Paint[id];
    p.Box({0,-h.Y+.026f,0},{2*h.X,.052f,2*h.Z},Black,.011f);
    p.Box({0,-.003f,0},{2*h.X-.02f,2*h.Y-.074f,2*h.Z-.02f},color,.032f,.17f,.3f);
    p.Box({0,h.Y-.031f,0},{2*h.X,.046f,2*h.Z},color,.017f,.17f,.3f);
    for (float side:{-1.f,1.f}) {
        p.Box({side*(h.X-.007f),-.004f,0},{.014f,h.Y,.263f},Steel,.006f,.52f,.26f);
        p.Box({0,0,side*(h.Z-.006f)},{.245f,h.Y*.94f,.011f},Black,.005f);
        for (float offset:{-.182f,.182f}) {
            p.Box({offset,-.003f,side*(h.Z-.004f)},{.019f,h.Y*1.41f,.008f},Alloy,.002f,.81f,.31f);
        }
        for (int k=0;k<int(body.Mass);++k) {
            p.Box({.071f*k-(body.Mass-1)*.0355f,.006f,side*(h.Z-.002f)},{.029f,h.Y*.53f,.004f},Ice);
        }
    }
    p.Cylinder({0,h.Y-.005f,0},.132f,.007f,Alloy,.81f,.31f,{},.001f,.11f);
    p.Cylinder({0,h.Y-.006f,0},.11f,.007f,Black);
    Digit(p,int(body.Mass),0,h.Y-.001f,0,1.28f,Ice);
}
} // namespace detail

struct Measurements {
    double DropTime=0, ImpactTime=0, MomentumError=0;
    double SmoothTravel=0, RoughTravel=0;
};

class Lab {
    std::array<lv::ObjectId,Count> objects_{};
    std::array<lv::ObjectId,3> bars_{};
    std::vector<lv::RigidBox> boxes_;
    Measurements readings_;
    double elapsed_=0;
    int ticks_=0;
    bool half_=false;

    void Sync(lv::Scene& scene) const {
        for (int i:{Drop,Striker,Target,Smooth,Rough}) {
            const auto& b=boxes_[i];
            scene.SetTransform(objects_[i],{b.Position,b.Rotation});
        }
        int j=0;
        for (int i:{Striker,Smooth,Rough}) {
            const auto& b=boxes_[i];
            const auto length=std::max(.001f,b.Position.X+1.04f);
            scene.SetTransform(bars_[j++],{{-1.04f+length/2,.063f,b.Position.Z+.401f},{},{length,1,1}});
        }
    }
    void Step() {
        auto next=lv::StepRigidBoxes(boxes_,{Tick,{0,half_ ? -Gravity/2 : -Gravity,0}});
        ++ticks_;
        for (const auto& c:next.Contacts) {
            if (c.First==Pad && c.Second==Drop && !readings_.DropTime) { readings_.DropTime=ticks_*Tick; }
            if (c.First==Striker && c.Second==Target && !readings_.ImpactTime) { readings_.ImpactTime=ticks_*Tick; }
        }
        boxes_=std::move(next.Boxes);
        const double momentum=boxes_[Striker].LinearVelocity.X+2.*boxes_[Target].LinearVelocity.X;
        readings_.MomentumError=std::max(readings_.MomentumError,std::abs(momentum-2));
        readings_.SmoothTravel=boxes_[Smooth].Position.X+1.04f;
        readings_.RoughTravel=boxes_[Rough].Position.X+1.04f;
    }
public:
    void Build(lv::Scene& scene) {
        studio::Lighting(scene);
        scene.Sun={{.53f,-1,-.49f},{1,.951f,.89f},3.8f,.01f};
        scene.SetEnvironmentLighting({.Intensity=.50f,.Studio=true});
        detail::Bench(scene);
        detail::Tower(scene);
        detail::Tracks(scene);
        const auto setup=Setup();
        for (int i=0;i<Count;++i) {
            studio::Parts model;
            detail::BuildShape(model,static_cast<Index>(i),setup[i].Box);
            objects_[i]=model.Add(scene,detail::Name[i],lv::NoObject,{setup[i].Box.Position});
            scene.SetUserKey(objects_[i],setup[i].Key);
        }
        int j=0;
        for (int i:{Striker,Smooth,Rough}) {
            studio::Parts led;
            led.Box({},{1,.016f,.049f},detail::Paint[i]);
            const auto id=bars_[j++]=led.Add(scene,"Travel indicator");
            auto material=scene.GetMaterial(id,0);
            const auto color=detail::Paint[i];
            material.EmissiveFactor={color[0],color[1],color[2]};
            material.EmissiveStrength=1.5f;
            scene.SetMaterial(id,0,material);
        }
        scene.MainCamera=Camera();
        Reset(scene);
    }
    void Reset(lv::Scene& scene,bool halfGravity=false) {
        boxes_.clear();
        for (const auto& body:Setup()) { boxes_.push_back(body.Box); }
        readings_={};
        half_=halfGravity;
        ticks_=0;
        elapsed_=0;
        Sync(scene);
    }
    void Advance(lv::Scene& scene,double seconds) {
        if (boxes_.empty()) { throw std::logic_error("Build the experiment before stepping it."); }
        if (!std::isfinite(seconds) || seconds<0) { throw std::invalid_argument("Invalid lab frame interval."); }
        elapsed_=std::min(Duration,elapsed_+seconds);
        const auto end=static_cast<int>(elapsed_/Tick+1e-8);
        if (end<=ticks_) { return; }
        while (ticks_<end) { Step(); }
        Sync(scene);
    }
    double Time() const { return ticks_*Tick; }
    bool HalfGravity() const { return half_; }
    Measurements Read() const { return readings_; }
};
} // namespace physics_lab
