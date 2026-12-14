#pragma once

#include <minvex/Plugin.h>
#include <minvex/Properties.h>
#include <limits>
#include <string_view>

namespace lv {
struct BehaviorTransition {
    std::string Event, Next;
    std::string ObjectKey; // Empty matches every key.
    double Minimum = std::numeric_limits<double>::lowest();
    double Maximum = std::numeric_limits<double>::max();
};
struct BehaviorState {
    std::string Name;
    std::vector<PropertyWrite> OnEnter;
    std::vector<BehaviorTransition> Transitions;
};

// The first state is entered at Start. At most one transition per tick,
// in event order, then declaration order. Writes are checked on entry.
Result<Plugin> MakeEventBehavior(std::string id, std::vector<BehaviorState> states);

class UiCanvas;
// Scene hosts support all scene actions by default. A non-null canvas also
// enables text. Restrictions apply to every step, including dormant events.
struct BehaviorHost {
    UiCanvas* Ui = nullptr;
    bool Move = true;
    bool Show = true;
    bool Camera = true;
    bool Play = true;
};

// Loads a MinvexBehavior v1 document. The optional canvas is borrowed on the
// Scene thread and must outlive the plugin. Time advances only in Tick.
// Unsupported actions fail before a plugin can be registered.
Result<Plugin> LoadBehaviorScript(std::string id, const std::filesystem::path& path, UiCanvas* ui = nullptr);
Result<Plugin> ParseBehaviorScript(std::string id, std::string_view json, UiCanvas* ui = nullptr);
Result<Plugin> LoadBehaviorScript(std::string id, const std::filesystem::path& path, BehaviorHost host);
Result<Plugin> ParseBehaviorScript(std::string id, std::string_view json, BehaviorHost host);
} // namespace lv
