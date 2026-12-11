#include "NavigationSearch.h"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <deque>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace lv {
namespace {

bool InRange(double value, double min, double max) { return value >= min && value <= max; }

void ValidateBehavior(const NavigationLayout& layout, const AgentBehavior& behavior, const AgentMotion& motion) {
    detail::ValidateNavigationRadius(layout, motion.Radius);
    if (!InRange(motion.Speed, 0.001, 1000) || !InRange(motion.TurnSpeed, 0, 1000) ||
        !InRange(motion.ArrivalTolerance, 0, 0.25 * layout.CellSize) ||
        !InRange(motion.RetrySeconds, 0.001, 3600) || !InRange(motion.StuckSeconds, 0.001, 3600)) {
        throw std::invalid_argument("Invalid simulation motion settings.");
    }
    if (behavior.States.size() > MaxSimulationStates || behavior.Transitions.size() > MaxSimulationTransitions) {
        throw std::length_error("Simulation behavior exceeds state or transition limits.");
    }
    if (behavior.InitialState >= behavior.States.size()) { throw std::invalid_argument("Invalid initial state."); }
    for (const auto& state : behavior.States) {
        if (state.PatrolPoints.size() > MaxSimulationWaypoints) {
            throw std::length_error("Too many patrol waypoints.");
        }
        if (state.Action < AgentAction::Wait || state.Action > AgentAction::Wander ||
            (state.Target && !detail::FinitePosition(*state.Target)) ||
            !std::ranges::all_of(state.PatrolPoints, detail::FinitePosition) ||
            (state.Action == AgentAction::Patrol && state.PatrolPoints.empty()) ||
            !InRange(state.DwellSeconds, 0, 3600) ||
            (state.Action == AgentAction::Wander &&
             (!InRange(state.WanderRadius, 0.001, 1'000'000) ||
              !state.WanderAttempts || state.WanderAttempts > MaxWanderAttempts))) {
            throw std::invalid_argument("Invalid simulation state.");
        }
    }
    for (const auto& transition : behavior.Transitions) {
        if (transition.From >= behavior.States.size() || transition.To >= behavior.States.size() ||
            transition.All.size() > 16) {
            throw std::invalid_argument("Invalid simulation transition.");
        }
        for (const auto& condition : transition.All) {
            if (condition.Kind < AgentConditionKind::Elapsed || condition.Kind > AgentConditionKind::Signal ||
                (condition.Kind == AgentConditionKind::Elapsed && !InRange(condition.Seconds, 0, 3600)) ||
                (condition.Kind == AgentConditionKind::Signal && condition.Signal >= MaxSimulationSignals) ||
                (condition.Kind == AgentConditionKind::Status &&
                 (condition.Status < AgentStatus::Idle || condition.Status > AgentStatus::NoWanderGoal))) {
                throw std::invalid_argument("Invalid simulation transition condition.");
            }
        }
    }
}

std::uint32_t NextRandom(std::uint32_t& state) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

} // namespace

struct Simulation::Impl {
    struct Agent {
        SimulationAgentId Id;
        Vec3 Start;
        AgentBehavior Behavior;
        AgentMotion Motion;
        AgentSnapshot Snapshot{};
        std::bitset<MaxSimulationSignals> Signals;
        std::optional<Vec3> UserGoal, CandidateGoal, Report;
        Vec3 WanderCenter{}, MotionStart{};
        std::vector<Vec3> Path;
        std::size_t Next = 0, PatrolIndex = 0;
        double Delay = 0, NoProgressTime = 0, UnspentDistance = 0;
        std::uint64_t PlanRevision = 0;
        std::uint32_t Random = 1;
        unsigned Attempts = 0;
        bool HoldMotion = false;

        const AgentState& State() const { return Behavior.States[Snapshot.State]; }
        void Status(AgentStatus status, AgentReason reason) {
            Snapshot.Status = status;
            Snapshot.LastReason = reason;
        }
        void ClearPath() { Path.clear(); Next = 0; UnspentDistance = 0; }
    };

