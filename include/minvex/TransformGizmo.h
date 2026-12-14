#pragma once

#include <minvex/Scene.h>
#include <deque>

namespace lv {
enum class GizmoAxis { X, Y, Z };
enum class GizmoMode { Translate, Rotate, Scale };
struct GizmoHandle {
    GizmoAxis Axis;
    Vec3 Origin, End; // World coordinates. Project with WorldToScreen in the host.
};

std::array<GizmoHandle,3> GizmoHandles(const Scene& scene, ObjectId id, GizmoMode mode, float length);

// One Scene thread, one active drag. Scene must outlive this controller.
// Invalid inputs throw invalid_argument. Stale edits and incorrect call order throw logic_error.
class TransformGizmo final {
public:
    explicit TransformGizmo(Scene& scene) : scene_(scene) {}
    TransformGizmo(const TransformGizmo&) = delete;
    TransformGizmo& operator=(const TransformGizmo&) = delete;

    void Begin(ObjectId id, GizmoMode mode, GizmoAxis axis);
    // Signed displacement from Begin. World distance, local radians, or relative scale change.
    void Drag(float delta, float increment = 0);
    void SnapToGrid(float spacing);
    void SnapToPoint(Vec3 worldPoint, Vec3 localAnchor = {});
    bool SnapToSurface(const Ray& ray, ObjectId surface, Vec3 localAnchor = {});
    void Commit();
    void Cancel();
    bool Undo();
    bool Redo();
    void Reset() noexcept; // Discard history and leave Scene untouched.
    bool Active() const noexcept { return edit_.has_value(); }

private:
    struct Edit {
        ObjectId Id, Parent;
        std::string Socket;
        Transform Before, After;
    };
    Scene& scene_;
    std::optional<Edit> edit_;
    std::deque<Edit> undo_, redo_;
    GizmoMode mode_ = GizmoMode::Translate;
    GizmoAxis axis_ = GizmoAxis::X;
    Vec3 origin_{};
    const Edit& Current() const;
    void Check(const Edit& edit, const Transform& expected) const;
    void Preview(const Transform& value);
    bool Restore(bool undo);
};
} // namespace lv
