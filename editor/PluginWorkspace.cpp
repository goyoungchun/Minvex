#include "PluginWorkspace.h"
#include "core/JsonFile.h"
#include <minvex/Behavior.h>
#include <minvex/DataBinding.h>
#include <cmath>

namespace lv::editor {
namespace {
namespace fs=std::filesystem;
using Json=nlohmann::json;
constexpr std::size_t ManifestLimit=64*1024;

void ValidateIds(const PluginSettings& settings) {
    for (const auto* id:{&settings.ReplayId,&settings.BehaviorId}) {
        if (id->empty() || id->size()>MaxPluginNameBytes || id->find('\0')!=std::string::npos)
            throw std::invalid_argument("Invalid plugin ID.");
    }
    if (settings.Replay && settings.Behavior && settings.ReplayId==settings.BehaviorId)
        throw std::invalid_argument("Enabled plugin IDs must be unique.");
}
fs::path ProjectFile(const fs::path& root,const fs::path& relative) {
    const auto name=relative.generic_u8string();
    if (relative.empty() || relative.has_root_path() || name.find_first_of(u8":\\")!=name.npos ||
        name.find(char8_t{})!=name.npos || relative.extension()!=".json")
        throw std::invalid_argument("Choose a relative JSON path in this project.");
    for (const auto& part:relative) {
        if (part=="." || part=="..") throw std::invalid_argument("Plugin paths cannot traverse folders.");
    }
    const auto path=fs::weakly_canonical(root/relative);
    const auto local=path.lexically_relative(root);
    if (local.empty() || *local.begin()==".." || local==PluginSettings::Manifest ||
        (fs::exists(root/PluginSettings::Manifest) && fs::exists(path) && fs::equivalent(path,root/PluginSettings::Manifest)))
        throw std::invalid_argument("Choose a plugin file inside the project, separate from its manifest.");
    return path;
}
Json ReadManifest(const fs::path& path) {
    if (!fs::is_regular_file(path) || fs::is_symlink(path))
        throw std::invalid_argument("Expected a regular plugin manifest.");
    auto data=detail::ReadJsonFile(path,ManifestLimit);
    if (data.at("format")!="MinvexEditorPlugins" || data.at("version")!=1)
        throw std::invalid_argument("Unknown plugin manifest format or version.");
    return data;
}
}

Result<bool> PluginSettings::LoadProject(const fs::path& directory) {
    const auto manifest=directory/Manifest;
    try {
        if (!fs::exists(fs::symlink_status(manifest))) return Result<bool>::Success(false);
        const auto root=fs::canonical(directory);
        const auto data=ReadManifest(manifest);
        PluginSettings next;
        next.Managed=true;
        next.ReplayId=data.at("replay").at("id").get<std::string>();
        next.BehaviorId=data.at("behavior").at("id").get<std::string>();
        next.Replay=data.at("replay").at("enabled").get<bool>();
        next.Behavior=data.at("behavior").at("enabled").get<bool>();
        ValidateIds(next);
        for (auto& file:next.Files) {
            const auto& value=data.at("files").at(file.DefaultName);
            if (value.is_null()) continue; // unchanged built-in example
            const auto relative=fs::u8path(value.get<std::string>());
            const auto path=ProjectFile(root,relative);
            if (!fs::is_regular_file(path) || !file.Open(path)) {
                file.missing_=relative;
                file.Text.clear();
                file.saved_.clear();
            } else file.boundRoot_=root;
        }
        *this=std::move(next);
        return Result<bool>::Success(true);
    } catch (const std::exception& e) {
        return Result<bool>::Failure({ErrorCode::InvalidData,e.what(),"Check the project plugin manifest.",manifest});
    }
}

Result<void> PluginSettings::SaveProject(const fs::path& directory) {
    const auto manifest=directory/Manifest;
    try {
        const auto root=fs::canonical(directory);
        if (fs::exists(fs::symlink_status(manifest))) (void)ReadManifest(manifest);
        ValidateIds(*this);
        Json data={{"format","MinvexEditorPlugins"},{"version",1},
            {"replay",{{"id",ReplayId},{"enabled",Replay}}},
            {"behavior",{{"id",BehaviorId},{"enabled",Behavior}}}};
        for (const auto& file:Files) {
            if (file.Dirty() || !file.Missing().empty())
                throw std::invalid_argument("Save or reconnect all plugin files first.");
            auto& reference=data["files"][file.DefaultName];
            if (file.Path().empty()) continue;
            const auto relative=fs::canonical(file.Path()).lexically_relative(root);
            if (!fs::is_regular_file(ProjectFile(root,relative))) throw std::invalid_argument("Missing plugin file.");
            const auto name=relative.generic_u8string();
            reference=std::string(name.begin(),name.end());
        }
        detail::WriteJsonFile(data,manifest,ManifestLimit);
        Managed=true;
        return Result<void>::Success();
    } catch (const std::exception& e) {
        return Result<void>::Failure({ErrorCode::SceneIo,e.what(),"Save JSON files inside the project and retry.",manifest});
    }
}

Result<void> PluginFile::Open(const std::filesystem::path& path) {
    try {
        auto json = detail::ReadJsonFile(path, limit_);
        auto text = json.dump(2);
        if (text.size() > limit_) text = json.dump();
        if (text.size() > limit_) throw std::invalid_argument("Plugin JSON exceeds its byte limit.");
        auto saved = text;
        path_ = path;
        missing_.clear();
        boundRoot_.clear();
        Text.swap(text);
        saved_.swap(saved);
        return Result<void>::Success();
    } catch (const std::exception& e) {
        return Result<void>::Failure({ErrorCode::InvalidData,e.what(),"Choose a readable JSON file.",path});
    }
}

Result<void> PluginFile::Save(const std::filesystem::path& path) {
    // Saving a JSON draft does not register it or require the other inputs to be complete.
    try {
        if (Text.size() > limit_) throw std::invalid_argument("Plugin JSON exceeds its byte limit.");
        (void)detail::ParseJson(Text);
    } catch (const std::exception& e) {
        return Result<void>::Failure({ErrorCode::InvalidData,e.what(),"Correct the JSON before saving.",path});
    }
    try {
        auto saved = Text;
        auto destination = path;
        if (!boundRoot_.empty() && destination==path_)
            (void)ProjectFile(boundRoot_,destination.lexically_relative(boundRoot_));
        detail::WriteTextFile(Text, destination, limit_);
        if (destination!=path_) boundRoot_.clear();
        missing_.clear();
        path_.swap(destination);
        saved_.swap(saved);
        return Result<void>::Success();
    } catch (const std::exception& e) {
        return Result<void>::Failure({ErrorCode::SceneIo,e.what(),"Choose a writable JSON file.",path});
    }
}

PluginWorkspace::PluginWorkspace(EditorDocument& document)
    : document_(document), registry_(std::make_unique<PluginRegistry>(document.world_)) {}

Result<void> PluginWorkspace::Configure(const PluginSettings& settings) {
    for (const auto& file:settings.Files) {
        if (!file.Missing().empty() && (&file==&settings.File(PluginInput::Script)?settings.Behavior:settings.Replay))
            return Result<void>::Failure({ErrorCode::InvalidData,"Plugin file unavailable.","Reconnect the JSON file first.",file.Missing()});
    }
    auto next = std::make_unique<PluginRegistry>(document_.world_);
    if (settings.Replay) {
        auto replay = ParseDataReplay(settings.ReplayId, settings.File(PluginInput::Bindings).Text,
                                      settings.File(PluginInput::Samples).Text);
        if (!replay) return Result<void>::Failure(replay.Error());
        if (auto r = next->Register(std::move(replay).Value()); !r) return r;
    }
    if (settings.Behavior) {
        auto behavior = ParseBehaviorScript(settings.BehaviorId, settings.File(PluginInput::Script).Text);
        if (!behavior) return Result<void>::Failure(behavior.Error());
        if (auto r = next->Register(std::move(behavior).Value()); !r) return r;
    }
    registry_.swap(next);
    return Result<void>::Success();
}

Result<void> PluginWorkspace::Apply(double seconds, const PluginEvent& event) {
    if (!std::isfinite(seconds) || seconds < 0)
        return Result<void>::Failure({ErrorCode::InvalidArgument,"Enter a nonnegative time in seconds.",{},{}});
    auto entries = Inspect();
    if (!entries) return Result<void>::Failure(entries.Error());
    if (entries.Value().empty())
        return Result<void>::Failure({ErrorCode::InvalidState,"Register a module before applying.",{},{}});
    // Plugins modify the Scene directly, outside EditorDocument::Change.
    if (auto r = document_.BeginGroup(false); !r) return r;
    // Start can already change the scene. Undo the whole group on any failure.
    struct Edit {
        EditorDocument& Document;
        PluginRegistry& Registry;
        ~Edit() {
            (void)Registry.Stop();
            if (Document.IsEditing()) (void)Document.CancelEdit();
        }
    } edit{document_, *registry_};
    if (auto r = registry_->Start(); !r) return r;
    if (!event.Name.empty()) {
        if (auto r = registry_->Post(event); !r) return r;
    }
    if (auto r = registry_->Tick(seconds); !r) return r;
    if (auto r = registry_->Stop(); !r) return r;
    document_.MarkChanged();
    return document_.CommitEdit();
}
} // namespace lv::editor
