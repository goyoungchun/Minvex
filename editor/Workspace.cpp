#include "EditorUI.h"
#include "EditorWidgets.h"
#include "core/Utf8Path.h"

#include <imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>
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
        ImGui::TextUnformatted("Q                 Select without a gizmo\nW / E / R     Move, rotate, scale\nG                 Grid and axes\nF                 Frame selection\nShift+F        Frame all\nRight drag    Orbit\nMiddle drag  Pan\nWheel          Zoom\nEsc              Cancel");
        ImGui::SeparatorText("Workspace");
        ImGui::TextUnformatted("Ctrl+K           Find a panel\nCtrl+Space    Toggle assets\nF2                 Rename selection");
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
void EditorUI::PanelFinder() {
    const auto& io=ImGui::GetIO();
    const bool shortcut=(io.KeyCtrl || io.KeySuper) && ImGui::IsKeyPressed(ImGuiKey_K,false) &&
        !io.WantTextInput && !uiNumberFocus_ && !ImGui::IsAnyItemActive() &&
        !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopupId);
    const char* label=ImGui::GetContentRegionAvail().x>=ButtonWidth("Find panel    Ctrl+K") ? "Find panel    Ctrl+K":nullptr;
    if (Button(Icon::Search,label,"Find and focus a panel  (Ctrl+K)",Tone::Normal,Muted) || shortcut) {
        panelQuery_.clear();
        panelResult_=0;
        ImGui::OpenPopup("##find-panel");
    }
    if (!ImGui::IsPopupOpen("##find-panel")) {return;}
    const auto& vp=*ImGui::GetMainViewport();
    ImGui::SetNextWindowPos({vp.GetCenter().x,vp.WorkPos.y+8},ImGuiCond_Always,{.5f,0});
    ImGui::SetNextWindowSize({std::min(440.f,vp.WorkSize.x*.94f),0});
    if (!ImGui::BeginPopup("##find-panel",ImGuiWindowFlags_NoMove)) {return;}
    if (ImGui::IsWindowAppearing()) {ImGui::SetKeyboardFocusHere();}
    ImGui::SetNextItemWidth(-1);
    const bool enter=ImGui::InputTextWithHint("##panel","Find a panel...",&panelQuery_,ImGuiInputTextFlags_EnterReturnsTrue);
    const bool changed=ImGui::IsItemEdited();
    std::array<Panel,static_cast<size_t>(Panel::Count)> results{};
    int count=0;
    for (int i=0;i<static_cast<int>(Panel::Count);++i) {
        const auto panel=static_cast<Panel>(i);
        if (panelQuery_.empty() || ImStristr(Info(panel).Title,nullptr,panelQuery_.c_str(),nullptr)) {results[count++]=panel;}
    }
    const bool up=ImGui::IsKeyPressed(ImGuiKey_UpArrow),down=ImGui::IsKeyPressed(ImGuiKey_DownArrow);
    if (changed || panelResult_>=count) {panelResult_=0;}
    if (count && (up || down)) {panelResult_=(panelResult_+count+(down ? 1 : -1))%count;}
    ImGui::TextDisabled("Up / Down to select     Enter to open     Esc to close");
    ImGui::Separator();
    Panel open=Panel::Count;
    const auto rows=std::clamp(count,2,9);
    const float height=std::clamp(rows*ImGui::GetFrameHeightWithSpacing(),1.f,std::max(1.f,vp.WorkSize.y-110));
    ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign,{0,.5f});
    if (ImGui::BeginChild("##results",{0,height})) {
        if (!count) {EmptyState(Icon::Search,"No matching panel","Try a different panel name.");}
        for (int i=0;i<count;++i) {
            const auto& info=Info(results[i]);
            const auto a=ImGui::GetCursorScreenPos();
            const float h=ImGui::GetFrameHeight();
            if (ImGui::Selectable((std::string("       ")+info.Title).c_str(),i==panelResult_,ImGuiSelectableFlags_NoAutoClosePopups,{0,h}) ||
                (enter && i==panelResult_)) {open=results[i];}
            if (i==panelResult_ && (changed || up || down || ImGui::IsWindowAppearing())) {ImGui::SetScrollHereY(.5f);}
            DrawIcon(info.Symbol,{a.x+14,a.y+h*.5f},info.Color,16);
            if (Visible(info.Title)) {DrawIcon(Icon::Check,{ImGui::GetItemRectMax().x-14,a.y+h*.5f},Aqua,14);}
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    if (open!=Panel::Count) {ShowPanel(open);ImGui::CloseCurrentPopup();}
    if (ImGui::IsKeyPressed(ImGuiKey_Escape,false)) {ImGui::CloseCurrentPopup();}
    ImGui::EndPopup();
}

void EditorUI::Toolbar() {
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{8,7});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{4,5});
    if (BeginBar("##Tools",ImGuiDir_Up,6,IM_COL32(36,43,53,255))) {
        const auto width=ImGui::GetContentRegionAvail().x;
        const float end=ImGui::GetCursorPosX()+width;
        if (Button(Icon::Save,nullptr,"Save scene  (Ctrl+S)",Tone::Quiet,Sky)) {
            if (Document.Path().empty()) {FileDialog(Dialog::Save);}else {Save(Document.Path());}
        }
        ImGui::SameLine();
        if (Button(Icon::Folder,nullptr,"Open model or scene",Tone::Quiet,Amber,0,true)) {ImGui::OpenPopup("open");}
        if (BeginButtonPopup("open",270)) {
            if (MenuItem(Icon::Cube,"Open Model...","Ctrl+O")) {FileDialog(Dialog::QuickOpen);}
            if (MenuItem(Icon::Layers,"Open Scene...","Ctrl+Shift+O")) {FileDialog(Dialog::Open);}
            ImGui::EndPopup();
        }
        if (width>=375) {
            Divider();
            ImGui::BeginDisabled(!Document.CanUndo());
            if (Button(Icon::Undo,nullptr,"Undo scene edit  (Ctrl+Z)",Tone::Quiet)) {SceneHistory();}
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::BeginDisabled(!Document.CanRedo());
            if (Button(Icon::Redo,nullptr,"Redo scene edit  (Ctrl+Y)",Tone::Quiet)) {SceneHistory(true);}
            ImGui::EndDisabled();
        }
        if (width>=200) {
            Divider();
            ImGui::BeginDisabled(Document.IsEditing());
            if (Button(Icon::Plus,width>=440 ? "Add":nullptr,"Add to scene",Tone::Primary,0,0,true)) {ImGui::OpenPopup("add");}
            if (BeginButtonPopup("add",238)) {AddMenu();ImGui::EndPopup();}
            ImGui::EndDisabled();
            if (width>=300) {
                ImGui::SameLine();
                if (Button(Icon::Import,width>=540 ? "Import":nullptr,"Import into the asset library",Tone::Quiet,Sky)) {FileDialog(Dialog::Import);}
            }
        }
        struct Shortcut {Panel Target; const char* Label;};
        constexpr Shortcut tools[]{{Panel::Inspector,"Inspector"},{Panel::Terrain,"Terrain"},{Panel::Particles,"Particles"},
            {Panel::Animation,"Animation"},{Panel::Designer,"UI Designer"},{Panel::Quality,"Quality"},{Panel::Performance,"Performance"}};
        const float room=end-(ImGui::GetItemRectMax().x-ImGui::GetWindowPos().x);
        float labeledWidth=0;
        for (const auto& tool:tools) {labeledWidth+=ButtonWidth(tool.Label)+4;}
        const auto iconWidth=std::size(tools)*(ButtonWidth()+4.f);
        const auto finder=ButtonWidth("Find panel    Ctrl+K");
        const bool labels=room>=labeledWidth+finder+52;
        const bool icons=room>=iconWidth+ButtonWidth()+52;
        if (icons) {
            for (const auto& tool:tools) {
                if (tool.Target==Panel::Inspector || tool.Target==Panel::Quality) {Divider();}else {ImGui::SameLine();}
                const auto& info=Info(tool.Target);
                if (Button(info.Symbol,labels ? tool.Label:nullptr,info.Title,Visible(info.Title) ? Tone::Selected:Tone::Quiet,info.Color)) {
                    ShowPanel(tool.Target);
                }
            }
        }
        const auto left=ImGui::GetItemRectMax().x-ImGui::GetWindowPos().x+6;
        ImGui::SameLine(std::max(left,end-(end-left>=finder ? finder:ButtonWidth())));
        PanelFinder();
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
    selectOnly_=tool<0;
    if (!selectOnly_) {transformTool_=tool;}
    terrainTool_=0;
    surfacePick_=false;
}

