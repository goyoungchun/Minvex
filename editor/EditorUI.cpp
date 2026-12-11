#include "EditorUI.h"
#include "core/Utf8Path.h"

#include <imgui.h>
#include <imgui_internal.h> // Pinned docking release: initial layout builder only.
#include <misc/cpp/imgui_stdlib.h>
#include <sokol_app.h>
#include <util/sokol_imgui.h>

#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <numbers>
#include <unordered_map>
#include <unordered_set>
#include <ImGuizmo.h>

namespace lv::editor {
namespace {
std::string Text(const std::filesystem::path& path) { const auto s = path.generic_u8string(); return {s.begin(),s.end()}; }
bool ModelFile(const std::filesystem::path& path) {
    auto ext = path.extension().string();
    std::transform(ext.begin(),ext.end(),ext.begin(),[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext == ".gltf" || ext == ".glb" || ext == ".obj" || ext == ".fbx";
}
void Id(ObjectId id) { ImGui::PushID(reinterpret_cast<void*>(static_cast<std::uintptr_t>(id))); }
bool ContainsText(std::string_view text, std::string_view filter) {
    return filter.empty() || std::ranges::search(text,filter,[](unsigned char a, unsigned char b) {
        return std::tolower(a) == std::tolower(b);
    }).begin() != text.end();
}
bool VecInput(const char* label, Vec3& value, float speed = 0.05f) {
    float xyz[]{value.X,value.Y,value.Z};
    if (!ImGui::DragFloat3(label,xyz,speed)) { return false; } value = {xyz[0],xyz[1],xyz[2]}; return true;
}
bool RotationInput(Quaternion& value) {
    const auto length = std::hypot(std::hypot(double(value.X),double(value.Y)),std::hypot(double(value.Z),double(value.W)));
    const double x = value.X/length, y = value.Y/length, z = value.Z/length, w = value.W/length;
    constexpr double degrees = 180/std::numbers::pi;
    float angles[]{static_cast<float>(std::atan2(2*(w*x+y*z),1-2*(x*x+y*y))*degrees),
        static_cast<float>(std::asin(std::clamp(2*(w*y-z*x),-1.0,1.0))*degrees),
        static_cast<float>(std::atan2(2*(w*z+x*y),1-2*(y*y+z*z))*degrees)};
    if (!ImGui::DragFloat3("Rotation (deg)",angles,1)) { return false; }
    const double ax = angles[0]/degrees/2, ay = angles[1]/degrees/2, az = angles[2]/degrees/2;
    const auto cx = std::cos(ax), cy = std::cos(ay), cz = std::cos(az), sx = std::sin(ax), sy = std::sin(ay), sz = std::sin(az);
    value = {static_cast<float>(sx*cy*cz-cx*sy*sz),static_cast<float>(cx*sy*cz+sx*cy*sz),
        static_cast<float>(cx*cy*sz-sx*sy*cz),static_cast<float>(cx*cy*cz+sx*sy*sz)};
    return true;
}
}
void EditorUI::Record(ConsoleLevel level,std::string message,std::filesystem::path source,ObjectId object) {
    if (message.size() > 8192) {std::size_t end=8192;while (end && (static_cast<unsigned char>(message[end])&0xC0) == 0x80) {--end;}message.resize(end);}
    if (consoleEntries_.size() == 256) {consoleEntries_.erase(consoleEntries_.begin());}
    consoleEntries_.push_back({level,detail::RenderClockSeconds(),std::move(message),std::move(source),object});
}
void EditorUI::ShowError(const Error& error,ObjectId object) { error_ = error.Message + "\n" + error.Hint + (error.SourcePath.empty() ? "" : "\n"+Text(error.SourcePath));Record(ConsoleLevel::Error,error.Message+"\n"+error.Hint,error.SourcePath,object); }
void EditorUI::InitializeSession(std::filesystem::path preferences,std::filesystem::path sample,std::filesystem::path documentation,bool persist) {
    preferencesPath_=std::move(preferences);samplePath_=std::move(sample);documentationPath_=std::move(documentation);persistPreferences_=persist;
    if (persist) {auto loaded=preferences_.Load(preferencesPath_);if (!loaded) {Record(ConsoleLevel::Warning,loaded.Error().Message,preferencesPath_);}else {std::error_code ec;if (std::filesystem::is_directory(preferences_.Directory,ec)) {directory_=preferences_.Directory;}}}
}
void EditorUI::PersistPreferences() {
    if (!persistPreferences_) {return;}preferences_.Directory=directory_;const auto saved=preferences_.Save(preferencesPath_);if (!saved) {Record(ConsoleLevel::Warning,saved.Error().Message,preferencesPath_);}
}
void EditorUI::Remember(const std::filesystem::path& path,RecentKind kind) {try {preferences_.Touch(path,kind);directory_=preferences_.Directory;PersistPreferences();}catch (const std::exception& e) {Record(ConsoleLevel::Warning,e.what(),preferencesPath_);}}
void EditorUI::Shutdown() noexcept {try {PersistPreferences();CancelImportPreview();loader_.reset();reloads_.clear();watcher_.Clear();}catch (...) {}Viewport.Clear();}
void EditorUI::Import(const std::filesystem::path& path, bool place) {
    if (importQueue_.size()>=32) {ShowError({ErrorCode::InsufficientResource,"At most 32 files can be queued for Import Preview.","Finish or cancel the current import first.",path});return;}
    importQueue_.push_back({path,place});if (importQueue_.size() == 1) {importSettings_={};copyImport_=!projectRoot_.empty();RefreshImportPreview(importSettings_);}
}
void EditorUI::RefreshImportPreview(const ImportSettings& settings) {
    if (importQueue_.empty()) {return;}
    CancelPreviewJob();importSettings_=settings;importCandidate_.reset();importError_.reset();
    if (backgroundImport_) {if (!loader_) {loader_=std::make_unique<AssetLoader>();}auto job=loader_->Submit(importQueue_.front().Path,settings);if (job) {previewJob_=job.Value();}else {importError_=job.Error();}return;}
    auto candidate=Document.PreviewModel(importQueue_.front().Path,settings);
    if (candidate) {importCandidate_=candidate.Value();}else {importError_=candidate.Error();Record(ConsoleLevel::Error,candidate.Error().Message,candidate.Error().SourcePath);}
}
void EditorUI::CancelPreviewJob() {if (previewJob_ && loader_) {(void)loader_->Cancel(*previewJob_);(void)loader_->Forget(*previewJob_);}previewJob_.reset();}
void EditorUI::AdvanceImportPreview() {CancelPreviewJob();importCandidate_.reset();importError_.reset();if (!importQueue_.empty()) {importQueue_.erase(importQueue_.begin());}if (!importQueue_.empty()) {RefreshImportPreview(importSettings_);}}
void EditorUI::CancelImportPreview() {CancelPreviewJob();importQueue_.clear();importCandidate_.reset();importError_.reset();status_="Import cancelled; Scene and assets retained.";}
bool EditorUI::ConfirmImportPreview() {
    if (!importCandidate_ || importQueue_.empty()) {return false;}
    auto model=importCandidate_;
    if (copyImport_ && !projectRoot_.empty()) {
        try {model=CopyModelToProject(model,projectRoot_/"assets");}
        catch (const std::exception& e) {importError_=Error{ErrorCode::AssetLoad,e.what(),"Refresh the preview, fix dependencies, or choose external references.",importQueue_.front().Path};Record(ConsoleLevel::Error,e.what(),importQueue_.front().Path);return false;}
    }
    const bool place=importQueue_.front().Place;auto committed=Document.CommitImport(model,place);
    if (!committed) {importError_=committed.Error();Record(ConsoleLevel::Error,committed.Error().Message,model->SourcePath);return false;}
    selectedAsset_=committed.Value();assetInspector_=true;welcome_=false;
    if (place) {FrameScene();}
    status_="Imported "+Text(model->SourcePath.filename());Remember(model->SourcePath,RecentKind::Model);Record(ConsoleLevel::Info,status_,model->SourcePath,place ? Document.Selection():NoObject);
    for (const auto& warning:model->Warnings) {Record(ConsoleLevel::Warning,warning,model->SourcePath);}
    AdvanceImportPreview();return true;
}
void EditorUI::FrameScene(bool selected) {
    if (Document.GetScene().Size() == 0) { status_ = "Add a model to frame the scene."; return; }
    try {
        const float aspect = Viewport.Aspect();
        const auto object = selected ? Document.Selection() : NoObject;
        Report(Document.SetCamera(detail::FitSceneCamera(Document.GetScene(),aspect,object)),object);
    } catch (const std::exception& e) { ShowError({ErrorCode::InvalidState,e.what(),"Place a visible model in the Scene first.",{}}); }
}
void EditorUI::ReimportAsset(AssetId asset) {
    if (!Report(Document.ReimportModel(asset))) {return;}
    for (const auto& model:Document.Assets()) {if (model->Id == asset) {status_="Reimported "+Text(model->SourcePath.filename());Record(ConsoleLevel::Info,status_,model->SourcePath);for (const auto& warning:model->Warnings) {Record(ConsoleLevel::Warning,warning,model->SourcePath);}}}
}
void EditorUI::Ask(Action action) {if (HasImportPreview()) {Record(ConsoleLevel::Warning,"Finish or cancel Import Preview before changing the document.");return;}if (action==Action::Quit&&!uiAllowQuit_) {FinishUiEdit();if (Viewport.Ui.History().Value().Dirty) {uiPending_=UiPending::Quit;const auto path=uiSavedPath_.empty() ? std::filesystem::path("screen.mvxui.json"):uiSavedPath_;const auto text=path.u8string();uiSavePath_={text.begin(),text.end()};return;}}pending_ = action; if (!Document.IsDirty()) { ApplyPending(); } }
void EditorUI::RequestOpen(const std::filesystem::path& path) { openPath_ = path; Ask(Action::Open); }
void EditorUI::RequestQuickOpen(const std::filesystem::path& path) {openPath_=path;Ask(Action::QuickOpen);}
void EditorUI::RequestNew() { Ask(Action::New); }
void EditorUI::RequestQuit() { Ask(Action::Quit); }
void EditorUI::ApplyPending() {
    switch (pending_) {
    case Action::New: Document.New(); surfaceHits_.clear(); selectedAsset_ = 0; controls_.Reset();welcome_=false; status_ = "New Scene"; break;
    case Action::Open:
        if (Report(Document.Open(openPath_))) {
            surfaceHits_.clear(); selectedAsset_ = 0; controls_.Reset();welcome_=false;projectRoot_.clear();
            const auto scenes=Document.Path().parent_path();std::error_code ec;
            if (scenes.filename() == "scenes" && std::filesystem::is_directory(scenes.parent_path()/"assets",ec)) {projectRoot_=scenes.parent_path();}
            status_ = "Opened " + Text(openPath_);Remember(openPath_,RecentKind::Scene);Record(ConsoleLevel::Info,status_,openPath_);
        }
        break;
    case Action::QuickOpen: {
        if (!ModelFile(openPath_)) {ShowError({ErrorCode::UnsupportedFeature,"Choose a supported glTF, GLB, OBJ or FBX model.","Check the file extension.",openPath_});break;}
        const auto opened=Document.OpenModel(openPath_,{},Viewport.Aspect());
        if (Report(opened)) {surfaceHits_.clear();selectedAsset_=Document.GetScene().GetObject(opened.Value()).Model->Id;controls_.Reset();welcome_=false;projectRoot_.clear();status_="Quick Open: "+Text(openPath_.filename());Remember(openPath_,RecentKind::Model);Record(ConsoleLevel::Info,status_,openPath_,opened.Value());for (const auto& warning:Document.Assets().front()->Warnings) {Record(ConsoleLevel::Warning,warning,openPath_);}}
        break;
    }
    case Action::Project: {
        std::filesystem::path root,assets;
        try {
            root=std::filesystem::absolute(openPath_).lexically_normal();assets=root/"assets";
            if (!std::filesystem::is_directory(root)) {throw std::invalid_argument("Choose an existing workspace folder.");}
            std::filesystem::create_directories(assets);std::filesystem::create_directories(root/"scenes");
        } catch (const std::exception& e) {
            ShowError({ErrorCode::SceneIo,e.what(),"Choose a writable project folder; the previous Scene was retained.",openPath_});break;
        }
        Document.New();surfaceHits_.clear();selectedAsset_=0;controls_.Reset();welcome_=false;
        projectRoot_=std::move(root);directory_=std::move(assets);PersistPreferences();
        status_="Workspace: "+Text(projectRoot_);Record(ConsoleLevel::Info,status_,projectRoot_);
        break;
    }
    case Action::Quit: quit_ = true; break;
    default: break;
    }
    pending_ = Action::None;
}
void EditorUI::FileDialog(Dialog type) {
    controls_.Reset();cameraDrag_=false;dialog_=type;
    FilePickerRequest request;request.Directory=directory_;
    request.Title=type == Dialog::QuickOpen ? "Open Model":type == Dialog::Import ? "Import Assets":type == Dialog::Open ? "Open Scene":type == Dialog::Save ? "Save Scene As":type == Dialog::Project ? "Choose a project workspace folder":"Minvex";
    const bool save=type == Dialog::Save || type == Dialog::PoseFull || type == Dialog::PosePartial || type == Dialog::QualitySave || type == Dialog::TelemetryJson || type == Dialog::TelemetryCsv;
    request.Mode=save ? FilePickerMode::Save:type == Dialog::Import ? FilePickerMode::Multiple:type == Dialog::Project ? FilePickerMode::Folder:FilePickerMode::Open;
    request.Filter=(type == Dialog::QuickOpen || type == Dialog::Import) ? FilePickerFilter::Model:type == Dialog::Open || type == Dialog::Save ? FilePickerFilter::Scene:type == Dialog::PoseFull || type == Dialog::PosePartial || type == Dialog::PoseLoad ? FilePickerFilter::Pose:type == Dialog::QualitySave || type == Dialog::QualityLoad ? FilePickerFilter::Quality:type == Dialog::TelemetryCsv ? FilePickerFilter::Csv:FilePickerFilter::Json;
    request.Name=type == Dialog::Save ? (Document.Path().empty() ? "Scene.mvxscene.json":Text(Document.Path().filename())):type == Dialog::QualitySave ? "Profile.mvxquality.json":type == Dialog::TelemetryCsv ? "Telemetry.csv":type == Dialog::TelemetryJson ? "Telemetry.json":"Pose.mvxpose.json";
    if (type == Dialog::Save && !Document.Path().empty()) {request.Directory=Document.Path().parent_path();}
    else if (type == Dialog::Save && !projectRoot_.empty()) {request.Directory=projectRoot_/"scenes";}
    if (type == Dialog::PoseFull || type == Dialog::PosePartial || type == Dialog::PoseLoad) {poseObject_=Document.Selection();}
    const auto selected=picker_ ? picker_(request):nativeFiles_.Choose(request);dialog_=Dialog::None;controls_.Reset();
    if (!Report(selected)) {return;}
    if (!selected.Value()) {if (save) {pending_=Action::None;}return;}
    const auto paths=*selected.Value();if (paths.empty()) {return;}
    if (save) {if (SaveDialog(type,paths.front()) && type != Dialog::Save) {directory_=paths.front().parent_path();PersistPreferences();}return;}
    if (type == Dialog::QuickOpen) {RequestQuickOpen(paths.front());}
    else if (type == Dialog::Open) {RequestOpen(paths.front());}
    else if (type == Dialog::Project) {openPath_=paths.front();Ask(Action::Project);}
    else if (type == Dialog::PoseLoad) {Report(Document.LoadPoseFile(poseObject_,paths.front()),poseObject_);}
    else if (type == Dialog::QualityLoad) {LoadQualityProfile(paths.front());}
    else {for (const auto& path:paths) {Import(path,false);}}
}
void EditorUI::ChooseFiles(EditorFileAction action) {FileDialog(action == EditorFileAction::OpenModel ? Dialog::QuickOpen:action == EditorFileAction::OpenScene ? Dialog::Open:action == EditorFileAction::ImportAssets ? Dialog::Import:action == EditorFileAction::NewProject ? Dialog::Project:Dialog::Save);}
void EditorUI::ResolvePending(UnsavedChoice choice) {if (choice == UnsavedChoice::Cancel) {pending_=Action::None;}else if (choice == UnsavedChoice::Discard) {ApplyPending();}else if (Document.Path().empty()) {FileDialog(Dialog::Save);}else {Save(Document.Path());}}
bool EditorUI::SaveDialog(Dialog type, const std::filesystem::path& path) {
    if (type == Dialog::Save) { return Save(path); }
    if (type == Dialog::QualitySave) {return Report(SaveQuality(qualityDraft_,path));}
    if (type == Dialog::TelemetryJson || type == Dialog::TelemetryCsv) {return Report(SaveTelemetry(Viewport.Telemetry(),path,type == Dialog::TelemetryJson ? TelemetryFormat::Json:TelemetryFormat::Csv));}
    if (!Report(Document.SavePoseFile(poseObject_,path,type == Dialog::PosePartial))) { return false; }
    status_ = "Saved Pose " + Text(path); return true;
}
void EditorUI::LoadQualityProfile(const std::filesystem::path& path) {
    auto profile=LoadQuality(path);if (Report(profile)) {qualityDraft_=std::move(profile).Value();quality_=true;status_="Loaded quality profile; Apply to use it.";}
}
Result<void> EditorUI::ApplyQualityProfile(const QualityProfile& profile) {
    auto result=Viewport.SetQuality(profile,Document.GetScene());if (result) {qualityDraft_=profile;}return result;
}
bool EditorUI::Save(const std::filesystem::path& path) {
    if (!Report(Document.Save(path))) { return false; }
    status_ = "Saved " + Text(Document.Path());
    Remember(Document.Path(),RecentKind::Scene);Record(ConsoleLevel::Info,status_,Document.Path());
    if (pending_ != Action::None) { ApplyPending(); }
    return true;
}
void EditorUI::SceneHistory(bool redo) {
    if ((redo ? Document.CanRedo() : Document.CanUndo()) && Report(redo ? Document.Redo() : Document.Undo())) {
        status_ = redo ? "Redid scene edit." : "Undid scene edit.";
    }
}
void EditorUI::Menu() {
    if (ImGui::BeginMainMenuBar()) {
        if (ImGui::BeginMenu("File")) {
            if (ImGui::MenuItem("Open Model...","Ctrl+O")) { FileDialog(Dialog::QuickOpen); }
            if (ImGui::MenuItem("Open Scene...","Ctrl+Shift+O")) { FileDialog(Dialog::Open); }
            if (ImGui::BeginMenu("Examples")) {
                if (ImGui::MenuItem("Wardrobe Fitting Sample")) {
                    RequestOpen(samplePath_.parent_path()/"WardrobeFitting.mvxscene.json");
                }
                ImGui::EndMenu();
            }
            if (ImGui::MenuItem("Import Assets...")) { FileDialog(Dialog::Import); }
            ImGui::Separator();
            if (ImGui::MenuItem("New Scene","Ctrl+N")) { RequestNew(); }
            if (ImGui::MenuItem("New Project (workspace)...")) {FileDialog(Dialog::Project);}
            if (ImGui::MenuItem("Save","Ctrl+S")) { if (Document.Path().empty()) { FileDialog(Dialog::Save); } else { Save(Document.Path()); } }
            if (ImGui::MenuItem("Save As...","Ctrl+Shift+S")) { FileDialog(Dialog::Save); }
            ImGui::Separator();
            if (ImGui::BeginMenu("Recent Files",!preferences_.Recent.empty())) {
                std::optional<RecentFile> open;
                for (std::size_t i=0;i<preferences_.Recent.size();++i) {const auto& recent=preferences_.Recent[i];ImGui::PushID(static_cast<int>(i));if (ImGui::MenuItem(Text(recent.Path).c_str())) {open=recent;}ImGui::PopID();}
                ImGui::EndMenu();
                if (open) {if (open->Kind == RecentKind::Model) {RequestQuickOpen(open->Path);}else {RequestOpen(open->Path);}}
            }
            if (ImGui::MenuItem("Quit")) { RequestQuit(); }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Debug")) {
            ImGui::MenuItem("Render Debugger",nullptr,&renderDebugger_);
            ImGui::MenuItem("Animation Debugger",nullptr,&animationDebugger_);
            if (ImGui::MenuItem("Reset debug display")) {Report(Viewport.SetDebugOptions({}));editorDebugDraw_.Clear();Report(Viewport.SetDebugDraw(editorDebugDraw_));}
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Edit")) {
            const auto uiHistory=Viewport.Ui.History().Value();
            if (ImGui::MenuItem("Undo UI",nullptr,false,uiHistory.CanUndo||uiHistory.Editing)) {UiUndo();}
            if (ImGui::MenuItem("Redo UI",nullptr,false,uiHistory.CanRedo)) {UiUndo(true);}
            ImGui::Separator();
            if (ImGui::MenuItem("Undo","Ctrl+Z",false,Document.CanUndo())) {SceneHistory();}
            if (ImGui::MenuItem("Redo","Ctrl+Y / Ctrl+Shift+Z",false,Document.CanRedo())) {SceneHistory(true);}
            if (ImGui::MenuItem("Clear Undo History",nullptr,false,Document.CanUndo() || Document.CanRedo())) {Report(Document.ClearUndoHistory());}
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Window")) {
            ImGui::MenuItem("Viewport",nullptr,&viewport_); ImGui::MenuItem("Hierarchy",nullptr,&hierarchy_);
            ImGui::MenuItem("UI Designer",nullptr,&uiDesigner_);
            ImGui::MenuItem("Inspector",nullptr,&inspector_); ImGui::MenuItem("Asset Browser",nullptr,&assets_);
            ImGui::MenuItem("Bone Inspector",nullptr,&bones_); ImGui::MenuItem("Animation Controls",nullptr,&animation_);
            if (ImGui::MenuItem("Particles",nullptr,&particlePanel_) && particlePanel_) { ShowParticleEditor(); }
            ImGui::MenuItem("Quality Settings",nullptr,&quality_);
            ImGui::MenuItem("Performance",nullptr,&performance_);
            ImGui::MenuItem("Terrain",nullptr,&terrainPanel_);
            ImGui::MenuItem("Surface Measure",nullptr,&surfacePanel_);
#if MINVEX_EDITOR_PHYSICS
            ImGui::MenuItem("Box Physics",nullptr,&boxPhysics_);
#endif
            ImGui::MenuItem("Console",nullptr,&console_);
            ImGui::MenuItem("Asset Inspector",nullptr,&assetInspector_);
            ImGui::MenuItem("Welcome",nullptr,&welcome_);
            if (ImGui::MenuItem("Reset layout")) { resetLayout_ = true; viewport_ = hierarchy_ = inspector_ = assets_ = bones_ = animation_ = quality_ = performance_ = console_ = assetInspector_ = true; }
            ImGui::EndMenu();
        }
        ImGui::Separator();
        ImGui::TextUnformatted(Document.Path().empty() ? "Untitled" : Text(Document.Path().filename()).c_str());
        if (Document.IsDirty()) { ImGui::SameLine(); ImGui::TextUnformatted("*"); }
        ImGui::EndMainMenuBar();
    }
    const auto& io = ImGui::GetIO();
    if ((io.KeyCtrl || io.KeySuper) && !io.WantTextInput && !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopupId)) {
        const bool uiTarget=UiHasFocus();
        if (ImGui::IsKeyPressed(ImGuiKey_Z,false)) {if (uiTarget) {UiUndo(io.KeyShift);}else {SceneHistory(io.KeyShift);}}
        if (ImGui::IsKeyPressed(ImGuiKey_Y,false)) {if (uiTarget) {UiUndo(true);}else {SceneHistory(true);}}
        if (ImGui::IsKeyPressed(ImGuiKey_S,false)) {
            if (uiTarget) {SaveUi(detail::PathFromUtf8(uiPath_));}else if (io.KeyShift || Document.Path().empty()) { FileDialog(Dialog::Save); } else { Save(Document.Path()); }
        }
        if (ImGui::IsKeyPressed(ImGuiKey_O,false)) { FileDialog(io.KeyShift ? Dialog::Open:Dialog::QuickOpen); }
        if (ImGui::IsKeyPressed(ImGuiKey_N,false)) { RequestNew(); }
    }
}
void EditorUI::Dockspace() {
    const auto dock = ImHashStr("MinvexMainDockspace");
    const bool existed = ImGui::DockBuilderGetNode(dock) != nullptr;
    ImGui::DockSpaceOverViewport(dock,ImGui::GetMainViewport());
    if (resetLayout_ || !existed) {
        resetLayout_ = false;
        ImGui::DockBuilderRemoveNode(dock);
        ImGui::DockBuilderAddNode(dock,ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dock,ImGui::GetMainViewport()->WorkSize);
        auto center = dock;
        const auto left = ImGui::DockBuilderSplitNode(center,ImGuiDir_Left,0.19f,nullptr,&center);
        const auto right = ImGui::DockBuilderSplitNode(center,ImGuiDir_Right,0.29f,nullptr,&center);
        const auto bottom = ImGui::DockBuilderSplitNode(center,ImGuiDir_Down,0.30f,nullptr,&center);
        ImGui::DockBuilderDockWindow("Hierarchy",left); ImGui::DockBuilderDockWindow("Inspector",right);
        ImGui::DockBuilderDockWindow("UI Designer",right);
        ImGui::DockBuilderDockWindow("Asset Browser",bottom); ImGui::DockBuilderDockWindow("Viewport",center);
        ImGui::DockBuilderDockWindow("Bone Inspector",right); ImGui::DockBuilderDockWindow("Animation Controls",bottom);
        ImGui::DockBuilderDockWindow("Console",bottom);
        ImGui::DockBuilderDockWindow("Asset Inspector",right);
        ImGui::DockBuilderDockWindow("Quality Settings",right);
        ImGui::DockBuilderDockWindow("Performance",right);
        ImGui::DockBuilderDockWindow("Particles",right);
        ImGui::DockBuilderDockWindow("Surface Measure",right);
#if MINVEX_EDITOR_PHYSICS
        ImGui::DockBuilderDockWindow("Box Physics",right);
#endif
        ImGui::DockBuilderDockWindow("Render Debugger",right);ImGui::DockBuilderDockWindow("Animation Debugger",right);
        ImGui::DockBuilderFinish(dock);
    }
    // Attach new panels to existing docks when loading a saved layout.
    for (const auto& panel : {std::pair{"Bone Inspector","Inspector"},std::pair{"Animation Controls","Asset Browser"},std::pair{"Quality Settings","Inspector"},std::pair{"Performance","Inspector"},std::pair{"Console","Asset Browser"},std::pair{"Asset Inspector","Inspector"},std::pair{"Render Debugger","Inspector"},std::pair{"Animation Debugger","Inspector"},std::pair{"Terrain","Inspector"},std::pair{"Surface Measure","Inspector"},std::pair{"Particles","Inspector"}}) {
        if (!ImGui::FindWindowSettingsByID(ImHashStr(panel.first))) {
            const auto* anchor = ImGui::FindWindowSettingsByID(ImHashStr(panel.second));
            ImGui::DockBuilderDockWindow(panel.first,anchor && anchor->DockId ? anchor->DockId : dock);
        }
    }
#if MINVEX_EDITOR_PHYSICS
    if (!ImGui::FindWindowSettingsByID(ImHashStr("Box Physics"))) {
        const auto* anchor = ImGui::FindWindowSettingsByID(ImHashStr("Inspector"));
        ImGui::DockBuilderDockWindow("Box Physics",anchor && anchor->DockId ? anchor->DockId : dock);
    }
#endif
}
void EditorUI::Hierarchy() {
    if (!hierarchy_) { return; }
    if (ImGui::Begin("Hierarchy",&hierarchy_)) {
        const auto selection = Document.Selection();
        ImGui::BeginDisabled(Document.IsEditing());
        if (ImGui::Button("+ Empty")) { Report(Document.CreateObject()); }
        ImGui::SameLine();
        if (ImGui::Button("+ Human")) { ImGui::OpenPopup("Human presets"); }
        if (ImGui::BeginPopup("Human presets")) {
            if (ImGui::MenuItem("Male")) { Report(Document.CreateHuman(lv::HumanPreset::Male)); }
            if (ImGui::MenuItem("Female")) { Report(Document.CreateHuman(lv::HumanPreset::Female)); }
            ImGui::EndPopup();
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(!selection);
        if (ImGui::Button("+ Child")) { Report(Document.CreateObject("Object",selection)); }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Move to Root") && selection && Document.GetScene().GetObject(selection).Parent) { Report(Document.SetParent(selection,NoObject)); }
        if (ImGui::BeginDragDropTarget()) {
            if (const auto* p = ImGui::AcceptDragDropPayload("MVX_OBJECT")) {
                const auto child = *static_cast<const ObjectId*>(p->Data);
                if (Document.GetScene().GetObject(child).Parent) { Report(Document.SetParent(child,NoObject)); }
            }
            ImGui::EndDragDropTarget();
        }
        ImGui::SetItemTooltip("Drag an object here to make it a scene root.");
        ImGui::EndDisabled();
        ImGui::Separator();
        std::unordered_map<ObjectId,std::vector<ObjectId>> children;
        for (auto id : Document.GetScene().ObjectIds()) { children[Document.GetScene().GetObject(id).Parent].push_back(id); }
        ImGui::InputTextWithHint("##hierarchy-search","Search object names...",&hierarchyFilter_);
        std::unordered_set<ObjectId> matched;
        if (!hierarchyFilter_.empty()) {
            for (auto id : Document.GetScene().ObjectIds()) {
                if (!ContainsText(Document.GetScene().GetObject(id).Name,hierarchyFilter_)) { continue; }
                for (auto parent=id; parent && matched.insert(parent).second; parent=Document.GetScene().GetObject(parent).Parent) {}
            }
        }
        std::vector<ObjectId> stack(children[NoObject].rbegin(),children[NoObject].rend());
        std::optional<std::pair<ObjectId,ObjectId>> reparent;
        std::optional<std::pair<AssetId,ObjectId>> place;
        ObjectId createChild = NoObject;
        while (!stack.empty()) {
            const auto id = stack.back(); stack.pop_back();
            if (!id) { ImGui::TreePop(); continue; }
            if (!hierarchyFilter_.empty() && !matched.contains(id)) {continue;}
            const auto& object = Document.GetScene().GetObject(id);
            Id(id);
            auto flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
            if (Document.Selection() == id) { flags |= ImGuiTreeNodeFlags_Selected; }
            if (children[id].empty()) { flags |= ImGuiTreeNodeFlags_Leaf; }
            const std::string label = (object.Visible ? "" : "[hidden] ") + (object.Name.empty() ? "Object" : object.Name);
            if (!hierarchyFilter_.empty()) {ImGui::SetNextItemOpen(true,ImGuiCond_Always);}
            const bool open = ImGui::TreeNodeEx("node",flags,"%s",label.c_str());
            if (!Document.IsEditing() && ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) { Report(Document.Select(id)); }
            if (ImGui::BeginPopupContextItem()) {
                if (ImGui::MenuItem("Select and frame","F",false,!Document.IsEditing())) { Report(Document.Select(id)); FrameScene(); }
                if (ImGui::MenuItem("Add empty child",nullptr,false,!Document.IsEditing())) { createChild = id; }
                if (ImGui::MenuItem("Move to root",nullptr,false,object.Parent && !Document.IsEditing())) { reparent = {{id,NoObject}}; }
                if (ImGui::MenuItem("Delete subtree...",nullptr,false,!Document.IsEditing())) { deleteObject_ = id; }
                ImGui::EndPopup();
            }
            if (ImGui::BeginDragDropSource()) {
                ImGui::SetDragDropPayload("MVX_OBJECT",&id,sizeof(id)); ImGui::TextUnformatted(label.c_str()); ImGui::EndDragDropSource();
            }
            if (!Document.IsEditing() && ImGui::BeginDragDropTarget()) {
                if (const auto* p = ImGui::AcceptDragDropPayload("MVX_OBJECT")) {
                    const auto child = *static_cast<const ObjectId*>(p->Data);
                    if (child != id && Document.GetScene().GetObject(child).Parent != id) { reparent = {{child,id}}; }
                }
                if (const auto* p = ImGui::AcceptDragDropPayload("MVX_ASSET")) { place = {{*static_cast<const AssetId*>(p->Data),id}}; }
                ImGui::EndDragDropTarget();
            }
            ImGui::PopID();
            if (open) { stack.push_back(NoObject); for (auto it = children[id].rbegin(); it != children[id].rend(); ++it) { stack.push_back(*it); } }
        }
        if (reparent) { Report(Document.SetParent(reparent->first,reparent->second),reparent->first); }
        if (place) { Report(Document.PlaceModel(place->first,{},place->second),place->second); }
        if (createChild) { Report(Document.CreateObject("Object",createChild),createChild); }
    }
    ImGui::End();
}
void EditorUI::Inspector() {
    if (!inspector_) { return; }
    if (ImGui::Begin("Inspector",&inspector_)) {
        const auto id = Document.Selection();
        if (id && Document.GetScene().Contains(id)) {
            const auto object = Document.GetScene().GetObject(id);
            if (ImGui::Button(Document.GetScene().GetParticleEffect(id) ? "Edit Particles" : "Particle Settings")) {
                ShowParticleEditor();
            }
            auto name = object.Name; if (ImGui::InputText("Name",&name)) { Report(Document.RenameObject(id,std::move(name))); }
            bool visible = object.Visible; if (ImGui::Checkbox("Visible",&visible)) { Report(Document.SetVisible(id,visible)); }
            if (ImGui::BeginCombo("Parent",object.Parent ? Document.GetScene().GetObject(object.Parent).Name.c_str() : "<root>")) {
                if (ImGui::Selectable("<root>",!object.Parent) && object.Parent) { Report(Document.SetParent(id,NoObject)); }
                for (auto parent : Document.GetScene().ObjectIds()) {
                    auto ancestor = parent;
                    while (ancestor && ancestor != id) { ancestor = Document.GetScene().GetObject(ancestor).Parent; }
                    if (ancestor == id) { continue; }
                    Id(parent);
                    if (ImGui::Selectable(Document.GetScene().GetObject(parent).Name.c_str(),object.Parent == parent) && object.Parent != parent) { Report(Document.SetParent(id,parent)); }
                    ImGui::PopID();
                }
                ImGui::EndCombo();
            }
            auto t = object.LocalTransform;
            bool changed = VecInput("Position",t.Position); changed = RotationInput(t.Rotation) || changed; changed = VecInput("Scale",t.Scale,0.01f) || changed;
            if (changed) { Report(Document.SetTransform(id,t)); }
            auto modelName = object.Model ? Text(object.Model->SourcePath.filename()) : "<empty>";
            if (object.Model && object.Model->Terrain) { modelName = "Terrain"; }
            if (object.Model && object.Model->Human) { modelName = lv::HumanModelName(object.Model->Human->Preset); }
            if (object.Model && object.Model->Garment) { modelName = lv::GarmentName(object.Model->Garment->Spec.Style); }
            // Copy handles so a transactional edit cannot invalidate the list being drawn.
            ImGui::BeginDisabled(Document.IsEditing());
            if (ImGui::BeginCombo("Model",modelName.c_str())) {
                const auto library = Document.Assets();
                if (ImGui::Selectable("<empty>",!object.Model) && object.Model) { Report(Document.SetModel(id),id); }
                for (const auto& asset : library) {
                    Id(asset->Id);
                    if (ImGui::Selectable(Text(asset->SourcePath.filename()).c_str(),asset == object.Model) && asset != object.Model) {
                        if (Report(Document.SetModel(id,asset->Id),id)) { selectedAsset_ = asset->Id; }
                    }
                    ImGui::SetItemTooltip("%s",Text(asset->SourcePath).c_str());
                    ImGui::PopID();
                }
                if (library.empty()) { ImGui::TextDisabled("Import a model to assign it here."); }
                ImGui::EndCombo();
            }
            ImGui::SetItemTooltip("Replace or detach the mesh on this object. The hierarchy and transform stay in place. Model animation and material overrides reset.");
            ImGui::EndDisabled();
            if (object.Model && CanFitGarments(*object.Model) && object.Model == Document.GetScene().GetObject(id).Model) {
                GarmentMenu(id);
                if (object.Model->Human) { HumanControls(id, object.Model); }
            }
            if (object.Model && object.Model->Garment && object.Model == Document.GetScene().GetObject(id).Model) {
                GarmentControls(id,object.Model);
            }
            if (!object.Model || !object.Model->Garment) { EquipmentControls(id); }
            if (ImGui::Button("Delete subtree...")) { deleteObject_=id; }
            if (object.Model && object.Model == Document.GetScene().GetObject(id).Model && ImGui::CollapsingHeader("Materials")) {
                ImGui::TextUnformatted("PBR uses Advanced lighting and the PBR quality setting.");
                for (std::size_t index=0;index<object.Model->Materials.size();++index) {ImGui::PushID(static_cast<int>(index));auto material=Document.GetScene().GetMaterial(id,index);
                    const auto label=material.Name.empty() ? "Material "+std::to_string(index):material.Name;
                    if (ImGui::TreeNode("Material","%zu: %s",index,label.c_str())) {
                        bool materialChanged=false;int shading=material.Unlit ? 1:static_cast<int>(material.Shading);
                        if (ImGui::Combo("Shading",&shading,"Basic\0Unlit\0PBR\0")) {material.Shading=static_cast<ShadingModel>(shading);material.Unlit=shading == 1;materialChanged=true;}
                        materialChanged=ImGui::ColorEdit4("Base color",material.BaseColor.data()) || materialChanged;
                        int alphaMode = material.AlphaBlend ? 2 : material.AlphaCutoff >= 0 ? 1 : 0;
                        if (ImGui::Combo("Alpha mode",&alphaMode,"Opaque\0Mask\0Blend\0")) {
                            material.AlphaBlend = alphaMode == 2;
                            material.AlphaCutoff = alphaMode == 1 ? 0.5f : -1.0f;
                            materialChanged = true;
                        }
                        if (alphaMode == 1) { materialChanged = ImGui::SliderFloat("Alpha cutoff",&material.AlphaCutoff,0,1,"%.3f",ImGuiSliderFlags_AlwaysClamp) || materialChanged; }
                        materialChanged=ImGui::SliderFloat("Metallic",&material.MetallicFactor,0,1) || materialChanged;materialChanged=ImGui::SliderFloat("Roughness",&material.RoughnessFactor,0,1) || materialChanged;
                        materialChanged=ImGui::SliderFloat("Normal scale",&material.NormalScale,-16,16) || materialChanged;materialChanged=ImGui::Checkbox("Double sided",&material.DoubleSided) || materialChanged;
                        const auto texture=[&](const char* name,std::optional<std::size_t>& slot) {const auto preview=slot ? std::to_string(*slot):"<none>";bool edit=false;if (ImGui::BeginCombo(name,preview.c_str())) {if (ImGui::Selectable("<none>",!slot)) {slot.reset();edit=true;}for (std::size_t i=0;i<object.Model->Textures.size();++i) {const auto image=object.Model->Textures[i].ImageIndex;if (image>=object.Model->Images.size() || object.Model->Images[image].Rgba.empty()) {continue;}const auto text=std::to_string(i);if (ImGui::Selectable(text.c_str(),slot == i)) {slot=i;edit=true;}}ImGui::EndCombo();}return edit;};
                        materialChanged=texture("Base texture",material.BaseColorTexture) || materialChanged;materialChanged=texture("Metallic/Roughness texture",material.MetallicRoughnessTexture) || materialChanged;materialChanged=texture("Normal texture",material.NormalTexture) || materialChanged;
                        if (shading == static_cast<int>(ShadingModel::Pbr)) {
                            float emissive[]{material.EmissiveFactor.X,material.EmissiveFactor.Y,material.EmissiveFactor.Z};
                            if (ImGui::ColorEdit3("Emissive color",emissive,ImGuiColorEditFlags_Float)) {
                                material.EmissiveFactor={emissive[0],emissive[1],emissive[2]};
                                materialChanged=true;
                            }
                            if (ImGui::DragFloat("Emissive strength",&material.EmissiveStrength,.05f,0,FLT_MAX,"%.3f",ImGuiSliderFlags_AlwaysClamp)) {materialChanged=true;}
                            materialChanged=texture("Emissive texture",material.EmissiveTexture) || materialChanged;
                            materialChanged=texture("Ambient occlusion texture",material.OcclusionTexture) || materialChanged;
                            if (material.OcclusionTexture) {
                                materialChanged=ImGui::SliderFloat("Occlusion strength",&material.OcclusionStrength,0,1,"%.3f",ImGuiSliderFlags_AlwaysClamp) || materialChanged;
                            }
                        }
                        if (materialChanged) {Report(Document.SetMaterial(id,index,material));}if (ImGui::Button("Reset material")) {Report(Document.ResetMaterial(id,index));}ImGui::TreePop();
                    }ImGui::PopID();
                }
            }
            ImGui::Separator();
        } else { ImGui::TextUnformatted("Select an object in Hierarchy."); }
        if (id && Document.GetScene().Contains(id)) {const auto model=Document.GetScene().GetObject(id).Model;if (model && ImGui::CollapsingHeader("Morph Targets")) {
            bool found=false;for (std::size_t i=0;i<model->Nodes.size();++i) {const auto& node=model->Nodes[i];if (!node.MeshIndex || model->Meshes[*node.MeshIndex].MorphWeights.empty()) {continue;}found=true;const auto joint=static_cast<JointId>(i);auto weights=Document.GetScene().GetObject(id).Animation.EvaluateMorphWeights(joint);ImGui::PushID(static_cast<int>(i));ImGui::Text("Node %zu: %s",i,node.Name.c_str());bool edited=false;
                for (std::size_t t=0;t<weights.size();++t) {ImGui::PushID(static_cast<int>(t));const auto& name=model->Meshes[*node.MeshIndex].Primitives[0].MorphTargets[t].Name;const auto label = name.empty() ? "Target "+std::to_string(t+1) : name;edited=ImGui::DragFloat(label.c_str(),&weights[t],.01f,-100,100,"%.3f",ImGuiSliderFlags_AlwaysClamp) || edited;ImGui::PopID();}
                if (edited) {Report(Document.SetMorphWeights(id,joint,weights));}if (ImGui::Button("Reset morph override")) {Report(Document.ClearMorphWeights(id,joint));}ImGui::PopID();
            }ImGui::TextUnformatted(found ? "Overrides apply after animation. Reset resumes animated/default weights.":"This model has no morph targets.");
        }}
        if (ImGui::CollapsingHeader("Camera")) {
            auto camera = Document.GetScene().MainCamera;
            bool changed = VecInput("Eye",camera.Position); changed = VecInput("Target",camera.Target) || changed;
            int projection=static_cast<int>(camera.Projection);if (ImGui::Combo("Projection",&projection,"Perspective\0Orthographic\0")) {camera.Projection=static_cast<CameraProjection>(projection);changed=true;}
            if (camera.Projection == CameraProjection::Orthographic) {changed=ImGui::DragFloat("Orthographic height",&camera.OrthographicHeight,.05f,.0001f,1e8f) || changed;}
            changed = VecInput("Up",camera.Up) || changed;
            float fov = camera.VerticalFovRadians*180/std::numbers::pi_v<float>;
            if (ImGui::DragFloat("FOV (deg)",&fov,0.2f,1,175)) { camera.VerticalFovRadians = fov*std::numbers::pi_v<float>/180; changed = true; }
            changed = ImGui::DragFloat("Near",&camera.NearPlane,0.01f) || changed; changed = ImGui::DragFloat("Far",&camera.FarPlane,1) || changed;
            if (ImGui::TreeNode("Cinematic")) {
                auto& lens = camera.Cinematic;
                auto slider = [&](const char* label, float& value, float low, float high, const char* format = "%.2f",
                                  ImGuiSliderFlags flags = ImGuiSliderFlags_None) {
                    changed = ImGui::SliderFloat(label, &value, low, high, format, flags | ImGuiSliderFlags_AlwaysClamp) || changed;
                };
                int focus = static_cast<int>(lens.FocusMode);
                if (ImGui::Combo("Depth of field", &focus, "Off\0Manual\0Auto\0")) {
                    lens.FocusMode = static_cast<DepthOfFieldMode>(focus);
                    changed = true;
                }
                if (lens.FocusMode != DepthOfFieldMode::Off) {
                    slider(lens.FocusMode == DepthOfFieldMode::Auto ? "Fallback distance (m)" : "Focus distance (m)",
                           lens.FocusDistance, .001f, 1e6f, "%.3f", ImGuiSliderFlags_Logarithmic);
                    slider("Max blur at 720p (px)", lens.MaxBlurPixels, 0, 16);
                    if (camera.Projection == CameraProjection::Orthographic) {
                        ImGui::TextUnformatted("Depth blur requires a perspective camera.");
                    }
                }
                slider("Aperture (f-stop)", lens.Aperture, .7f, 64, "%.2f", ImGuiSliderFlags_Logarithmic);
                if (lens.FocusMode == DepthOfFieldMode::Manual) {
                    changed = ImGui::Checkbox("Apply manual exposure", &lens.ApplyManualExposure) || changed;
                    slider("Shutter (s)", lens.ShutterSeconds, 1.f/32000, 60, "%.5f", ImGuiSliderFlags_Logarithmic);
                    slider("ISO", lens.ISO, 1, 204800, "%.0f", ImGuiSliderFlags_Logarithmic);
                    if (lens.ApplyManualExposure) { slider("Exposure compensation (EV)", lens.ExposureCompensation, -10, 10); }
                    ImGui::Text("EV100 %.2f", lens.EV100());
                }
                slider("Vignette", lens.Vignette, 0, 1);
                bool letterbox = lens.LetterboxAspect > 0;
                if (ImGui::Checkbox("Letterbox", &letterbox)) {
                    lens.LetterboxAspect = letterbox ? 2.39f : 0;
                    changed = true;
                }
                if (letterbox) { slider("Letterbox aspect", lens.LetterboxAspect, 1, 4); }
                slider("Lens flare", lens.LensFlare, 0, 1);
                if (lens.LensFlare > 0) { slider("Flare threshold", lens.FlareThreshold, 0, 64); }
                ImGui::TreePop();
            }
            if (changed) { Report(Document.SetCamera(camera)); }
            if (ImGui::Button("Focus selected")) { FrameScene(); }
        }
        if (ImGui::CollapsingHeader("Directional Light")) {
            auto light = Document.GetScene().Sun;
            bool changed = VecInput("Direction",light.Direction);
            float color[]{light.Color.X,light.Color.Y,light.Color.Z};
            if (ImGui::ColorEdit3("Color",color)) { light.Color = {color[0],color[1],color[2]}; changed = true; }
            changed = ImGui::DragFloat("Intensity",&light.Intensity,0.01f,0,10) || changed;
            changed = ImGui::DragFloat("Ambient",&light.Ambient,0.01f,0,10) || changed;
            if (changed) { Report(Document.SetLight(light)); }
        }
        if (ImGui::CollapsingHeader("Ambient Light")) {auto light=Document.GetScene().Ambient;float color[]{light.Color.X,light.Color.Y,light.Color.Z};bool changed=ImGui::ColorEdit3("Ambient color",color);light.Color={color[0],color[1],color[2]};changed=ImGui::DragFloat("Ambient intensity",&light.Intensity,.01f,0,10)||changed;if(changed){Report(Document.SetAmbientLight(light));}}
        if (ImGui::CollapsingHeader("Atmosphere Sky")) {
            ImGui::PushID("atmosphere");
            auto sky = Document.GetScene().GetAtmosphereSky();
            bool enabled = sky.has_value();
            if (ImGui::Checkbox("Enable atmosphere", &enabled)) {
                sky = enabled ? std::optional<AtmosphereSky>{AtmosphereSky{}} : std::nullopt;
                Report(Document.SetAtmosphereSky(sky));
            }
            if (ImGui::Button("Day")) { Report(Document.SetAtmospherePreset(AtmospherePreset::Day)); }
            ImGui::SameLine();
            if (ImGui::Button("Golden hour")) { Report(Document.SetAtmospherePreset(AtmospherePreset::GoldenHour)); }
            ImGui::SameLine();
            if (ImGui::Button("Night")) { Report(Document.SetAtmospherePreset(AtmospherePreset::Night)); }
            sky = Document.GetScene().GetAtmosphereSky();
            if (sky) {
                bool changed = false;
                const auto drag = [&](const char* label, float& value, float speed, float low, float high,
                                      const char* format = "%.2f") {
                    changed = ImGui::DragFloat(label,&value,speed,low,high,format,ImGuiSliderFlags_AlwaysClamp) || changed;
                };
                ImGui::TextWrapped("Sun position follows Directional Light. Presets also set directional and ambient lighting.");
                changed = ImGui::Checkbox("Sun disc", &sky->SunVisible) || changed;
                drag("Haze",sky->Haze,.005f,0,1);
                drag("Sky exposure",sky->Exposure,.01f,.05f,8);
                drag("Sky reflections",sky->ReflectionIntensity,.01f,0,4);
                drag("Ground level (m)",sky->GroundLevelMeters,1,-1e6f,1e6f,"%.0f");
                if (ImGui::TreeNode("Moon and stars")) {
                    changed = ImGui::Checkbox("Moon disc", &sky->MoonVisible) || changed;
                    if (sky->MoonVisible) {
                        changed = VecInput("Moon direction", sky->MoonDirection, .01f) || changed;
                        drag("Diameter (degrees)",sky->MoonAngularDiameterDegrees,.01f,.1f,6);
                        drag("Illuminated fraction",sky->MoonPhase,.01f,0,1);
                    }
                    drag("Stars",sky->StarsIntensity,.01f,0,2);
                    ImGui::TreePop();
                }
                if (ImGui::TreeNode("Volumetric clouds")) {
                    auto& clouds = sky->Clouds;
                    int mode = static_cast<int>(clouds.Mode);
                    if (ImGui::Combo("Render mode", &mode, "Auto\0Skybox\0Volumetric\0")) {
                        clouds.Mode = static_cast<CloudRenderMode>(mode);
                        changed = true;
                    }
                    changed = ImGui::Checkbox("Animate wind", &clouds.Animate) || changed;
                    drag("Ground shadow",clouds.ShadowStrength,.01f,0,1);
                    drag("Coverage",clouds.Coverage,.005f,0,1);
                    drag("Density",clouds.Density,.01f,0,3);
                    drag("Base height (m)",clouds.BaseHeightMeters,10,40,15000,"%.0f");
                    drag("Thickness (m)",clouds.ThicknessMeters,10,100,8000,"%.0f");
                    drag("Feature scale (m)",clouds.ScaleMeters,10,50,20000,"%.0f");
                    changed = ImGui::DragFloat2("Wind X/Z (m/s)",clouds.WindMetersPerSecond.data(),.1f,-60,60,
                        "%.1f",ImGuiSliderFlags_AlwaysClamp) || changed;
                    drag("Cloud time (s)",clouds.TimeSeconds,1,0,86400,"%.0f");
                    ImGui::TreePop();
                }
                if (changed) { Report(Document.SetAtmosphereSky(sky)); }
            }
            ImGui::PopID();
        }
        if (ImGui::CollapsingHeader("Water Surface")) {
            auto water=Document.GetScene().GetWaterSurface();
            bool enabled=water.has_value();
            bool changed=ImGui::Checkbox("Enable water",&enabled);
            if (changed) { water=enabled ? std::optional<WaterSurface>{WaterSurface{}} : std::nullopt; }
            if (water) {
                changed=VecInput("Water center",water->Center) || changed;
                const auto drag=[&](const char* label,float& value,float speed,float low,float high) {
                    changed=ImGui::DragFloat(label,&value,speed,low,high,"%.2f",ImGuiSliderFlags_AlwaysClamp) || changed;
                };
                drag("Half width (m)",water->HalfSizeMeters[0],.25f,.1f,10000);
                drag("Half length (m)",water->HalfSizeMeters[1],.25f,.1f,10000);
                drag("Clarity (m)",water->ClarityMeters,.03f,.1f,100);
                drag("Ripple strength",water->RippleStrength,.01f,0,1);
                changed=ImGui::Checkbox("Animate ripples",&water->Animate) || changed;
                const auto color=[&](const char* label,Vec3& value) {
                    float rgb[]{value.X,value.Y,value.Z};
                    if (ImGui::ColorEdit3(label,rgb)) { value={rgb[0],rgb[1],rgb[2]};changed=true; }
                };
                color("Shallow color",water->ShallowColor);
                color("Deep color",water->DeepColor);
            }
            if (changed) { Report(Document.SetWaterSurface(water)); }
        }
        if (ImGui::CollapsingHeader("Environment Lighting")) {
            auto light = Document.GetScene().GetEnvironmentLighting();
            bool changed = ImGui::Checkbox("Studio", &light.Studio);
            if (changed && light.Studio) { light.Map.reset(); }
            if (light.Studio || light.Map) {
                changed = ImGui::SliderAngle("Rotation", &light.RotationRadians, -180, 180) || changed;
                changed = ImGui::DragFloat("Environment intensity", &light.Intensity, .02f, 0, 16, "%.2f", ImGuiSliderFlags_AlwaysClamp) || changed;
            }
            if (changed) { Report(Document.SetEnvironmentLighting(std::move(light))); }
        }
        if (ImGui::CollapsingHeader("Point / Spot / Rect Lights (Advanced)")) {
            auto points=Document.GetScene().PointLights;auto spots=Document.GetScene().SpotLights;auto rects=Document.GetScene().RectLights;bool changed=false;
            if (points.size()+spots.size()+rects.size() < MaxLocalLights) {if (ImGui::Button("+ Point")) {points.push_back({});changed=true;}ImGui::SameLine();if (ImGui::Button("+ Spot")) {spots.push_back({});changed=true;}if(rects.size()<MaxRectLights){ImGui::SameLine();if(ImGui::Button("+ Rect")){rects.push_back({});changed=true;}}}
            int resolution=0;for(int n=Document.GetScene().LocalShadowResolution;n>128;n/=2){++resolution;}if(ImGui::Combo("Local shadow face size",&resolution,"128\0" "256\0" "512\0" "1024\0")){Report(Document.SetLocalShadowResolution(128<<resolution));}
            const auto editShadow=[&](LocalShadowSettings& s){bool c=ImGui::Checkbox("Cast shadow",&s.Enabled);if(s.Enabled){int filter=static_cast<int>(s.Filter);if(ImGui::Combo("Shadow filter",&filter,"Hard\0PCF\0")){s.Filter=static_cast<LocalShadowFilter>(filter);c=true;}c=ImGui::DragFloat("Shadow near",&s.NearPlane,.005f,.001f,100)||c;c=ImGui::DragFloat("Depth bias (world)",&s.DepthBias,.001f,0,10)||c;c=ImGui::DragFloat("Slope bias (world)",&s.SlopeBias,.001f,0,10)||c;}return c;};
            const auto edit=[&](auto& l) {bool c=VecInput("Position",l.Position);float color[]{l.Color.X,l.Color.Y,l.Color.Z};if (ImGui::ColorEdit3("Color",color)) {l.Color={color[0],color[1],color[2]};c=true;}c=ImGui::DragFloat("Intensity",&l.Intensity,.05f,0,100) || c;c=ImGui::DragFloat("Range",&l.Range,.1f,.01f,10000) || c;return c;};
            for (std::size_t i=0;i<points.size();++i) {ImGui::PushID(static_cast<int>(i));if (ImGui::TreeNode("Point","Point %zu",i)) {changed=edit(points[i]) || changed;if (ImGui::Button("Remove")) {points.erase(points.begin()+static_cast<std::ptrdiff_t>(i));changed=true;ImGui::TreePop();ImGui::PopID();break;}ImGui::TreePop();}ImGui::PopID();}
            for (std::size_t i=0;i<spots.size();++i) {ImGui::PushID(static_cast<int>(i)+100);if (ImGui::TreeNode("Spot","Spot %zu",i)) {changed=edit(spots[i]) || changed;changed=VecInput("Direction",spots[i].Direction) || changed;changed=ImGui::SliderFloat("Inner cone",&spots[i].InnerConeRadians,0,1.55f) || changed;changed=ImGui::SliderFloat("Outer cone",&spots[i].OuterConeRadians,.01f,1.56f) || changed;if (ImGui::Button("Remove")) {spots.erase(spots.begin()+static_cast<std::ptrdiff_t>(i));changed=true;ImGui::TreePop();ImGui::PopID();break;}ImGui::TreePop();}ImGui::PopID();}
            for(std::size_t i=0;i<points.size();++i){ImGui::PushID(static_cast<int>(i)+200);if(ImGui::TreeNode("Point shadows","Point %zu shadows",i)){changed=editShadow(points[i].Shadow)||changed;ImGui::TreePop();}ImGui::PopID();}
            for(std::size_t i=0;i<spots.size();++i){ImGui::PushID(static_cast<int>(i)+300);if(ImGui::TreeNode("Spot shadows","Spot %zu shadows",i)){changed=editShadow(spots[i].Shadow)||changed;ImGui::TreePop();}ImGui::PopID();}
            for(std::size_t i=0;i<rects.size();++i){ImGui::PushID(static_cast<int>(i)+400);if(ImGui::TreeNode("Rect","Rect %zu",i)){auto& l=rects[i];changed=edit(l)||changed;changed=VecInput("Emission direction",l.Direction)||changed;changed=VecInput("Up",l.Up)||changed;changed=ImGui::DragFloat("Width",&l.Width,.05f,.001f,10000)||changed;changed=ImGui::DragFloat("Height",&l.Height,.05f,.001f,10000)||changed;changed=ImGui::Checkbox("Two sided",&l.TwoSided)||changed;if(ImGui::Button("Remove")){rects.erase(rects.begin()+static_cast<std::ptrdiff_t>(i));changed=true;ImGui::TreePop();ImGui::PopID();break;}ImGui::TreePop();}ImGui::PopID();}
            if (changed) {Report(Document.SetLocalLights(std::move(points),std::move(spots),std::move(rects)));}
        }
    }
    ImGui::End();
}
void EditorUI::BoneInspector() {
    if (!bones_) { return; }
    if (ImGui::Begin("Bone Inspector",&bones_)) {
        const auto object = Document.Selection();
        if (!object || !Document.GetScene().GetObject(object).Model) { ImGui::TextUnformatted("Select a model instance in Hierarchy."); }
        else {
            const auto& instance = Document.GetScene().GetObject(object); const auto& skeleton = instance.Model->Skeleton;
            if (boneObject_ != object) { boneObject_ = object; bone_ = NoJoint; }
            if (bone_ >= skeleton.Joints.size()) {
                for (std::size_t i=0;i<skeleton.Joints.size();++i) { if (skeleton.Joints[i].IsJoint) { bone_ = static_cast<JointId>(i); break; } }
                if (bone_ == NoJoint && !skeleton.Joints.empty()) { bone_ = 0; }
            }
            ImGui::Text("%zu skins | %zu transform nodes",instance.Model->Skins.size(),skeleton.Joints.size());
            if (instance.LeaderPose) { ImGui::TextWrapped("Following Leader Pose. Bone edits affect the dormant independent player; edit the leader for the displayed pose."); }
            if (bone_ != NoJoint && ImGui::BeginCombo("Joint / Node",skeleton.Joints[bone_].Name.c_str())) {
                for (std::size_t i=0;i<skeleton.Joints.size();++i) { ImGui::PushID(static_cast<int>(i));
                    const auto& joint = skeleton.Joints[i]; const auto label = (joint.IsJoint ? "[bone] " : "[node] ") + (joint.Name.empty() ? std::to_string(i) : joint.Name);
                    if (ImGui::Selectable(label.c_str(),bone_ == i)) { bone_ = static_cast<JointId>(i); } ImGui::PopID(); }
                ImGui::EndCombo();
            }
            if (bone_ != NoJoint) {
                const auto& joint = skeleton.Joints[bone_];
                ImGui::Text("Joint ID: %u",bone_);
                ImGui::TextWrapped("Parent: %s",joint.Parent == NoJoint ? "<root>" : skeleton.Joints[joint.Parent].Name.c_str());
                if (!joint.Editable) { ImGui::TextWrapped("Matrix contains shear; TRS editing is unavailable."); }
                else {
                    const auto pose = instance.Animation.CapturePose();
                    auto local = std::find_if(pose.Joints.begin(),pose.Joints.end(),[&](const auto& p) { return p.Joint == bone_; })->Local;
                    ImGui::TextWrapped("Local TRS overrides replace animation on this node.");
                    bool edited = VecInput("Position",local.Position); edited = RotationInput(local.Rotation) || edited; edited = VecInput("Scale",local.Scale,0.01f) || edited;
                    if (edited) { Report(Document.SetJointPose(object,bone_,local)); }
                    const auto& overrides = instance.Animation.Overrides().Joints;
                    ImGui::Text("Override: %s",std::any_of(overrides.begin(),overrides.end(),[&](const auto& p) { return p.Joint == bone_; }) ? "enabled" : "none");
                    if (ImGui::Button("Clear joint override")) { Report(Document.ClearJointPose(object,bone_)); }
                }
            }
            if (ImGui::Button("Clear all overrides")) { Report(Document.ClearPoseOverrides(object)); }
            if (ImGui::Button("Reference Pose")) { Report(Document.ResetPose(object)); }
            ImGui::Separator();
            if (ImGui::Button("Save full Pose...")) { FileDialog(Dialog::PoseFull); }
            if (ImGui::Button("Save overrides...")) { FileDialog(Dialog::PosePartial); }
            if (ImGui::Button("Load Pose...")) { FileDialog(Dialog::PoseLoad); }
        }
    } ImGui::End();
}
void EditorUI::AnimationControls() {
    if (!animation_) { return; }
    if (ImGui::Begin("Animation Controls",&animation_)) {
        const auto object = Document.Selection();
        if (!object || !Document.GetScene().GetObject(object).Model) { ImGui::TextUnformatted("Select a model instance in Hierarchy."); }
        else {
            // Failed Document edits restore snapshots, invalidating Scene references.
            const auto model=Document.GetScene().GetObject(object).Model;const auto& clips=model->Animations;
            const auto& player=Document.GetScene().GetObject(object).Animation;
            const auto clip=player.Clip();const auto layer=player.Additive();const auto playback=layer && layer->State==PlaybackState::Playing ? PlaybackState::Playing:player.State()==PlaybackState::Stopped && layer ? layer->State:player.State();const auto overrides=player.Overrides().Joints.size();
            const auto tree=player.Tree();
            double time=player.Time();float speed=static_cast<float>(player.Speed());bool loop=player.Loop();
            const auto blending=player.Blend().has_value();const auto weight=player.BlendWeight();const auto elapsed=blending ? player.Blend()->Elapsed:0,durationBlend=blending ? player.Blend()->Duration:0;
            if (clips.empty()) { ImGui::TextUnformatted("This model has no animation clips. Pose editing remains available."); }
            else {
                ImGui::SliderFloat("Cross-fade (s)",&crossFadeSeconds_,0,2,"%.2f");
                if (ImGui::BeginCombo("Clip",clip ? clips[*clip].Name.c_str() : tree ? "<Blend Tree>":"<none>")) {
                    for (std::size_t i=0;i<clips.size();++i) { ImGui::PushID(static_cast<int>(i));
                        if (ImGui::Selectable(clips[i].Name.c_str(),clip == i)) { Report(Document.CrossFadeAnimation(object,i,crossFadeSeconds_)); } ImGui::PopID(); }
                    ImGui::EndCombo();
                }
                if (ImGui::Button("Play / Restart")) {if (tree) {Report(Document.PlayBlendTree(object,tree->Tree));}else { Report(Document.PlayAnimation(object,clip.value_or(0))); }}
                ImGui::SameLine(); if (ImGui::Button(playback == PlaybackState::Playing ? "Pause" : "Resume")) {
                    if (playback == PlaybackState::Playing) { Report(Document.PauseAnimation(object)); }
                    else if (clip || tree || layer) { Report(Document.ResumeAnimation(object)); } else { Report(Document.PlayAnimation(object,0)); }
                }
                ImGui::SameLine(); if (ImGui::Button("Stop")) { Report(Document.StopAnimation(object)); }
                if (clip) {
                    double zero = 0, duration = clips[*clip].Duration;
                    if (ImGui::SliderScalar("Time",ImGuiDataType_Double,&time,&zero,&duration,"%.3f s")) { Report(Document.SeekAnimation(object,time)); }
                }
                if (tree) {double phase=tree->Phase,zero=0,one=1;if (ImGui::SliderScalar("Tree phase",ImGuiDataType_Double,&phase,&zero,&one,"%.3f")) {Report(Document.SeekBlendTree(object,phase));}}
                if (ImGui::DragFloat("Speed",&speed,0.05f,-100,100)) { Report(Document.SetAnimationSpeed(object,speed)); }
                if (ImGui::Checkbox("Loop",&loop)) { Report(Document.SetAnimationLoop(object,loop)); }
                ImGui::Text("%s | %zu joint overrides",playback == PlaybackState::Playing ? "Playing" : playback == PlaybackState::Paused ? "Paused" : "Stopped",overrides);
                if (blending) {ImGui::ProgressBar(weight);ImGui::Text("Cross-fade: %.2f / %.2f s",elapsed,durationBlend);}
                BlendTreeControls(object,model);
                AdditiveControls(object,model);
                EventControls(object,model);
            }
        }
    } ImGui::End();
}
void EditorUI::BlendTreeControls(ObjectId object,ModelHandle model) {
    if (!ImGui::CollapsingHeader("Blend Tree")) {return;}const auto active=Document.GetScene().GetObject(object).Animation.Tree();const auto source=active ? active->Tree:BlendTreeHandle{};
    if (treeObject_!=object || treeModel_!=model || treeDraftSource_!=source) {treeObject_=object;treeModel_=model;treeDraftSource_=source;treeDraft_=source ? source->Description():BlendTreeDesc{};if (!source) {for (std::size_t i=0;i<std::min<std::size_t>(model->Animations.size(),2);++i) {treeDraft_.Samples.push_back({i,static_cast<float>(i),0});}}}
    const auto text=[](const char* label,std::string& value) {char buffer[257]{};std::copy_n(value.c_str(),std::min<std::size_t>(value.size(),256),buffer);if (ImGui::InputText(label,buffer,sizeof(buffer))) {value=buffer;}};
    text("Tree name",treeDraft_.Name);int kind=treeDraft_.Kind==BlendTreeKind::Blend1D ? 0:1;
    if (ImGui::Combo("Tree type",&kind,"Blend1D\0Blend2D\0")) {treeDraft_.Kind=kind==0 ? BlendTreeKind::Blend1D:BlendTreeKind::Blend2D;treeDraft_.Samples.clear();for (std::size_t i=0;i<(kind==0 ? 2u:3u);++i) {treeDraft_.Samples.push_back({std::min(i,model->Animations.size()-1),i==1 ? 1.0f:0.0f,i==2 ? 1.0f:0.0f});}}
    text("Parameter X",treeDraft_.ParameterX);const bool two=treeDraft_.Kind==BlendTreeKind::Blend2D;if (two) {text("Parameter Y",treeDraft_.ParameterY);}
    std::optional<std::size_t> remove;
    for (std::size_t i=0;i<treeDraft_.Samples.size();++i) {auto& sample=treeDraft_.Samples[i];ImGui::PushID(static_cast<int>(i));ImGui::Text("Sample %zu",i);
        if (ImGui::BeginCombo("Animation",model->Animations.at(sample.Clip).Name.c_str())) {for (std::size_t clip=0;clip<model->Animations.size();++clip) {ImGui::PushID(static_cast<int>(clip));if (ImGui::Selectable(model->Animations[clip].Name.c_str(),sample.Clip==clip)) {sample.Clip=clip;}ImGui::PopID();}ImGui::EndCombo();}
        ImGui::DragFloat(two ? "X":"Threshold",&sample.X,.02f);if (two) {ImGui::DragFloat("Y",&sample.Y,.02f);}if (treeDraft_.Samples.size()>(two ? 3u:1u) && ImGui::Button("Remove sample")) {remove=i;}ImGui::PopID();
    }
    if (remove) {treeDraft_.Samples.erase(treeDraft_.Samples.begin()+static_cast<std::ptrdiff_t>(*remove));}
    if (treeDraft_.Samples.size()<MaxBlendSamples && ImGui::Button("Add sample")) {const auto x=treeDraft_.Samples.back().X+1;treeDraft_.Samples.push_back({0,x,two ? .5f:0.0f});}
    if (ImGui::Button("Apply / Play tree")) {try {auto tree=CreateBlendTree(*model,treeDraft_);Report(Document.PlayBlendTree(object,std::move(tree)));}catch (const std::exception& e) {Record(ConsoleLevel::Error,e.what());}}
    if (!active) {return;}const auto& desc=active->Tree->Description();float x=active->X,y=active->Y;
    ImGui::PushID("Tree parameters");if (ImGui::DragFloat(desc.ParameterX.c_str(),&x,.02f)) {Report(Document.SetBlendParameter(object,desc.ParameterX,x));}if (desc.Kind==BlendTreeKind::Blend2D && ImGui::DragFloat(desc.ParameterY.c_str(),&y,.02f)) {Report(Document.SetBlendParameter(object,desc.ParameterY,y));}ImGui::PopID();
    const auto weights=EvaluateBlendWeights(*active->Tree,active->X,active->Y);ImGui::TextUnformatted("Active sample weights");
    for (std::size_t i=0;i<weights.size();++i) {ImGui::Text("%zu: %s  %.3f",i,model->Animations[desc.Samples[i].Clip].Name.c_str(),weights[i]);}
    if (desc.Kind!=BlendTreeKind::Blend2D) {return;}
    const auto origin=ImGui::GetCursorScreenPos();const ImVec2 size{std::max(120.0f,ImGui::GetContentRegionAvail().x),170};ImGui::InvisibleButton("Triangulation",size);auto* draw=ImGui::GetWindowDrawList();draw->AddRectFilled(origin,{origin.x+size.x,origin.y+size.y},IM_COL32(25,29,35,255));
    double minX=desc.Samples[0].X,maxX=minX,minY=desc.Samples[0].Y,maxY=minY;for (const auto& s:desc.Samples) {minX=std::min(minX,double(s.X));maxX=std::max(maxX,double(s.X));minY=std::min(minY,double(s.Y));maxY=std::max(maxY,double(s.Y));}
    const auto point=[&](float px,float py){return ImVec2{origin.x+10+static_cast<float>(std::clamp((double(px)-minX)/(maxX-minX),0.0,1.0))*(size.x-20),origin.y+size.y-10-static_cast<float>(std::clamp((double(py)-minY)/(maxY-minY),0.0,1.0))*(size.y-20)};};
    for (const auto& t:active->Tree->Triangles()) {for (int k=0;k<3;++k) {const auto& a=desc.Samples[t[k]];const auto& b=desc.Samples[t[(k+1)%3]];draw->AddLine(point(a.X,a.Y),point(b.X,b.Y),IM_COL32(130,145,160,255));}}
    for (std::size_t i=0;i<desc.Samples.size();++i) {const auto p=point(desc.Samples[i].X,desc.Samples[i].Y);draw->AddCircleFilled(p,3+weights[i]*4,IM_COL32(90,180,240,255));draw->AddText(p,IM_COL32_WHITE,std::to_string(i).c_str());}draw->AddCircleFilled(point(active->X,active->Y),4,IM_COL32(255,135,90,255));
}
void EditorUI::QualitySettings() {
    if (!quality_) {return;}
    if (ImGui::Begin("Quality Settings",&quality_)) {
        ImGui::InputText("Profile name",&qualityDraft_.Name);
        int mode=qualityDraft_.IsCustom() ? 3:static_cast<int>(qualityDraft_.Base);
        if (ImGui::Combo("Profile",&mode,"Low\0Medium\0High\0Custom\0")) {
            if (mode < 3) {qualityDraft_=MakeQualityProfile(static_cast<QualityPreset>(mode));}
            else {const auto s=ExpandQuality(qualityDraft_);if (s) {qualityDraft_.Name="Custom";qualityDraft_.Overrides.TargetFps=s.Value().TargetFps;}}
        }
        if (ImGui::Button("Use default profile")) {qualityDraft_=MakeDefaultQualityProfile();}
        if (qualityDraft_.IsCustom()) {int base=static_cast<int>(qualityDraft_.Base);if (ImGui::Combo("Inherit preset",&base,"Low\0Medium\0High\0")) {qualityDraft_.Base=static_cast<QualityPreset>(base);}}
        const auto expanded=ExpandQuality(qualityDraft_);
        if (expanded) {
            auto s=expanded.Value();auto& o=qualityDraft_.Overrides;
            int resolution=static_cast<int>(s.Resolution);if (ImGui::Combo("Resolution",&resolution,"Relative\0Fixed\0")) {o.Resolution=static_cast<ResolutionMode>(resolution);}
            if (s.Resolution == ResolutionMode::Fixed) {
                if (ImGui::DragInt("Width",&s.FixedWidth,8,1,16384)) {o.FixedWidth=s.FixedWidth;}
                if (ImGui::DragInt("Height",&s.FixedHeight,8,1,16384)) {o.FixedHeight=s.FixedHeight;}
            } else {
                if (ImGui::SliderFloat("Render scale",&s.ResolutionScale,.5f,2,"%.2fx")) {o.ResolutionScale=s.ResolutionScale;}
                if (ImGui::IsItemHovered()) {ImGui::SetTooltip("Above 1x, render extra samples and downsample to the viewport. The height cap still applies.");}
                if (ImGui::DragInt("Height cap",&s.MaxRenderHeight,8,1,16384)) {o.MaxRenderHeight=s.MaxRenderHeight;}
            }
            if (ImGui::DragInt("Target FPS (0 = unlimited)",&s.TargetFps,1,0,240)) {o.TargetFps=s.TargetFps;}
            int samples=s.MsaaSamples == 1 ? 0:s.MsaaSamples == 2 ? 1:s.MsaaSamples == 4 ? 2:3;
            if (ImGui::Combo("MSAA",&samples,"Off\0x2\0x4\0x8\0")) {o.MsaaSamples=1<<samples;}
            int texture=static_cast<int>(s.Textures);if (ImGui::Combo("Textures",&texture,"Low (512)\0Medium (2048)\0High (8192)\0")) {o.Textures=static_cast<TextureQuality>(texture);}
            if (ImGui::SliderInt("Anisotropy",&s.Anisotropy,1,16)) {o.Anisotropy=s.Anisotropy;}
            int lighting=static_cast<int>(s.Lighting);
            if (ImGui::Combo("Lighting",&lighting,"Unlit\0Basic\0Advanced (normal maps + local lights)\0")) {
                s.Lighting=static_cast<LightingMode>(lighting);
                o.Lighting=s.Lighting;
                if (s.Pbr && s.Lighting != LightingMode::Advanced) { s.Pbr=false;o.Pbr=false; }
            }
            if (ImGui::Checkbox("Frustum culling",&s.FrustumCulling)) {o.FrustumCulling=s.FrustumCulling;}
            int demand=static_cast<int>(s.OnDemand);if (ImGui::Combo("On demand",&demand,"Off\0On\0Auto\0")) {o.OnDemand=static_cast<OnDemandMode>(demand);}
            int shadow=static_cast<int>(s.Shadow);if (ImGui::Combo("Sun shadow",&shadow,"Off\0Basic\0PCF (3x3)\0PCSS (contact softening)\0")) {o.Shadow=static_cast<ShadowMode>(shadow);}
            int shadowSize=s.ShadowResolution == 512 ? 0:s.ShadowResolution == 1024 ? 1:s.ShadowResolution == 2048 ? 2:3;if (ImGui::Combo("Shadow size",&shadowSize,"512\0 1024\0 2048\0 4096\0")) {o.ShadowResolution=512<<shadowSize;}
            if (s.Shadow != ShadowMode::Off) {
                if (ImGui::SliderFloat("Shadow depth bias",&s.ShadowDepthBias,0,.1f,"%.5f")) {o.ShadowDepthBias=s.ShadowDepthBias;}
                if (ImGui::SliderFloat("Shadow slope bias",&s.ShadowSlopeBias,0,.1f,"%.5f")) {o.ShadowSlopeBias=s.ShadowSlopeBias;}
            }
            if (s.Shadow == ShadowMode::Pcss) {
                if (ImGui::SliderFloat("Sun source angle (degrees)",&s.ShadowSourceAngle,0,20,"%.3f")) {o.ShadowSourceAngle=s.ShadowSourceAngle;}
                if (ImGui::SliderInt("Blocker samples",&s.ShadowBlockerSamples,1,64)) {o.ShadowBlockerSamples=s.ShadowBlockerSamples;}
                if (ImGui::SliderInt("Filter samples",&s.ShadowFilterSamples,1,64)) {o.ShadowFilterSamples=s.ShadowFilterSamples;}
                if (ImGui::SliderFloat("Max shadow radius (texels)",&s.ShadowMaxFilterRadius,1,64,"%.1f")) {o.ShadowMaxFilterRadius=s.ShadowMaxFilterRadius;}
            }
            if (ImGui::Checkbox("HDR tone mapping",&s.PostProcessing)) {o.PostProcessing=s.PostProcessing;o.Fxaa=s.Fxaa;}
            if (ImGui::Checkbox("FXAA",&s.Fxaa)) {o.Fxaa=s.Fxaa;}
            if (ImGui::Checkbox("Automatic rigid LOD",&s.Lod)) {o.Lod=s.Lod;}
            if (ImGui::SliderFloat("LOD bias",&s.LodBias,-4,4,"%.2f")) {o.LodBias=s.LodBias;}
            if (ImGui::Checkbox("Static GPU instancing",&s.Instancing)) {o.Instancing=s.Instancing;}
            if (ImGui::Checkbox("PBR materials",&s.Pbr)) {
                o.Pbr=s.Pbr;
                if (s.Pbr && s.Lighting != LightingMode::Advanced) { o.Lighting=LightingMode::Advanced; }
            }
            int compression=static_cast<int>(s.Compression);if (ImGui::Combo("Texture compression",&compression,"None\0Auto\0BC3\0")) {o.Compression=static_cast<TextureCompression>(compression);}
            ImGui::TextWrapped("PCSS softens the directional Sun shadow with receiver distance. Low disables shadows by default.");
        } else {ImGui::TextWrapped("%s",expanded.Error().Message.c_str());}
        ImGui::Checkbox("Allow supported fallback",&qualityDraft_.AllowFallback);
        ImGui::TextUnformatted(qualityDraft_.IsCustom() ? "Custom overrides":"Preset defaults");
        if (ImGui::Button("Clear overrides")) {qualityDraft_.Overrides={};}
        ImGui::SameLine();if (ImGui::Button("Apply")) {if (Report(Viewport.SetQuality(qualityDraft_,Document.GetScene()))) {status_="Quality applied";}}
        ImGui::SameLine();if (ImGui::Button("Reset to applied")) {ResetQualityDraft();}
        if (ImGui::Button("Save profile...")) {FileDialog(Dialog::QualitySave);}ImGui::SameLine();if (ImGui::Button("Load profile...")) {FileDialog(Dialog::QualityLoad);}
        const auto& q=Viewport.Quality();ImGui::Separator();
        ImGui::Text("Applied: %s",q.Applied ? "yes":"pending visible viewport");
        if (q.Effective) {
            const auto& effective=*q.Effective;
            ImGui::Text("Render: %d x %d",q.RenderWidth,q.RenderHeight);
            ImGui::Text("MSAA requested / effective: %d / %d",q.RequestedSettings.MsaaSamples,effective.MsaaSamples);
            ImGui::Text("Texture limit: %d / %d",q.RequestedSettings.MaxTextureSize,effective.MaxTextureSize);
            ImGui::Text("Anisotropy: %d / %d",q.RequestedSettings.Anisotropy,effective.Anisotropy);
            ImGui::Text("Shadow mode / size requested: %d / %d | effective: %d / %d",static_cast<int>(q.RequestedSettings.Shadow),q.RequestedSettings.ShadowResolution,static_cast<int>(effective.Shadow),effective.ShadowResolution);
            ImGui::Text("HDR / FXAA applied: %s / %s",effective.PostProcessing ? "on":"off",effective.Fxaa ? "on":"off");
            ImGui::Text("LOD bias requested / effective: %.2f / %.2f",q.RequestedSettings.LodBias,effective.LodBias);
            ImGui::Text("FPS target: %d | culling: %s",effective.TargetFps,effective.FrustumCulling ? "on":"off");
            const auto mask=effective.PostProcessing ? q.Capabilities.HdrSampleCounts:q.Capabilities.SampleCounts;
            ImGui::Text("Supported %s MSAA: 1%s%s%s",effective.PostProcessing ? "HDR":"LDR",mask&(1u<<2)?", 2":"",mask&(1u<<4)?", 4":"",mask&(1u<<8)?", 8":"");
            ImGui::Text("Shadow format: %s | HDR: %s",q.Capabilities.ShadowMapping ? "supported":"unavailable",q.Capabilities.HdrPostProcessing ? "supported":"unavailable");
            for (const auto& a:q.Adjustments) {ImGui::TextWrapped("%s: %s",a.Field.c_str(),a.Reason.c_str());}
        }
        if (q.LastError) {ImGui::TextWrapped("Previous quality retained: %s",q.LastError->Message.c_str());}
        QualityOverview();
    }ImGui::End();
}
void EditorUI::AssetBrowser() {
    std::fill(std::begin(assetRect_),std::end(assetRect_),0.0f);
    if (!assets_) { return; }
    if (ImGui::Begin("Asset Browser",&assets_)) {
        const auto pos=ImGui::GetWindowPos(),size=ImGui::GetWindowSize();assetRect_[0]=pos.x;assetRect_[1]=pos.y;assetRect_[2]=pos.x+size.x;assetRect_[3]=pos.y+size.y;
        if (ImGui::Button("Import Assets...")) { FileDialog(Dialog::Import); }
        ImGui::SameLine(); if (ImGui::Button("Up")) { directory_ = directory_.parent_path(); }
        ImGui::SameLine(); ImGui::TextUnformatted(Text(directory_).c_str());
        ImGui::SetNextItemWidth(200); ImGui::InputTextWithHint("##filter","Search assets...",&filter_);
        if (ImGui::BeginTabBar("Assets")) {
            if (ImGui::BeginTabItem("Imported")) {
                ImGui::TextWrapped("Drag to Viewport to place at the root, or onto a Hierarchy object to place as its child.");
                AssetId place = 0, reimport = 0;
                bool found = false;
                for (const auto& model : Document.Assets()) {
                    const auto name = Text(model->SourcePath.filename());
                    if (!ContainsText(name,filter_)) { continue; }
                    found = true;
                    Id(model->Id);
                    if (ImGui::Selectable(name.c_str(),selectedAsset_ == model->Id,ImGuiSelectableFlags_AllowDoubleClick)) {
                        selectedAsset_ = model->Id;
                        if (ImGui::IsMouseDoubleClicked(0) && !Document.IsEditing()) { place = model->Id; }
                    }
                    if (ImGui::BeginDragDropSource()) {
                        ImGui::SetDragDropPayload("MVX_ASSET",&model->Id,sizeof(AssetId)); ImGui::TextUnformatted(name.c_str()); ImGui::EndDragDropSource();
                    }
                    if (ImGui::IsItemHovered()) { ImGui::SetTooltip("%s",Text(model->SourcePath).c_str()); }
                    if (selectedAsset_ == model->Id) {
                        ImGui::BeginDisabled(Document.IsEditing());
                        if (ImGui::SmallButton("Place instance")) { place = model->Id; }
                        ImGui::SameLine();if (ImGui::SmallButton("Reimport")) {reimport = model->Id;}
                        ImGui::EndDisabled();
                        for (const auto& warning : model->Warnings) { ImGui::TextWrapped("%s",warning.c_str()); }
                    }
                    ImGui::PopID();
                }
                if (!found) { ImGui::TextDisabled(Document.Assets().empty() ? "No imported assets." : "No assets match the search."); }
                if (place && Report(Document.PlaceModel(place))) { FrameScene(); }
                if (reimport) {ReimportAsset(reimport);}
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Files")) {
                try {
                    std::vector<std::filesystem::directory_entry> files;
                    for (const auto& entry : std::filesystem::directory_iterator(directory_,std::filesystem::directory_options::skip_permission_denied)) {
                        const auto name = Text(entry.path().filename());
                        if (entry.is_directory() || (ModelFile(entry.path()) && ContainsText(name,filter_))) { files.push_back(entry); }
                    }
                    std::sort(files.begin(),files.end(),[](const auto& a,const auto& b) { return a.path() < b.path(); });
                    for (const auto& entry : files) {
                        const bool folder = entry.is_directory(); const auto path = Text(entry.path());
                        const auto label = (folder ? "[dir] " : "") + Text(entry.path().filename());
                        if (ImGui::Selectable(label.c_str(),false,ImGuiSelectableFlags_AllowDoubleClick) && ImGui::IsMouseDoubleClicked(0)) {
                            if (folder) { directory_ = entry.path(); } else { Import(entry.path(),false); }
                        }
                        if (!folder && ImGui::BeginDragDropSource()) { ImGui::SetDragDropPayload("MVX_FILE",path.c_str(),path.size()+1); ImGui::TextUnformatted(label.c_str()); ImGui::EndDragDropSource(); }
                    }
                } catch (const std::exception& e) { ImGui::TextWrapped("%s",e.what()); }
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
    }
    ImGui::End();
}
void EditorUI::ViewportPanel() {
    gizmoVisible_=false;viewportRect_={};
    if (!viewport_) {FinishTerrainStroke(true);StopCameraEdit(true);if (gizmoEditing_) {if (Document.IsEditing()) {(void)Document.CancelEdit();}ImGuizmo::Enable(false);gizmoEditing_=false;}Viewport.Resize(0,0);return;}
    if (ImGui::Begin("Viewport",&viewport_)) {
        ImGui::BeginDisabled(Document.IsEditing() || !Document.Selection());
        if (ImGui::Button("Frame Selection")) { FrameScene(); }
        ImGui::SetItemTooltip("F");
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(Document.IsEditing());
        if (ImGui::Button("Frame All")) { FrameScene(false); }
        ImGui::SetItemTooltip("Shift+F");
        ImGui::EndDisabled();
        ImGui::SameLine();ImGui::BeginDisabled(Document.IsEditing());ImGui::SetNextItemWidth(115);ImGui::Combo("##transform-tool",&transformTool_,"Move (W)\0Rotate (E)\0Scale (R)\0");ImGui::EndDisabled();
        ImGui::SameLine(); ImGui::BeginDisabled(transformTool_ == 2 || Document.IsEditing());
        if (ImGui::Button(worldTransformTool_ && transformTool_ != 2 ? "World###space" : "Local###space")) { worldTransformTool_ = !worldTransformTool_; }
        ImGui::SetItemTooltip("Transform axes. Scale uses local axes."); ImGui::EndDisabled();
        if (ImGui::Checkbox("Surface Measure",&surfacePick_)) {
            if (surfacePick_) { surfacePanel_ = true; terrainTool_ = 0; ImGui::SetWindowFocus("Surface Measure"); }
        }
        ImGui::SameLine(); ImGui::Checkbox("Grid / Axis",&grid_);
        ImGui::SameLine();
        ImGui::BeginDisabled(Document.IsEditing());
        if (ImGui::Button("Camera View")) { ImGui::OpenPopup("camera-views"); }
        ImGui::EndDisabled();
        if (ImGui::BeginPopup("camera-views")) {
            constexpr std::pair<const char*, CameraView> views[] = {
                {"Perspective", CameraView::Perspective}, {"Front", CameraView::Front}, {"Back", CameraView::Back},
                {"Left", CameraView::Left}, {"Right", CameraView::Right}, {"Top", CameraView::Top}, {"Bottom", CameraView::Bottom}
            };
            for (const auto& [label, view] : views) {
                if (ImGui::MenuItem(label)) {
                    try { Report(Document.SetCamera(MakeCameraView(Document.GetScene().MainCamera, view))); }
                    catch (const std::exception& e) { ShowError({ErrorCode::InvalidArgument,e.what(),"Check the viewport camera settings.",{}}); }
                }
            }
            ImGui::EndPopup();
        }
        ImGui::SameLine(); ImGui::TextDisabled("Controls");
        ImGui::SetItemTooltip("Left: Select / Gizmo\nRight: Orbit\nMiddle: Pan\nWheel: Zoom\nEsc: Cancel");
        const auto available = ImGui::GetContentRegionAvail(); const auto& io = ImGui::GetIO();
        if (available.x > 1 && available.y > 1) {
            Viewport.Resize(static_cast<int>(std::min(65536.0f,available.x*sapp_dpi_scale())),static_cast<int>(std::min(65536.0f,available.y*sapp_dpi_scale())));
            // Reserve the image's hit area first. Draw the final texture below
            // the gizmos after input and rendering have finished.
            ImGui::Dummy(available);
            const auto imageMin=ImGui::GetItemRectMin();
            const bool hovered = ImGui::IsItemHovered();
            auto* drawList=ImGui::GetWindowDrawList();
            drawList->ChannelsSplit(2);
            drawList->ChannelsSetCurrent(1);
            if (ImGui::BeginDragDropTarget()) {
                if (const auto* p = ImGui::AcceptDragDropPayload("MVX_ASSET")) { if (Report(Document.PlaceModel(*static_cast<const AssetId*>(p->Data)))) { FrameScene(); } }
                if (const auto* p = ImGui::AcceptDragDropPayload("MVX_FILE")) { Import(detail::PathFromUtf8(static_cast<const char*>(p->Data)),true); }
                ImGui::EndDragDropTarget();
            }
            const bool modal = ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopupId) || dialog_ != Dialog::None || pending_ != Action::None;
            const bool uiBlocked=UiViewportInput(imageMin.x,imageMin.y,available.x,available.y,hovered,modal);
            if (uiBlocked) {StopCameraEdit(false);controls_.Reset();cameraDrag_=false;}
            if (io.AppFocusLost || modal) {StopCameraEdit(true);}
            else if (!uiBlocked && !terrainStroke_) {
                auto camera = Document.GetScene().MainCamera;
                ViewerInputEvent event; event.Shift = io.KeyShift;
                bool changed = false;
                for (int button = 1; button < 3; ++button) {
                    event.Button = button == 1 ? ViewerMouseButton::Left : ViewerMouseButton::Middle;
                    if (hovered && !gizmoEditing_ && !gizmoSuppressed_ && ImGui::IsMouseClicked(button)) {if (!Document.IsEditing() && Report(Document.BeginEdit())) {cameraEditing_=true;}event.Type = ViewerInputType::MouseDown; controls_.Process(camera,event,{},static_cast<int>(available.y)); cameraDrag_ = true; }
                    if (ImGui::IsMouseReleased(button)) { event.Type = ViewerInputType::MouseUp; controls_.Process(camera,event,{},static_cast<int>(available.y)); }
                }
                if (cameraDrag_) { event.Type = ViewerInputType::MouseMove; event.DeltaX = io.MouseDelta.x; event.DeltaY = io.MouseDelta.y; changed = controls_.Process(camera,event,{},static_cast<int>(available.y)); }
                if (!io.MouseDown[0] && !io.MouseDown[1] && !io.MouseDown[2]) { cameraDrag_ = false; }
                if (hovered && !gizmoEditing_ && !gizmoSuppressed_ && io.MouseWheel != 0) { event.Type = ViewerInputType::Scroll; event.ScrollY = io.MouseWheel; changed = controls_.Process(camera,event,{},static_cast<int>(available.y)) || changed; }
                if (changed) { Report(Document.SetCamera(camera)); }
                if (!cameraDrag_ && cameraEditing_) {StopCameraEdit(false);}
            }
            const bool terrainInput = TerrainInput(io.MousePos.x-imageMin.x,io.MousePos.y-imageMin.y,
                {available.x,available.y},hovered&&!uiBlocked&&!cameraDrag_,io.AppFocusLost||modal);
            const bool surfaceInput = !terrainInput && SurfaceInput(io.MousePos.x-imageMin.x,io.MousePos.y-imageMin.y,
                {available.x,available.y},hovered,modal||uiBlocked||cameraDrag_);
            const bool toolOwnsInput = terrainInput || surfaceInput;
            TransformTools(imageMin.x,imageMin.y,available.x,available.y,!modal&&!uiBlocked&&!cameraDrag_&&!toolOwnsInput,!toolOwnsInput);
            if (!io.AppFocusLost && !modal && !uiBlocked) {
                if (!toolOwnsInput && hovered && !gizmoBlockInput_ && !io.WantTextInput && ImGui::IsMouseClicked(0)) {try {Report(Document.Select(detail::PickSceneObject(Document.GetScene(),Viewport.Aspect(),(io.MousePos.x-imageMin.x)/available.x*2-1,1-(io.MousePos.y-imageMin.y)/available.y*2)));ImGui::SetWindowFocus();}catch (const std::exception& e) {ShowError({ErrorCode::InvalidArgument,e.what(),"Check the camera and visible model bounds.",{}});}}
                if (!uiNumberFocus_ && !terrainStroke_ && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !io.WantTextInput && !gizmoEditing_ && !gizmoSuppressed_) {
                    if (cameraEditing_) {if (ImGui::IsKeyPressed(ImGuiKey_Escape,false)) {StopCameraEdit(true);}}
                    else {
                        if (!io.KeyCtrl && !io.KeySuper) {if (ImGui::IsKeyPressed(ImGuiKey_W,false)) {transformTool_=0;}if (ImGui::IsKeyPressed(ImGuiKey_E,false)) {transformTool_=1;}if (ImGui::IsKeyPressed(ImGuiKey_R,false)) {transformTool_=2;}}
                        if (ImGui::IsKeyPressed(ImGuiKey_F,false)) {FrameScene(!io.KeyShift);}
                        if (ImGui::IsKeyPressed(ImGuiKey_Delete,false) && Document.Selection()) {deleteObject_=Document.Selection();}
                        if (!toolOwnsInput && ImGui::IsKeyPressed(ImGuiKey_Escape,false)) {Report(Document.Select(NoObject));controls_.Reset();cameraDrag_=false;}
                    }
                }
            }
            UpdateTerrainContours();
            DrawSurfaceMarks(imageMin.x,imageMin.y,{available.x,available.y});
            DrawGarmentOverlay(imageMin.x,imageMin.y,{available.x,available.y});
            Viewport.Render(Document.GetScene());
            drawList->ChannelsSetCurrent(0);
            const auto texture=Viewport.Texture();
            if (texture.id) {drawList->AddImage(simgui_imtextureid(texture),imageMin,{imageMin.x+available.x,imageMin.y+available.y});}
            drawList->ChannelsMerge();
        } else {FinishTerrainStroke(true);StopCameraEdit(true);if (gizmoEditing_) {if (Document.IsEditing()) {(void)Document.CancelEdit();}ImGuizmo::Enable(false);gizmoEditing_=false;}Viewport.Resize(0,0);}
    } else {FinishTerrainStroke(true);StopCameraEdit(true);if (gizmoEditing_) {if (Document.IsEditing()) {(void)Document.CancelEdit();}ImGuizmo::Enable(false);gizmoEditing_=false;}Viewport.Resize(0,0);}
    ImGui::End();
}
void EditorUI::DropFiles(const std::vector<std::filesystem::path>& paths,float x,float y) {
    if (dialog_ != Dialog::None || pending_ != Action::None || HasImportPreview()) {Record(ConsoleLevel::Warning,"Finish the current operation before dropping files.");return;}
    const bool library=assets_ && x >= assetRect_[0] && y >= assetRect_[1] && x < assetRect_[2] && y < assetRect_[3];
    for (const auto& path:paths) {
        auto name=Text(path.filename());std::transform(name.begin(),name.end(),name.begin(),[](unsigned char c) {return static_cast<char>(std::tolower(c));});
        if (name.ends_with(".mvxquality.json")) {LoadQualityProfile(path);break;}
        if (name.ends_with(".mvxpose.json")) {Report(Document.LoadPoseFile(Document.Selection(),path),Document.Selection());break;}
        if (name.ends_with(".json")) {RequestOpen(path);break;}
        Import(path,!library);
    }
}
void EditorUI::Welcome() {
    if (!welcome_ || Document.GetScene().Size() || !Document.Assets().empty()) {return;}
    const auto* viewport=ImGui::GetMainViewport();ImGui::SetNextWindowPos({viewport->WorkPos.x+viewport->WorkSize.x*.5f,viewport->WorkPos.y+viewport->WorkSize.y*.45f},ImGuiCond_Appearing,{.5f,.5f});
    ImGui::SetNextWindowSize({560,0},ImGuiCond_Always);
    if (ImGui::Begin("Welcome to Minvex",&welcome_,ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("MINVEX");ImGui::TextWrapped("Open a model and start inspecting. No project is required.");ImGui::Spacing();
        if (ImGui::Button("Open Model",{520,40})) {FileDialog(Dialog::QuickOpen);}
        if (ImGui::Button("Open Scene",{255,32})) {FileDialog(Dialog::Open);}ImGui::SameLine();if (ImGui::Button("New Project",{255,32})) {FileDialog(Dialog::Project);}
        ImGui::TextDisabled("Supported: glTF / GLB / OBJ / FBX");ImGui::Separator();ImGui::TextUnformatted("Recent Files");
        std::optional<RecentFile> open;
        if (preferences_.Recent.empty()) {ImGui::TextDisabled("Your opened models and saved Scenes will appear here.");}
        for (std::size_t i=0;i<preferences_.Recent.size();++i) {const auto& entry=preferences_.Recent[i];std::error_code ec;const bool exists=std::filesystem::is_regular_file(entry.Path,ec);ImGui::PushID(static_cast<int>(i));const auto label=(exists ? "":"[missing] ")+Text(entry.Path.filename());if (ImGui::Selectable(label.c_str())) {open=entry;}if (ImGui::IsItemHovered()) {ImGui::SetTooltip("%s",Text(entry.Path).c_str());}ImGui::PopID();}
        if (open) {if (open->Kind == RecentKind::Model) {RequestQuickOpen(open->Path);}else {RequestOpen(open->Path);}}
        ImGui::Separator();
        if (ImGui::Button("Sample Scene")) { RequestQuickOpen(samplePath_); }
        ImGui::SameLine();
        if (ImGui::Button("Wardrobe Fitting Sample")) {
            RequestOpen(samplePath_.parent_path()/"WardrobeFitting.mvxscene.json");
        }
        ImGui::SameLine();
        if (ImGui::Button("Documentation")) { Report(NativeFiles::OpenPath(documentationPath_)); }
        ImGui::SameLine();
        if (ImGui::Button("Clear Recent")) { preferences_.Recent.clear(); PersistPreferences(); }
    }ImGui::End();
}
void EditorUI::Console() {
    if (!console_) {return;}
    if (ImGui::Begin("Console",&console_)) {
        ImGui::Checkbox("Info",&consoleInfo_);ImGui::SameLine();ImGui::Checkbox("Warnings",&consoleWarnings_);ImGui::SameLine();ImGui::Checkbox("Errors",&consoleErrors_);ImGui::SameLine();if (ImGui::Button("Clear")) {consoleEntries_.clear();}
        ImGui::InputTextWithHint("##console-filter","Filter messages",&consoleFilter_);ImGui::Separator();
        std::filesystem::path reveal;ObjectId select=NoObject;
        for (std::size_t i=0;i<consoleEntries_.size();++i) {
            const auto& entry=consoleEntries_[i];if ((entry.Level == ConsoleLevel::Info && !consoleInfo_) || (entry.Level == ConsoleLevel::Warning && !consoleWarnings_) || (entry.Level == ConsoleLevel::Error && !consoleErrors_) || (!consoleFilter_.empty() && entry.Message.find(consoleFilter_) == std::string::npos)) {continue;}
            ImGui::PushID(static_cast<int>(i));const auto color=entry.Level == ConsoleLevel::Error ? ImVec4{1,.4f,.35f,1}:entry.Level == ConsoleLevel::Warning ? ImVec4{1,.78f,.3f,1}:ImVec4{.75f,.82f,.9f,1};
            ImGui::TextColored(color,"%s",entry.Level == ConsoleLevel::Error ? "ERROR":entry.Level == ConsoleLevel::Warning ? "WARNING":"INFO");ImGui::SameLine();ImGui::TextWrapped("%s",entry.Message.c_str());
            if (!entry.Source.empty()) {ImGui::TextDisabled("%s",Text(entry.Source).c_str());if (ImGui::SmallButton("Open folder")) {reveal=entry.Source.parent_path();}}
            if (entry.Object && Document.GetScene().Contains(entry.Object)) {ImGui::SameLine();if (ImGui::SmallButton("Select object")) {select=entry.Object;}}
            ImGui::Separator();ImGui::PopID();
        }
        if (select) {Report(Document.Select(select));}if (!reveal.empty()) {Report(NativeFiles::OpenPath(reveal));}
    }ImGui::End();
}
void EditorUI::Dialogs() {
    UiUnsavedDialog();
    if (pending_ != Action::None && Document.IsDirty() && dialog_ == Dialog::None && error_.empty()) { ImGui::OpenPopup("Unsaved changes"); }
    if (ImGui::BeginPopupModal("Unsaved changes",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("Save changes before continuing?");
        if (ImGui::Button("Save")) {
            ResolvePending(UnsavedChoice::Save);ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine(); if (ImGui::Button("Discard")) { ResolvePending(UnsavedChoice::Discard); ImGui::CloseCurrentPopup(); }
        ImGui::SameLine(); if (ImGui::Button("Cancel")) { ResolvePending(UnsavedChoice::Cancel); ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
    if (deleteObject_ && !Document.GetScene().Contains(deleteObject_)) {deleteObject_=NoObject;}
    if (deleteObject_) {ImGui::OpenPopup("Delete subtree?");}
    if (ImGui::BeginPopupModal("Delete subtree?",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {ImGui::TextUnformatted("Delete the selected object and its children?");ImGui::TextUnformatted("Imported assets remain in the library.");if (ImGui::Button("Delete")) {Report(Document.RemoveObject(deleteObject_),deleteObject_);deleteObject_=NoObject;ImGui::CloseCurrentPopup();}ImGui::SameLine();if (ImGui::Button("Cancel")) {deleteObject_=NoObject;ImGui::CloseCurrentPopup();}ImGui::EndPopup();}
    if (!error_.empty()) { ImGui::OpenPopup("Operation failed"); }
    if (ImGui::BeginPopupModal("Operation failed",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize()*65); ImGui::TextUnformatted(error_.c_str()); ImGui::PopTextWrapPos();
        if (ImGui::Button("Close")) { error_.clear(); ImGui::CloseCurrentPopup(); } ImGui::EndPopup();
    }
}
void EditorUI::Draw() {
    ImGuizmo::BeginFrame();
    PollAssetJobs();
    PollAnimationEvents();
    if (pendingQuality_) {const auto profile=std::move(*pendingQuality_);pendingQuality_.reset();Report(ApplyQualityProfile(profile));lastAnalysis_=-1;}
    Menu(); Dockspace(); Hierarchy(); Inspector(); BoneInspector(); AssetBrowser(); AssetInspector(); AnimationControls(); ParticlePanel(); QualitySettings(); UiDesigner(); TerrainPanel(); SurfacePanel();
#if MINVEX_EDITOR_PHYSICS
    BoxPhysicsPanel();
#endif
    ViewportPanel(); PerformancePanel(); RenderDebugger(); AnimationDebugger(); Console(); Welcome(); ImportPreview(); Dialogs();
    if (ImGui::BeginViewportSideBar("Status",ImGui::GetMainViewport(),ImGuiDir_Down,ImGui::GetFrameHeight(),ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings)) {
        const auto stats = Viewport.Stats();
        ImGui::Text("%zu objects | %zu assets | %zu draw calls | %s",Document.GetScene().Size(),Document.Assets().size(),stats.LastDrawCalls,status_.c_str());
    } ImGui::End();
}
} // namespace lv::editor
