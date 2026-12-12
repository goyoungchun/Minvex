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

void Handling(const std::filesystem::path& path,lv::VehicleLayout layout) {
    auto vehicle=Require(lv::VehicleSimulation::Load(path,layout));
    const bool car=layout==lv::VehicleLayout::Car;
    const auto start=[&](double grip=.95) {
        vehicle.Reset();
        const auto initial=vehicle.Telemetry();
        Check(initial.Distance==0 && initial.Steering==0 && !initial.ChangingDirection &&
              initial.GroundedWheels==0 && initial.NormalLoad==0,"Reset must clear travel, steering and tire contact.");
        Require(vehicle.SetRoadGrip(grip));
        Require(vehicle.Step(450));
    };
    const auto advance=[&](lv::VehicleControls controls,std::size_t ticks) {
        Require(vehicle.SetControls(controls));
        Require(vehicle.Step(ticks));
        return vehicle.Telemetry();
    };
    start();
    const auto settled=vehicle.Telemetry();
    double load=0;
    for (const auto& wheel:vehicle.Wheels()) {
        Check(wheel.RoadLoad>10 && wheel.RoadLoad<=wheel.NormalLoad,"Each tire should be resting on the road.");
        load+=wheel.RoadLoad;
    }
    Check(settled.GroundedWheels==(car ? 4u : 2u) && std::abs(settled.NormalLoad-load)<1e-6,
          "Grounded wheel count or load does not match the wheel snapshots.");
    Require(vehicle.SetControls({.Throttle=.45,.Steering=.5}));
    const auto invalid=std::numeric_limits<double>::infinity();
    Check(!vehicle.SetControls({.Steering=invalid}) && !vehicle.SetControls({.Brake=-.1}) &&
          !vehicle.SetRoadGrip(invalid) && vehicle.RoadGrip()==.95,"Invalid input must not change control settings.");
    Require(vehicle.Step(0));
    Check(!vehicle.Step(10001) && vehicle.Telemetry().Distance==settled.Distance && vehicle.Telemetry().Steering==0,
          "Refreshing or rejecting a step must not change the steering rack or distance.");
    Require(vehicle.Step(600));
    const auto entire=vehicle.Telemetry();
    Check(entire.ForwardSpeed>.5 && entire.Steering>.4,"Rejected driver input replaced a valid command.");
    start();
    Require(vehicle.SetControls({.Throttle=.45,.Steering=.5}));
    double distance=0;
    for (int i=0;i<60;++i) {
        const auto a=vehicle.Chassis().Pose.Position;
        Require(vehicle.Step(10));
        const auto b=vehicle.Chassis().Pose.Position;
        distance+=std::hypot(b.X-a.X,b.Z-a.Z);
    }
    const auto split=vehicle.Telemetry();
    Check(std::abs(split.Distance-entire.Distance)<1e-6 && std::abs(split.ForwardSpeed-entire.ForwardSpeed)<1e-6 &&
          std::abs(split.Distance-settled.Distance-distance)<.01,"Travel must track the horizontal path independent of tick grouping.");

    for (const double direction:{1.,-1.}) {
        start();
        const auto rolling=advance({.Throttle=direction*.7},500);
        const auto braking=advance({.Throttle=-direction*.7},15);
        Check(rolling.ForwardSpeed*direction>1 && braking.ChangingDirection && braking.ForwardSpeed*direction>0 &&
              std::abs(braking.ForwardSpeed)<std::abs(rolling.ForwardSpeed),"Opposite throttle must slow the vehicle before reversal.");
        for (const auto& wheel:vehicle.Wheels()) {
            Check(wheel.MotorTorque*direction<0,"Every wheel must brake on a direction change.");
        }
        const auto reversed=advance({.Throttle=-direction*.7},825);
        Check(!reversed.ChangingDirection && reversed.ForwardSpeed*direction<-.8 && reversed.Distance>rolling.Distance+.5,
              "Holding opposite throttle must reverse the vehicle without subtracting travel.");
        const auto stopped=advance({.Throttle=-direction*.7,.Brake=1},625);
        const auto held=advance({.Throttle=-direction,.Brake=.25},200);
        Check(std::abs(stopped.ForwardSpeed)<.04 && std::abs(held.ForwardSpeed)<.04,
              "Brakes must stop either direction and override a simultaneous drive command.");

        for (const double turn:{1.,-1.}) {
            start();
            const lv::VehicleControls input{direction*.6,turn,0};
            const auto onset=advance(input,25);
            Check(std::abs(onset.Steering-turn*.2)<1e-6,"Steering must slew at four normalized units per second.");
            const auto corner=advance(input,650);
            Check(corner.YawRate*direction*turn>.12 && corner.LateralSpeed*direction*turn>.08,
                  "Turning and lateral motion must follow both steering and travel direction.");
            const auto curved=advance(input,350);
            Check(curved.ForwardSpeed*direction>1.5 && std::abs(curved.ForwardSpeed-vehicle.Chassis().LinearVelocity.X)>.08,
                  "Signed speed must be measured in the turning chassis frame, not along world X.");
            const auto centred=advance({.Throttle=direction*.6},250);
            Check(std::abs(centred.Steering)<1e-6,"Releasing the steering should recenter the rack.");
        }

        double spin[2]{};
        for (const bool assist:{false,true}) {
            vehicle.SetTractionAssist(assist);
            start(.10);
            Check(vehicle.TractionAssist()==assist,"Reset must preserve the traction setting.");
            const auto launched=advance({.Throttle=direction},800);
            const auto wheel=vehicle.Wheels().back();
            spin[assist]=std::abs(wheel.SpinRate);
            if (assist) {
                Check(launched.ForwardSpeed*direction>.4 && spin[1]<10 && spin[1]<spin[0]*.2,
                      "Assisted tires should limit wheelspin while moving in the requested direction on low grip.");
                const auto slow=advance({.Brake=1},160);
                Check(std::abs(slow.ForwardSpeed)<std::abs(launched.ForwardSpeed)*.85,"Low-grip braking should still slow the chassis.");
            }
        }
        std::printf("%s: %.3f -> %.3f -> %.3f m/s, path %.3f m, low-grip spin %.2f -> %.2f rad/s\n",
                    car?"Car":"Motorcycle",rolling.ForwardSpeed,reversed.ForwardSpeed,stopped.ForwardSpeed,
                    stopped.Distance,spin[0],spin[1]);
    }
    double noAssistSlip=0;
    for (const bool assist:{false,true}) {
        vehicle.SetTractionAssist(assist);
        start();
        const auto fast=advance({.Throttle=-.65},1600);
        Require(vehicle.SetRoadGrip(.1));
        advance({.Brake=1},60);
        double slip=0, samples=0;
        for (int i=0;i<80;++i) {
            Require(vehicle.Step());
            for (const auto& wheel:vehicle.Wheels()) {
                if (wheel.RoadLoad>0) {
                    slip+=wheel.SlipSpeed;
                    ++samples;
                } else {
                    Check(wheel.SlipSpeed==0,"Airborne tires cannot report road slip.");
                }
            }
        }
        const auto wet=vehicle.Telemetry();
        Check(samples>20 && wet.ForwardSpeed>fast.ForwardSpeed,"Braking should decelerate even on a low-grip surface.");
        slip/=samples;
        if (!assist) { noAssistSlip=slip; }
        else {
            std::printf("Wet braking: mean tire slip %.2f -> %.2f m/s\n",noAssistSlip,slip);
            Check(slip<noAssistSlip*.8,"Brake assistance must reduce wheel lock on the low-grip road.");
        }
        const auto steer=advance({.Steering=1},125);
        Check(steer.Steering>0 && steer.Steering<.96,"High-speed steering must stay below full lock.");
    }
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
    Handling(argv[1],lv::VehicleLayout::Car);
    Handling(argv[2],lv::VehicleLayout::Motorcycle);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr,"%s\n",error.what());
    return 1;
}
