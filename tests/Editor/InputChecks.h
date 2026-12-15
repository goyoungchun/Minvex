#pragma once
#include "EditorUI.h"
#include "RecoveryChecks.h"
#include <imgui_internal.h>
#include <sokol_app.h>
#include <cstdio>
#include <chrono>
#include <algorithm>
#include <fstream>
#include <stdexcept>
#if defined(_WIN32)
#include <windows.h>
#include <shlobj_core.h>
#undef GetObject
#endif

namespace lv::editor {
// Driven after Draw, so every assertion observes the real widgets, document
// and history from a completed UI frame. No editor preferences or OS-wide input.
struct InputChecks {
    bool Native=false,Desktop=false,Sending=false,Complete=false,Scale=false,Recovery=false,Models=false;

    void Start(EditorUI& ui,const std::filesystem::path& model) {
        ui.RequestNew();
        auto& doc=ui.Document;
        asset=doc.ImportModel(model).Value();
        source=model;
        if (Models) {
            doc.BeginEdit().Value();
            Transform t;
            t.Scale={.018f,.018f,.018f};
            for (int i=0;i<10000;++i) {
                t.Position={float(i%100-50)*.04f,float(i/100-50)*.04f,0};
                const auto id=doc.PlaceModel(asset,t).Value();
                if (!i) anchor=id;
                if (i==5050) {
                    placed=id;
                    doc.RenameObject(placed,"ZZZ target").Value();
                }
            }
            doc.CommitEdit().Value();
            doc.Select(anchor).Value();
        } else anchor=doc.CreateObject("Keep selected").Value();
        if (Scale && !Models) {
            doc.BeginEdit().Value();
            for (int i=1;i<9999;++i) doc.CreateObject("Unit "+std::to_string(i)).Value();
            placed=doc.CreateObject("ZZZ target").Value();
            doc.CommitEdit().Value();
            doc.Select(anchor).Value();
        }
        auto folder=std::filesystem::path(MINVEX_EDITOR_TEST_OUTPUT)/(Scale?"scale":Desktop?"desktop":Native?"win32":"imgui");
        if (Models) folder=std::filesystem::path(MINVEX_EDITOR_TEST_OUTPUT)/"models";
        if (Recovery) folder=std::filesystem::path(MINVEX_EDITOR_TEST_OUTPUT)/"recovery"/
            std::to_string(Clock::now().time_since_epoch().count());
        std::filesystem::create_directories(folder);
        saved=folder/"input.mvxscene.json";
        doc.Save(saved).Value();
        doc.ClearUndoHistory().Value();
        if (Recovery) {
            recovery::ImportFailures(ui,folder);
            recovery::Equipment(ui,folder,asset);
            recovery::Fonts(ui,folder);
            return;
        }
        if (Desktop) {
            camera=doc.GetScene().MainCamera;
            log.open(folder/"actions.log");
            Check(bool(log),"Cannot open input log");
        }
        ui.SetFilePicker([this](const FilePickerRequest&) {
            ++pickers;
            return FilePickerResult::Success(std::nullopt);
        });
        ui.ShowPanel(Panel::Assets);
    }

