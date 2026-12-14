#include <minvex/Behavior.h>
#include <minvex/Scene.h>
#include <minvex/Ui.h>
#include "Document.h"
#include <map>
#include <memory>
#include <set>

namespace lv {
namespace {
using namespace detail::document;
enum class Kind { Move, Show, Camera, Play, Text };
struct Action {
    Kind Type{};
    std::string Key, Text;
    Vec3 Position{}, Target{};
    bool Visible = false;
    std::size_t Clip = 0;
};
struct Step {
    std::string Id, Event, Key, Next;
    std::optional<double> At;
    double After = 0, Min = std::numeric_limits<double>::lowest(), Max = std::numeric_limits<double>::max();
    std::vector<Action> Actions;
};
using Script = std::map<std::string, Step>;
using Fields = std::set<std::pair<Kind, std::string_view>>;

Action ReadAction(const Json& item) {
    Action a;
    const auto type = Name(item.at("kind"));
    if (type == "camera") {
        Keys(item, {"kind","position","target"});
        a.Type = Kind::Camera;
        a.Position = Point(item.at("position"));
        a.Target = Point(item.at("target"));
    } else if (type == "text") {
        Keys(item, {"kind","key","text"});
        a.Type = Kind::Text;
        a.Key = Name(item.at("key"));
        a.Text = item.at("text").get<std::string>();
        Check(ValidText(a.Text, 16384), "Invalid runtime text.");
    } else {
        a.Key = Name(item.at("object"));
        if (type == "move") {
            Keys(item, {"kind","object","position"});
            a.Type = Kind::Move;
            a.Position = Point(item.at("position"));
        } else if (type == "show") {
            Keys(item, {"kind","object","visible"});
            a.Type = Kind::Show;
            a.Visible = item.at("visible").get<bool>();
        } else if (type == "play") {
            Keys(item, {"kind","object","clip"});
            a.Type = Kind::Play;
            Check(item.at("clip").is_number_unsigned(), "Expected a nonnegative clip index.");
            a.Clip = item.at("clip").get<std::size_t>();
        } else throw std::invalid_argument("Unknown action: " + type);
    }
    return a;
}

Script ReadScript(const Json& root) {
    Keys(root, {"format","version","steps"});
    Header(root, "MinvexBehavior");
    const auto& steps = root.at("steps");
    Check(steps.is_array() && !steps.empty() && steps.size() <= 256, "Expected 1 to 256 steps.");
    Script script;
    for (const auto& node : steps) {
        Keys(node, {"id","event","object","min","max","at","after","next","actions"});
        const auto id = Name(node.at("id"));
        auto [it, unique] = script.try_emplace(id);
        Check(unique, "Duplicate step: " + id);
        auto& step = it->second;
        step.Id = id;
        if (node.contains("event")) {
            Check(!node.contains("at"), "Cannot combine an event and timer: " + id);
            step.Event = Name(node.at("event"));
            if (node.contains("object")) step.Key = Name(node.at("object"));
            if (node.contains("min")) step.Min = Number(node.at("min"));
            if (node.contains("max")) step.Max = Number(node.at("max"));
            Check(step.Min <= step.Max, "Invalid event range: " + id);
        } else {
            Check(!node.contains("object") && !node.contains("min") && !node.contains("max"),
                  "Filters require an event: " + id);
            if (node.contains("at")) step.At = Number(node.at("at"));
        }
        if (node.contains("after")) step.After = Number(node.at("after"));
        Check(step.At.value_or(0) >= 0 && step.After >= 0, "Negative time: " + id);
        if (node.contains("next")) step.Next = Name(node.at("next"));
        const auto& actions = node.at("actions");
        Check(actions.is_array() && !actions.empty() && actions.size() <= 64, "Expected 1 to 64 actions: " + id);
        for (const auto& a : actions) step.Actions.push_back(ReadAction(a));
    }

    std::set<std::string_view> reachable;
    for (const auto& [id, start] : script) {
        std::set<std::string_view> path;
        Fields fields;
        for (auto step = &start; ; ) {
            Check(path.insert(step->Id).second, "Trigger cycle at step: " + step->Id);
            if (start.At || !start.Event.empty()) reachable.insert(step->Id);
            if (step->After > 0) fields.clear();
            for (const auto& action : step->Actions)
                Check(fields.emplace(action.Type, action.Key).second, "Concurrent writes at step: " + step->Id);
            if (step->Next.empty()) break;
            const auto next = script.find(step->Next);
            Check(next != script.end(), "Unknown next step: " + step->Next);
            step = &next->second;
        }
    }
    Check(reachable.size() == script.size(), "Unreachable behavior step.");
    return script;
}

Result<void> RunBatch(Scene& scene, UiCanvas* ui, const std::vector<const Action*>& batch) {
    Fields fields;
    std::vector<PropertyWrite> writes;
    std::optional<Camera> camera;
    std::vector<std::pair<UiId, std::string_view>> texts;
    std::vector<std::pair<ObjectId, AnimationPlayer>> players;
    // Resolve and validate all targets before applying this instant's changes.
    for (const auto* action : batch) {
        const auto& a = *action;
        Check(fields.emplace(a.Type, a.Key).second, "Concurrent writes to " + (a.Key.empty() ? "camera" : a.Key));
        switch (a.Type) {
        case Kind::Move:
            writes.push_back({{a.Key, SceneProperty::PositionX}, a.Position.X});
            writes.push_back({{a.Key, SceneProperty::PositionY}, a.Position.Y});
            writes.push_back({{a.Key, SceneProperty::PositionZ}, a.Position.Z});
            break;
        case Kind::Show:
            writes.push_back({{a.Key, SceneProperty::Visible}, a.Visible ? 1. : 0.});
            break;
        case Kind::Camera:
            camera = scene.MainCamera;
            camera->Position = a.Position;
            camera->Target = a.Target;
            (void)camera->ViewProjection(1);
            break;
        case Kind::Play: {
            const auto id = scene.FindObjectByUserKey(a.Key);
            if (!id) return Result<void>::Failure({ErrorCode::InvalidHandle,"Missing animation target: " + a.Key,{},{}});
            auto& player = players.emplace_back(id, scene.GetAnimation(id)).second;
            player.Play(a.Clip);
            break;
        }
        case Kind::Text: {
            if (!ui) return Result<void>::Failure({ErrorCode::InvalidState, "Text action requires UiCanvas.",{},{}});
            auto id = ui->FindByBindingKey(a.Key);
            if (!id) return Result<void>::Failure(id.Error());
            auto element = ui->Get(id.Value());
            if (!element) return Result<void>::Failure(element.Error());
            Check(element.Value().Kind == UiKind::Text || element.Value().Kind == UiKind::Button,
                  "UI target must be text or button: " + a.Key);
            texts.emplace_back(id.Value(), a.Text);
            break;
        }
        }
    }
    if (auto result = ApplyProperties(scene, writes); !result) return result;
    if (camera) scene.MainCamera = *camera;
    for (auto& [id, player] : players) scene.GetAnimation(id) = std::move(player);
    for (const auto& [id, text] : texts)
        if (auto result = ui->SetRuntimeText(id, text); !result) return result;
    return Result<void>::Success();
}

struct Scheduler {
    double Time = 0;
    std::multimap<double, const Step*> Pending;

