#include "EditorUI.h"
#include "core/Utf8Path.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>
#include <algorithm>
#include <string_view>
#include <sokol_app.h>

namespace lv::editor {
namespace {
bool StyleEditor(UiStyle& s) {
    bool changed=ImGui::ColorEdit4("Text",s.Text.data());
    const char* labels[]={"Fill top left","Fill top right","Fill bottom right","Fill bottom left"};
    for (int i=0;i<4;++i) {changed=ImGui::ColorEdit4(labels[i],s.Fill[i].data())||changed;}
    if (ImGui::Button("Use top left as solid fill")) {s.Fill.fill(s.Fill[0]);changed=true;}
    changed=ImGui::DragFloat4("Corner radius",s.Radius.data(),.5f,0,4096)||changed;
    changed=ImGui::ColorEdit4("Border",s.Border.data())||changed;changed=ImGui::DragFloat("Border width",&s.BorderWidth,.25f,0,1024)||changed;
    changed=ImGui::ColorEdit4("Shadow",s.Shadow.data())||changed;changed=ImGui::DragFloat("Shadow X",&s.ShadowX,.5f,-1024,1024)||changed;changed=ImGui::DragFloat("Shadow Y",&s.ShadowY,.5f,-1024,1024)||changed;changed=ImGui::DragFloat("Shadow blur",&s.ShadowBlur,.5f,0,128)||changed;changed=ImGui::SliderFloat("Opacity",&s.Opacity,0,1)||changed;return changed;
}
template<class T> bool InheritToggle(const char* label,std::optional<T>& value,const T& fallback) {bool override=value.has_value();if (!ImGui::Checkbox(label,&override)) {return false;}if (override) {value=fallback;}else {value.reset();}return true;}
void OptionalNumber(const char* label, std::optional<double>& value) {
    ImGui::PushID(label);
    InheritToggle(label,value,0.0);
    if (value) {
        ImGui::SetNextItemWidth(-1);
        ImGui::InputDouble("##value",&*value,0,0,"%.15g");
    }
    ImGui::PopID();
}
bool RunEditor(UiTextRun& run,const UiElement& e,const std::vector<UiFont>& fonts) {
    bool changed=ImGui::InputTextMultiline("Run text",&run.Text);changed=InheritToggle("Override color",run.Color,e.Normal.Text)||changed;if (run.Color) {changed=ImGui::ColorEdit4("Run color",run.Color->data())||changed;}
    changed=InheritToggle("Override size",run.Size,e.Typography.Size)||changed;if (run.Size) {changed=ImGui::DragFloat("Run size",&*run.Size,.5f,1,256)||changed;}
    changed=InheritToggle("Override weight",run.Weight,e.Typography.Weight)||changed;if (run.Weight) {changed=ImGui::SliderInt("Run weight",&*run.Weight,100,900)||changed;}
    changed=InheritToggle("Override tracking",run.LetterSpacing,e.Typography.LetterSpacing)||changed;if (run.LetterSpacing) {changed=ImGui::DragFloat("Run tracking",&*run.LetterSpacing,.1f,-32,128)||changed;}
    changed=InheritToggle("Override italic",run.Italic,e.Typography.Italic)||changed;if (run.Italic) {changed=ImGui::Checkbox("Run italic",&*run.Italic)||changed;}
    changed=InheritToggle("Override underline",run.Underline,e.Typography.Underline)||changed;if (run.Underline) {changed=ImGui::Checkbox("Run underline",&*run.Underline)||changed;}
    changed=InheritToggle("Override strike",run.StrikeThrough,e.Typography.StrikeThrough)||changed;if (run.StrikeThrough) {changed=ImGui::Checkbox("Run strike",&*run.StrikeThrough)||changed;}
    bool fontOverride=run.Family.has_value()||run.FontFile.has_value();if (ImGui::Checkbox("Override font",&fontOverride)) {if (fontOverride) {run.Family=e.Typography.Family;run.FontFile=e.Typography.FontFile;}else {run.Family.reset();run.FontFile.reset();}changed=true;}
    if (fontOverride) {const auto current=run.Family.value_or(e.Typography.Family);if (ImGui::BeginCombo("Run font",current.empty() ? "OS default":current.c_str())) {if (ImGui::Selectable("OS default",current.empty())) {run.Family="";run.FontFile=std::filesystem::path{};changed=true;}for (std::size_t i=0;i<fonts.size();++i) {ImGui::PushID(static_cast<int>(i));if (ImGui::Selectable((fonts[i].Family+(fonts[i].File.empty() ? "":" (Font folder)")).c_str())) {run.Family=fonts[i].Family;run.FontFile=fonts[i].File;changed=true;}ImGui::PopID();}ImGui::EndCombo();}}
    return changed;
}
}
bool EditorUI::UiHasFocus() const {for (auto* w=ImGui::GetCurrentContext()->NavWindow;w;w=w->ParentWindow) {if (std::string_view(w->Name)=="UI Designer") {return true;}}return false;}
void EditorUI::FinishUiEdit() {if (Viewport.Ui.History().Value().Editing) {Report(Viewport.Ui.CommitEdit());}}
void EditorUI::UiUndo(bool redo) {FinishUiEdit();const auto state=Viewport.Ui.History().Value();if (redo ? state.CanRedo:state.CanUndo) {Report(redo ? Viewport.Ui.Redo():Viewport.Ui.Undo());if (!Viewport.Ui.Get(uiSelected_)) {uiSelected_=NoUi;}}}
bool EditorUI::SaveUi(const std::filesystem::path& path) {FinishUiEdit();if (!Report(Viewport.Ui.Save(path))) {return false;}uiSavedPath_=path;const auto value=path.u8string();uiPath_={value.begin(),value.end()};return true;}
void EditorUI::RequestLoadUi(const std::filesystem::path& path) {FinishUiEdit();uiPending_=UiPending::Load;uiPendingPath_=path;const auto value=(uiSavedPath_.empty() ? std::filesystem::path("screen.mvxui.json"):uiSavedPath_).u8string();uiSavePath_={value.begin(),value.end()};if (!Viewport.Ui.History().Value().Dirty) {ApplyUiPending();}}
void EditorUI::RequestClearUi() {FinishUiEdit();uiPending_=UiPending::Clear;const auto value=(uiSavedPath_.empty() ? std::filesystem::path("screen.mvxui.json"):uiSavedPath_).u8string();uiSavePath_={value.begin(),value.end()};if (!Viewport.Ui.History().Value().Dirty) {ApplyUiPending();}}
void EditorUI::ApplyUiPending() {const auto action=uiPending_;uiPending_=UiPending::None;if (action==UiPending::Load) {if (Report(Viewport.Ui.Load(uiPendingPath_))) {uiSelected_=NoUi;uiSavedPath_=uiPendingPath_;const auto text=uiPendingPath_.u8string();uiPath_={text.begin(),text.end()};const auto directory=Viewport.Ui.FontDirectory().Value().u8string();uiFontPath_={directory.begin(),directory.end()};}}else if (action==UiPending::Clear) {Report(Viewport.Ui.Clear());uiSelected_=NoUi;uiSavedPath_.clear();uiPath_="screen.mvxui.json";}else if (action==UiPending::Quit) {uiAllowQuit_=true;RequestQuit();uiAllowQuit_=false;}}
void EditorUI::ResolveUiPending(UnsavedChoice choice) {if (choice==UnsavedChoice::Cancel) {uiPending_=UiPending::None;return;}if (choice==UnsavedChoice::Save&&!SaveUi(detail::PathFromUtf8(uiSavePath_))) {return;}ApplyUiPending();}
void EditorUI::UiUnsavedDialog() {if (uiPending_!=UiPending::None&&error_.empty()) {ImGui::OpenPopup("Unsaved UI changes");}if (ImGui::BeginPopupModal("Unsaved UI changes",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {ImGui::TextUnformatted("Save UI changes before continuing?");ImGui::InputText("Save UI to",&uiSavePath_);if (ImGui::Button("Save UI")) {ResolveUiPending(UnsavedChoice::Save);if (uiPending_==UiPending::None) {ImGui::CloseCurrentPopup();}}ImGui::SameLine();if (ImGui::Button("Discard UI")) {ResolveUiPending(UnsavedChoice::Discard);ImGui::CloseCurrentPopup();}ImGui::SameLine();if (ImGui::Button("Cancel")) {ResolveUiPending(UnsavedChoice::Cancel);ImGui::CloseCurrentPopup();}ImGui::EndPopup();}}
bool EditorUI::EditUiNumber(UiElement& element) {
    if (!ImGui::CollapsingHeader("Number input",ImGuiTreeNodeFlags_DefaultOpen)) { return false; }
    if (uiNumberObject_ != element.Id || uiNumberSource_ != *element.Number) {
        uiNumberObject_ = element.Id;
        uiNumberSource_ = uiNumberDraft_ = *element.Number;
    }
    OptionalNumber("Initial value",uiNumberDraft_.InitialValue);
    OptionalNumber("Minimum",uiNumberDraft_.Minimum);
    OptionalNumber("Maximum",uiNumberDraft_.Maximum);
    ImGui::InputText("Unit",&uiNumberDraft_.Unit);
    ImGui::BeginDisabled(uiNumberDraft_ == uiNumberSource_);
    const bool apply = ImGui::Button("Apply number settings");
    ImGui::EndDisabled();
    if (apply) { element.Number = uiNumberDraft_; }

    if (uiPreview_) {
        const auto reading = Viewport.Ui.GetNumberInput(element.Id);
        if (reading) {
            const auto& value = reading.Value();
            if (value.State == UiNumberState::Empty) { ImGui::TextDisabled("Preview value is empty"); }
            else { ImGui::TextWrapped("Preview: %s%s",value.Text.c_str(),value.State == UiNumberState::Invalid ? " (invalid)" : ""); }
        }
        if (ImGui::SmallButton("Reset preview value")) { Report(Viewport.Ui.SetNumberInputValue(element.Id,uiNumberSource_.InitialValue)); }
    }
    return apply;
}
void EditorUI::UiDesigner() {
    if (!uiDesigner_) {FinishUiEdit();return;}if (const auto* inspector=ImGui::FindWindowByName("Inspector")) {if (inspector->DockId) {ImGui::SetNextWindowDockID(inspector->DockId,ImGuiCond_FirstUseEver);}}if (!ImGui::Begin("UI Designer",&uiDesigner_)) {FinishUiEdit();ImGui::End();return;}
    auto& canvas=Viewport.Ui;
    ImGui::TextUnformatted("Screen UI / logical pixels");ImGui::Checkbox("Interact with UI in viewport",&uiPreview_);
    const auto history=canvas.History().Value();ImGui::BeginDisabled(!history.CanUndo&&!history.Editing);if (ImGui::Button("Undo UI")) {UiUndo();}ImGui::EndDisabled();ImGui::SameLine();ImGui::BeginDisabled(!history.CanRedo);if (ImGui::Button("Redo UI")) {UiUndo(true);}ImGui::EndDisabled();ImGui::SameLine();ImGui::TextUnformatted(history.Dirty ? "Unsaved UI changes":"UI saved");
    const char* elementNames[]{"Text","Button","Panel","Number"};
    for (int i=0; i<4; ++i) {
        const auto label = std::string("+ ")+elementNames[i];
        const float rowEnd = ImGui::GetCursorScreenPos().x+ImGui::GetContentRegionAvail().x;
        if (i && rowEnd-ImGui::GetItemRectMax().x >= ImGui::CalcTextSize(label.c_str()).x+24) { ImGui::SameLine(); }
        if (!ImGui::Button(label.c_str())) { continue; }
        FinishUiEdit();
        UiElement e;
        e.Kind = static_cast<UiKind>(i);
        e.Name = elementNames[i];
        e.Layout.Y = 24+static_cast<float>(canvas.Elements().Value().size())*64;
        const auto parent = canvas.Get(uiSelected_);
        if (parent && parent.Value().Kind == UiKind::Panel) { e.Parent=uiSelected_; e.Layout.X=e.Layout.Y=0; }
        if (e.Kind != UiKind::Text) { e.Normal.Fill.fill({.16f,.22f,.32f,1}); e.Normal.Radius.fill(12); e.Normal.Shadow={0,0,0,.25f}; }
        if (e.Kind == UiKind::Text) { e.Text="Minvex 텍스트"; }
        if (e.Kind == UiKind::Button || e.Kind == UiKind::NumberInput) {
            e.Text = e.Kind == UiKind::Button ? "Button" : "Enter a number";
            if (e.Kind == UiKind::NumberInput) { e.Number.emplace(); }
            else { e.Typography.Horizontal = UiAlign::Center; }
            e.Hover = e.Normal; e.Hover->Fill.fill({.25f,.42f,.8f,1});
            e.Pressed = e.Normal; e.Pressed->Fill.fill({.12f,.23f,.52f,1});
            e.Focused = e.Normal; e.Focused->Border={.5f,.75f,1,1}; e.Focused->BorderWidth=2;
        }
        const auto added = canvas.Add(e);
        if (Report(added)) { uiSelected_ = added.Value(); }
    }
    ImGui::InputText("UI file",&uiPath_);if (ImGui::Button("Save UI")) {SaveUi(detail::PathFromUtf8(uiPath_));}ImGui::SameLine();if (ImGui::Button("Load UI")) {RequestLoadUi(detail::PathFromUtf8(uiPath_));}ImGui::SameLine();if (ImGui::Button("New UI")) {RequestClearUi();}
    ImGui::InputText("Font directory",&uiFontPath_);if (ImGui::Button("Create / use Font folder")) {FinishUiEdit();Report(canvas.SetFontDirectory(detail::PathFromUtf8(uiFontPath_),true));}
    ImGui::SameLine();if (ImGui::Button("Refresh fonts")) {auto fonts=canvas.Fonts();if (fonts) {uiFonts_=std::move(fonts.Value());Report(canvas.RefreshFonts());}else {ShowError(fonts.Error());}}
    ImGui::TextWrapped("Font files: TTF, OTF, TTC. Save UI separately from Scene. Fonts stay on this computer or in the selected folder.");
    const auto elements=canvas.Elements().Value();for (const auto& e:elements) {ImGui::PushID(static_cast<int>(e.Id));const auto label=(e.Parent ? "  ":"")+(e.Name.empty() ? std::string("Unnamed"):e.Name);if (ImGui::Selectable(label.c_str(),e.Id==uiSelected_)) {FinishUiEdit();uiSelected_=e.Id;}ImGui::PopID();}
    auto selected=canvas.Get(uiSelected_);if (selected) {auto e=selected.Value();bool changed=false;ImGui::Separator();changed=ImGui::InputText("Name",&e.Name)||changed;changed=ImGui::InputText("Binding key",&e.BindingKey)||changed;if (e.Kind!=UiKind::Panel&&e.Runs.empty()) {changed=ImGui::InputTextMultiline(e.Number ? "Placeholder" : "Text",&e.Text)||changed;}
        if (e.Number) { changed = EditUiNumber(e) || changed; }
        std::string parentLabel="Viewport";for (const auto& item:elements) {if (item.Id==e.Parent) {parentLabel=item.Name;}}if (ImGui::BeginCombo("Parent panel",parentLabel.c_str())) {if (ImGui::Selectable("Viewport",e.Parent==NoUi)) {e.Parent=NoUi;changed=true;}for (const auto& item:elements) {if (item.Id==e.Id||item.Kind!=UiKind::Panel) {continue;}ImGui::PushID(static_cast<int>(item.Id));if (ImGui::Selectable(item.Name.empty() ? "Unnamed panel":item.Name.c_str(),item.Id==e.Parent)) {e.Parent=item.Id;changed=true;}ImGui::PopID();}ImGui::EndCombo();}
        changed=ImGui::Checkbox("Visible",&e.Visible)||changed;ImGui::SameLine();changed=ImGui::Checkbox("Enabled",&e.Enabled)||changed;changed=ImGui::Checkbox("Block scene input",&e.BlocksInput)||changed;
        auto& l=e.Layout;changed=ImGui::DragFloat("X",&l.X,1,-65536,65536)||changed;changed=ImGui::DragFloat("Y",&l.Y,1,-65536,65536)||changed;changed=ImGui::DragFloat("Width",&l.Width,1,1,2048)||changed;changed=ImGui::DragFloat("Height",&l.Height,1,1,2048)||changed;
        int ws=static_cast<int>(l.WidthSizing),hs=static_cast<int>(l.HeightSizing);if (ImGui::Combo("Width sizing",&ws,"Fixed\0Fill\0Hug\0")) {l.WidthSizing=static_cast<UiSizing>(ws);changed=true;}if (ImGui::Combo("Height sizing",&hs,"Fixed\0Fill\0Hug\0")) {l.HeightSizing=static_cast<UiSizing>(hs);changed=true;}changed=ImGui::Checkbox("Absolute in parent flow",&l.Absolute)||changed;changed=ImGui::InputInt("Flow order",&l.Order)||changed;changed=ImGui::DragFloat("Flex weight",&l.Flex,.1f,.001f,1000)||changed;
        if (ImGui::TreeNode("Sizing limits")) {changed=ImGui::DragFloat("Minimum width",&l.MinWidth,1,1,2048)||changed;changed=ImGui::DragFloat("Maximum width",&l.MaxWidth,1,1,2048)||changed;changed=ImGui::DragFloat("Minimum height",&l.MinHeight,1,1,2048)||changed;changed=ImGui::DragFloat("Maximum height",&l.MaxHeight,1,1,2048)||changed;ImGui::TreePop();}
        if (e.Kind==UiKind::Panel&&ImGui::CollapsingHeader("Auto layout",ImGuiTreeNodeFlags_DefaultOpen)) {auto& c=e.Container;int flow=static_cast<int>(c.Flow),align=static_cast<int>(c.Align),justify=static_cast<int>(c.Justify),overflow=static_cast<int>(c.Overflow);if (ImGui::Combo("Flow",&flow,"Absolute\0Row\0Column\0Grid\0")) {c.Flow=static_cast<UiFlow>(flow);changed=true;}changed=ImGui::DragFloat4("Container padding",c.Padding.data(),.5f,0,1024)||changed;changed=ImGui::DragFloat("Horizontal gap",&c.GapX,.5f,0,2048)||changed;changed=ImGui::DragFloat("Vertical gap",&c.GapY,.5f,0,2048)||changed;if (c.Flow==UiFlow::Grid) {changed=ImGui::SliderInt("Columns",&c.Columns,1,64)||changed;}if (ImGui::Combo("Justify",&justify,"Start\0Center\0End\0Space between\0Space around\0")) {c.Justify=static_cast<UiJustify>(justify);changed=true;}if (ImGui::Combo("Cross align",&align,"Start\0Center\0End\0Stretch\0")) {c.Align=static_cast<UiCrossAlign>(align);changed=true;}if (ImGui::Combo("Overflow",&overflow,"Visible\0Clip\0Scroll\0")) {c.Overflow=static_cast<UiOverflow>(overflow);changed=true;}if (c.Overflow==UiOverflow::Scroll) {auto boxes=canvas.ResolveLayout(Viewport.OutputWidth()/sapp_dpi_scale(),Viewport.OutputHeight()/sapp_dpi_scale());if (boxes) {for (const auto& box:boxes.Value()) {if (box.Id==e.Id) {float offsets[]{box.ScrollX,box.ScrollY};if (ImGui::DragFloat2("Preview scroll",offsets,1,0,2000000)) {Report(canvas.SetScroll(e.Id,offsets[0],offsets[1]));}}}}}}
        changed=ImGui::SliderFloat("Anchor X",&l.AnchorX,0,1)||changed;changed=ImGui::SliderFloat("Anchor Y",&l.AnchorY,0,1)||changed;changed=ImGui::SliderFloat("Pivot X",&l.PivotX,0,1)||changed;changed=ImGui::SliderFloat("Pivot Y",&l.PivotY,0,1)||changed;changed=ImGui::SliderAngle("Rotation",&l.Rotation,-180,180)||changed;changed=ImGui::DragFloat("Scale X",&l.ScaleX,.01f,.01f,16)||changed;changed=ImGui::DragFloat("Scale Y",&l.ScaleY,.01f,.01f,16)||changed;changed=ImGui::InputInt("Z order",&l.Z)||changed;
        bool clipped=e.Clip.has_value();if (ImGui::Checkbox("Clip to viewport rectangle",&clipped)) {if (clipped) {e.Clip=UiRect{0,0,500,500};}else {e.Clip.reset();}changed=true;}if (e.Clip) {changed=ImGui::DragFloat("Clip X",&e.Clip->X)||changed;changed=ImGui::DragFloat("Clip Y",&e.Clip->Y)||changed;changed=ImGui::DragFloat("Clip width",&e.Clip->Width,1,0,65536)||changed;changed=ImGui::DragFloat("Clip height",&e.Clip->Height,1,0,65536)||changed;}
        if (e.Kind!=UiKind::Panel&&ImGui::CollapsingHeader("Typography",ImGuiTreeNodeFlags_DefaultOpen)) {auto& t=e.Typography;
            if (ImGui::BeginCombo("Font",t.Family.empty() ? "OS default":t.Family.c_str())) {if (ImGui::Selectable("OS default",t.Family.empty()&&t.FontFile.empty())) {t.Family.clear();t.FontFile.clear();changed=true;}for (std::size_t i=0;i<uiFonts_.size();++i) {const auto& f=uiFonts_[i];ImGui::PushID(static_cast<int>(i));const auto label=f.Family+(f.File.empty() ? "":" (Font folder)");if (ImGui::Selectable(label.c_str(),t.Family==f.Family&&t.FontFile==f.File)) {t.Family=f.Family;t.FontFile=f.File;changed=true;}ImGui::PopID();}ImGui::EndCombo();}
            changed=ImGui::DragFloat("Font size",&t.Size,.5f,1,256)||changed;changed=ImGui::SliderInt("Weight",&t.Weight,100,900)||changed;changed=ImGui::Checkbox("Italic",&t.Italic)||changed;ImGui::SameLine();changed=ImGui::Checkbox("Underline",&t.Underline)||changed;changed=ImGui::Checkbox("Strike through",&t.StrikeThrough)||changed;changed=ImGui::Checkbox("Word wrap",&t.Wrap)||changed;changed=ImGui::DragFloat("Line height",&t.LineHeight,.01f,.5f,4)||changed;changed=ImGui::DragFloat("Letter spacing",&t.LetterSpacing,.1f,-32,128)||changed;
            int h=static_cast<int>(t.Horizontal),v=static_cast<int>(t.Vertical);if (ImGui::Combo("Horizontal",&h,"Start\0Center\0End\0")) {t.Horizontal=static_cast<UiAlign>(h);changed=true;}if (ImGui::Combo("Vertical",&v,"Start\0Center\0End\0")) {t.Vertical=static_cast<UiAlign>(v);changed=true;}changed=ImGui::DragFloat4("Padding L T R B",t.Padding.data(),.5f,0,1024)||changed;
        }
        if (e.Kind!=UiKind::Panel&&!e.Number&&ImGui::CollapsingHeader("Rich text runs",ImGuiTreeNodeFlags_DefaultOpen)) {bool rich=!e.Runs.empty();if (ImGui::Checkbox("Use rich text",&rich)) {if (rich) {UiTextRun run;run.Text=e.Text;e.Runs.push_back(std::move(run));}else {e.Text.clear();for (const auto& run:e.Runs) {e.Text+=run.Text;}e.Runs.clear();}changed=true;}
            int erase=-1;for (std::size_t i=0;i<e.Runs.size();++i) {ImGui::PushID(static_cast<int>(i));if (ImGui::TreeNode("Run","Run %zu",i+1)) {changed=RunEditor(e.Runs[i],e,uiFonts_)||changed;if (i&&ImGui::SmallButton("Move earlier")) {std::swap(e.Runs[i-1],e.Runs[i]);changed=true;}ImGui::SameLine();if (ImGui::SmallButton("Remove run")) {erase=static_cast<int>(i);}ImGui::TreePop();}ImGui::PopID();}if (erase>=0) {e.Runs.erase(e.Runs.begin()+erase);if (e.Runs.empty()) {e.Text.clear();}changed=true;}if (e.Runs.size()<128&&ImGui::Button("Add run")) {UiTextRun run;run.Text="Text";e.Runs.push_back(std::move(run));changed=true;}}
        if (ImGui::CollapsingHeader("Normal style",ImGuiTreeNodeFlags_DefaultOpen)) {ImGui::PushID("normal");changed=StyleEditor(e.Normal)||changed;ImGui::PopID();}
        if (e.Kind==UiKind::Button||e.Number) {const char* names[]={"Hover style","Pressed style","Focused style","Disabled style"};std::optional<UiStyle>* states[]={&e.Hover,&e.Pressed,&e.Focused,&e.Disabled};for (int i=0;i<4;++i) {ImGui::PushID(i);bool enabled=states[i]->has_value();if (ImGui::Checkbox(names[i],&enabled)) {if (enabled) {*states[i]=e.Normal;}else {states[i]->reset();}changed=true;}if (*states[i]&&ImGui::TreeNode("Edit state")) {changed=StyleEditor(**states[i])||changed;ImGui::TreePop();}ImGui::PopID();}}
        if (changed) {if (!canvas.History().Value().Editing) {Report(canvas.BeginEdit());}auto result=canvas.Set(e.Id,e);if (!result) {uiStatus_=result.Error().Message;}else {uiStatus_.clear();}}
        if (ImGui::Button("Delete UI subtree")) {FinishUiEdit();Report(canvas.Remove(e.Id));uiSelected_=NoUi;}
    }
    if (Viewport.UiError) {ImGui::TextWrapped("UI preview: %s",Viewport.UiError->Message.c_str());if (ImGui::Button("Retry preview")) {Report(canvas.RefreshFonts());}}
    if (canvas.History().Value().Editing) {if (ImGui::IsKeyPressed(ImGuiKey_Escape,false)&&!ImGui::GetIO().WantTextInput) {Report(canvas.CancelEdit());ImGui::ClearActiveID();}else if (!ImGui::IsAnyItemActive()) {FinishUiEdit();}}
    if (!uiStatus_.empty()) {ImGui::TextWrapped("%s",uiStatus_.c_str());}ImGui::End();
}
bool EditorUI::UiViewportInput(float x,float y,float width,float height,bool hovered,bool modal) {
    auto& ui=Viewport.Ui;const auto& io=ImGui::GetIO();uiNumberFocus_=false;
    if (!uiPreview_||io.AppFocusLost||modal) {Report(ui.ProcessInput({UiInputType::Cancel},0,0));uiPointerDown_=false;return false;}
    const float logicalWidth=Viewport.OutputWidth()/sapp_dpi_scale(),logicalHeight=Viewport.OutputHeight()/sapp_dpi_scale();
    const float px=(io.MousePos.x-x)*logicalWidth/width,py=(io.MousePos.y-y)*logicalHeight/height;width=logicalWidth;height=logicalHeight;bool blocked=false;
    auto send=[&](UiInputType type, char32_t character = 0) {
        const auto r=ui.ProcessInput({type,std::clamp(px,-1000000.f,1000000.f),std::clamp(py,-1000000.f,1000000.f),io.KeyShift,false,0,0,character},width,height);
        return Report(r) && r.Value();
    };
    const bool moved = send(UiInputType::Move);
    blocked = (hovered||uiPointerDown_) && moved;
    if (hovered&&ImGui::IsMouseClicked(0)) {
        uiPointerDown_=send(UiInputType::Down);blocked=uiPointerDown_||blocked;
        if (uiPointerDown_) { ImGui::SetWindowFocus(); }
    }
    if (hovered&&io.MouseWheel!=0) {const auto r=ui.ProcessInput({UiInputType::Scroll,px,py,false,false,0,-io.MouseWheel*32},width,height);if (r) {blocked=r.Value()||blocked;}else {ShowError(r.Error());}}
    if (ImGui::IsMouseReleased(0)) {blocked=send(UiInputType::Up)||blocked;uiPointerDown_=false;}
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)&&!io.WantTextInput) {
        if (ImGui::IsKeyPressed(ImGuiKey_Tab,false) && !io.KeyCtrl && !io.KeySuper) { blocked=send(UiInputType::Tab)||blocked; }
        uiNumberFocus_ = ui.Focused() && bool(ui.GetNumberInput(ui.Focused()));
        if (uiNumberFocus_) {
            if (ImGui::IsKeyPressed(ImGuiKey_Escape,false)) { send(UiInputType::Dismiss); }
            else if (io.KeyCtrl || io.KeySuper) {
                if (ImGui::IsKeyPressed(ImGuiKey_A,false)) { send(UiInputType::SelectAll); }
            } else {
                if (ImGui::IsKeyPressed(ImGuiKey_Backspace)) { send(UiInputType::Backspace); }
                if (ImGui::IsKeyPressed(ImGuiKey_Delete,false)) { send(UiInputType::ClearNumber); }
                for (const auto character : io.InputQueueCharacters) { send(UiInputType::Character,character); }
            }
        } else {
            if (ImGui::IsKeyPressed(ImGuiKey_Enter,false)||ImGui::IsKeyPressed(ImGuiKey_Space,false)) {blocked=send(UiInputType::ActivateDown)||blocked;}
            if (ImGui::IsKeyReleased(ImGuiKey_Enter)||ImGui::IsKeyReleased(ImGuiKey_Space)) {blocked=send(UiInputType::ActivateUp)||blocked;}
        }
    }
    const auto events=ui.PollActivations();if (events) {for (auto id:events.Value()) {uiStatus_="Activated UI #"+std::to_string(id);}}return blocked;
}
}
