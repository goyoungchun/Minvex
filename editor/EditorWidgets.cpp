#include "EditorWidgets.h"
#include <imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>
#include <algorithm>
#include <cmath>

namespace lv::editor::widgets {
namespace {
ImVec4 Rgb(unsigned rgb) {
    return {float(rgb >> 16)/255, float((rgb >> 8) & 255)/255, float(rgb & 255)/255, 1};
}
}

void ApplyStyle() {
    ImGui::StyleColorsDark();
    auto& s = ImGui::GetStyle();
    s.WindowPadding = {10, 9};
    s.FramePadding = {8, 5};
    s.ItemSpacing = {6, 5};
    s.ItemInnerSpacing = {6, 4};
    s.IndentSpacing = 16;
    s.WindowRounding = s.PopupRounding = 6;
    s.FrameRounding = s.ChildRounding = s.GrabRounding = 4;
    s.ScrollbarSize = 11;
    s.ScrollbarRounding = 5;
    s.TabRounding = 4;
    s.TabBarOverlineSize = 2;
    s.TabMinWidthBase = 72;
    s.TabMinWidthShrink = 65;
    s.DockingSeparatorSize = 4;
    s.TreeLinesFlags = ImGuiTreeNodeFlags_DrawLinesToNodes;
    s.SeparatorTextPadding = {6, 5};
    s.HoverDelayShort = .22f;
    auto* c = s.Colors;
    c[ImGuiCol_Text] = Rgb(0xe5edf6);
    c[ImGuiCol_TextDisabled] = ImGui::ColorConvertU32ToFloat4(Muted);
    c[ImGuiCol_WindowBg] = Rgb(0x20252d);
    c[ImGuiCol_ChildBg] = Rgb(0x191e25);
    c[ImGuiCol_PopupBg] = Rgb(0x272e38);
    c[ImGuiCol_TitleBg] = c[ImGuiCol_MenuBarBg] = Rgb(0x12161d);
    c[ImGuiCol_TitleBgActive] = Rgb(0x18202a);
    c[ImGuiCol_Border] = c[ImGuiCol_Separator] = c[ImGuiCol_TreeLines] = Rgb(0x3b4757);
    c[ImGuiCol_FrameBg] = Rgb(0x141b24);
    c[ImGuiCol_FrameBgHovered] = Rgb(0x263f58);
    c[ImGuiCol_FrameBgActive] = Rgb(0x30597c);
    c[ImGuiCol_Header] = Rgb(0x303c4b);
    c[ImGuiCol_Button] = Rgb(0x364456);
    c[ImGuiCol_ButtonHovered] = c[ImGuiCol_HeaderHovered] = Rgb(0x3c5875);
    c[ImGuiCol_ButtonActive] = c[ImGuiCol_HeaderActive] = Rgb(0x2267aa);
    c[ImGuiCol_CheckMark] = c[ImGuiCol_SliderGrabActive] = Rgb(0x72d8ff);
    c[ImGuiCol_SliderGrab] = c[ImGuiCol_SeparatorHovered] = Rgb(0x489eef);
    c[ImGuiCol_ScrollbarBg] = Rgb(0x1c232d);
    c[ImGuiCol_ScrollbarGrab] = Rgb(0x465365);
    c[ImGuiCol_ScrollbarGrabHovered] = Rgb(0x587997);
    c[ImGuiCol_ScrollbarGrabActive] = Rgb(0x5ea8ea);
    c[ImGuiCol_Tab] = c[ImGuiCol_TabDimmed] = Rgb(0x1c222b);
    c[ImGuiCol_TabSelected] = Rgb(0x30455e);
    c[ImGuiCol_TabHovered] = Rgb(0x385675);
    c[ImGuiCol_TabDimmedSelected] = Rgb(0x2d3846);
    c[ImGuiCol_TabSelectedOverline] = Rgb(0x55caff);
    c[ImGuiCol_TabDimmedSelectedOverline] = Rgb(0x53789e);
    c[ImGuiCol_DockingEmptyBg] = Rgb(0x10151c);
    c[ImGuiCol_DockingPreview] = {.22f,.63f,1,.48f};
    c[ImGuiCol_TextSelectedBg] = {.18f,.55f,.95f,.55f};
    c[ImGuiCol_NavCursor] = Rgb(0x70caff);
    c[ImGuiCol_TableHeaderBg] = Rgb(0x2b3441);
    c[ImGuiCol_TableRowBgAlt] = Rgb(0x232b35);
    c[ImGuiCol_TableBorderLight] = Rgb(0x343f4e);
    c[ImGuiCol_ModalWindowDimBg] = {.02f,.05f,.09f,.65f};
}

// Geometry uses a 20-unit square so the same artwork works on buttons and larger empty states.
void DrawIcon(Icon icon, ImVec2 center, ImU32 color, float size) {
    auto* d = ImGui::GetWindowDrawList();
    const float k = size/20, stroke = std::max(1.5f,1.65f*k);
    auto p = [&](float x,float y) {return ImVec2{center.x+(x-10)*k,center.y+(y-10)*k};};
    auto line = [&](float x,float y,float u,float v) {d->AddLine(p(x,y),p(u,v),color,stroke);};
    auto rect = [&](float x,float y,float u,float v) {d->AddRect(p(x,y),p(u,v),color,1.4f*k,0,stroke);};
    auto ring = [&](float x,float y,float r) {d->AddCircle(p(x,y),r*k,color,24,stroke);};
    auto dot = [&](float x,float y,float r) {d->AddCircleFilled(p(x,y),r*k,color,16);};
    auto path = [&](std::initializer_list<ImVec2> points) {
        for (auto a:points) {d->PathLineTo(p(a.x,a.y));}
        d->PathStroke(color,0,stroke);
    };
    switch (icon) {
    case Icon::Brand:
        d->AddQuadFilled(p(1,17),p(1,3),p(5,5),p(5,15),color);
        d->AddQuadFilled(p(5,5),p(10,10),p(10,16),p(5,11),color);
        d->AddQuadFilled(p(10,10),p(19,2),p(19,8),p(10,16),ImGui::GetColorU32(Aqua));
        d->AddQuadFilled(p(15,13),p(19,9),p(19,18),p(15,16),ImGui::GetColorU32(Aqua));
        break;
    case Icon::NewFile: path({{13,2},{4,2},{4,18},{16,18},{16,6},{12,2},{12,7},{16,7}}); line(7,12,13,12);line(10,9,10,15);break;
    case Icon::Folder: path({{2,16},{2,4},{8,4},{10,6},{17,6},{17,9}});path({{2,16},{5,9},{19,9},{16,16},{2,16}});break;
    case Icon::Save: path({{3,3},{14,3},{17,6},{17,17},{3,17},{3,3}});rect(6,11,14,17);path({{7,3},{7,7},{12,7},{12,3}});break;
    case Icon::Import: line(10,2,10,13);path({{5,8},{10,13},{15,8}});path({{2,12},{2,17},{18,17},{18,12}});break;
    case Icon::Plus: line(2,10,18,10);line(10,2,10,18);break;
    case Icon::Undo: case Icon::Redo: {
        const auto x = [icon](float a) {return icon==Icon::Undo ? a : 20-a;};
        path({{x(8),3},{x(2),8},{x(8),13}});
        d->AddBezierCubic(p(x(2),8),p(x(12),8),p(x(18),6),p(x(18),16),color,stroke);
        break;
    }
    case Icon::Cube: path({{10,1},{18,5},{18,14},{10,19},{2,14},{2,5},{10,1}});path({{2,5},{10,10},{18,5}});line(10,10,10,19);break;
    case Icon::Person: ring(10,6,4);d->AddBezierCubic(p(3,18),p(3,9),p(17,9),p(17,18),color,stroke);break;
    case Icon::Terrain: path({{1,17},{8,4},{15,17},{1,17}});path({{11,10},{14,6},{19,17},{15,17}});line(5,10,11,10);break;
    case Icon::Particles: path({{8,3},{10,9},{15,11},{10,13},{8,18},{6,13},{1,11},{6,9},{8,3}});line(15,1,15,7);line(12,4,18,4);dot(16,16,1.6f);break;
    case Icon::Animation: rect(2,4,18,17);line(2,8,18,8);line(5,8,8,4);line(11,8,14,4);d->AddTriangleFilled(p(8,10),p(8,15),p(13,12.5f),color);break;
    case Icon::Layout: rect(2,3,18,17);line(2,7,18,7);line(12,7,12,17);break;
    case Icon::Tune: line(2,5,18,5);line(2,10,18,10);line(2,15,18,15);dot(7,5,2.2f);dot(13,10,2.2f);dot(6,15,2.2f);break;
    case Icon::Chart: path({{2,2},{2,17},{18,17}});path({{4,13},{9,7},{12,10},{18,3}});break;
    case Icon::Console: rect(1,3,19,17);path({{4,7},{7,10},{4,13}});line(10,13,15,13);break;
    case Icon::Layers: path({{1,6},{10,2},{19,6},{10,10},{1,6}});path({{1,10},{10,14},{19,10}});path({{1,14},{10,18},{19,14}});break;
    case Icon::Camera: rect(2,5,13,16);path({{13,9},{18,6},{18,15},{13,12}});break;
    case Icon::Sun: ring(10,10,4);for (int i=0;i<8;++i) {const float a=i*.785398f,x=std::cos(a),y=std::sin(a);line(10+6*x,10+6*y,10+9*x,10+9*y);}break;
    case Icon::Move: line(1,10,19,10);line(10,1,10,19);path({{7,4},{10,1},{13,4}});path({{7,16},{10,19},{13,16}});path({{4,7},{1,10},{4,13}});path({{16,7},{19,10},{16,13}});break;
    case Icon::Rotate: d->PathArcTo(center,7*k,-1.53f,3.75f,24);d->PathStroke(color,0,stroke);path({{2,14},{4,5},{10,9}});break;
    case Icon::Scale: rect(2,11,9,18);line(9,11,18,2);path({{10,2},{18,2},{18,10}});break;
    case Icon::Globe: ring(10,10,8);line(2,10,18,10);d->AddEllipse(center,{3.5f*k,8*k},color,0,20,stroke);break;
    case Icon::Focus: ring(10,10,6);dot(10,10,2);line(1,10,6,10);line(14,10,19,10);line(10,1,10,6);line(10,14,10,19);break;
    case Icon::FrameAll: for(float x:{2.f,18.f}) {for(float y:{2.f,18.f}) {path({{x,(y+10)*.5f},{x,y},{(x+10)*.5f,y}});}}break;
    case Icon::Measure: path({{1,14},{14,1},{19,6},{6,19},{1,14}});line(5,10,8,13);line(8,7,10,9);line(11,4,14,7);break;
    case Icon::Grid: rect(2,2,18,18);for(float a:{7.f,13.f}) {line(a,2,a,18);line(2,a,18,a);}break;
    case Icon::Help: ring(10,10,8);d->AddBezierCubic(p(7,8),p(7,2),p(17,6),p(10,11),color,stroke);dot(10,14,1);break;
    case Icon::Eye: case Icon::Hidden:
        d->AddBezierCubic(p(1,10),p(6,2),p(14,2),p(19,10),color,stroke);
        d->AddBezierCubic(p(1,10),p(6,18),p(14,18),p(19,10),color,stroke);ring(10,10,2.7f);
        if (icon==Icon::Hidden) {line(2,2,18,18);} break;
    case Icon::Trash: line(2,5,18,5);line(7,2,13,2);path({{4,5},{5,18},{15,18},{16,5}});line(8,8,8,15);line(12,8,12,15);break;
    case Icon::Search: ring(8,8,6);line(12,12,18,18);break;
    case Icon::Close: line(4,4,16,16);line(4,16,16,4);break;
    case Icon::Up: path({{3,10},{10,3},{17,10}});line(10,3,10,18);break;
    case Icon::Reload: d->PathArcTo(center,7*k,.1f,5.75f,24);d->PathStroke(color,0,stroke);path({{16,1},{16,7},{10,7}});break;
    case Icon::Play: d->AddTriangleFilled(p(5,2),p(18,10),p(5,18),color);break;
    case Icon::Pause: for(float x:{4.f,12.f}) {d->AddRectFilled(p(x,3),p(x+4,17),color,1);}break;
    case Icon::Stop: d->AddRectFilled(p(4,4),p(16,16),color,2);break;
    case Icon::Step: d->AddTriangleFilled(p(3,3),p(13,10),p(3,17),color);line(16,3,16,17);break;
    case Icon::Check: path({{2,10},{8,16},{18,4}});break;
    case Icon::More: for (float x:{4.f,10.f,16.f}) {dot(x,10,1.6f);}break;
    case Icon::Home: path({{1,10},{10,2},{19,10}});path({{4,8},{4,17},{16,17},{16,8}});break;
    case Icon::Magnet: path({{3,2},{3,11},{5,16},{10,18},{15,16},{17,11},{17,2},{13,2},{13,11},{10,14},{7,11},{7,2},{3,2}});line(3,7,7,7);line(13,7,17,7);break;
    case Icon::Cursor: path({{3,2},{6,18},{10,12},{17,10},{3,2}});line(10,12,15,18);break;
    case Icon::Rename: path({{2,18},{3,13},{14,2},{18,6},{7,17},{2,18}});line(11,5,15,9);line(11,18,18,18);break;
    }
}

float ButtonWidth(const char* label, bool dropdown) {
    if (!label && !dropdown) {return ImGui::GetFrameHeight()+2;}
    return 34 + (label ? ImGui::CalcTextSize(label).x+6 : 0) + (dropdown ? 15 : 0);
}

bool BeginButtonPopup(const char* id,float width) {
    if (!ImGui::IsPopupOpen(id)) {return false;}
    const auto a=ImGui::GetItemRectMin(),b=ImGui::GetItemRectMax();
    const auto& vp=*ImGui::GetWindowViewport();
    const float left=vp.Pos.x+5, right=vp.Pos.x+vp.Size.x-5;
    width=std::min(width,std::max(1.f,right-left));
    const float below=vp.Pos.y+vp.Size.y-b.y-8, above=a.y-vp.Pos.y-8;
    const bool up=below<280 && above>below;
    ImGui::SetNextWindowPos({std::clamp(a.x,left,std::max(left,right-width)),up ? a.y-3 : b.y+3},
                            ImGuiCond_Always,{0,up ? 1.f : 0.f});
    ImGui::SetNextWindowSizeConstraints({width,0},{width,std::max(1.f,up ? above : below)});
    return ImGui::BeginPopup(id,ImGuiWindowFlags_NoMove);
}

bool Button(Icon icon, const char* label, const char* help, Tone tone, ImU32 accent, float width, bool dropdown) {
    const float h = ImGui::GetFrameHeight();
    const float natural = ButtonWidth(label,dropdown);
    const float content = label || dropdown ? natural-16 : 18;
    if (width <= 0) {width = natural;}
    if (tone==Tone::Quiet) {ImGui::PushStyleColor(ImGuiCol_Button,IM_COL32(0,0,0,0));}
    if (tone==Tone::Selected || tone==Tone::Primary || tone==Tone::Danger) {
        const bool danger=tone==Tone::Danger;
        ImGui::PushStyleColor(ImGuiCol_Button,Rgb(danger ? 0x833c4a : tone==Tone::Primary ? 0x146ccb : 0x235383));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,Rgb(danger ? 0xa44455 : 0x237cda));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive,Rgb(danger ? 0x743441 : 0x135294));
    }
    ImGui::PushID(help);
    const bool pressed = ImGui::Button("##action",{width,h});
    ImGui::PopID();
    if (tone!=Tone::Normal) {ImGui::PopStyleColor(tone==Tone::Quiet ? 1 : 3);}
    if (ImGui::IsItemVisible()) {
        const auto a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        auto* d = ImGui::GetWindowDrawList();
        const auto fg = ImGui::GetColorU32(ImGuiCol_Text);
        const float x = a.x + std::max(4.f, std::floor((width-content)*.5f)), y=(a.y+b.y)*.5f;
        d->PushClipRect(a,b,true);
        DrawIcon(icon,{x+9,y},accent ? ImGui::GetColorU32(accent) : fg);
        if (label) {d->AddText({x+24,y-ImGui::GetFontSize()*.5f},fg,label);}
        if (dropdown) {d->AddTriangleFilled({b.x-15,y-2},{b.x-7,y-2},{b.x-11,y+2},fg);}
        d->PopClipRect();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip|ImGuiHoveredFlags_AllowWhenDisabled)) {ImGui::SetTooltip("%s",help);}
    return pressed;
}