    void Schedule(const Script& script, const Step& start, double due) {
        for (auto step = &start; ; ) {
            due += step->After;
            Check(std::isfinite(due), "Behavior time overflow.");
            Check(Pending.size() < 1024, "Behavior queue exceeds 1024 steps.");
            Pending.emplace(due, step);
            if (step->Next.empty()) break;
            step = &script.at(step->Next);
        }
    }

    Result<void> Tick(const Script& script, Scene& scene, UiCanvas* ui, const PluginFrame& frame) {
        if (frame.FirstTick) {
            Time = 0;
            Pending.clear();
        }
        for (const auto& entry : script) {
            const auto& step = entry.second;
            if (frame.FirstTick && step.At) Schedule(script, step, *step.At);
            if (step.Event.empty()) continue;
            for (const auto& event : frame.Events) {
                if (event.Name == step.Event && (step.Key.empty() || event.ObjectKey == step.Key) &&
                    event.Value >= step.Min && event.Value <= step.Max) {
                    Schedule(script, step, Time);
                    break; // Coalesce repeated triggers for this step within the frame.
                }
            }
        }
        Time += frame.DeltaSeconds;
        Check(std::isfinite(Time), "Behavior clock overflow.");
        constexpr double tolerance = 1e-9;
        while (!Pending.empty() && Pending.begin()->first <= Time + tolerance) {
            const auto until = Pending.begin()->first + tolerance;
            std::vector<const Action*> batch;
            while (!Pending.empty() && Pending.begin()->first <= until) {
                for (const auto& action : Pending.begin()->second->Actions) batch.push_back(&action);
                Pending.erase(Pending.begin());
            }
            if (auto result = RunBatch(scene, ui, batch); !result) return result;
        }
        return Result<void>::Success();
    }
};

const char* UnsupportedAction(Kind kind, const BehaviorHost& host) {
    switch (kind) {
    case Kind::Move:   return host.Move   ? nullptr : "move requires object translation";
    case Kind::Show:   return host.Show   ? nullptr : "show requires visibility control";
    case Kind::Camera: return host.Camera ? nullptr : "camera requires camera control";
    case Kind::Play:   return host.Play   ? nullptr : "play requires animation playback";
    case Kind::Text:   return host.Ui     ? nullptr : "text requires UiCanvas";
    }
    return "unknown action";
}

constexpr std::size_t ScriptBytes = 1024 * 1024;
Result<Plugin> BuildBehavior(std::string id, const Json& document, const std::filesystem::path& path, BehaviorHost host) {
    auto script = std::make_shared<const Script>(ReadScript(document));
    // Validate the complete document first. Report the first incompatible
    // action in file order, independent of scheduler or map ordering.
    for (const auto& node : document.at("steps")) {
        const auto& step = script->at(node.at("id").get_ref<const std::string&>());
        for (const auto& action : step.Actions) {
            if (const auto* reason = UnsupportedAction(action.Type, host)) {
                return Result<Plugin>::Failure({ErrorCode::UnsupportedFeature,
                    "behavior '" + id + "', step '" + step.Id + "': " + reason + ".",
                    "Use a host that supports this action or change the script.", path});
            }
        }
    }
    Plugin plugin;
    plugin.Module = "behavior";
    plugin.Id = std::move(id);
    plugin.OnTick = [script, ui = host.Ui, path, scheduler = Scheduler{}](Scene& scene, const PluginFrame& frame) mutable {
        try {
            auto result = scheduler.Tick(*script, scene, ui, frame);
            if (result) return result;
            auto error = result.Error();
            error.SourcePath = path;
            return Result<void>::Failure(std::move(error));
        } catch (const std::invalid_argument& e) {
            return Result<void>::Failure({ErrorCode::InvalidData, e.what(), {}, path});
        }
    };
    return Result<Plugin>::Success(std::move(plugin));
}
}

Result<Plugin> LoadBehaviorScript(std::string id, const std::filesystem::path& path, UiCanvas* ui) {
    return LoadBehaviorScript(std::move(id), path, BehaviorHost{ui});
}

Result<Plugin> ParseBehaviorScript(std::string id, std::string_view json, UiCanvas* ui) {
    return ParseBehaviorScript(std::move(id), json, BehaviorHost{ui});
}

Result<Plugin> LoadBehaviorScript(std::string id, const std::filesystem::path& path, BehaviorHost host) {
    return detail::document::File<Plugin>(path, [&] {
        return BuildBehavior(std::move(id), detail::ReadJsonFile(path, ScriptBytes), path, host);
    });
}

Result<Plugin> ParseBehaviorScript(std::string id, std::string_view json, BehaviorHost host) {
    return detail::document::File<Plugin>({}, [&] {
        if (json.size() > ScriptBytes) throw std::invalid_argument("Behavior JSON exceeds its byte limit.");
        return BuildBehavior(std::move(id), detail::ParseJson(json), {}, host);
    });
}
} // namespace lv
