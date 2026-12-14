#pragma once

#include <minvex/Result.h>
#include <span>

namespace lv {
class Scene;
inline constexpr std::size_t MaxPropertyWrites = 4096;
enum class SceneProperty {
    PositionX, PositionY, PositionZ, ScaleX, ScaleY, ScaleZ,
    RotationX, RotationY, RotationZ, // Absolute local rotation about one axis, radians.
    Visible, Red, Green, Blue
};
struct PropertyTarget {
    std::string ObjectKey;
    SceneProperty Property = SceneProperty::PositionX;
    std::size_t Material = 0; // Only RGB targets accept a nonzero material index.
};
struct PropertyWrite {
    PropertyTarget Target;
    double Value = 0;
};
// Checks the entire batch before mutating Scene. Duplicate destinations are errors.
Result<void> ApplyProperties(Scene& scene, std::span<const PropertyWrite> writes);
} // namespace lv
