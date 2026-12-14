#include "PluginWorkspace.h"
#include <minvex/Behavior.h>
#include <minvex/DataBinding.h>
#include <cmath>

namespace lv::editor {
PluginWorkspace::PluginWorkspace(EditorDocument& document)
    : document_(document), registry_(std::make_unique<PluginRegistry>(document.world_)) {}

Result<void> PluginWorkspace::Configure(const PluginSettings& settings) {
    auto next = std::make_unique<PluginRegistry>(document_.world_);
    if (settings.Replay) {
        auto replay = ParseDataReplay(settings.ReplayId, settings.Bindings, settings.Samples);
        if (!replay) return Result<void>::Failure(replay.Error());
        if (auto r = next->Register(std::move(replay).Value()); !r) return r;
    }
    if (settings.Behavior) {
        auto behavior = ParseBehaviorScript(settings.BehaviorId, settings.Script);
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
