#include <minvex/VehicleSimulation.h>

#include <algorithm>
#include <cmath>
#include <span>

namespace lv {
namespace {
template<class T> Result<T> Fail(ErrorCode code,std::string message,const std::filesystem::path& path={}) {
    return Result<T>::Failure({code,std::move(message),{},path});
}

double Dot(Vec3 a,Vec3 b) { return double(a.X)*b.X+double(a.Y)*b.Y+double(a.Z)*b.Z; }
}

Result<VehicleSimulation> VehicleSimulation::Load(const std::filesystem::path& path,VehicleLayout layout) {
    if (layout!=VehicleLayout::Car && layout!=VehicleLayout::Motorcycle) {
        return Fail<VehicleSimulation>(ErrorCode::InvalidArgument,"Unknown vehicle layout.",path);
    }
    auto loaded=RobotSimulation::Load(path);
    if (!loaded) { return Result<VehicleSimulation>::Failure(loaded.Error()); }
    VehicleSimulation vehicle(std::move(loaded).Value(),layout);
    const bool car=layout==VehicleLayout::Car;
    const std::array<std::string_view,4> carNames{"front_left","front_right","rear_left","rear_right"};
    const std::array<std::string_view,2> bikeNames{"front","rear"};
    const auto names=car ? std::span<const std::string_view>(carNames) : std::span<const std::string_view>(bikeNames);
    const auto& geometry=vehicle.world_.Geometries();
    const auto chassis=vehicle.world_.Body("chassis");
    if (!chassis) { return Fail<VehicleSimulation>(ErrorCode::InvalidData,"The vehicle requires a body named chassis.",path); }
    const auto placement=chassis.Value().Pose.Matrix().InverseAffine();
    const auto poses=vehicle.world_.GeometryPoses();
    std::array<double,2> axle{};
    for (const auto name : names) {
        const bool front=name.starts_with("front");
        Wheel wheel;
        wheel.Name=name;
        wheel.Suspension=wheel.Name+"_suspension";
        wheel.Spin=wheel.Name+"_spin";
        wheel.Motor=wheel.Name+"_motor";
        wheel.Steer=front ? wheel.Name+"_steer" : "";
        wheel.Front=front;
        const auto geom=std::ranges::find(geometry,wheel.Name+"_tire",&RobotGeometry::Name);
        if (geom==geometry.end() || !vehicle.world_.Joint(wheel.Suspension) || !vehicle.world_.Joint(wheel.Spin) ||
            !vehicle.world_.SetControl(wheel.Motor,0) || (front && !vehicle.world_.SetControl(wheel.Steer,0))) {
            return Fail<VehicleSimulation>(ErrorCode::InvalidData,"Missing or invalid vehicle bindings for "+wheel.Name+".",path);
        }
        wheel.Geometry=static_cast<std::size_t>(geom-geometry.begin());
        const auto local=placement.TransformPoint(poses[wheel.Geometry].Position);
        wheel.Lateral=-local.Z;
        axle[front ? 0 : 1]+=double(local.X)/(car ? 2 : 1);
        vehicle.wheels_.push_back(std::move(wheel));
    }
    vehicle.wheelbase_=axle[0]-axle[1];
    if (!(vehicle.wheelbase_>.1)) {
        return Fail<VehicleSimulation>(ErrorCode::InvalidData,"Front wheels must sit ahead of rear wheels in the chassis +X direction.",path);
    }
    auto grip=vehicle.SetRoadGrip(vehicle.grip_);
    if (!grip) { return Result<VehicleSimulation>::Failure(grip.Error()); }
    return Result<VehicleSimulation>::Success(std::move(vehicle));
}

Result<void> VehicleSimulation::SetControls(VehicleControls controls) {
    if (!(std::abs(controls.Throttle)<=1 && std::abs(controls.Steering)<=1 && controls.Brake>=0 && controls.Brake<=1)) {
        return Fail<void>(ErrorCode::InvalidArgument,"Vehicle controls are outside their normalized ranges.");
    }
    controls_=controls;
    return Result<void>::Success();
}

Result<void> VehicleSimulation::SetDrive(VehicleDrive drive) {
    if (drive!=VehicleDrive::RearWheel && drive!=VehicleDrive::AllWheel) {
        return Fail<void>(ErrorCode::InvalidArgument,"Unknown drivetrain.");
    }
    if (drive==VehicleDrive::AllWheel && layout_!=VehicleLayout::Car) {
        return Fail<void>(ErrorCode::UnsupportedFeature,"All-wheel drive requires the four-wheel car layout.");
    }
    drive_=drive;
    return Result<void>::Success();
}

Result<void> VehicleSimulation::SetRoadGrip(double coefficient) {
    if (!(coefficient>=0 && coefficient<=3)) { return Fail<void>(ErrorCode::InvalidArgument,"Road grip must be between 0 and 3."); }
    const auto road=world_.SetSlidingFriction("road",coefficient);
    if (!road) { return road; }
    const auto& geometry=world_.Geometries();
    if (std::ranges::find(geometry,"bump",&RobotGeometry::Name)!=geometry.end()) {
        const auto bump=world_.SetSlidingFriction("bump",coefficient);
        if (!bump) { return bump; }
    }
    grip_=coefficient;
    return Result<void>::Success();
}

Result<void> VehicleSimulation::ApplyControls() {
    const bool car=layout_==VehicleLayout::Car;
    const bool all=drive_==VehicleDrive::AllWheel;
    const double throttle=controls_.Throttle*(1-controls_.Brake);
    const double driveTorque=(car ? 1700.0/(all ? 4 : 2) : 95.0)*throttle;
    const double steer=controls_.Steering*(car ? .45 : .38);
    for (const auto& wheel : wheels_) {
        if (wheel.Front) {
            // Center steering angle converted to each Ackermann wheel angle.
            const double heading=std::atan2(wheelbase_*std::tan(steer),wheelbase_-wheel.Lateral*std::tan(steer));
            if (auto result=world_.SetControl(wheel.Steer,heading); !result) { return result; }
        }
        const double spin=world_.Joint(wheel.Spin).Value().Velocity;
        const double limit=controls_.Brake*(car ? 1000.0 : 110.0);
        const double brake=std::clamp(-spin*(car ? 180 : 35),-limit,limit);
        const double torque=(!wheel.Front || all ? driveTorque : 0)+brake;
        if (auto result=world_.SetControl(wheel.Motor,torque); !result) { return result; }
    }
    if (car) { return Result<void>::Success(); }
    if (!assist_) { return world_.SetBodyTorque("chassis",{}); }

    const auto chassis=Chassis();
    const auto rotation=Mat4::Rotation(chassis.Pose.Rotation);
    const auto forward=rotation.TransformPoint({1,0,0});
    const auto up=rotation.TransformPoint({0,1,0});
    const double tilt=std::atan2(double(up.Z)*forward.X-double(up.X)*forward.Z,up.Y);
    const double lean=std::clamp(std::atan2(-Dot(chassis.LinearVelocity,forward)*chassis.AngularVelocity.Y,9.81),-.35,.35);
    const auto torque=static_cast<float>(std::clamp(1150*(lean-tilt)-160*Dot(chassis.AngularVelocity,forward),-480.,480.));
    return world_.SetBodyTorque("chassis",{forward.X*torque,forward.Y*torque,forward.Z*torque});
}

Result<void> VehicleSimulation::Step(std::size_t ticks) {
    if (ticks>10000) { return Fail<void>(ErrorCode::InvalidArgument,"A call can advance at most 10,000 fixed ticks."); }
    if (!ticks) { return world_.Step(0); }
    for (std::size_t tick=0;tick<ticks;++tick) {
        if (auto result=ApplyControls(); !result) { return result; }
        if (auto result=world_.Step(); !result) { return result; }
    }
    return Result<void>::Success();
}

void VehicleSimulation::Reset() {
    world_.Reset();
    controls_={};
}

RobotBodyState VehicleSimulation::Chassis() const { return world_.Body("chassis").Value(); }

std::vector<VehicleWheelState> VehicleSimulation::Wheels() const {
    std::vector<VehicleWheelState> result;
    result.reserve(wheels_.size());
    const auto contacts=world_.Contacts();
    for (const auto& wheel : wheels_) {
        const auto suspension=world_.Joint(wheel.Suspension).Value();
        const auto spin=world_.Joint(wheel.Spin).Value();
        double load=0;
        for (const auto& contact : contacts) {
            if (contact.First==wheel.Geometry || contact.Second==wheel.Geometry) { load+=contact.NormalForce; }
        }
        result.push_back({wheel.Name,suspension.Position,spin.Velocity,spin.ActuatorEffort,load});
    }
    return result;
}

} // namespace lv
