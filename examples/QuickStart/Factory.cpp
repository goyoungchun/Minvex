#include "../ExampleQuality.h"
#include <minvex/Simulation.h>
#include <minvex/Viewer.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace {

template<class T> T Require(lv::Result<T> result) {
    if (!result) { throw std::runtime_error(result.Error().Message); }
    return std::move(result).Value();
}

void Check(bool passed, const char* message) { if (!passed) { throw std::runtime_error(message); } }

constexpr lv::Vec3 Start{-6.5f, 0, -2.5f}, Delivery{6.5f, 0, -2.5f};
constexpr lv::NavigationObstacle Walls[]{{8, 0, 2, 3}, {8, 5, 2, 3}, {8, 10, 2, 2}};
constexpr lv::NavigationObstacle Gates[]{{8, 3, 2, 2}, {8, 8, 2, 2}};
constexpr lv::NavigationObstacle Traffic{12, 3, 1, 2, true};
constexpr lv::NavigationObstacle Racks[]{{2, 1, 4, 1}, {2, 8, 4, 1}, {12, 1, 4, 1}, {12, 8, 4, 1}};
constexpr lv::NavigationObstacleId FirstGate = 20, TrafficId = 22;
constexpr std::array<const char*, 3> Modes{"Click move", "Patrol", "Random wander"};

lv::AgentBehavior Behavior() {
    lv::AgentBehavior behavior;
    behavior.States.resize(Modes.size());
    behavior.States[0].Action = lv::AgentAction::Move;
    behavior.States[1].Action = lv::AgentAction::Patrol;
    behavior.States[1].PatrolPoints = {Delivery, {6.5f, 0, 3.5f}, {-6.5f, 0, 3.5f}, Start};
    behavior.States[1].DwellSeconds = 0.5;
    behavior.States[2].Action = lv::AgentAction::Wander;
    behavior.States[2].Target = lv::Vec3{0, 0, 0};
    behavior.States[2].WanderRadius = 8;
    behavior.States[2].DwellSeconds = 0.4;
    for (unsigned from = 0; from < Modes.size(); ++from) {
        for (unsigned to = 0; to < Modes.size(); ++to) {
            if (from == to) { continue; }
            lv::AgentCondition condition;
            condition.Kind = lv::AgentConditionKind::Signal;
            condition.Signal = to;
            behavior.Transitions.push_back({from, to, 0, {condition}});
        }
    }
    return behavior;
}

const char* Status(lv::AgentStatus status) {
    using enum lv::AgentStatus;
    switch (status) {
    case Idle: return "Waiting for a target";
    case Planning: return "Finding a path";
    case Moving: return "Moving";
    case Arrived: return "Arrived";
    case Blocked: return "Waiting for traffic";
    case Unreachable: return "No route available";
    case InvalidStart: return "Start obstructed";
    case InvalidGoal: return "Destination obstructed";
    case Stuck: return "No movement progress";
    case NoWanderGoal: return "No reachable wander target";
    }
    return "";
}

const char* PlanReason(lv::AgentReason reason) {
    switch (reason) {
    case lv::AgentReason::GoalChanged: return "new target";
    case lv::AgentReason::SolidBlocked: return "route obstructed";
    case lv::AgentReason::Retry: return "retry";
    default: return "none";
    }
}

