#pragma once
#include <minvex/EditorDocument.h>
#include <minvex/Plugin.h>
#include <memory>

namespace lv::editor {
struct PluginSettings {
    bool Replay = true, Behavior = true;
    std::string ReplayId = "replay", BehaviorId = "visibility";
    std::string Bindings = R"({
  "format":"MinvexDataBindings", "version":1,
  "bindings":[
    {"channel":"level", "object":"target", "property":"scale.y"}
  ]
})";
    std::string Samples = R"([
  {"time":0,"level":1},
  {"time":1,"level":2}
])";
    std::string Script = R"({
  "format":"MinvexBehavior", "version":1,
  "steps":[
    {"id":"hide","event":"hide","object":"target",
     "actions":[{"kind":"show","object":"target","visible":false}]},
    {"id":"show","event":"show","object":"target",
     "actions":[{"kind":"show","object":"target","visible":true}]}
  ]
})";
};

// Editor operations are explicit and restart from t=0. Only the parsed,
// scene-only factories below may write to the document within this edit.
class PluginWorkspace final {
public:
    explicit PluginWorkspace(EditorDocument& document);
    Result<void> Configure(const PluginSettings& settings);
    Result<void> Clear() { return registry_->Clear(); }
    Result<std::vector<PluginInfo>> Inspect() const { return registry_->Inspect(); }
    Result<void> Apply(double seconds, const PluginEvent& event = {});
private:
    EditorDocument& document_;
    std::unique_ptr<PluginRegistry> registry_;
};
} // namespace lv::editor
