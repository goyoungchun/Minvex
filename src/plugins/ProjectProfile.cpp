#include <minvex/ProjectProfile.h>
#include <minvex/Scene.h>
#include "Document.h"
#include <array>
#include <set>

namespace lv {
namespace {
using namespace detail::document;
namespace fs = std::filesystem;

std::vector<std::string> Names(const Json& values, std::size_t limit) {
    Check(values.is_array() && values.size() <= limit, "Expected a bounded array of names.");
    std::vector<std::string> names;
    for (const auto& value : values) {
        auto name = Name(value);
        Check(std::ranges::find(names, name) == names.end(), "Duplicate name: " + name);
        names.push_back(std::move(name));
    }
    return names;
}

bool Inside(const fs::path& root, const fs::path& file) {
    const auto relative = file.lexically_relative(root);
    return !relative.empty() && !relative.has_root_path() && *relative.begin() != "..";
}

fs::path ProjectFile(const fs::path& root, const Json& value) {
    const auto text = value.get<std::string>();
    Check(!text.empty() && ValidText(text, 4096) && text.find_first_of("\\:") == text.npos,
          "Use a relative UTF-8 file path with forward slashes.");
    const fs::path relative(std::u8string(text.begin(), text.end()));
    Check(!relative.has_root_path() && std::ranges::find(relative, fs::path("..")) == relative.end(),
          "File must be inside the project directory: " + text);
    std::error_code ec;
    const auto file = fs::canonical(root / relative, ec);
    Check(!ec && Inside(root, file) && fs::is_regular_file(file, ec),
          "Expected an existing file inside the project directory: " + text);
    return file;
}

bool IsColor(SceneProperty property) {
    return property == SceneProperty::Red || property == SceneProperty::Green || property == SceneProperty::Blue;
}

PropertyTarget Target(const Json& entry) {
    constexpr std::array<std::string_view, 13> fields{
        "position.x","position.y","position.z","scale.x","scale.y","scale.z",
        "rotation.x","rotation.y","rotation.z","visible","red","green","blue"};
    static_assert(static_cast<std::size_t>(SceneProperty::Blue) + 1 == fields.size());
    Keys(entry, {"object", "property", "material"});
    auto key = Name(entry.at("object"));
    const auto field = std::ranges::find(fields, Name(entry.at("property")));
    Check(field != fields.end(), "Unknown property on " + key);
    PropertyTarget target{std::move(key), static_cast<SceneProperty>(field - fields.begin())};
    if (entry.contains("material")) {
        const auto& index = entry.at("material");
        Check(index.is_number_unsigned() && index.get<std::uint64_t>() <= std::numeric_limits<std::size_t>::max()
              && (IsColor(target.Property) || index == 0), "Invalid material index on " + target.ObjectKey);
        target.Material = index.get<std::size_t>();
    }
    return target;
}

// Keep the authored order when registering. This order is only for dependency
// checks and constructing factories that can depend on earlier factory state.
std::vector<std::size_t> DependencyOrder(const ProjectProfile& profile) {
    const auto& entries = profile.Instances;
    std::map<std::string, std::size_t> indices;
    for (std::size_t i = 0; i < entries.size(); ++i)
        Check(indices.emplace(entries[i].Id, i).second, "Duplicate instance ID: " + entries[i].Id);
    enum class Status { Unseen, Visiting, Done };
    std::vector<Status> status(entries.size(), Status::Unseen);
    std::vector<std::size_t> order;
    const auto visit = [&](auto& self, std::size_t i) -> void {
        if (status[i] == Status::Done) return;
        const auto& entry = entries[i];
        Check(status[i] != Status::Visiting, entry.Id + ": cyclic dependency.");
        status[i] = Status::Visiting;
        for (const auto& dependency : entry.Dependencies) {
            const auto it = indices.find(dependency);
            Check(it != indices.end(), entry.Id + ": missing dependency " + dependency);
            self(self, it->second);
        }
        status[i] = Status::Done;
        order.push_back(i);
    };
    for (std::size_t i = 0; i < entries.size(); ++i) visit(visit, i);
    return order;
}

ProjectProfile Read(const fs::path& source, std::string& location, std::vector<std::size_t>& order) {
    const auto root = fs::canonical(fs::absolute(source).parent_path());
    ProjectProfile profile;
    profile.SourcePath = fs::canonical(source);
    Check(Inside(root, profile.SourcePath) && fs::is_regular_file(profile.SourcePath),
          "Expected a profile file inside the project directory.");
    const auto document = detail::ReadJsonFile(profile.SourcePath, MaxProjectProfileBytes);
    Keys(document, {"format", "version", "scene", "appearance", "required", "optional", "instances"});
    Header(document, "MinvexProjectProfile");
    location = "scene";
    const auto& scene = document.at("scene");
    Keys(scene, {"factory", "file"});
    Check(scene.size() == 1, "Choose one scene factory or file.");
    if (scene.contains("factory")) profile.SceneFactory = Name(scene.at("factory"));
    else profile.SceneFile = ProjectFile(root, scene.at("file"));
    location = "appearance";
    if (document.contains("appearance")) profile.Appearance = Name(document.at("appearance"));
    location = "required";
    profile.Required = Names(document.at("required"), MaxPlugins);
    location = "optional";
    if (document.contains("optional")) profile.Optional = Names(document.at("optional"), MaxPlugins);
    std::set<std::string> components(profile.Required.begin(), profile.Required.end());
    for (const auto& id : profile.Optional)
        Check(components.insert(id).second, "Component is already required: " + id);

    location = "instances";
    const auto& instances = document.at("instances");
    Check(instances.is_array() && instances.size() <= MaxPlugins, "Expected at most 128 instances.");
    std::map<std::tuple<std::string, SceneProperty, std::size_t>, std::string> writers;
    for (const auto& entry : instances) {
        location = "instances[" + std::to_string(profile.Instances.size()) + "]";
        auto& instance = profile.Instances.emplace_back();
        instance.Id = Name(entry.at("id"));
        location += " " + instance.Id;
        Keys(entry, {"id", "component", "factory", "dependencies", "settings", "input", "writes"});
        instance.Component = Name(entry.at("component"));
        Check(components.contains(instance.Component), "Declare component: " + instance.Component);
        instance.Factory = Name(entry.at("factory"));
        if (entry.contains("dependencies"))
            instance.Dependencies = Names(entry.at("dependencies"), MaxPlugins - 1);
        const auto prefix = location;
        if (entry.contains("settings")) {
            location = prefix + ".settings";
            instance.Settings = ProjectFile(root, entry.at("settings"));
        }
        if (entry.contains("input")) {
            location = prefix + ".input";
            instance.Input = ProjectFile(root, entry.at("input"));
        }
        if (!entry.contains("writes")) continue;
        location = prefix + ".writes";
        const auto& writes = entry.at("writes");
        Check(writes.is_array() && writes.size() <= MaxPropertyWrites - writers.size(),
              "Expected at most 4096 total declared writes.");
        for (const auto& write : writes) {
            location = prefix + ".writes[" + std::to_string(instance.Writes.size()) + "]";
            const auto& target = instance.Writes.emplace_back(Target(write));
            // The three axes all replace the entire local rotation.
            auto field = target.Property;
            if (field == SceneProperty::RotationY || field == SceneProperty::RotationZ)
                field = SceneProperty::RotationX;
            auto [previous, inserted] = writers.emplace(std::make_tuple(target.ObjectKey, field, target.Material), instance.Id);
            Check(inserted, "Conflicting writer for " + target.ObjectKey + " with " + previous->second);
        }
    }
    location = "instances";
    order = DependencyOrder(profile);
    return profile;
}

Result<ProjectProfile> Parse(const fs::path& path, std::vector<std::size_t>& order) {
    std::string location = "profile";
    auto loaded = File<ProjectProfile>(path, [&] { return Result<ProjectProfile>::Success(Read(path, location, order)); });
    if (!loaded) {
        auto error = std::move(loaded).Error();
        error.Message = location + ": " + error.Message;
        error.Hint = "Check the profile against ProjectProfile.schema.json and its project directory.";
        return Result<ProjectProfile>::Failure(std::move(error));
    }
    return loaded;
}

Result<void> Context(Error error, const ProjectProfile& profile, const std::string& where = {}) {
    if (!where.empty()) error.Message = where + ": " + error.Message;
    if (error.SourcePath.empty()) error.SourcePath = profile.SourcePath;
    if (error.Hint.empty()) error.Hint = "Check the app's registered factories, project files and scene user keys.";
    return Result<void>::Failure(std::move(error));
}

Result<void> Fail(ErrorCode code, std::string message) {
    return Result<void>::Failure({code, std::move(message), {}, {}});
}

template<class T> struct Guard {
    T& Phase;
    T Previous;
    Guard(T& phase, T next) : Phase(phase), Previous(std::exchange(phase, next)) {}
    ~Guard() { Phase = Previous; }
};
} // namespace

Result<ProjectProfile> LoadProjectProfile(const fs::path& path) {
    std::vector<std::size_t> order;
    return Parse(path, order);
}

struct ProjectSession::State {
    ProjectProfile Profile;
    Scene World;
    PluginRegistry Registry{World}; // Destroy callbacks before destroying the scene.

