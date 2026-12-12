#pragma once

#include <minvex/Math.h>
#include <minvex/Mesh.h>
#include <minvex/Scene.h>
#include <minvex/Quality.h>
#include <minvex/Debug.h>
#include <minvex/Optimization.h>

#include <sokol_gfx.h>
#include <span>
#if defined(__EMSCRIPTEN__)
#include <map>
#endif

struct material_params_t;

namespace lv::detail {

class MeshResourceCache;
struct MeshFallback;
std::shared_ptr<MeshResourceCache> CreateMeshResourceCache();
void PruneMeshResourceCache(MeshResourceCache& cache);

#if defined(__EMSCRIPTEN__)
inline constexpr std::size_t ShaderSkinJoints=48; // Fits WebGL2's minimum vertex-uniform limit.
#else
inline constexpr std::size_t ShaderSkinJoints=MaxSkinJoints;
#endif

struct alignas(16) ShaderVec4 { float X, Y, Z, W; };
struct LocalShadowSampling {
    std::array<Mat4,24> Matrices{};
    std::array<unsigned,8> FirstFace{}; // One based; zero = unshadowed.
    sg_view Texture{};sg_sampler Sampler{};
    int Columns=0,Rows=0,Resolution=0;
};
struct ShadowSampling {
    Mat4 ViewProjection=Mat4::Identity();
    sg_view Texture{};sg_sampler Sampler{};
    RenderSettings Settings;
    Vec3 Extent{1,1,1}; // Orthographic width, height and linear depth range, in world units.
    const LocalShadowSampling* Local=nullptr;
};
struct MeshLighting {
    ShaderVec4 Section{};
    sg_view NormalTexture{};sg_sampler NormalSampler{};
    sg_view TerrainWeights{};
    sg_sampler TerrainWeightSampler{};
    std::array<sg_view,3> TerrainTiles{};
    sg_view TerrainNormals{};
    ShaderVec4 TerrainScaleX{},TerrainScaleZ{},TerrainRoughness{},TerrainProjection{},TerrainNormalStrength{},TerrainVariation{};
    std::span<const PointLight> Points;
    std::span<const SpotLight> Spots;
    std::span<const RectLight> Rects;
    AmbientLight Ambient;
    sg_view LtcMatrix{},LtcAmplitude{};sg_sampler LtcSampler{};
    const ShadowSampling* Shadow=nullptr;
    bool Advanced=false;
    DebugOptions Debug;
    float NearPlane=.1f,FarPlane=1000;
    bool Orthographic=false;
    bool Pbr=false;
    sg_view EnvironmentTexture{};
    sg_sampler EnvironmentSampler{};
    std::span<const Vec3> EnvironmentDiffuse;
    float EnvironmentRotation=0, EnvironmentIntensity=0, EnvironmentScale=1;
    float EnvironmentMaxLod=0;
    bool EnvironmentLdr=false;
    float SkyReflectionMode=0; // 1 linear, 2 sqrt-encoded LDR.
    ShaderVec4 CloudLayer{}, CloudField{}, CloudOptions{};
    ShaderVec4 ReflectionClip{};
    Vec3 Eye{},ViewDirection{0,0,1};
    sg_view MetallicRoughnessTexture{};sg_sampler MetallicRoughnessSampler{};
    sg_view EmissiveTexture{},OcclusionTexture{};
    sg_sampler EmissiveSampler{},OcclusionSampler{};
    bool PackedOcclusion=false;
    std::span<const float> MorphWeights;
    ObjectId Object=NoObject;JointId Node=NoJoint;
    sg_buffer VertexOverride{};
    sg_buffer Instances{};int InstanceCount=0;unsigned Lod=0;bool Mirrored=false;
};

material_params_t PrepareMaterialUniforms(const DirectionalLight& light,const MeshLighting& lighting);

// Internal mesh renderer. The caller owns the graphics context and pass.
// All calls and destruction must occur on the context's rendering thread.
class MeshRenderer final {
public:
    MeshRenderer() = default;
    ~MeshRenderer();
    MeshRenderer(const MeshRenderer&) = delete;
    MeshRenderer& operator=(const MeshRenderer&) = delete;

