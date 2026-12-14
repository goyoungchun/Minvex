#include <minvex/Properties.h>
#include <minvex/Scene.h>
#include <cmath>
#include <set>

namespace lv {
namespace {
struct Change {
    std::optional<Transform> Local;
    std::optional<bool> Visible;
    std::map<std::size_t, MaterialAsset> Materials;
    std::set<std::pair<SceneProperty, std::size_t>> Fields;
};

void Stage(Scene& scene, ObjectId id, Change& change, const PropertyWrite& write) {
    using enum SceneProperty;
    const auto& target = write.Target;
    const auto field = target.Property;
    const bool color = field == Red || field == Green || field == Blue;
    const bool rotation = field == RotationX || field == RotationY || field == RotationZ;
    if (!std::isfinite(write.Value) || std::abs(write.Value) > std::numeric_limits<float>::max() ||
        (!color && target.Material != 0))
        throw std::invalid_argument("Invalid property value or material index.");
    if (!change.Fields.emplace(rotation ? RotationX : field, target.Material).second)
        throw std::invalid_argument("Conflicting property writes.");
    const float value = static_cast<float>(write.Value);
    if (field == Visible) {
        if (write.Value != 0 && write.Value != 1) throw std::invalid_argument("Visibility requires 0 or 1.");
        change.Visible = write.Value == 1;
    } else if (color) {
        if (write.Value < 0 || write.Value > 1) throw std::invalid_argument("RGB values must be in [0,1].");
        auto it = change.Materials.try_emplace(target.Material, scene.GetMaterial(id, target.Material)).first;
        it->second.BaseColor[field == Red ? 0 : field == Green ? 1 : 2] = value;
    } else {
        if (!change.Local) change.Local = scene.GetObject(id).LocalTransform;
        auto& t = *change.Local;
        switch (field) {
        case PositionX: t.Position.X = value; break;
        case PositionY: t.Position.Y = value; break;
        case PositionZ: t.Position.Z = value; break;
        case ScaleX: t.Scale.X = value; break;
        case ScaleY: t.Scale.Y = value; break;
        case ScaleZ: t.Scale.Z = value; break;
        case RotationX: case RotationY: case RotationZ: {
            const float s = std::sin(value / 2);
            t.Rotation = {field == RotationX ? s : 0, field == RotationY ? s : 0,
                          field == RotationZ ? s : 0, std::cos(value / 2)};
            break;
        }
        default: throw std::invalid_argument("Unknown scene property.");
        }
    }
}
}

Result<void> ApplyProperties(Scene& scene, std::span<const PropertyWrite> writes) {
    if (writes.size() > MaxPropertyWrites)
        return Result<void>::Failure({ErrorCode::InsufficientResource, "Too many property writes.", {}, {}});
    std::map<ObjectId, Change> changes;
    try {
        for (const auto& write : writes) {
            auto id = scene.FindObjectByUserKey(write.Target.ObjectKey);
            if (!id) return Result<void>::Failure({ErrorCode::InvalidHandle,
                "Missing property target: " + write.Target.ObjectKey, {}, {}});
            Stage(scene, id, changes[id], write);
        }
        for (const auto& [id, change] : changes) {
            if (change.Local) (void)change.Local->Matrix().NormalMatrix();
            for (const auto& entry : change.Materials)
                ValidateMaterial(entry.second, *scene.GetObject(id).Model);
        }
    } catch (const std::invalid_argument& e) {
        return Result<void>::Failure({ErrorCode::InvalidArgument, e.what(), {}, {}});
    }
    for (const auto& [id, change] : changes) {
        if (change.Local) scene.SetTransform(id, *change.Local);
        if (change.Visible) scene.SetVisible(id, *change.Visible);
        for (const auto& [index, material] : change.Materials) scene.SetMaterial(id, index, material);
    }
    return Result<void>::Success();
}
} // namespace lv
