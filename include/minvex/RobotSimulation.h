#pragma once

#include <minvex/Math.h>
#include <minvex/Result.h>

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lv {

enum class RobotGeometryKind { Plane, Sphere, Capsule, Cylinder, Box, Other };

struct RobotGeometry {
    std::string Name, Body;
    RobotGeometryKind Kind = RobotGeometryKind::Other;
    // Box half-extents are Y-up. Sphere uses X=radius. Capsule and cylinder
    // use X=radius, Y=half-length of the cylindrical section, with local Y axial.
    Vec3 Size;
    std::array<float,4> Color;
};

struct RobotJointState {
    double Position = 0, Velocity = 0, ActuatorEffort = 0; // rad or m, per second, N m or N
    std::optional<std::array<double,2>> Limits;
};

struct RobotBodyState {
    Transform Pose;
    Vec3 LinearVelocity, AngularVelocity; // World metres/s and radians/s, Y-up.
};

struct RobotContact {
    std::size_t First = 0, Second = 0; // Geometry indices.
    Vec3 Position, Normal; // World metres, normal from First to Second, Y-up.
    double Separation = 0, NormalForce = 0; // Metres and newtons.
};

// CPU simulation with exclusive model/data ownership. Use an instance from one
// thread at a time. Renderers can consume the copied Y-up snapshots independently.
class RobotSimulation final {
public:
    static Result<RobotSimulation> Load(const std::filesystem::path& model);
    ~RobotSimulation();
    RobotSimulation(RobotSimulation&&) noexcept;
    RobotSimulation& operator=(RobotSimulation&&) noexcept;
    RobotSimulation(const RobotSimulation&) = delete;
    RobotSimulation& operator=(const RobotSimulation&) = delete;

    double Time() const noexcept;
    double TimeStep() const noexcept;
    // Named scalar or multi-input actuator, in the model's control units.
    Result<void> SetControl(std::string_view actuator, double value, std::size_t input = 0);
    Result<void> SetMocapPosition(std::string_view body, Vec3 position);
    Result<void> SetBodyTorque(std::string_view body, Vec3 torque); // Persistent world N m until replaced or reset.
    Result<void> SetSlidingFriction(std::string_view geometry, double coefficient);
    Result<RobotBodyState> Body(std::string_view name) const;
    Result<RobotJointState> Joint(std::string_view name) const; // Hinge or slide.
    // Zero ticks refreshes position and contact snapshots after input changes.
    Result<void> Step(std::size_t ticks = 1);
    void Reset();
    const std::vector<RobotGeometry>& Geometries() const noexcept;
    std::vector<Transform> GeometryPoses() const;
    std::vector<RobotContact> Contacts() const;

private:
    struct State;
    explicit RobotSimulation(std::unique_ptr<State> state);
    std::unique_ptr<State> state_;
};

} // namespace lv
