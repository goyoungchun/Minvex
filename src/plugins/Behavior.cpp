#include <minvex/Behavior.h>
#include <cmath>
#include <map>
#include <memory>
#include <string_view>

namespace lv {
namespace {
struct Graph {
    std::vector<BehaviorState> States;
    std::map<std::string, std::size_t, std::less<>> Index;
};

bool Valid(std::string_view name) {
    return !name.empty() && name.size() <= MaxPluginNameBytes && name.find('\0') == name.npos;
}

Result<Plugin> Reject(std::string message) {
    return Result<Plugin>::Failure({ErrorCode::InvalidArgument, std::move(message), {}, {}});
}
}

Result<Plugin> MakeEventBehavior(std::string id, std::vector<BehaviorState> states) {
    if (!Valid(id) || states.empty() || states.size() > 256)
        return Reject("Invalid behavior ID or state count.");
    Graph graph{std::move(states), {}};
    for (std::size_t i = 0; i < graph.States.size(); ++i) {
        const auto& state = graph.States[i];
        if (!Valid(state.Name) || !graph.Index.emplace(state.Name, i).second ||
            state.OnEnter.size() > MaxPropertyWrites || state.Transitions.size() > 256)
            return Reject("Invalid or duplicate state, or too many actions or transitions.");
    }
    for (const auto& state : graph.States) {
        for (const auto& edge : state.Transitions) {
            if (!Valid(edge.Event) || (!edge.ObjectKey.empty() && !Valid(edge.ObjectKey)) ||
                !graph.Index.contains(edge.Next) || !std::isfinite(edge.Minimum) ||
                !std::isfinite(edge.Maximum) || edge.Minimum > edge.Maximum)
                return Reject("Invalid transition from " + state.Name);
        }
    }
    auto model = std::make_shared<const Graph>(std::move(graph));
    Plugin plugin;
    plugin.Module = "behavior";
    plugin.Id = std::move(id);
    plugin.OnStart = [model](Scene& scene) {
        return ApplyProperties(scene, model->States.front().OnEnter);
    };
    plugin.OnTick = [model, current = std::size_t{0}](Scene& scene, const PluginFrame& frame) mutable {
        if (frame.FirstTick) current = 0;
        for (const auto& event : frame.Events) {
            for (const auto& edge : model->States[current].Transitions) {
                if (edge.Event != event.Name || (!edge.ObjectKey.empty() && edge.ObjectKey != event.ObjectKey)
                    || event.Value < edge.Minimum || event.Value > edge.Maximum) continue;
                const auto next = model->Index.at(edge.Next);
                auto result = ApplyProperties(scene, model->States[next].OnEnter);
                if (result) current = next;
                return result;
            }
        }
        return Result<void>::Success();
    };
    return Result<Plugin>::Success(std::move(plugin));
}
} // namespace lv
