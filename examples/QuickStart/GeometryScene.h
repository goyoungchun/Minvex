#pragma once
#include "Studio.h"
#include <minvex/Geometry.h>

namespace cooling {
// Two well-mixed volumes, coupled by the circulating water. kW, kJ/K, kg/s and C.
// Deliberately small thermal masses keep the transients visible at real-time speed.
struct Circuit {
    static constexpr double RatedFlow=.55, Cp=4.18, Step=1./120;
    bool pump=true, highLoad=false, tripped=false;
    double hot=30+18/(RatedFlow*Cp), cold=30, flow=RatedFlow, fan=.625;
    double rotation=0, circulation=0, remainder=0;

    bool Alert() const { return hot>=52; }
    double Input() const { return tripped ? 0. : highLoad ? 32. : 18.; }
    double Rejection() const { return (.25+3.2*fan)*(cold-22); }
    void Advance(double seconds) {
        remainder+=seconds;
        while (remainder>=Step-1e-12) {
            remainder-=Step;
            flow+=4*Step*((pump ? RatedFlow : 0)-flow);
            fan+=1.6*Step*(std::clamp(.25+(cold-24)/16,.25,1.)-fan);
            const double transfer=Cp*flow*(hot-cold);
            const double rejection=Rejection();
            hot+=Step*(Input()-transfer)/6;
            cold+=Step*(transfer-rejection)/10;
            if (hot>=67) tripped=true;
            if (hot<51) tripped=false;
            rotation=std::fmod(rotation+Step*fan*16,2*studio::Pi);
            circulation=std::fmod(circulation+Step*flow*2,1.);
        }
    }
};

inline constexpr float Offset=1.78f;
inline studio::Color Temperature(double value) {
    constexpr studio::Color blue{.008f,.2f,.92f,1}, cyan{.012f,.66f,.85f,1},
                            amber{1,.32f,.018f,1}, red{1,.025f,.006f,1};
    const auto a=value<30 ? blue : value<38 ? cyan : amber;
    const auto b=value<30 ? cyan : value<38 ? amber : red;
    const auto t=float(std::clamp(value<30 ? (value-22)/8 : value<38 ? (value-30)/8 : (value-38)/24,0.,1.));
    studio::Color color{};
    for (int k=0;k<4;++k) color[k]=std::lerp(a[k],b[k],t);
    return color;
}

struct Assembly {
    static constexpr studio::Color FlowOn{.12f,.95f,.74f,1}, FlowOff{.03f,.052f,.065f,1};
    std::vector<lv::ObjectId> fins;
    std::array<lv::ObjectId,2> fans{}, tanks{}, needles{}, meters{}, arrows{};
    lv::ObjectId status{}, impeller{}, heater{};
    Circuit state;

