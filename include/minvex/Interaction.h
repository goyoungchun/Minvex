#pragma once

#include <minvex/Plugin.h>
#include <minvex/Scene.h>
#include <optional>

namespace lv {
enum class SelectMode { Replace, Add, Toggle };

class SceneSelection final {
public:
    explicit SceneSelection(const Scene& scene) : scene_(scene) {}
    // UI-consumed input has no effect. Returns a "pick" event for a hit or
    // "clear" for empty space in Replace mode. Post it to the host if needed.
    std::optional<PluginEvent> Pick(const Ray& ray, SelectMode mode = SelectMode::Replace, bool uiConsumed = false);
    std::span<const ObjectId> Objects(); // Removes deleted entries. Borrow until next operation.
    void Clear() noexcept { selected_.clear(); }

private:
    const Scene& scene_;
    std::vector<ObjectId> selected_;
};
} // namespace lv