    NavigationGrid Grid;
    SimulationOptions Options;
    std::vector<Agent> Agents;
    std::deque<SimulationAgentId> Requests;
    std::optional<detail::NavigationSearch> Search;
    SimulationAgentId SearchId = 0, NextId = 1;

    Impl(NavigationGrid grid, SimulationOptions options) : Grid(std::move(grid)), Options(options) {}

    Agent& Get(SimulationAgentId id) {
        const auto found = std::ranges::find(Agents, id, &Agent::Id);
        if (found == Agents.end()) { throw std::invalid_argument("Unknown simulation agent."); }
        return *found;
    }

    Vec3 OnFloor(Vec3 point) const {
        if (!detail::FinitePosition(point)) { throw std::invalid_argument("Invalid simulation position."); }
        point.Y = Grid.Layout().Origin.Y;
        return point;
    }

    void Cancel(SimulationAgentId id) {
        std::erase(Requests, id);
        if (SearchId == id) { Search.reset(); SearchId = 0; }
    }

    void Enter(Agent& agent, std::size_t state, std::optional<std::size_t> transition = {}) {
        Cancel(agent.Id);
        agent.ClearPath();
        agent.Snapshot.State = state;
        agent.Snapshot.StateSeconds = 0;
        agent.Snapshot.LastTransition = transition;
        agent.Snapshot.LastPlanReason = AgentReason::None;
        agent.Snapshot.Goal.reset();
        agent.CandidateGoal.reset();
        agent.Snapshot.Blockage.reset();
        agent.Status(AgentStatus::Idle, AgentReason::StateEntered);
        agent.Delay = agent.NoProgressTime = 0;
        agent.PatrolIndex = agent.Attempts = 0;
        agent.WanderCenter = agent.State().Target.value_or(agent.Snapshot.Position);
    }

    void Reset(Agent& agent) {
        agent.Snapshot = {};
        agent.Snapshot.Position = agent.MotionStart = agent.Start;
        agent.Signals.reset();
        agent.UserGoal.reset();
        agent.Report.reset();
        // Xorshift32's zero state is absorbing.
        agent.Random = agent.Motion.Seed ? agent.Motion.Seed : 0x9e3779b9u;
        Enter(agent, agent.Behavior.InitialState);
    }

    bool Matches(const Agent& agent, const AgentCondition& condition) const {
        switch (condition.Kind) {
        case AgentConditionKind::Elapsed: return agent.Snapshot.StateSeconds >= condition.Seconds;
        case AgentConditionKind::Status: return agent.Snapshot.Status == condition.Status;
        case AgentConditionKind::Signal: return agent.Signals[condition.Signal] == condition.Value;
        }
        return false;
    }

    void Transition(Agent& agent) {
        const auto& transitions = agent.Behavior.Transitions;
        std::optional<std::size_t> best;
        for (std::size_t i = 0; i < transitions.size(); ++i) {
            const auto& t = transitions[i];
            if (t.From != agent.Snapshot.State || (best && transitions[*best].Priority >= t.Priority)) { continue; }
            if (std::ranges::all_of(t.All, [&](const auto& condition) { return Matches(agent, condition); })) { best = i; }
        }
        if (best) { Enter(agent, transitions[*best].To, best); }
    }

    void Queue(Agent& agent, AgentReason reason) {
        Requests.push_back(agent.Id);
        agent.ClearPath();
        agent.NoProgressTime = 0;
        agent.Snapshot.LastPlanReason = reason;
        agent.HoldMotion = reason == AgentReason::SolidBlocked;
        agent.Status(AgentStatus::Planning, reason);
    }

