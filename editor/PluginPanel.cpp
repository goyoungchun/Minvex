#include "EditorUI.h"
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

namespace lv::editor {
namespace {
std::string PluginPath(const std::filesystem::path& path) {
    const auto text = path.generic_u8string();
    return {text.begin(), text.end()};
}
}

bool EditorUI::RegisterPlugins() {
    if (!Report(plugins_.Configure(pluginDraft_))) return false;
    pluginNeedsRegistration_ = false;
    status_ = "Plugin registration updated.";
    return true;
}

std::optional<std::filesystem::path> EditorUI::PickPluginFile(const PluginFile& file, FilePickerMode mode) {
    const auto& path = file.Path();
    FilePickerRequest request{mode, FilePickerFilter::Json, path.empty() ? directory_ : path.parent_path(),
        path.empty() ? file.DefaultName : PluginPath(path.filename()), file.Label};
    const auto result = picker_ ? picker_(request) : nativeFiles_.Choose(request);
    controls_.Reset();
    if (!Report(result) || !result.Value() || result.Value()->empty()) return std::nullopt;
    return result.Value()->front();
}

void EditorUI::RequestOpenPlugin(PluginInput input, const std::filesystem::path& path) {
    if (pending_ != Action::None) return;
    pluginInput_ = input;
    Ask(Action::OpenPlugin, path);
}

bool EditorUI::SavePluginFile(PluginFile& file, bool saveAs) {
    auto path = file.Path();
    if (saveAs || path.empty()) {
        auto chosen = PickPluginFile(file, FilePickerMode::Save);
        if (!chosen) return false;
        path = *chosen;
    }
    // Save may run for several files in succession, including ones with no path yet.
    auto sameFile = [&](const std::filesystem::path& other) {
        std::error_code ec;
        return !other.empty() && (path.lexically_normal() == other.lexically_normal()
            || std::filesystem::equivalent(path, other, ec));
    };
    bool inUse = sameFile(Document.Path()) || sameFile(UiDocumentPath()) ||
        (!projectRoot_.empty() && sameFile(projectRoot_/PluginSettings::Manifest));
    for (const auto& other : pluginDraft_.Files) {
        if (&other != &file && sameFile(other.Path())) inUse = true;
    }
    if (inUse) {
        ShowError({ErrorCode::SceneIo,"Another open document is using this file.",
                   "Choose a different JSON file with Save as.",path});
        return false;
    }
    if (!Report(file.Save(path))) return false;
    directory_ = path.parent_path();
    status_ = "Saved " + PluginPath(path.filename());
    return true;
}

std::span<PluginFile> EditorUI::PendingPluginFiles() {
    if (pending_ == Action::OpenPlugin) return {&pluginDraft_.File(pluginInput_), 1};
    return pluginDraft_.Files;
}

void EditorUI::ListUnsavedPlugins() {
    ImGui::TextUnformatted("Save these JSON files before continuing?");
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 40);
    for (const auto& file : PendingPluginFiles()) {
        if (file.Dirty()) ImGui::BulletText("%s  /  %s", file.Label,
            file.Path().empty() ? "Choose a location" : PluginPath(file.Path()).c_str());
    }
    ImGui::PopTextWrapPos();
}