void EditorUI::ViewportToolbar() {
    const auto& camera=Document.GetScene().MainCamera;
    auto debug=Viewport.Debug();
    const char* projection=camera.Projection==CameraProjection::Perspective ? "Perspective" : "Orthographic";
    const char* mode=DebugViewName(debug.View);
    const bool local=transformTool_==2 || !worldTransformTool_;
    const char* space=local ? "Local":"World";
    const auto views=[&] {
        constexpr std::pair<const char*, CameraView> options[]{
            {"Perspective",CameraView::Perspective},{"Front",CameraView::Front},{"Back",CameraView::Back},
            {"Left",CameraView::Left},{"Right",CameraView::Right},{"Top",CameraView::Top},{"Bottom",CameraView::Bottom}
        };
        for (const auto& [label,view]:options) {
            if (ImGui::MenuItem(label)) {
                try {Report(Document.SetCamera(MakeCameraView(camera,view)));}
                catch (const std::exception& e) {ShowError({ErrorCode::InvalidArgument,e.what(),"Check the viewport camera settings.",{}});}
            }
        }
    };
    const auto shading=[&] {
        for (const auto v:{DebugView::Lit,DebugView::Unlit,DebugView::Wireframe,DebugView::Normal,DebugView::UV,DebugView::Depth}) {
            if (ImGui::MenuItem(DebugViewName(v),nullptr,debug.View==v)) {debug.View=v;Report(Viewport.SetDebugOptions(debug));}
        }
        ImGui::Separator();
        if (MenuItem(Icon::Tune,"Render Debugger...")) {ShowPanel(Panel::RenderDebug);}
    };
    const auto increments=[&] {
        ImGui::SeparatorText(transformTool_==0 ? "Move step" : transformTool_==1 ? "Rotation in degrees" : "Scale step");
        constexpr float steps[3][5]{{.01f,.1f,.5f,1,10},{1,5,15,30,45},{.01f,.05f,.1f,.25f,.5f}};
        for (float value:steps[transformTool_]) {
            char step[24];
            std::snprintf(step,sizeof(step),"%g",value);
            if (ImGui::MenuItem(step,nullptr,snapSteps_[transformTool_]==value)) {snapSteps_[transformTool_]=value;snap_=true;}
        }
    };
    const auto measure=[&] {
        surfacePick_=!surfacePick_;
        if (surfacePick_) {terrainTool_=0;ShowPanel(Panel::Measure);}
    };
    const auto show=[&] {
        ImGui::SeparatorText("Overlays");
        if (ImGui::Checkbox("Grid and axes  (G)",&grid_)) {gridChosen_=true;}
        ImGui::Checkbox("Viewport statistics",&showStats_);
        bool changed=ImGui::Checkbox("Bounding boxes",&debug.ShowBounds);
        changed=ImGui::Checkbox("Skeleton",&debug.ShowSkeleton) || changed;
        if (changed) {Report(Viewport.SetDebugOptions(debug));}
        ImGui::Separator();
        if (MenuItem(Icon::Focus,"Frame selection","F",false,Document.Selection()!=NoObject)) {FrameScene();}
        if (MenuItem(Icon::FrameAll,"Frame all","Shift+F")) {FrameScene(false);}
        if (ImGui::BeginMenu("Controls")) {
            ImGui::TextUnformatted("Left click    Select or drag gizmo\nRight drag   Orbit\nMiddle drag  Pan\nWheel          Zoom\nEsc              Cancel");
            ImGui::EndMenu();
        }
    };

    constexpr Icon icons[]{Icon::Cursor,Icon::Move,Icon::Rotate,Icon::Scale};
    constexpr const char* labels[]{"Select","Move","Rotate","Scale"};
    constexpr const char* hints[]{"Select without a gizmo  (Q)","Move  (W)","Rotate  (E)","Scale  (R)"};
    const float start=ImGui::GetCursorPosX(),width=ImGui::GetContentRegionAvail().x;
    constexpr float gap=3;
    const float item=ButtonWidth(),menu=ButtonWidth(nullptr,true);
    const float tools=4*item+3*gap;
    const float right=3*menu+2*gap;
    const float rightLabels=ButtonWidth(projection,true)+ButtonWidth(mode,true)+ButtonWidth("Show",true)+2*gap;
    const float controls=3*item+5*gap+55;
    const bool compact=width<tools+controls+right+28;
    const bool tiny=width<tools+item+gap;
    const bool text=!compact && width>=tools+controls+rightLabels+ButtonWidth(space)-item+28;
    float labelExtra=0;
    for (auto label:labels) {labelExtra+=ButtonWidth(label)-item;}
    const bool toolNames=text && width>=tools+controls+rightLabels+ButtonWidth(space)-item+labelExtra+110;
    const bool showFrame=text && width>=tools+controls+rightLabels+ButtonWidth(space)-item+110;
    const bool transform=!surfacePick_ && !(terrainPanel_ && terrainTool_);
    ImGui::BeginDisabled(Document.IsEditing());
    if (!tiny) {
        for (int i=0;i<4;++i) {
            if (i) {ImGui::SameLine(0,gap);}
            const bool active=transform && (selectOnly_ ? i==0 : i==transformTool_+1);
            if (Button(icons[i],toolNames ? labels[i]:nullptr,hints[i],active ? Tone::Selected:Tone::Quiet,active ? Sky:Muted)) {
                SelectTransformTool(i-1);
            }
        }
    }
    if (compact) {
        if (!tiny) {ImGui::SameLine(start+width-item);}
        if (Button(Icon::More,tiny && width>=140 ? "Viewport":nullptr,"Viewport tools and display",Tone::Normal)) {ImGui::OpenPopup("options");}
        if (BeginButtonPopup("options",226)) {
            if (tiny) {
                for (int i=0;i<4;++i) {
                    if (MenuItem(icons[i],labels[i],nullptr,transform && (selectOnly_ ? i==0:i==transformTool_+1))) {SelectTransformTool(i-1);}
                }
            }
            if (ImGui::MenuItem("World axes",nullptr,!local,!selectOnly_ && transformTool_!=2)) {worldTransformTool_=!worldTransformTool_;}
            ImGui::MenuItem("Snapping",nullptr,&snap_,!selectOnly_);
            if (ImGui::BeginMenu("Snap increment",!selectOnly_)) {increments();ImGui::EndMenu();}
            if (MenuItem(Icon::Measure,"Measure",nullptr,surfacePick_,true,Amber)) {measure();}
            if (ImGui::BeginMenu("Camera")) {views();ImGui::EndMenu();}
            if (ImGui::BeginMenu("View mode")) {shading();ImGui::EndMenu();}
            show();
            ImGui::EndPopup();
        }
    } else {
        Divider();
        ImGui::BeginDisabled(selectOnly_ || !transform);
        ImGui::BeginDisabled(transformTool_==2);
        if (Button(local ? Icon::Cube:Icon::Globe,text ? space:nullptr,"Toggle local / world axes. Scale always uses local axes.",Tone::Quiet)) {
            worldTransformTool_=!worldTransformTool_;
        }
        ImGui::EndDisabled();
        ImGui::SameLine(0,gap);
        if (Button(Icon::Magnet,nullptr,"Toggle transform snapping",snap_ ? Tone::Selected:Tone::Quiet)) {snap_=!snap_;}
        ImGui::SameLine(0,gap);
        char step[24];
        std::snprintf(step,sizeof(step),transformTool_==1 ? "%g°" : "%g",snapSteps_[transformTool_]);
        if (ImGui::Button(step,{55,0})) {ImGui::OpenPopup("increments");}
        ImGui::SetItemTooltip("Choose snap increment");
        if (BeginButtonPopup("increments",190)) {increments();ImGui::EndPopup();}
        ImGui::EndDisabled();
        ImGui::SameLine(0,gap);
        if (Button(Icon::Measure,nullptr,"Measure between two surface points  (Esc to exit)",surfacePick_ ? Tone::Selected:Tone::Quiet,Amber)) {measure();}
        if (showFrame) {
            Divider();
            ImGui::BeginDisabled(!Document.Selection());
            if (Button(Icon::Focus,nullptr,"Frame selection  (F)",Tone::Quiet)) {FrameScene();}
            ImGui::EndDisabled();
            ImGui::SameLine(0,gap);
            if (Button(Icon::FrameAll,nullptr,"Frame all  (Shift+F)",Tone::Quiet)) {FrameScene(false);}
        }
        ImGui::SameLine(start+width-(text ? rightLabels:right));
        if (Button(Icon::Camera,text ? projection:nullptr,"Camera view",Tone::Normal,Sky,0,true)) {ImGui::OpenPopup("views");}
        if (BeginButtonPopup("views",176)) {views();ImGui::EndPopup();}
        ImGui::SameLine(0,gap);
        if (Button(Icon::Sun,text ? mode:nullptr,"View mode",Tone::Normal,Amber,0,true)) {ImGui::OpenPopup("shading");}
        if (BeginButtonPopup("shading")) {shading();ImGui::EndPopup();}
        ImGui::SameLine(0,gap);
        if (Button(Icon::Eye,text ? "Show":nullptr,"Overlays and viewport controls",Tone::Normal,Muted,0,true)) {ImGui::OpenPopup("show");}
        if (BeginButtonPopup("show",232)) {show();ImGui::EndPopup();}
    }
    ImGui::EndDisabled();
}

