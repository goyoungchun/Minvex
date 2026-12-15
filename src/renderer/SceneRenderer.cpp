#include "renderer/SceneRenderer.h"
#include "platform/FrameProfiling.h"
#include "optimization/IndexPacking.h"
#include "platform/GpuResourceError.h"
#include <cstring>

#include "renderer/MeshRenderer.h"
#include "renderer/MaterialTextures.h"
#include "assets/EnvironmentMap.h"
#include "mesh.glsl.h"
#include "renderer/TextureData.h"
#include "telemetry/ResourceSignature.h"
#include "DebugResources.h"
#include "LightMath.h"
#include "ParticleRenderer.h"
#include "../../third_party/ltc/Tables.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <unordered_set>

namespace lv::detail {
namespace {

sg_wrap Wrap(TextureWrap mode) {
    switch (mode) {
    case TextureWrap::ClampToEdge: return SG_WRAP_CLAMP_TO_EDGE;
    case TextureWrap::MirroredRepeat: return SG_WRAP_MIRRORED_REPEAT;
    default: return SG_WRAP_REPEAT;
    }
}

const MaterialAsset& RenderMaterial(const RenderItem& item, std::size_t index) {
    if (item.MaterialOverrides && !item.MaterialOverrides->empty()) {
        if (const auto override = item.MaterialOverrides->find(index); override != item.MaterialOverrides->end()) {
            return override->second;
        }
    }
    return item.Model->Materials.at(index);
}

PackedTexture PackTerrainNormal(const TerrainLayer& layer,int width,int height,int limit) {
    ImageAsset tile{width,height,std::vector<std::uint8_t>(static_cast<std::size_t>(width)*height*4)};
    if (layer.NormalStrength==0) {
        for (std::size_t i=0;i<tile.Rgba.size();i+=4) {
            tile.Rgba[i]=tile.Rgba[i+1]=128;
            tile.Rgba[i+2]=tile.Rgba[i+3]=255;
        }
    } else {
        const auto& original=TerrainLayerNormal(layer);
        if (original.Width==width && original.Height==height) { return PackTexture(original,limit,false); }
        const auto source=PackTexture(original,limit,false,false,false);
        // All slices share a resolution. Resampling wraps each source tile across its own edge.
        const auto offset=[&](int x,int y) {
            const auto column=(x+source.Width)%source.Width,row=(y+source.Height)%source.Height;
            return (static_cast<std::size_t>(row)*source.Width+column)*4;
        };
        for (int y=0;y<height;++y) {
            for (int x=0;x<width;++x) {
                const float sx=(x+.5f)*source.Width/width-.5f,sy=(y+.5f)*source.Height/height-.5f;
                const auto cx=static_cast<int>(std::floor(sx)),cy=static_cast<int>(std::floor(sy));
                const auto target=(static_cast<std::size_t>(y)*width+x)*4;
                for (std::size_t channel=0;channel<3;++channel) {
                    const auto top=std::lerp(float(source.Pixels[offset(cx,cy)+channel]),float(source.Pixels[offset(cx+1,cy)+channel]),sx-cx);
                    const auto bottom=std::lerp(float(source.Pixels[offset(cx,cy+1)+channel]),float(source.Pixels[offset(cx+1,cy+1)+channel]),sx-cx);
                    tile.Rgba[target+channel]=static_cast<std::uint8_t>(std::lround(std::lerp(top,bottom,sy-cy)));
                }
                tile.Rgba[target+3]=255;
            }
        }
    }
    return PackTexture(tile,limit,false);
}

} // namespace

struct SceneRenderer::AreaLookup {
    sg_image Matrix{},Amplitude{};sg_view MatrixView{},AmplitudeView{};sg_sampler Sampler{};
    AreaLookup() {
        try {
            sg_image_desc d{};d.width=d.height=64;d.pixel_format=SG_PIXELFORMAT_RGBA16F;d.label="rect-ltc-matrix";d.data={LtcMatrix,sizeof(LtcMatrix)};Matrix=sg_make_image(d);d.label="rect-ltc-amplitude";d.data={LtcAmplitude,sizeof(LtcAmplitude)};Amplitude=sg_make_image(d);
            sg_view_desc v{};v.texture.image=Matrix;MatrixView=sg_make_view(v);v.texture.image=Amplitude;AmplitudeView=sg_make_view(v);sg_sampler_desc s{};s.min_filter=s.mag_filter=SG_FILTER_LINEAR;s.wrap_u=s.wrap_v=SG_WRAP_CLAMP_TO_EDGE;Sampler=sg_make_sampler(s);
            if (sg_query_image_state(Matrix)!=SG_RESOURCESTATE_VALID||sg_query_image_state(Amplitude)!=SG_RESOURCESTATE_VALID||sg_query_view_state(MatrixView)!=SG_RESOURCESTATE_VALID||sg_query_view_state(AmplitudeView)!=SG_RESOURCESTATE_VALID||sg_query_sampler_state(Sampler)!=SG_RESOURCESTATE_VALID) {throw std::runtime_error("Rectangle lights require sampleable/filterable RGBA16F lookup textures.");}
        }catch (...) {Destroy();throw;}
    }
    void Destroy() noexcept {sg_destroy_view(MatrixView);sg_destroy_view(AmplitudeView);sg_destroy_image(Matrix);sg_destroy_image(Amplitude);sg_destroy_sampler(Sampler);}
    ~AreaLookup() {Destroy();}
};

struct SceneRenderer::EnvironmentTexture {
    EnvironmentMapHandle Map;
    sg_image Image{};
    sg_view View{};
    sg_sampler Sampler{};
    float Scale = 1;
    std::size_t Bytes = 0;
    int Width, Levels;

    EnvironmentTexture(EnvironmentMapHandle map, bool detailed) : Map(std::move(map)),
        Width(detailed ? EnvironmentMap::DetailedWidth : EnvironmentMap::Width),
        Levels(EnvironmentMap::Levels+int(detailed)) {
        try {
            const auto caps = sg_query_pixelformat(SG_PIXELFORMAT_RGBA16F);
            const auto texels = std::span(Map->Specular).subspan(detailed ? 0 : EnvironmentMap::DetailedBaseTexels);
            std::vector<std::uint16_t> half;
            std::vector<std::uint8_t> normalized;
            sg_image_desc desc{};
            desc.width = Width;
            desc.height = Width/2;
            desc.num_mipmaps = Levels;
            desc.label = "environment-radiance";
            if (caps.sample && caps.filter) {
                // Encode nonnegative IEEE 754 binary16, including subnormals.
                const auto toHalf = [](float x) -> std::uint16_t {
                    x = std::clamp(x,0.f,65504.f);
                    if (x < 0x1p-14f) { return static_cast<std::uint16_t>(std::lround(std::ldexp(x,24))); }
                    int exponent = 0;
                    const float fraction = std::frexp(x,&exponent);
                    return static_cast<std::uint16_t>(((exponent+13)<<10)+std::lround(fraction*2048));
                };
                half.reserve(texels.size()*4);
                for (const auto color : texels) {
                    for (float value : {color.X,color.Y,color.Z,1.f}) { half.push_back(toHalf(value)); }
                }
                desc.pixel_format = SG_PIXELFORMAT_RGBA16F;
                desc.data = {half.data(),half.size()*sizeof(half.front())};
            } else {
                // One scale preserves linear filtering and radiance above 1 with sRGB8.
                for (const auto color : texels) { Scale = std::max({Scale,color.X,color.Y,color.Z}); }
                normalized.reserve(texels.size()*4);
                for (const auto color : texels) {
                    for (const float channel : {color.X,color.Y,color.Z}) {
                        const float value = std::clamp(channel/Scale,0.f,1.f);
                        const float srgb = value <= .0031308f ? 12.92f*value : 1.055f*std::pow(value,1.f/2.4f)-.055f;
                        normalized.push_back(static_cast<std::uint8_t>(std::lround(srgb*255)));
                    }
                    normalized.push_back(255);
                }
                desc.pixel_format = SG_PIXELFORMAT_SRGB8A8;
                desc.data = {normalized.data(),normalized.size()};
            }
            Bytes = desc.data.size;
            Image = sg_make_image(desc);
            RequireGpuResource(sg_query_image_state(Image),Image.id,ImagePool,"environment texture");
            sg_view_desc view{};
            view.texture.image = Image;
            View = sg_make_view(view);
            RequireGpuResource(sg_query_view_state(View),View.id,ViewPool,"environment view");
            sg_sampler_desc sampler{};
            sampler.min_filter = sampler.mag_filter = sampler.mipmap_filter = SG_FILTER_LINEAR;
            sampler.wrap_u = SG_WRAP_REPEAT;
            sampler.wrap_v = SG_WRAP_CLAMP_TO_EDGE;
            Sampler = sg_make_sampler(sampler);
            RequireGpuResource(sg_query_sampler_state(Sampler),Sampler.id,SamplerPool,"environment sampler");
        } catch (...) {
            Destroy();
            throw;
        }
    }

