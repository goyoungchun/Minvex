#include "EditorUI.h"
#include "EditorWidgets.h"
#include "core/Utf8Path.h"

#include <imgui_internal.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lv::editor {
using namespace widgets;
namespace {
std::string Text(const std::filesystem::path& path) {
    const auto s=path.generic_u8string();
    return {s.begin(),s.end()};
}
bool Visible(const char* name) {
    const auto* w=ImGui::FindWindowByName(name);
    return w && w->WasActive && !w->Hidden && !w->Collapsed && (!w->DockIsActive || w->DockTabIsVisible);
}
bool BeginBar(const char* name, ImGuiDir dir, float padding, ImU32 color) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{10,padding});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,0);
    ImGui::PushStyleColor(ImGuiCol_WindowBg,color);
    const bool open=ImGui::BeginViewportSideBar(name,ImGui::GetMainViewport(),dir,
        ImGui::GetFrameHeight()+2*padding,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoSavedSettings|
        ImGuiWindowFlags_NoScrollWithMouse|ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    return open;
}
ImGuiID DockId(const char* title) {
    if (const auto* w=ImGui::FindWindowByName(title)) {return w->DockId;}
    const auto* settings=ImGui::FindWindowSettingsByID(ImHashStr(title));
    return settings ? settings->DockId : 0;
}

// Only migrate the original three-column preset. Preserve moved tabs, splitters and floating windows.
bool OriginalLayout(ImGuiDockNode* root) {
    if (!root || root->SplitAxis!=ImGuiAxis_X) {return false;}
    const auto* left=root->ChildNodes[0];
    const auto* rest=root->ChildNodes[1];
    if (rest->SplitAxis!=ImGuiAxis_X || rest->ChildNodes[0]->SplitAxis!=ImGuiAxis_Y) {return false;}
    const auto* middle=rest->ChildNodes[0];
    const auto* right=rest->ChildNodes[1];
    const auto* view=middle->ChildNodes[0];
    const auto* assets=middle->ChildNodes[1];
    if (left->ID!=DockId("Hierarchy") || right->ID!=DockId("Inspector") ||
        view->ID!=DockId("Viewport") || assets->ID!=DockId("Asset Browser")) {return false;}
    for (const auto* name:{"UI Designer","Bone Inspector","Asset Inspector","Performance","Quality Settings"}) {
        if (DockId(name)!=right->ID) {return false;}
    }
    return DockId("Console")==assets->ID && DockId("Animation Controls")==assets->ID &&
        std::abs(left->SizeRef.x-.19f*(left->SizeRef.x+rest->SizeRef.x))<1.5f &&
        std::abs(right->SizeRef.x-.29f*(middle->SizeRef.x+right->SizeRef.x))<1.5f &&
        std::abs(assets->SizeRef.y-.30f*(view->SizeRef.y+assets->SizeRef.y))<1.5f;
}
}

struct EditorUI::PanelInfo {
    const char* Title;
    bool EditorUI::* Open;
    Panel Anchor;
    Icon Symbol;
    ImU32 Color;
};
const EditorUI::PanelInfo& EditorUI::Info(Panel panel) noexcept {
    static constexpr PanelInfo panels[]{
        {"Viewport",&EditorUI::viewport_,Panel::Viewport,Icon::Camera,Sky},
        {"Hierarchy",&EditorUI::hierarchy_,Panel::Hierarchy,Icon::Layers,Sky},
        {"Inspector",&EditorUI::inspector_,Panel::Inspector,Icon::Tune,Sky},
        {"Asset Browser",&EditorUI::assets_,Panel::Assets,Icon::Folder,Amber},
        {"Console",&EditorUI::console_,Panel::Assets,Icon::Console,Aqua},
        {"Asset Inspector",&EditorUI::assetInspector_,Panel::Inspector,Icon::Cube,Sky},
        {"Animation Controls",&EditorUI::animation_,Panel::Assets,Icon::Animation,Iris},
        {"Bone Inspector",&EditorUI::bones_,Panel::Inspector,Icon::Person,Iris},
        {"Terrain",&EditorUI::terrainPanel_,Panel::Inspector,Icon::Terrain,Aqua},
        {"Particles",&EditorUI::particlePanel_,Panel::Inspector,Icon::Particles,Iris},
        {"UI Designer",&EditorUI::uiDesigner_,Panel::Inspector,Icon::Layout,Sky},
        {"Surface Measure",&EditorUI::surfacePanel_,Panel::Inspector,Icon::Measure,Amber},
        {"Quality Settings",&EditorUI::quality_,Panel::Inspector,Icon::Tune,Sky},
        {"Performance",&EditorUI::performance_,Panel::Inspector,Icon::Chart,Aqua},
        {"Render Debugger",&EditorUI::renderDebugger_,Panel::Inspector,Icon::Sun,Amber},
        {"Animation Debugger",&EditorUI::animationDebugger_,Panel::Inspector,Icon::Animation,Iris},
#if MINVEX_EDITOR_PLUGINS
        {"Plugins",&EditorUI::pluginPanel_,Panel::Inspector,Icon::Layers,Aqua},
#endif
#if MINVEX_EDITOR_PHYSICS
        {"Box Physics",&EditorUI::boxPhysics_,Panel::Inspector,Icon::Cube,Aqua},
#endif
    };
    static_assert(std::size(panels)==static_cast<size_t>(Panel::Count));
    return panels[static_cast<size_t>(panel)];
}

