#include "renderer/MeshRenderer.h"

#include "mesh.glsl.h"
#include "DebugResources.h"
#include "optimization/IndexPacking.h"
#include "platform/GpuResourceError.h"
#include "LightMath.h"

#include <cstddef>
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <stdexcept>
#include <type_traits>
#include <unordered_map>

namespace lv::detail {

static_assert(sizeof(Mat4) == 64 && std::is_trivially_copyable_v<Mat4>);
static_assert(std::extent_v<decltype(skin_params_t::joint_matrices)> == ShaderSkinJoints);
static_assert(alignof(mesh_params_t) >= 16 && offsetof(mesh_params_t, normal_matrix) == 64);
static_assert(std::is_standard_layout_v<Vertex>);

namespace {
void ApplyMeshPipeline(sg_pipeline pipeline, sg_pipeline& active) {
    if (pipeline.id && pipeline.id == active.id) { return; }
    sg_apply_pipeline(pipeline);
    active = pipeline;
}
}

struct MeshFallback {
    sg_image Image{};
    sg_view View{};
    sg_image NormalArray{};
    sg_view NormalArrayView{};
    sg_sampler Linear{}, Nearest{};

    ~MeshFallback() {
        if (!sg_isvalid()) { return; }
        if (Nearest.id) { sg_destroy_sampler(Nearest); }
        if (Linear.id) { sg_destroy_sampler(Linear); }
        if (NormalArrayView.id) { sg_destroy_view(NormalArrayView); }
        if (NormalArray.id) { sg_destroy_image(NormalArray); }
        if (View.id) { sg_destroy_view(View); }
        if (Image.id) { sg_destroy_image(Image); }
    }
};

// A quality switch prepares a second renderer before retiring the first one.
// Keep immutable buffers and their matching vertex order alive as one unit.
struct MeshGeometry {
    sg_buffer Vertices{},Indices{},MorphBuffer{};
    sg_view MorphView{};
    std::vector<sg_buffer> LodBuffers;
    std::vector<std::uint32_t> VertexRemap;

    MeshGeometry()=default;
    MeshGeometry(const MeshGeometry&)=delete;
    MeshGeometry& operator=(const MeshGeometry&)=delete;
    ~MeshGeometry() {
        if (!sg_isvalid()) {return;}
        if (MorphView.id) {sg_destroy_view(MorphView);}
        if (MorphBuffer.id) {sg_destroy_buffer(MorphBuffer);}
        for (auto b:LodBuffers) {if (b.id) {sg_destroy_buffer(b);}}
        if (Indices.id) {sg_destroy_buffer(Indices);}
        if (Vertices.id) {sg_destroy_buffer(Vertices);}
    }
    void Upload(const MeshData& mesh,std::span<const MeshLod> lods,
                std::span<const MorphTarget> morphs,sg_index_type indexType);
};

class MeshResourceCache {
    // The generated shader identifies the fixed vertex layout, including instance
    // attributes. Wireframe differs in primitive type and index format.
    struct PipelineKey {
        unsigned Shader;
        int Samples;
        sg_pixel_format Color, Depth;
        sg_index_type Index;
        sg_primitive_type Primitive;
        sg_face_winding Winding;
        sg_cull_mode Cull;
        bool Blended;
        auto operator<=>(const PipelineKey&) const = default;
    };

public:
    std::shared_ptr<const MeshGeometry> Geometry(const MeshData& mesh,std::span<const MeshLod> lods,
            std::span<const MorphTarget> morphs,sg_index_type indexType,const MeshPrimitive* source) {
        // GpuModel owns the immutable source for the lifetime of its renderers.
        // Coarsest-first optimization can change the base vertex order when LODs
        // are enabled. A primitive without reduced levels has only one layout.
        const bool share=source && &mesh==&source->Geometry &&
            (lods.empty() || (lods.data()==source->Lods.data() && lods.size()==source->Lods.size())) &&
            morphs.size()==source->MorphTargets.size() &&
            (morphs.empty() || morphs.data()==source->MorphTargets.data());
        const auto layout=lods.empty() ? 0u : 1u;
        if (share) {
            const auto found=geometry_.find(source);
            if (found!=geometry_.end()) {
                if (auto existing=found->second[layout].lock()) {return existing;}
            }
        }
        auto geometry=std::make_shared<MeshGeometry>();
        geometry->Upload(mesh,lods,morphs,indexType);
        if (share) {geometry_[source][layout]=geometry;}
        return geometry;
    }

    std::shared_ptr<sg_shader> Shader(const sg_shader_desc* desc, const char* name) {
        auto& entry = shaders_[desc];
        if (auto existing = entry.lock()) { return existing; }
        auto shader = std::shared_ptr<sg_shader>(new sg_shader{}, [](sg_shader* handle) {
            if (handle->id && sg_isvalid()) { sg_destroy_shader(*handle); }
            delete handle;
        });
        *shader = sg_make_shader(desc);
        RequireGpuResource(sg_query_shader_state(*shader), shader->id, ShaderPool, name);
        entry = shader;
        return shader;
    }

    std::shared_ptr<sg_pipeline> Pipeline(const sg_pipeline_desc& desc, const char* name) {
        const auto d = sg_query_pipeline_defaults(desc);
        const PipelineKey key{d.shader.id, d.sample_count, d.colors[0].pixel_format, d.depth.pixel_format,
            d.index_type, d.primitive_type, d.face_winding, d.cull_mode, d.colors[0].blend.enabled};
        auto& entry = pipelines_[key];
        if (auto existing = entry.lock()) { return existing; }
        auto pipeline = std::shared_ptr<sg_pipeline>(new sg_pipeline{}, [](sg_pipeline* handle) {
            if (handle->id && sg_isvalid()) { sg_destroy_pipeline(*handle); }
            delete handle;
        });
        *pipeline = sg_make_pipeline(desc);
        RequireGpuResource(sg_query_pipeline_state(*pipeline), pipeline->id, PipelinePool, name);
        entry = pipeline;
        return pipeline;
    }

    std::shared_ptr<MeshFallback> Fallback() {
        if (auto existing = fallback_.lock()) { return existing; }
        auto fallback = std::make_shared<MeshFallback>();
        const std::uint32_t white = 0xFFFFFFFF;
        sg_image_desc image{};
        image.width = image.height = 1;
        image.pixel_format = SG_PIXELFORMAT_SRGB8A8;
        image.data = SG_RANGE(white);
        fallback->Image = sg_make_image(image);
        RequireGpuResource(sg_query_image_state(fallback->Image), fallback->Image.id, ImagePool, "mesh fallback image");
        sg_view_desc view{};
        view.texture.image = fallback->Image;
        fallback->View = sg_make_view(view);
        RequireGpuResource(sg_query_view_state(fallback->View), fallback->View.id, ViewPool, "mesh fallback view");
        constexpr std::array<std::uint8_t,4> flat{128,128,255,255};
        image.type = SG_IMAGETYPE_ARRAY;
        image.num_slices = 1;
        image.pixel_format = SG_PIXELFORMAT_RGBA8;
        image.data = SG_RANGE(flat);
        fallback->NormalArray = sg_make_image(image);
        RequireGpuResource(sg_query_image_state(fallback->NormalArray), fallback->NormalArray.id, ImagePool, "flat normal array");
        view.texture.image = fallback->NormalArray;
        fallback->NormalArrayView = sg_make_view(view);
        RequireGpuResource(sg_query_view_state(fallback->NormalArrayView), fallback->NormalArrayView.id, ViewPool, "flat normal array view");
        sg_sampler_desc sampler{};
        sampler.min_filter = sampler.mag_filter = SG_FILTER_LINEAR;
        fallback->Linear = sg_make_sampler(sampler);
        RequireGpuResource(sg_query_sampler_state(fallback->Linear), fallback->Linear.id, SamplerPool, "mesh linear sampler");
        sampler.min_filter = sampler.mag_filter = SG_FILTER_NEAREST;
        fallback->Nearest = sg_make_sampler(sampler);
        RequireGpuResource(sg_query_sampler_state(fallback->Nearest), fallback->Nearest.id, SamplerPool, "mesh nearest sampler");
        fallback_ = fallback;
        return fallback;
    }

