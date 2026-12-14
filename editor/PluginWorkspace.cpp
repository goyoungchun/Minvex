#include "PluginWorkspace.h"
#include "core/JsonFile.h"
#include <minvex/Behavior.h>
#include <minvex/DataBinding.h>
#include <cmath>

namespace lv::editor {
Result<void> PluginFile::Open(const std::filesystem::path& path) {
    try {
        auto json = detail::ReadJsonFile(path, limit_);
        auto text = json.dump(2);
        if (text.size() > limit_) text = json.dump();
        if (text.size() > limit_) throw std::invalid_argument("Plugin JSON exceeds its byte limit.");
        auto saved = text;
        path_ = path;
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
        detail::WriteTextFile(Text, destination, limit_);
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
    if (auto r = document_.BeginEdit(); !r) return r;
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
