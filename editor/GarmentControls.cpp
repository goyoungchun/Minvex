#include "EditorUI.h"

#include <imgui.h>

namespace lv::editor {
namespace {
void SourceFitControls(GarmentSpec& draft) {
    auto region = static_cast<int>(draft.Region);
    if (ImGui::Combo("Body region",&region,"Upper body\0Lower body\0Footwear\0Head\0Hand\0")) {
        draft.Region = static_cast<GarmentRegion>(region);
    }
    auto reference = static_cast<int>(draft.ReferenceBody);
    if (ImGui::Combo("Authored on",&reference,"Male preset\0Female preset\0")) {
        draft.ReferenceBody = static_cast<HumanPreset>(reference);
    }
}
} // namespace

void EditorUI::GarmentMenu(ObjectId human) {
    ImGui::BeginDisabled(Document.IsEditing());
    if (ImGui::Button("Add garment")) { ImGui::OpenPopup("Garment patterns"); }
    if (ImGui::BeginPopup("Garment patterns")) {
        for (const auto region : {GarmentRegion::UpperBody,GarmentRegion::LowerBody,GarmentRegion::Footwear,GarmentRegion::Head,GarmentRegion::Hand}) {
            const char* categories[]{"Tops","Bottoms","Shoes","Headwear","Bags"};
            if (!ImGui::BeginMenu(categories[static_cast<unsigned>(region)])) { continue; }
            for (unsigned index = 0; index < static_cast<unsigned>(GarmentStyle::Custom); ++index) {
                const auto style = static_cast<GarmentStyle>(index);
                if (GetGarmentRegion(style) == region && ImGui::MenuItem(GarmentName(style))) {
                    GarmentSpec spec;
                    spec.Style = style;
                    Report(Document.WearGarment(human,spec));
                }
            }
            ImGui::EndMenu();
        }
        ImGui::Separator();
        if (ImGui::BeginMenu("Fit imported asset")) {
            auto& draft = customGarmentDraft_;
            draft.Style = GarmentStyle::Custom;
            SourceFitControls(draft);
            ImGui::TextWrapped("Use a static mesh aligned to the selected human reference pose in meters.");
            const auto library = Document.Assets();
            for (const auto& model : library) {
                const auto path = model->SourcePath.filename().u8string();
                const std::string name(path.begin(),path.end());
                ImGui::PushID(model.get());
                if (ImGui::MenuItem(name.c_str())) {
                    auto spec = draft;
                    spec.Source = model;
                    spec.Fit.SimulateCloth = false;
                    Report(Document.WearGarment(human,spec));
                }
                ImGui::PopID();
            }
            if (library.empty()) { ImGui::TextDisabled("Import a garment model into Assets first."); }
            ImGui::EndMenu();
        }
        ImGui::EndPopup();
    }
    ImGui::EndDisabled();
}

void EditorUI::GarmentControls(ObjectId id,ModelHandle model) {
    if (!ImGui::CollapsingHeader("Garment fitting",ImGuiTreeNodeFlags_DefaultOpen)) { return; }
    const auto& garment = *model->Garment;
    auto& draft = garmentDraft_;
    if (garmentDraftObject_ != id || garmentDraftSource_.lock() != model) {
        garmentDraftObject_ = id;
        garmentDraftSource_ = model;
        draft = garment.Spec;
    }
    auto& fit = draft.Fit;
    const bool custom = draft.Style == GarmentStyle::Custom;
    ImGui::BeginDisabled(Document.IsEditing());
    if (!custom && ImGui::BeginCombo("Pattern",GarmentName(draft.Style))) {
        const auto region = GetGarmentRegion(draft.Style);
        for (unsigned index = 0; index < static_cast<unsigned>(GarmentStyle::Custom); ++index) {
            const auto style = static_cast<GarmentStyle>(index);
            if (GetGarmentRegion(style) == region && ImGui::Selectable(GarmentName(style),style == draft.Style)) {
                draft.Style = style;
            }
        }
        ImGui::EndCombo();
    }
    if (custom) {
        SourceFitControls(draft);
        if (ImGui::TreeNode("Source alignment")) {
            ImGui::DragFloat3("Offset (m)",draft.OffsetMeters.data(),.005f);
            ImGui::DragFloat3("Rotation (deg)",draft.RotationDegrees.data(),.5f,-360,360,"%.1f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::DragFloat("Scale",&draft.SourceScale,.01f,.00001f,100,"%.4f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::TreePop();
        }
    }
    if ((custom ? draft.Region : GetGarmentRegion(draft.Style)) == GarmentRegion::Footwear) {
        for (unsigned i = 0; i < 7; ++i) {
            if (i) { ImGui::SameLine(); }
            const float size = 230.f+10*i;
            const auto label = std::to_string(static_cast<int>(size));
            if (ImGui::SmallButton(label.c_str())) { fit.ShoeLengthMm = size; }
        }
        ImGui::SliderFloat("Shoe length",&fit.ShoeLengthMm,230,290,"%.0f mm",ImGuiSliderFlags_AlwaysClamp);
        ImGui::Text("Applied length %.0f mm",garment.FittedShoeLengthMm);
    } else {
        const char* labels[]{"S","M","L","XL","XXL"};
        for (int i = 0; i < 5; ++i) {
            if (i) { ImGui::SameLine(); }
            if (ImGui::SmallButton(labels[i])) { fit.Size = float(i-1); }
        }
        ImGui::SliderFloat("Between sizes",&fit.Size,-1,3,"%.2f",ImGuiSliderFlags_AlwaysClamp);
    }
    ImGui::SliderFloat("Width",&fit.WidthPercent,75,135,"%.0f%%",ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("Length",&fit.LengthPercent,75,135,"%.0f%%",ImGuiSliderFlags_AlwaysClamp);
    ImGui::Checkbox("Adapt pattern to body",&fit.FollowBody);
    if (custom || IsFabricGarment(draft.Style)) { ImGui::Checkbox("Simulate fabric",&fit.SimulateCloth); }
    if (custom && fit.SimulateCloth && ImGui::TreeNode("Fabric settings")) {
        auto& m = draft.CustomFabric;
        ImGui::DragFloat("Density",&m.SurfaceDensity,.01f,.001f,100,"%.3f kg/m2",ImGuiSliderFlags_AlwaysClamp);
        ImGui::DragFloat("Stretch compliance",&m.StretchCompliance,.000001f,0,10,"%.7f",ImGuiSliderFlags_AlwaysClamp);
        ImGui::DragFloat("Bend compliance",&m.BendCompliance,.05f,0,10000,"%.2f",ImGuiSliderFlags_AlwaysClamp);
        ImGui::Checkbox("Weld coincident seams",&m.WeldSeams);
        ImGui::TreePop();
    }
    ImGui::BeginDisabled(draft == garment.Spec);
    if (ImGui::Button("Apply fitting")) { Report(Document.SetGarment(id,draft),id); }
    ImGui::SameLine();
    if (ImGui::Button("Revert draft")) { draft = garment.Spec; }
    ImGui::EndDisabled();
    ImGui::EndDisabled();
}
} // namespace lv::editor