    void Destroy() noexcept {
        sg_destroy_view(View);
        sg_destroy_image(Image);
        sg_destroy_sampler(Sampler);
    }
    ~EnvironmentTexture() { Destroy(); }
};

struct SceneRenderer::GpuModel {
    ModelHandle Asset;
    std::vector<std::vector<std::unique_ptr<MeshRenderer>>> Meshes;
    struct GpuImage { sg_image Image{}; sg_view View{}; int Size=0;std::uint64_t Bytes=0; };
    std::vector<GpuImage> Images;
    GpuImage TerrainNormals;
    std::vector<sg_sampler> Samplers;
    std::vector<Bounds> MeshBounds;
    std::vector<std::vector<Vec3>> PrimitiveCenters;
    std::vector<std::vector<Bounds>> MorphBounds;
    std::uint64_t TextureBytes=0,BufferBytes=0;
    std::vector<bool> NeededImages,NeededSamplers;
    bool UsedDefaultMaterials = false;

    ~GpuModel() {
        Meshes.clear();
        if (sg_isvalid()) {
            if (TerrainNormals.View.id) { sg_destroy_view(TerrainNormals.View); }
            if (TerrainNormals.Image.id) { sg_destroy_image(TerrainNormals.Image); }
            for (auto sampler : Samplers) { if (sampler.id) { sg_destroy_sampler(sampler); } }
            for (auto image : Images) {
                if (image.View.id) { sg_destroy_view(image.View); }
                if (image.Image.id) { sg_destroy_image(image.Image); }
            }
        }
    }

    void Upload(ModelHandle asset,const RenderSettings& settings,bool extendedLighting,bool pbr,
                const std::shared_ptr<MeshResourceCache>& resources) {
        Asset=std::move(asset);Meshes.resize(Asset->Meshes.size());MeshBounds.resize(Asset->Meshes.size());MorphBounds.resize(Asset->Meshes.size());
        PrimitiveCenters.resize(Asset->Meshes.size());
        Images.resize(Asset->Images.size()*2);Samplers.resize(Asset->Textures.size());
        for (const auto& part:Asset->Parts) {
            auto& primitives=Meshes.at(part.MeshIndex);if (!primitives.empty()) {continue;}bool first=true;
            const auto& mesh = Asset->Meshes.at(part.MeshIndex);
            for (const auto& primitive : mesh.Primitives) {
                const auto& material=Asset->Materials.at(primitive.MaterialIndex);auto renderer=std::make_unique<MeshRenderer>();
                try {
                    renderer->Initialize(primitive.Geometry,material.DoubleSided,primitive.HasSkinning,settings.MsaaSamples,settings.PostProcessing ? SG_PIXELFORMAT_RGBA16F:SG_PIXELFORMAT_NONE,settings.Shadow!=ShadowMode::Off,settings.Lod ? std::span<const MeshLod>(primitive.Lods):std::span<const MeshLod>{},primitive.MorphTargets,&primitive,extendedLighting,pbr,resources);
                } catch (const GpuPoolExhausted& e) {
                    const auto name = mesh.Name.empty() ? std::to_string(part.MeshIndex) : "'" + mesh.Name + "'";
                    throw GpuPoolExhausted("Mesh " + name + " primitive " + std::to_string(primitives.size()) + ": " + e.what());
                }
                const auto grow = [](Bounds& bounds, Vec3 p) {
                    bounds.Min = {std::min(bounds.Min.X,p.X),std::min(bounds.Min.Y,p.Y),std::min(bounds.Min.Z,p.Z)};
                    bounds.Max = {std::max(bounds.Max.X,p.X),std::max(bounds.Max.Y,p.Y),std::max(bounds.Max.Z,p.Z)};
                };
                const auto& start = primitive.Geometry.Vertices.front().Position;
                Bounds primitiveBounds{{start[0],start[1],start[2]},{start[0],start[1],start[2]}};
                for (const auto& v : primitive.Geometry.Vertices) { grow(primitiveBounds, {v.Position[0],v.Position[1],v.Position[2]}); }
                auto& meshBounds = MeshBounds[part.MeshIndex];
                if (first) { meshBounds = primitiveBounds; first = false; }
                grow(meshBounds, primitiveBounds.Min);
                grow(meshBounds, primitiveBounds.Max);
                PrimitiveCenters[part.MeshIndex].push_back({
                    std::midpoint(primitiveBounds.Min.X, primitiveBounds.Max.X),
                    std::midpoint(primitiveBounds.Min.Y, primitiveBounds.Max.Y),
                    std::midpoint(primitiveBounds.Min.Z, primitiveBounds.Max.Z)});
                BufferBytes+=primitive.Geometry.Vertices.size()*sizeof(Vertex)+primitive.Geometry.Indices.size()*IndexElementBytes(primitive.Geometry.Vertices.size());
                if (settings.Lod) {for (const auto& level:primitive.Lods) {BufferBytes+=level.Indices.size()*IndexElementBytes(primitive.Geometry.Vertices.size());}}
                if (!primitive.MorphTargets.empty()) {
#if !defined(__EMSCRIPTEN__)
                    BufferBytes+=primitive.Geometry.Vertices.size()*primitive.MorphTargets.size()*48;
#endif
auto& bounds=MorphBounds[part.MeshIndex];bounds.resize(primitive.MorphTargets.size());for (std::size_t t=0;t<bounds.size();++t) {for (const auto& delta:primitive.MorphTargets[t].PositionDeltas) {auto& b=bounds[t];b.Min={std::min(b.Min.X,delta.X),std::min(b.Min.Y,delta.Y),std::min(b.Min.Z,delta.Z)};b.Max={std::max(b.Max.X,delta.X),std::max(b.Max.Y,delta.Y),std::max(b.Max.Z,delta.Z)};}}}
                primitives.push_back(std::move(renderer));
            }
        }
    }
    Bounds BoundsFor(std::size_t mesh,std::span<const float> weights) const {
        auto bounds=MeshBounds.at(mesh);for (std::size_t t=0;t<weights.size();++t) {const auto& delta=MorphBounds.at(mesh).at(t);const auto w=weights[t];const auto low=w>=0 ? delta.Min:delta.Max,high=w>=0 ? delta.Max:delta.Min;bounds.Min={bounds.Min.X+w*low.X,bounds.Min.Y+w*low.Y,bounds.Min.Z+w*low.Z};bounds.Max={bounds.Max.X+w*high.X,bounds.Max.Y+w*high.Y,bounds.Max.Z+w*high.Z};}return bounds;
    }
    void BeginMaterials() {
        NeededImages.assign(Images.size(),false);
        NeededSamplers.assign(Samplers.size(),false);
        UsedDefaultMaterials = false;
    }
    void UseTexture(std::optional<std::size_t> index,bool linear,const RenderSettings& settings,bool allowCompression=true) {
        if (!index) {return;}const auto& texture=Asset->Textures.at(*index);const auto imageIndex=texture.ImageIndex+(linear ? Asset->Images.size():0);
        NeededImages.at(imageIndex)=true;NeededSamplers.at(*index)=true;auto& gpu=Images.at(imageIndex);
        if (!gpu.Image.id) {
            ProfileScope upload(FramePhase::Upload);
            const auto packed=PackTexture(Asset->Images.at(texture.ImageIndex),std::min(settings.MaxTextureSize,sg_query_limits().max_image_size_2d),!linear,
                                          allowCompression && settings.Compression==TextureCompression::Bc3);
            sg_image_desc d{};d.width=packed.Width;d.height=packed.Height;d.num_mipmaps=packed.Levels;
            d.pixel_format=packed.Compressed ? (linear ? SG_PIXELFORMAT_BC3_RGBA:SG_PIXELFORMAT_BC3_SRGBA):(linear ? SG_PIXELFORMAT_RGBA8:SG_PIXELFORMAT_SRGB8A8);
            d.data={packed.Pixels.data(),packed.Pixels.size()};d.label=linear ? "material-linear-data":"material-srgb-color";
            GpuImage candidate;
            try {candidate.Image=sg_make_image(d);if (sg_query_image_state(candidate.Image)!=SG_RESOURCESTATE_VALID) {throw std::runtime_error("Cannot upload material image.");}
                sg_view_desc view{};view.texture.image=candidate.Image;candidate.View=sg_make_view(view);if (sg_query_view_state(candidate.View)!=SG_RESOURCESTATE_VALID) {throw std::runtime_error("Cannot create material image view.");}
            }catch (...) {if (candidate.View.id) {sg_destroy_view(candidate.View);}if (candidate.Image.id) {sg_destroy_image(candidate.Image);}throw;}
            gpu=candidate;
            gpu.Size=std::max(packed.Width,packed.Height);gpu.Bytes=packed.Pixels.size();
        }
        if (Samplers.at(*index).id) {return;}sg_sampler_desc sampler{};sampler.wrap_u=Wrap(texture.WrapU);sampler.wrap_v=Wrap(texture.WrapV);
        sampler.min_filter=texture.MinFilter==TextureFilter::Nearest ? SG_FILTER_NEAREST:SG_FILTER_LINEAR;sampler.mag_filter=texture.MagFilter==TextureFilter::Nearest ? SG_FILTER_NEAREST:SG_FILTER_LINEAR;
        sampler.mipmap_filter=texture.UseMipmaps && texture.MipFilter==TextureFilter::Linear ? SG_FILTER_LINEAR:SG_FILTER_NEAREST;
        sampler.max_anisotropy=static_cast<std::uint32_t>(settings.Anisotropy);if (settings.Anisotropy>1) {sampler.min_filter=sampler.mag_filter=sampler.mipmap_filter=SG_FILTER_LINEAR;}if (!texture.UseMipmaps) {sampler.max_lod=.00001f;}
        const auto candidate=sg_make_sampler(sampler);if (sg_query_sampler_state(candidate)!=SG_RESOURCESTATE_VALID) {if (candidate.id) {sg_destroy_sampler(candidate);}throw std::runtime_error("Cannot create material sampler.");}Samplers[*index]=candidate;
    }
    void UseTerrainNormals(const TerrainSurface& surface,const RenderSettings& settings) {
        if (TerrainNormals.Image.id) { return; }
        const int limit=std::min(settings.MaxTextureSize,sg_query_limits().max_image_size_array);
        const auto [width,height]=TerrainNormalExtent(surface,limit);
        if (width==0) { return; }
        std::array<PackedTexture,TerrainLayerCount> slices;
        for (std::size_t layer=0;layer<slices.size();++layer) {
            slices[layer]=PackTerrainNormal(surface.Layers[layer],width,height,limit);
        }
        std::vector<std::uint8_t> bytes;
        bytes.reserve(slices.front().Pixels.size()*slices.size());
        std::size_t offset=0;
        int w=width,h=height;
        for (int mip=0;mip<slices.front().Levels;++mip) {
            const auto count=static_cast<std::size_t>(w)*h*4;
            for (const auto& slice:slices) {
                bytes.insert(bytes.end(),slice.Pixels.data()+offset,slice.Pixels.data()+offset+count);
            }
            offset+=count;
            w=std::max(1,w/2);
            h=std::max(1,h/2);
        }
        sg_image_desc desc{};
        desc.type=SG_IMAGETYPE_ARRAY;
        desc.num_slices=static_cast<int>(TerrainLayerCount);
        desc.width=width;
        desc.height=height;
        desc.num_mipmaps=slices.front().Levels;
        desc.pixel_format=SG_PIXELFORMAT_RGBA8;
        desc.data={bytes.data(),bytes.size()};
        desc.label="terrain layer normals";
        GpuImage candidate;
        try {
            candidate.Image=sg_make_image(desc);
            RequireGpuResource(sg_query_image_state(candidate.Image),candidate.Image.id,ImagePool,desc.label);
            sg_view_desc view{};
            view.texture.image=candidate.Image;
            candidate.View=sg_make_view(view);
            RequireGpuResource(sg_query_view_state(candidate.View),candidate.View.id,ViewPool,desc.label);
        } catch (...) {
            if (candidate.View.id) { sg_destroy_view(candidate.View); }
            if (candidate.Image.id) { sg_destroy_image(candidate.Image); }
            throw;
        }
        candidate.Size=std::max(width,height);
        candidate.Bytes=bytes.size();
        TerrainNormals=candidate;
    }
    void UseMaterial(const MaterialAsset& material,const RenderSettings& settings,bool environment) {
        const auto textures = SelectMaterialTextures(material,settings,environment);
        if (const auto* surface=TerrainSurfaceFor(*Asset)) {
            UseTexture(TerrainSplatTexture,true,settings,false);
            for (std::size_t i=0;i<TerrainLayerCount;++i) { UseTexture(FirstTerrainTileTexture+i,false,settings); }
            UseTerrainNormals(*surface,settings);
        }
        UseTexture(textures.Base,false,settings);
        UseTexture(textures.Normal,true,settings);
        UseTexture(textures.MetallicRoughness,true,settings);
        UseTexture(textures.Emissive,false,settings);
        if (textures.Occlusion != textures.MetallicRoughness) { UseTexture(textures.Occlusion,true,settings); }
    }
    void EndMaterials() {
        TextureBytes=TerrainNormals.Bytes;
        for (std::size_t i=0;i<Images.size();++i) {auto& image=Images[i];if (!NeededImages[i]) {if (image.View.id) {sg_destroy_view(image.View);}if (image.Image.id) {sg_destroy_image(image.Image);}image={};}TextureBytes+=image.Bytes;}
        for (std::size_t i=0;i<Samplers.size();++i) {if (!NeededSamplers[i] && Samplers[i].id) {sg_destroy_sampler(Samplers[i]);Samplers[i]={};}}
    }
};

struct SceneRenderer::Batch {
    struct Stream {
        std::vector<Mat4> Uploaded;
        sg_buffer Buffer{};
        ~Stream() {if (Buffer.id && sg_isvalid()) {sg_destroy_buffer(Buffer);}}
        bool Matches(const std::vector<Mat4>& transforms) const {
            return Uploaded.size()==transforms.size() &&
                std::memcmp(Uploaded.data(),transforms.data(),transforms.size()*sizeof(Mat4))==0;
        }
    };
    std::vector<Mat4> Transforms;
    std::shared_ptr<Stream> Data;
    const RenderItem* First=nullptr;
    bool Drawn=false;
};
struct SceneRenderer::ClothStream {
    sg_buffer Buffer{};
    std::size_t Bytes = 0;
    std::uint32_t Frame = 0;
    std::uint64_t Revision = 0;