void EditorUI::ShowPanel(Panel panel) noexcept {
    if (panel==Panel::Count) {return;}
    this->*Info(panel).Open=true;
    focusPanel_=panel;
}
void EditorUI::FocusRequestedPanel() {
    if (focusPanel_==Panel::Count || ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopupId)) {return;}
    const auto& info=Info(focusPanel_);
    if (this->*info.Open) {
        const auto* window=ImGui::FindWindowByName(info.Title);
        if (!window || !window->Active) {return;} // Requested after the panel's turn in Draw.
        ImGui::SetWindowFocus(info.Title);
    }
    focusPanel_=Panel::Count;
}
void EditorUI::TogglePanel(Panel panel) {
    const auto& info=Info(panel);
    if (this->*info.Open && Visible(info.Title)) {
        this->*info.Open=false;
        if (focusPanel_==panel) {focusPanel_=Panel::Count;}
    } else {ShowPanel(panel);}
}
void EditorUI::PanelMenuItem(Panel panel) {
    const auto& info=Info(panel);
    if (MenuItem(info.Symbol,info.Title,panel==Panel::Assets ? "Ctrl+Space" : nullptr,
                 this->*info.Open,true,info.Color)) {TogglePanel(panel);}
}
void EditorUI::ResetLayout() {
    for (int i=0;i<static_cast<int>(Panel::Count);++i) {
        const auto panel=static_cast<Panel>(i);
        this->*Info(panel).Open=Info(panel).Anchor==panel;
    }
    resetLayout_=true;
    surfacePick_=uiPreview_=false;
    terrainTool_=0;
    inspectingWorld_=false;
    focusPanel_=Panel::Viewport;
}
void EditorUI::Dockspace() {
    const auto dock=ImHashStr("MinvexMainDockspace");
    auto* root=ImGui::DockBuilderGetNode(dock);
    const bool build=resetLayout_ || !root || (firstLayout_ && OriginalLayout(root));
    ImGui::DockSpaceOverViewport(dock,ImGui::GetMainViewport());
    if (build) {
        const auto size=ImGui::GetMainViewport()->WorkSize;
        ImGui::DockBuilderRemoveNode(dock);
        ImGui::DockBuilderAddNode(dock,ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dock,size);
        auto center=dock;
        const float side=std::clamp(392.f/std::max(1.f,size.x),.24f,.36f);
        auto details=ImGui::DockBuilderSplitNode(center,ImGuiDir_Right,side,nullptr,&center);
        const auto tree=ImGui::DockBuilderSplitNode(details,ImGuiDir_Up,.34f,nullptr,&details);
        const auto bottom=ImGui::DockBuilderSplitNode(center,ImGuiDir_Down,.26f,nullptr,&center);
        for (int i=0;i<static_cast<int>(Panel::Count);++i) {
            const auto& info=Info(static_cast<Panel>(i));
            const auto slot=info.Anchor==Panel::Inspector ? details : info.Anchor==Panel::Assets ? bottom :
                info.Anchor==Panel::Hierarchy ? tree : center;
            ImGui::DockBuilderDockWindow(info.Title,slot);
        }
        ImGui::DockBuilderFinish(dock);
    } else if (firstLayout_) {
        for (int i=0;i<static_cast<int>(Panel::Count);++i) {
            const auto& info=Info(static_cast<Panel>(i));
            if (!ImGui::FindWindowSettingsByID(ImHashStr(info.Title))) {
                const auto anchor=DockId(Info(info.Anchor).Title);
                if (anchor) {ImGui::DockBuilderDockWindow(info.Title,anchor);}
            }
        }
    }
    resetLayout_=firstLayout_=false;
}

