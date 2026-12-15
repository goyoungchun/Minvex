#pragma once

#include <minvex/Scene.h>
#include <minvex/Quality.h>
#include "MeshRenderer.h"

#include <memory>
#include <functional>
#include <unordered_map>

namespace lv::detail {

class ParticleRenderer;
enum class SceneColorPhase { All, Opaque, Transparent, Reflection };

struct SkyReflectionSampling {
    sg_view View{};
    sg_sampler Sampler{};
    bool Encoded = false;
    int MipLevels = 1;
};

struct SceneRenderStats {
    std::size_t ResidentModels = 0;
    std::size_t ResidentPrimitives = 0;
    std::size_t ResidentImages = 0;
    std::size_t LastDrawCalls = 0;
    std::size_t LastCulledParts = 0;
    std::uint64_t LastTriangles = 0, LogicalTextureBytes = 0, LogicalBufferBytes = 0;
    std::uint64_t ResidentAssetSignature = 0;
    int MaxResidentTextureSize = 0;
    std::uint64_t LastShadowDrawCalls=0,LastShadowTriangles=0;
    std::uint64_t LastLocalShadowDrawCalls=0,LastLocalShadowTriangles=0;
    std::uint64_t LastWireLines=0;
    OptimizationStatistics Optimization;
};

// Context/thread ownership stays with the caller. Prepare outside a render pass,
// Draw inside it, and destroy before sg_shutdown().
class SceneRenderer final {
public:
    explicit SceneRenderer(RenderSettings settings = {}, std::shared_ptr<MeshResourceCache> cache = {});
    ~SceneRenderer();
    SceneRenderer(const SceneRenderer&) = delete;
    SceneRenderer& operator=(const SceneRenderer&) = delete;

    void Prepare(const Scene& scene);
    void Prepare(const Scene& scene, std::vector<RenderItem> items);
    void Prepare(const Scene& scene, std::vector<RenderItem> items, const Camera& camera,
                 const Camera* reflection = nullptr);
    std::span<const RenderItem> Items() const noexcept { return items_; }
    void Draw(const Scene& scene, float aspect,const ShadowSampling& shadow={});
    void Draw(const Scene& scene, const Camera& camera, float aspect, const ShadowSampling& shadow,
              const SkyReflectionSampling& sky = {},SceneColorPhase phase=SceneColorPhase::All,float clipY=0,
              const std::function<void()>& afterOpaque={});
    void DrawShadow(const Scene& scene,const Mat4& lightViewProjection,ShaderVec4 radial={},bool append=false);
    void ResetShadowStatistics() noexcept {stats_.LastShadowDrawCalls=stats_.LastShadowTriangles=stats_.LastLocalShadowDrawCalls=stats_.LastLocalShadowTriangles=0;}
    void SetLocalShadowStatistics(std::uint64_t calls,std::uint64_t triangles) noexcept {stats_.LastLocalShadowDrawCalls=calls;stats_.LastLocalShadowTriangles=triangles;}
    void RecordShadowClear() noexcept {++stats_.LastShadowDrawCalls;++stats_.LastShadowTriangles;}
    Mat4 ShadowViewProjection(const Scene& scene, Vec3* extent=nullptr) const;
    SceneRenderStats GetStats() const noexcept { return stats_; }
    void Clear() noexcept;
    void SetDrawSettings(const RenderSettings& settings) noexcept {settings_=settings;}
    void SetDebugOptions(const DebugOptions& options) noexcept {debug_=options;}
    void Inspect(std::vector<DebugResource>& resources) const;
    std::span<const ParticleEmitterDebugInfo> ParticleDiagnostics() const noexcept;
    const std::vector<ObjectInstancingDebugInfo>& InstancingDiagnostics() const noexcept {return instancingDiagnostics_;}
    void SetViewport(float aspect,int height) noexcept {aspect_=aspect;height_=height;viewportKnown_=true;}
    bool NeedsSkyReflection() const noexcept { return needsSkyReflection_; }

private:
    struct GpuModel;
    struct AreaLookup;
    struct EnvironmentTexture;
    struct ClothStream;
    std::shared_ptr<MeshResourceCache> meshResources_;
    std::unique_ptr<AreaLookup> area_;
    std::unique_ptr<EnvironmentTexture> environment_;
    std::unique_ptr<ParticleRenderer> particles_;
    std::vector<RenderItem> items_; // One pose/world snapshot shared by every pass of this frame.
    bool extendedLighting_=false, pbrPipeline_=false;
    bool needsSkyReflection_=false;
    std::unordered_map<const ModelAsset*, std::unique_ptr<GpuModel>> models_;
    std::unordered_map<ObjectId, std::unique_ptr<ClothStream>> clothStreams_;
    std::vector<Vertex> clothUpload_;
    SceneRenderStats stats_;
    RenderSettings settings_;
    DebugOptions debug_;
    enum class BatchPass { Main, Reflection, Shadow };
    struct BatchKey {
        MeshRenderer* Mesh;
        unsigned Lod;
        bool Mirrored; // Negative model determinant, independent of the camera.
        BatchPass Pass;
        bool operator==(const BatchKey&) const = default;
    };
    struct BatchHash {
        std::size_t operator()(const BatchKey& k) const noexcept {
            return reinterpret_cast<std::uintptr_t>(k.Mesh) ^ (k.Lod<<3) ^
                   (static_cast<std::size_t>(k.Pass)<<1) ^ static_cast<std::size_t>(k.Mirrored);
        }
    };
    struct Batch;
    std::unordered_map<BatchKey,std::unique_ptr<Batch>,BatchHash> batches_;
    std::vector<std::uint8_t> coveredByBatch_;
    std::vector<ObjectInstancingDebugInfo> instancingDiagnostics_;
    float aspect_=1;int height_=720;bool viewportKnown_=false;
    void PrepareBatches(const Camera& camera, const Camera* reflection);
    unsigned Lod(const Camera& camera,const Bounds& bounds,const Mat4& world,std::size_t levels) const;
    void DrawImpl(const Scene& scene,const Camera& camera,const Mat4& viewProjection,bool shadowPass,
                  const ShadowSampling& shadow,ShaderVec4 radial={},const SkyReflectionSampling& sky={},
                  SceneColorPhase phase=SceneColorPhase::All,float clipY=0,
                  const std::function<void()>& afterOpaque={});
};

} // namespace lv::detail