    ~ClothStream() {
        if (Buffer.id && sg_isvalid()) { sg_destroy_buffer(Buffer); }
    }

    void Update(const ClothSurface& surface, const MeshRenderer& mesh, std::vector<Vertex>& scratch, std::uint32_t frame) {
        if (Buffer.id && Frame == frame && Revision == surface.Revision) { return; }
        ProfileScope upload(FramePhase::Upload);
        mesh.RemapVertices(surface.Vertices, scratch);
        const auto bytes = scratch.size()*sizeof(Vertex);
        // Sokol forbids rewriting a transient buffer after binding it in the same frame.
        if (!Buffer.id || Bytes != bytes || Frame == frame) {
            sg_buffer_desc desc{};
            desc.size = bytes;
            desc.usage.write_transient = true;
            desc.label = "minvex-cloth-vertices";
            const auto candidate = sg_make_buffer(desc);
            try {
                RequireGpuResource(sg_query_buffer_state(candidate), candidate.id, BufferPool, "cloth vertex stream");
            } catch (...) {
                sg_destroy_buffer(candidate);
                throw;
            }
            sg_destroy_buffer(Buffer);
            Buffer = candidate;
        }
        sg_write_buffer_desc write{};
        write.src.data = {scratch.data(), bytes};
        write.dst.buffer = Buffer;
        sg_write_buffer_transient(write);
        Bytes = bytes;
        Frame = frame;
        Revision = surface.Revision;
    }
};
SceneRenderer::SceneRenderer(RenderSettings settings, std::shared_ptr<MeshResourceCache> cache)
    : meshResources_(cache ? std::move(cache) : CreateMeshResourceCache()), settings_(settings) {}
SceneRenderer::~SceneRenderer() = default;
unsigned SceneRenderer::Lod(const Camera& c,const Bounds& b,const Mat4& world,std::size_t levels) const {
    if (!settings_.Lod || !levels || debug_.View == DebugView::Wireframe) {return 0;}
    const Vec3 center=world.TransformPoint({(b.Min.X+b.Max.X)*.5f,(b.Min.Y+b.Max.Y)*.5f,(b.Min.Z+b.Max.Z)*.5f});const auto& e=world.Elements;
    const float scale=std::sqrt(e[0]*e[0]+e[1]*e[1]+e[2]*e[2]+e[4]*e[4]+e[5]*e[5]+e[6]*e[6]+e[8]*e[8]+e[9]*e[9]+e[10]*e[10]); // Conservative upper bound, including hierarchy-induced shear.
    const float radius=.5f*std::hypot(b.Max.X-b.Min.X,b.Max.Y-b.Min.Y,b.Max.Z-b.Min.Z)*scale;
    const float distance=std::max(c.NearPlane,std::hypot(center.X-c.Position.X,center.Y-c.Position.Y,center.Z-c.Position.Z)-radius);
    const float pixels=c.Projection == CameraProjection::Orthographic ? 2*radius*height_/c.OrthographicHeight:radius*height_/(std::tan(c.VerticalFovRadians*.5f)*distance);return std::isfinite(pixels) ? SelectMeshLod(pixels,settings_.LodBias,levels):0;
}
void SceneRenderer::PrepareBatches(const Camera& camera, const Camera* reflection) {
    stats_.Optimization={};
    instancingDiagnostics_.clear();
    coveredByBatch_.clear();
    const bool batchingPass=debug_.View!=DebugView::Wireframe && (viewportKnown_ || !settings_.FrustumCulling);
    using Outcome=InstancingOutcome;
    const auto record=[](ObjectInstancingDebugInfo& info,Outcome result,std::size_t count=1) {
        info.Primitives[static_cast<std::size_t>(result)]+=static_cast<std::uint32_t>(count);
    };
    if (!settings_.Instancing || !batchingPass) {
        batches_.clear();
        if (debug_.InspectInstancing) {
            for (const auto& item:items_) {
                auto& info=instancingDiagnostics_.emplace_back(ObjectInstancingDebugInfo{item.Object});
                for (const auto& part:item.VisibleParts()) {
                    record(info,settings_.Instancing ? Outcome::PassUnavailable:Outcome::Disabled,
                           item.Model->Meshes[part.MeshIndex].Primitives.size());
                }
            }
        }
        return;
    }
    ProfileScope cullBatch(FramePhase::CullBatch);
    for (auto& [key,batch]:batches_) {(void)key;batch->Transforms.clear();batch->Drawn=false;}
    const auto vp=camera.ViewProjection(aspect_);
    coveredByBatch_.reserve(items_.size());
    const auto reflectionVp=reflection ? reflection->ViewProjection(aspect_) : Mat4{};
    std::vector<std::pair<std::size_t,BatchKey>> candidates;
    if (debug_.InspectInstancing) {instancingDiagnostics_.reserve(items_.size());}
    for (const auto& item:items_) {
        coveredByBatch_.push_back(0);
        const auto index=instancingDiagnostics_.size();
        auto* info=debug_.InspectInstancing ?
            &instancingDiagnostics_.emplace_back(ObjectInstancingDebugInfo{item.Object}):nullptr;
        const bool overridden=item.MaterialOverrides && !item.MaterialOverrides->empty();
        if (overridden || item.Pose || item.Cloth) {
            if (info) {
                for (const auto& part:item.VisibleParts()) {
                    record(*info,item.Cloth ? Outcome::Cloth : overridden ? Outcome::MaterialOverride : Outcome::EvaluatedPose,
                           item.Model->Meshes[part.MeshIndex].Primitives.size());
                }
            }
            continue;
        }
        auto& model=*models_.at(item.Model.get());
        for (const auto& part:item.VisibleParts()) {
            const auto& primitives=item.Model->Meshes[part.MeshIndex].Primitives;
            if (part.SkinIndex) {
                if (info) {record(*info,Outcome::Skinning,primitives.size());}
                continue;
            }
            const auto transform=item.WorldTransform*part.Transform;
            (void)transform.NormalMatrix();
            const bool visible=!settings_.FrustumCulling || IntersectsFrustum(model.MeshBounds[part.MeshIndex],transform,vp);
            const bool mirrored=transform.LinearDeterminant()<0;
            bool covered=visible && item.VisibleParts().size()==1 && debug_.View!=DebugView::ShadowMap;
            const bool reflected=reflection && (!settings_.FrustumCulling ||
                IntersectsFrustum(model.MeshBounds[part.MeshIndex],transform,reflectionVp));
            for (std::size_t i=0;i<primitives.size();++i) {
                const auto& primitive=primitives[i];
                const bool alphaBlend=item.Model->Materials[primitive.MaterialIndex].AlphaBlend;
                if (primitive.HasSkinning || !primitive.MorphTargets.empty() || alphaBlend) {
                    covered=false;
                    if (info) {
                        record(*info,primitive.HasSkinning ? Outcome::Skinning:
                               !primitive.MorphTargets.empty() ? Outcome::Morph:Outcome::AlphaBlend);
                    }
                    continue;
                }
                auto* mesh=model.Meshes[part.MeshIndex][i].get();
                const auto append=[&](BatchKey key) {
                    auto& group=batches_[key];
                    if (!group) {group=std::make_unique<Batch>();}
                    if (group->Transforms.empty()) {
                        group->First=&item;
                        if (key.Pass==BatchPass::Main) {covered=false;}
                    }
                    group->Transforms.push_back(transform);
                };
                if (visible && debug_.View!=DebugView::ShadowMap) {
                    const BatchKey key{mesh,Lod(camera,model.MeshBounds[part.MeshIndex],transform,primitive.Lods.size()),mirrored,BatchPass::Main};
                    append(key);
                    if (info) {candidates.emplace_back(index,key);}
                } else if (info) {
                    record(*info,visible ? Outcome::PassUnavailable:Outcome::FrustumCulled);
                }
                // The water camera can see a different set of instances, even at the same LOD.
                if (reflected) {
                    const auto level=Lod(*reflection,model.MeshBounds[part.MeshIndex],transform,primitive.Lods.size());
                    append({mesh,level,mirrored,BatchPass::Reflection});
                }
                if (settings_.Shadow!=ShadowMode::Off) {append({mesh,0,mirrored,BatchPass::Shadow});}
            }
            // Each primitive will be emitted by a preceding instance. No need
            // to transform, cull and bind every material again in the main pass.
            if (covered) {coveredByBatch_.back()=1;}
        }
    }
    std::erase_if(batches_,[](const auto& entry) {return entry.second->Transforms.size()<2;});
    for (const auto& [index,key]:candidates) {
        record(instancingDiagnostics_[index],batches_.contains(key) ? Outcome::Batched:Outcome::NoMatchingInstance);
    }
    cullBatch.End();
    // Consecutive finishes, color and shadow draws often have identical lists.
    // First is just an index into candidates. Compare every byte before sharing.
    std::unordered_multimap<const RenderItem*,Batch*> streams;
    for (auto& [key,batch]:batches_) {
        key.Mesh->PrepareInstances();
        const auto [first,last]=streams.equal_range(batch->First);
        const auto shared=std::find_if(first,last,[&](const auto& entry) {
            return entry.second->Data->Matches(batch->Transforms);
        });
        if (shared!=last) {batch->Data=shared->second->Data;continue;}
        const auto bytes=batch->Transforms.size()*sizeof(Mat4);
        if (!batch->Data || !batch->Data->Matches(batch->Transforms)) {
            ProfileScope upload(FramePhase::Upload);
            auto stream=std::make_shared<Batch::Stream>();
            stream->Uploaded=batch->Transforms;
            sg_buffer_desc desc{};
            desc.data={stream->Uploaded.data(),bytes};
            desc.label="static-instance-transforms";
            stream->Buffer=sg_make_buffer(desc);
            RequireGpuResource(sg_query_buffer_state(stream->Buffer),stream->Buffer.id,BufferPool,"static instance batch");
            batch->Data=std::move(stream);
        }
        streams.emplace(batch->First,batch.get());
        stats_.Optimization.InstanceBufferBytes+=bytes;
    }
}

void SceneRenderer::Prepare(const Scene& scene) {
    Prepare(scene, scene.CollectRenderItems());
}

void SceneRenderer::Prepare(const Scene& scene, std::vector<RenderItem> items) {
    Prepare(scene, std::move(items), scene.MainCamera);
}

void SceneRenderer::Prepare(const Scene& scene, std::vector<RenderItem> items, const Camera& camera,
                            const Camera* reflection) {
    items_ = std::move(items);
    scene.ValidateLighting();
    if (!sg_isvalid()) {throw std::logic_error("Initialize Sokol GFX before preparing a Scene.");}
    const bool extended=settings_.Lighting==LightingMode::Advanced&&(!scene.RectLights.empty()||(settings_.Shadow!=ShadowMode::Off&&(std::any_of(scene.PointLights.begin(),scene.PointLights.end(),[](const auto& l){return l.Shadow.Enabled&&l.Intensity>0;})||std::any_of(scene.SpotLights.begin(),scene.SpotLights.end(),[](const auto& l){return l.Shadow.Enabled&&l.Intensity>0;}))));
    const bool useEnvironment = HasEnvironmentLighting(scene,settings_);
    const bool pbr = settings_.Pbr || useEnvironment;
    if (extended!=extendedLighting_ || pbr!=pbrPipeline_) {
        batches_.clear();
        models_.clear();
        extendedLighting_=extended;
        pbrPipeline_=pbr;
    }
    if (settings_.Lighting==LightingMode::Advanced && settings_.Pbr && !scene.RectLights.empty()) {if (!area_) {area_=std::make_unique<AreaLookup>();}}else {area_.reset();}

    std::unordered_set<const ModelAsset*> needed;
    std::uint64_t signature=14695981039346656037ull;
    ProfileScope identityHash(FramePhase::Hash);
    const ModelAsset* previous=nullptr;
    for (const auto& item : items_) {
        if (previous==item.Model.get()) {continue;}
        previous=item.Model.get();
        if (needed.insert(item.Model.get()).second) {HashResourceIdentity(signature,item.Model.get());}
    }
    identityHash.End();
    // Retire assets removed from the Scene before allocating their replacements.
    std::erase_if(models_, [&needed](const auto& entry) { return !needed.contains(entry.first); });
    for (const auto& item : items_) {
        if (!models_.contains(item.Model.get())) {
            ProfileScope upload(FramePhase::Upload);
            auto model = std::make_unique<GpuModel>();
            model->Upload(item.Model,settings_,extendedLighting_,pbrPipeline_,meshResources_);
            models_.emplace(item.Model.get(), std::move(model));
        }
    }
    if (!clothStreams_.empty()) {
        std::erase_if(clothStreams_, [&](const auto& entry) {
            return std::none_of(items_.begin(), items_.end(), [&](const RenderItem& item) {
                return item.Object == entry.first && bool(item.Cloth);
            });
        });
    }
    std::uint64_t clothBytes = 0;
    for (const auto& item : items_) {
        if (!item.Cloth) { continue; }
        auto& stream = clothStreams_[item.Object];
        if (!stream) { stream = std::make_unique<ClothStream>(); }
        const auto& mesh = *models_.at(item.Model.get())->Meshes[item.Model->Parts.front().MeshIndex].front();
        stream->Update(*item.Cloth, mesh, clothUpload_, sg_query_stats().prev_frame.frame_index);
        clothBytes += stream->Bytes;
    }
    for (auto& [key,model]:models_) {(void)key;model->BeginMaterials();}
    bool needsEnvironment = false;
    for (const auto& item : items_) {
        auto& gpu = *models_.at(item.Model.get());
        if (!item.MaterialOverrides || item.MaterialOverrides->empty()) {
            if (gpu.UsedDefaultMaterials) { continue; }
            gpu.UsedDefaultMaterials = true;
        }
        // Keep material resources resident while toggling isolation.
        for (const auto& part : item.Model->Parts) {
            const auto& primitives = item.Model->Meshes[part.MeshIndex].Primitives;
            for (std::size_t i = 0; i < primitives.size(); ++i) {
                const auto& material = RenderMaterial(item, primitives[i].MaterialIndex);
                gpu.UseMaterial(material, settings_, useEnvironment);
                needsEnvironment |= useEnvironment && UsesPbrMaterial(material);
                auto& mesh = *gpu.Meshes[part.MeshIndex][i];
                if (material.DoubleSided) { mesh.PrepareDoubleSided(); }
                if (material.AlphaBlend && (debug_.View == DebugView::Lit || debug_.View == DebugView::Unlit)) {
                    mesh.PrepareAlphaBlend(material.DoubleSided);
                }
            }
        }
    }
    needsSkyReflection_ = needsEnvironment && HasSkyReflections(scene,settings_);
    if (needsEnvironment && !needsSkyReflection_) {
        const auto& light = scene.GetEnvironmentLighting();
        const auto& map = light.Studio ? StudioEnvironmentMap() : light.Map;
        const bool detailed = settings_.Textures != TextureQuality::Low && settings_.MaxTextureSize >= EnvironmentMap::DetailedWidth;
        if (!environment_ || environment_->Map != map || (environment_->Width==EnvironmentMap::DetailedWidth)!=detailed) {
            ProfileScope upload(FramePhase::Upload);
            environment_ = std::make_unique<EnvironmentTexture>(map,detailed);
        }
        HashEnvironmentResources(signature,light);
    } else {
        environment_.reset();
    }
    for (auto& [key,model]:models_) {(void)key;model->EndMaterials();}
    if (debug_.View == DebugView::Wireframe) {for (auto& [key,model]:models_) {(void)key;for (std::size_t i=0;i<model->Meshes.size();++i) {for (std::size_t p=0;p<model->Meshes[i].size();++p) {model->Meshes[i][p]->PrepareWireframe(model->Asset->Meshes[i].Primitives[p].Geometry);}}}}
    stats_.ResidentModels = models_.size();
    {
        ProfileScope resourceHash(FramePhase::Hash);
        HashMaterialResources(signature,items_,settings_,useEnvironment);
        HashLightAllocations(signature,scene,settings_.Lighting==LightingMode::Advanced,settings_.Shadow!=ShadowMode::Off);
        stats_.ResidentAssetSignature=signature;
    }
    stats_.ResidentPrimitives = stats_.ResidentImages = 0;
    stats_.MaxResidentTextureSize=0;
    stats_.LogicalTextureBytes=0;
    stats_.LogicalBufferBytes=clothBytes;
    for (const auto& [key, model] : models_) {
        (void)key;
        stats_.LogicalTextureBytes+=model->TextureBytes;stats_.LogicalBufferBytes+=model->BufferBytes;
        for (const auto& mesh : model->Meshes) { stats_.ResidentPrimitives += mesh.size(); }
        for (const auto& image : model->Images) { if (image.Image.id) { ++stats_.ResidentImages;stats_.MaxResidentTextureSize=std::max(stats_.MaxResidentTextureSize,image.Size); } }
        if (model->TerrainNormals.Image.id) {
            ++stats_.ResidentImages;
            stats_.MaxResidentTextureSize=std::max(stats_.MaxResidentTextureSize,model->TerrainNormals.Size);
        }
    }
#if defined(__EMSCRIPTEN__)
    std::vector<ObjectId> live;for (const auto& item:items_) {live.push_back(item.Object);}
    for (auto& [key,model]:models_) {(void)key;for (auto& mesh:model->Meshes) {for (auto& renderer:mesh) {renderer->PruneWebDeformation(live);stats_.LogicalBufferBytes+=renderer->WebDeformationBytes();}}}
#endif
    if (stats_.ResidentPrimitives) {stats_.LogicalTextureBytes+=MeshFallbackTextureBytes;}
    if (area_) {stats_.LogicalTextureBytes+=65536;}
    if (environment_) {
        ++stats_.ResidentImages;
        stats_.MaxResidentTextureSize=std::max(stats_.MaxResidentTextureSize,environment_->Width);
        stats_.LogicalTextureBytes+=environment_->Bytes;
    }
    PrepareBatches(camera,reflection);
    if (!scene.HasParticleEffects()) { particles_.reset(); }
    else if (debug_.View == DebugView::Lit || debug_.View == DebugView::Unlit) {
        if (!particles_) { particles_ = std::make_unique<ParticleRenderer>(); }
        particles_->Prepare(scene, camera, settings_, viewportKnown_ ? std::optional{aspect_} : std::nullopt);
    }
    if (particles_) {
        stats_.LogicalBufferBytes += particles_->BufferBytes();
        stats_.LogicalTextureBytes += particles_->TextureBytes();
    }
    PruneMeshResourceCache(*meshResources_);
}

void SceneRenderer::Draw(const Scene& scene,float aspect,const ShadowSampling& shadow) {
    Draw(scene, scene.MainCamera, aspect, shadow);
}

void SceneRenderer::Draw(const Scene& scene,const Camera& camera,float aspect,const ShadowSampling& shadow,
                         const SkyReflectionSampling& sky,SceneColorPhase phase,float clipY,
                         const std::function<void()>& afterOpaque) {
    const auto previousOptimization=stats_.Optimization;
    DrawImpl(scene, camera, camera.ViewProjection(aspect), false, shadow,{},sky,phase,clipY,afterOpaque);
    if (phase==SceneColorPhase::Reflection) {stats_.Optimization=previousOptimization;}
    if ((phase==SceneColorPhase::All || phase==SceneColorPhase::Transparent) && particles_ &&
        particles_->Count() && (debug_.View == DebugView::Lit || debug_.View == DebugView::Unlit)) {
        ProfileScope profileParticles(FramePhase::Particles);
        stats_.LastDrawCalls += particles_->Draw(camera.ProjectionMatrix(aspect));
        stats_.LastTriangles += particles_->Triangles();
    }
}
void SceneRenderer::DrawShadow(const Scene& scene,const Mat4& matrix,ShaderVec4 radial,bool append) {
    if (!append) {stats_.LastShadowDrawCalls=stats_.LastShadowTriangles=0;}
    DrawImpl(scene,scene.MainCamera,matrix,true,{},radial);
}
void SceneRenderer::DrawImpl(const Scene& scene,const Camera& camera,const Mat4& viewProjection,bool shadowPass,
                             const ShadowSampling& shadow,ShaderVec4 radial,const SkyReflectionSampling& sky,
                             SceneColorPhase phase,float clipY,const std::function<void()>& afterOpaque) {
    scene.ValidateLighting();
    const auto batchPass=shadowPass ? BatchPass::Shadow :
        (phase==SceneColorPhase::Reflection ? BatchPass::Reflection : BatchPass::Main);
    // The combined color path queues transparent primitives during traversal.
    // Timestamp its actual sort and draw below without introducing a second traversal.
    ProfileScope profileOpaque(batchPass==BatchPass::Main && phase!=SceneColorPhase::Transparent ?
                               FramePhase::Opaque : FramePhase::Count);
    ProfileScope profileTransparent(!shadowPass && phase==SceneColorPhase::Transparent ?
                                    FramePhase::Transparent : FramePhase::Count);
    if (phase!=SceneColorPhase::Transparent) {
        for (auto& [key,batch]:batches_) {
            if (key.Pass==batchPass) {batch->Drawn=false;}
        }
        if (!shadowPass) {
            stats_.LastWireLines=stats_.LastDrawCalls=stats_.LastCulledParts=stats_.LastTriangles=0;
            if (settings_.Shadow==ShadowMode::Off) {stats_.LastShadowDrawCalls=stats_.LastShadowTriangles=0;}
        }
    }

    struct TransparentDraw {
        const RenderItem* Item;
        const ModelPart* Part;
        const GpuModel* Model;
        const MaterialAsset* Material;
        std::size_t Primitive;
        Mat4 Transform;
        std::vector<Mat4> Palette;
        std::vector<float> Weights;
        sg_view Texture;
        sg_sampler Sampler;
        double Depth;
    };
    std::vector<TransparentDraw> transparent;
    std::optional<Mat4> view;
    const bool sortBlended = debug_.View == DebugView::Lit || debug_.View == DebugView::Unlit;
    sg_pipeline activePipeline{}; // Isolated to this draw sequence, including a single atlas face.
    MeshLighting frameLighting;
    if (const auto& plane=scene.GetSectionPlane()) {
        frameLighting.Section={plane->Normal.X,plane->Normal.Y,plane->Normal.Z,plane->Offset};
    }
    if (phase==SceneColorPhase::Reflection) {frameLighting.ReflectionClip={clipY,1,0,0};}
    // Clang can discard the generated typedef's alignment as a template argument.
    // WebGL reads these bytes from a Float32Array.
    struct alignas(16) MaterialUniforms { material_params_t Values; };
    std::optional<MaterialUniforms> fragment;
    if (!shadowPass) {
        frameLighting.Advanced = settings_.Lighting == LightingMode::Advanced;
        frameLighting.Points = scene.PointLights;
        frameLighting.Spots = scene.SpotLights;
        frameLighting.Rects = scene.RectLights;
        frameLighting.Ambient = scene.Ambient;
        frameLighting.Shadow = &shadow;
        if (area_) {
            frameLighting.LtcMatrix = area_->MatrixView;
            frameLighting.LtcAmplitude = area_->AmplitudeView;
            frameLighting.LtcSampler = area_->Sampler;
        }
        frameLighting.Debug = debug_;
        frameLighting.NearPlane = camera.NearPlane;
        frameLighting.FarPlane = camera.FarPlane;
        frameLighting.Orthographic = camera.Projection == CameraProjection::Orthographic;
        frameLighting.Pbr = settings_.Pbr && frameLighting.Advanced;
        const auto& atmosphere = scene.GetAtmosphereSky();
        if (atmosphere && settings_.Lighting != LightingMode::Unlit) {
            const auto& c = atmosphere->Clouds;
            frameLighting.CloudLayer = {c.Coverage,c.Density,c.BaseHeightMeters*.001f,c.ThicknessMeters*.001f};
            frameLighting.CloudField = {-c.WindMetersPerSecond[0]*c.TimeSeconds*.001f,
                -c.WindMetersPerSecond[1]*c.TimeSeconds*.001f,c.ScaleMeters*.001f,c.ShadowStrength};
            frameLighting.CloudOptions = {atmosphere->GroundLevelMeters*.001f,
                UsesSkyboxClouds(c,settings_) ? 1.f : 0.f,0,0};
        }
        if (sky.View.id && atmosphere) {
            frameLighting.EnvironmentTexture = sky.View;
            frameLighting.EnvironmentSampler = sky.Sampler;
            frameLighting.EnvironmentIntensity = atmosphere->ReflectionIntensity;
            frameLighting.EnvironmentScale = sky.Encoded ? 16.f : 1.f;
            frameLighting.EnvironmentLdr = !settings_.PostProcessing;
            frameLighting.SkyReflectionMode = sky.Encoded ? 2.f : 1.f;
            frameLighting.EnvironmentMaxLod = static_cast<float>(sky.MipLevels-1);
        } else if (environment_) {
            const auto& light = scene.GetEnvironmentLighting();
            frameLighting.EnvironmentTexture = environment_->View;
            frameLighting.EnvironmentSampler = environment_->Sampler;
            frameLighting.EnvironmentDiffuse = environment_->Map->Diffuse;
            frameLighting.EnvironmentRotation = light.RotationRadians;
            frameLighting.EnvironmentIntensity = light.Intensity;
            frameLighting.EnvironmentScale = environment_->Scale;
            frameLighting.EnvironmentMaxLod = static_cast<float>(environment_->Levels-1);
            frameLighting.EnvironmentLdr = !settings_.PostProcessing;
        }
        frameLighting.Eye = camera.Position;
        frameLighting.ViewDirection = {camera.Position.X-camera.Target.X,camera.Position.Y-camera.Target.Y,camera.Position.Z-camera.Target.Z};
        fragment.emplace(MaterialUniforms{PrepareMaterialUniforms(scene.Sun, frameLighting)});
    }
    const auto drawColor = [&](const RenderItem& item, const ModelPart& part, const GpuModel& model,
                               const MaterialAsset& material, std::size_t i, const Mat4& transform,
                               std::span<const Mat4> palette, std::span<const float> weights,
                               sg_view texture, sg_sampler sampler) {
        const auto& mesh = item.Model->Meshes[part.MeshIndex];
        auto lighting = frameLighting;
        lighting.MorphWeights=weights;lighting.Object=item.Object;lighting.Node=part.Node;
        if (item.Cloth) {
            lighting.VertexOverride = clothStreams_.at(item.Object)->Buffer;
            lighting.Mirrored = item.Cloth->Mirrored;
        }
        const auto textures = SelectMaterialTextures(material,settings_,frameLighting.EnvironmentTexture.id != 0);
        const auto bindMap = [&](std::optional<std::size_t> textureIndex, bool linear, sg_view& view, sg_sampler& mapSampler) {
            if (!textureIndex) { return; }
            const auto imageIndex = item.Model->Textures.at(*textureIndex).ImageIndex;
            view = model.Images.at(imageIndex + (linear ? item.Model->Images.size() : 0)).View;
            mapSampler = model.Samplers.at(*textureIndex);
        };
        if (const auto* surface=TerrainSurfaceFor(*item.Model)) {
            bindMap(TerrainSplatTexture,true,lighting.TerrainWeights,lighting.TerrainWeightSampler);
            bindMap(FirstTerrainTileTexture,false,texture,sampler);
            for (std::size_t tile=0;tile<lighting.TerrainTiles.size();++tile) {
                const auto index=FirstTerrainTileTexture+tile+1;
                lighting.TerrainTiles[tile]=model.Images.at(item.Model->Textures.at(index).ImageIndex).View;
            }
            const auto scales=[&](double length) {
                const auto& layers=surface->Layers;
                return ShaderVec4{float(length/layers[0].TileMeters),float(length/layers[1].TileMeters),
                                  float(length/layers[2].TileMeters),float(length/layers[3].TileMeters)};
            };
            lighting.TerrainScaleX=scales(item.Model->Terrain->Width());
            lighting.TerrainScaleZ=scales(item.Model->Terrain->Depth());
            const auto& layers=surface->Layers;
            lighting.TerrainRoughness={layers[0].Roughness,layers[1].Roughness,layers[2].Roughness,layers[3].Roughness};
            lighting.TerrainProjection={1/layers[0].TileMeters,1/layers[1].TileMeters,1/layers[2].TileMeters,1/layers[3].TileMeters};
            lighting.TerrainNormalStrength={layers[0].NormalStrength,layers[1].NormalStrength,layers[2].NormalStrength,layers[3].NormalStrength};
            lighting.TerrainVariation={layers[0].Variation,layers[1].Variation,layers[2].Variation,layers[3].Variation};
            lighting.TerrainNormals=model.TerrainNormals.View;
        }
        bindMap(textures.Normal,true,lighting.NormalTexture,lighting.NormalSampler);
        if (lighting.Pbr || lighting.EnvironmentTexture.id) {
            bindMap(textures.MetallicRoughness,true,lighting.MetallicRoughnessTexture,lighting.MetallicRoughnessSampler);
            bindMap(textures.Emissive,false,lighting.EmissiveTexture,lighting.EmissiveSampler);
            lighting.PackedOcclusion = textures.Occlusion && textures.Occlusion == textures.MetallicRoughness;
            if (!lighting.PackedOcclusion) { bindMap(textures.Occlusion,true,lighting.OcclusionTexture,lighting.OcclusionSampler); }
        }
        auto* renderer=model.Meshes.at(part.MeshIndex).at(i).get();const auto level=item.Cloth || part.SkinIndex || !weights.empty() ? 0:Lod(camera,model.MeshBounds[part.MeshIndex],transform,mesh.Primitives[i].Lods.size());lighting.Lod=level;
        const bool eligible=!batches_.empty() && !material.AlphaBlend && (!item.MaterialOverrides || item.MaterialOverrides->empty()) && !mesh.Primitives[i].HasSkinning && !item.Pose && !item.Cloth;
        std::size_t count=1;Mat4 drawTransform=transform;
        if (eligible) {
            const BatchKey key{renderer,level,transform.LinearDeterminant()<0,batchPass};
            if (const auto group=batches_.find(key); group!=batches_.end()) {
                auto& batch=*group->second;
                if (batch.Drawn) {return;}
                batch.Drawn=true;count=batch.Transforms.size();lighting.Instances=batch.Data->Buffer;lighting.InstanceCount=static_cast<int>(count);lighting.Mirrored=key.Mirrored;drawTransform=Mat4::Identity();
                stats_.Optimization.InstancedObjects+=count;++stats_.Optimization.InstanceDraws;stats_.Optimization.SavedDrawCalls+=count-1;
            }
        }
        renderer->DrawPrepared(drawTransform,viewProjection,fragment->Values,activePipeline,material,texture,sampler,palette,settings_.Lighting == LightingMode::Unlit,lighting);
        ++stats_.LastDrawCalls;stats_.Optimization.LodDraws[level]+=count;stats_.Optimization.SourceTriangles+=mesh.Primitives[i].Geometry.Indices.size()/3*count;
        if (debug_.View == DebugView::Wireframe) {stats_.LastWireLines+=mesh.Primitives[i].Geometry.Indices.size();}else {const auto triangles=renderer->TriangleCount(level)*count;stats_.LastTriangles+=triangles;stats_.Optimization.SubmittedTriangles+=triangles;}
    };
    const bool useCoverage=!shadowPass && phase!=SceneColorPhase::Reflection && !coveredByBatch_.empty();
    for (const auto& item : items_) {
        if (useCoverage && coveredByBatch_[&item-items_.data()]) {continue;}
        const auto found = models_.find(item.Model.get());
        if (found == models_.end()) { throw std::logic_error("Call SceneRenderer::Prepare after changing visible model instances."); }
        const auto& model = *found->second;
        const auto& pose = item.Pose;
        for (const auto& part : item.VisibleParts()) {
            const auto weights=item.Model->Meshes.at(part.MeshIndex).MorphWeights.empty() ? std::vector<float>{}:item.Animation->EvaluateMorphWeights(part.Node);
            const auto meshBounds=item.Cloth ? item.Cloth->WorldBounds : model.BoundsFor(part.MeshIndex,weights);
            auto transform = item.Cloth ? Mat4::Identity() :
                item.WorldTransform * (pose && part.Node != NoJoint ? pose->Global.at(part.Node) : part.Transform);
            std::vector<Mat4> palette;
            if (part.SkinIndex) {
                if (!pose) { throw std::logic_error("Skinned instances require evaluated pose state."); }
                const auto& skin = item.Model->Skins.at(*part.SkinIndex);
                for (std::size_t i=0;i<skin.Joints.size();++i) {
                    const auto matrix = pose->Global.at(skin.Joints[i])*skin.InverseBindMatrices.at(i);
                    (void)matrix.NormalMatrix(); palette.push_back(matrix);
                }
                // Mesh-node world cancels against inverse(mesh world) in glTF's
                // joint palette. Apply the Scene instance transform exactly once.
                transform = item.WorldTransform;
            }
            if ((!shadowPass && settings_.FrustumCulling)||(shadowPass && radial.W>0)) {
                bool visible=IntersectsFrustum(meshBounds,transform,viewProjection);
                if (part.SkinIndex) {
                    Bounds combined;bool first=true;const auto& b=meshBounds;
                    // Union first, then test: two off-screen joints can blend a
                    // vertex into the visible region between them.
                    for (const auto& joint:palette) {for (unsigned mask=0;mask<8;++mask) {
                        const auto p=joint.TransformPoint({mask&1?b.Max.X:b.Min.X,mask&2?b.Max.Y:b.Min.Y,mask&4?b.Max.Z:b.Min.Z});
                        if (first) {combined={p,p};first=false;}combined.Min={std::min(combined.Min.X,p.X),std::min(combined.Min.Y,p.Y),std::min(combined.Min.Z,p.Z)};combined.Max={std::max(combined.Max.X,p.X),std::max(combined.Max.Y,p.Y),std::max(combined.Max.Z,p.Z)};
                    }}
                    visible=IntersectsFrustum(combined,item.WorldTransform,viewProjection);
                }
                if (!visible) {++stats_.LastCulledParts;continue;}
            }
            const auto& mesh = item.Model->Meshes.at(part.MeshIndex);
            for (std::size_t i = 0; i < mesh.Primitives.size(); ++i) {
                const auto& material = RenderMaterial(item,mesh.Primitives[i].MaterialIndex);
                if (!shadowPass && ((phase==SceneColorPhase::Opaque && material.AlphaBlend) ||
                    (phase==SceneColorPhase::Transparent && !material.AlphaBlend) ||
                    (phase==SceneColorPhase::Reflection && material.AlphaBlend))) {continue;}
                if (shadowPass && material.AlphaBlend) { continue; }
                sg_view texture{};
                sg_sampler sampler{};
                if (material.BaseColorTexture) {
                    const auto index = *material.BaseColorTexture;
                    texture = model.Images.at(item.Model->Textures.at(index).ImageIndex).View;
                    sampler = model.Samplers.at(index);
                }
                if (shadowPass) {
                    auto* renderer = model.Meshes.at(part.MeshIndex).at(i).get();
                    MeshLighting instances;
                    instances.Section=frameLighting.Section;
                    instances.MorphWeights = weights;
                    instances.Object=item.Object;
                    instances.Node=part.Node;
                    if (item.Cloth) {
                        instances.VertexOverride = clothStreams_.at(item.Object)->Buffer;
                        instances.Mirrored = item.Cloth->Mirrored;
                    }
                    auto drawTransform = transform;
                    std::size_t count = 1;
                    const bool eligible = !batches_.empty() && (!item.MaterialOverrides || item.MaterialOverrides->empty()) &&
                        !mesh.Primitives[i].HasSkinning && !item.Pose && !item.Cloth;
                    if (eligible) {
                        const BatchKey key{renderer,0,transform.LinearDeterminant()<0,batchPass};
                        if (const auto group=batches_.find(key); group!=batches_.end()) {
                            auto& batch = *group->second;
                            if (batch.Drawn) { continue; }
                            batch.Drawn = true;
                            count = batch.Transforms.size();
                            instances.Instances = batch.Data->Buffer;
                            instances.InstanceCount = static_cast<int>(count);
                            instances.Mirrored = key.Mirrored;
                            drawTransform = Mat4::Identity();
                            ++stats_.Optimization.InstanceDraws;
                            stats_.Optimization.SavedDrawCalls += count - 1;
                        }
                    }
                    renderer->DrawShadow(drawTransform,viewProjection,material,texture,sampler,palette,instances,radial,activePipeline);
                    ++stats_.LastShadowDrawCalls;
                    stats_.LastShadowTriangles += mesh.Primitives[i].Geometry.Indices.size()/3*count;
                } else if (sortBlended && material.AlphaBlend) {
                    if (!view) { view = Mat4::LookAt(camera.Position, camera.Target, camera.Up); }
                    const auto center = item.Cloth ? Vec3{(meshBounds.Min.X+meshBounds.Max.X)*.5f,
                        (meshBounds.Min.Y+meshBounds.Max.Y)*.5f, (meshBounds.Min.Z+meshBounds.Max.Z)*.5f} :
                        transform.TransformPoint(model.PrimitiveCenters[part.MeshIndex][i]);
                    const auto& m = view->Elements;
                    const auto depth = double(m[2]) * center.X + double(m[6]) * center.Y + double(m[10]) * center.Z + m[14];
                    if (std::isfinite(depth)) {
                        transparent.push_back({&item, &part, &model, &material, i, transform, palette, weights, texture, sampler, depth});
                    }
                } else {
                    drawColor(item, part, model, material, i, transform, palette, weights, texture, sampler);
                }
            }
        }
    }
    if (!shadowPass) {
        profileOpaque.End();
        if (afterOpaque) afterOpaque();
        ProfileScope queuedTransparent(phase==SceneColorPhase::All && !transparent.empty() ?
                                       FramePhase::Transparent : FramePhase::Count);
        std::stable_sort(transparent.begin(), transparent.end(), [](const auto& a, const auto& b) { return a.Depth < b.Depth; });
        for (const auto& draw : transparent) {
            drawColor(*draw.Item, *draw.Part, *draw.Model, *draw.Material, draw.Primitive, draw.Transform,
                draw.Palette, draw.Weights, draw.Texture, draw.Sampler);
        }
        stats_.Optimization.CulledParts = stats_.LastCulledParts;
    }
}

Mat4 SceneRenderer::ShadowViewProjection(const Scene& scene,Vec3* extent) const {
    if (extent) {*extent={1,1,1};}
    Bounds world;bool first=true;
    std::vector<Bounds> unlit;
    const auto expand=[](Bounds& box,Vec3 p) {
        box.Min={std::min(box.Min.X,p.X),std::min(box.Min.Y,p.Y),std::min(box.Min.Z,p.Z)};
        box.Max={std::max(box.Max.X,p.X),std::max(box.Max.Y,p.Y),std::max(box.Max.Z,p.Z)};
    };
    for (const auto& item:items_) {
        const auto found=models_.find(item.Model.get());if (found == models_.end()) {continue;}
        const auto& pose = item.Pose;
        for (const auto& part:item.VisibleParts()) {
            const auto weights=item.Model->Meshes.at(part.MeshIndex).MorphWeights.empty() ? std::vector<float>{}:item.Animation->EvaluateMorphWeights(part.Node);
            const auto bounds=item.Cloth ? item.Cloth->WorldBounds : found->second->BoundsFor(part.MeshIndex,weights);
            const auto& primitives=item.Model->Meshes[part.MeshIndex].Primitives;
            const bool receives=std::any_of(primitives.begin(),primitives.end(),[&](const auto& primitive) {
                const auto& material=RenderMaterial(item,primitive.MaterialIndex);
                return !material.Unlit && material.Shading!=ShadingModel::Unlit;
            });
            const auto corners=[&](const Mat4& m) {
                const auto lo=m.TransformPoint(bounds.Min);
                if (receives && first) {world={lo,lo};first=false;}
                auto& box=receives ? world : unlit.emplace_back(Bounds{lo,lo});
                expand(box,lo);
                for (unsigned mask=1;mask<8;++mask) {
                    expand(box,m.TransformPoint({mask&1?bounds.Max.X:bounds.Min.X,
                        mask&2?bounds.Max.Y:bounds.Min.Y,mask&4?bounds.Max.Z:bounds.Min.Z}));
                }
            };
            if (item.Cloth) {corners(Mat4::Identity());}
            else if (part.SkinIndex && pose) {const auto& skin=item.Model->Skins.at(*part.SkinIndex);for (std::size_t i=0;i<skin.Joints.size();++i) {corners(item.WorldTransform*pose->Global.at(skin.Joints[i])*skin.InverseBindMatrices.at(i));}}
            else {corners(item.WorldTransform*(pose && part.Node != NoJoint ? pose->Global.at(part.Node):part.Transform));}
        }
    }
    // Flat unlit backdrops can be much larger than the subject. A caster
    // downstream of every receiver cannot shadow one, even off camera.
    const auto& sun=scene.Sun.Direction;
    const auto receivers=world;
    const bool allUnlit=first;
    for (const auto& box:unlit) {
        if (!allUnlit && ((sun.X<=0 && box.Max.X<receivers.Min.X) || (sun.X>=0 && box.Min.X>receivers.Max.X) ||
                         (sun.Y<=0 && box.Max.Y<receivers.Min.Y) || (sun.Y>=0 && box.Min.Y>receivers.Max.Y) ||
                         (sun.Z<=0 && box.Max.Z<receivers.Min.Z) || (sun.Z>=0 && box.Min.Z>receivers.Max.Z))) {continue;}
        if (first) {world=box;first=false;}
        expand(world,box.Min);expand(world,box.Max);
    }
    if (first) {return Mat4::Identity();}
    const Vec3 center{(world.Min.X+world.Max.X)*.5f,(world.Min.Y+world.Max.Y)*.5f,(world.Min.Z+world.Max.Z)*.5f};
    const auto radius=std::max(1.0f,std::hypot(world.Max.X-world.Min.X,world.Max.Y-world.Min.Y,world.Max.Z-world.Min.Z)*.5f);
    const auto& direction=scene.Sun.Direction;const auto length=std::hypot(direction.X,direction.Y,direction.Z);const Vec3 d{direction.X/length,direction.Y/length,direction.Z/length};
    const Mat4 view=Mat4::LookAt({center.X-d.X*(radius*2+10),center.Y-d.Y*(radius*2+10),center.Z-d.Z*(radius*2+10)},center,std::abs(d.Y) > .98f ? Vec3{0,0,1}:Vec3{0,1,0});
    Bounds b;bool initial=true;for (unsigned mask=0;mask<8;++mask) {const auto p=view.TransformPoint({mask&1?world.Max.X:world.Min.X,mask&2?world.Max.Y:world.Min.Y,mask&4?world.Max.Z:world.Min.Z});if (initial) {b={p,p};initial=false;}b.Min={std::min(b.Min.X,p.X),std::min(b.Min.Y,p.Y),std::min(b.Min.Z,p.Z)};b.Max={std::max(b.Max.X,p.X),std::max(b.Max.Y,p.Y),std::max(b.Max.Z,p.Z)};}
    const auto margin=std::max(.05f,radius*.02f);const float left=b.Min.X-margin,right=b.Max.X+margin,bottom=b.Min.Y-margin,top=b.Max.Y+margin,near=std::max(.01f,-b.Max.Z-margin),far=std::max(near+.01f,-b.Min.Z+margin);
    if (extent) {*extent={right-left,top-bottom,far-near};}
    Mat4 projection=Mat4::Identity();projection.Elements[0]=2/(right-left);projection.Elements[5]=2/(top-bottom);projection.Elements[10]=1/(near-far);projection.Elements[12]=-(right+left)/(right-left);projection.Elements[13]=-(top+bottom)/(top-bottom);projection.Elements[14]=near/(near-far);
    auto shadow=projection*view;
    // Anchor the world origin to the shadow texel grid. The projection margin
    // covers the half-texel adjustment without changing the depth interval.
    const float halfSize=.5f*static_cast<float>(settings_.ShadowResolution);
    if (halfSize>0) {
        for (const int axis:{12,13}) shadow.Elements[axis]=std::round(shadow.Elements[axis]*halfSize)/halfSize;
    }
    return shadow;
}
void SceneRenderer::Clear() noexcept {
    particles_.reset();
    area_.reset();
    environment_.reset();
    items_.clear();
    batches_.clear();
    coveredByBatch_.clear();
    clothStreams_.clear();
    clothUpload_.clear();
    models_.clear();
    stats_ = {};
}

std::span<const ParticleEmitterDebugInfo> SceneRenderer::ParticleDiagnostics() const noexcept {
    if (!particles_ || (debug_.View != DebugView::Lit && debug_.View != DebugView::Unlit)) { return {}; }
    return particles_->Diagnostics();
}

void SceneRenderer::Inspect(std::vector<DebugResource>& resources) const {
    for (const auto& [key, stream] : clothStreams_) {
        (void)key;
        InspectBuffer(resources, stream->Buffer, "Cloth vertices");
    }
    if (particles_) { particles_->Inspect(resources); }
    if (environment_) { InspectImage(resources,environment_->Image,"HDR environment radiance"); }
    if (area_) {
        InspectImage(resources, area_->Matrix, "Rect LTC matrix");
        InspectImage(resources, area_->Amplitude, "Rect LTC amplitude");
    }
    for (const auto& [key, model] : models_) {
        (void)key;
        for (const auto& mesh : model->Meshes) {
            for (const auto& primitive : mesh) { primitive->Inspect(resources); }
        }
        for (const auto& image : model->Images) { InspectImage(resources, image.Image, "Asset texture (base/normal)"); }
        InspectImage(resources,model->TerrainNormals.Image,"Terrain layer normals");
    }
    std::unordered_set<unsigned> inspected;
    for (const auto& [key, batch] : batches_) {
        (void)key;
        if (batch->Data && inspected.insert(batch->Data->Buffer.id).second) {
            InspectBuffer(resources, batch->Data->Buffer, "Static instance transforms");
        }
    }
}

} // namespace lv::detail
