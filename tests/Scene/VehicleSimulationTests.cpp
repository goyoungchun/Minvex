#include <minvex/VehicleSimulation.h>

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

void Car(const std::filesystem::path& path) {
    auto car=Require(lv::VehicleSimulation::Load(path,lv::VehicleLayout::Car));
    Check(!car.SetRoadGrip(-.1) && !car.SetControls({std::numeric_limits<double>::quiet_NaN(),0,0}),"Invalid driver inputs should fail.");
    Check(!car.Step(10001) && car.World().Time()==0,"An invalid step count must preserve the world clock.");
    Require(car.Step(450));
    const auto settled=car.Wheels();
    double total=0;
    for (const auto& wheel : settled) {
        total+=wheel.NormalLoad;
        std::printf("%s: %.4f m compression, %.1f N\n",wheel.Name.c_str(),wheel.SuspensionTravel,wheel.NormalLoad);
        Check(wheel.SuspensionTravel>.025 && wheel.SuspensionTravel<.12,"Springs should compress under static chassis weight.");
    }
    std::printf("Resting car: %.1f N total load, front spring %.4f m\n",total,settled.front().SuspensionTravel);
    Check(settled.size()==4 && total>7700 && total<8600,"All four tires should support the vehicle mass.");

    Require(car.SetControls({.Throttle=.75}));
    Require(car.Step(12));
    const auto rear=car.Wheels();
    Check(rear[0].MotorTorque==0 && rear[1].MotorTorque==0 && rear[2].MotorTorque>500 && rear[3].MotorTorque>500,
        "2WD should drive only the rear axle.");
    Require(car.SetDrive(lv::VehicleDrive::AllWheel));
    Require(car.Step(12));
    for (const auto& wheel : car.Wheels()) { Check(wheel.MotorTorque>280,"4WD should drive all four wheels."); }

    const auto launch=[&](double grip) {
        car.Reset();
        Require(car.SetRoadGrip(grip));
        Require(car.Step(450));
        Require(car.SetControls({.Throttle=.8}));
        Require(car.Step(850));
        return car.Chassis().LinearVelocity.X;
    };
    const float slippery=launch(.10),dry=launch(.95);
    std::printf("Car traction: dry %.3f m/s, low-grip %.3f m/s\n",dry,slippery);
    Check(dry>3 && slippery>0 && dry>slippery*1.8f,"Lower road grip should reduce acceleration under the same torque.");
    Require(car.SetControls({.Brake=1}));
    Require(car.Step(750));
    const auto braked=car.Chassis().LinearVelocity.X;
    std::printf("Car braking: %.3f to %.3f m/s\n",dry,braked);
    Check(std::abs(braked)<dry*.25,"The brakes should slow the chassis through tire contact.");

    car.Reset();
    Require(car.Step(450));
    Require(car.SetControls({.Throttle=.3,.Steering=.6}));
    Require(car.Step(500));
    const auto inner=Require(car.World().Joint("front_left_steering")).Position;
    const auto outer=Require(car.World().Joint("front_right_steering")).Position;
    Check(inner>outer && outer>.12 && car.Chassis().Pose.Position.Z<-.04f,"Ackermann steering should turn the car toward its left.");

    car.Reset();
    Require(car.Step(450));
    Require(car.SetControls({.Throttle=.4}));
    double largest=0, approach=0;
    for (int i=0;i<400;++i) {
        Require(car.Step(10));
        const auto x=car.Chassis().Pose.Position.X;
        const auto travel=car.Wheels().front().SuspensionTravel;
        if (x>5 && x<6) { approach=std::max(approach,travel); }
        if (x>7.1 && x<8.2) { largest=std::max(largest,travel); }
        if (x>8.3) { break; }
    }
    std::printf("Road bump: front suspension %.4f m approaching, %.4f m peak\n",approach,largest);
    Check(approach>.025 && largest>approach+.012 && largest<.19,"The front springs should compress over the bump within their travel limit.");
}

void Motorcycle(const std::filesystem::path& path) {
    auto bike=Require(lv::VehicleSimulation::Load(path,lv::VehicleLayout::Motorcycle));
    Check(bike.Wheels().size()==2 && !bike.SetDrive(lv::VehicleDrive::AllWheel),"The motorcycle should have one front and one driven rear wheel.");
    const auto up=[&] { return lv::Mat4::Rotation(bike.Chassis().Pose.Rotation).TransformPoint({0,1,0}).Y; };
    Require(bike.Step(450));
    const double assisted=up();
    Require(bike.SetControls({.Throttle=.65}));
    Require(bike.Step(900));
    const auto driven=bike.Chassis();
    const auto onRoad=bike.Wheels();
    Check(driven.LinearVelocity.X>1 && onRoad[0].NormalLoad>30 && onRoad[1].NormalLoad>30 && onRoad[0].MotorTorque==0,
        "The motorcycle should accelerate with both physical tires on the road.");
    bike.Reset();
    bike.SetBalanceAssist(false);
    Require(bike.Step(1250));
    const double unassisted=up();
    std::printf("Motorcycle: assisted up %.3f, no assist %.3f, speed %.3f m/s\n",assisted,unassisted,driven.LinearVelocity.X);
    Check(assisted>.95 && unassisted<.7,"The model should stay upright with assist and fall under gravity with assist disabled.");
}
}

int main(int argc,char** argv) try {
    Check(argc==3,"Provide the car and motorcycle MJCF files.");
    Car(argv[1]);
    Motorcycle(argv[2]);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr,"%s\n",error.what());
    return 1;
}