    void Observe(Agent& agent) {
        auto& snapshot = agent.Snapshot;
        if (!agent.Report) { agent.NoProgressTime = 0; return; }
        const auto actual = *std::exchange(agent.Report, {});
        const double intended = detail::DistanceXZ(agent.MotionStart, snapshot.Position);
        const double dx = double(snapshot.Position.X) - agent.MotionStart.X;
        const double dz = double(snapshot.Position.Z) - agent.MotionStart.Z;
        const double progress = (double(actual.X) - agent.MotionStart.X) * dx +
                                (double(actual.Z) - agent.MotionStart.Z) * dz;
        snapshot.Speed = static_cast<float>(std::min(double(std::numeric_limits<float>::max()),
                     detail::DistanceXZ(agent.MotionStart, actual) / Options.TickSeconds));
        snapshot.Position = actual;
        if (intended > 0 && progress < 0.1 * intended * intended) {
            agent.NoProgressTime += Options.TickSeconds;
            if (agent.NoProgressTime >= agent.Motion.StuckSeconds && snapshot.Goal &&
                (snapshot.Status == AgentStatus::Moving || snapshot.Status == AgentStatus::Arrived)) {
                agent.ClearPath();
                agent.Delay = agent.Motion.RetrySeconds;
                agent.PlanRevision = Grid.solidRevision_;
                agent.Status(AgentStatus::Stuck, AgentReason::NoProgress);
            }
        } else {
            agent.NoProgressTime = 0;
            // An integration may report that a requested final step did not arrive.
            if (snapshot.Status == AgentStatus::Arrived && snapshot.Goal &&
                detail::DistanceXZ(actual, *snapshot.Goal) > agent.Motion.ArrivalTolerance &&
                (agent.Path.empty() || agent.Next >= agent.Path.size())) {
                agent.Status(AgentStatus::Idle, AgentReason::Retry);
            }
        }
        // Keep executing the last segment until its reported arrival is confirmed.
        if (snapshot.Status == AgentStatus::Arrived && snapshot.Goal &&
            detail::DistanceXZ(actual, *snapshot.Goal) > agent.Motion.ArrivalTolerance && !agent.Path.empty()) {
            agent.Next = agent.Path.size() - 1;
            agent.Status(AgentStatus::Moving, AgentReason::PathFound);
        }
    }

    std::optional<Vec3> WanderTarget(Agent& agent) {
        const auto& layout = Grid.Layout();
        const auto& state = agent.State();
        const auto limits = [&](float center, float origin, int size) {
            const double base = (double(center) - origin) / layout.CellSize - 0.5;
            const double radius = double(state.WanderRadius) / layout.CellSize;
            return std::pair(static_cast<int>(std::clamp(std::ceil(base - radius), 0.0, double(size))),
                             static_cast<int>(std::clamp(std::floor(base + radius), -1.0, double(size - 1))));
        };
        const auto [minX, maxX] = limits(agent.WanderCenter.X, layout.Origin.X, layout.Width);
        const auto [minZ, maxZ] = limits(agent.WanderCenter.Z, layout.Origin.Z, layout.Depth);
        if (minX > maxX || minZ > maxZ) { return {}; }
        while (agent.Attempts < state.WanderAttempts) {
            ++agent.Attempts;
            const int x = minX + static_cast<int>(NextRandom(agent.Random) % unsigned(maxX - minX + 1));
            const int z = minZ + static_cast<int>(NextRandom(agent.Random) % unsigned(maxZ - minZ + 1));
            const auto point = detail::CellCenter(layout, x, z);
            if (detail::DistanceXZ(point, agent.WanderCenter) <= state.WanderRadius &&
                detail::DistanceXZ(point, agent.Snapshot.Position) > agent.Motion.ArrivalTolerance &&
                !Grid.Trace(point, point, agent.Motion.Radius, false)) { return point; }
        }
        return {};
    }

    void SelectGoal(Agent& agent) {
        auto& snapshot = agent.Snapshot;
        const auto& state = agent.State();
        switch (state.Action) {
        case AgentAction::Wait: return;
        case AgentAction::Move: snapshot.Goal = state.Target ? state.Target : agent.UserGoal; break;
        case AgentAction::Patrol: snapshot.Goal = state.PatrolPoints[agent.PatrolIndex]; break;
        case AgentAction::Wander:
            snapshot.Goal.reset();
            agent.CandidateGoal = WanderTarget(agent);
            if (agent.CandidateGoal) { Queue(agent, AgentReason::GoalChanged); return; }
            break;
        }
        if (snapshot.Goal) {
            snapshot.Goal->Y = Grid.Layout().Origin.Y;
            Queue(agent, AgentReason::GoalChanged);
        } else if (state.Action == AgentAction::Wander) {
            agent.Attempts = 0;
            agent.Delay = agent.Motion.RetrySeconds;
            agent.PlanRevision = Grid.solidRevision_;
            agent.Status(AgentStatus::NoWanderGoal, AgentReason::NoWanderGoal);
        }
    }

