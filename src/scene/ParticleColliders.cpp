#include "ParticleColliders.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace lv::detail {

Vec3 ParticleAdd(Vec3 a, Vec3 b) noexcept { return {a.X + b.X, a.Y + b.Y, a.Z + b.Z}; }
Vec3 ParticleSubtract(Vec3 a, Vec3 b) noexcept { return {a.X - b.X, a.Y - b.Y, a.Z - b.Z}; }
Vec3 ParticleScale(Vec3 a, float scale) noexcept { return {a.X * scale, a.Y * scale, a.Z * scale}; }
float ParticleDot(Vec3 a, Vec3 b) noexcept { return a.X * b.X + a.Y * b.Y + a.Z * b.Z; }
unsigned ParticleColliderMask(ParticleColliderSource source) noexcept {
    switch (source) {
    case ParticleColliderSource::Terrain: return 1;
    case ParticleColliderSource::Mesh: return 2;
    case ParticleColliderSource::Scene: return 3;
    default: return 0;
    }
}

namespace {
constexpr std::size_t MaxTriangles = 1048576;
float Axis(Vec3 v, unsigned i) { return i == 0 ? v.X : i == 1 ? v.Y : v.Z; }
Vec3 Cross(Vec3 a, Vec3 b) { return {a.Y * b.Z - a.Z * b.Y, a.Z * b.X - a.X * b.Z, a.X * b.Y - a.Y * b.X}; }
Vec3 Min(Vec3 a, Vec3 b) { return {std::min(a.X,b.X), std::min(a.Y,b.Y), std::min(a.Z,b.Z)}; }
Vec3 Max(Vec3 a, Vec3 b) { return {std::max(a.X,b.X), std::max(a.Y,b.Y), std::max(a.Z,b.Z)}; }
bool ValidPoint(Vec3 p) { return std::abs(p.X) <= 1e8f && std::abs(p.Y) <= 1e8f && std::abs(p.Z) <= 1e8f; }

bool Intersects(Bounds box, Vec3 start, Vec3 direction, float last) {
    float first = 0;
    for (unsigned i = 0; i < 3; ++i) {
        const auto origin = Axis(start, i), delta = Axis(direction, i);
        const auto lower = Axis(box.Min, i), upper = Axis(box.Max, i);
        if (delta == 0) {
            if (origin < lower || origin > upper) { return false; }
            continue;
        }
        auto a = (lower - origin) / delta, b = (upper - origin) / delta;
        if (a > b) { std::swap(a, b); }
        first = std::max(first, a);
        last = std::min(last, b);
        if (last < first) { return false; }
    }
    return true;
}
} // namespace

void ParticleColliders::Prepare(const Scene& scene, const std::array<std::uint32_t, 2>& groups,
                                ParticleUpdateStatistics* stats) {
    PrepareItems(scene,scene.CollectRenderItems(&groups),groups,stats,false);
}

void ParticleColliders::PrepareGround(const Scene& scene) {
    std::vector<RenderItem> items;
    for (const auto id:scene.order_) {
        const auto& object=scene.GetObject(id);
        if (!object.Visible || !object.Model || object.Model->Garment || !object.Model->Skins.empty() ||
            object.Animation.NeedsEvaluation() || object.LeaderPose || !object.ParticleCollisionGroups ||
            scene.cloths_.contains(id)) { continue; }
        // Only use rigid hierarchy transforms. Following a bone here could
        // ask the scene to solve the very pose that is querying the floor.
        auto world=Mat4::Identity();
        bool rigid=true;
        for (auto parent=id;parent;parent=scene.GetObject(parent).Parent) {
            const auto& node=scene.GetObject(parent);
            if (!node.Visible || !node.AttachmentSocket.empty()) { rigid=false; break; }
            world=node.LocalTransform.Matrix()*world;
        }
        if (!rigid) { continue; }
        RenderItem item{};
        item.Object=id;
        item.Model=object.Model;
        item.WorldTransform=world;
        item.IsolatedPart=object.IsolatedPart;
        items.push_back(std::move(item));
    }
    PrepareItems(scene,items,{~0u,~0u},nullptr,true);
}