class Factory {
public:
    explicit Factory(lv::Viewer& viewer) : viewer_(viewer), simulation_(lv::NavigationGrid({18, 12, 1, {-9, 0, -6}})) {
        lv::Camera camera;
        camera.Position = {0, 24, 15};
        camera.Target = {0, 0, -0.5f};
        camera.Projection = lv::CameraProjection::Orthographic;
        camera.OrthographicHeight = 16;
        Require(viewer_.SetCamera(camera));

        auto cube = std::make_shared<lv::ModelAsset>();
        cube->ModelBounds = {{-0.5f, -0.5f, -0.5f}, {0.5f, 0.5f, 0.5f}};
        cube->Meshes.push_back({"Box", {{lv::MakeCube(), 0, false}}});
        cube->Parts.push_back({0});
        cube->Materials.emplace_back();
        lv::ValidateModel(*cube);
        cube_ = std::move(cube);
        floor_ = Box({0, -0.1f, 0}, {18, 0.2f, 12}, {0.18f, 0.23f, 0.28f, 1});
        lv::NavigationObstacleId id = 1;
        for (const auto& wall : Walls) {
            simulation_.SetObstacle(id++, wall);
            Structure(wall, 1.1f, {0.40f, 0.46f, 0.52f, 1});
        }
        for (const auto& rack : Racks) {
            simulation_.SetObstacle(id++, rack);
            Structure(rack, 1.25f, {0.28f, 0.46f, 0.57f, 1});
            Structure(rack, 0.14f, {0.62f, 0.66f, 0.69f, 1}, 1.25f);
        }
        for (std::size_t i = 0; i < gateObjects_.size(); ++i) {
            gateObjects_[i] = Structure(Gates[i], 0.58f, {0.93f, 0.42f, 0.15f, 1});
        }
        traffic_ = Structure(Traffic, 0.63f, {0.79f, 0.38f, 0.66f, 1});
        robot_ = viewer_.GetScene().CreateObject("Delivery robot");
        Box({0, 0.20f, 0}, {0.52f, 0.30f, 0.53f}, {0.09f, 0.65f, 0.78f, 1}, robot_);
        Box({0, 0.38f, 0}, {0.46f, 0.16f, 0.48f}, {0.20f, 0.29f, 0.37f, 1}, robot_);
        Box({0, 0.48f, 0.23f}, {0.27f, 0.08f, 0.11f}, {0.89f, 0.97f, 0.55f, 1}, robot_);
        lv::AgentMotion motion;
        motion.Radius = 0.38f;
        motion.Speed = 3.4f;
        motion.Seed = 42;
        agent_ = simulation_.AddAgent(Start, Behavior(), motion);

        for (std::size_t i = 0; i < Modes.size(); ++i) {
            modes_[i] = Widget(lv::UiKind::Button, {16 + float(i) * 124, 16, 116, 34}, Modes[i]);
        }
        gateButtons_[0] = Widget(lv::UiKind::Button, {16, 58, 116, 34}, "Close gate A");
        gateButtons_[1] = Widget(lv::UiKind::Button, {140, 58, 116, 34}, "Close gate B");
        trafficButton_ = Widget(lv::UiKind::Button, {264, 58, 116, 34}, "Add traffic");
        play_ = Widget(lv::UiKind::Button, {388, 16, 80, 34}, "Pause");
        step_ = Widget(lv::UiKind::Button, {476, 16, 68, 34}, "Step");
        reset_ = Widget(lv::UiKind::Button, {552, 16, 68, 34}, "Reset");
        status_ = Widget(lv::UiKind::Text, {16, 100, 730, 33}, "");
        Reset();
    }

    bool Input(const lv::ViewerInputEvent& input) {
        if (input.Type != lv::ViewerInputType::MouseDown || input.Button != lv::ViewerMouseButton::Left) { return false; }
        const auto hit = Require(viewer_.PickSurface(input.X, input.Y, floor_));
        if (!hit) { return false; }
        SetMode(0);
        simulation_.SetGoal(agent_, hit->Position);
        return true;
    }

    void Frame(const lv::ViewerFrameInfo& frame, bool exercise) {
        if (exercise) {
            Exercise(frame.FrameNumber);
        } else {
            Buttons();
            if (!paused_) { elapsed_ += std::clamp(frame.DeltaTimeSeconds, 0.0, 0.2); }
            while (!paused_ && elapsed_ >= simulation_.TickSeconds()) {
                simulation_.Step();
                elapsed_ -= simulation_.TickSeconds();
            }
        }
        Refresh();
    }

private:
    lv::ObjectId Box(lv::Vec3 position, lv::Vec3 size, lv::UiColor color,
                    lv::ObjectId parent = lv::NoObject) {
        auto& scene = viewer_.GetScene();
        const auto object = scene.AddModel(cube_, {position, {}, size}, parent);
        auto material = cube_->Materials.front();
        material.BaseColor = color;
        scene.SetMaterial(object, 0, material);
        return object;
    }

