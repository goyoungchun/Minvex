#pragma once

#include <minvex/Result.h>
#include <functional>
#include <span>
#include <thread>
#include <vector>

namespace lv {
class Scene;
inline constexpr unsigned PluginApiVersion = 1;
inline constexpr std::size_t MaxPlugins = 128, MaxPluginEvents = 1024, MaxPluginNameBytes = 128;

struct PluginEvent {
    std::string Name, ObjectKey;
    double Value = 0;
};
struct PluginFrame {
    double DeltaSeconds;
    std::span<const PluginEvent> Events; // Borrowed only for this callback.
    bool FirstTick = false;
};
struct Plugin {
    std::string Id;
    unsigned ApiVersion = PluginApiVersion;
    std::vector<std::string> Dependencies;
    std::function<Result<void>(Scene&)> OnStart;
    std::function<Result<void>(Scene&, const PluginFrame&)> OnTick;
    std::function<void(Scene&)> OnStop;
    std::string Module; // Optional source component, independent of the instance ID.
};
struct PluginInfo {
    std::string Id, Module;
    unsigned ApiVersion;
    std::vector<std::string> Dependencies;
    bool Active;
};

// Owns callbacks. Scene and any borrowed callback state must outlive this registry.
// All use, including destruction, belongs to the creating Scene thread.
class PluginRegistry final {
public:
    explicit PluginRegistry(Scene& scene) : scene_(scene) {}
    ~PluginRegistry();
    PluginRegistry(const PluginRegistry&) = delete;
    PluginRegistry& operator=(const PluginRegistry&) = delete;

    Result<void> Register(Plugin plugin); // Stopped only.
    Result<std::vector<PluginInfo>> Inspect() const; // Owned snapshot in registration order.
    Result<void> Clear(); // Stopped only. Releases all callbacks.
    Result<void> Start();
    Result<void> Post(PluginEvent event); // During a tick, queues for the next tick.
    Result<void> Tick(double deltaSeconds);
    Result<void> Stop(); // Idempotent. All active plugins stop in reverse order.

private:
    enum class Phase { Stopped, Starting, Running, Ticking, Stopping };
    Scene& scene_;
    const std::thread::id owner_ = std::this_thread::get_id();
    Phase phase_ = Phase::Stopped;
    bool firstTick_ = true;
    std::vector<Plugin> plugins_;
    std::vector<std::size_t> active_;
    std::vector<PluginEvent> pending_;

    Result<void> Check(Phase expected) const;
    Result<void> Shutdown();
};
} // namespace lv