void EditorUI::Welcome() {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{18,16});
    if (ImGui::BeginChild("##start",{0,0},ImGuiChildFlags_AlwaysUseWindowPadding)) {
        const float width=ImGui::GetContentRegionAvail().x;
        const bool split=width>=825;
        const float rail=std::clamp(width*.23f,195.f,274.f);
        const auto recent=[&] {
            if (preferences_.Recent.empty()) {
                ImGui::TextWrapped("Models and scenes you open will appear here.");
                return;
            }
            std::optional<RecentFile> open;
            for (size_t i=0;i<preferences_.Recent.size();++i) {
                const auto& entry=preferences_.Recent[i];
                std::error_code ec;
                const bool exists=std::filesystem::is_regular_file(entry.Path,ec);
                const bool model=entry.Kind==RecentKind::Model;
                const auto a=ImGui::GetCursorScreenPos();
                const float w=ImGui::GetContentRegionAvail().x,h=ImGui::GetFrameHeight();
                ImGui::PushID(static_cast<int>(i));
                ImGui::BeginDisabled(!exists);
                if (ImGui::Selectable("##file",false,0,{w,h})) {open=entry;}
                DrawIcon(model ? Icon::Cube:Icon::Layers,{a.x+12,a.y+h*.5f},exists ? (model ? Sky:Aqua):Rose,16);
                const auto name=Text(entry.Path.filename());
                if (w>32) {
                    ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(),{a.x+28,a.y+ImGui::GetStyle().FramePadding.y},
                        {a.x+w,a.y+h},a.x+w,name.c_str(),nullptr,nullptr);
                }
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip|ImGuiHoveredFlags_AllowWhenDisabled)) {
                    ImGui::SetTooltip("%s%s",exists ? "":"File missing\n",Text(entry.Path).c_str());
                }
                ImGui::EndDisabled();
                ImGui::PopID();
            }
            if (open) {if (open->Kind==RecentKind::Model) {RequestQuickOpen(open->Path);}else {RequestOpen(open->Path);}}
            if (Button(Icon::Close,"Clear recent","Clear the recent list without deleting files",Tone::Quiet,Muted)) {
                preferences_.Recent.clear();PersistPreferences();
            }
        };
        const auto actions=[&] {
            if (split) {
                const auto a=ImGui::GetCursorScreenPos();
                DrawIcon(Icon::Brand,{a.x+18,a.y+19},Sky,34);
                ImGui::PushFont(nullptr,30);
                ImGui::GetWindowDrawList()->AddText({a.x+44,a.y},IM_COL32_WHITE,"Minvex");
                ImGui::PopFont();
                ImGui::Dummy({155,44});
            }
            const float w=ImGui::GetContentRegionAvail().x;
            const int columns=split || w<254 ? 1:w>=506 ? 4:2;
            const float buttonWidth=std::floor((w-(columns-1)*ImGui::GetStyle().ItemSpacing.x)/columns);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{8,8});
            if (Button(Icon::Cube,"Open Model","Open GLB, glTF, OBJ or FBX  (Ctrl+O)",Tone::Primary,0,buttonWidth)) {FileDialog(Dialog::QuickOpen);}
            if (columns>1) {ImGui::SameLine();}
            if (Button(Icon::Folder,"Open Scene","Open a saved scene  (Ctrl+Shift+O)",Tone::Normal,Amber,buttonWidth)) {FileDialog(Dialog::Open);}
            if (columns==4) {ImGui::SameLine();}
            if (Button(Icon::Plus,"New Project","Choose a template or an empty workspace",Tone::Normal,Aqua,buttonWidth)) {chooseTemplate_=true;}
            if (columns>1) {ImGui::SameLine();}
            if (Button(Icon::NewFile,"New Scene","Start an empty scene  (Ctrl+N)",Tone::Normal,Sky,buttonWidth)) {RequestNew();}
            ImGui::PopStyleVar();
            ImGui::Spacing();
        };
        if (split) {
            if (ImGui::BeginChild("##launch",{rail,0})) {
                actions();
                ImGui::SeparatorText("Recent files");
                if (ImGui::BeginChild("##recent",{0,-ImGui::GetFrameHeightWithSpacing()})) {recent();}
                ImGui::EndChild();
                if (Button(Icon::Help,"Documentation","Read Minvex documentation",Tone::Quiet,Aqua,ImGui::GetContentRegionAvail().x)) {
                    Report(NativeFiles::OpenPath(documentationPath_));
                }
            }
            ImGui::EndChild();
            ImGui::SameLine(0,20);
            if (ImGui::BeginChild("##gallery")) {TemplateGrid(false);}
            ImGui::EndChild();
        } else {
            actions();
            if (ImGui::BeginTabBar("##start-tabs")) {
                if (ImGui::BeginTabItem("Examples")) {TemplateGrid(false);ImGui::EndTabItem();}
                if (ImGui::BeginTabItem("Recent files")) {recent();ImGui::EndTabItem();}
                if (ImGui::TabItemButton("Help",ImGuiTabItemFlags_Trailing)) {Report(NativeFiles::OpenPath(documentationPath_));}
                ImGui::EndTabBar();
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
}
} // namespace lv::editor