    lv::ObjectId Structure(lv::NavigationObstacle obstacle, float height, lv::UiColor color, float base = 0) {
        return Box({float(obstacle.X) - 9 + float(obstacle.Width) * 0.5f, base + height * 0.5f,
                    float(obstacle.Z) - 6 + float(obstacle.Depth) * 0.5f},
                   {float(obstacle.Width), height, float(obstacle.Depth)}, color);
    }

    lv::UiId Widget(lv::UiKind kind, lv::UiLayout layout, const char* label) {
        lv::UiElement element;
        element.Kind = kind;
        element.Layout = layout;
        element.Text = label;
        element.BlocksInput = true;
        element.Typography.Wrap = false;
        element.Typography.Size = 15;
        element.Typography.Padding = {6, 4, 6, 4};
        element.Typography.Horizontal = kind == lv::UiKind::Button ? lv::UiAlign::Center : lv::UiAlign::Start;
        element.Normal.Fill.fill({0.06f, 0.12f, 0.19f, 0.95f});
        return Require(viewer_.GetUi().Add(element));
    }

    void Text(lv::UiId id, const char* text) {
        Require(viewer_.GetUi().SetRuntimeText(id, text));
    }

    void SetMode(unsigned mode) {
        for (unsigned i = 0; i < Modes.size(); ++i) { simulation_.SetSignal(agent_, i, i == mode); }
    }

    void SetGate(std::size_t index, bool closed) {
        if (closed) { simulation_.SetObstacle(FirstGate + static_cast<lv::NavigationObstacleId>(index), Gates[index]); }
        else { simulation_.RemoveObstacle(FirstGate + static_cast<lv::NavigationObstacleId>(index)); }
        gateClosed_[index] = closed;
        Require(viewer_.SetVisible(gateObjects_[index], closed));
        Text(gateButtons_[index], index == 0 ? (closed ? "Open gate A" : "Close gate A")
                                             : (closed ? "Open gate B" : "Close gate B"));
    }

    void SetTraffic(bool active) {
        if (active) { simulation_.SetObstacle(TrafficId, Traffic); }
        else { simulation_.RemoveObstacle(TrafficId); }
        trafficActive_ = active;
        Require(viewer_.SetVisible(traffic_, active));
        Text(trafficButton_, active ? "Clear traffic" : "Add traffic");
    }

    void Reset() {
        simulation_.ResetAgent(agent_);
        for (std::size_t i = 0; i < gateClosed_.size(); ++i) { SetGate(i, false); }
        SetTraffic(false);
        simulation_.SetGoal(agent_, Delivery);
        elapsed_ = 0;
    }

    void Buttons() {
        for (const auto id : Require(viewer_.GetUi().PollActivations())) {
            const auto mode = std::ranges::find(modes_, id);
            if (mode != modes_.end()) { SetMode(static_cast<unsigned>(mode - modes_.begin())); }
            if (id == play_) {
                paused_ = !paused_;
                elapsed_ = 0;
                Text(play_, paused_ ? "Resume" : "Pause");
            }
            if (id == step_ && paused_) { simulation_.Step(); }
            if (id == reset_) { Reset(); }
            if (id == trafficButton_) { SetTraffic(!trafficActive_); }
            for (std::size_t i = 0; i < gateButtons_.size(); ++i) {
                if (id == gateButtons_[i]) { SetGate(i, !gateClosed_[i]); }
            }
        }
    }