bool MenuItem(Icon icon, const char* label, const char* shortcut, bool selected, bool enabled, ImU32 color) {
    const bool pressed = ImGui::MenuItem((std::string("     ")+label).c_str(),shortcut,selected,enabled);
    const auto a=ImGui::GetItemRectMin(), b=ImGui::GetItemRectMax();
    DrawIcon(icon,{a.x+14,(a.y+b.y)*.5f},ImGui::GetColorU32(color,enabled ? 1.f : .4f),16);
    return pressed;
}

void Divider() {
    ImGui::SameLine(0,9);
    const auto a = ImGui::GetCursorScreenPos();
    const float h=ImGui::GetFrameHeight();
    ImGui::GetWindowDrawList()->AddLine({a.x,a.y+3},{a.x,a.y+h-3},ImGui::GetColorU32(ImGuiCol_Separator));
    ImGui::Dummy({1,h});
    ImGui::SameLine(0,9);
}

void Search(const char* id, const char* hint, std::string& value, float width) {
    if (width<0) {width=ImGui::GetContentRegionAvail().x;}
    ImGui::PushID(id);
    const bool clear = !value.empty() && width>85;
    const float h=ImGui::GetFrameHeight();
    const auto a=ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddRectFilled(a,{a.x+width,a.y+h},ImGui::GetColorU32(ImGuiCol_FrameBg),4);
    DrawIcon(Icon::Search,{a.x+14,a.y+h*.5f},Muted,15);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX()+21);
    ImGui::SetNextItemWidth(std::max(20.f,width-21-(clear ? h+2 : 0)));
    ImGui::InputTextWithHint("##query",hint,&value,ImGuiInputTextFlags_EscapeClearsAll);
    if (clear) {
        ImGui::SameLine(0,0);
        if (Button(Icon::Close,nullptr,"Clear search",Tone::Quiet,Muted)) {value.clear();}
    }
    ImGui::PopID();
}

void ClippedText(const char* text, float width, ImU32 color) {
    const auto a = ImGui::GetCursorScreenPos();
    const float height = ImGui::GetFrameHeight();
    width = std::max(1.f,width);
    ImGui::Dummy({width,height});
    ImGui::PushStyleColor(ImGuiCol_Text,color ? color : ImGui::GetColorU32(ImGuiCol_Text));
    ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(),{a.x,a.y+ImGui::GetStyle().FramePadding.y},
        {a.x+width,a.y+height},a.x+width,text,nullptr,nullptr);
    ImGui::PopStyleColor();
    if (ImGui::CalcTextSize(text).x>width) {ImGui::SetItemTooltip("%s",text);}
}

void EmptyState(Icon icon, const char* title, const char* hint) {
    ImGui::Spacing();
    const auto a=ImGui::GetCursorScreenPos();
    DrawIcon(icon,{a.x+14,a.y+15},Sky,24);
    ImGui::Indent(36);
    ImGui::TextUnformatted(title);
    ImGui::PushStyleColor(ImGuiCol_Text,Muted);
    ImGui::TextWrapped("%s",hint);
    ImGui::PopStyleColor();
    ImGui::Unindent(36);
    ImGui::Spacing();
}
} // namespace lv::editor::widgets