void EditorUI::PluginPanel() {
    if (!pluginPanel_) return;
    if (!ImGui::Begin("Plugins", &pluginPanel_)) { ImGui::End(); return; }

    ImGui::SeparatorText("Registered modules");
    const auto rows = plugins_.Inspect();
    if (rows && !rows.Value().empty()) {
        for (const auto& row : rows.Value()) {
            ImGui::TextWrapped("%s  /  %s", row.Id.c_str(), row.Module.c_str());
            ImGui::TextDisabled("API %u   %s", row.ApiVersion, row.Active ? "Running" : "Stopped");
            for (const auto& dep : row.Dependencies) ImGui::BulletText("Requires %s", dep.c_str());
        }
    } else ImGui::TextDisabled("No modules registered");
    ImGui::TextWrapped("Save each JSON separately. Register enabled modules before applying them.");
    if (!projectRoot_.empty()) {
        if (ImGui::Button("Save project plugin settings") && Report(pluginDraft_.SaveProject(projectRoot_)))
            status_="Saved plugin IDs, enabled modules and relative JSON paths.";
        ImGui::TextWrapped("Save JSON files inside the project first. Opening a project never runs actions.");
    }

    ImGui::SeparatorText("Scene object");
    const auto selected = Document.Selection();
    if (selected) {
        const auto& obj = Document.GetScene().GetObject(selected);
        ImGui::TextWrapped("%s   [%s]", obj.Name.c_str(), obj.UserKey.empty() ? "no key" : obj.UserKey.c_str());
        ImGui::InputText("User key", &pluginKey_);
        if (ImGui::Button("Assign to selection")) Report(Document.SetUserKey(selected,pluginKey_),selected);
    } else ImGui::TextWrapped("Select an object to assign the key used in the JSON.");

    auto& draft = pluginDraft_;
    auto field = [&](PluginInput input) {
        auto& file = draft.File(input);
        ImGui::PushID(file.Label);
        ImGui::TextUnformatted(file.Label);
        if (ImGui::InputTextMultiline("##source",&file.Text,{-1,ImGui::GetTextLineHeight()*7},
                                      ImGuiInputTextFlags_AllowTabInput)) pluginNeedsRegistration_ = true;
        if (!file.Missing().empty())
            ImGui::TextWrapped("Missing or unreadable: %s",PluginPath(file.Missing()).c_str());
        if (ImGui::Button(file.Missing().empty()?"Open...":"Reconnect...")) {
            if (auto path = PickPluginFile(file, FilePickerMode::Open)) RequestOpenPlugin(input, *path);
        }
        ImGui::SameLine();
        if (ImGui::Button("Save as...")) SavePluginFile(file, true);
        if (!file.Path().empty()) {
            ImGui::SameLine();
            if (ImGui::Button("Save")) SavePluginFile(file, false);
        }
        if (file.Dirty()) {
            ImGui::SameLine();
            ImGui::TextUnformatted("Unsaved");
        }
        if (!file.Path().empty()) ImGui::TextDisabled("%s", PluginPath(file.Path()).c_str());
        ImGui::PopID();
    };

    ImGui::SeparatorText("Settings");
    if (ImGui::Checkbox("Data replay",&draft.Replay)) pluginNeedsRegistration_ = true;
    if (draft.Replay && ImGui::TreeNode("Data binding")) {
        if (ImGui::InputText("Replay ID",&draft.ReplayId)) pluginNeedsRegistration_ = true;
        field(PluginInput::Bindings);
        field(PluginInput::Samples);
        ImGui::TreePop();
    }
    if (ImGui::Checkbox("Event behavior",&draft.Behavior)) pluginNeedsRegistration_ = true;
    if (draft.Behavior && ImGui::TreeNode("Behavior script")) {
        ImGui::TextWrapped("Scene actions: move, show, camera, play. Text requires a C++ UiCanvas.");
        if (ImGui::InputText("Behavior ID",&draft.BehaviorId)) pluginNeedsRegistration_ = true;
        field(PluginInput::Script);
        ImGui::TreePop();
    }
    if (ImGui::Button("Register enabled modules")) RegisterPlugins();
    if (pluginNeedsRegistration_) ImGui::TextWrapped("Register changes to enable Apply.");
    for (const auto& file : draft.Files) {
        if (!file.Missing().empty()) ImGui::BulletText("Reconnect: %s",file.Label);
        if (file.Dirty()) ImGui::BulletText("Unsaved: %s",file.Label);
    }

    ImGui::SeparatorText("Run from time zero");
    ImGui::InputDouble("Seconds",&pluginSeconds_,0,0,"%.3f");
    ImGui::InputText("Event",&pluginEvent_.Name);
    ImGui::InputText("Object key",&pluginEvent_.ObjectKey);
    ImGui::InputDouble("Value",&pluginEvent_.Value);
    ImGui::TextWrapped("Leave Event blank for time only. Undo restores the scene.");
    ImGui::BeginDisabled(pluginNeedsRegistration_ || (!draft.Replay && !draft.Behavior) || Document.IsEditing());
    if (ImGui::Button("Apply once") && Report(plugins_.Apply(pluginSeconds_,pluginEvent_)))
        status_ = "Applied plugin settings to the scene.";
    ImGui::EndDisabled();
    ImGui::End();
}
} // namespace lv::editor