    void Prepare(Agent& agent) {
        agent.HoldMotion = false;
        Observe(agent);
        agent.Snapshot.StateSeconds += Options.TickSeconds;
        Transition(agent);
        auto& snapshot = agent.Snapshot;
        if (agent.Delay > 0) { agent.Delay = std::max(0.0, agent.Delay - Options.TickSeconds); }
        using enum AgentStatus;
        switch (snapshot.Status) {
        case Idle:
            SelectGoal(agent);
            return;
        case Planning:
            return;
        case Moving:
        case Blocked:
            if (agent.PlanRevision == Grid.solidRevision_) { return; }
            agent.PlanRevision = Grid.solidRevision_;
            {
                auto from = snapshot.Position;
                for (std::size_t i = agent.Next; i < agent.Path.size(); ++i) {
                    if (auto block = Grid.Trace(from, agent.Path[i], agent.Motion.Radius, false)) {
                        snapshot.Blockage = block;
                        Queue(agent, AgentReason::SolidBlocked);
                        return;
                    }
                    from = agent.Path[i];
                }
            }
            return;
        case Arrived:
            if (agent.State().Action == AgentAction::Move || agent.Delay > 0) { return; }
            if (agent.State().Action == AgentAction::Patrol) {
                agent.PatrolIndex = (agent.PatrolIndex + 1) % agent.State().PatrolPoints.size();
            }
            agent.Attempts = 0;
            SelectGoal(agent);
            return;
        case NoWanderGoal:
            if (agent.Delay == 0 || agent.PlanRevision != Grid.solidRevision_) { SelectGoal(agent); }
            return;
        case Unreachable:
        case InvalidStart:
        case InvalidGoal:
        case Stuck:
            if (agent.Delay == 0 || agent.PlanRevision != Grid.solidRevision_) {
                if (agent.State().Action == AgentAction::Wander && snapshot.Status != InvalidStart) {
                    if (snapshot.Status == Stuck) { agent.Attempts = 0; }
                    SelectGoal(agent);
                } else {
                    Queue(agent, AgentReason::Retry);
                }
            }
            return;
        }
    }

    void FinishSearch(Agent& agent, NavigationPath path) {
        using enum NavigationPathStatus;
        agent.PlanRevision = Grid.solidRevision_;
        switch (path.Status) {
        case Found:
            agent.Path = std::move(path.Waypoints);
            agent.Next = 0;
            if (agent.CandidateGoal) {
                agent.Snapshot.Goal = std::exchange(agent.CandidateGoal, {});
            }
            if (!agent.HoldMotion) { agent.Snapshot.Blockage.reset(); }
            agent.Status(AgentStatus::Moving, AgentReason::PathFound);
            return;
        case Unreachable: agent.Status(AgentStatus::Unreachable, AgentReason::NoPath); break;
        case InvalidStart: agent.Status(AgentStatus::InvalidStart, AgentReason::InvalidStart); break;
        case InvalidGoal: agent.Status(AgentStatus::InvalidGoal, AgentReason::InvalidGoal); break;
        }
        if (!agent.Snapshot.Blockage) { agent.Snapshot.Blockage = path.Blockage; }
        const bool nextCandidate = agent.State().Action == AgentAction::Wander && path.Status != InvalidStart &&
                                   agent.Attempts < agent.State().WanderAttempts;
        agent.Delay = nextCandidate ? 0 : agent.Motion.RetrySeconds;
        if (agent.State().Action == AgentAction::Wander && !nextCandidate && path.Status != InvalidStart) {
            agent.Snapshot.Goal.reset();
            agent.Attempts = 0;
            agent.Status(AgentStatus::NoWanderGoal, AgentReason::NoWanderGoal);
        }
    }

