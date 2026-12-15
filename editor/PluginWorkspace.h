#pragma once
#include <minvex/DataBinding.h>
#include <minvex/EditorDocument.h>
#include <minvex/Plugin.h>
#include <array>
#include <memory>
#include <utility>

namespace lv::editor {
enum class PluginInput { Bindings, Samples, Script };

class PluginFile {
public:
    PluginFile(const char* label, const char* name, std::size_t limit, std::string initial)
        : Label(label), DefaultName(name), Text(std::move(initial)), limit_(limit), saved_(Text) {}
    const char* Label;
    const char* DefaultName;
    std::string Text;
    const std::filesystem::path& Path() const noexcept { return path_; }
    const std::filesystem::path& Missing() const noexcept { return missing_; }
    bool Dirty() const noexcept { return Text != saved_; }
    void Discard() { Text = saved_; }
    Result<void> Open(const std::filesystem::path& path);
    Result<void> Save(const std::filesystem::path& path);
private:
    friend struct PluginSettings;
    std::size_t limit_;
    std::string saved_;
    std::filesystem::path path_,missing_,boundRoot_;
};

struct PluginSettings {
    static constexpr const char* Manifest="minvex.plugins.json";
    // Explicit project metadata only. Registration and execution are separate.
    Result<bool> LoadProject(const std::filesystem::path& root);
    Result<void> SaveProject(const std::filesystem::path& root);
    bool Managed=false;
    bool Replay = true, Behavior = true;
    std::string ReplayId = "replay", BehaviorId = "visibility";
    std::array<PluginFile,3> Files{{
    {"Bindings","bindings.json",MaxDataFileBytes,R"({
  "format":"MinvexDataBindings", "version":1,
  "bindings":[
    {"channel":"level", "object":"target", "property":"scale.y"}
  ]
})"},
    {"Samples","samples.json",MaxDataFileBytes,R"([
  {"time":0,"level":1},
  {"time":1,"level":2}
])"},
    {"Script","behavior.json",1024*1024,R"({
  "format":"MinvexBehavior", "version":1,
  "steps":[
    {"id":"hide","event":"hide","object":"target",
     "actions":[{"kind":"show","object":"target","visible":false}]},
    {"id":"show","event":"show","object":"target",
     "actions":[{"kind":"show","object":"target","visible":true}]}
  ]
})"}
    }};
    PluginFile& File(PluginInput input) { return Files.at(static_cast<std::size_t>(input)); }
    const PluginFile& File(PluginInput input) const { return Files.at(static_cast<std::size_t>(input)); }
    bool HasUnsavedFiles() const {
        for (const auto& file : Files) if (file.Dirty()) return true;
        return false;
    }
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
