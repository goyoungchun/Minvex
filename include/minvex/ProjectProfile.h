#pragma once

#include <minvex/Plugin.h>
#include <minvex/Properties.h>
#include <map>
#include <memory>

namespace lv {
inline constexpr std::size_t MaxProjectProfileBytes = 1024 * 1024;

struct ProjectInstance {
    std::string Id, Component, Factory;
    std::vector<std::string> Dependencies;
    std::filesystem::path Settings, Input; // Empty if omitted, otherwise resolved files.
    std::vector<PropertyTarget> Writes;
};

struct ProjectProfile {
    std::filesystem::path SourcePath, SceneFile;
    std::string SceneFactory; // Exactly one of SceneFactory and SceneFile is set.
    std::vector<std::string> Required, Optional;
    std::vector<ProjectInstance> Instances;
    std::string Appearance; // App-defined bundle ID. Empty selects the app default.
};

// Reads MinvexProjectProfile v1 and checks the graph, declared writers and file
// boundaries without invoking factories. Files are relative to the profile's
// directory. App loaders are responsible for any references inside those files.
Result<ProjectProfile> LoadProjectProfile(const std::filesystem::path& path);

struct ProjectFactories {
    using SceneFactory = std::function<Result<void>(Scene&)>;
    using PluginFactory = std::function<Result<Plugin>(const Scene&, const ProjectInstance&)>;
    std::map<std::string, SceneFactory> Scenes;
    std::function<Result<void>(Scene&, const std::filesystem::path&)> LoadScene;
    // Register the components linked by the app, then their named factories.
    // Empty maps may declare supporting components without their own instances.
    std::map<std::string, std::map<std::string, PluginFactory>> Components;
};

// Owner-thread only, including destruction. Callbacks must own their state or
// borrow it from an application that outlives the session. Factories are used
// only during Prepare. They must not mutate the running project's resources.
class ProjectSession final {
public:
    ProjectSession();
    ~ProjectSession();
    ProjectSession(const ProjectSession&) = delete;
    ProjectSession& operator=(const ProjectSession&) = delete;

    // Replaces any earlier candidate. No plugin is started during preparation.
    Result<void> Prepare(const std::filesystem::path& path, const ProjectFactories& factories);
    // Starts the candidate before retiring the previous scene. Failures discard
    // the candidate. External side effects of callbacks cannot be rolled back.
    Result<void> Start();
    Result<void> Post(PluginEvent event);
    Result<void> Tick(double deltaSeconds);
    Result<void> Stop(); // Discards candidate and current project.

    // Borrowed until the next successful Start or Stop. A failed plugin tick
    // stops its registry but leaves the scene and registrations inspectable.
    Scene* World() noexcept;
    const ProjectProfile* Current() const noexcept;
    Result<std::vector<PluginInfo>> Inspect() const;
    // Until the next Prepare, Start or Stop. Covers optional omissions and
    // exceptions from a previous project's OnStop after a successful switch.
    std::span<const std::string> Warnings() const noexcept;

private:
    struct State;
    std::unique_ptr<State> current_, prepared_;
    std::vector<std::string> warnings_;
    const std::thread::id owner_ = std::this_thread::get_id();
    enum class Phase { Idle, Preparing, Starting, Ticking, Stopping };
    Phase phase_ = Phase::Idle;
    Result<void> CheckAccess(bool post = false) const;
};
} // namespace lv
