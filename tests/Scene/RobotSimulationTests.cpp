#include <minvex/RobotSimulation.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <stdexcept>

namespace {
template<class T> T Require(lv::Result<T> result) {
    if (!result) { throw std::runtime_error(result.Error().Message); }
    return std::move(result).Value();
}

void Check(bool condition,const char* message) {
    if (!condition) { throw std::runtime_error(message); }
}

bool RobotSelfContact(const lv::RobotSimulation& robot) {
    const auto& geoms=robot.Geometries();
    for (const auto& contact : robot.Contacts()) {
        const auto& a=geoms[contact.First];
        const auto& b=geoms[contact.Second];
        if (contact.NormalForce>1 && a.Name!="floor" && b.Name!="floor" && a.Body!="barrier" && b.Body!="barrier") {
            std::printf("self contact: %s / %s, %.3f N\n",a.Name.c_str(),b.Name.c_str(),contact.NormalForce);
            return true;
        }
    }
    return false;
}
}

int main(int argc,char** argv) try {
    Check(argc==2,"Provide the workcell model.");
    auto robot=Require(lv::RobotSimulation::Load(argv[1]));
    Check(robot.TimeStep()==.002 && robot.Time()==0,"The workcell starts at rest on a 2 ms fixed tick.");
    Check(robot.GeometryPoses().size()==robot.Geometries().size(),"Geometry references index copied world poses.");
    Check(!robot.SetControl("yaw_drive",std::numeric_limits<double>::quiet_NaN()) &&
        !robot.SetControl("yaw_drive",2) && !robot.SetControl("yaw_drive",0,1),"Invalid control commands are rejected.");
    Check(!robot.Step(10001) && robot.Time()==0,"An invalid tick budget leaves time intact.");
    Require(robot.SetControl("yaw_drive",.85));
    Check(Require(robot.Joint("yaw")).Position==0,"Actuator commands leave the joint pose under solver control.");
    Require(robot.Step(1000));
    const auto blocked=Require(robot.Joint("yaw"));
    const auto contacts=robot.Contacts();
    double barrierForce=0;
    for (const auto& contact : contacts) {
        const auto& geoms=robot.Geometries();
        if (geoms[contact.First].Name=="workcell_stop" || geoms[contact.Second].Name=="workcell_stop") {
            barrierForce=std::max(barrierForce,contact.NormalForce);
            Check(std::abs(std::hypot(contact.Normal.X,contact.Normal.Y,contact.Normal.Z)-1)<.001,"Contact normals are unit Y-up vectors.");
        }
    }
    robot.Reset();
    Require(robot.SetMocapPosition("barrier",{.74f,.51f,-1.75f}));
    Require(robot.SetControl("yaw_drive",.85));
    Require(robot.Step(1000));
    const auto clear=Require(robot.Joint("yaw"));
    std::printf("yaw: target 0.85, blocked %.5f, unblocked %.5f rad, barrier normal force %.3f N, blocked torque %.3f N m\n",
        blocked.Position,clear.Position,barrierForce,blocked.ActuatorEffort);
    Check(std::abs(clear.Position-.85)<.025 && blocked.Position<.55 && barrierForce>1 && std::abs(blocked.ActuatorEffort)<=20.001,
        "The same motor command reaches the target only when the workcell stop is clear.");

    Require(robot.SetControl("yaw_drive",1.8));
    Require(robot.Step(1000));
    const auto limit=Require(robot.Joint("yaw"));
    Check(limit.Limits && limit.Position>1.50 && limit.Position<1.60,"The mechanical joint limit constrains a larger servo command.");
    Require(robot.SetControl("left_drive",.035));
    Require(robot.SetControl("right_drive",.035));
    Require(robot.Step(500));
    Check(Require(robot.Joint("left_finger")).Position>.03 && Require(robot.Joint("right_finger")).Position>.03,
        "Both prismatic fingers travel under actuator control.");
    robot.Reset();
    Require(robot.SetMocapPosition("barrier",{.74f,.51f,-1.75f}));
    Require(robot.SetControl("elbow_drive",2.65));
    Require(robot.Step(1000));
    const auto folded=Require(robot.Joint("elbow"));
    const bool self=RobotSelfContact(robot);
    std::printf("fold: target 2.65, solved %.5f rad, self contact %s\n",folded.Position,self ? "yes" : "no");
    Check(self && folded.Position<2.60,"Folding creates a load-bearing robot self-contact that resists the drive.");
    robot.Reset();
    Check(robot.Time()==0 && Require(robot.Joint("elbow")).Position==0,"Reset restores the authored reference state.");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr,"%s\n",error.what());
    return 1;
}