    SimulationTick SearchPaths() {
        SimulationTick stats;
        if (Search && Get(SearchId).PlanRevision != Grid.solidRevision_) {
            Requests.push_back(SearchId);
            Search.reset();
            SearchId = 0;
        }
        while (stats.SearchNodes < Options.NodesPerTick) {
            if (!Search) {
                if (Requests.empty() || stats.SearchRequests == Options.RequestsPerTick) { break; }
                const auto id = Requests.front();
                auto& agent = Get(id);
                const auto goal = agent.CandidateGoal ? *agent.CandidateGoal : *agent.Snapshot.Goal;
                Search.emplace(Grid, agent.Snapshot.Position, goal, agent.Motion.Radius);
                SearchId = id;
                Requests.pop_front();
                agent.PlanRevision = Grid.solidRevision_;
                ++stats.SearchRequests;
            }
            stats.SearchNodes += Search->Advance(Grid, Options.NodesPerTick - stats.SearchNodes);
            if (Search->Done()) {
                FinishSearch(Get(SearchId), Search->TakePath());
                Search.reset();
                SearchId = 0;
            }
        }
        return stats;
    }

    void MoveAgent(Agent& agent, bool reported) {
        auto& snapshot = agent.Snapshot;
        agent.MotionStart = snapshot.Position;
        if (!reported) { snapshot.Speed = 0; }
        if (agent.HoldMotion || (snapshot.Status != AgentStatus::Moving && snapshot.Status != AgentStatus::Blocked)) { return; }
        double remaining = agent.Motion.Speed * Options.TickSeconds + std::exchange(agent.UnspentDistance, 0);
        bool turned = false;
        while (agent.Next < agent.Path.size() && remaining > 0) {
            const auto destination = agent.Path[agent.Next];
            const double distance = detail::DistanceXZ(snapshot.Position, destination);
            const bool final = agent.Next + 1 == agent.Path.size();
            if (distance == 0 || (final && distance <= agent.Motion.ArrivalTolerance)) {
                ++agent.Next;
                continue;
            }

            const double fraction = std::min(remaining / distance, 1.0);
            const auto next = Vec3{
                static_cast<float>(std::lerp(double(snapshot.Position.X), double(destination.X), fraction)),
                snapshot.Position.Y,
                static_cast<float>(std::lerp(double(snapshot.Position.Z), double(destination.Z), fraction))};
            if (auto block = Grid.Trace(snapshot.Position, next, agent.Motion.Radius)) {
                snapshot.Blockage = block;
                if (block->Kind == NavigationBlockKind::Transient) {
                    agent.Status(AgentStatus::Blocked, AgentReason::TransientBlocked);
                } else {
                    Queue(agent, AgentReason::SolidBlocked);
                }
                break;
            }
            if (snapshot.Status == AgentStatus::Blocked) { agent.Status(AgentStatus::Moving, AgentReason::ObstacleCleared); }
            snapshot.Blockage.reset();
            if (!turned) {
                const double desired = std::atan2(double(destination.X) - snapshot.Position.X,
                                                  double(destination.Z) - snapshot.Position.Z);
                const double angle = std::remainder(desired - snapshot.Heading, 2 * std::numbers::pi);
                const double turn = agent.Motion.TurnSpeed * Options.TickSeconds;
                snapshot.Heading = static_cast<float>(std::remainder(snapshot.Heading + std::clamp(angle, -turn, turn),
                                                                    2 * std::numbers::pi));
                turned = true;
            }
            if (detail::DistanceXZ(snapshot.Position, next) == 0) {
                // Float world coordinates can round tiny displacements back to the start.
                agent.UnspentDistance = remaining;
                break;
            }
            snapshot.Position = next;
            remaining -= distance;
            if (fraction == 1) { ++agent.Next; }
        }
        if (!reported) {
            snapshot.Speed = static_cast<float>(detail::DistanceXZ(agent.MotionStart, snapshot.Position) / Options.TickSeconds);
        }
        if (agent.Next == agent.Path.size() && snapshot.Status == AgentStatus::Moving) {
            agent.Status(AgentStatus::Arrived, AgentReason::GoalReached);
            agent.Delay = agent.State().DwellSeconds;
        }
    }
};

