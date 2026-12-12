#pragma once

#include <minvex/RobotSimulation.h>

namespace lv {

enum class VehicleLayout { Car, Motorcycle };
enum class VehicleDrive { RearWheel, AllWheel };

struct VehicleControls {
    double Throttle = 0; // -1 (reverse) to 1 (forward).
    double Steering = 0; // -1 (right) to 1 (left).
    double Brake = 0;    // 0 to 1, all wheels. Positive input suppresses drive torque.
};

struct VehicleWheelState {
    std::string Name;
    double SuspensionTravel = 0; // Metres up from the model reference position.
    double SpinRate = 0;         // rad/s.
    double MotorTorque = 0;      // N m including the brake command.
    double NormalLoad = 0;       // Newtons across all contacts on this wheel.
    double RoadLoad = 0;         // Subset on road and bump, in newtons.
    // Load-weighted tangential speed against a stationary road or bump, in m/s.
    // Zero when unloaded or when the tire's MJCF body has no name.
    double SlipSpeed = 0;
};

struct VehicleTelemetry {
    double ForwardSpeed = 0; // m/s along chassis +X. Reverse is negative.
    double LateralSpeed = 0; // m/s along chassis -Z (left).
    double YawRate = 0;      // rad/s about world +Y (left turn positive).
    double Distance = 0;     // Horizontal path length in metres since Reset, including reverse.
    double NormalLoad = 0;   // Combined wheel load on road and bump (N).
    std::size_t GroundedWheels = 0; // Wheels with positive RoadLoad on this tick.
    double Steering = 0;     // Applied centre angle divided by full lock, before Ackermann correction.
    bool ChangingDirection = false; // Opposite throttle is currently braking all wheels.
};

// Fixed-step wheeled dynamics. The MJCF owns wheel geometry, mass, inertia,
// spring/damper/limit settings and contact parameters. See API.md for binding names.
class VehicleSimulation final {
public:
    static Result<VehicleSimulation> Load(const std::filesystem::path& model, VehicleLayout layout);
    // Opposite throttle brakes above 0.12 m/s before driving in reverse.
    // Steering slews at four normalized units/s and reduces lock at speed.
    Result<void> SetControls(VehicleControls controls);
    Result<void> SetDrive(VehicleDrive drive);
    Result<void> SetRoadGrip(double coefficient);
    // Modulate wheel torque to limit spin and lock. Enabled by default.
    void SetTractionAssist(bool enabled) noexcept { traction_=enabled; }
    void SetBalanceAssist(bool enabled) noexcept { assist_=enabled; }
    Result<void> Step(std::size_t ticks = 1);
    void Reset(); // Keeps drive, grip and assists. Clears controls and travel.

    VehicleLayout Layout() const noexcept { return layout_; }
    VehicleDrive Drive() const noexcept { return drive_; }
    bool BalanceAssist() const noexcept { return assist_; }
    bool TractionAssist() const noexcept { return traction_; }
    double RoadGrip() const noexcept { return grip_; }
    const RobotSimulation& World() const noexcept { return world_; }
    RobotBodyState Chassis() const;
    VehicleTelemetry Telemetry() const;
    std::vector<VehicleWheelState> Wheels() const;

private:
    struct Wheel {
        std::string Name, Spin, Suspension, Motor, Steer;
        std::size_t Geometry;
        bool Front;
        double Lateral; // Positive toward the vehicle's left.
        double Radius;  // Nominal rolling radius in metres.
    };
    VehicleSimulation(RobotSimulation world, VehicleLayout layout) : world_(std::move(world)),layout_(layout) {}
    Result<void> ApplyControls(const RobotBodyState& chassis);

    RobotSimulation world_;
    VehicleLayout layout_;
    VehicleDrive drive_=VehicleDrive::RearWheel;
    VehicleControls controls_;
    std::vector<Wheel> wheels_;
    bool assist_=true, traction_=true, changingDirection_=false;
    double grip_=.95, wheelbase_=1;
    double steering_=0, distance_=0;
};

} // namespace lv
