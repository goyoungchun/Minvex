#pragma once

#include "Studio.h"
#include <initializer_list>

// Vehicle design coordinates are in metres above the contact plane. The
// powertrain moves the chassis and wheel centres independently.
namespace vehicle::model {
using studio::Color;
using studio::Parts;
using studio::Pi;
using studio::Rotate;
using lv::Vec3;

inline constexpr Color Rubber{.013f,.016f,.022f,1}, Carbon{.022f,.031f,.047f,1},
    Glass{.009f,.032f,.061f,1}, Alloy{.49f,.56f,.63f,1}, Gunmetal{.105f,.135f,.17f,1},
    Copper{.91f,.33f,.046f,1}, Ice{.75f,.96f,1,1}, Red{1,.012f,.009f,1},
    Paint{.94f,.078f,.017f,1}, Blue{.016f,.38f,.45f,1};
inline const auto Axle=Rotate({1,0,0},Pi/2);

inline Vec3 Difference(Vec3 a,Vec3 b) { return {a.X-b.X,a.Y-b.Y,a.Z-b.Z}; }
inline Vec3 Unit(Vec3 v) {
    const auto n=std::hypot(v.X,v.Y,v.Z);
    return {v.X/n,v.Y/n,v.Z/n};
}
inline void Tube(Parts& p,Vec3 a,Vec3 b,float radius,Color color) {
    const auto d=Difference(b,a),n=Unit(d);
    const float k=std::sqrt(2*(1+n.Y));
    const auto q=k<.001f ? lv::Quaternion{1,0,0,0} : lv::Quaternion{n.Z/k,0,-n.X/k,k*.5f};
    p.Cylinder({(a.X+b.X)*.5f,(a.Y+b.Y)*.5f,(a.Z+b.Z)*.5f},radius,std::hypot(d.X,d.Y,d.Z),
               color,.6f,.3f,q,radius*.15f);
}

// Stitch a grid of points on a parametric surface. The normal is the cross
// product of the two local tangents, independent of triangle diagonals.
template<class Point>
void Surface(lv::MeshData& mesh,unsigned cols,unsigned rows,Point at,bool flip=false) {
    constexpr float e=.0002f;
    for (unsigned j=0;j<=rows;++j) {
        for (unsigned i=0;i<=cols;++i) {
            const float u=float(i)/cols,v=float(j)/rows;
            const auto a=Difference(at(std::min(1.f,u+e),v),at(std::max(0.f,u-e),v));
            const auto b=Difference(at(u,std::min(1.f,v+e)),at(u,std::max(0.f,v-e)));
            const auto p=at(u,v);
            auto n=Unit({b.Y*a.Z-b.Z*a.Y,b.Z*a.X-b.X*a.Z,b.X*a.Y-b.Y*a.X});
            if (flip) { n={-n.X,-n.Y,-n.Z}; }
            const auto d=static_cast<unsigned>(mesh.Vertices.size());
            mesh.Vertices.push_back({{p.X,p.Y,p.Z},{n.X,n.Y,n.Z},{1,1,1,1}});
            if (i && j) {
                const auto c=d-cols-2;
                const auto l=flip ? c+1 : d-1, r=flip ? d-1 : c+1;
                mesh.Indices.insert(mesh.Indices.end(),{c,l,d,c,d,r});
            }
        }
    }
}

struct Station { float x,top,base,width; };
// Cubic interpolation between transverse stations, with a flat tangency on
// the centreline. Used for the canopy, tank, saddle and tail fairing.
inline Vec3 Loft(std::initializer_list<Station> sections,float u,float v) {
    const int last=int(sections.size())-1;
    const auto i=std::min(last-1,int(u*last));
    const auto f=u*last-i;
    const auto blend=[&](float Station::* member) {
        const auto val=[&](int j){ return sections.begin()[std::clamp(j,0,last)].*member; };
        const float a=val(i),b=val(i+1),m=(b-val(i-1))*.5f,n=(val(i+2)-a)*.5f;
        return std::lerp(a,b,f*f*(3-2*f))+f*(1-f)*(m*(1-f)-n*f);
    };
    const auto top=blend(&Station::top),base=blend(&Station::base);
    const float a=2*Pi*v;
    const auto round=[](float x){return x*(1.4f-.4f*x*x);};
    return {blend(&Station::x),std::lerp(base,top,.5f+.5f*round(std::cos(a))),
            blend(&Station::width)*round(std::sin(a))};
}
inline void Shell(Parts& p,Color color,std::initializer_list<Station> sections) {
    Surface(p.Batch(color,.4f,.23f),unsigned(sections.size())*6,40,
            [&](float u,float v){return Loft(sections,u,v);});
}

// The same wheel mesh can be instanced on both sides. Wheel local +Z is
// the axle, so the entire rim, brake disc and hub follow suspension and spin.
inline lv::ObjectId Wheel(lv::Scene& scene,bool bike) {
    Parts p;
    const auto outer=bike ? .31f : .33f, half=bike ? .056f : .125f;
    const auto rim=bike ? .22f : .246f;
    Surface(p.Batch(Rubber,0,.65f),112,48,[=](float u,float v){
        const auto a=2*Pi*u,b=2*Pi*v;
        const auto w=std::sin(b);
        const auto flank=bike ? std::cos(b) : std::cos(b)*(1+.43f*w*w);
        const auto tread=std::cos(b)>0 && (std::abs(w)<.04f || std::abs(std::abs(w)-.5f)<.03f);
        const float r=std::lerp(rim-.008f,outer,.5f+.5f*flank)-(tread ? .003f : 0.f);
        return Vec3{r*std::cos(a),r*std::sin(a),half*w};
    },true);
    p.Cylinder({},rim,half*1.8f,Carbon,.6f,.3f,Axle,.003f,rim-.014f);
    p.Cylinder({},.058f,half*2,Carbon,.6f,.3f,Axle,.007f);
    const int spokes=bike ? 6 : 10;
    for (const float side : {-1.f,1.f}) {
        const auto face=side*half*.9f;
        p.Cylinder({0,0,face},rim,.007f,bike ? Copper : Alloy,.78f,.23f,Axle,.002f,rim-.006f);
        const float disc=side*half*.46f;
        p.Cylinder({0,0,disc},.178f,.01f,Gunmetal,.6f,.3f,Axle,.001f,.096f);
        p.Cylinder({0,0,disc},.119f,.015f,Carbon,.6f,.3f,Axle,.003f,.039f);
        for (int i=0;i<24;++i) {
            const auto a=i*Pi/12;
            p.Cylinder({.152f*std::sin(a),.152f*std::cos(a),disc},.006f,.011f,Carbon,.6f,.3f,Axle);
        }
        p.Cylinder({0,0,side*half},.033f,.006f,Copper,.78f,.23f,Axle,.002f);
        for (int i=0;i<spokes;++i) {
            const auto a=2*Pi*i/spokes;
            const auto point=[&](float r,float t){return Vec3{r*std::cos(a+t),r*std::sin(a+t),face};};
            Tube(p,point(.035f,0),point(rim-.005f,.18f),bike ? .009f : .012f,Alloy);
            if (!bike) { Tube(p,point(.116f,.14f),point(rim-.006f,.37f),.007f,Alloy); }
            auto pin=point(.044f,0);
            pin.Z=side*half;
            p.Cylinder(pin,.0045f,.007f,Alloy,.78f,.23f,Axle);
        }
    }
    return p.Add(scene,"Alloy wheel");
}

inline lv::ObjectId Caliper(lv::Scene& scene,bool bike) {
    Parts p;
    for (float side : {-1.f,1.f}) {
        const float face=side*(bike ? .028f : .068f);
        p.Box({-.152f,.009f,face},{.087f,.138f,bike ? .03f : .05f},Paint,.019f,.36f,.26f);
        p.Box({-.157f,.009f,face+side*(bike ? .015f : .025f)},{.02f,.066f,.004f},Copper,.001f,.6f,.3f);
    }
    return p.Add(scene,"Brake caliper");
}

inline void Coupe(Parts& p) {
    // Wheel arch cutouts rise through the lower skirt, leaving a continuous
    // fender shoulder and a low centre to the bonnet.
    const auto body=[](float x,float v,float s) {
        const float d=std::abs(x)-1.22f;
        const float wheel=std::exp(-d*d/.148f);
        const float end=std::max(0.f,std::abs(x)-1.50f);
        const float width=.911f+.066f*wheel-.32f*end*end;
        const float y=.817f-.046f*x-.27f*end*end;
        const float arch=.159f+.555f*std::sqrt(std::max(0.f,1-d*d/.171f));
        const float a=Pi*.5f*v;
        const float t=std::sin(a);
        const auto fender=.093f*wheel*std::pow(t,6.f);
        const auto bottom=v>.95f ? .024f*(v-.95f)*20 : 0.f;
        return Vec3{x,std::lerp(y+fender,arch,std::pow(v,7.f)),s*(width*t*(1+.08f*t*t*(1-t*t))-bottom)};
    };
    auto& skin=p.Batch(Paint,.43f,.2f);
    for (float s:{-1.f,1.f}) {
        Surface(skin,256,40,[&](float u,float v){return body(std::lerp(-1.96f,1.995f,u),v,s);},s<0);
        Surface(skin,256,4,[&](float u,float v){
            const auto edge=body(std::lerp(-1.96f,1.995f,u),1,s);
            return Vec3{edge.X,edge.Y-.014f*v,edge.Z-.012f*s*v};
        },s<0);
    }
    for (const float s : {-1.f,1.f}) {
        // Liners join the wheel cutout to a recessed back wall.
        auto& liner=p.Batch({.004f,.006f,.009f,1},0,.92f);
        Surface(liner,256,4,[&](float u,float v){
            const auto edge=body(std::lerp(-1.96f,1.995f,u),1,s);
            return Vec3{edge.X,edge.Y-.014f,std::lerp(edge.Z-.012f*s,.625f*s,v)};
        },s<0);
        Surface(liner,256,4,[&](float u,float v){
            const auto edge=body(std::lerp(-1.96f,1.995f,u),1,s);
            return Vec3{edge.X,std::lerp(edge.Y-.014f,.115f,v),.625f*s};
        },s<0);
    }
    p.Box({0,.285f,0},{3.64f,.24f,1.31f},Carbon,.09f,.6f,.3f);
    p.Box({0,.48f,0},{3.54f,.30f,1.31f},Carbon,.08f,.6f,.3f);
    const std::initializer_list<Station> roof{
        {-1.56f,.86f,.71f,.53f},{-1.17f,1.022f,.71f,.687f},{-.72f,1.234f,.71f,.737f},
        {-.35f,1.288f,.7f,.742f},{.057f,1.265f,.70f,.741f},{.38f,1.112f,.695f,.73f},
        {.86f,.79f,.682f,.69f}};
    Shell(p,Glass,roof);
    Surface(p.Batch(Paint,.43f,.2f),36,20,[&](float u,float v){
        auto pt=Loft(roof,.30f+.39f*u,(v-.5f)*.283f);
        pt.Y+=.007f;
        return pt;
    });
    for (const float side : {-1.f,1.f}) {
        const auto sideLine=[&](float u,float v) {
            auto q=Loft(roof,u,side*v);
            q.Z+=.007f*side;
            q.Y+=.009f;
            return q;
        };
        Surface(p.Batch(Paint,.43f,.2f),56,3,[&](float u,float v){
            return sideLine(.11f+u*.88f,.115f+.038f*v+.042f*std::abs(2*u-1));
        },side<0);
        Surface(p.Batch(Paint,.43f,.2f),10,20,[&](float u,float v){
            return sideLine(.116f+.13f*v+.153f*u,.145f+.18f*(1-v));
        },side<0);
        Surface(p.Batch(Carbon,.6f,.3f),6,18,[&](float u,float v){
            return sideLine(.408f+.026f*u,.153f+.155f*v);
        },side<0);
        for (const auto x:{-.733f,.68f}) {
            Surface(p.Batch(Carbon,.6f,.3f),3,27,[&](float u,float v){
                auto q=body(x+.0055f*u+.084f*v,.411f+.557f*v,side);
                q.Y+=.002f;
                q.Z+=.002f*side;
                return q;
            },side<0);
        }
        p.Box({0,.148f,.907f*side},{1.655f,.074f,.103f},Carbon,.024f,.6f,.3f);
        p.Box({0,.164f,.962f*side},{1.54f,.012f,.006f},Alloy,0,.78f,.23f);
        p.Box({-.49f,.718f,.911f*side},{.163f,.021f,.015f},Gunmetal,.006f,.6f,.3f);
        Tube(p,{.505f,.862f,.68f*side},{.433f,.933f,.95f*side},.022f,Carbon);
        p.Box({.444f,.957f,.991f*side},{.17f,.084f,.205f},Paint,.041f,.43f,.2f);
        p.Box({.361f,.957f,.991f*side},{.011f,.06f,.152f},Glass,.004f,.4f,.23f);
    }
    // Layered front fascia, twin running lights, lower splitter and rear diffuser.
    p.Box({1.827f,.386f,0},{.356f,.524f,1.606f},Paint,.076f,.43f,.2f);
    p.Box({1.927f,.276f,0},{.195f,.241f,.931f},Carbon,.047f,.6f,.3f);
    for (int i=-7;i<=7;++i) {
        p.Box({2.029f,.278f,.053f*i},{.011f,.19f,.009f},Gunmetal,0,.6f,.3f);
    }
    p.Box({1.876f,.138f,0},{.364f,.046f,1.756f},Carbon,.021f,.6f,.3f);
    p.Box({-1.804f,.484f,0},{.36f,.69f,1.642f},Paint,.081f,.43f,.2f);
    p.Box({-1.981f,.681f,0},{.046f,.113f,1.602f},Carbon,.02f,.6f,.3f);
    p.Box({-2.008f,.707f,0},{.016f,.018f,1.545f},Red,.006f);
    p.Box({-1.901f,.222f,0},{.22f,.194f,1.706f},Carbon,.051f,.6f,.3f);
    p.Box({-1.978f,.451f,0},{.046f,.178f,.519f},Carbon,.018f,.6f,.3f);
    for (int i=-3;i<=3;++i) {
        p.Box({-2.012f,.178f,i*.14f},{.052f,.123f,.019f},Gunmetal,.009f,.6f,.3f);
    }
    p.Box({-1.901f,.867f,0},{.14f,.029f,1.641f},Carbon,.013f,.6f,.3f);
    for (const float s : {-1.f,1.f}) {
        p.Box({1.991f,.52f,.582f*s},{.08f,.134f,.432f},Carbon,.038f,.6f,.3f,Rotate({0,1,0},.1f*s));
        for (const float d:{0.f,.044f}) {
            p.Box({2.034f,.505f+d,.586f*s},{.022f,.017f,.376f},Ice,.008f,0,.22f,Rotate({0,1,0},.1f*s));
        }
        p.Box({2.007f,.303f,.666f*s},{.039f,.182f,.245f},Carbon,.018f,.6f,.3f);
        for (int i=0;i<3;++i) {
            p.Box({2.029f,.251f+i*.05f,.666f*s},{.012f,.014f,.224f},Gunmetal,0,.6f,.3f);
        }
        p.Cylinder({-2.008f,.236f,.638f*s},.069f,.102f,Alloy,.78f,.23f,Rotate({0,0,1},Pi/2),.004f,.059f);
    }
}

inline void Motorcycle(Parts& p) {
    // A continuous tank surface with a narrow painted centre stripe.
    const auto tank=[](float u,float v){
        const auto a=(u-.5f)*(Pi-.002f), b=2*Pi*v, x=std::sin(a);
        const auto r=std::cos(a)*(1+.19f*x);
        return Vec3{.126f+.334f*x,.777f+.025f*x+.195f*r*std::cos(b),.207f*r*std::sin(b)};
    };
    Surface(p.Batch(Blue,.4f,.23f),72,64,tank);
    Surface(p.Batch(Ice,.4f,.23f),48,5,[&](float u,float v){
        auto pt=tank(.24f+u*.616f,.027f*(v-.5f));
        pt.Y+=.0015f;
        return pt;
    });
    p.Cylinder({.215f,.987f,0},.046f,.018f,Carbon,.6f,.3f,{},.004f);
    p.Cylinder({.215f,.998f,0},.034f,.01f,Alloy,.6f,.3f,{},.004f);
    Shell(p,Carbon,{{-.82f,.89f,.85f,.022f},{-.714f,.896f,.803f,.112f},
        {-.518f,.867f,.761f,.14f},{-.34f,.81f,.736f,.141f},{-.149f,.807f,.709f,.098f},{-.097f,.805f,.708f,.049f}});
    Shell(p,Blue,{{-.83f,.857f,.817f,.03f},{-.691f,.849f,.744f,.122f},
        {-.41f,.789f,.677f,.121f},{-.2f,.762f,.647f,.041f}});
    p.Box({-.806f,.819f,0},{.064f,.036f,.14f},Red,.016f);
    p.Box({.028f,.411f,0},{.413f,.34f,.284f},Gunmetal,.068f,.6f,.3f);
    p.Box({.336f,.469f,0},{.069f,.332f,.314f},Carbon,.019f,.6f,.3f,Rotate({0,0,1},.135f));
    for (int i=-6;i<=6;++i) {
        const float y=.461f+.023f*i;
        p.Box({.378f-.003f*i,y,0},{.015f,.008f,.289f},Gunmetal,0,.6f,.3f);
    }
    for (float s : {-1.f,1.f}) {
        // Tubular trellis between the swingarm mount and steering head.
        const auto rod=[&](float ax,float ay,float bx,float by,float r,Color color,float z=.153f) {
            Tube(p,{ax,ay,s*z},{bx,by,s*z},r,color);
        };
        rod(-.182f,.426f,.284f,.704f,.023f,Copper);
        rod(-.156f,.69f,.256f,.732f,.022f,Copper);
        rod(-.166f,.41f,-.155f,.70f,.023f,Copper);
        rod(-.164f,.691f,.064f,.565f,.016f,Copper);
        rod(.067f,.564f,.156f,.744f,.016f,Copper);
        rod(-.69f,.31f,-.166f,.441f,.047f,Gunmetal,.106f);
        rod(-.174f,.441f,-.518f,.761f,.024f,Carbon,.106f);
        rod(-.472f,.394f,-.324f,.69f,.019f,Alloy,.072f);
        for (int i=0;i<9;++i) {
            const float t=i*.025f;
            rod(-.456f+t*.5f,.426f+t,-.451f+t*.5f,.436f+t,.042f,Copper,.072f);
        }
        p.Cylinder({-.019f,.392f,.151f*s},.13f,.046f,Carbon,.6f,.3f,Axle,.011f);
        p.Cylinder({-.019f,.392f,.175f*s},.106f,.026f,Gunmetal,.6f,.3f,Axle,.01f);
        p.Cylinder({-.019f,.392f,.189f*s},.068f,.008f,Copper,.6f,.3f,Axle,.002f,.06f);
        for (int i=0;i<8;++i) {
            const auto a=i*Pi/4;
            p.Cylinder({-.019f+.113f*std::cos(a),.392f+.113f*std::sin(a),.178f*s},.009f,.008f,Alloy,.6f,.3f,Axle);
        }
        // Sweep the manifold around a continuous elbow into the muffler.
        Surface(p.Batch(Alloy,.6f,.3f),64,22,[=](float u,float v) {
            const float w=1-u,b=2*Pi*v;
            const auto x=-.38f*w*w*w+.93f*w*w*u+.99f*w*u*u+.17f*u*u*u;
            const auto y=.283f*w*w*w+.202f*w*w*u+.49f*w*u*u+.413f*u*u*u;
            const auto t=Unit({.69f*w*w+.04f*w*u-.16f*u*u,-.216f*w*w+.192f*w*u+.25f*u*u,0});
            return Vec3{x-.028f*t.Y*std::cos(b),y+.028f*t.X*std::cos(b),
                        (.112f+.083f*w*w)*s+.028f*std::sin(b)};
        });
        rod(-.339f,.262f,-.69f,.438f,.059f,Gunmetal,.19f);
        rod(-.62f,.402f,-.653f,.418f,.064f,Alloy,.19f);
        rod(-.674f,.43f,-.724f,.456f,.04f,Carbon,.19f);
        Tube(p,{-.237f,.424f,.12f*s},{-.237f,.424f,.24f*s},.018f,Carbon);
    }
    Tube(p,{.34f,.72f,0},{.49f,.892f,0},.065f,Carbon);
}
inline void Fork(Parts& p) {
    Tube(p,{.491f,.966f,-.122f},{.491f,.966f,.122f},.036f,Carbon);
    Tube(p,{.555f,.741f,-.122f},{.555f,.741f,.122f},.042f,Carbon);
    Tube(p,{.69f,.31f,-.142f},{.69f,.31f,.142f},.025f,Alloy);
    for (float s : {-1.f,1.f}) {
        const auto rod=[&](float ax,float ay,float bx,float by,float r,Color color,float z) {
            Tube(p,{ax,ay,s*z},{bx,by,s*z},r,color);
        };
        rod(.69f,.31f,.543f,.798f,.023f,Alloy,.089f);
        rod(.63f,.51f,.48f,1.002f,.035f,Copper,.089f);
        rod(.604f,.603f,.594f,.636f,.04f,Carbon,.089f);
        rod(.69f,.30f,.664f,.396f,.036f,Gunmetal,.089f);
        rod(.639f,.506f,.532f,.571f,.012f,Alloy,.062f);
        rod(.634f,.506f,.833f,.592f,.012f,Alloy,.062f);
        Tube(p,{.486f,.966f,.05f*s},{.401f,1.031f,.259f*s},.017f,Alloy);
        Tube(p,{.405f,1.031f,.242f*s},{.394f,1.05f,.37f*s},.024f,Carbon);
        Tube(p,{.419f,1.032f,.241f*s},{.479f,1.16f,.364f*s},.009f,Carbon);
        p.Box({.489f,1.167f,.39f*s},{.04f,.076f,.122f},Carbon,.019f,.6f,.3f);
    }
    Surface(p.Batch(Blue,.4f,.23f),50,16,[](float u,float v){
        const auto a=std::lerp(.69f,2.64f,u),z=(v-.5f)*.152f,r=.359f-4.9f*z*z;
        return Vec3{.69f+r*std::cos(a),.31f+r*std::sin(a),z};
    },true);
    const auto lamp=Rotate({0,0,1},-1.37f);
    p.Cylinder({.615f,.827f,0},.118f,.164f,Carbon,.6f,.3f,lamp,.031f);
    p.Cylinder({.699f,.844f,0},.108f,.021f,Alloy,.6f,.3f,lamp,.008f);
    p.Cylinder({.715f,.847f,0},.097f,.013f,Ice,0,.22f,lamp,.003f,.081f);
    p.Cylinder({.715f,.847f,0},.079f,.013f,Glass,.4f,.23f,lamp,.006f);
    p.Box({.725f,.847f,0},{.023f,.021f,.139f},Ice,.01f,0,.22f);
}
} // namespace vehicle::model
