#pragma once

#include <minvex/Scene.h>
#include <array>
#include <optional>
#include <span>
#include <vector>

namespace lv {
inline constexpr unsigned MaxGeometrySides = 256, MaxGeometryPathPoints = 4096;
inline constexpr std::size_t MaxGeometryVertices = 1'000'000, MaxArrayInstances = 4096;

struct ProfilePoint { float X = 0, Y = 0; };

// Centered shapes. Y is the revolution axis. The capsule's total height
// includes both hemispheres. Invalid geometry throws std::invalid_argument.
MeshData MakeBox(Vec3 size);
MeshData MakeSphere(float radius, unsigned sides = 32, unsigned hemisphereSteps = 8);
MeshData MakeCylinder(float radius, float height, unsigned sides = 32);
MeshData MakeCone(float radius, float height, unsigned sides = 32);
MeshData MakeCapsule(float radius, float totalHeight, unsigned sides = 32, unsigned hemisphereSteps = 8);
MeshData MakeRevolution(std::span<const ProfilePoint> radiusHeight, unsigned sides = 32);

// Do not repeat the first point of a closed path or section. An open
// extrusion spans z = +/- depth/2. Sweep frames follow the path tangent.
std::vector<Vec3> SampleCatmullRom(std::span<const Vec3> controls, unsigned steps = 8, bool closed = false);
MeshData MakeExtrusion(std::span<const ProfilePoint> section, float depth);
MeshData MakeSweep(std::span<const ProfilePoint> section, std::span<const Vec3> path, bool closed = false);
MeshData MakeTube(std::span<const Vec3> path, float radius, unsigned sides = 24, bool closed = false);
MeshData MakePipe(std::span<const Vec3> path, float outerRadius, float innerRadius,
                  unsigned sides = 24, bool closed = false);

// Create an immutable single-part model, then reuse it in parent-local XYZ order (X fastest).
ModelHandle MakeGeometryModel(MeshData mesh, const MaterialAsset& material = {});
std::vector<ObjectId> AddModelArray(Scene& scene, ModelHandle model, const Transform& first,
    std::array<unsigned,3> counts, Vec3 spacing, ObjectId parent = NoObject);

enum class SolidOperation { Union, Intersection, Difference };
// Operands must be closed, outward, convex triangle solids. The result has
// flat normals, no inherited materials, and is empty for zero-volume results.
std::optional<MeshData> CombineSolids(const MeshData& left, const MeshData& right,
    SolidOperation operation, const Transform& rightTransform = {});
// Checks paired oriented edges and vertex fans after welding identical positions.
double SolidVolume(const MeshData& mesh);
} // namespace lv
