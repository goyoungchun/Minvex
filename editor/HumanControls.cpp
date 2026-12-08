#include "EditorUI.h"

#include "assets/HumanFields.h"
#include <imgui.h>
#include <cfloat>

namespace lv::editor {
void EditorUI::HumanControls(lv::ObjectId id, lv::ModelHandle model) {
    if (!ImGui::CollapsingHeader("Body measurements", ImGuiTreeNodeFlags_DefaultOpen)) { return; }
    const auto& body = *model->Human;
    if (humanDraftObject_ != id || humanDraftSource_.lock() != model) {
        humanDraftObject_ = id;
        humanDraftSource_ = model;
        humanDraft_ = body.Requested;
    }

    ImGui::TextWrapped("Auto follows the preset, height, and weight. Apply to update the mesh and rig.");
    ImGui::BeginDisabled(Document.IsEditing());
    if (ImGui::BeginTable("Measurements", 3, ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Measurement");
        ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthFixed, 84.f);
        ImGui::TableSetupColumn("Automatic", ImGuiTableColumnFlags_WidthFixed, 45.f);
        for (const auto& field : lv::detail::HumanFields) {
            auto& input = humanDraft_.*field.Value;
            float value = input == 0.f ? body.Measurements.*field.Value : input;
            ImGui::PushID(field.Key);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::AlignTextToFramePadding();
            ImGui::TextWrapped("%s", field.Label);
            ImGui::TableSetColumnIndex(1);
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::DragFloat("##Value", &value, .2f, 0, 0, field.Unit[0] == 'k' ? "%.1f kg" : "%.1f cm")) { input = value; }
            ImGui::TableSetColumnIndex(2);
            if (ImGui::SmallButton(input == 0.f ? "Auto*" : "Auto")) { input = 0.f; }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    ImGui::BeginDisabled(humanDraft_ == body.Requested);
    if (ImGui::Button("Apply measurements")) { Report(Document.SetHumanMeasurements(id, humanDraft_), id); }
    ImGui::SameLine();
    if (ImGui::Button("Revert draft")) { humanDraft_ = body.Requested; }
    ImGui::EndDisabled();
    if (ImGui::Button("Use preset values")) { humanDraft_ = {}; }
    ImGui::EndDisabled();
    ImGui::TextLinkOpenURL("Mesh and rig by Drazen (CC BY 4.0)",
        "https://sketchfab.com/3d-models/rigged-low-poly-male-female-figures-blender-ce0604608f96477a875569ff28e15889");
}
} // namespace lv::editor