    // Retire only the departing primitive, including on a failed quality swap.
    // A full geometry scan on every frame would scale with the scene size.
    void PruneGeometry(const MeshPrimitive* source) {
        const auto entry=geometry_.find(source);
        if (entry!=geometry_.end() && entry->second[0].expired() && entry->second[1].expired()) {
            geometry_.erase(entry);
        }
    }

    void Prune() {
        std::erase_if(shaders_, [](const auto& entry) { return entry.second.expired(); });
        std::erase_if(pipelines_, [](const auto& entry) { return entry.second.expired(); });
    }

private:
    std::unordered_map<const MeshPrimitive*,std::array<std::weak_ptr<const MeshGeometry>,2>> geometry_;
    std::map<const sg_shader_desc*, std::weak_ptr<sg_shader>> shaders_;
    std::map<PipelineKey, std::weak_ptr<sg_pipeline>> pipelines_;
    std::weak_ptr<MeshFallback> fallback_;
};

std::shared_ptr<MeshResourceCache> CreateMeshResourceCache() { return std::make_shared<MeshResourceCache>(); }
void PruneMeshResourceCache(MeshResourceCache& cache) { cache.Prune(); }

sg_shader MeshRenderer::UseShader(const sg_shader_desc* desc, const char* name) {
    shaderRefs_.push_back(cache_->Shader(desc, name));
    return *shaderRefs_.back();
}

sg_pipeline MeshRenderer::UsePipeline(const sg_pipeline_desc& desc, const char* name) {
    pipelineRefs_.push_back(cache_->Pipeline(desc, name));
    return *pipelineRefs_.back();
}

MeshRenderer::~MeshRenderer() {
    Shutdown();
}

void MeshRenderer::RemapVertices(std::span<const Vertex> vertices, std::vector<Vertex>& output) const {
    if (!geometry_ || vertices.size() != geometry_->VertexRemap.size()) { throw std::logic_error("Deformed vertex count differs from the source mesh."); }
    output.resize(vertices.size());
    for (std::size_t i=0; i<vertices.size(); ++i) { output[geometry_->VertexRemap[i]] = vertices[i]; }
}

const sg_shader_desc* MeshRenderer::ColorShader(bool instanced) const {
    using Shader = decltype(&mesh_shader_desc);
    struct Variants {
        Shader Static, Skinned, Instanced;
#if !defined(__EMSCRIPTEN__)
        Shader Morph, MorphSkinned;
#endif
    };
#if defined(__EMSCRIPTEN__)
    const Variants simple{simple_mesh_shader_desc,simple_skin_shader_desc,simple_mesh_instances_shader_desc};
    const Variants litSimple{lit_simple_mesh_shader_desc,lit_simple_skin_shader_desc,lit_simple_mesh_instances_shader_desc};
    const Variants pbr{mesh_shader_desc,skin_shader_desc,mesh_instances_shader_desc};
    const Variants litPbr{lit_mesh_shader_desc,lit_skin_shader_desc,lit_mesh_instances_shader_desc};
#else
    const Variants simple{simple_mesh_shader_desc,simple_skin_shader_desc,simple_mesh_instances_shader_desc,
        simple_morph_mesh_shader_desc,simple_morph_skin_shader_desc};
    const Variants litSimple{lit_simple_mesh_shader_desc,lit_simple_skin_shader_desc,lit_simple_mesh_instances_shader_desc,
        lit_simple_morph_mesh_shader_desc,lit_simple_morph_skin_shader_desc};
    const Variants pbr{mesh_shader_desc,skin_shader_desc,mesh_instances_shader_desc,morph_mesh_shader_desc,morph_skin_shader_desc};
    const Variants litPbr{lit_mesh_shader_desc,lit_skin_shader_desc,lit_mesh_instances_shader_desc,
        lit_morph_mesh_shader_desc,lit_morph_skin_shader_desc};
#endif
    const auto& variants = extendedLighting_ ? (pbr_ ? litPbr : litSimple) : (pbr_ ? pbr : simple);
    const auto backend = sg_query_backend();
    if (instanced) { return variants.Instanced(backend); }
#if !defined(__EMSCRIPTEN__)
    if (morphCount_) { return (skinned_ ? variants.MorphSkinned : variants.Morph)(backend); }
#endif
    return (skinned_ ? variants.Skinned : variants.Static)(backend);
}

void MeshGeometry::Upload(const MeshData& mesh,std::span<const MeshLod> lods,
                          [[maybe_unused]] std::span<const MorphTarget> morphs,sg_index_type indexType) {
    auto optimized=OptimizeMesh(mesh,lods);
    const auto& data=optimized.Geometry;
    VertexRemap=std::move(optimized.VertexRemap);
    sg_buffer_desc vertexDesc{};
    vertexDesc.data = {data.Vertices.data(), data.Vertices.size() * sizeof(Vertex)};
    vertexDesc.label = "minvex-mesh-vertices";
    Vertices = sg_make_buffer(vertexDesc);
    RequireGpuResource(sg_query_buffer_state(Vertices), Vertices.id, BufferPool, "mesh vertex buffer");

    sg_buffer_desc indexDesc{};
    indexDesc.usage.index_buffer = true;
    indexDesc.label = "minvex-mesh-indices";
    const auto uploadIndices=[&](std::span<const std::uint32_t> indices) {
        const auto packed=indexType==SG_INDEXTYPE_UINT16 ? PackIndices16(indices):std::vector<std::uint16_t>{};
        indexDesc.data=indexType==SG_INDEXTYPE_UINT16 ? sg_range{packed.data(),packed.size()*sizeof(std::uint16_t)}
                                                      : sg_range{indices.data(),indices.size()*sizeof(std::uint32_t)};
        return sg_make_buffer(indexDesc);
    };
    Indices = uploadIndices(data.Indices);
    RequireGpuResource(sg_query_buffer_state(Indices), Indices.id, BufferPool, "mesh index buffer");
    LodBuffers.reserve(optimized.Lods.size());
    for (const auto& level : optimized.Lods) {
        indexDesc.label = "mesh-lod-indices";
        const auto buffer = uploadIndices(level.Indices);
        LodBuffers.push_back(buffer);
        RequireGpuResource(sg_query_buffer_state(buffer), buffer.id, BufferPool, "mesh LOD index buffer");
    }
#if !defined(__EMSCRIPTEN__)
    if (!morphs.empty()) {
        const auto count=mesh.Vertices.size();
        static_assert(sizeof(morph_delta_t)==48);
        std::vector<morph_delta_t> deltas(morphs.size()*count);
        for (std::size_t t=0;t<morphs.size();++t) {
            const auto& target=morphs[t];
            for (const auto* channel:{&target.PositionDeltas,&target.NormalDeltas,&target.TangentDeltas}) {
                if (!channel->empty() && channel->size()!=count) {throw std::invalid_argument("Morph GPU delta count mismatch.");}
            }
            for (std::size_t v=0;v<count;++v) {
                auto& delta=deltas[t*count+VertexRemap[v]];
                const auto value=[&](const auto& channel) {
                    const auto xyz=channel.empty() ? Vec3{}:channel[v];
                    return ShaderVec4{xyz.X,xyz.Y,xyz.Z,0};
                };
                delta.position=value(target.PositionDeltas);
                delta.normal=value(target.NormalDeltas);
                delta.tangent=value(target.TangentDeltas);
            }
        }
        sg_buffer_desc b{};
        b.usage.storage_buffer=true;
        b.data={deltas.data(),deltas.size()*sizeof(morph_delta_t)};
        b.label="morph-deltas";
        MorphBuffer=sg_make_buffer(b);
        RequireGpuResource(sg_query_buffer_state(MorphBuffer), MorphBuffer.id, BufferPool, "morph storage buffer");
        sg_view_desc view{};
        view.storage_buffer.buffer=MorphBuffer;
        MorphView=sg_make_view(view);
        RequireGpuResource(sg_query_view_state(MorphView), MorphView.id, ViewPool, "morph storage view");
    }
#endif
}

void MeshRenderer::Initialize(const MeshData& mesh, bool doubleSided, bool skinned, int samples,sg_pixel_format colorFormat,bool shadow,std::span<const MeshLod> lods,std::span<const MorphTarget> morphs,const MeshPrimitive* source,bool extendedLighting,bool pbr,std::shared_ptr<MeshResourceCache> cache) {
    if (geometry_ || shader_.id || pipelines_[0].id) {
        throw std::logic_error("MeshRenderer is already initialized.");
    }
    if (!sg_isvalid()) {
        throw std::logic_error("Initialize Sokol GFX before creating the mesh renderer.");
    }
    struct Rollback {
        MeshRenderer& Renderer;
        bool Committed = false;
        ~Rollback() { if (!Committed) { Renderer.Shutdown(); } }
    } rollback{*this};
    cache_ = cache ? std::move(cache) : CreateMeshResourceCache();
    extendedLighting_=extendedLighting;
    pbr_=pbr;
    morphCount_=morphs.size();morphVertices_=mesh.Vertices.size();
    if (morphCount_>MaxMorphTargets || (morphCount_ && (morphVertices_>16777216 || !lods.empty()))) {throw std::length_error("Morph GPU limit exceeded or incompatible reduced LOD.");}
#if defined(__EMSCRIPTEN__)
    if (morphCount_ && !source) {throw std::invalid_argument("CPU Morph requires its immutable source primitive.");}
#endif
    source_=source;
    const auto indexType=IndexElementBytes(mesh.Vertices.size())==2 ? SG_INDEXTYPE_UINT16:SG_INDEXTYPE_UINT32;
    geometry_=cache_->Geometry(mesh,lods,morphs,indexType,source);
    for (const auto& level:lods) {lodCounts_.push_back(static_cast<int>(level.Indices.size()));}
    skinned_ = skinned;
    doubleSided_=doubleSided;
    shader_ = UseShader(ColorShader(false), "mesh shader");



    sg_pipeline_desc pipelineDesc{};
    pipelineDesc.shader = shader_;
    pipelineDesc.sample_count=samples;
    if (colorFormat != SG_PIXELFORMAT_NONE) {pipelineDesc.colors[0].pixel_format=colorFormat;}
    pipelineDesc.layout.buffers[0].stride = sizeof(Vertex);
    pipelineDesc.layout.attrs[ATTR_mesh_position].format = SG_VERTEXFORMAT_FLOAT3;
    pipelineDesc.layout.attrs[ATTR_mesh_position].offset = offsetof(Vertex, Position);
    pipelineDesc.layout.attrs[ATTR_mesh_normal].format = SG_VERTEXFORMAT_FLOAT3;
    pipelineDesc.layout.attrs[ATTR_mesh_normal].offset = offsetof(Vertex, Normal);
    pipelineDesc.layout.attrs[ATTR_mesh_color0].format = SG_VERTEXFORMAT_FLOAT4;
    pipelineDesc.layout.attrs[ATTR_mesh_color0].offset = offsetof(Vertex, Color);
    pipelineDesc.layout.attrs[ATTR_mesh_texcoord0].format = SG_VERTEXFORMAT_FLOAT2;
    pipelineDesc.layout.attrs[ATTR_mesh_texcoord0].offset = offsetof(Vertex, TexCoord);
    pipelineDesc.layout.attrs[ATTR_mesh_tangent].format=SG_VERTEXFORMAT_FLOAT4;pipelineDesc.layout.attrs[ATTR_mesh_tangent].offset=offsetof(Vertex,Tangent);
    static_assert(ATTR_mesh_position == ATTR_skin_position && ATTR_mesh_normal == ATTR_skin_normal && ATTR_mesh_color0 == ATTR_skin_color0 && ATTR_mesh_texcoord0 == ATTR_skin_texcoord0);
    if (skinned) {
        pipelineDesc.layout.attrs[ATTR_skin_joint_indices].format = SG_VERTEXFORMAT_USHORT4;
        pipelineDesc.layout.attrs[ATTR_skin_joint_indices].offset = offsetof(Vertex,Joints);
        pipelineDesc.layout.attrs[ATTR_skin_joint_weights].format = SG_VERTEXFORMAT_FLOAT4;
        pipelineDesc.layout.attrs[ATTR_skin_joint_weights].offset = offsetof(Vertex,Weights);
    }
    pipelineDesc.index_type = indexType;
    pipelineDesc.cull_mode = skinned ? SG_CULLMODE_NONE : SG_CULLMODE_BACK;
    pipelineDesc.depth.write_enabled = true;
    pipelineDesc.depth.compare = SG_COMPAREFUNC_LESS_EQUAL;
    pipelineDesc.label = "minvex-mesh-pipeline";
    for (int i = 0; i < 2; ++i) {
        pipelineDesc.face_winding = i == 0 ? SG_FACEWINDING_CCW : SG_FACEWINDING_CW;
        pipelines_[i] = UsePipeline(pipelineDesc, "mesh pipeline");
    }
    if (shadow) {
#if defined(__EMSCRIPTEN__)
        shadowShader_=UseShader(skinned ? shadow_skin_shader_desc(sg_query_backend()):shadow_mesh_shader_desc(sg_query_backend()), "mesh shadow shader");
#else
        shadowShader_=UseShader(morphCount_ ? (skinned ? morph_shadow_skin_shader_desc(sg_query_backend()):morph_shadow_mesh_shader_desc(sg_query_backend())):(skinned ? shadow_skin_shader_desc(sg_query_backend()):shadow_mesh_shader_desc(sg_query_backend())), "mesh shadow shader");
#endif
        sg_pipeline_desc d{};d.shader=shadowShader_;d.sample_count=1;d.colors[0].pixel_format=SG_PIXELFORMAT_R32F;d.depth.pixel_format=SG_PIXELFORMAT_DEPTH;d.depth.compare=SG_COMPAREFUNC_LESS_EQUAL;d.depth.write_enabled=true;d.index_type=indexType;d.cull_mode=skinned ? SG_CULLMODE_NONE:SG_CULLMODE_BACK;d.layout.buffers[0].stride=sizeof(Vertex);
        const auto attr=[&](int index,sg_vertex_format format,int offset) {d.layout.attrs[index].format=format;d.layout.attrs[index].offset=offset;};
        if (skinned) {attr(ATTR_shadow_skin_position,SG_VERTEXFORMAT_FLOAT3,offsetof(Vertex,Position));attr(ATTR_shadow_skin_color0,SG_VERTEXFORMAT_FLOAT4,offsetof(Vertex,Color));attr(ATTR_shadow_skin_texcoord0,SG_VERTEXFORMAT_FLOAT2,offsetof(Vertex,TexCoord));attr(ATTR_shadow_skin_joint_indices,SG_VERTEXFORMAT_USHORT4,offsetof(Vertex,Joints));attr(ATTR_shadow_skin_joint_weights,SG_VERTEXFORMAT_FLOAT4,offsetof(Vertex,Weights));}
        else {attr(ATTR_shadow_mesh_position,SG_VERTEXFORMAT_FLOAT3,offsetof(Vertex,Position));attr(ATTR_shadow_mesh_color0,SG_VERTEXFORMAT_FLOAT4,offsetof(Vertex,Color));attr(ATTR_shadow_mesh_texcoord0,SG_VERTEXFORMAT_FLOAT2,offsetof(Vertex,TexCoord));}
        for (int i = 0; i < 2; ++i) {
            d.face_winding = i == 0 ? SG_FACEWINDING_CCW : SG_FACEWINDING_CW;
            shadowPipelines_[i] = UsePipeline(d, "mesh shadow pipeline");
        }
    }
    if (doubleSided) { PrepareDoubleSided(); }
    fallback_ = cache_->Fallback();
    indexCount_ = static_cast<int>(mesh.Indices.size());
    rollback.Committed = true;
}

material_params_t PrepareMaterialUniforms(const DirectionalLight& light,const MeshLighting& lighting) {
    light.Validate();
    const auto length = std::hypot(double(light.Direction.X), double(light.Direction.Y), double(light.Direction.Z));
    material_params_t fragment{};
    fragment.section_plane={lighting.Section.X,lighting.Section.Y,lighting.Section.Z,lighting.Section.W};
    fragment.light_direction = {static_cast<float>(-light.Direction.X/length), static_cast<float>(-light.Direction.Y/length), static_cast<float>(-light.Direction.Z/length), light.Intensity};
    fragment.light_color = {light.Color.X, light.Color.Y, light.Color.Z, light.Ambient};
    fragment.cloud_shadow_layer=lighting.CloudLayer;
    fragment.cloud_shadow_field=lighting.CloudField;
    fragment.cloud_shadow_options=lighting.CloudOptions;
    fragment.reflection_clip=lighting.ReflectionClip;
    fragment.ambient_color={light.Ambient+lighting.Ambient.Color.X*lighting.Ambient.Intensity,light.Ambient+lighting.Ambient.Color.Y*lighting.Ambient.Intensity,light.Ambient+lighting.Ambient.Color.Z*lighting.Ambient.Intensity,0};
    if (lighting.EnvironmentTexture.id) {
        const float rotation = -lighting.EnvironmentRotation;
        fragment.environment_options = {std::cos(rotation),std::sin(rotation),lighting.EnvironmentIntensity,lighting.EnvironmentScale};
        fragment.ambient_color.W = lighting.EnvironmentLdr ? 1.f : 0.f;
        for (std::size_t i = 0; i < lighting.EnvironmentDiffuse.size(); ++i) {
            const auto color = lighting.EnvironmentDiffuse[i];
            fragment.environment_diffuse[i] = {color.X,color.Y,color.Z,0};
        }
        fragment.environment_diffuse[0].W = lighting.EnvironmentMaxLod;
        fragment.environment_diffuse[1].W = lighting.SkyReflectionMode;
    }
    fragment.options.W = lighting.Advanced ? 1.0f : 0.0f;
    fragment.eye_position={lighting.Eye.X,lighting.Eye.Y,lighting.Eye.Z,0};fragment.view_direction={lighting.ViewDirection.X,lighting.ViewDirection.Y,lighting.ViewDirection.Z,0};
    fragment.debug_options={static_cast<float>(lighting.Debug.View),lighting.NearPlane,lighting.FarPlane,lighting.Orthographic ? 1.0f:0.0f};
    if (lighting.Shadow) {
        const auto& s=lighting.Shadow->Settings;const auto e=lighting.Shadow->Extent;
        fragment.shadow_options={static_cast<float>(s.Shadow),1.0f/s.ShadowResolution,s.ShadowDepthBias,s.ShadowSlopeBias};
        fragment.shadow_geometry={e.Z,1.0f/e.X,1.0f/e.Y,std::tan(s.ShadowSourceAngle*.00872664626f)};
        fragment.pcss_options={static_cast<float>(s.ShadowBlockerSamples),static_cast<float>(s.ShadowFilterSamples),s.ShadowMaxFilterRadius,0};
    }
    std::size_t local=0;
    const auto point=[&](Vec3 position,Vec3 color,float intensity,float range) {fragment.local_positions[local]={position.X,position.Y,position.Z,range};fragment.local_colors[local]={color.X,color.Y,color.Z,intensity};};
    for (const auto& l:lighting.Points) {if (local >= MaxLocalLights) {throw std::invalid_argument("Local light limit exceeded.");}point(l.Position,l.Color,l.Intensity,l.Range);++local;}
    for (const auto& l:lighting.Spots) {if (local >= MaxLocalLights) {throw std::invalid_argument("Local light limit exceeded.");}point(l.Position,l.Color,l.Intensity,l.Range);const auto n=std::hypot(double(l.Direction.X),double(l.Direction.Y),double(l.Direction.Z));fragment.local_directions[local]={static_cast<float>(l.Direction.X/n),static_cast<float>(l.Direction.Y/n),static_cast<float>(l.Direction.Z/n),std::cos(l.OuterConeRadians)};fragment.local_cones[local]={std::cos(l.InnerConeRadians),1,0,0};++local;}
    fragment.options.Z=static_cast<float>(local);
    if (lighting.Advanced) {
        fragment.rect_meta.X=static_cast<float>(lighting.Rects.size());
        for (std::size_t i=0;i<lighting.Rects.size();++i) {const auto& l=lighting.Rects[i];const auto axes=RectAxes(l);fragment.rect_positions[i]={l.Position.X,l.Position.Y,l.Position.Z,l.Range};fragment.rect_right[i]={axes[0].X*l.Width*.5f,axes[0].Y*l.Width*.5f,axes[0].Z*l.Width*.5f,0};fragment.rect_up[i]={axes[1].X*l.Height*.5f,axes[1].Y*l.Height*.5f,axes[1].Z*l.Height*.5f,0};fragment.rect_colors[i]={l.Color.X,l.Color.Y,l.Color.Z,l.Intensity};fragment.rect_options[i]={l.TwoSided ? 1.0f:0.0f,0,0,0};}
        if (lighting.Shadow&&lighting.Shadow->Local) {const auto& atlas=*lighting.Shadow->Local;fragment.local_atlas={static_cast<float>(atlas.Columns),static_cast<float>(atlas.Rows),1.0f/atlas.Resolution,1.0f/atlas.Columns};for(std::size_t i=0;i<atlas.Matrices.size();++i){fragment.local_shadow_matrices[i]=atlas.Matrices[i];}
            std::size_t index=0;const auto add=[&](const auto& l) {fragment.local_shadow_params[index]={static_cast<float>(atlas.FirstFace[index]),l.Shadow.Filter==LocalShadowFilter::Pcf ? 1.0f:0.0f,l.Shadow.DepthBias/l.Range,l.Shadow.SlopeBias/l.Range};++index;};for(const auto& l:lighting.Points){add(l);}for(const auto& l:lighting.Spots){add(l);}
        }
    }
    return fragment;
}

void MeshRenderer::Draw(const Mat4& model,const Mat4& viewProjection,const DirectionalLight& light,
                        const MaterialAsset& material,sg_view texture,sg_sampler sampler,std::span<const Mat4> palette,
                        bool forceUnlit,const MeshLighting& lighting) const {
    alignas(16) auto fragment=PrepareMaterialUniforms(light,lighting);
    sg_pipeline active{};
    DrawPrepared(model,viewProjection,fragment,active,material,texture,sampler,palette,forceUnlit,lighting);
}

void MeshRenderer::DrawPrepared(const Mat4& model,const Mat4& viewProjection,material_params_t& fragment,sg_pipeline& activePipeline,
                                const MaterialAsset& material,sg_view texture,sg_sampler sampler,std::span<const Mat4> palette,
                                bool forceUnlit,const MeshLighting& lighting) const {
    if (!pipelines_[0].id) { throw std::logic_error("Initialize MeshRenderer before drawing."); }
    mesh_params_t uniforms{};
    uniforms.view_projection=viewProjection;
    uniforms.normal_matrix = model.NormalMatrix();
    // Apply the model transform before camera and light projections in both instance
    // and individual shaders. Pre-multiplication can move a shadow test across a texel.
    uniforms.model_matrix=model;uniforms.shadow_matrix=lighting.Shadow ? lighting.Shadow->ViewProjection:Mat4::Identity();
    const bool blended = material.AlphaBlend && (lighting.Debug.View == DebugView::Lit || lighting.Debug.View == DebugView::Unlit);
    fragment.base_color = {material.BaseColor[0], material.BaseColor[1], material.BaseColor[2], material.BaseColor[3]};
    fragment.options.X = material.AlphaCutoff;
    fragment.options.Y = material.Unlit || material.Shading == ShadingModel::Unlit || forceUnlit ? 1.0f : 0.0f;
    const bool pbr = pbr_ && (lighting.Pbr || lighting.EnvironmentTexture.id) &&
        material.Shading == ShadingModel::Pbr && fragment.options.Y == 0;
    if (pbr) {
        fragment.pbr_options={material.MetallicFactor,material.RoughnessFactor,lighting.Pbr ? 1.f:2.f,lighting.MetallicRoughnessTexture.id ? 1.0f:0.0f};
        const auto& color = material.EmissiveFactor;
        const auto strength = material.EmissiveStrength;
        fragment.emissive_color={color.X*strength,color.Y*strength,color.Z*strength,lighting.EmissiveTexture.id ? 1.0f:0.0f};
        fragment.occlusion_options={lighting.OcclusionTexture.id ? material.OcclusionStrength:0,
            lighting.PackedOcclusion ? material.OcclusionStrength:0,0,0};
    } else {
        fragment.pbr_options.Z=0;
    }
    fragment.normal_options={material.NormalScale,lighting.Advanced && lighting.NormalTexture.id ? 1.0f:0.0f,
                             blended ? 1.0f:0.0f,lighting.TerrainWeights.id ? 1.0f:0.0f};
    fragment.terrain_scale_x=lighting.TerrainScaleX;
    fragment.terrain_scale_z=lighting.TerrainScaleZ;
    fragment.terrain_roughness=lighting.TerrainRoughness;
    fragment.terrain_projection=lighting.TerrainProjection;
    fragment.terrain_normal_strength=lighting.TerrainNormalStrength;
    fragment.terrain_variation=lighting.TerrainVariation;
    sg_bindings bindings{};
    bindings.vertex_buffers[0] = lighting.VertexOverride.id ? lighting.VertexOverride : geometry_->Vertices;
    bindings.index_buffer = lighting.Lod && lighting.Lod<=geometry_->LodBuffers.size() ? geometry_->LodBuffers[lighting.Lod-1]:geometry_->Indices;
    bindings.views[VIEW_base_texture] = texture.id ? texture : fallback_->View;
    bindings.samplers[SMP_base_sampler] = sampler.id ? sampler : fallback_->Linear;
    const auto terrainView=[&](sg_view view) { return view.id ? view : fallback_->View; };
    bindings.views[VIEW_terrain_weights]=terrainView(lighting.TerrainWeights);
    bindings.views[VIEW_terrain_green]=terrainView(lighting.TerrainTiles[0]);
    bindings.views[VIEW_terrain_blue]=terrainView(lighting.TerrainTiles[1]);
    bindings.views[VIEW_terrain_alpha]=terrainView(lighting.TerrainTiles[2]);
    bindings.views[VIEW_terrain_normals]=lighting.TerrainNormals.id ? lighting.TerrainNormals : fallback_->NormalArrayView;
    bindings.samplers[SMP_terrain_weight_sampler]=lighting.TerrainWeightSampler.id ?
        lighting.TerrainWeightSampler : fallback_->Linear;
    bindings.views[VIEW_normal_texture]=lighting.NormalTexture.id ? lighting.NormalTexture:fallback_->View;bindings.samplers[SMP_normal_sampler]=lighting.NormalSampler.id ? lighting.NormalSampler:fallback_->Linear;
    bindings.views[VIEW_shadow_texture]=lighting.Shadow && lighting.Shadow->Texture.id ? lighting.Shadow->Texture:fallback_->View;bindings.samplers[SMP_shadow_sampler]=lighting.Shadow && lighting.Shadow->Sampler.id ? lighting.Shadow->Sampler:fallback_->Nearest;
    if (pbr_) {
        const auto bindMap = [&](int viewSlot, int samplerSlot, sg_view view, sg_sampler mapSampler) {
            bindings.views[viewSlot] = view.id ? view : fallback_->View;
            bindings.samplers[samplerSlot] = mapSampler.id ? mapSampler : fallback_->Linear;
        };
        bindMap(VIEW_metallic_roughness_texture,SMP_metallic_roughness_sampler,lighting.MetallicRoughnessTexture,lighting.MetallicRoughnessSampler);
        bindMap(VIEW_emissive_texture,SMP_emissive_sampler,lighting.EmissiveTexture,lighting.EmissiveSampler);
        bindMap(VIEW_occlusion_texture,SMP_occlusion_sampler,lighting.OcclusionTexture,lighting.OcclusionSampler);
        bindMap(VIEW_environment_texture,SMP_environment_sampler,lighting.EnvironmentTexture,lighting.EnvironmentSampler);
        if (extendedLighting_) {
            bindMap(VIEW_ltc_matrix_texture,SMP_ltc_matrix_sampler,lighting.LtcMatrix,lighting.LtcSampler);
            bindMap(VIEW_ltc_amplitude_texture,SMP_ltc_amplitude_sampler,lighting.LtcAmplitude,lighting.LtcSampler);
        }
    }
    const auto* atlas=lighting.Shadow ? lighting.Shadow->Local:nullptr;
    if (extendedLighting_) {
        bindings.views[VIEW_local_shadow_texture]=atlas ? atlas->Texture:fallback_->View;bindings.samplers[SMP_local_shadow_sampler]=atlas ? atlas->Sampler:fallback_->Nearest;
    }
#if defined(__EMSCRIPTEN__)
    const auto cpuPalette=palette.size()>ShaderSkinJoints ? palette : std::span<const Mat4>{};
    if (!lighting.VertexOverride.id && (morphCount_ || !cpuPalette.empty())) {
        bindings.vertex_buffers[0]=WebDeformation(lighting,cpuPalette);
        if (!cpuPalette.empty()) { palette={}; }
    }
#else
    if (morphCount_) {bindings.views[VIEW_morph_data]=geometry_->MorphView;}
#endif
    const bool wire=lighting.Debug.View == DebugView::Wireframe;
    if (wire) {bindings.index_buffer=edges_;}
    const bool instanced=lighting.InstanceCount>0;if (instanced) {bindings.vertex_buffers[1]=lighting.Instances;}
    const auto winding = lighting.VertexOverride.id ? lighting.Mirrored : model.LinearDeterminant() < 0;
    const auto& normalPipelines = material.DoubleSided ? doubleSidedPipelines_ : pipelines_;
    const auto& drawPipelines = wire ? wirePipelines_ : blended ? blendPipelines_[material.DoubleSided] : normalPipelines;
    ApplyMeshPipeline(instanced ? instancePipelines_[lighting.Mirrored] : drawPipelines[winding],activePipeline);
    sg_apply_bindings(bindings);
    sg_apply_uniforms(UB_mesh_params, SG_RANGE(uniforms));
    static_assert(offsetof(material_params_t,rect_meta)==sizeof(basic_material_params_t));
    sg_apply_uniforms(extendedLighting_ ? UB_material_params:UB_basic_material_params,{&fragment,extendedLighting_ ? sizeof(fragment):sizeof(basic_material_params_t)});
#if !defined(__EMSCRIPTEN__)
    if (morphCount_) {ApplyMorph(lighting.MorphWeights);}
#endif
    if (skinned_) {
        if (palette.size() > ShaderSkinJoints) { throw std::invalid_argument("Skin palette exceeds this backend's uniform limit."); }
        skin_params_t skin{};
        for (std::size_t i=0;i<palette.size();++i) { skin.joint_matrices[i] = palette[i]; }
        skin.skin_options = {palette.empty() ? 0.0f : 1.0f,static_cast<float>(lighting.Debug.WeightJoint),0,0};
        sg_apply_uniforms(UB_skin_params,SG_RANGE(skin));
    }
    const int count=wire ? edgeIndexCount_:lighting.Lod && lighting.Lod<=lodCounts_.size() ? lodCounts_[lighting.Lod-1]:indexCount_;
    sg_draw(0,count,instanced ? lighting.InstanceCount:1);
}
#if !defined(__EMSCRIPTEN__)
void MeshRenderer::ApplyMorph(std::span<const float> weights) const {
    if (weights.size()!=morphCount_) {throw std::invalid_argument("GPU morph weights/count mismatch.");}morph_params_t params{};params.morph_meta={static_cast<float>(morphVertices_),static_cast<float>(morphCount_),0,0};float packed[8]{};for (std::size_t i=0;i<weights.size();++i) {if (!std::isfinite(weights[i]) || std::abs(weights[i])>100) {throw std::invalid_argument("Invalid GPU morph weight.");}packed[i]=weights[i];}params.morph_weights0={packed[0],packed[1],packed[2],packed[3]};params.morph_weights1={packed[4],packed[5],packed[6],packed[7]};sg_apply_uniforms(UB_morph_params,SG_RANGE(params));
}
#endif
void MeshRenderer::PrepareDoubleSided() {
    for (int i = 0; i < 2; ++i) {
        if (!doubleSidedPipelines_[i].id) {
            auto d = sg_query_pipeline_desc(pipelines_[i]);
            d.cull_mode = SG_CULLMODE_NONE;
            doubleSidedPipelines_[i] = UsePipeline(d, "double-sided mesh pipeline");
        }
        if (shadowShader_.id && !doubleSidedShadowPipelines_[i].id) {
            auto d = sg_query_pipeline_desc(shadowPipelines_[i]);
            d.cull_mode = SG_CULLMODE_NONE;
            doubleSidedShadowPipelines_[i] = UsePipeline(d, "double-sided shadow pipeline");
        }
    }
}

void MeshRenderer::PrepareAlphaBlend(bool doubleSided) {
    for (int i = 0; i < 2; ++i) {
        auto& pipeline = blendPipelines_[doubleSided][i];
        if (pipeline.id) { continue; }
        auto desc = sg_query_pipeline_desc(pipelines_[i]);
        if (doubleSided) { desc.cull_mode = SG_CULLMODE_NONE; }
        desc.depth.write_enabled = false;
        auto& blend = desc.colors[0].blend;
        blend.enabled = true;
        blend.src_factor_rgb = SG_BLENDFACTOR_SRC_ALPHA;
        blend.dst_factor_rgb = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        blend.src_factor_alpha = SG_BLENDFACTOR_ONE;
        blend.dst_factor_alpha = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        desc.label = "mesh-alpha-blend";
        pipeline = UsePipeline(desc, "mesh alpha blend pipeline");
    }
}

void MeshRenderer::PrepareInstances() {
    if (morphCount_) { throw std::logic_error("Morph meshes use independent draws."); }
    const auto prepare = [&](sg_shader& shader, const sg_shader_desc* desc,
                             sg_pipeline (&output)[2], const sg_pipeline (&base)[2],
                             int firstAttribute, const char* name) {
        if (!shader.id) { shader = UseShader(desc, name); }
        for (int i = 0; i < 2; ++i) {
            if (output[i].id) { continue; }
            auto d = sg_query_pipeline_desc(base[i]);
            d.shader = shader;
            d.layout.buffers[1].stride = sizeof(Mat4);
            d.layout.buffers[1].step_func = SG_VERTEXSTEP_PER_INSTANCE;
            for (int column = 0; column < 4; ++column) {
                auto& attr = d.layout.attrs[firstAttribute + column];
                attr.buffer_index = 1;
                attr.format = SG_VERTEXFORMAT_FLOAT4;
                attr.offset = column * 16;
            }
            d.label = name;
            output[i] = UsePipeline(d, name);
        }
    };
    const auto backend = sg_query_backend();
    prepare(instanceShader_, ColorShader(true),
        instancePipelines_, doubleSided_ ? doubleSidedPipelines_ : pipelines_,
        ATTR_mesh_instances_instance0, "static instancing");
    if (shadowShader_.id) {
        prepare(shadowInstanceShader_, shadow_instances_shader_desc(backend),
            shadowInstancePipelines_, doubleSided_ ? doubleSidedShadowPipelines_ : shadowPipelines_,
            ATTR_shadow_instances_instance0, "shadow instancing");
    }
}

void MeshRenderer::PrepareWireframe(const MeshData& mesh) {
    if (edges_.id) {return;}
    if (mesh.Indices.size() > static_cast<std::size_t>(INT_MAX)/2) {throw std::length_error("Wireframe index limit exceeded.");}
    std::vector<std::uint32_t> edges;edges.reserve(mesh.Indices.size()*2);
    for (std::size_t i=0;i<mesh.Indices.size();i+=3) {const auto a=geometry_->VertexRemap.at(mesh.Indices[i]),b=geometry_->VertexRemap.at(mesh.Indices[i+1]),c=geometry_->VertexRemap.at(mesh.Indices[i+2]);edges.insert(edges.end(),{a,b,b,c,c,a});}
    sg_buffer_desc b{};b.usage.index_buffer=true;b.data={edges.data(),edges.size()*sizeof(std::uint32_t)};b.label="debug-wireframe-indices";
    for (int i = 0; i < 2; ++i) {
        if (wirePipelines_[i].id) { continue; }
        auto d = sg_query_pipeline_desc(pipelines_[i]);
        d.primitive_type = SG_PRIMITIVETYPE_LINES;
        d.index_type = SG_INDEXTYPE_UINT32;
        d.cull_mode = SG_CULLMODE_NONE;
        d.label = "debug-wireframe-pipeline";
        wirePipelines_[i] = UsePipeline(d, "wireframe pipeline");
    }
    const auto buffer = sg_make_buffer(b);
    try {
        RequireGpuResource(sg_query_buffer_state(buffer), buffer.id, BufferPool, "wireframe indices");
    } catch (...) {
        if (buffer.id) { sg_destroy_buffer(buffer); }
        throw;
    }
    edges_ = buffer;
    edgeIndexCount_ = static_cast<int>(edges.size());
}
void MeshRenderer::Inspect(std::vector<DebugResource>& r) const {
    if (!geometry_) {return;}
    InspectBuffer(r,geometry_->MorphBuffer,"Morph deltas");
    InspectBuffer(r,geometry_->Vertices,"Mesh vertices");InspectBuffer(r,geometry_->Indices,"Mesh triangle indices");InspectBuffer(r,edges_,"Wireframe edge indices");
    if (fallback_) {InspectImage(r,fallback_->Image,"Fallback white");InspectImage(r,fallback_->NormalArray,"Fallback flat normal");}
    for (auto b:geometry_->LodBuffers) {InspectBuffer(r,b,"LOD indices");}InspectShader(r,instanceShader_,"mesh_instances");for (auto p:instancePipelines_) {InspectPipeline(r,p,"Static instancing");}
    InspectShader(r,shadowInstanceShader_,"shadow_instances");for (auto p:shadowInstancePipelines_) {InspectPipeline(r,p,"Shadow instancing");}
    InspectShader(r,shader_,skinned_ ? "skin":"mesh");InspectShader(r,shadowShader_,skinned_ ? "shadow_skin":"shadow_mesh");
    for (auto p:doubleSidedPipelines_) {InspectPipeline(r,p,"Double-sided mesh pipeline");}for (auto p:doubleSidedShadowPipelines_) {InspectPipeline(r,p,"Double-sided shadow pipeline");}for (auto p:pipelines_) {InspectPipeline(r,p,"Mesh winding pipeline");}for (auto p:wirePipelines_) {InspectPipeline(r,p,"Wireframe winding pipeline");}for (auto p:shadowPipelines_) {InspectPipeline(r,p,"Shadow winding pipeline");}
    for (const auto& winding : blendPipelines_) { for (auto p : winding) { InspectPipeline(r, p, "Mesh alpha blend pipeline"); } }
}

void MeshRenderer::DrawShadow(const Mat4& model,const Mat4& lightViewProjection,const MaterialAsset& material,sg_view texture,sg_sampler sampler,std::span<const Mat4> palette,const MeshLighting& instances,ShaderVec4 radial,sg_pipeline& activePipeline) const {
    if (!shadowShader_.id) {throw std::logic_error("Shadow pipeline was not prepared.");}
    sg_bindings b{};b.vertex_buffers[0]=instances.VertexOverride.id ? instances.VertexOverride : geometry_->Vertices;b.index_buffer=geometry_->Indices;b.views[VIEW_mask_texture]=texture.id ? texture:fallback_->View;b.samplers[SMP_mask_sampler]=sampler.id ? sampler:fallback_->Linear;
    shadow_params_t params{};params.light_view_projection=lightViewProjection;params.shadow_world=model;shadow_material_t mask{};mask.shadow_mask={material.AlphaCutoff,material.BaseColor[3],0,0};mask.shadow_origin_range=radial;
    mask.section_plane={instances.Section.X,instances.Section.Y,instances.Section.Z,instances.Section.W};
#if defined(__EMSCRIPTEN__)
    const auto cpuPalette=palette.size()>ShaderSkinJoints ? palette : std::span<const Mat4>{};
    if (!instances.VertexOverride.id && (morphCount_ || !cpuPalette.empty())) {
        b.vertex_buffers[0]=WebDeformation(instances,cpuPalette);
        if (!cpuPalette.empty()) { palette={}; }
    }
#else
    if (morphCount_) {b.views[VIEW_morph_data]=geometry_->MorphView;}
#endif
    const bool instanced=instances.InstanceCount>0;
    if (instanced) {b.vertex_buffers[1]=instances.Instances;}
    const auto winding = instances.VertexOverride.id ? instances.Mirrored : model.LinearDeterminant() < 0;
    const auto pipeline = instanced ? shadowInstancePipelines_[instances.Mirrored] :
        (material.DoubleSided ? doubleSidedShadowPipelines_:shadowPipelines_)[winding];
    ApplyMeshPipeline(pipeline,activePipeline);
    sg_apply_bindings(b);sg_apply_uniforms(UB_shadow_params,SG_RANGE(params));sg_apply_uniforms(UB_shadow_material,SG_RANGE(mask));
#if !defined(__EMSCRIPTEN__)
    if (morphCount_) {ApplyMorph(instances.MorphWeights);}
#endif
    if (skinned_) {if (palette.size() > ShaderSkinJoints) {throw std::invalid_argument("Skin palette exceeds shadow limit.");}skin_params_t skin{};for (std::size_t i=0;i<palette.size();++i) {skin.joint_matrices[i]=palette[i];}skin.skin_options={palette.empty() ? 0.0f:1.0f,0,0,0};sg_apply_uniforms(UB_skin_params,SG_RANGE(skin));}
    sg_draw(0,indexCount_,instanced ? instances.InstanceCount:1);
}
void MeshRenderer::Shutdown() noexcept {
    if (sg_isvalid()) {
#if defined(__EMSCRIPTEN__)
        for (const auto& [key,stream]:webStreams_) {(void)key;if (stream.Buffer.id) {sg_destroy_buffer(stream.Buffer);}}
#endif
        if (edges_.id) { sg_destroy_buffer(edges_); }
    }
    geometry_.reset();
    if (source_) {cache_->PruneGeometry(source_);source_=nullptr;}
    pipelineRefs_.clear();
    shaderRefs_.clear();
    fallback_.reset();
    cache_.reset();
    pipelines_[0] = pipelines_[1] = {};
    shadowPipelines_[0] = shadowPipelines_[1] = {};
    shadowShader_ = {};
    morphCount_=morphVertices_=0;
#if defined(__EMSCRIPTEN__)
    webStreams_.clear();
#endif
    shader_ = {};
    indexCount_ = 0;
    edges_={};wirePipelines_[0]=wirePipelines_[1]={};edgeIndexCount_=0;
    doubleSidedPipelines_[0]=doubleSidedPipelines_[1]={};doubleSidedShadowPipelines_[0]=doubleSidedShadowPipelines_[1]={};
    for (auto& winding : blendPipelines_) { winding[0] = winding[1] = {}; }
    lodCounts_.clear();instanceShader_={};instancePipelines_[0]=instancePipelines_[1]={};
    shadowInstanceShader_={};shadowInstancePipelines_[0]=shadowInstancePipelines_[1]={};
}

#if defined(__EMSCRIPTEN__)
namespace {
void SkinWebVertex(Vertex& vertex,std::span<const Mat4> palette) {
    Mat4 skin;
    for (std::size_t i=0;i<vertex.Weights.size();++i) {
        const auto weight=vertex.Weights[i];
        if (weight==0) { continue; }
        if (vertex.Joints[i]>=palette.size()) { throw std::invalid_argument("Vertex joint exceeds the skin palette."); }
        const auto& joint=palette[vertex.Joints[i]].Elements;
        for (std::size_t k=0;k<joint.size();++k) { skin.Elements[k]+=weight*joint[k]; }
    }
    const auto& m=skin.Elements;
    const auto point=skin.TransformPoint({vertex.Position[0],vertex.Position[1],vertex.Position[2]});
    vertex.Position={point.X,point.Y,point.Z};
    const auto direction=[](const auto& data,Vec3 x,Vec3 y,Vec3 z) {
        return Vec3{data[0]*x.X+data[1]*y.X+data[2]*z.X,data[0]*x.Y+data[1]*y.Y+data[2]*z.Y,
                    data[0]*x.Z+data[1]*y.Z+data[2]*z.Z};
    };
    const Vec3 x{m[0],m[1],m[2]},y{m[4],m[5],m[6]},z{m[8],m[9],m[10]};
    const auto a=LightCross(y,z),b=LightCross(z,x),c=LightCross(x,y);
    const float det=x.X*a.X+x.Y*a.Y+x.Z*a.Z;
    auto normal=direction(vertex.Normal,x,y,z);
    if (std::abs(det)>1e-8f) {
        normal=direction(vertex.Normal,a,b,c);
        normal={normal.X/det,normal.Y/det,normal.Z/det};
    }
    if (normal.X*normal.X+normal.Y*normal.Y+normal.Z*normal.Z>=1e-8f) {
        vertex.Normal={normal.X,normal.Y,normal.Z};
    }
    const auto tangent=direction(vertex.Tangent,x,y,z);
    vertex.Tangent={tangent.X,tangent.Y,tangent.Z,vertex.Tangent[3]*((det>0)-(det<0))};
}
}

sg_buffer MeshRenderer::WebDeformation(const MeshLighting& lighting,std::span<const Mat4> cpuPalette) const {
    if (!source_) { throw std::logic_error("Web deformation requires its immutable source primitive."); }
    const auto key=std::pair{lighting.Object,lighting.Node};
    auto entry=webStreams_.find(key);
    if (entry==webStreams_.end()) {
        constexpr std::uint64_t maxStreamBytes=64ull*1024*1024;
        const auto bytes=morphVertices_*sizeof(Vertex);
        if (WebDeformationBytes()+bytes>maxStreamBytes) { throw std::length_error("Web deformation stream budget exceeded."); }
        entry=webStreams_.try_emplace(key).first;
        auto& buffer=entry->second.Buffer;
        sg_buffer_desc d{};
        d.size=bytes;
        d.usage.write_transient=true;
        d.label="web-deformed-instance";
        buffer=sg_make_buffer(d);
        const auto state=sg_query_buffer_state(buffer);
        if (state!=SG_RESOURCESTATE_VALID) {
            const auto id=buffer.id;
            if (id) { sg_destroy_buffer(buffer); }
            webStreams_.erase(entry);
            RequireGpuResource(state,id,BufferPool,"Web deformation buffer");
        }
    }
    auto& stream=entry->second;
    // Reuse the upload for all shadow, reflection and color passes of this frame.
    const auto frame=sg_query_stats().prev_frame.frame_index;
    if (stream.Frame==frame) { return stream.Buffer; }
    if (!cpuPalette.empty() || stream.Vertices.empty() || !std::ranges::equal(stream.Weights,lighting.MorphWeights)) {
        const auto morphed=morphCount_ ? EvaluateMorph(*source_,lighting.MorphWeights) : MeshData{};
        const auto& vertices=morphCount_ ? morphed.Vertices : source_->Geometry.Vertices;
        stream.Vertices.resize(morphVertices_);
        for (std::size_t i=0;i<morphVertices_;++i) {
            auto& vertex=stream.Vertices[geometry_->VertexRemap[i]];
            vertex=vertices[i];
            if (!cpuPalette.empty()) { SkinWebVertex(vertex,cpuPalette); }
        }
        stream.Weights.assign(lighting.MorphWeights.begin(),lighting.MorphWeights.end());
    }
    sg_write_buffer_desc write{};
    write.src.data={stream.Vertices.data(),stream.Vertices.size()*sizeof(Vertex)};
    write.dst.buffer=stream.Buffer;
    sg_write_buffer_transient(write);
    stream.Frame=frame;
    return stream.Buffer;
}
void MeshRenderer::PruneWebDeformation(std::span<const ObjectId> live) {
    std::erase_if(webStreams_,[&](const auto& entry){if (std::find(live.begin(),live.end(),entry.first.first)!=live.end()) {return false;}if (entry.second.Buffer.id) {sg_destroy_buffer(entry.second.Buffer);}return true;});
}
std::uint64_t MeshRenderer::WebDeformationBytes() const noexcept {return webStreams_.size()*morphVertices_*sizeof(Vertex);}
#endif

} // namespace lv::detail
