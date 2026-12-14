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
// Loads a MinvexBehavior v1 document. The optional canvas is borrowed on the
// Scene thread and must outlive the plugin. Time advances only in Tick.
Result<Plugin> LoadBehaviorScript(std::string id, const std::filesystem::path& path, UiCanvas* ui = nullptr);
Result<Plugin> ParseBehaviorScript(std::string id, std::string_view json, UiCanvas* ui = nullptr);
} // namespace lv