bool EditorUI::InputBlocked() const {
    return pending_!=Action::None || dialog_!=Dialog::None || HasPendingUi() || HasImportPreview() ||
        deleteObject_ || chooseTemplate_ || (ImGui::GetCurrentContext() &&
            ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopupId|ImGuiPopupFlags_AnyPopupLevel));
}
bool EditorUI::AllowShortcuts() const {
    const auto& io=ImGui::GetIO();
    return !io.AppFocusLost && !io.WantTextInput && !uiNumberFocus_ && !io.KeyAlt &&
        !Document.IsEditing() && !ImGui::IsAnyItemActive() && !ImGui::GetDragDropPayload() &&
        !pressedAsset_ && pressedFile_.empty() && error_.empty() && !InputBlocked();
}
void EditorUI::Menu() {
    const auto& io=ImGui::GetIO();
    const bool ctrl=io.KeyCtrl || io.KeySuper;
    if (ctrl && AllowShortcuts()) {
        const bool uiTarget=UiHasFocus();
        if (ImGui::IsKeyPressed(ImGuiKey_Z,false)) {if (uiTarget) {UiUndo(io.KeyShift);}else {SceneHistory(io.KeyShift);}}
        if (ImGui::IsKeyPressed(ImGuiKey_Y,false)) {if (uiTarget) {UiUndo(true);}else {SceneHistory(true);}}
        if (ImGui::IsKeyPressed(ImGuiKey_S,false)) {
            if (uiTarget) {SaveUi(detail::PathFromUtf8(uiPath_));}
            else if (io.KeyShift || Document.Path().empty()) {FileDialog(Dialog::Save);}
            else {Save(Document.Path());}
        }
        if (ImGui::IsKeyPressed(ImGuiKey_O,false)) {FileDialog(io.KeyShift ? Dialog::Open:Dialog::QuickOpen);}
        if (ImGui::IsKeyPressed(ImGuiKey_N,false)) {RequestNew();}
        if (ImGui::IsKeyPressed(ImGuiKey_Space,false)) {TogglePanel(Panel::Assets);}
    }
    if (!ImGui::BeginMainMenuBar()) {return;}
    const auto p=ImGui::GetCursorScreenPos();
    DrawIcon(Icon::Brand,{p.x+16,p.y+ImGui::GetFrameHeight()*.5f},Sky,21);
    ImGui::Dummy({27,ImGui::GetFrameHeight()});
    if (io.DisplaySize.x>560) {ImGui::TextUnformatted("Minvex");ImGui::Separator();}
    if (ImGui::BeginMenu("File")) {
        if (MenuItem(Icon::NewFile,"New Scene","Ctrl+N")) {RequestNew();}
        if (MenuItem(Icon::Folder,"New Project...",nullptr,false,true,Amber)) {chooseTemplate_=true;}
        ImGui::Separator();
        if (MenuItem(Icon::Cube,"Open Model...","Ctrl+O")) {FileDialog(Dialog::QuickOpen);}
        if (MenuItem(Icon::Folder,"Open Scene...","Ctrl+Shift+O",false,true,Amber)) {FileDialog(Dialog::Open);}
        if (ImGui::BeginMenu("Recent Files",!preferences_.Recent.empty())) {
            std::optional<RecentFile> open;
            for (const auto& entry:preferences_.Recent) {
                if (MenuItem(entry.Kind==RecentKind::Model ? Icon::Cube : Icon::Layers,Text(entry.Path).c_str())) {open=entry;}
            }
            ImGui::EndMenu();
            if (open) {if (open->Kind==RecentKind::Model) {RequestQuickOpen(open->Path);}else {RequestOpen(open->Path);}}
        }
        ExampleMenu();
        if (MenuItem(Icon::Import,"Import Assets...")) {FileDialog(Dialog::Import);}
        ImGui::Separator();
        if (MenuItem(Icon::Save,"Save Scene","Ctrl+S")) {if (Document.Path().empty()) {FileDialog(Dialog::Save);}else {Save(Document.Path());}}
        if (MenuItem(Icon::Save,"Save Scene As...","Ctrl+Shift+S")) {FileDialog(Dialog::Save);}
        ImGui::Separator();
        if (MenuItem(Icon::Close,"Quit",nullptr,false,true,Muted)) {RequestQuit();}
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Edit")) {
        if (MenuItem(Icon::Undo,"Undo","Ctrl+Z",false,Document.CanUndo())) {SceneHistory();}
        if (MenuItem(Icon::Redo,"Redo","Ctrl+Y / Ctrl+Shift+Z",false,Document.CanRedo())) {SceneHistory(true);}
        if (MenuItem(Icon::Trash,"Clear Undo History",nullptr,false,Document.CanUndo() || Document.CanRedo(),Rose)) {Report(Document.ClearUndoHistory());}
        ImGui::Separator();
        const auto history=Viewport.Ui.History().Value();
        if (MenuItem(Icon::Undo,"Undo UI",nullptr,false,history.CanUndo||history.Editing)) {UiUndo();}
        if (MenuItem(Icon::Redo,"Redo UI",nullptr,false,history.CanRedo)) {UiUndo(true);}
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Window")) {
        for (auto panel:{Panel::Viewport,Panel::Hierarchy,Panel::Inspector,Panel::Assets,Panel::AssetInspector,Panel::Console}) {PanelMenuItem(panel);}
        ImGui::Separator();
        for (auto panel:{Panel::Terrain,Panel::Particles,Panel::Designer,Panel::Animation,Panel::Bones,Panel::Measure}) {PanelMenuItem(panel);}
#if MINVEX_EDITOR_PHYSICS
        PanelMenuItem(Panel::Physics);
#endif
#if MINVEX_EDITOR_PLUGINS
        PanelMenuItem(Panel::Plugins);
#endif
        ImGui::Separator();
        PanelMenuItem(Panel::Quality);
        PanelMenuItem(Panel::Performance);
        if (MenuItem(Icon::Home,"Welcome")) {
            if (Document.GetScene().Size() || !Document.Assets().empty() || !Viewport.Ui.Empty() || uiDesigner_) {chooseTemplate_=true;}
            else {welcome_=true; ShowPanel(Panel::Viewport);}
        }
        if (MenuItem(Icon::Reload,"Reset layout")) {ResetLayout();}
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Debug")) {
        PanelMenuItem(Panel::RenderDebug);
        PanelMenuItem(Panel::AnimationDebug);
        if (MenuItem(Icon::Reload,"Reset debug display")) {
            Report(Viewport.SetDebugOptions({}));
            editorDebugDraw_.Clear();
            Report(Viewport.SetDebugDraw(editorDebugDraw_));
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Help")) {
        if (MenuItem(Icon::Help,"Documentation")) {Report(NativeFiles::OpenPath(documentationPath_));}
        ImGui::SeparatorText("Viewport shortcuts");
        ImGui::TextUnformatted("W / E / R     Move, rotate, scale\nF                 Frame selection\nShift+F        Frame all\nRight drag    Orbit\nMiddle drag  Pan\nWheel          Zoom\nEsc              Cancel");
        ImGui::EndMenu();
    }
    if (io.DisplaySize.x>600) {
        auto name=Document.Path().empty() ? std::string("Untitled") : Text(Document.Path().filename());
        if (name.ends_with(".mvxscene.json")) {name.resize(name.size()-14);}
        const float width=std::min(io.DisplaySize.x*.32f,ImGui::CalcTextSize(name.c_str()).x+2);
        ImGui::SetCursorPosX(io.DisplaySize.x-width-40);
        DrawIcon(Icon::Layers,{ImGui::GetCursorScreenPos().x+9,p.y+ImGui::GetFrameHeight()*.5f},Sky,17);
        ImGui::Dummy({18,ImGui::GetFrameHeight()});
        ClippedText(name.c_str(),width);
    }
    ImGui::EndMainMenuBar();
}
void EditorUI::AddMenu() {
    const auto selection=Document.Selection();
    if (MenuItem(Icon::Cube,"Empty Object")) {Report(Document.CreateObject());}
    if (MenuItem(Icon::Plus,"Child Object",nullptr,false,selection!=NoObject)) {Report(Document.CreateObject("Object",selection));}
    if (ImGui::BeginMenu("Human")) {
        if (MenuItem(Icon::Person,"Male")) {Report(Document.CreateHuman(HumanPreset::Male));}
        if (MenuItem(Icon::Person,"Female")) {Report(Document.CreateHuman(HumanPreset::Female));}
        ImGui::EndMenu();
    }
    ImGui::Separator();
    if (MenuItem(Icon::Import,"Import Assets...")) {FileDialog(Dialog::Import);}
    if (MenuItem(Icon::Terrain,"Create Terrain...",nullptr,false,true,Aqua)) {ShowPanel(Panel::Terrain);}
    if (MenuItem(Icon::Particles,"Create Particles...",nullptr,false,true,Iris)) {ShowParticleEditor();}
}
void EditorUI::Toolbar() {
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{8,7});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{4,5});
    if (BeginBar("##Tools",ImGuiDir_Up,6,IM_COL32(39,47,58,255))) {
        const float width=ImGui::GetWindowWidth();
        const bool labels=width>=1020;
        if (Button(Icon::Save,nullptr,"Save scene  (Ctrl+S)",Tone::Quiet,Sky)) {
            if (Document.Path().empty()) {FileDialog(Dialog::Save);}else {Save(Document.Path());}
        }
        ImGui::SameLine();
        if (Button(Icon::Folder,nullptr,"Open model or scene",Tone::Quiet,Amber,0,true)) {ImGui::OpenPopup("open");}
        if (ImGui::BeginPopup("open")) {
            if (MenuItem(Icon::Cube,"Open Model...","Ctrl+O")) {FileDialog(Dialog::QuickOpen);}
            if (MenuItem(Icon::Layers,"Open Scene...","Ctrl+Shift+O")) {FileDialog(Dialog::Open);}
            ImGui::EndPopup();
        }
        Divider();
        ImGui::BeginDisabled(!Document.CanUndo());
        if (Button(Icon::Undo,nullptr,"Undo scene edit  (Ctrl+Z)",Tone::Quiet)) {SceneHistory();}
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!Document.CanRedo());
        if (Button(Icon::Redo,nullptr,"Redo scene edit  (Ctrl+Y)",Tone::Quiet)) {SceneHistory(true);}
        ImGui::EndDisabled();
        Divider();
        ImGui::BeginDisabled(Document.IsEditing());
        if (Button(Icon::Plus,width>=520 ? "Add":nullptr,"Add to scene",Tone::Primary,0,0,true)) {ImGui::OpenPopup("add");}
        if (ImGui::BeginPopup("add")) {AddMenu();ImGui::EndPopup();}
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (Button(Icon::Import,width>=640 ? "Import":nullptr,"Import into the asset library",Tone::Quiet,Sky)) {FileDialog(Dialog::Import);}
        if (width>=620) {
            Divider();
            const auto tool=[&](Panel panel,const char* label) {
                const auto& info=Info(panel);
                if (Button(info.Symbol,labels ? label:nullptr,info.Title,
                    Visible(info.Title) ? Tone::Selected:Tone::Quiet,info.Color)) {ShowPanel(panel);}
            };
            tool(Panel::Inspector,"Details");
            ImGui::SameLine();tool(Panel::Terrain,"Terrain");
            ImGui::SameLine();tool(Panel::Particles,"Particles");
            ImGui::SameLine();tool(Panel::Animation,"Animation");
            ImGui::SameLine();tool(Panel::Designer,"UI");
            const float remaining=labels ? 235.f : 82.f;
            ImGui::SameLine(std::max(ImGui::GetCursorPosX(),width-remaining));
            tool(Panel::Quality,"Quality");
            ImGui::SameLine();tool(Panel::Performance,"Performance");
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

void EditorUI::StatusBar() {
    if (BeginBar("##Status",ImGuiDir_Down,3,IM_COL32(22,28,36,255))) {
        const float width=ImGui::GetWindowWidth();
        const bool compact=width<650;
        if (Button(Icon::Folder,compact ? nullptr:"Assets","Toggle Asset Browser  (Ctrl+Space)",
                   Visible("Asset Browser") ? Tone::Selected:Tone::Quiet,Amber)) {TogglePanel(Panel::Assets);}
        ImGui::SameLine();
        if (Button(Icon::Console,compact ? nullptr:"Console","Toggle Console",
                   Visible("Console") ? Tone::Selected:Tone::Quiet,Aqua)) {TogglePanel(Panel::Console);}
        if (width>510) {
            Divider();
            const float end=width-(width>=900 ? 390.f : 155.f);
            ClippedText(status_.c_str(),end-ImGui::GetCursorPosX(),Muted);
        }
        if (width>=900) {
            ImGui::SameLine(width-360);
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%zu objects    %zu assets    %zu draws",Document.GetScene().Size(),Document.Assets().size(),Viewport.Stats().LastDrawCalls);
        }
        if (width>=310) {
            const bool uiDirty=Viewport.Ui.History().Value().Dirty;
            const bool dirty=Document.IsDirty();
#if MINVEX_EDITOR_PLUGINS
            const bool pluginDirty=pluginDraft_.HasUnsavedFiles();
#else
            constexpr bool pluginDirty=false;
#endif
            const bool unsaved=dirty || uiDirty || pluginDirty;
            ImGui::SameLine(width-142);
            if (Button(unsaved ? Icon::Save : Icon::Check,
                dirty && uiDirty ? "Scene + UI" : dirty ? "Unsaved" : uiDirty ? "Unsaved UI" : pluginDirty ? "Unsaved JSON" : "All saved",
                dirty ? "Save scene" : uiDirty ? "Open UI Designer to save UI" : pluginDirty ? "Open Plugins to save JSON" : "No unsaved changes",
                Tone::Quiet,unsaved ? Amber : Aqua,132)) {
                if (dirty) {if (Document.Path().empty()) {FileDialog(Dialog::Save);}else {Save(Document.Path());}}
                else if (uiDirty) {ShowPanel(Panel::Designer);}
#if MINVEX_EDITOR_PLUGINS
                else if (pluginDirty) {ShowPanel(Panel::Plugins);}
#endif
            }
        }
    }
    ImGui::End();
}

void EditorUI::SelectTransformTool(int tool) {
    transformTool_=tool;
    terrainTool_=0;
    surfacePick_=false;
}
void EditorUI::ViewportToolbar() {
    const float w=ImGui::GetContentRegionAvail().x;
    const bool full=w>=800;
    const auto& camera=Document.GetScene().MainCamera;
    const char* projection=camera.Projection==CameraProjection::Perspective ? "Perspective" : "Orthographic";
    ImGui::BeginDisabled(Document.IsEditing());
    if (Button(Icon::Camera,full ? projection:nullptr,"Camera view",Tone::Normal,Sky,0,true)) {ImGui::OpenPopup("views");}
    if (ImGui::BeginPopup("views")) {
        constexpr std::pair<const char*, CameraView> views[]{
            {"Perspective", CameraView::Perspective}, {"Front", CameraView::Front}, {"Back", CameraView::Back},
            {"Left", CameraView::Left}, {"Right", CameraView::Right}, {"Top", CameraView::Top}, {"Bottom", CameraView::Bottom}
        };
        for (const auto& [label,view]:views) {
            if (ImGui::MenuItem(label)) {
                try {Report(Document.SetCamera(MakeCameraView(camera,view)));}
                catch (const std::exception& e) {ShowError({ErrorCode::InvalidArgument,e.what(),"Check the viewport camera settings.",{}});}
            }
        }
        ImGui::EndPopup();
    }
    auto debug=Viewport.Debug();
    ImGui::SameLine();
    const char* mode=DebugViewName(debug.View);
    if (Button(Icon::Sun,full && ImGui::CalcTextSize(mode).x<95 ? mode:nullptr,"View mode",Tone::Normal,Amber,0,true)) {ImGui::OpenPopup("shading");}
    if (ImGui::BeginPopup("shading")) {
        for (const auto v:{DebugView::Lit,DebugView::Unlit,DebugView::Wireframe,DebugView::Normal,DebugView::UV,DebugView::Depth}) {
            if (ImGui::MenuItem(DebugViewName(v),nullptr,debug.View==v)) {debug.View=v;Report(Viewport.SetDebugOptions(debug));}
        }
        ImGui::Separator();
        if (MenuItem(Icon::Tune,"Render Debugger...")) {ShowPanel(Panel::RenderDebug);}
        ImGui::EndPopup();
    }
    Divider();
    constexpr Icon tools[]{Icon::Move,Icon::Rotate,Icon::Scale};
    constexpr const char* hints[]{"Move  (W)","Rotate  (E)","Scale  (R)"};
    for (int i=0;i<3;++i) {
        if (i) {ImGui::SameLine(0,2);}
        const bool active=transformTool_==i && !surfacePick_ && !(terrainPanel_ && terrainTool_);
        if (Button(tools[i],nullptr,hints[i],active ? Tone::Selected:Tone::Quiet,active ? Sky:0)) {SelectTransformTool(i);}
    }
    const bool local=transformTool_==2 || !worldTransformTool_;
    ImGui::SameLine();
    ImGui::BeginDisabled(transformTool_==2);
    if (Button(local ? Icon::Cube:Icon::Globe,full ? (local ? "Local":"World"):nullptr,
        "Toggle local / world axes. Scale always uses local axes.",Tone::Quiet)) {worldTransformTool_=!worldTransformTool_;}
    ImGui::EndDisabled();
    if (w<500) {ImGui::NewLine();} else {Divider();}
    if (Button(Icon::Grid,nullptr,"Show grid and axes",grid_ ? Tone::Selected:Tone::Quiet)) {grid_=!grid_;}
    ImGui::SameLine(0,3);
    if (Button(Icon::Magnet,nullptr,"Toggle transform snapping",snap_ ? Tone::Selected:Tone::Quiet)) {snap_=!snap_;}
    ImGui::SameLine(0,2);
    char step[24];
    std::snprintf(step,sizeof(step),transformTool_==1 ? "%g deg" : "%g",snapSteps_[transformTool_]);
    if (ImGui::SmallButton(step)) {ImGui::OpenPopup("increments");}
    ImGui::SetItemTooltip("Choose snap increment");
    if (ImGui::BeginPopup("increments")) {
        ImGui::SeparatorText(transformTool_==0 ? "Move step" : transformTool_==1 ? "Rotation in degrees" : "Scale step");
        constexpr float steps[3][5]{{.01f,.1f,.5f,1,10},{1,5,15,30,45},{.01f,.05f,.1f,.25f,.5f}};
        for (float value:steps[transformTool_]) {
            std::snprintf(step,sizeof(step),"%g",value);
            if (ImGui::MenuItem(step,nullptr,snapSteps_[transformTool_]==value)) {snapSteps_[transformTool_]=value;snap_=true;}
        }
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    if (Button(Icon::Measure,nullptr,"Measure between two surface points  (Esc to exit)",surfacePick_ ? Tone::Selected:Tone::Quiet,Amber)) {
        surfacePick_=!surfacePick_;
        if (surfacePick_) {terrainTool_=0;ShowPanel(Panel::Measure);}
    }
    if (w>=500) {ImGui::SameLine(0,8);} else {ImGui::SameLine();}
    ImGui::BeginDisabled(!Document.Selection());
    if (Button(Icon::Focus,nullptr,"Frame selection  (F)",Tone::Quiet)) {FrameScene();}
    ImGui::EndDisabled();
    ImGui::SameLine(0,2);
    if (Button(Icon::FrameAll,nullptr,"Frame all  (Shift+F)",Tone::Quiet)) {FrameScene(false);}
    ImGui::EndDisabled();
    if (w>=550) {
        ImGui::SameLine(w-19);
        if (Button(Icon::Help,nullptr,"Viewport controls",Tone::Quiet,Muted)) {ImGui::OpenPopup("controls");}
        if (ImGui::BeginPopup("controls")) {
            ImGui::TextUnformatted("Left click    Select or drag gizmo\nRight drag   Orbit\nMiddle drag  Pan\nWheel          Zoom\nEsc              Cancel");
            ImGui::EndPopup();
        }
    }
}

void EditorUI::Welcome() {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{22,20});
    if (ImGui::BeginChild("##start",{0,0},ImGuiChildFlags_AlwaysUseWindowPadding)) {
        const float width=ImGui::GetContentRegionAvail().x;
        const auto a=ImGui::GetCursorScreenPos();
        auto* d=ImGui::GetWindowDrawList();
        if (width>=650) {
            DrawIcon(Icon::Brand,{a.x+21,a.y+18},Sky,35);
            ImGui::PushFont(nullptr,30);
            d->AddText({a.x+47,a.y},IM_COL32_WHITE,"Minvex");
            ImGui::PopFont();
            ImGui::Dummy({155,36});
            ImGui::SameLine();
        }
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{8,10});
        const bool row=width>=470;
        const float buttonWidth=row ? std::floor((ImGui::GetContentRegionAvail().x-2*ImGui::GetStyle().ItemSpacing.x)/3):width;
        if (Button(Icon::Cube,"Open Model","Open GLB, glTF, OBJ or FBX  (Ctrl+O)",Tone::Primary,0,buttonWidth)) {FileDialog(Dialog::QuickOpen);}
        if (row) {ImGui::SameLine();}
        if (Button(Icon::Folder,"Open Scene","Open a saved scene  (Ctrl+Shift+O)",Tone::Normal,Amber,buttonWidth)) {FileDialog(Dialog::Open);}
        if (row) {ImGui::SameLine();}
        if (Button(Icon::Plus,"New Project","Choose a template or an empty workspace",Tone::Normal,Aqua,buttonWidth)) {chooseTemplate_=true;}
        ImGui::PopStyleVar();
        ImGui::Spacing();
        TemplateGrid(false);
        ImGui::Spacing();
        const bool columns=width>=640;
        if (ImGui::BeginTable("start-columns",columns ? 2:1)) {
            if (columns) {
                ImGui::TableSetupColumn("Recent",ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("Resources",ImGuiTableColumnFlags_WidthFixed,220);
            }
            ImGui::TableNextColumn();
            ImGui::SeparatorText("Recent files");
            if (preferences_.Recent.empty()) {ImGui::TextDisabled("Models and saved scenes will appear here.");}
            std::optional<RecentFile> open;
            for (size_t i=0;i<preferences_.Recent.size();++i) {
                const auto& entry=preferences_.Recent[i];
                std::error_code ec;
                const bool exists=std::filesystem::is_regular_file(entry.Path,ec);
                ImGui::PushID(static_cast<int>(i));
                ImGui::BeginDisabled(!exists);
                if (Button(entry.Kind==RecentKind::Model ? Icon::Cube:Icon::Layers,Text(entry.Path.filename()).c_str(),
                    Text(entry.Path).c_str(),Tone::Quiet,exists ? Sky:Rose,ImGui::GetContentRegionAvail().x)) {open=entry;}
                ImGui::EndDisabled();
                ImGui::PopID();
            }
            if (open) {if (open->Kind==RecentKind::Model) {RequestQuickOpen(open->Path);}else {RequestOpen(open->Path);}}
            if (!preferences_.Recent.empty() && Button(Icon::Close,"Clear recent","Remove recent entries from this list",Tone::Quiet,Muted)) {
                preferences_.Recent.clear();PersistPreferences();
            }
            ImGui::TableNextColumn();
            ImGui::SeparatorText("Resources");
            if (Button(Icon::NewFile,"New Scene","Start an empty scene  (Ctrl+N)",Tone::Quiet,Sky)) {RequestNew();}
            if (Button(Icon::Help,"Documentation","Read Minvex documentation",Tone::Quiet,Aqua)) {Report(NativeFiles::OpenPath(documentationPath_));}
            ImGui::EndTable();
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
}
} // namespace lv::editor
