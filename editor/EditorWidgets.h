#pragma once

#include <imgui.h>
#include <string>

namespace lv::editor::widgets {
enum class Icon {
    Brand, NewFile, Folder, Save, Import, Plus, Undo, Redo, Cube, Person, Terrain, Particles,
    Animation, Layout, Tune, Chart, Console, Layers, Camera, Sun, Move, Rotate, Scale, Globe,
    Focus, FrameAll, Measure, Grid, Help, Eye, Hidden, Trash, Search, Close, Up, Reload,
    Play, Pause, Stop, Step, Check, More, Home, Magnet, Cursor, Rename
};
enum class Tone { Quiet, Normal, Selected, Primary, Danger };

constexpr ImU32 Sky = IM_COL32(108, 196, 255, 255);
constexpr ImU32 Aqua = IM_COL32(90, 218, 215, 255);
constexpr ImU32 Iris = IM_COL32(170, 163, 255, 255);
constexpr ImU32 Amber = IM_COL32(255, 198, 102, 255);
constexpr ImU32 Rose = IM_COL32(255, 130, 138, 255);
constexpr ImU32 Muted = IM_COL32(157, 174, 195, 255);

void ApplyStyle();
void DrawIcon(Icon icon, ImVec2 center, ImU32 color, float size = 18);
float ButtonWidth(const char* label = nullptr, bool dropdown = false);
bool BeginButtonPopup(const char* id, float width = 210);
bool Button(Icon icon, const char* label, const char* help, Tone tone = Tone::Normal,
            ImU32 accent = 0, float width = 0, bool dropdown = false);
bool MenuItem(Icon icon, const char* label, const char* shortcut = nullptr,
              bool selected = false, bool enabled = true, ImU32 color = Sky);
void Divider();
void Search(const char* id, const char* hint, std::string& value, float width = -1);
void ClippedText(const char* text, float width, ImU32 color = 0);
void EmptyState(Icon icon, const char* title, const char* hint);
} // namespace lv::editor::widgets
