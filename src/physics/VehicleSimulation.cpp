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

double GroundSpeed(const RobotBodyState& body) {
    return std::hypot(double(body.LinearVelocity.X),double(body.LinearVelocity.Z));
}

// Use the actual contact point so that steering, body rotation and suspension
// travel all contribute. The fixtures use a stationary road and bump.
double ContactSpeed(const RobotBodyState& wheel,const RobotContact& contact) {
    const auto p=contact.Position, c=wheel.Pose.Position, v=wheel.LinearVelocity, w=wheel.AngularVelocity;
    const Vec3 velocity{
        v.X+w.Y*(p.Z-c.Z)-w.Z*(p.Y-c.Y),
        v.Y+w.Z*(p.X-c.X)-w.X*(p.Z-c.Z),
        v.Z+w.X*(p.Y-c.Y)-w.Y*(p.X-c.X)};
    const double normal=Dot(velocity,contact.Normal);
    return std::sqrt(std::max(0.,Dot(velocity,velocity)-normal*normal));
}

struct TireContact {
    double Load=0, RoadLoad=0, SlipSpeed=0;
};

TireContact ContactsOn(std::size_t tire,std::span<const RobotContact> contacts,
                       std::span<const RobotGeometry> geometry,const RobotBodyState* body=nullptr) {
    TireContact result;
    for (const auto& contact:contacts) {
        if (contact.First!=tire && contact.Second!=tire) { continue; }
        result.Load+=contact.NormalForce;
        const auto& other=geometry[contact.First==tire ? contact.Second : contact.First];
        if (other.Name!="road" && other.Name!="bump") { continue; }
        result.RoadLoad+=contact.NormalForce;
        if (body) { result.SlipSpeed+=contact.NormalForce*ContactSpeed(*body,contact); }
    }
    if (result.RoadLoad>0) { result.SlipSpeed/=result.RoadLoad; }
    return result;
}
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
        wheel.Radius=geom->Size.X;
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

Result<void> VehicleSimulation::ApplyControls(const RobotBodyState& chassis) {
    const bool car=layout_==VehicleLayout::Car;
    const bool all=drive_==VehicleDrive::AllWheel;
    const auto rotation=Mat4::Rotation(chassis.Pose.Rotation);
    const auto forward=rotation.TransformPoint({1,0,0});
    const double speed=Dot(chassis.LinearVelocity,forward);
    // Do not wind the driven wheels backwards while the chassis still rolls
    // forward (or vice versa). Explicit brake input also takes priority.
    changingDirection_=speed*controls_.Throttle<0 && std::abs(speed)>.12;
    const double brakeInput=std::max(controls_.Brake,changingDirection_ ? std::abs(controls_.Throttle) : 0.);
    const double driveTorque=brakeInput>0 ? 0 : (car ? 1700.0/(all ? 4 : 2) : 95.0)*controls_.Throttle;

    // A fixed-tick steering rack avoids instant lock changes on digital input.
    // Reduce commanded curvature at speed, symmetrically in both directions.
    const double lock=car ? .45 : .38;
    const double limit=std::min(lock,std::atan2(wheelbase_*(car ? 7. : 2.6),speed*speed));
    const double target=controls_.Steering*limit/lock;
    const double change=world_.TimeStep()*4;
    steering_+=std::clamp(target-steering_,-change,change);
    const double tangent=std::tan(steering_*lock);
    for (const auto& wheel : wheels_) {
        if (wheel.Front) {
            // Center steering angle converted to each Ackermann wheel angle.
            const double heading=std::atan2(wheelbase_*tangent,wheelbase_-wheel.Lateral*tangent);
            if (auto result=world_.SetControl(wheel.Steer,heading); !result) { return result; }
        }
        const double spin=world_.Joint(wheel.Spin).Value().Velocity;
        double drive=(!wheel.Front || all ? driveTorque : 0);
        double brakeLimit=brakeInput*(car ? 1000.0 : 110.0);
        if (traction_ && wheel.Radius>0) {
            // Compare tread and axle speeds in m/s near rest, where ratios
            // become singular. Account for the inside/outside track.
            const double axle=speed-wheel.Lateral*chassis.AngularVelocity.Y;
            const double tread=spin*wheel.Radius;
            const double excess=(tread-axle)*(drive<0 ? -1 : 1);
            drive*=std::clamp((1.25+.12*std::abs(axle)-excess)/.65,0.,1.);
            if (std::abs(axle)>1.) {
                brakeLimit*=std::clamp((tread/axle-.50)/.30,0.,1.);
            }
        }
        const double brake=std::clamp(-spin*(car ? 180 : 35),-brakeLimit,brakeLimit);
        if (auto result=world_.SetControl(wheel.Motor,drive+brake); !result) { return result; }
    }
    if (car) { return Result<void>::Success(); }
    if (!assist_) { return world_.SetBodyTorque("chassis",{}); }

    const auto up=rotation.TransformPoint({0,1,0});
    const double tilt=std::atan2(double(up.Z)*forward.X-double(up.X)*forward.Z,up.Y);
    const double lean=std::clamp(std::atan2(-speed*chassis.AngularVelocity.Y,9.81),-.35,.35);
    const auto torque=static_cast<float>(std::clamp(1150*(lean-tilt)-160*Dot(chassis.AngularVelocity,forward),-480.,480.));
    return world_.SetBodyTorque("chassis",{forward.X*torque,forward.Y*torque,forward.Z*torque});
}

