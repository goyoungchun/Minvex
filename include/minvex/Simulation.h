#pragma once

#include <minvex/Math.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace lv {

inline constexpr int MaxNavigationSide = 256;
inline constexpr std::size_t MaxNavigationObstacles = 1024;
inline constexpr std::size_t MaxSimulationAgents = 128;
inline constexpr std::size_t MaxSimulationStates = 64;
inline constexpr std::size_t MaxSimulationTransitions = 256;
inline constexpr std::size_t MaxSimulationWaypoints = 256;
inline constexpr unsigned MaxSimulationSignals = 64;
inline constexpr unsigned MaxWanderAttempts = 64;

struct NavigationLayout {
    int Width = 1, Depth = 1;
    float CellSize = 1;
    Vec3 Origin{}; // Lower X/Z corner; Y is the elevation of the whole grid.
};
using NavigationObstacleId = std::uint32_t;
enum class NavigationBlockKind { Boundary, Solid, Transient };
struct NavigationObstacle {
    int X = 0, Z = 0, Width = 1, Depth = 1; // A rectangle of whole cells.
    bool Transient = false; // Stops movement; global path searches ignore it.
    bool operator==(const NavigationObstacle&) const = default;
};
struct NavigationBlock {
    Vec3 Position; // First blocked position of the agent center.
    NavigationBlockKind Kind;
};
enum class NavigationPathStatus { Found, InvalidStart, InvalidGoal, Unreachable };
struct NavigationPath {
    NavigationPathStatus Status = NavigationPathStatus::Unreachable;
    std::vector<Vec3> Waypoints; // Excludes the start. Ends at the exact goal XZ on the grid plane.
    std::optional<NavigationBlock> Blockage; // Blocked endpoint or first solid hit on the direct segment if no route was found.
};

class NavigationGrid {
public:
    explicit NavigationGrid(NavigationLayout layout);
    const NavigationLayout& Layout() const noexcept { return layout_; }
    void SetObstacle(NavigationObstacleId id, NavigationObstacle obstacle);
    bool RemoveObstacle(NavigationObstacleId id);
    // Sweeps a square footprint on XZ. Contact with blocked cells counts as obstruction.
    std::optional<NavigationBlock> Trace(Vec3 from, Vec3 to, float radius, bool includeTransient = true) const;
    // Synchronous A* query. Uses the solid grid only.
    NavigationPath FindPath(Vec3 start, Vec3 goal, float radius) const;

private:
    friend class Simulation;
    struct Cell { unsigned Solid = 0, Transient = 0; };
    struct Entry { NavigationObstacleId Id; NavigationObstacle Obstacle; };
    void Count(NavigationObstacle obstacle, int delta);
    NavigationLayout layout_;
    std::vector<Cell> cells_;
    std::vector<Entry> obstacles_;
    std::uint64_t solidRevision_ = 0;
};

using SimulationAgentId = std::uint64_t;
enum class AgentAction { Wait, Move, Patrol, Wander };
enum class AgentStatus { Idle, Planning, Moving, Arrived, Blocked, Unreachable, InvalidStart, InvalidGoal, Stuck, NoWanderGoal };
enum class AgentReason {
    None, StateEntered, GoalChanged, PathFound, GoalReached, SolidBlocked, TransientBlocked,
    ObstacleCleared, NoPath, InvalidStart, InvalidGoal, NoProgress, NoWanderGoal, Retry
};
enum class AgentConditionKind { Elapsed, Status, Signal };
struct AgentCondition {
    AgentConditionKind Kind = AgentConditionKind::Elapsed;
    double Seconds = 0;
    AgentStatus Status = AgentStatus::Arrived;
    unsigned Signal = 0; // Index within the agent's persistent Boolean signals.
    bool Value = true;
};
struct AgentTransition {
    std::size_t From = 0, To = 0; // State indices.
    int Priority = 0; // Higher wins, then declaration order.
    std::vector<AgentCondition> All; // All must hold. Empty means unconditional.
};
struct AgentState {
    AgentAction Action = AgentAction::Wait;
    // Move: fixed destination when present, otherwise the latest SetGoal value.
    // Wander: center when present, otherwise the position on state entry.
    std::optional<Vec3> Target;
    std::vector<Vec3> PatrolPoints;
    float WanderRadius = 4;
    unsigned WanderAttempts = 8;
    double DwellSeconds = 0; // Pause after reaching a patrol or random target.
};
struct AgentBehavior {
    std::vector<AgentState> States;
    std::vector<AgentTransition> Transitions;
    std::size_t InitialState = 0;
};
struct AgentMotion {
    float Radius = 0.25f;
    float Speed = 2; // m/s
    float TurnSpeed = 6; // rad/s; zero holds heading. +Z is heading zero.
    float ArrivalTolerance = 0.02f;
    double RetrySeconds = 0.75;
    double StuckSeconds = 1;
    std::uint32_t Seed = 1;
};
struct SimulationOptions {
    double TickSeconds = 1.0 / 60.0;
    unsigned NodesPerTick = 256;
    unsigned RequestsPerTick = 8;
};
struct SimulationTick {
    unsigned SearchNodes = 0, SearchRequests = 0;
};
struct AgentSnapshot {
    Vec3 Position{};
    float Heading = 0;
    std::size_t State = 0;
    double StateSeconds = 0;
    AgentStatus Status = AgentStatus::Idle;
    AgentReason LastReason = AgentReason::None;
    AgentReason LastPlanReason = AgentReason::None;
    std::optional<std::size_t> LastTransition; // Index in AgentBehavior::Transitions.
    std::optional<Vec3> Goal;
    std::optional<NavigationBlock> Blockage;
    float Speed = 0; // Actual displacement / tick, using a report if provided.
};

// Owns the grid and behavior copies. Use on one calling thread; no rendering or Scene dependency.
class Simulation {
public:
    explicit Simulation(NavigationGrid grid, SimulationOptions options = {});
    ~Simulation();
    Simulation(const Simulation&) = delete;
    Simulation& operator=(const Simulation&) = delete;

    SimulationAgentId AddAgent(Vec3 start, AgentBehavior behavior, AgentMotion motion = {});
    void RemoveAgent(SimulationAgentId id);
    void SetGoal(SimulationAgentId id, Vec3 goal); // Used by a Move state without a fixed target.
    void SetSignal(SimulationAgentId id, unsigned signal, bool value);
    // Optional actual position after applying the previous output. Supply before the next Step.
    void ReportPosition(SimulationAgentId id, Vec3 position);
    void ResetAgent(SimulationAgentId id); // Restore starting position, initial state, goal/signals and RNG.
    void SetObstacle(NavigationObstacleId id, NavigationObstacle obstacle);
    bool RemoveObstacle(NavigationObstacleId id);
    const NavigationGrid& Grid() const noexcept;
    // Borrowed snapshot, valid until the next Simulation mutation.
    const AgentSnapshot& GetAgent(SimulationAgentId id) const;
    // Borrowed view; invalidated by any Simulation mutation. Copy for persistence.
    std::span<const Vec3> RemainingPath(SimulationAgentId id) const;
    double TickSeconds() const noexcept;
    SimulationTick Step();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace lv