    Result<void> Build(const ProjectFactories& app, const std::vector<std::size_t>& order,
                       std::vector<std::string>& warnings) {
        const auto unsupported = [&](std::string message) {
            return Context({ErrorCode::UnsupportedFeature, std::move(message), {}, {}}, Profile);
        };
        for (const auto& component : Profile.Required) {
            if (app.Components.contains(component)) continue;
            const auto user = std::ranges::find(Profile.Instances, component, &ProjectInstance::Component);
            const auto context = user == Profile.Instances.end() ? "required: " : user->Id + ": ";
            return unsupported(context + "Missing required component: " + component);
        }
        for (const auto& component : Profile.Optional)
            if (!app.Components.contains(component)) warnings.push_back("Missing optional component: " + component);

        // Resolve the entire graph before calling even the app's scene builder.
        std::vector<const ProjectFactories::PluginFactory*> factories(order.size());
        std::set<std::string> skipped;
        for (auto i : order) {
            const auto& instance = Profile.Instances[i];
            const auto component = app.Components.find(instance.Component);
            if (component != app.Components.end()) {
                auto it = component->second.find(instance.Factory);
                if (it != component->second.end() && it->second) factories[i] = &it->second;
            }
            std::string reason;
            if (!factories[i]) reason = "missing factory " + instance.Component + "." + instance.Factory;
            for (const auto& dep : instance.Dependencies)
                if (skipped.contains(dep)) { reason = "unavailable dependency " + dep; break; }
            if (reason.empty()) continue;
            if (std::ranges::find(Profile.Required, instance.Component) != Profile.Required.end())
                return unsupported(instance.Id + ": " + reason);
            factories[i] = nullptr;
            skipped.insert(instance.Id);
            warnings.push_back("Skipped " + instance.Id + ": " + reason);
        }

        std::string where = "scene";
        try {
            if (!Profile.SceneFactory.empty()) {
                where += " " + Profile.SceneFactory;
                const auto scene = app.Scenes.find(Profile.SceneFactory);
                if (scene == app.Scenes.end() || !scene->second) return unsupported(where + ": missing scene factory.");
                if (auto result = scene->second(World); !result) return Context(result.Error(), Profile, where);
            } else {
                if (!app.LoadScene) return unsupported("No scene file loader was registered.");
                if (auto result = app.LoadScene(World, Profile.SceneFile); !result)
                    return Context(result.Error(), Profile, where);
            }
            std::vector<Plugin> plugins(order.size());
            for (auto i : order) {
                if (!factories[i]) continue;
                const auto& instance = Profile.Instances[i];
                where = instance.Id;
                for (const auto& target : instance.Writes) {
                    const auto object = World.FindObjectByUserKey(target.ObjectKey);
                    if (!object) return Context({ErrorCode::InvalidHandle, "Missing scene user key: " + target.ObjectKey,
                                                 {}, {}}, Profile, where);
                    if (IsColor(target.Property)) {
                        try { (void)World.GetMaterial(object, target.Material); }
                        catch (const std::exception& e) {
                            return Context({ErrorCode::InvalidHandle, target.ObjectKey + ": " + e.what(), {}, {}},
                                           Profile, where);
                        }
                    }
                }
                auto built = (*factories[i])(World, instance);
                if (!built) return Context(built.Error(), Profile, where);
                auto& plugin = plugins[i];
                plugin = std::move(built).Value();
                if ((!plugin.Id.empty() && plugin.Id != instance.Id) ||
                    (!plugin.Module.empty() && plugin.Module != instance.Component) ||
                    (!plugin.Dependencies.empty() && plugin.Dependencies != instance.Dependencies))
                    return unsupported(where + ": factory metadata conflicts with the profile.");
                plugin.Id = instance.Id;
                plugin.Module = instance.Component;
                plugin.Dependencies = instance.Dependencies;
            }
            for (std::size_t i = 0; i < plugins.size(); ++i) {
                if (!factories[i]) continue;
                where = Profile.Instances[i].Id;
                if (auto result = Registry.Register(std::move(plugins[i])); !result)
                    return Context(result.Error(), Profile, where);
            }
            return Result<void>::Success();
        } catch (const std::exception& e) {
            return Context({ErrorCode::CallbackFailure, e.what(), {}, {}}, Profile, where);
        } catch (...) {
            return Context({ErrorCode::CallbackFailure, "Project factory threw.", {}, {}}, Profile, where);
        }
    }
};

ProjectSession::ProjectSession() = default;
ProjectSession::~ProjectSession() { (void)Stop(); }

Result<void> ProjectSession::CheckAccess(bool post) const {
    if (owner_ != std::this_thread::get_id())
        return Fail(ErrorCode::WrongThread, "Use the project session on the Scene thread.");
    if (phase_ != Phase::Idle && !(post && phase_ == Phase::Ticking))
        return Fail(ErrorCode::InvalidState, "Project lifecycle calls may not be nested.");
    return Result<void>::Success();
}

Result<void> ProjectSession::Prepare(const fs::path& path, const ProjectFactories& factories) {
    if (auto check = CheckAccess(); !check) return check;
    Guard guard(phase_, Phase::Preparing);
    prepared_.reset();
    warnings_.clear();
    std::vector<std::size_t> order;
    auto profile = Parse(path, order);
    if (!profile) return Result<void>::Failure(std::move(profile).Error());
    auto candidate = std::make_unique<State>();
    candidate->Profile = std::move(profile).Value();
    if (auto check = candidate->Build(factories, order, warnings_); !check) return check;
    prepared_ = std::move(candidate);
    return Result<void>::Success();
}

Result<void> ProjectSession::Start() {
    if (auto check = CheckAccess(); !check) return check;
    if (!prepared_) return Fail(ErrorCode::InvalidState, "Prepare a project before starting it.");
    Guard guard(phase_, Phase::Starting);
    auto candidate = std::move(prepared_);
    if (auto start = candidate->Registry.Start(); !start) return Context(start.Error(), candidate->Profile);
    current_.swap(candidate);
    if (candidate) {
        if (auto stop = candidate->Registry.Stop(); !stop)
            warnings_.push_back("Previous project cleanup: " + stop.Error().Message);
    }
    return Result<void>::Success();
}

Result<void> ProjectSession::Post(PluginEvent event) {
    if (auto check = CheckAccess(true); !check) return check;
    if (!current_) return Fail(ErrorCode::InvalidState, "No current project.");
    return current_->Registry.Post(std::move(event));
}

Result<void> ProjectSession::Tick(double deltaSeconds) {
    if (auto check = CheckAccess(); !check) return check;
    if (!current_) return Fail(ErrorCode::InvalidState, "No current project.");
    Guard guard(phase_, Phase::Ticking);
    if (auto tick = current_->Registry.Tick(deltaSeconds); !tick) return Context(tick.Error(), current_->Profile);
    return Result<void>::Success();
}

Result<void> ProjectSession::Stop() {
    if (auto check = CheckAccess(); !check) return check;
    Guard guard(phase_, Phase::Stopping);
    prepared_.reset();
    warnings_.clear();
    if (!current_) return Result<void>::Success();
    auto stopped = std::move(current_);
    if (auto stop = stopped->Registry.Stop(); !stop) return Context(stop.Error(), stopped->Profile);
    return Result<void>::Success();
}

Scene* ProjectSession::World() noexcept {
    return owner_ == std::this_thread::get_id() && current_ ? &current_->World : nullptr;
}

const ProjectProfile* ProjectSession::Current() const noexcept {
    return owner_ == std::this_thread::get_id() && current_ ? &current_->Profile : nullptr;
}

Result<std::vector<PluginInfo>> ProjectSession::Inspect() const {
    if (auto check = CheckAccess(); !check) return Result<std::vector<PluginInfo>>::Failure(check.Error());
    if (!current_) return Result<std::vector<PluginInfo>>::Success({});
    return current_->Registry.Inspect();
}

std::span<const std::string> ProjectSession::Warnings() const noexcept {
    if (owner_ != std::this_thread::get_id()) return {};
    return warnings_;
}
} // namespace lv