    void Refresh() {
        const auto& state = simulation_.GetAgent(agent_);
        const float halfAngle = state.Heading * 0.5f;
        Require(viewer_.SetTransform(robot_, {state.Position, {0, std::sin(halfAngle), 0, std::cos(halfAngle)}}));
        char label[220];
        if (state.LastTransition) {
            std::snprintf(label, sizeof(label), "%s | %s | %.1f m/s | last plan: %s | transition %zu (mode signal)",
                          Modes[state.State], Status(state.Status), state.Speed, PlanReason(state.LastPlanReason),
                          *state.LastTransition + 1);
        } else {
            std::snprintf(label, sizeof(label), "%s | %s | %.1f m/s | last plan: %s",
                          Modes[state.State], Status(state.Status), state.Speed, PlanReason(state.LastPlanReason));
        }
        Text(status_, label);

        lv::DebugDraw debug;
        for (const auto& gate : Gates) {
            const float x = float(gate.X) - 9, z = float(gate.Z) - 6;
            debug.DrawBox({{x, 0.015f, z}, {x + float(gate.Width), 0.045f, z + float(gate.Depth)}},
                          {0.94f, 0.76f, 0.36f, 1});
        }
        auto from = state.Position;
        from.Y = 0.07f;
        for (auto target : simulation_.RemainingPath(agent_)) {
            target.Y = from.Y;
            debug.DrawLine(from, target, {0.34f, 0.94f, 0.96f, 1});
            from = target;
        }
        if (state.Goal) {
            auto p = *state.Goal;
            p.Y = 0.14f;
            debug.DrawBox({{p.X - 0.2f, 0.04f, p.Z - 0.2f}, {p.X + 0.2f, p.Y, p.Z + 0.2f}},
                          {0.40f, 0.96f, 0.61f, 1});
        }
        if (state.Blockage) {
            auto p = state.Blockage->Position;
            p.Y = 0.65f;
            debug.DrawSphere(p, 0.19f, {1, 0.27f, 0.21f, 1}, 12);
        }
        Require(viewer_.SetDebugDraw(debug));
    }

    void Click(float x, float y) {
        lv::ViewerInputEvent event;
        event.X = x;
        event.Y = y;
        event.Button = lv::ViewerMouseButton::Left;
        event.Type = lv::ViewerInputType::MouseDown;
        Require(viewer_.ProcessInput(event));
        event.Type = lv::ViewerInputType::MouseUp;
        Require(viewer_.ProcessInput(event));
        Buttons();
    }

    void Ticks(int ticks) {
        for (int i = 0; i < ticks; ++i) { simulation_.Step(); }
    }

