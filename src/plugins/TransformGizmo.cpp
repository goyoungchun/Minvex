#include <minvex/TransformGizmo.h>
#include <cmath>

namespace lv {
namespace {
void ValidateMode(GizmoMode mode) {
    if (mode != GizmoMode::Translate && mode != GizmoMode::Rotate && mode != GizmoMode::Scale)
        throw std::invalid_argument("Invalid gizmo mode.");
}

float& Component(Vec3& v, GizmoAxis axis) {
    switch (axis) {
    case GizmoAxis::X: return v.X;
    case GizmoAxis::Y: return v.Y;
    case GizmoAxis::Z: return v.Z;
    }
    throw std::invalid_argument("Invalid gizmo axis.");
}

bool Same(const Transform& a, const Transform& b) {
    const auto same = [](Vec3 p, Vec3 q) { return p.X == q.X && p.Y == q.Y && p.Z == q.Z; };
    const auto& p = a.Rotation;
    const auto& q = b.Rotation;
    return same(a.Position,b.Position) && same(a.Scale,b.Scale) &&
           p.X == q.X && p.Y == q.Y && p.Z == q.Z && p.W == q.W;
}

Mat4 ParentFrame(const Scene& scene, const SceneObject& object) {
    if (!object.Parent) return Mat4::Identity();
    if (!object.AttachmentSocket.empty()) return scene.GetSocketWorldTransform(object.Parent, object.AttachmentSocket);
    return scene.GetWorldTransform(object.Parent);
}

float Snap(float value, float spacing) {
    if (!std::isfinite(spacing) || spacing <= 0) throw std::invalid_argument("Expected positive snap spacing.");
    const auto result = std::round(double(value) / spacing) * spacing;
    if (std::abs(result) > std::numeric_limits<float>::max()) throw std::invalid_argument("Snap exceeds float range.");
    return static_cast<float>(result);
}
}

std::array<GizmoHandle,3> GizmoHandles(const Scene& scene, ObjectId id, GizmoMode mode, float length) {
    ValidateMode(mode);
    if (!std::isfinite(length) || length <= 0) throw std::invalid_argument("Invalid handle length.");
    const auto& object = scene.GetObject(id);
    const Vec3 origin = scene.GetWorldTransform(id).TransformPoint({});
    const auto frame = mode == GizmoMode::Translate ? Mat4::Identity() :
        ParentFrame(scene, object) * Mat4::Rotation(object.LocalTransform.Rotation);
    std::array<GizmoHandle,3> result{};
    for (std::size_t i = 0; i < result.size(); ++i) {
        const auto* v = frame.Elements.data() + 4*i;
        const auto norm = std::hypot(double(v[0]), double(v[1]), double(v[2]));
        if (!std::isfinite(norm) || norm == 0) throw std::invalid_argument("Degenerate handle axis.");
        const auto factor = length / norm;
        Vec3 end{float(origin.X + v[0]*factor), float(origin.Y + v[1]*factor), float(origin.Z + v[2]*factor)};
        (void)Mat4::Translation(end);
        result[i] = {static_cast<GizmoAxis>(i), origin, end};
    }
    return result;
}

void TransformGizmo::Check(const Edit& edit, const Transform& expected) const {
    if (!scene_.Contains(edit.Id)) throw std::logic_error("The edit target was deleted.");
    const auto& object = scene_.GetObject(edit.Id);
    if (object.Parent != edit.Parent || object.AttachmentSocket != edit.Socket || !Same(object.LocalTransform,expected))
        throw std::logic_error("The target changed outside this edit.");
}

const TransformGizmo::Edit& TransformGizmo::Current() const {
    if (!edit_) throw std::logic_error("Begin a drag first.");
    Check(*edit_, edit_->After);
    return *edit_;
}

void TransformGizmo::Begin(ObjectId id, GizmoMode mode, GizmoAxis axis) {
    if (edit_) throw std::logic_error("Finish the current drag first.");
    ValidateMode(mode);
    if (axis != GizmoAxis::X && axis != GizmoAxis::Y && axis != GizmoAxis::Z)
        throw std::invalid_argument("Invalid gizmo axis.");
    const auto& object = scene_.GetObject(id);
    origin_ = scene_.GetWorldTransform(id).TransformPoint({});
    mode_ = mode;
    axis_ = axis;
    edit_ = Edit{id,object.Parent,object.AttachmentSocket,object.LocalTransform,object.LocalTransform};
}

void TransformGizmo::Preview(const Transform& value) {
    scene_.SetTransform(edit_->Id, value);
    edit_->After = value;
}

void TransformGizmo::Drag(float delta, float increment) {
    auto value = Current().Before;
    if (!std::isfinite(delta)) throw std::invalid_argument("Invalid drag delta.");
    if (increment != 0) delta = Snap(delta, increment);
    if (delta == 0) return Preview(value);
    if (mode_ == GizmoMode::Translate) {
        auto point = origin_;
        Component(point, axis_) += delta;
        return SnapToPoint(point);
    }
    if (mode_ == GizmoMode::Rotate) {
        Vec3 axis{};
        Component(axis, axis_) = std::sin(delta*.5f);
        const Quaternion offset{axis.X,axis.Y,axis.Z,std::cos(delta*.5f)};
        value.Rotation = DecomposeTRS(Mat4::Rotation(value.Rotation) * Mat4::Rotation(offset)).Rotation;
    } else {
        if (delta <= -1) throw std::invalid_argument("Scale multiplier must stay positive.");
        Component(value.Scale, axis_) *= 1 + delta;
    }
    Preview(value);
}

void TransformGizmo::SnapToPoint(Vec3 worldPoint, Vec3 localAnchor) {
    const auto& edit = Current();
    if (mode_ != GizmoMode::Translate) throw std::logic_error("Snapping requires a translation drag.");
    auto value = edit.Before;
    const auto target = ParentFrame(scene_,scene_.GetObject(edit.Id)).InverseAffine().TransformPoint(worldPoint);
    value.Position = {};
    const auto anchor = value.Matrix().TransformPoint(localAnchor);
    value.Position = {target.X-anchor.X, target.Y-anchor.Y, target.Z-anchor.Z};
    Preview(value);
}

void TransformGizmo::SnapToGrid(float spacing) {
    const auto p = scene_.GetWorldTransform(Current().Id).TransformPoint({});
    SnapToPoint({Snap(p.X,spacing),Snap(p.Y,spacing),Snap(p.Z,spacing)});
}

bool TransformGizmo::SnapToSurface(const Ray& ray, ObjectId surface, Vec3 localAnchor) {
    const auto id = Current().Id;
    if (mode_ != GizmoMode::Translate) throw std::logic_error("Snapping requires a translation drag.");
    if (!scene_.Contains(surface)) throw std::invalid_argument("Missing snap surface.");
    for (auto ancestor = surface; ancestor; ancestor = scene_.GetObject(ancestor).Parent)
        if (ancestor == id) throw std::invalid_argument("The surface moves with the edit target.");
    const auto hit = scene_.PickSurface(ray, surface);
    if (!hit) return false;
    SnapToPoint(hit->Position, localAnchor);
    return true;
}

void TransformGizmo::Commit() {
    const auto& edit = Current();
    if (!Same(edit.Before, edit.After)) {
        undo_.push_back(edit);
        if (undo_.size() > 128) undo_.pop_front();
        redo_.clear();
    }
    edit_.reset();
}

void TransformGizmo::Cancel() {
    const auto& edit = Current();
    scene_.SetTransform(edit.Id, edit.Before);
    edit_.reset();
}

bool TransformGizmo::Restore(bool undo) {
    if (edit_) throw std::logic_error("Finish the current drag first.");
    auto& source = undo ? undo_ : redo_;
    auto& destination = undo ? redo_ : undo_;
    if (source.empty()) return false;
    const auto& edit = source.back();
    Check(edit, undo ? edit.After : edit.Before);
    destination.push_back(edit);
    scene_.SetTransform(edit.Id, undo ? edit.Before : edit.After);
    source.pop_back();
    return true;
}

bool TransformGizmo::Undo() { return Restore(true); }
bool TransformGizmo::Redo() { return Restore(false); }
void TransformGizmo::Reset() noexcept {
    edit_.reset();
    undo_.clear();
    redo_.clear();
}
} // namespace lv