    bool AfterDraw(EditorUI& ui) {
        if (frames++<4) {return false;}
        auto& doc=ui.Document;
        if (Recovery) {
            Check(ui.Viewport.Texture().id && !ui.Viewport.UiError && !doc.IsDirty(),"Recovered viewport was not ready");
            Complete=true;
            return true;
        }
        if (Desktop) {return ObserveDesktop(doc);}
        const auto area=ui.ViewportArea();
        ImVec2 view{area[0]+area[2]*.35f,area[1]+area[3]*.4f};
        Check(area[2]>100 && area[3]>100,"Missing viewport");
        auto& io=ImGui::GetIO();
        const auto* hierarchy=ImGui::FindWindowByName("Hierarchy");
        Check(hierarchy && hierarchy->Active,"Missing Hierarchy");
        const auto p=hierarchy->DC.CursorStartPos;
        const ImVec2 search{p.x+60,p.y+9};
        if (Scale) return ScaleFrame(ui,search,Child(hierarchy,"##tree"));
        if (mode==6) {
            const auto& tree=Child(hierarchy,"##tree");
            view=FirstObject(tree);
        }
        if (mode==7) {return FileDrop(ui,view);}
        switch (step++) {
        case 0: {
            const auto& library=Child(ImGui::FindWindowByName("Asset Browser"),"##library");
            tile={library.DC.CursorStartPos.x+40+float(attempt%2)*20,library.DC.CursorStartPos.y+22};
            Check(doc.GetScene().Size()==1 && doc.Selection()==anchor && !doc.CanUndo() && !doc.IsDirty(),"Initial state");
            camera=doc.GetScene().MainCamera;
            Move(tile);
            break;
        }
        case 1: Button(tile,true);break;
        case 2:
            Check(ImGui::IsAnyItemActive(),"Tile did not activate");
            if (mode==2 || (mode==6 && attempt%2)) {Move(view);Button(view,false);}
            else {Move({tile.x+25,tile.y});}
            break;
        case 3:
            if (mode!=2 && !(mode==6 && attempt%2)) {
                const auto* payload=ImGui::GetDragDropPayload();
                Check(payload && payload->IsDataType("MVX_ASSET"),"No asset payload");
                Move(view);
                if (mode==1) {Button(view,false);}
            }
            break;
        case 4:
            if (mode==0 || (mode==6 && !(attempt%2))) {Button(view,false);}
            if (mode==3) {Move({1,1});Button({1,1},false);}
            if (mode==4) {Key(ImGuiKey_Escape,true);}
            if (mode==5) {Focus(false);}
            break;
        case 5:
            if (mode==4) {Key(ImGuiKey_Escape,false);Button(view,false);}
            if (mode==5) {Focus(true);Button(view,false);}
            break;
        case 6:
            if (mode>=3 && mode<=5) {
                Check(doc.GetScene().Size()==1 && doc.Selection()==anchor && !doc.CanUndo() && !doc.IsDirty(),
                      "Cancelled drag mutated the scene");
                return Next(doc);
            }
            Check(doc.GetScene().Size()==2 && doc.IsDirty() && doc.CanUndo(),"Drop did not create one object");
            placed=doc.Selection();
            Check(SelectedModel(doc),"Wrong selection");
            Check(doc.GetScene().GetObject(placed).Parent==(mode==6?anchor:NoObject),"Drop parent mismatch");
            fitted=doc.GetScene().MainCamera;
            Key(ImGuiKey_Z,true);
            break;
        case 7:
            Check(!doc.CanUndo() && doc.CanRedo() && doc.GetScene().Size()==1 && !doc.IsDirty() &&
                  doc.Selection()==anchor && Same(doc,camera),"Ctrl+Z must undo placement and camera together");
            Key(ImGuiKey_Z,false);
            break;
        case 8: Key(ImGuiKey_Y,true);break;
        case 9:
            Check(doc.GetScene().Size()==2 && doc.Selection()==placed && !doc.CanRedo() && Same(doc,fitted),"Ctrl+Y redo");
            Key(ImGuiKey_Y,false);
            break;
        case 10: Key(ImGuiKey_Z,true);break;
        case 11: Check(!doc.IsDirty(),"Second undo");Key(ImGuiKey_Z,false);break;
        case 12: Key(ImGuiKey_Z,true,true);break;
        case 13:
            Check(doc.IsDirty() && doc.Selection()==placed && Same(doc,fitted),"Ctrl+Shift+Z redo");
            Key(ImGuiKey_Z,false);
            if (mode!=0) {return Next(doc);}
            break;
        case 14: Move(search);Button(search,true);break;
        case 15: Button(search,false);break;
        case 16: Check(io.WantTextInput,"Search did not capture text");Key(ImGuiKey_Z,true);break;
        case 17: Check(doc.GetScene().Size()==2,"Text undo reached scene");Key(ImGuiKey_Z,false);break;
        case 18: Key(ImGuiKey_S,true,true);break;
        case 19: Check(pickers==0 && doc.IsDirty(),"Text save reached scene");Key(ImGuiKey_S,false);break;
        case 20: Key(ImGuiKey_Escape,true);break;
        case 21: Key(ImGuiKey_Escape,false);break;
        case 22:
            Check(!io.WantTextInput,"Text focus did not release");
            ui.RequestNew();
            Key(ImGuiKey_Z,true);
            break;
        case 23:
            Check(doc.GetScene().Size()==2 && doc.IsDirty() && ImGui::IsPopupOpen("Unsaved changes"),
                  "Shortcut escaped pending confirmation");
            Key(ImGuiKey_Z,false);
            break;
        case 24: Key(ImGuiKey_S,true,true);break;
        case 25:
            Check(pickers==0 && doc.IsDirty(),"Modal save reached scene");
            Key(ImGuiKey_S,false);
            break;
        case 26: Key(ImGuiKey_Escape,true);break;
        case 27: Key(ImGuiKey_Escape,false);break;
        case 28:
            Check(!ImGui::IsPopupOpen("Unsaved changes") && doc.GetScene().Size()==2 &&
                  doc.Selection()==placed && doc.CanUndo(),"Switch cancel lost draft");
            Key(ImGuiKey_S,true,true);
            break;
        case 29: Check(pickers==1 && doc.IsDirty(),"Cancelled Save As");Key(ImGuiKey_S,false);break;
        case 30: pickers=0;return Next(doc);
        }
        return false;
    }

private:
    using Clock=std::chrono::steady_clock;
    Clock::time_point input;
    std::vector<double> searches,selections,drags;
    static ImVec2 FirstObject(const ImGuiWindow& tree) {
        // The table starts with a frozen header. Aim past the visibility toggle.
        return {tree.InnerRect.Min.x+82,tree.InnerRect.Min.y+ImGui::GetFontSize()*2+6};
    }
    bool ScaleFrame(EditorUI& ui,ImVec2 search,const ImGuiWindow& tree) {
        auto& doc=ui.Document;
        const auto elapsed=std::chrono::duration<double,std::milli>(Clock::now()-input).count();
        const auto rect=ui.ViewportArea();
        const ImVec2 center{rect[0]+rect[2]*.5f,rect[1]+rect[3]*.5f};
        const auto row=FirstObject(tree);
        auto& io=ImGui::GetIO();
        switch (step++) {
        case 0: Move(search);break;
        case 1: Button(search,true);break;
        case 2: Button(search,false);break;
        case 3: io.AddInputCharactersUTF8("ZZZ");input=Clock::now();break;
        case 4:
            Check(tree.DC.CursorMaxPos.y-tree.DC.CursorStartPos.y<60,"Search did not filter the hierarchy");
            searches.push_back(elapsed);Move(row);break;
        case 5: Button(row,true);input=Clock::now();break;
        case 6:
            Check(doc.Selection()==placed,"Filtered selection mismatch");
            selections.push_back(elapsed);Button(row,false);break;
        case 7: Move(center);break;
        case 8: Button(center,true);break;
        case 9:
            Check(doc.IsEditing(),"Gizmo did not activate");
            Move({center.x+40,center.y+20});input=Clock::now();break;
        case 10: {
            const auto position=doc.GetScene().GetObject(placed).LocalTransform.Position;
            Check(std::abs(position.X)+std::abs(position.Y)>.001f,"Gizmo did not move");
            drags.push_back(elapsed);Button({center.x+40,center.y+20},false);break;
        }
        case 11:
            doc.Undo().Value();
            Check(!doc.IsDirty() && doc.Selection()==placed,"Gizmo undo failed");
            doc.Select(anchor).Value();
            Move(search);break;
        case 12: Button(search,true);break;
        case 13: Button(search,false);break;
        case 14: io.AddKeyEvent(ImGuiKey_Escape,true);break;
        case 15: io.AddKeyEvent(ImGuiKey_Escape,false);break;
        case 16:
            Check(tree.DC.CursorMaxPos.y-tree.DC.CursorStartPos.y>100000,"Search did not clear");
            if (++attempt<32) {step=0;break;}
            for (auto* samples:{&searches,&selections,&drags}) std::sort(samples->begin(),samples->end());
            std::printf("Hierarchy 10000 x32 search p95=%.3f selection p95=%.3f gizmo p95=%.3f ms\n",
                        searches[30],selections[30],drags[30]);
            Complete=true;return true;
        }
        return false;
    }
    int frames=0,step=0,mode=0,attempt=0,pickers=0;
    ImVec2 tile;
    Camera camera,fitted;
    AssetId asset=0;
    ObjectId anchor=0,placed=0;
    std::filesystem::path saved,source;
    std::ofstream log;
    bool SelectedModel(const EditorDocument& doc) const {
        if (!placed || placed==anchor) {return false;}
        const auto& model=doc.GetScene().GetObject(placed).Model;
        return model && model->Id==asset;
    }
    // With no arguments the test window receives ordinary OS events only.
    // Observe ten drop / undo pairs without supplying input or resetting history.
    bool ObserveDesktop(const EditorDocument& doc) {
        if (doc.IsEditing()) {return false;}
        const auto& scene=doc.GetScene();
        if (scene.Size()==(placed?2u:1u)) {
            if (!Same(doc,placed?fitted:camera) || doc.CanUndo()!=bool(placed) || doc.IsDirty()!=bool(placed)) {
                log<<frames<<" unexpected edit after pairs="<<attempt<<std::endl;
                throw std::runtime_error("Extra edit during desktop check");
            }
            return false;
        }
        if (!placed) {
            placed=doc.Selection();
            fitted=scene.MainCamera;
            Check(scene.Size()==2 && SelectedModel(doc) &&
                  doc.CanUndo() && !doc.CanRedo() && doc.IsDirty(),"Expected one placed model");
        } else {
            Check(scene.Size()==1 && doc.Selection()==anchor && !doc.CanUndo() && doc.CanRedo() &&
                  !doc.IsDirty() && Same(doc,camera),"Undo did not restore the initial document");
            placed=NoObject;
            ++attempt;
        }
        log<<frames<<" objects="<<scene.Size()<<" selection="<<doc.Selection()<<" dirty="<<doc.IsDirty()
           <<" undo="<<doc.CanUndo()<<" redo="<<doc.CanRedo()<<" pairs="<<attempt<<std::endl;
        const auto title="Minvex Editor - desktop input check "+std::to_string(attempt)+"/10"+
            (placed?" - undo":" - drop");
        sapp_set_window_title(title.c_str());
        Complete=attempt==10;
        return Complete;
    }
    const ImGuiWindow& Child(const ImGuiWindow* parent,const char* name) const {
        for (auto* w:ImGui::GetCurrentContext()->Windows) {
            if (parent && w->Active && w->ParentWindow==parent && std::string_view(w->Name).find(name)!=std::string_view::npos) {return *w;}
        }
        throw std::runtime_error(name);
    }
    void Drop(EditorUI& ui,ImVec2 view) {
#if defined(_WIN32)
        if (Native) {
            Move(view);
            const auto bytes=(source.native().size()+2)*sizeof(wchar_t);
            const auto handle=GlobalAlloc(GHND,sizeof(DROPFILES)+bytes);
            Check(handle!=nullptr,"Cannot allocate drop message");
            auto* drop=static_cast<DROPFILES*>(GlobalLock(handle));
            if (!drop) {GlobalFree(handle);throw std::runtime_error("Cannot lock drop message");}
            drop->pFiles=sizeof(DROPFILES);drop->fWide=TRUE;
            drop->pt={LONG(view.x*sapp_dpi_scale()),LONG(view.y*sapp_dpi_scale())};
            std::copy(source.native().begin(),source.native().end(),reinterpret_cast<wchar_t*>(drop+1));
            GlobalUnlock(handle);
            Message(WM_DROPFILES,reinterpret_cast<WPARAM>(handle),0); // Sokol calls DragFinish.
            return;
        }
#endif
        ui.DropFiles({source},view.x,view.y);
    }
    bool FileDrop(EditorUI& ui,ImVec2 view) {
        auto& doc=ui.Document;
        switch (step++) {
        case 0: Drop(ui,view);break;
        case 1:
            Check(ui.HasImportPreview() && !doc.CanUndo() && !doc.IsDirty(),"Drop bypassed preview");
            Key(ImGuiKey_Escape,true);break;
        case 2:
            Key(ImGuiKey_Escape,false);
            Check(!ui.HasImportPreview() && !doc.CanUndo() && doc.Selection()==anchor,"Preview cancel");
            break;
        case 3: Drop(ui,view);break;
        case 4:
            if (ui.ImportPreviewPending()) {--step;break;}
            Check(ui.ConfirmImportPreview(),"Cannot confirm import");
            ImGui::ClosePopupToLevel(0,true);
            Check(doc.GetScene().Size()==2 && doc.CanUndo() && doc.Selection()!=anchor,"Import placement");
            break;
        case 5: Key(ImGuiKey_Z,true);break;
        case 6:
            Check(!doc.CanUndo() && doc.CanRedo() && !doc.IsDirty() && doc.Selection()==anchor &&
                  doc.GetScene().Size()==1 && doc.Assets().size()==1,"Import did not undo in one step");
            Key(ImGuiKey_Z,false);
            doc.ClearUndoHistory().Value();
            return Next(doc);
        }
        return false;
    }
    void Check(bool ok,const char* message) const {
        if (ok) {return;}
        const auto& g=*ImGui::GetCurrentContext();
        std::fprintf(stderr,"mode=%d attempt=%d step=%d mouse=%.1f,%.1f down=%d drag=%d hover=%s ctrl=%d text=%d queued=%d\n",
            mode,attempt+1,step-1,g.IO.MousePos.x,g.IO.MousePos.y,g.IO.MouseDown[0],g.DragDropActive,
            g.HoveredWindow?g.HoveredWindow->Name:"none",g.IO.KeyCtrl,g.IO.WantTextInput,g.InputEventsQueue.Size);
        throw std::runtime_error(message);
    }
    static bool Same(const EditorDocument& doc,const Camera& c) {
        return doc.GetScene().MainCamera.ViewProjection(1).Elements==c.ViewProjection(1).Elements;
    }
    bool Next(EditorDocument& doc) {
        if (mode<3 || mode==6) {doc.Undo().Value();doc.ClearUndoHistory().Value();}
        step=0;
        if (++attempt==10) {
            constexpr const char* names[]{"hover","release on arrival","single move","outside","escape","focus loss","hierarchy","file drop"};
            std::printf("%s %s 10/10\n",Native?"Win32":"ImGui",names[mode]);
            attempt=0;
            Complete=++mode==std::size(names);
        }
        return Complete;
    }
#if defined(_WIN32)
    void Message(UINT message,WPARAM key,LPARAM data) {
        const auto hwnd=static_cast<HWND>(const_cast<void*>(sapp_win32_get_hwnd()));
        Check(hwnd && GetWindowThreadProcessId(hwnd,nullptr)==GetCurrentThreadId(),"Wrong test window");
        Sending=true;
        SendMessageW(hwnd,message,key,data);
        Sending=false;
    }
    static LPARAM Position(ImVec2 p) {
        return MAKELPARAM(int(p.x*sapp_dpi_scale()),int(p.y*sapp_dpi_scale()));
    }
#endif
    void Move(ImVec2 p) {
#if defined(_WIN32)
        if (Native) {Message(WM_MOUSEMOVE,0,Position(p));return;}
#endif
        ImGui::GetIO().AddMousePosEvent(p.x,p.y);
    }
    void Button(ImVec2 p,bool down) {
#if defined(_WIN32)
        if (Native) {Message(down?WM_LBUTTONDOWN:WM_LBUTTONUP,down?MK_LBUTTON:0,Position(p));return;}
#endif
        Move(p);
        ImGui::GetIO().AddMouseButtonEvent(0,down);
    }
    void Focus(bool focused) {
#if defined(_WIN32)
        if (Native) {Message(focused?WM_SETFOCUS:WM_KILLFOCUS,0,0);return;}
#endif
        ImGui::GetIO().AddFocusEvent(focused);
    }
    void Key(ImGuiKey key,bool down,bool shift=false) {
        const bool ctrl=down && key!=ImGuiKey_Escape;
#if defined(_WIN32)
        if (Native) {
            // GetKeyState in Sokol reads this thread's message queue. Restore
            // it immediately. No system-wide keyboard or cursor injection.
            BYTE original[256]{},state[256]{};
            Check(GetKeyboardState(original)!=0,"Cannot read keyboard state");
            state[VK_CONTROL]=ctrl?0x80:0;
            state[VK_SHIFT]=shift?0x80:0;
            const UINT vk=key==ImGuiKey_Escape ? VK_ESCAPE : 'A'+key-ImGuiKey_A;
            // Alternate physical and virtual keyboard message formats.
            const LPARAM scan=(attempt%2)?0:MapVirtualKeyW(vk,MAPVK_VK_TO_VSC)<<16;
            Check(SetKeyboardState(state)!=0,"Cannot set test modifiers");
            Message(down?WM_KEYDOWN:WM_KEYUP,vk,scan|1|(down?0:0xC0000000u));
            Check(SetKeyboardState(original)!=0,"Cannot restore keyboard state");
            return;
        }
#endif
        auto& io=ImGui::GetIO();
        io.AddKeyEvent(ImGuiMod_Ctrl,ctrl);
        io.AddKeyEvent(ImGuiMod_Shift,shift);
        io.AddKeyEvent(key,down);
    }
};
} // namespace lv::editor
