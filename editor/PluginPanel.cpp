#include "EditorUI.h"
#include "core/JsonFile.h"
#include <minvex/DataBinding.h>
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

namespace lv::editor {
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
    ImGui::TextWrapped("Register the enabled modules, then apply once. Save each JSON separately to reuse it.");

    ImGui::SeparatorText("Scene object");
    const auto selected = Document.Selection();
    if (selected) {
        const auto& obj = Document.GetScene().GetObject(selected);
        ImGui::TextWrapped("%s   [%s]", obj.Name.c_str(), obj.UserKey.empty() ? "no key" : obj.UserKey.c_str());
        ImGui::InputText("User key", &pluginKey_);
        if (ImGui::Button("Assign to selection")) Report(Document.SetUserKey(selected,pluginKey_),selected);
    } else ImGui::TextWrapped("Select an object to assign the key used in the JSON.");

    auto field = [&](const char* title, const char* name, std::string& text, std::size_t limit) {
        ImGui::PushID(title);
        ImGui::TextUnformatted(title);
        if (ImGui::InputTextMultiline("##source",&text,{-1,ImGui::GetTextLineHeight()*7},
                                      ImGuiInputTextFlags_AllowTabInput)) pluginDirty_ = true;
        const bool open = ImGui::Button("Open...");
        ImGui::SameLine();
        ImGui::BeginDisabled(pluginDirty_);
        const bool save = ImGui::Button("Save as...");
        ImGui::EndDisabled();
        if (open || save) {
            FilePickerRequest request{open ? FilePickerMode::Open : FilePickerMode::Save,
                FilePickerFilter::Json, directory_, name, title};
            const auto result = picker_ ? picker_(request) : nativeFiles_.Choose(request);
            controls_.Reset();
            if (Report(result) && result.Value() && !result.Value()->empty()) {
                const auto& path = result.Value()->front();
                try {
                    if (open) {
                        text = detail::ReadJsonFile(path,limit).dump(2);
                        pluginDirty_ = true;
                    } else detail::WriteTextFile(text,path,limit);
                    directory_ = path.parent_path();
                    status_ = open ? "Loaded plugin draft." : "Saved plugin settings.";
                } catch (const std::exception& e) {
                    ShowError({open ? ErrorCode::InvalidData : ErrorCode::SceneIo,e.what(),{},path});
                }
            }
        }
        ImGui::PopID();
    };

    ImGui::SeparatorText("Settings");
    auto& draft = pluginDraft_;
    if (ImGui::Checkbox("Data replay",&draft.Replay)) pluginDirty_ = true;
    if (draft.Replay && ImGui::TreeNode("Data binding")) {
        if (ImGui::InputText("Replay ID",&draft.ReplayId)) pluginDirty_ = true;
        field("Bindings","bindings.json",draft.Bindings,MaxDataFileBytes);
        field("Samples","samples.json",draft.Samples,MaxDataFileBytes);
        ImGui::TreePop();
    }
    if (ImGui::Checkbox("Event behavior",&draft.Behavior)) pluginDirty_ = true;
    if (draft.Behavior && ImGui::TreeNode("Behavior script")) {
        if (ImGui::InputText("Behavior ID",&draft.BehaviorId)) pluginDirty_ = true;
        field("Script","behavior.json",draft.Script,1024*1024);
        ImGui::TreePop();
    }
    if (ImGui::Button("Register enabled modules") && Report(plugins_.Configure(draft))) {
        pluginDirty_ = false;
        status_ = "Plugin registration updated.";
    }
    if (pluginDirty_) ImGui::TextWrapped("Register changes to enable Apply and Save as.");

    ImGui::SeparatorText("Run from time zero");
    ImGui::InputDouble("Seconds",&pluginSeconds_,0,0,"%.3f");
    ImGui::InputText("Event",&pluginEvent_.Name);
    ImGui::InputText("Object key",&pluginEvent_.ObjectKey);
    ImGui::InputDouble("Value",&pluginEvent_.Value);
    ImGui::TextWrapped("Leave Event blank for time only. Undo restores the scene.");
    ImGui::BeginDisabled(pluginDirty_ || (!draft.Replay && !draft.Behavior) || Document.IsEditing());
    if (ImGui::Button("Apply once") && Report(plugins_.Apply(pluginSeconds_,pluginEvent_)))
        status_ = "Applied plugin settings to the scene.";
    ImGui::EndDisabled();
    ImGui::End();
}
} // namespace lv::editor