Result<void> VehicleSimulation::Step(std::size_t ticks) {
    if (ticks>10000) { return Fail<void>(ErrorCode::InvalidArgument,"A call can advance at most 10,000 fixed ticks."); }
    if (!ticks) { return world_.Step(0); }
    auto chassis=Chassis();
    for (std::size_t tick=0;tick<ticks;++tick) {
        if (auto result=ApplyControls(chassis); !result) { return result; }
        if (auto result=world_.Step(); !result) { return result; }
        const auto next=Chassis();
        distance_+=(GroundSpeed(chassis)+GroundSpeed(next))*.5*world_.TimeStep();
        chassis=next;
    }
    return Result<void>::Success();
}

void VehicleSimulation::Reset() {
    world_.Reset();
    controls_={};
    distance_=steering_=0;
    changingDirection_=false;
}

RobotBodyState VehicleSimulation::Chassis() const { return world_.Body("chassis").Value(); }

VehicleTelemetry VehicleSimulation::Telemetry() const {
    const auto chassis=Chassis();
    const auto rotation=Mat4::Rotation(chassis.Pose.Rotation);
    VehicleTelemetry result;
    result.ForwardSpeed=Dot(chassis.LinearVelocity,rotation.TransformPoint({1,0,0}));
    result.LateralSpeed=Dot(chassis.LinearVelocity,rotation.TransformPoint({0,0,-1}));
    result.YawRate=chassis.AngularVelocity.Y;
    result.Distance=distance_;
    result.Steering=steering_;
    result.ChangingDirection=changingDirection_;
    const auto contacts=world_.Contacts();
    for (const auto& wheel:wheels_) {
        const auto load=ContactsOn(wheel.Geometry,contacts,world_.Geometries()).RoadLoad;
        result.NormalLoad+=load;
        if (load>0) { ++result.GroundedWheels; }
    }
    return result;
}

std::vector<VehicleWheelState> VehicleSimulation::Wheels() const {
    std::vector<VehicleWheelState> result;
    result.reserve(wheels_.size());
    const auto contacts=world_.Contacts();
    const auto& geometry=world_.Geometries();
    for (const auto& wheel : wheels_) {
        const auto suspension=world_.Joint(wheel.Suspension).Value();
        const auto spin=world_.Joint(wheel.Spin).Value();
        const auto body=world_.Body(geometry[wheel.Geometry].Body);
        const auto contact=ContactsOn(wheel.Geometry,contacts,geometry,body ? &body.Value() : nullptr);
        result.push_back({wheel.Name,suspension.Position,spin.Velocity,spin.ActuatorEffort,
                          contact.Load,contact.RoadLoad,contact.SlipSpeed});
    }
    return result;
}

} // namespace lv