    void Exercise(std::uint64_t frame) {
        const auto state = [&] { return simulation_.GetAgent(agent_); };
        switch (frame) {
        case 0: {
            simulation_.ResetAgent(agent_);
            const auto screen = Require(viewer_.WorldToScreen(Delivery));
            Click(screen.X, screen.Y);
            Ticks(30);
            Check(state().Status == lv::AgentStatus::Moving && state().Position.X > Start.X,
                  "Click target did not start robot movement.");
            Check(std::ranges::none_of(simulation_.RemainingPath(agent_), [](lv::Vec3 p) { return p.Z > 1; }),
                  "Open factory should choose the direct gate.");
            break;
        }
        case 1: {
            Click(70, 74);
            const auto before = state().Position;
            Ticks(1);
            Check(state().Position.X == before.X && state().Position.Z == before.Z &&
                  state().LastPlanReason == lv::AgentReason::SolidBlocked, "Closing gate A did not stop the robot to replan.");
            Ticks(20);
            Check(std::ranges::any_of(simulation_.RemainingPath(agent_), [](lv::Vec3 p) { return p.Z > 2; }),
                  "Closing gate A did not route through gate B.");
            break;
        }
        case 2:
            Click(190, 74);
            Ticks(100);
            Check(state().Status == lv::AgentStatus::Unreachable && state().Position.X < -1 && state().Blockage,
                  "Closing both gates did not hold the robot with a reported obstruction.");
            break;
        case 3:
            Click(70, 74);
            Ticks(400);
            Check(state().Status == lv::AgentStatus::Arrived && std::abs(state().Position.X - Delivery.X) < 0.03f,
                  "Opening gate A did not resume the original delivery.");
            break;
        case 4:
            Click(585, 30);
            Click(190, 30);
            Click(425, 30);
            Click(502, 30);
            Check(paused_ && state().State == 1 && state().StateSeconds == 0,
                  "Paused single step did not enter patrol using a mode signal.");
            Ticks(290);
            Check(state().Goal && state().Goal->Z == 3.5f, "Patrol did not advance to its second stop.");
            break;
        case 5: {
            Click(585, 30);
            Click(315, 30);
            Ticks(1);
            const auto first = state().Goal;
            Click(585, 30);
            Click(315, 30);
            Ticks(1);
            Check(state().State == 2 && first && state().Goal && first->X == state().Goal->X && first->Z == state().Goal->Z,
                  "Reset did not reproduce the first random route.");
            break;
        }
        case 6: {
            const auto info = Require(viewer_.GetRenderDebugInfo());
            Check(info.LineDrawCalls > 0 && info.LineCount > 24, "Factory path overlay was not rendered.");
            Check(std::ranges::any_of(info.Passes, [](const auto& pass) {
                return pass.Name == "UI overlay" && pass.DrawCalls > 0;
            }), "Factory controls were not rendered.");
            break;
        }
        case 7:
            Click(585, 30);
            Click(315, 74);
            Ticks(240);
            Check(state().Status == lv::AgentStatus::Blocked && state().Blockage &&
                  state().Blockage->Kind == lv::NavigationBlockKind::Transient,
                  "Traffic should stop the robot without replacing its route.");
            break;
        case 8:
            Click(315, 74);
            Ticks(180);
            Check(state().Status == lv::AgentStatus::Arrived, "Clearing traffic did not resume delivery.");
            break;
        }
    }

    lv::Viewer& viewer_;
    lv::Simulation simulation_;
    lv::ModelHandle cube_;
    lv::SimulationAgentId agent_{};
    lv::ObjectId floor_ = lv::NoObject, robot_ = lv::NoObject, traffic_ = lv::NoObject;
    std::array<lv::ObjectId, 2> gateObjects_{};
    std::array<lv::UiId, 3> modes_{};
    std::array<lv::UiId, 2> gateButtons_{};
    std::array<bool, 2> gateClosed_{};
    lv::UiId play_ = lv::NoUi, step_ = lv::NoUi, reset_ = lv::NoUi, status_ = lv::NoUi, trafficButton_ = lv::NoUi;
    bool paused_ = false, trafficActive_ = false;
    double elapsed_ = 0;
};

} // namespace

int main(int argc, char** argv) {
    try {
        const bool exercise = argc == 2 && std::string_view(argv[1]) == "--exercise";
        if (argc > 1 && !exercise) { throw std::invalid_argument("Usage: minvex_factory [--exercise]"); }
        lv::ViewerOptions options;
        options.Title = "Minvex | Smart Factory";
        options.AutoFrame = false;
        options.HighDpi = false;
        options.Quality = minvex_examples::Quality(lv::QualityPreset::Low);
        lv::Viewer viewer(options);
        Factory factory(viewer);
        lv::ViewerRunOptions run;
        run.FrameLimit = exercise ? 9 : 0;
        std::uint64_t frames = 0;
        run.OnInput = [&](lv::Viewer&, const lv::ViewerInputEvent& input) { return factory.Input(input); };
        run.OnFrame = [&](lv::Viewer&, const lv::ViewerFrameInfo& frame) { factory.Frame(frame, exercise); ++frames; };
        Require(viewer.Run(run));
        if (exercise) {
            Check(frames == run.FrameLimit, "Factory exercise closed before completing.");
            std::puts("Verified click-to-move, detour, blocked wait, recovery, traffic, patrol, seeded wander and the path overlay.");
        }
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
