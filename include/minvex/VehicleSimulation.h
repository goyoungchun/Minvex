#pragma once

#include <minvex/RobotSimulation.h>

namespace lv {

enum class VehicleLayout { Car, Motorcycle };
enum class VehicleDrive { RearWheel, AllWheel };

struct VehicleControls {
    double Throttle = 0; // -1 (reverse) to 1 (forward).
    double Steering = 0; // -1 (right) to 1 (left).
    double Brake = 0;    // 0 to 1, all wheels.
};

struct VehicleWheelState {
    std::string Name;
    double SuspensionTravel = 0; // Metres up from the model reference position.
    double SpinRate = 0;         // rad/s.
    double MotorTorque = 0;      // N m including the brake command.
    double NormalLoad = 0;       // Newtons across all contacts on this wheel.
};

// Fixed-step wheeled dynamics. The MJCF owns wheel geometry, mass, inertia,
// spring/damper/limit settings and contact parameters. See API.md for binding names.
class VehicleSimulation final {
public:
    static Result<VehicleSimulation> Load(const std::filesystem::path& model, VehicleLayout layout);
    Result<void> SetControls(VehicleControls controls);
    Result<void> SetDrive(VehicleDrive drive);
    Result<void> SetRoadGrip(double coefficient);
    void SetBalanceAssist(bool enabled) noexcept { assist_=enabled; }
    Result<void> Step(std::size_t ticks = 1);
    void Reset();

    VehicleLayout Layout() const noexcept { return layout_; }
    VehicleDrive Drive() const noexcept { return drive_; }
    bool BalanceAssist() const noexcept { return assist_; }
    double RoadGrip() const noexcept { return grip_; }
    const RobotSimulation& World() const noexcept { return world_; }
    RobotBodyState Chassis() const;
    std::vector<VehicleWheelState> Wheels() const;

private:
    struct Wheel {
        std::string Name, Spin, Suspension, Motor, Steer;
        std::size_t Geometry;
        bool Front;
        double Lateral; // Positive toward the vehicle's left.
    };
    VehicleSimulation(RobotSimulation world, VehicleLayout layout) : world_(std::move(world)),layout_(layout) {}
    Result<void> ApplyControls();

    RobotSimulation world_;
    VehicleLayout layout_;
    VehicleDrive drive_=VehicleDrive::RearWheel;
    VehicleControls controls_;
    std::vector<Wheel> wheels_;
    bool assist_=true;
    double grip_=.95, wheelbase_=1;
};

} // namespace lv
