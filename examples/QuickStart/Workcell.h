#pragma once

#include "Studio.h"

#include <cmath>
#include <numbers>

// Metres, +Y up. Each Parts group becomes one rigid member of the assembly.
namespace workcell {
using studio::Color;
using studio::Parts;
using studio::Rotate;

inline constexpr Color Ivory{.81f,.78f,.68f,1}, Orange{.98f,.15f,.018f,1},
    Steel{.43f,.49f,.55f,1}, Graphite{.055f,.072f,.092f,1},
    Black{.012f,.018f,.024f,1}, Teal{.012f,.47f,.50f,1};
inline constexpr float Pi = std::numbers::pi_v<float>;
inline constexpr lv::Vec3 Pivot{-.70f,0,.33f};
inline constexpr float Reach = 1.55f, StationAngle = .45f, SeatHeight = .31f;

inline lv::Transform StationPose(int station) {
    const float yaw = StationAngle * station;
    return {{Pivot.X + Reach * std::cos(yaw), SeatHeight, Pivot.Z - Reach * std::sin(yaw)},
            Rotate({0,1,0},yaw)};
}

inline void Table(lv::Scene& scene) {
    Parts bed;
    bed.Box({0,.073f,0},{3.46f,.146f,1.85f},Graphite,.06f,.34f);
    bed.Box({0,.152f,0},{3.38f,.06f,1.77f},Steel,.024f,.62f);
    for (int i=-4; i<=4; ++i) {
        bed.Box({0,.186f,i*.19f},{3.32f,.018f,.178f},Graphite,.006f,.34f);
    }
    for (float side : {-1.f,1.f}) {
        for (float x : {-1.54f,1.54f}) {
            bed.Cylinder({x,.198f,side*.76f},.035f,.012f,Steel,.62f);
            bed.Cylinder({x,.206f,side*.76f},.016f,.006f,Black);
        }
    }
    for (int i=0;i<7;++i) {
        bed.Box({-1.38f+.077f*i,.08f,.925f},{.04f,.069f,.003f},Orange,0,0,.45f,Rotate({0,0,1},-.5f));
    }
    bed.Box({1.24f,.08f,.926f},{.39f,.024f,.004f},Teal);
    const auto table = bed.Add(scene,"Machined slotted table");

    Parts base;
    base.Cylinder({0,.226f,0},.458f,.062f,Black,.35f,.42f,{},.012f);
    base.Cylinder({0,.273f,0},.445f,.042f,Steel,.76f,.32f,{},.008f);
    base.Cylinder({0,.355f,0},.35f,.15f,Graphite,.35f,.42f,{},.02f);
    base.Cylinder({0,.399f,0},.356f,.026f,Orange);
    for (int i=0;i<12;++i) {
        const auto a=i*Pi/6;
        base.Cylinder({.395f*std::cos(a),.302f,.395f*std::sin(a)},.022f,.023f,Black,.35f,.42f,{},.004f);
    }
    base.Add(scene,"Rotary base",table,{Pivot});

    Parts jig;
    jig.Box({0,-.086f,0},{.50f,.058f,.50f},Steel,.022f,.6f);
    jig.Cylinder({0,-.031f,0},.239f,.052f,Black,.2f,.42f,{},.008f);
    jig.Cylinder({0,-.021f,0},.24f,.012f,Teal);
    jig.Cylinder({0,-.01f,0},.199f,.02f,Steel,.6f);
    for (int i=0;i<4;++i) {
        const auto a = Pi*(.25f+.5f*i);
        jig.Cylinder({.29f*std::cos(a),-.054f,.29f*std::sin(a)},.016f,.016f,Graphite);
    }
    const auto nest=jig.Add(scene,"Nest A",table,StationPose(0));
    const auto second=scene.AddModel(scene.GetObject(nest).Model,StationPose(1),table);
    scene.SetName(second,"Nest B");
}

// Concentric drive housings and the through-bolts on both faces.
inline void Hinge(Parts& body, float x, float y, float radius, float width) {
    const auto axis = Rotate({1,0,0},Pi*.5f);
    body.Cylinder({x,y,0},radius,width,Ivory,.14f,.40f,axis,.018f);
    for (float sign : {-1.f,1.f}) {
        const float z=sign*width*.5f;
        body.Cylinder({x,y,z},radius*.85f,.034f,Graphite,.48f,.34f,axis,.008f);
        body.Cylinder({x,y,z+.02f*sign},radius*.61f,.025f,Orange,.2f,.32f,axis,.009f);
        body.Cylinder({x,y,z+.035f*sign},radius*.27f,.017f,Steel,.74f,.27f,axis,.005f);
        for (int i=0;i<6;++i) {
            const auto a=i*Pi/3;
            body.Cylinder({x+radius*.74f*std::cos(a),y+radius*.74f*std::sin(a),z+.018f*sign},
                          radius*.05f,.01f,Steel,.74f,.27f,axis);
        }
    }
}

inline lv::ObjectId Arm(lv::Scene& scene) {
    Parts body;
    body.Cylinder({0,.511f,0},.342f,.162f,Ivory,.14f,.40f,{},.03f);
    body.Cylinder({0,.452f,0},.342f,.025f,Graphite,.48f,.34f);
    body.Box({0,.66f,0},{.48f,.35f,.47f},Ivory,.058f,.14f,.40f);
    // Upper and lower shells share their hinge centres with the drive housings.
    constexpr float elbowX=-.36f, elbowY=1.92f, shoulderY=.82f, wristY=1.64f;
    constexpr float run=Reach-elbowX, rise=elbowY-shoulderY, drop=elbowY-wristY;
    const auto shoulder=Rotate({0,0,1},std::atan2(-elbowX,rise));
    const auto arm=Rotate({0,0,1},std::atan2(-drop,run));
    body.Box({elbowX*.5f,shoulderY+rise*.5f,0},{.38f,std::hypot(elbowX,rise),.34f},Orange,.062f,.2f,.32f,shoulder);
    body.Box({elbowX+run*.5f,elbowY-drop*.5f,0},{std::hypot(run,drop),.294f,.32f},Ivory,.054f,.14f,.40f,arm);
    for (float sign : {-1.f,1.f}) {
        body.Box({-.18f,1.37f,.17f*sign},{.235f,.683f,.031f},Graphite,.014f,.48f,.34f,shoulder);
        body.Box({-.18f,1.37f,.189f*sign},{.051f,.526f,.01f},Steel,.004f,.74f,.27f,shoulder);
        body.Box({.78f,1.73f,.16f*sign},{1.03f,.066f,.022f},Orange,.008f,.2f,.32f,arm);
        for (int i=0;i<4;++i) {
            body.Box({.032f+.054f*i,1.86f-.008f*i,.16f*sign},{.028f,.128f,.013f},Graphite,.005f,.48f,.34f,shoulder);
        }
    }
    // An exposed parallel rail bridges two brackets above the wrist linkage.
    for (const float x : {.03f,1.24f}) {
        body.Box({x,elbowY+.15f-drop*(x-elbowX)/run,0},{.12f,.162f,.18f},Graphite,.019f,.48f,.34f,arm);
    }
    body.Cylinder({.635f,elbowY+.195f-drop*(.635f-elbowX)/run,0},.035f,1.24f,Steel,.74f,.27f,
                  Rotate({0,0,1},-Pi*.5f-std::atan2(drop,run)));
    Hinge(body,0,shoulderY,.262f,.54f);
    Hinge(body,elbowX,elbowY,.241f,.434f);
    Hinge(body,Reach,wristY,.178f,.396f);
    // Route the supply hose along a cubic curve in the plane of the arm.
    lv::Vec3 p{-.21f,.89f,0};
    for (int i=1;i<=24;++i) {
        const float t = i/24.f, s = 1-t;
        const lv::Vec3 q{-.21f*s*s*s-3*.72f*s*s*t-3*1.07f*t*t*s-.54f*t*t*t,
                        .89f*s*s*s+3*.89f*s*s*t+3*1.98f*t*t*s+1.98f*t*t*t,0};
        const float dx = q.X-p.X, dy = q.Y-p.Y;
        body.Cylinder({(p.X+q.X)/2,(p.Y+q.Y)/2,0},.036f,std::hypot(dx,dy)+.01f,
                      Black,.14f,.46f,Rotate({0,0,1},std::atan2(-dx,dy)));
        p = q;
    }
    const auto horizontal=Rotate({0,0,1},Pi*.5f);
    body.Cylinder({-.28f,.90f,0},.066f,.115f,Steel,.74f,.27f,horizontal,.01f);
    body.Cylinder({-.62f,1.97f,0},.066f,.112f,Steel,.74f,.27f,horizontal,.01f);
    body.Cylinder({Reach,1.421f,0},.147f,.224f,Graphite,.48f,.34f,{},.018f);
    body.Cylinder({Reach,1.399f,0},.151f,.065f,Orange,.2f,.32f);
    body.Cylinder({Reach,1.276f,0},.161f,.073f,Steel,.74f,.27f,{},.01f);
    return body.Add(scene,"Shoulder yaw",lv::NoObject,{Pivot});
}

inline lv::ObjectId Carriage(lv::Scene& scene,lv::ObjectId parent) {
    Parts carriage;
    carriage.Cylinder({0,.31f,0},.08f,.62f,Steel,.72f,.31f);
    carriage.Box({0,0,0},{.694f,.139f,.30f},Ivory,.027f,.14f);
    carriage.Box({0,-.073f,0},{.623f,.048f,.24f},Black,.01f,.25f);
    carriage.Box({0,.002f,.15f},{.58f,.064f,.016f},Graphite,.006f,.35f);
    carriage.Box({0,.002f,.16f},{.28f,.023f,.006f},Teal);
    return carriage.Add(scene,"Vertical slide",parent);
}

inline lv::ObjectId RightJaw(lv::Scene& scene,lv::ObjectId parent) {
    Parts finger;
    finger.Box({.065f,-.12f,0},{.153f,.085f,.225f},Orange,.012f,.16f);
    finger.Box({.074f,-.209f,0},{.09f,.173f,.161f},Graphite,.014f,.3f);
    finger.Box({.05f,-.306f,0},{.084f,.14f,.163f},Steel,.015f,.61f);
    finger.Box({.01f,-.306f,0},{.02f,.129f,.145f},Black,.006f);
    return finger.Add(scene,"Right jaw",parent);
}

inline lv::ObjectId Payload(lv::Scene& scene) {
    Parts part;
    part.Cylinder({0,.021f,0},.138f,.042f,Graphite,.48f,.34f,{},.008f);
    part.Cylinder({0,.111f,0},.15f,.146f,Teal,.19f,.32f,{},.01f);
    part.Cylinder({0,.202f,0},.146f,.044f,Steel,.67f,.28f,{},.006f);
    part.Cylinder({0,.228f,0},.107f,.012f,Graphite,.48f,.34f);
    part.Cylinder({0,.237f,0},.062f,.016f,Teal,.19f,.32f);
    return part.Add(scene,"Machined rotor",lv::NoObject,StationPose(0));
}
} // namespace workcell