    void Initialize(const MeshData& mesh, bool doubleSided = false, bool skinned = false, int samples = 1, sg_pixel_format colorFormat=SG_PIXELFORMAT_NONE, bool shadow=false,std::span<const MeshLod> lods={},std::span<const MorphTarget> morphs={},const MeshPrimitive* source=nullptr,bool extendedLighting=false,bool pbr=false,std::shared_ptr<MeshResourceCache> cache={});
#if defined(__EMSCRIPTEN__)
    void PruneWebDeformation(std::span<const ObjectId> live);
    std::uint64_t WebDeformationBytes() const noexcept;
#endif
    void Draw(const Mat4& model, const Mat4& viewProjection, const DirectionalLight& light = {},
              const MaterialAsset& material = {}, sg_view texture = {}, sg_sampler sampler = {}, std::span<const Mat4> palette = {}, bool forceUnlit = false, const MeshLighting& lighting={}) const;
    void DrawPrepared(const Mat4& model,const Mat4& viewProjection,material_params_t& uniforms,sg_pipeline& activePipeline,
                      const MaterialAsset& material,sg_view texture,sg_sampler sampler,std::span<const Mat4> palette,
                      bool forceUnlit,const MeshLighting& lighting) const;
    void DrawShadow(const Mat4& model,const Mat4& lightViewProjection,const MaterialAsset& material,sg_view texture,sg_sampler sampler,std::span<const Mat4> palette,const MeshLighting& instances,ShaderVec4 radial,sg_pipeline& activePipeline) const;
    void Shutdown() noexcept;
    void PrepareWireframe(const MeshData& mesh);
    void Inspect(std::vector<DebugResource>& resources) const;
    void PrepareInstances();
    void PrepareDoubleSided();
    void PrepareAlphaBlend(bool doubleSided);
    void RemapVertices(std::span<const Vertex> vertices, std::vector<Vertex>& output) const;
    std::size_t TriangleCount(unsigned lod=0) const noexcept {return (lod && lod<=lodCounts_.size() ? lodCounts_[lod-1]:indexCount_)/3;}

private:
    std::shared_ptr<MeshResourceCache> cache_;
    std::shared_ptr<MeshFallback> fallback_;
    std::vector<std::shared_ptr<sg_shader>> shaderRefs_;
    std::vector<std::shared_ptr<sg_pipeline>> pipelineRefs_;
    sg_shader UseShader(const sg_shader_desc* desc, const char* name);
    const sg_shader_desc* ColorShader(bool instanced) const;
    sg_pipeline UsePipeline(const sg_pipeline_desc& desc, const char* name);
    sg_buffer vertices_{};
    sg_buffer indices_{};
    std::vector<std::uint32_t> vertexRemap_;
    bool extendedLighting_=false,pbr_=false;
    sg_shader shader_{};
    sg_pipeline pipelines_[2]{};
    sg_pipeline doubleSidedPipelines_[2]{},doubleSidedShadowPipelines_[2]{};
    sg_pipeline blendPipelines_[2][2]{};
    bool doubleSided_=false;
    sg_buffer morphBuffer_{};sg_view morphView_{};
    std::size_t morphCount_=0,morphVertices_=0;
    void ApplyMorph(std::span<const float> weights) const;
#if defined(__EMSCRIPTEN__)
    const MeshPrimitive* webSource_=nullptr;std::vector<std::uint32_t> webRemap_;
    struct WebStream {sg_buffer Buffer{};std::vector<float> Weights;std::vector<Vertex> Vertices;std::uint32_t Frame=UINT32_MAX;};
    mutable std::map<std::pair<ObjectId,JointId>,WebStream> webStreams_;
    sg_buffer WebDeformation(const MeshLighting& lighting,std::span<const Mat4> cpuPalette) const;
#endif
    sg_shader shadowShader_{};sg_pipeline shadowPipelines_[2]{};
    int indexCount_ = 0;
    bool skinned_ = false;
    sg_buffer edges_{};
    sg_pipeline wirePipelines_[2]{};
    int edgeIndexCount_=0;
    std::vector<sg_buffer> lodBuffers_;std::vector<int> lodCounts_;
    sg_shader instanceShader_{};sg_pipeline instancePipelines_[2]{};
    sg_shader shadowInstanceShader_{};sg_pipeline shadowInstancePipelines_[2]{};
};

} // namespace lv::detail
