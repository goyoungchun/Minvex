#include <minvex/Simulation.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <stdexcept>

namespace {

using namespace lv;

void Check(bool passed, const char* message) { if (!passed) { throw std::runtime_error(message); } }

template<class Function> void Rejects(Function function) {
    try { function(); }
    catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("Expected invalid_argument.");
}

Vec3 At(float x, float z) { return {x, 0, z}; }
bool Same(Vec3 a, Vec3 b) { return a.X == b.X && a.Y == b.Y && a.Z == b.Z; }
AgentBehavior OneState(AgentAction action) {
    AgentBehavior behavior;
    behavior.States.resize(1);
    behavior.States.front().Action = action;
    return behavior;
}
void Steps(Simulation& simulation, int count) { while (count-- > 0) { simulation.Step(); } }

void CheckNavigation() {
    NavigationGrid grid({9, 7, 1, {0, 2, 0}});
    grid.SetObstacle(1, {4, 0, 1, 3});
    grid.SetObstacle(2, {4, 4, 1, 3});
    const auto start = At(1.5f, 1.5f), goal = At(7.2f, 5.75f);
    const auto path = grid.FindPath(start, goal, 0.35f);
    Check(path.Status == NavigationPathStatus::Found && !path.Waypoints.empty() && Same(path.Waypoints.back(), {goal.X, 2, goal.Z}),
          "Expected exact XZ goal across a one-cell doorway.");
    auto previous = start;
    for (const auto waypoint : path.Waypoints) {
        Check(!grid.Trace(previous, waypoint, 0.35f), "Every waypoint segment must clear obstacles.");
        previous = waypoint;
    }
    Check(grid.FindPath(start, goal, 0.51f).Status == NavigationPathStatus::Unreachable, "Oversize footprint fit a narrow doorway.");
    Check(grid.FindPath(At(-1, 1), goal, 0).Status == NavigationPathStatus::InvalidStart, "Outside start accepted.");
    Check(grid.FindPath(start, At(4.5f, 1.5f), 0).Status == NavigationPathStatus::InvalidGoal, "Occupied goal accepted.");
    Check(grid.FindPath(start, {goal.X, std::numeric_limits<float>::quiet_NaN(), goal.Z}, 0).Status ==
          NavigationPathStatus::InvalidGoal, "Nonfinite goal elevation accepted.");
    Check(grid.FindPath(start, At(1.8f, 1.7f), 0.1f).Waypoints.size() == 1, "Same-cell direct query should return the goal.");
    auto boundary = grid.Trace(start, At(10, 1.5f), 0.25f);
    Check(boundary && boundary->Kind == NavigationBlockKind::Solid && std::abs(boundary->Position.X - 3.75f) < 0.001f,
          "Trace should report the first hit before the map boundary.");

    grid.SetObstacle(3, {4, 3, 1, 1, true});
    Check(grid.FindPath(start, goal, 0.35f).Status == NavigationPathStatus::Found, "Transient occupancy must allow global routing.");
    const auto transient = grid.Trace(At(3.5f, 3.5f), At(5.5f, 3.5f), 0.35f);
    Check(transient && transient->Kind == NavigationBlockKind::Transient,
          "Transient obstacle must stop movement.");
    grid.SetObstacle(4, {4, 3, 1, 1});
    grid.SetObstacle(3, {3, 3, 1, 1, true});
    Check(!grid.RemoveObstacle(99) && grid.RemoveObstacle(3), "Obstacle removal must handle absent and moved IDs.");
    Check(grid.FindPath(start, goal, 0.35f).Status == NavigationPathStatus::Unreachable, "Removed transient removed overlapping solid.");
    Check(grid.RemoveObstacle(4) && grid.FindPath(start, goal, 0.35f).Status == NavigationPathStatus::Found,
          "Removing the final blocker did not reopen the path.");
    Rejects([&] { grid.SetObstacle(1, {9, 1, 1, 1}); });
    Check(grid.Trace(At(4.5f, 1.5f), At(4.5f, 1.5f), 0).has_value(), "Invalid replacement mutated the existing obstacle.");

    NavigationGrid corner({3, 3, 1, {}});
    corner.SetObstacle(1, {1, 0, 1, 1});
    corner.SetObstacle(2, {0, 1, 1, 1});
    Check(corner.FindPath(At(0.5f, 0.5f), At(2.5f, 2.5f), 0).Status == NavigationPathStatus::Unreachable,
          "A* cut through a diagonal corner.");

    NavigationGrid narrow({12, 10, .5f, {}});
    narrow.SetObstacle(1, {0, 3, 4, 4});
    narrow.SetObstacle(2, {6, 3, 6, 4});
    const auto entrance = At(2.5f, .75f), exit = At(2.5f, 4.25f);
    for (float radius : {.24f, .26f, .31f}) {
        const auto direct = narrow.FindPath(entrance, exit, radius);
        Check(!narrow.Trace(entrance, exit, radius) && direct.Status == NavigationPathStatus::Found &&
              direct.Waypoints.size() == 1 && Same(direct.Waypoints.back(), exit) && !direct.Blockage,
              "Use a clear centerline across a two-cell corridor.");
        const auto turn = narrow.FindPath(At(1.25f, .75f), At(3.75f, 4.25f), radius);
        Check(turn.Status == NavigationPathStatus::Found && turn.Waypoints.size() > 1,
              "Use the space between cell centers when turning into a narrow corridor.");
        auto from = At(1.25f, .75f);
        for (const auto to : turn.Waypoints) {
            Check(!narrow.Trace(from, to, radius), "A turning route failed its footprint sweep.");
            from = to;
        }
    }
    const auto noClearance = narrow.FindPath(entrance, exit, .50f);
    Check(noClearance.Status == NavigationPathStatus::Unreachable && noClearance.Blockage &&
          noClearance.Blockage->Kind == NavigationBlockKind::Solid,
          "A footprint touching both walls must not pass.");
}

void CheckBudgetAndRecovery() {
    NavigationGrid grid({16, 9, 1, {}});
    grid.SetObstacle(1, {7, 0, 1, 2});
    grid.SetObstacle(2, {7, 3, 1, 3});
    grid.SetObstacle(3, {7, 7, 1, 2});
    Simulation simulation(std::move(grid), {0.1, 3, 1});
    auto behavior = OneState(AgentAction::Move);
    const auto start = At(2.5f, 2.5f), goal = At(13.5f, 3.5f);
    const auto first = simulation.AddAgent(start, behavior);
    const auto second = simulation.AddAgent(start, behavior);
    simulation.SetGoal(first, goal);
    simulation.SetGoal(second, goal);
    const auto tick = simulation.Step();
    Check(tick.SearchNodes == 3 && tick.SearchRequests == 1 && simulation.GetAgent(first).Status == AgentStatus::Planning &&
          simulation.GetAgent(second).Status == AgentStatus::Planning, "Search must yield at the global queue-pop budget.");
    Check(Same(simulation.GetAgent(first).Position, start), "Agent moved before a pending request finished.");
    for (int i = 0; i < 100 && (simulation.GetAgent(first).Status == AgentStatus::Planning ||
                               simulation.GetAgent(second).Status == AgentStatus::Planning); ++i) {
        const auto budget = simulation.Step();
        Check(budget.SearchNodes <= 3 && budget.SearchRequests <= 1, "Search exceeded a tick budget.");
    }
    Check(simulation.GetAgent(first).Status == AgentStatus::Moving && simulation.GetAgent(second).Status == AgentStatus::Moving,
          "Queued requests did not both finish.");
    simulation.RemoveAgent(second);
    simulation.SetObstacle(4, {7, 2, 1, 1});
    const auto before = simulation.GetAgent(first).Position;
    simulation.Step();
    Check(Same(before, simulation.GetAgent(first).Position) && simulation.GetAgent(first).Blockage &&
          simulation.GetAgent(first).LastPlanReason == AgentReason::SolidBlocked, "Agent must stop and report the invalidated route.");
    for (int i = 0; i < 60 && simulation.GetAgent(first).Status == AgentStatus::Planning; ++i) {
        simulation.Step();
    }
    Check(std::ranges::any_of(simulation.RemainingPath(first), [](Vec3 p) { return p.Z > 6; }),
          "Reroute did not select the alternative doorway.");
    simulation.SetObstacle(5, {7, 6, 1, 1});
    const auto waitingAt = simulation.GetAgent(first).Position;
    bool reportedUnreachable = false;
    for (int i = 0; i < 100; ++i) {
        simulation.Step();
        reportedUnreachable |= simulation.GetAgent(first).Status == AgentStatus::Unreachable;
        Check(Same(waitingAt, simulation.GetAgent(first).Position), "Agent moved while both routes were closed.");
    }
    Check(reportedUnreachable && simulation.GetAgent(first).Goal && Same(*simulation.GetAgent(first).Goal, goal),
          "Agent must wait with its destination preserved when no route exists.");
    simulation.RemoveObstacle(4);
    Steps(simulation, 200);
    Check(simulation.GetAgent(first).Status == AgentStatus::Arrived &&
          std::abs(simulation.GetAgent(first).Position.X - goal.X) < 0.03f, "Opening a doorway did not resume the original trip.");
}

void CheckTransientAndStuck() {
    Simulation simulation(NavigationGrid({12, 3, 1, {}}), {0.1, 256, 8});
    const auto start = At(1.5f, 1.5f);
    auto motion = AgentMotion{};
    motion.StuckSeconds = 0.3;
    const auto id = simulation.AddAgent(start, OneState(AgentAction::Move), motion);
    simulation.SetGoal(id, At(10.5f, 1.5f));
    simulation.SetObstacle(1, {4, 0, 1, 3, true});
    Steps(simulation, 25);
    const auto blocked = simulation.GetAgent(id);
    Check(blocked.Status == AgentStatus::Blocked && blocked.Position.X < 3.75f && blocked.Blockage &&
          blocked.Blockage->Kind == NavigationBlockKind::Transient, "Transient must stop the agent without losing its route.");
    const auto stats = simulation.Step();
    Check(stats.SearchRequests == 0 && Same(simulation.GetAgent(id).Position, blocked.Position),
          "Transient stop must hold still and avoid re-searching every tick.");
    simulation.RemoveObstacle(1);
    simulation.Step();
    Check(simulation.GetAgent(id).Status == AgentStatus::Moving && simulation.GetAgent(id).Position.X > blocked.Position.X,
          "Removing transient obstacle did not resume the current route.");

    simulation.ResetAgent(id);
    simulation.SetGoal(id, At(10.5f, 1.5f));
    simulation.Step();
    for (int i = 0; i < 4; ++i) {
        simulation.ReportPosition(id, start);
        simulation.Step();
    }
    Check(simulation.GetAgent(id).Status == AgentStatus::Stuck && simulation.GetAgent(id).LastReason == AgentReason::NoProgress,
          "Rejected motion must be reported as stuck even with a valid path.");
    Steps(simulation, 120);
    Check(simulation.GetAgent(id).Status == AgentStatus::Arrived, "Agent did not retry following observed stagnation.");

    Simulation precise(NavigationGrid({3, 3, 1, {8192, 0, 8192}}), {0.001, 10, 1});
    motion.Speed = 0.01f;
    motion.ArrivalTolerance = 0;
    const auto slow = precise.AddAgent(At(8193.5f, 8193.5f), OneState(AgentAction::Move), motion);
    precise.SetGoal(slow, At(8193.502f, 8193.5f));
    Steps(precise, 300);
    Check(precise.GetAgent(slow).Status == AgentStatus::Arrived, "Sub-float movement was lost between ticks.");
}

void CheckBehavior() {
    Simulation simulation(NavigationGrid({12, 12, 1, {}}), {0.1, 256, 8});
    auto behavior = OneState(AgentAction::Wait);
    behavior.States.resize(4);
    behavior.States[1].Action = AgentAction::Move;
    behavior.States[1].Target = At(3.5f, 1.5f);
    behavior.States[2].Action = AgentAction::Patrol;
    behavior.States[2].PatrolPoints = {At(3.5f, 3.5f), At(8.5f, 3.5f)};
    behavior.States[2].DwellSeconds = 0.2;
    AgentCondition signal{AgentConditionKind::Signal};
    AgentCondition arrived{AgentConditionKind::Status};
    AgentCondition elapsed{AgentConditionKind::Elapsed, 0.3};
    behavior.Transitions = {{0, 3, 0, {signal}}, {0, 1, 10, {signal, elapsed}}, {0, 3, 10, {signal, elapsed}},
                            {1, 2, 0, {arrived}}};
    const auto id = simulation.AddAgent(At(1.5f, 1.5f), behavior);
    Steps(simulation, 2);
    simulation.SetSignal(id, 0, true);
    simulation.Step();
    Check(simulation.GetAgent(id).State == 1 && simulation.GetAgent(id).LastTransition == 1,
          "FSM must check all conditions and use priority then declaration order.");
    Steps(simulation, 30);
    Check(simulation.GetAgent(id).State == 2 && simulation.GetAgent(id).Goal && simulation.GetAgent(id).Goal->X == 8.5f,
          "An arrival transition must lead into patrol and advance to the next waypoint.");
    simulation.ResetAgent(id);
    simulation.Step();
    Check(simulation.GetAgent(id).State == 0 && !simulation.GetAgent(id).LastTransition, "Reset did not clear FSM signals.");

    auto wander = OneState(AgentAction::Wander);
    wander.States.front().WanderRadius = 4;
    const auto a = simulation.AddAgent(At(5.5f, 5.5f), wander);
    const auto b = simulation.AddAgent(At(5.5f, 5.5f), wander);
    for (int i = 0; i < 100; ++i) {
        simulation.Step();
        const auto& left = simulation.GetAgent(a);
        const auto& right = simulation.GetAgent(b);
        Check(Same(left.Position, right.Position) && left.Status == right.Status && left.Goal.has_value() == right.Goal.has_value(),
              "Independent seeded runs diverged.");
        if (left.Goal) {
            Check(Same(*left.Goal, *right.Goal) && std::hypot(left.Goal->X - 5.5f, left.Goal->Z - 5.5f) <= 4,
                  "Wander target differed or left its designated region.");
        }
    }
    wander.States.front().WanderRadius = 0.1f;
    const auto noCandidate = simulation.AddAgent(At(5.5f, 5.5f), wander);
    simulation.Step();
    Check(simulation.GetAgent(noCandidate).Status == AgentStatus::NoWanderGoal && !simulation.GetAgent(noCandidate).Goal,
          "A restricted wander must wait when there is no distinct target.");
}

} // namespace

int main() {
    try {
        CheckNavigation();
        CheckBudgetAndRecovery();
        CheckTransientAndStuck();
        CheckBehavior();
        std::puts("Verified navigation, search budget, state transitions, patrol, seeded wander, obstacles and recovery.");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
