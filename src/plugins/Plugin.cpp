#include <minvex/Plugin.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string_view>

namespace lv {
namespace {
Result<void> Fail(ErrorCode code, std::string message) {
    return Result<void>::Failure({code, std::move(message), {}, {}});
}
bool ValidName(std::string_view name) {
    return !name.empty() && name.size() <= MaxPluginNameBytes && name.find('\0') == name.npos;
}
template<class F>
Result<void> Invoke(const Plugin& plugin, F&& callback) {
    try {
        auto result = callback();
        if (result) return result;
        auto error = std::move(result).Error();
        error.Message = plugin.Id + ": " + error.Message;
        return Result<void>::Failure(std::move(error));
    } catch (const std::exception& e) {
        return Fail(ErrorCode::CallbackFailure, plugin.Id + ": " + e.what());
    } catch (...) {
        return Fail(ErrorCode::CallbackFailure, plugin.Id + ": callback threw.");
    }
}
}

PluginRegistry::~PluginRegistry() {
    if (phase_ == Phase::Running) (void)Shutdown();
}

Result<void> PluginRegistry::Check(Phase expected) const {
    if (owner_ != std::this_thread::get_id())
        return Fail(ErrorCode::WrongThread, "Use the registry on its Scene thread.");
    if (phase_ != expected)
        return Fail(ErrorCode::InvalidState, "Plugin registry is in the wrong phase.");
    return Result<void>::Success();
}

Result<void> PluginRegistry::Register(Plugin plugin) {
    if (auto check = Check(Phase::Stopped); !check) return check;
    if (plugin.ApiVersion != PluginApiVersion)
        return Fail(ErrorCode::UnsupportedFeature, "Unsupported plugin API version.");
    if (plugins_.size() >= MaxPlugins)
        return Fail(ErrorCode::InsufficientResource, "Plugin limit reached.");
    if (!ValidName(plugin.Id) || (!plugin.Module.empty() && !ValidName(plugin.Module)) ||
        plugin.Dependencies.size() >= MaxPlugins ||
        std::ranges::find(plugins_, plugin.Id, &Plugin::Id) != plugins_.end())
        return Fail(ErrorCode::InvalidArgument, "Invalid or duplicate plugin ID or excessive dependencies.");
    const auto& deps = plugin.Dependencies;
    for (auto it = deps.begin(); it != deps.end(); ++it) {
        if (!ValidName(*it) || *it == plugin.Id || std::find(deps.begin(), it, *it) != it)
            return Fail(ErrorCode::InvalidArgument, plugin.Id + ": invalid or duplicate dependency.");
    }
    plugins_.push_back(std::move(plugin));
    return Result<void>::Success();
}

Result<std::vector<PluginInfo>> PluginRegistry::Inspect() const {
    using Snapshot = Result<std::vector<PluginInfo>>;
    if (owner_ != std::this_thread::get_id())
        return Snapshot::Failure({ErrorCode::WrongThread, "Inspect plugins on the Scene thread.", {}, {}});
    std::vector<PluginInfo> entries;
    entries.reserve(plugins_.size());
    for (const auto& p : plugins_)
        entries.push_back({p.Id, p.Module, p.ApiVersion, p.Dependencies, false});
    for (auto index : active_) entries[index].Active = true;
    return Snapshot::Success(std::move(entries));
}

Result<void> PluginRegistry::Clear() {
    if (auto check = Check(Phase::Stopped); !check) return check;
    plugins_.clear();
    return Result<void>::Success();
}

Result<void> PluginRegistry::Start() {
    if (auto check = Check(Phase::Stopped); !check) return check;
    // Resolve the whole graph before calling user code. Break ties by registration order.
    std::vector<std::size_t> order;
    std::map<std::string_view, std::size_t> indices;
    std::vector<std::vector<std::size_t>> consumers(plugins_.size());
    std::vector<std::size_t> remaining;
    std::set<std::size_t> ready;
    for (std::size_t i = 0; i < plugins_.size(); ++i) indices.emplace(plugins_[i].Id, i);
    for (std::size_t i = 0; i < plugins_.size(); ++i) {
        const auto& p = plugins_[i];
        remaining.push_back(p.Dependencies.size());
        if (p.Dependencies.empty()) ready.insert(i);
        for (const auto& id : p.Dependencies) {
            auto source = indices.find(id);
            if (source == indices.end())
                return Fail(ErrorCode::InvalidState, p.Id + ": missing dependency " + id);
            consumers[source->second].push_back(i);
        }
    }
    while (!ready.empty()) {
        auto i = *ready.begin();
        ready.erase(ready.begin());
        order.push_back(i);
        for (auto target : consumers[i]) if (--remaining[target] == 0) ready.insert(target);
    }
    if (order.size() != plugins_.size()) return Fail(ErrorCode::InvalidState, "Cyclic plugin dependencies.");

    active_.reserve(order.size());
    phase_ = Phase::Starting;
    firstTick_ = true;
    for (auto i : order) {
        auto& plugin = plugins_[i];
        if (plugin.OnStart) {
            auto result = Invoke(plugin, [&] { return plugin.OnStart(scene_); });
            if (!result) {
                (void)Shutdown();
                return result;
            }
        }
        active_.push_back(i);
    }
    phase_ = Phase::Running;
    return Result<void>::Success();
}

Result<void> PluginRegistry::Post(PluginEvent event) {
    if (owner_ != std::this_thread::get_id())
        return Fail(ErrorCode::WrongThread, "Post events on the Scene thread.");
    if (phase_ != Phase::Running && phase_ != Phase::Ticking)
        return Fail(ErrorCode::InvalidState, "Posting requires a running registry.");
    if (!ValidName(event.Name) || (!event.ObjectKey.empty() && !ValidName(event.ObjectKey)) ||
        !std::isfinite(event.Value))
        return Fail(ErrorCode::InvalidArgument, "Invalid plugin event.");
    if (pending_.size() >= MaxPluginEvents)
        return Fail(ErrorCode::InsufficientResource, "Plugin event queue full.");
    pending_.push_back(std::move(event));
    return Result<void>::Success();
}

Result<void> PluginRegistry::Tick(double deltaSeconds) {
    if (auto check = Check(Phase::Running); !check) return check;
    if (!std::isfinite(deltaSeconds) || deltaSeconds < 0)
        return Fail(ErrorCode::InvalidArgument, "Expected finite nonnegative delta seconds.");
    std::vector<PluginEvent> events;
    events.swap(pending_);
    const PluginFrame frame{deltaSeconds, events, std::exchange(firstTick_, false)};
    phase_ = Phase::Ticking;
    for (auto i : active_) {
        auto& plugin = plugins_[i];
        if (!plugin.OnTick) continue;
        auto result = Invoke(plugin, [&] { return plugin.OnTick(scene_, frame); });
        if (!result) {
            (void)Shutdown();
            return result;
        }
    }
    phase_ = Phase::Running;
    return Result<void>::Success();
}

Result<void> PluginRegistry::Shutdown() {
    phase_ = Phase::Stopping;
    pending_.clear();
    auto first = Result<void>::Success();
    while (!active_.empty()) {
        auto& plugin = plugins_[active_.back()];
        active_.pop_back();
        if (!plugin.OnStop) continue;
        auto result = Invoke(plugin, [&] {
            plugin.OnStop(scene_);
            return Result<void>::Success();
        });
        if (!result && first) first = std::move(result);
    }
    phase_ = Phase::Stopped;
    return first;
}

Result<void> PluginRegistry::Stop() {
    if (owner_ == std::this_thread::get_id() && phase_ == Phase::Stopped) return Result<void>::Success();
    if (auto check = Check(Phase::Running); !check) return check;
    return Shutdown();
}
} // namespace lv
