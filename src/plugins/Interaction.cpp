#include <minvex/Interaction.h>
#include <algorithm>

namespace lv {
std::span<const ObjectId> SceneSelection::Objects() {
    std::erase_if(selected_, [&](ObjectId id) { return !scene_.Contains(id); });
    return selected_;
}

std::optional<PluginEvent> SceneSelection::Pick(const Ray& ray, SelectMode mode, bool uiConsumed) {
    if (uiConsumed) return {};
    if (mode != SelectMode::Replace && mode != SelectMode::Add && mode != SelectMode::Toggle)
        throw std::invalid_argument("Unknown selection mode.");
    const auto hit = scene_.PickSurface(ray);
    if (!hit) {
        if (mode != SelectMode::Replace) return {};
        Clear();
        return PluginEvent{"clear", {}, 0};
    }
    const auto id = hit->Object;
    if (mode == SelectMode::Replace) Clear();
    else Objects();
    const auto it = std::ranges::find(selected_, id);
    const bool remove = it != selected_.end() && mode == SelectMode::Toggle;
    if (remove) selected_.erase(it);
    else if (it == selected_.end()) selected_.push_back(id);
    return PluginEvent{"pick", scene_.GetObject(id).UserKey, remove ? 0. : 1.};
}
} // namespace lv