void ParticleColliders::PrepareItems(const Scene& scene,std::span<const RenderItem> items,
                                      const std::array<std::uint32_t,2>& groups,ParticleUpdateStatistics* stats,bool ground) {
    std::uint64_t signature = 14695981039346656037ull;
    const auto mix = [&](std::uint64_t value) { signature = (signature ^ value) * 1099511628211ull; };
    mix(groups[0]);
    mix(groups[1]);
    const auto world = [](const RenderItem& item, const ModelPart& part) {
        return item.WorldTransform * (item.Pose && part.Node != NoJoint ? item.Pose->Global.at(part.Node) : part.Transform);
    };
    for (const auto& item : items) {
        mix(item.Object);
        mix(scene.GetObject(item.Object).ParticleCollisionGroups);
        mix(reinterpret_cast<std::uintptr_t>(item.Model.get()));
        if (ground) { mix(item.IsolatedPart ? *item.IsolatedPart+1 : 0); }
        for (const auto& part : ground ? item.VisibleParts() : std::span<const ModelPart>(item.Model->Parts)) {
            if (part.SkinIndex) { continue; }
            for (auto value : world(item, part).Elements) { mix(std::bit_cast<std::uint32_t>(value)); }
        }
    }
    if (stats) {
        stats->CandidateObjects = items.size();
        stats->RebuiltColliders = signature_ != signature;
    }
    if (signature_ == signature) {
        if (stats) { stats->CandidateTriangles = triangles_.size(); }
        return;
    }

    ParticleColliders next;
    for (const auto& item : items) {
        const unsigned category = item.Model->Terrain ? 0u : 1u;
        const auto objectGroups = scene.GetObject(item.Object).ParticleCollisionGroups;
        next.models_.push_back(item.Model);
        for (const auto& part : ground ? item.VisibleParts() : std::span<const ModelPart>(item.Model->Parts)) {
            if (part.SkinIndex) { continue; }
            const auto transform = world(item, part);
            for (const auto& primitive : item.Model->Meshes.at(part.MeshIndex).Primitives) {
                const auto& mesh = primitive.Geometry;
                if (mesh.Indices.size() / 3 > MaxTriangles - next.triangles_.size()) {
                    if (ground) { continue; }
                    throw std::length_error("Particle colliders exceed 1,048,576 rigid triangles.");
                }
                std::vector<Vec3> points;
                points.reserve(mesh.Vertices.size());
                for (const auto& vertex : mesh.Vertices) {
                    points.push_back(transform.TransformPoint({vertex.Position[0], vertex.Position[1], vertex.Position[2]}));
                }
                for (std::size_t i = 0; i + 2 < mesh.Indices.size(); i += 3) {
                    const auto a = points.at(mesh.Indices[i]), b = points.at(mesh.Indices[i + 1]), c = points.at(mesh.Indices[i + 2]);
                    if (!ValidPoint(a) || !ValidPoint(b) || !ValidPoint(c)) { continue; }
                    next.triangles_.push_back({a, b, c, {Min(a, Min(b,c)), Max(a, Max(b,c))}, category, objectGroups});
                }
            }
        }
    }
    if (!next.triangles_.empty()) { next.Build(0, next.triangles_.size()); }
    next.signature_ = signature;
    *this = std::move(next);
    if (stats) { stats->CandidateTriangles = triangles_.size(); }
}

std::size_t ParticleColliders::Build(std::size_t first, std::size_t last) {
    Bounds bounds = triangles_[first].Box;
    std::array<std::uint32_t, 2> groups{};
    for (std::size_t i = first; i < last; ++i) {
        bounds.Min = Min(bounds.Min, triangles_[i].Box.Min);
        bounds.Max = Max(bounds.Max, triangles_[i].Box.Max);
        groups[triangles_[i].Category] |= triangles_[i].Groups;
    }
    const auto index = nodes_.size();
    nodes_.push_back({bounds, first, last - first, 0, groups});
    if (last - first <= 8) { return index; }
    const auto extent = ParticleSubtract(bounds.Max, bounds.Min);
    const unsigned axis = extent.X >= extent.Y && extent.X >= extent.Z ? 0 : extent.Y >= extent.Z ? 1 : 2;
    const auto split = first + (last - first) / 2;
    std::nth_element(triangles_.begin() + first, triangles_.begin() + split, triangles_.begin() + last,
        [axis](const Triangle& a, const Triangle& b) {
            return Axis(a.Box.Min,axis) + Axis(a.Box.Max,axis) < Axis(b.Box.Min,axis) + Axis(b.Box.Max,axis);
        });
    Build(first, split);
    const auto right = Build(split, last);
    nodes_[index].Right = right;
    nodes_[index].Count = 0;
    return index;
}

std::optional<ParticleHit> ParticleColliders::Trace(Vec3 start, Vec3 end, ParticleColliderSource source,
                                                   std::uint32_t groups, ParticleUpdateStatistics* stats,float minUp) const noexcept {
    if (stats) { ++stats->SegmentQueries; }
    if (nodes_.empty() || !ValidPoint(start) || !ValidPoint(end)) { return {}; }
    const auto direction = ParticleSubtract(end, start);
    const auto mask = ParticleColliderMask(source);
    float closest = 1;
    std::optional<ParticleHit> hit;
    const auto visit = [&](auto&& self, std::size_t index) -> void {
        const auto& node = nodes_[index];
        const bool matches = ((mask & 1u) && (groups & node.Groups[0])) || ((mask & 2u) && (groups & node.Groups[1]));
        if (!matches || !Intersects(node.Box, start, direction, closest)) { return; }
        if (!node.Count) { self(self, index + 1); self(self, node.Right); return; }
        for (std::size_t i = node.First; i < node.First + node.Count; ++i) {
            const auto& tri = triangles_[i];
            if (!(mask & (1u << tri.Category)) || !(tri.Groups & groups)) { continue; }
            if (stats) { ++stats->TriangleTests; }
            const auto ab = ParticleSubtract(tri.B, tri.A), ac = ParticleSubtract(tri.C, tri.A);
            const auto p = Cross(direction, ac);
            const auto determinant = ParticleDot(ab, p);
            if (std::abs(determinant) <= 1e-15f) { continue; }
            const auto delta = ParticleSubtract(start, tri.A), q = Cross(delta, ab);
            const auto u = ParticleDot(delta, p) / determinant, v = ParticleDot(direction, q) / determinant;
            const auto t = ParticleDot(ac, q) / determinant;
            if (u < -1e-6f || v < -1e-6f || u + v > 1.000001f || t < 0 || t > closest) { continue; }
            const auto n = Cross(ab, ac);
            const auto length = std::hypot(n.X, n.Y, n.Z);
            if (!length) { continue; }
            const auto normal=ParticleScale(n,(ParticleDot(direction,n) > 0 ? -1.0f : 1.0f)/length);
            if (minUp>0 && normal.Y<minUp) { continue; }
            closest = t;
            hit = ParticleHit{t,normal};
        }
    };
    visit(visit, 0);
    return hit;
}
} // namespace lv::detail
