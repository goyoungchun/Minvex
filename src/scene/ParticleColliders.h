#pragma once

#include <minvex/Scene.h>

namespace lv::detail {

struct ParticleHit {
    float Fraction = 0;
    Vec3 Normal{};
};

class ParticleColliders {
public:
    void Prepare(const Scene& scene, const std::array<std::uint32_t, 2>& groups, ParticleUpdateStatistics* stats);
    void PrepareGround(const Scene& scene);
    bool Empty() const noexcept { return nodes_.empty(); }
    std::optional<ParticleHit> Trace(Vec3 start, Vec3 end, ParticleColliderSource source,
                                    std::uint32_t groups, ParticleUpdateStatistics* stats, float minUp = 0) const noexcept;

private:
    void PrepareItems(const Scene& scene,std::span<const RenderItem> items,const std::array<std::uint32_t,2>& groups,
                      ParticleUpdateStatistics* stats,bool ground);
    struct Triangle { Vec3 A, B, C; Bounds Box; unsigned Category; std::uint32_t Groups; };
    struct Node { Bounds Box; std::size_t First, Count, Right; std::array<std::uint32_t, 2> Groups; };
    std::size_t Build(std::size_t first, std::size_t last);
    std::vector<Triangle> triangles_;
    std::vector<Node> nodes_;
    std::vector<ModelHandle> models_;
    std::uint64_t signature_ = 0;
};

Vec3 ParticleAdd(Vec3 a, Vec3 b) noexcept;
Vec3 ParticleSubtract(Vec3 a, Vec3 b) noexcept;
Vec3 ParticleScale(Vec3 a, float scale) noexcept;
float ParticleDot(Vec3 a, Vec3 b) noexcept;
unsigned ParticleColliderMask(ParticleColliderSource source) noexcept;
} // namespace lv::detail
