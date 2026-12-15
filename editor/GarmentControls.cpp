#include "EditorUI.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace lv::editor {
namespace {
constexpr DebugColor ReferenceColor{.34f,.67f,1,.36f};
constexpr DebugColor PatternColor{1,1,1,.62f};
constexpr DebugColor PinColor{1,.68f,.16f,1};
constexpr DebugColor ColliderColor{.25f,1,.56f,.70f};

const MeshData& FirstMesh(const ModelAsset& model) {
    return model.Meshes.at(model.Parts.front().MeshIndex).Primitives.front().Geometry;
}

Vec3 Position(const Vertex& vertex) { return {vertex.Position[0],vertex.Position[1],vertex.Position[2]}; }

void DrawMesh(DebugDraw& draw, const MeshData& mesh, DebugColor color) {
    const auto stride = std::max<std::size_t>(1,(mesh.Indices.size()/3+2999)/3000)*3;
    for (std::size_t i = 0; i < mesh.Indices.size(); i += stride) {
        for (std::size_t j = 0; j < 3; ++j) {
            draw.DrawLine(Position(mesh.Vertices[mesh.Indices[i+j]]),
                          Position(mesh.Vertices[mesh.Indices[i+(j+1)%3]]),color);
        }
    }
}

void FabricControls(GarmentSpec& draft) {
    const auto region=draft.Style==GarmentStyle::Custom ? draft.Region : GetGarmentRegion(draft.Style);
    if ((region!=GarmentRegion::UpperBody && region!=GarmentRegion::LowerBody) ||
        draft.Style==GarmentStyle::Dress || draft.Style==GarmentStyle::HoodedCloak) {
        draft.Fit.Fabric=GarmentFabric::Standard;
        return;
    }
    int fabric=static_cast<int>(draft.Fit.Fabric);
    if (ImGui::Combo("Fabric fit",&fabric,"Standard\0Body-hugging\0")) {
        draft.Fit.Fabric=static_cast<GarmentFabric>(fabric);
        if (draft.Fit.Fabric==GarmentFabric::BodyHugging) { draft.Fit.FollowBody=true; }
    }
}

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
            for (const auto& entry:GarmentCatalog()) {
                if (GetGarmentRegion(entry.Style)!=region) { continue; }
                const bool primary=std::string_view(entry.Filename)==GarmentSourceFilename(entry.Style);
                if (garmentSourceDirectory_.empty() && !primary) { continue; }
                if (ImGui::MenuItem(entry.Name)) {
                    try {
                        GarmentSpec spec;
                        spec.Style=entry.Style;
                        spec.Fit.Fabric=entry.DefaultFabric;
                        if (!garmentSourceDirectory_.empty()) {
                            spec.Source=garmentSources_.LoadModel(garmentSourceDirectory_/entry.Filename);
                        }
                        Report(Document.WearGarment(human,spec));
                    } catch (const std::exception& error) {
                        ShowError({ErrorCode::InvalidArgument,error.what(),{},{}},human);
                    }
                }
            }
            ImGui::EndMenu();
        }
        ImGui::Separator();
        if (ImGui::BeginMenu("Fit imported asset")) {
            auto& draft = customGarmentDraft_;
            if (ImGui::BeginCombo("Pattern",GarmentName(draft.Style))) {
                for (unsigned index=0;index<=static_cast<unsigned>(GarmentStyle::HoodedCloak);++index) {
                    const auto style=static_cast<GarmentStyle>(index);
                    if (ImGui::Selectable(GarmentName(style),style==draft.Style)) { draft.Style=style; }
                }
                ImGui::EndCombo();
            }
            if (draft.Style==GarmentStyle::Custom) {
                SourceFitControls(draft);
                ImGui::TextWrapped("Export one static triangle primitive in metres. Align to the reference T-pose with +Y up and +Z forward.");
            } else {
                ImGui::TextWrapped("Choose a matching static mesh with +Y up and +Z forward. The pattern fits it to the body.");
            }
            FabricControls(draft);
            const auto library = Document.Assets();
            for (const auto& model : library) {
                const auto path = model->SourcePath.filename().u8string();
                const std::string name(path.begin(),path.end());
                ImGui::PushID(model.get());
                if (ImGui::MenuItem(name.c_str())) {
                    auto spec = draft;
                    spec.Source = model;
                    spec.Fit.SimulateCloth = IsFabricGarment(spec.Style);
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
        garmentMeasurements_.reset();
        if (IsFabricGarment(draft.Style) || draft.Style==GarmentStyle::Custom) {
            try { garmentMeasurements_=MeasureGarment(model); }
            catch (const std::invalid_argument&) { /* A partial imported rig can have no complete torso section. */ }
        }
        garmentContacts_.reset();
        garmentAlignmentSpec_.reset();
        showGarmentAlignment_ = false;
        garmentPinDraft_ = 0;
    }
    auto& fit = draft.Fit;
    const bool custom = draft.Style == GarmentStyle::Custom;
    ImGui::BeginDisabled(Document.IsEditing());
    if (!custom && !garmentSourceDirectory_.empty() && IsFabricGarment(draft.Style)) {
        const auto region=GetGarmentRegion(draft.Style);
        const char* selected="Generated pattern";
        auto previousFabric=GarmentFabric::Standard;
        if (draft.Source) {
            selected="Imported pattern";
            for (const auto& item:GarmentCatalog()) {
                if (draft.Source->SourcePath.filename()==item.Filename) {
                    selected=item.Name;
                    previousFabric=item.DefaultFabric;
                    break;
                }
            }
        }
        if (ImGui::BeginCombo("Garment",selected)) {
            for (const auto& item:GarmentCatalog()) {
                if (GetGarmentRegion(item.Style)!=region || !IsFabricGarment(item.Style)) { continue; }
                const auto path=garmentSourceDirectory_/item.Filename;
                std::error_code ec;
                if (!std::filesystem::is_regular_file(path,ec)) { continue; }
                if (ImGui::Selectable(item.Name,draft.Source && draft.Source->SourcePath.filename()==item.Filename)) {
                    try {
                        auto source=garmentSources_.LoadModel(path);
                        const auto sizing=draft.Fit;
                        draft={};
                        draft.Style=item.Style;
                        draft.Source=std::move(source);
                        draft.Fit=sizing;
                        if (sizing.FollowBody && sizing.Fabric==previousFabric) { draft.Fit.Fabric=item.DefaultFabric; }
                    } catch (const std::exception& e) {
                        ShowError({ErrorCode::AssetLoad,e.what(),"Check the garment catalog.",path},id);
                    }
                }
            }
            ImGui::EndCombo();
        }
    }
    if (!custom && ImGui::BeginCombo("Pattern",GarmentName(draft.Style))) {
        const auto region = GetGarmentRegion(draft.Style);
        for (unsigned index = 0; index <= static_cast<unsigned>(GarmentStyle::HoodedCloak); ++index) {
            const auto style = static_cast<GarmentStyle>(index);
            if (style==GarmentStyle::Custom || (!draft.Source && !*GarmentSourceFilename(style))) { continue; }
            if (GetGarmentRegion(style) == region && ImGui::Selectable(GarmentName(style),style == draft.Style)) {
                if (style != draft.Style) {
                    try {
                        auto source=draft.Source;
                        std::error_code error;
                        if (source && !garmentSourceDirectory_.empty() &&
                            std::filesystem::equivalent(source->SourcePath,garmentSourceDirectory_/GarmentSourceFilename(draft.Style),error)) {
                            if (*GarmentSourceFilename(style)) {
                                source=garmentSources_.LoadModel(garmentSourceDirectory_/GarmentSourceFilename(style));
                            }
                        }
                        draft.Style=style;
                        draft.Source=std::move(source);
                    } catch (const std::exception& error) {
                        ShowError({ErrorCode::InvalidArgument,error.what(),{},{}},id);
                    }
                }
            }
        }
        ImGui::EndCombo();
    }
    if (custom || draft.Source) {
        if (custom) { SourceFitControls(draft); }
        const auto path=draft.Source->SourcePath.filename().u8string();
        const std::string name(path.begin(),path.end());
        ImGui::Text("Source: %s",name.c_str());
        if (ImGui::TreeNode("Source alignment")) {
            ImGui::DragFloat3("Offset (m)",draft.OffsetMeters.data(),.005f);
            ImGui::DragFloat3("Rotation (deg)",draft.RotationDegrees.data(),.5f,-360,360,"%.1f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::DragFloat("Scale",&draft.SourceScale,.01f,custom ? .00001f : .01f,custom ? 100.f : 3.f,"%.4f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::TreePop();
        }
    }
    const auto& applied = garment.FitReport;
    if ((custom ? draft.Region : GetGarmentRegion(draft.Style)) == GarmentRegion::Footwear) {
        for (unsigned i = 0; i < 7; ++i) {
            if (i) { ImGui::SameLine(); }
            const float size = 230.f+10*i;
            const auto label = std::to_string(static_cast<int>(size));
            if (ImGui::SmallButton(label.c_str())) { fit.ShoeLengthMm = size; }
        }
        ImGui::SliderFloat("Shoe length",&fit.ShoeLengthMm,230,290,"%.0f mm",ImGuiSliderFlags_AlwaysClamp);
        if (applied.AppliedShoeLengthMm > 0) {
            ImGui::Text("Requested %.1f mm | graded %.1f mm | applied %.1f mm",
                        applied.Requested.ShoeLengthMm,applied.ShoeLengthAfterGradingMm,applied.AppliedShoeLengthMm);
            if (applied.ShoeLengthIncreasedForClearance) { ImGui::TextWrapped("Applied length includes foot clearance."); }
        }
    } else {
        const char* labels[]{"S","M","L","XL","XXL"};
        for (int i = 0; i < 5; ++i) {
            if (i) { ImGui::SameLine(); }
            if (ImGui::SmallButton(labels[i])) { fit.Size = float(i-1); }
        }
        ImGui::SliderFloat("Between sizes",&fit.Size,-1,3,"%.2f",ImGuiSliderFlags_AlwaysClamp);
    }
    const bool fittedSkirt=draft.Style==GarmentStyle::PleatedSkirt && fit.Fabric==GarmentFabric::BodyHugging;
    ImGui::BeginDisabled(fittedSkirt);
    ImGui::SliderFloat("Width",&fit.WidthPercent,75,135,"%.0f%%",ImGuiSliderFlags_AlwaysClamp);
    ImGui::EndDisabled();
    if (fittedSkirt) { ImGui::TextWrapped("Width follows the body. Size adjusts skirt length only."); }
    ImGui::SliderFloat("Length",&fit.LengthPercent,75,135,"%.0f%%",ImGuiSliderFlags_AlwaysClamp);
    auto fitMode = fit.FollowBody ? 1 : 0;
    if (ImGui::Combo("Pattern fit",&fitMode,"Fixed pattern\0Fit to body\0")) {
        fit.FollowBody = fitMode == 1;
        if (!fit.FollowBody) { fit.Fabric=GarmentFabric::Standard; }
    }
    FabricControls(draft);
    const auto& [low,high] = applied.RestBoundsMeters;
    ImGui::Text("Applied %s mesh (W x H x D) %.1f x %.1f x %.1f cm",applied.BodyAdapted ? "body-fit" : "fixed",
                100*(high.X-low.X),100*(high.Y-low.Y),100*(high.Z-low.Z));
    if (garmentMeasurements_) {
        const auto& measured=*garmentMeasurements_;
        ImGui::TextDisabled("Applied garment  /  reference pose in cm");
        if (ImGui::BeginTable("##applied-fit",4,ImGuiTableFlags_RowBg|ImGuiTableFlags_SizingStretchSame)) {
            for (const auto* label:{"Section","Body","Fabric","Ease"}) { ImGui::TableSetupColumn(label); }
            ImGui::TableHeadersRow();
            const auto section=[](const char* label,const FitSection& s) {
                if (!s.GarmentCm) { return; }
                ImGui::TableNextColumn(); ImGui::TextUnformatted(label);
                ImGui::TableNextColumn(); ImGui::Text("%.1f",s.BodyCm);
                ImGui::TableNextColumn(); ImGui::Text("%.1f",*s.GarmentCm);
                ImGui::TableNextColumn(); ImGui::Text("%+.1f",*s.EaseCm);
            };
            section("Chest",measured.Chest);
            section("Waist",measured.Waist);
            section("Hips",measured.Hips);
            ImGui::EndTable();
        }
        if (measured.LengthCm) { ImGui::Text("Length %.1f cm",*measured.LengthCm); }
        if (measured.SleeveLengthCm) { ImGui::Text("Sleeve %.1f cm",*measured.SleeveLengthCm); }
        if (measured.InseamCm) { ImGui::Text("Inseam %.1f cm",*measured.InseamCm); }
        if (draft!=garment.Spec) { ImGui::TextWrapped("Apply fitting to update these measurements."); }
    }
    if (custom || IsFabricGarment(draft.Style)) { ImGui::Checkbox("Simulate fabric",&fit.SimulateCloth); }
    if (custom && fit.SimulateCloth && ImGui::TreeNode("Fabric settings")) {
        auto& m = draft.CustomFabric;
        ImGui::DragFloat("Density",&m.SurfaceDensity,.01f,.001f,100,"%.3f kg/m2",ImGuiSliderFlags_AlwaysClamp);
        ImGui::DragFloat("Stretch compliance",&m.StretchCompliance,.000001f,0,10,"%.7f",ImGuiSliderFlags_AlwaysClamp);
        ImGui::DragFloat("Bend compliance",&m.BendCompliance,.05f,0,10000,"%.2f",ImGuiSliderFlags_AlwaysClamp);
        ImGui::Checkbox("Weld coincident seams",&m.WeldSeams);
        if (draft.CustomPins.empty()) { ImGui::TextDisabled("Pins follow the top seam."); }
        ImGui::InputScalar("Source vertex",ImGuiDataType_U32,&garmentPinDraft_);
        ImGui::SameLine();
        if (ImGui::SmallButton("Add pin") && std::ranges::find(draft.CustomPins,garmentPinDraft_) == draft.CustomPins.end()) {
            draft.CustomPins.push_back(garmentPinDraft_);
        }
        for (auto pin = draft.CustomPins.begin(); pin != draft.CustomPins.end(); ++pin) {
            ImGui::PushID(static_cast<int>(pin-draft.CustomPins.begin()));
            ImGui::Text("Vertex %u",*pin);
            ImGui::SameLine();
            const bool remove = ImGui::SmallButton("Remove");
            ImGui::PopID();
            if (remove) { draft.CustomPins.erase(pin); break; }
        }
        ImGui::TreePop();
    }
    ImGui::BeginDisabled(draft == garment.Spec);
    if (ImGui::Button("Apply fitting")) { Report(Document.SetGarment(id,draft),id); }
    ImGui::SameLine();
    if (ImGui::Button("Revert draft")) { draft = garment.Spec; }
    ImGui::EndDisabled();
    ImGui::EndDisabled();

    const auto& scene = Document.GetScene();
    if (const auto motion = scene.GetClothMotion(id)) {
        ImGui::Text("%s | peak %.1f mm/s | mesh travel %.1f mm",motion->IsSettled() ? "Settled" : "Settling",
                    1000*motion->PeakSpeed,1000*motion->PeakPublishedDisplacement);
    }
    if (custom) {
        ImGui::Checkbox("Show source alignment",&showGarmentAlignment_);
        if (showGarmentAlignment_) {
            if (garmentAlignmentSpec_ != draft) { BuildGarmentAlignment(draft); }
            ImGui::TextWrapped("Reference body in blue, aligned pattern in white, pins in orange and collision capsules in green.");
            ImGui::TextWrapped("Reference T-pose: +Y up, +Z forward. Use Offset, Rotation and Scale to align the pattern.");
            if (garmentAlignmentBounds_) {
                const auto [alignedMin,alignedMax] = *garmentAlignmentBounds_;
                const auto span = std::max({alignedMax.X-alignedMin.X,alignedMax.Y-alignedMin.Y,alignedMax.Z-alignedMin.Z});
                ImGui::Text("Aligned width / height / depth: %.3f / %.3f / %.3f m",
                            alignedMax.X-alignedMin.X,alignedMax.Y-alignedMin.Y,alignedMax.Z-alignedMin.Z);
                if (span > 3.f || span < .015f) {
                    ImGui::TextWrapped("Check the source units and Scale. A centimetre export needs a ×0.01 conversion to metres.");
                }
            }
            if (!garmentAlignmentError_.empty()) { ImGui::TextWrapped("%s",garmentAlignmentError_.c_str()); }
        }
    }
    if (ImGui::Button("Check body penetration")) {
        try { garmentContacts_ = scene.InspectGarmentContact(id); }
        catch (const std::invalid_argument& error) { ShowError({ErrorCode::InvalidArgument,error.what(),{}, {}}); }
    }
    if (garmentContacts_) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Clear marks")) { garmentContacts_.reset(); }
    }
    if (garmentContacts_) {
        ImGui::TextWrapped("%zu of %zu samples exceeded 1 mm at the time of the check. Maximum depth %.1f mm.",
                          garmentContacts_->Penetrations.size(),garmentContacts_->SampleCount,1000*garmentContacts_->MaxDepth);
    }
}

void EditorUI::BuildGarmentAlignment(const GarmentSpec& spec) {
    garmentAlignmentSpec_ = spec;
    garmentAlignmentDraw_.Clear();
    garmentAlignmentBounds_.reset();
    garmentAlignmentError_.clear();
    auto draft = spec;
    draft.Fit.FollowBody = false;
    draft.Fit.Fabric = GarmentFabric::Standard;
    const auto reference = MakeHumanModel(draft.ReferenceBody);
    DrawMesh(garmentAlignmentDraw_,FirstMesh(*reference),ReferenceColor);
    try {
        // The preview lives in a temporary scene so pin and topology validation cannot edit the document.
        Scene preview;
        const auto body = preview.AddModel(reference);
        draft.Fit.SimulateCloth = false;
        draft.CustomPins.clear();
        const auto rigid = MakeGarmentModel(reference,draft);
        garmentAlignmentBounds_ = rigid->ModelBounds;
        DrawMesh(garmentAlignmentDraw_,FirstMesh(*rigid),PatternColor);
        draft.Fit.SimulateCloth = true;
        draft.CustomPins = spec.CustomPins;
        const auto cloth = preview.WearGarment(body,draft);
        const auto& model = *preview.GetObject(cloth).Model;
        const auto& mesh = FirstMesh(model);
        for (const auto pin : model.Garment->Pins) {
            const auto p = Position(mesh.Vertices[pin]);
            constexpr float r = .005f;
            garmentAlignmentDraw_.DrawLine({p.X-r,p.Y,p.Z},{p.X+r,p.Y,p.Z},PinColor);
            garmentAlignmentDraw_.DrawLine({p.X,p.Y-r,p.Z},{p.X,p.Y+r,p.Z},PinColor);
            garmentAlignmentDraw_.DrawLine({p.X,p.Y,p.Z-r},{p.X,p.Y,p.Z+r},PinColor);
        }
        for (const auto& capsule : preview.GetGarmentColliders(cloth)) {
            garmentAlignmentDraw_.DrawCapsule(capsule.Start,capsule.End,capsule.Radius,ColliderColor,12);
        }
    } catch (const std::exception& error) {
        garmentAlignmentError_ = error.what();
    }
}

void EditorUI::DrawGarmentOverlay(float x, float y, ViewportSize size) {
    if (Document.Selection() != garmentDraftObject_ || garmentDraftSource_.expired() ||
        (!showGarmentAlignment_ && !garmentContacts_)) { return; }
    const auto& scene = Document.GetScene();
    const auto view = scene.MainCamera.ViewProjection(Viewport.Aspect());
    const auto world = scene.GetWorldTransform(garmentDraftObject_);
    const auto project = [&](const Mat4& matrix, Vec3 p) -> std::optional<ImVec2> {
        const auto q = matrix.TransformPoint(p);
        const auto& m = matrix.Elements;
        const auto w = m[3]*p.X+m[7]*p.Y+m[11]*p.Z+m[15];
        if (w <= 0 || q.Z < 0 || q.Z > w) { return std::nullopt; }
        return ImVec2{x+(.5f+.5f*q.X/w)*size.Width,y+(.5f-.5f*q.Y/w)*size.Height};
    };
    auto* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect({x,y},{x+size.Width,y+size.Height},true);
    if (showGarmentAlignment_) {
        const auto clip = view*world;
        for (const auto& line : garmentAlignmentDraw_.Lines()) {
            const auto a = project(clip,line.Start), b = project(clip,line.End);
            const auto& c = line.Color;
            if (a && b) { draw->AddLine(*a,*b,ImGui::ColorConvertFloat4ToU32({c[0],c[1],c[2],c[3]})); }
        }
    }
    if (garmentContacts_) {
        for (const auto& contact : garmentContacts_->Penetrations) {
            const auto a = project(view,contact.Position), b = project(view,contact.BodySurface);
            constexpr auto red = IM_COL32(255,84,66,220);
            if (a && b) { draw->AddLine(*a,*b,red); }
            if (a) { draw->AddCircleFilled(*a,2,red,6); }
        }
    }
    draw->PopClipRect();
}
} // namespace lv::editor