    void Update(lv::Scene& scene) const {
        const auto paint=[&](lv::ObjectId id,studio::Color color) {
            auto finish=scene.GetMaterial(id,0);
            if (finish.BaseColor==color) return;
            finish.BaseColor=color;
            scene.SetMaterial(id,0,finish);
        };
        for (int i=0;i<2;++i) {
            const auto sign=i ? 1.f : -1.f, x=sign*Offset;
            const double temp=i ? state.cold : state.hot;
            paint(tanks[i],Temperature(temp));
            paint(meters[i],Temperature(temp));
            const auto angle=float(2.-4.*std::clamp((temp-20)/50,0.,1.));
            scene.SetTransform(needles[i],{{x,.18f,.592f},studio::Rotate({0,0,1},angle)});
            scene.SetTransform(fans[i],{{sign*.57f,0,.686f},studio::Rotate({0,0,1},sign*float(state.rotation))});
            // The upper return runs right to left, the exchanger runs left to right.
            // Keep the indicator panel resident when its LEDs turn off.
            paint(arrows[i],state.flow>.025 ? FlowOn : FlowOff);
            scene.SetTransform(arrows[i],{{sign*(float(state.circulation)-.5f)*.4f,
                                           i ? -.815f : 1.8f,i ? .665f : .113f}});
        }
        for (std::size_t i=0;i<fins.size();++i) {
            const auto t=double(i)/double(fins.size()-1);
            // No fresh hot water arrives when the pump stalls.
            const auto heat=(state.hot-state.cold)*(state.flow/Circuit::RatedFlow)*(1-t);
            paint(fins[i],Temperature(state.cold+heat));
        }
        paint(status,state.Alert() ? studio::Color{1,.035f,.004f,1} :
                     state.pump ? studio::Color{.04f,1,.63f,1} : studio::Color{1,.48f,.01f,1});
        paint(heater,state.tripped ? studio::Color{.04f,.06f,.09f,1} :
                     state.highLoad ? studio::Color{1,.13f,.01f,1} : studio::Color{1,.5f,.02f,1});
        scene.SetTransform(impeller,{{0,1.8f,.251f},
            studio::Rotate({0,0,1},2*studio::Pi*float(state.circulation))});
    }
};

inline Assembly Build(lv::Scene& scene) {
    using namespace lv;
    studio::Lighting(scene);
    scene.MainCamera.Position = {2.3f,2.15f,7.6f};
    scene.MainCamera.Target = {0,.08f,0};
    scene.MainCamera.VerticalFovRadians = .642f;
    studio::Backdrop(scene,{0,-1.54f,0},12);

    constexpr studio::Color ink{.015f,.028f,.047f,1}, steel{.35f,.44f,.53f,1},
        teal{.008f,.33f,.35f,1}, copper{.93f,.303f,.092f,1}, mint{.12f,.95f,.74f,1};
    auto part = [](MeshData mesh,studio::Color color,float metal=.6f,float rough=.27f) {
        MaterialAsset finish;
        finish.Shading = ShadingModel::Pbr;
        finish.BaseColor = color;
        finish.MetallicFactor = metal;
        finish.RoughnessFactor = rough;
        return MakeGeometryModel(std::move(mesh),finish);
    };

    Assembly unit;
    const auto forward=studio::Rotate({1,0,0},studio::Pi/2);
    MaterialAsset lit;
    lit.Shading=ShadingModel::Unlit;
    studio::Parts plinth;
    plinth.Box({0,-1.4f,0},{5.3f,.28f,1.93f},ink,.1f,.55f);
    plinth.Box({0,-1.245f,0},{5.18f,.11f,1.82f},steel,.05f,.7f);
    unit.status=scene.AddModel(MakeGeometryModel(MakeBox({2.24f,.046f,.012f}),lit),{{0,-1.4f,.967f}});
    for (int i=0;i<2;++i) {
        const auto sign=i ? 1.f : -1.f;
        for (int j=0;j<12;++j)
            plinth.Box({sign*(1.36f+j*.085f),-1.4f,.967f},{.035f,.096f,.016f},steel);
        for (float z : {-.73f,.73f}) {
            plinth.Cylinder({sign*2.38f,-1.181f,z},.085f,.035f,ink);
            plinth.Cylinder({sign*2.38f,-1.154f,z},.054f,.022f,steel);
        }
    }
    plinth.Box({0,-1.1f,0},{2.5f,.2f,1.12f},ink,.045f,.42f);
    plinth.Add(scene,"Cooling skid");

    // Extrude a chamfered section and turn it edge-on. Every fin shares the same model.
    const ProfilePoint outline[] = {{-.59f,-.85f},{-.46f,-.98f},{.46f,-.98f},{.59f,-.85f},
                                    {.59f,.85f},{.46f,.98f},{-.46f,.98f},{-.59f,.85f}};
    auto fin = part(MakeExtrusion(outline,.066f),steel,.78f,.32f);
    unit.fins = AddModelArray(scene,fin,{{-1.1f,-.05f,0},studio::Rotate({0,1,0},studio::Pi/2)},
                              {12,1,1},{.2f,0,0});
    const Vec3 line[] = {{-1.74f,0,0},{1.74f,0,0}};
    auto row = part(MakeTube(line,.084f),copper);
    AddModelArray(scene,row,{{0,-.69f,-.41f}},{1,3,2},{0,.64f,.82f});
    auto rail = part(MakeBox({2.45f,.11f,.14f}),ink);
    AddModelArray(scene,rail,{{0,.92f,-.34f}},{1,1,2},{0,0,.68f});

    // Revolved collars seat on the two end tanks.
    const ProfilePoint collarProfile[] = {{.49f,0},{.52f,.025f},{.52f,.117f},{.49f,.145f}};
    const auto tank = part(MakeCapsule(.49f,2.37f,48),teal,.35f,.22f);
    const auto collar = part(MakeRevolution(collarProfile,48),steel,.8f);
    const auto band = part(MakeCylinder(.493f,.032f,48),ink);
    const auto foot = part(MakeCylinder(.53f,.34f,48),ink);
    // Cut the copper feed-through out of each hex fitting.
    auto fitting = CombineSolids(MakeCylinder(.257f,.18f,6),MakeCylinder(.113f,.24f,32),
                                 SolidOperation::Difference);
    if (!fitting) throw std::runtime_error("Missing cooling loop fitting.");
    const auto port = part(std::move(*fitting),steel);
    const Vec3 sleeveAxis[] = {{0,-.052f,0},{0,.052f,0}};
    const auto seal = part(MakePipe(sleeveAxis,.113f,.081f,32),ink);
    const auto flange = part(MakePipe(sleeveAxis,.213f,.108f,32),copper);
    const auto meter=MakeGeometryModel(MakeCylinder(.506f,.068f,48),lit);
    studio::Parts fixed,needle,rotor,pump;
    constexpr studio::Color enamel{.87f,.92f,.98f,1}, charcoal{.024f,.039f,.061f,1};
    // The pump cutaway shows flow coasting down separately from the air fans.
    fixed.Cylinder({0,1.8f,0},.318f,.446f,teal,.42f,.31f,forward,.03f);
    fixed.Cylinder({0,1.8f,.226f},.285f,.018f,ink,.42f,.31f,forward);
    fixed.Cylinder({0,1.8f,.25f},.302f,.056f,steel,.68f,.32f,forward,.009f,.236f);
    for (int i=0;i<8;++i) {
        const auto a=i*studio::Pi/4;
        fixed.Cylinder({.269f*std::cos(a),1.8f+.269f*std::sin(a),.278f},.016f,.012f,ink,.42f,.31f,forward);
        pump.Box({.13f*std::cos(a),.13f*std::sin(a),0},{.172f,.047f,.029f},mint,.009f,.2f,.27f,
                 studio::Rotate({0,0,1},a+.32f));
    }
    pump.Cylinder({},.067f,.063f,copper,.62f,.25f,forward,.01f);
    unit.impeller=pump.Add(scene,"Circulation pump");
    unit.heater=scene.AddModel(MakeGeometryModel(MakeCylinder(.535f,.053f,48),lit),{{-Offset,-1.012f,0}});
    needle.Box({0,.073f,0},{.019f,.219f,.011f},ink);
    needle.Cylinder({},.032f,.024f,copper,.45f,.25f,forward);
    rotor.Cylinder({},.142f,.092f,charcoal,.32f,.38f,forward,.009f);
    rotor.Cylinder({0,0,.047f},.096f,.025f,steel,.68f,.32f,forward,.008f);
    rotor.Cylinder({0,0,.064f},.067f,.012f,teal,.36f,.28f,forward);
    for (int k=0;k<7;++k) {
        const auto a=k*2*studio::Pi/7;
        rotor.Box({.275f*std::cos(a),.275f*std::sin(a),0},{.347f,.139f,.045f},charcoal,.021f,
                  .32f,.38f,studio::Rotate({0,0,1},a+.35f));
        rotor.Box({.365f*std::cos(a+.08f),.365f*std::sin(a+.08f),.023f},{.097f,.026f,.006f},steel,
                  0,.68f,.32f,studio::Rotate({0,0,1},a+.35f));
    }
    for (int i=0;i<2;++i) {
        const float x=i ? Offset : -Offset;
        scene.AddModel(foot,{{x,-1.02f,0}});
        unit.tanks[i]=scene.AddModel(tank,{{x,0,0}});
        unit.meters[i]=scene.AddModel(meter,{{x,-.383f,0}});
        for (float y : {-.69f,.54f}) {
            scene.AddModel(collar,{{x,y,0}});
            scene.AddModel(band,{{x,y-.038f,0}});
        }
        scene.AddModel(port,{{x,1.2f,0}});
        scene.AddModel(seal,{{x,1.247f,0}});
        scene.AddModel(flange,{{x,1.351f,0}});
        // Temperature gauge, tick marks at 5 C and hot limit arc.
        fixed.Cylinder({x,.18f,.494f},.268f,.16f,ink,.42f,.31f,forward,.016f);
        fixed.Cylinder({x,.18f,.576f},.232f,.014f,enamel,0,.4f,forward);
        fixed.Cylinder({x,.18f,.583f},.253f,.023f,steel,.68f,.32f,forward,.006f,.224f);
        for (int k=0;k<=10;++k) {
            const float a=2-.4f*k;
            fixed.Box({x-std::sin(a)*.19f,.18f+std::cos(a)*.19f,.587f},
                      {.017f,k%2 ? .03f : .048f,.007f},k>=7 ? studio::Color{.96f,.033f,.003f,1}:ink,
                      0,0,.4f,studio::Rotate({0,0,1},a));
        }
        unit.needles[i]=i ? scene.AddModel(scene.GetObject(unit.needles[0]).Model) : needle.Add(scene,"Thermometer");

        const auto center=i ? .57f : -.57f;
        fixed.Cylinder({center,0,.661f},.549f,.143f,ink,.42f,.31f,forward,.012f,.476f);
        fixed.Cylinder({center,0,.741f},.529f,.026f,steel,.68f,.32f,forward,.007f,.494f);
        for (float radius : {.202f,.338f,.428f})
            fixed.Cylinder({center,0,.779f},radius,.012f,ink,.42f,.31f,forward,0,radius-.009f);
        for (int k=0;k<4;++k) {
            const auto a=(k+.5f)*studio::Pi/2;
            const float dx=std::cos(a),dy=std::sin(a);
            fixed.Box({center+.32f*dx,.32f*dy,.775f},{.406f,.022f,.02f},ink,0,.42f,.31f,
                      studio::Rotate({0,0,1},a));
            fixed.Box({center+.43f*dx,.43f*dy,.63f},{.425f,.074f,.078f},ink,0,.42f,.31f,
                      studio::Rotate({0,0,1},a));
            fixed.Cylinder({center+.51f*dx,.51f*dy,.757f},.028f,.023f,ink,.42f,.31f,forward);
        }
        unit.fans[i]=i ? scene.AddModel(scene.GetObject(unit.fans[0]).Model) : rotor.Add(scene,"Radiator fan");
        studio::Parts arrows;
        const auto sign=i ? 1.f : -1.f;
        for (int k=-2;k<=2;++k) {
            for (const float side : {-1.f,1.f})
                arrows.Box({.4f*k,side*.024f,0},{.109f,.029f,.011f},mint,0,0,.4f,
                           studio::Rotate({0,0,1},-sign*side*.55f));
        }
        unit.arrows[i]=arrows.Add(scene,"Flow direction");
        auto glow=lit;
        glow.BaseColor=mint;
        scene.SetMaterial(unit.arrows[i],0,glow);
    }
    fixed.Box({0,-.815f,.616f},{2.41f,.195f,.079f},ink,.018f,.42f,.31f);
    fixed.Box({0,1.8f,.091f},{2.41f,.19f,.038f},ink,.017f,.42f,.31f);
    fixed.BatchColors();
    fixed.Add(scene,"Fan guards and instruments");
    const Vec3 bends[] = {{-Offset,1.299f,0},{-Offset,1.53f,0},{-1.73f,1.68f,0},{-1.6f,1.78f,0},
                          {-1.43f,1.8f,0},{-.98f,1.8f,0},{.98f,1.8f,0},{1.43f,1.8f,0},
                          {1.6f,1.78f,0},{1.73f,1.68f,0},{Offset,1.53f,0},{Offset,1.299f,0}};
    scene.AddModel(part(MakePipe(SampleCatmullRom(bends),.108f,.08f,32),copper));
    const auto sleeve = part(MakeCylinder(.155f,.22f),steel,.8f);
    AddModelArray(scene,sleeve,{{-1.32f,1.8f,0},studio::Rotate({0,0,1},studio::Pi/2)},
                  {2,1,1},{2.64f,0,0});
    unit.Update(scene);
    return unit;
}
} // namespace cooling