Simulation::Simulation(NavigationGrid grid, SimulationOptions options) {
    if (!InRange(options.TickSeconds, 0.001, 0.25) || options.NodesPerTick < 1 ||
        options.NodesPerTick > 65536 || options.RequestsPerTick < 1 || options.RequestsPerTick > MaxSimulationAgents) {
        throw std::invalid_argument("Invalid simulation tick or search budget.");
    }
    impl_ = std::make_unique<Impl>(std::move(grid), options);
}

Simulation::~Simulation() = default;

SimulationAgentId Simulation::AddAgent(Vec3 start, AgentBehavior behavior, AgentMotion motion) {
    if (impl_->Agents.size() == MaxSimulationAgents || impl_->NextId == 0) {
        throw std::length_error("Too many simulation agents.");
    }
    ValidateBehavior(impl_->Grid.Layout(), behavior, motion);
    start = impl_->OnFloor(start);
    const auto id = impl_->NextId;
    Impl::Agent agent{};
    agent.Id = id;
    agent.Start = start;
    agent.Behavior = std::move(behavior);
    agent.Motion = motion;
    impl_->Reset(agent);
    impl_->Agents.push_back(std::move(agent));
    ++impl_->NextId;
    return id;
}

void Simulation::RemoveAgent(SimulationAgentId id) {
    impl_->Get(id);
    impl_->Cancel(id);
    std::erase_if(impl_->Agents, [id](const auto& agent) { return agent.Id == id; });
}

void Simulation::SetGoal(SimulationAgentId id, Vec3 goal) {
    auto& agent = impl_->Get(id);
    agent.UserGoal = impl_->OnFloor(goal);
    if (agent.State().Action == AgentAction::Move && !agent.State().Target) {
        impl_->Cancel(id);
        agent.ClearPath();
        agent.Snapshot.Goal = agent.UserGoal;
        agent.Snapshot.Blockage.reset();
        agent.Delay = agent.NoProgressTime = 0;
        agent.Status(AgentStatus::Idle, AgentReason::GoalChanged);
    }
}

void Simulation::SetSignal(SimulationAgentId id, unsigned signal, bool value) {
    if (signal >= MaxSimulationSignals) { throw std::invalid_argument("Invalid simulation signal index."); }
    impl_->Get(id).Signals.set(signal, value);
}

void Simulation::ReportPosition(SimulationAgentId id, Vec3 position) {
    impl_->Get(id).Report = impl_->OnFloor(position);
}

void Simulation::ResetAgent(SimulationAgentId id) { impl_->Reset(impl_->Get(id)); }
void Simulation::SetObstacle(NavigationObstacleId id, NavigationObstacle obstacle) { impl_->Grid.SetObstacle(id, obstacle); }
bool Simulation::RemoveObstacle(NavigationObstacleId id) { return impl_->Grid.RemoveObstacle(id); }
const NavigationGrid& Simulation::Grid() const noexcept { return impl_->Grid; }
const AgentSnapshot& Simulation::GetAgent(SimulationAgentId id) const { return impl_->Get(id).Snapshot; }
std::span<const Vec3> Simulation::RemainingPath(SimulationAgentId id) const {
    const auto& agent = impl_->Get(id);
    return std::span<const Vec3>(agent.Path).subspan(agent.Next);
}
double Simulation::TickSeconds() const noexcept { return impl_->Options.TickSeconds; }

SimulationTick Simulation::Step() {
    std::bitset<MaxSimulationAgents> reported;
    for (std::size_t i = 0; i < impl_->Agents.size(); ++i) {
        auto& agent = impl_->Agents[i];
        reported[i] = agent.Report.has_value();
        impl_->Prepare(agent);
    }
    const auto stats = impl_->SearchPaths();
    for (std::size_t i = 0; i < impl_->Agents.size(); ++i) {
        impl_->MoveAgent(impl_->Agents[i], reported[i]);
    }
    return stats;
}

} // namespace lv
