#include "RenderSurface.h"
#include "UiRenderer.h"
#include "CinematicPost.h"
#include "LocalShadowAtlas.h"
#include "platform/FrameProfiling.h"
#include "platform/GpuResourceError.h"
#include "platform/GpuPoolTracking.h"
#include "GraphicsTelemetry.h"
#include "DebugRenderer.h"
#include "DebugResources.h"
#include "TextureData.h"
#include "WaterQuality.h"
#include "telemetry/ResourceSignature.h"
#include "debug.glsl.h"
#include "present.glsl.h"
#include "atmosphere.glsl.h"
#include "water.glsl.h"
#include <algorithm>
#include <chrono>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <numbers>
#include <unordered_set>

namespace lv::detail {
namespace {void Require(bool value,const char* message) {if (!value) {throw std::runtime_error(message);}}}
struct RenderSurface::Targets {
    sg_image Color{},Msaa{},Depth{},PostColor{};
    sg_view Attachment{},Resolve{},DepthAttachment{},Texture{},PostAttachment{},PostTexture{};
    Targets(int width,int height,int samples,bool hdr,bool post) {
        try {
            const auto defaults=sg_query_desc().environment.defaults;
            sg_image_desc color{};color.width=width;color.height=height;color.pixel_format=hdr ? SG_PIXELFORMAT_RGBA16F:defaults.color_format;color.sample_count=1;
            color.usage.color_attachment=samples == 1;color.usage.resolve_attachment=samples > 1;color.usage.copy_src=true;color.label="quality-resolved-color";Color=sg_make_image(color);
            if (samples > 1) {color.sample_count=samples;color.usage={};color.usage.color_attachment=true;color.label="quality-msaa-color";Msaa=sg_make_image(color);}
            sg_image_desc depth{};depth.width=width;depth.height=height;depth.pixel_format=defaults.depth_format;depth.sample_count=samples;
            depth.usage.depth_stencil_attachment=true;depth.label="quality-depth";Depth=sg_make_image(depth);
            Require(sg_query_image_state(Color) == SG_RESOURCESTATE_VALID && sg_query_image_state(Depth) == SG_RESOURCESTATE_VALID && (samples == 1 || sg_query_image_state(Msaa) == SG_RESOURCESTATE_VALID),"Cannot create quality render target images.");
            sg_view_desc view{};view.color_attachment.image=samples > 1 ? Msaa:Color;Attachment=sg_make_view(view);
            view={};view.depth_stencil_attachment.image=Depth;DepthAttachment=sg_make_view(view);
            if (samples > 1) {view={};view.resolve_attachment.image=Color;Resolve=sg_make_view(view);}
            view={};view.texture.image=Color;Texture=sg_make_view(view);
            if (post) {color.sample_count=1;color.usage={};color.usage.color_attachment=true;color.pixel_format=defaults.color_format;PostColor=sg_make_image(color);view={};view.color_attachment.image=PostColor;PostAttachment=sg_make_view(view);view={};view.texture.image=PostColor;PostTexture=sg_make_view(view);Require(sg_query_image_state(PostColor) == SG_RESOURCESTATE_VALID && sg_query_view_state(PostAttachment) == SG_RESOURCESTATE_VALID && sg_query_view_state(PostTexture) == SG_RESOURCESTATE_VALID,"Cannot create post-processing output.");}
            Require(sg_query_view_state(Attachment) == SG_RESOURCESTATE_VALID && sg_query_view_state(DepthAttachment) == SG_RESOURCESTATE_VALID && sg_query_view_state(Texture) == SG_RESOURCESTATE_VALID && (samples == 1 || sg_query_view_state(Resolve) == SG_RESOURCESTATE_VALID),"Cannot create quality render target views.");
        } catch (...) {Destroy();throw;}
    }
    void Destroy() noexcept {
        for (auto view:{Texture,Attachment,Resolve,DepthAttachment,PostTexture,PostAttachment}) {if (view.id) {sg_destroy_view(view);}}
        for (auto image:{Color,Msaa,Depth,PostColor}) {if (image.id) {sg_destroy_image(image);}}
        Color=Msaa=Depth=PostColor={};Texture=Attachment=Resolve=DepthAttachment=PostTexture=PostAttachment={};
    }
    ~Targets() {Destroy();}
};
struct RenderSurface::ShadowTargets {
    std::uint64_t Signature=0;bool Valid=false;
    std::array<float,3> Direction{};
    Mat4 ViewProjection=Mat4::Identity();
    Vec3 Extent{1,1,1};
    sg_image Color{},Depth{};sg_view ColorView{},DepthView{},Texture{};sg_sampler Sampler{};
    explicit ShadowTargets(int size) {
        try {sg_image_desc d{};d.width=d.height=size;d.sample_count=1;d.pixel_format=SG_PIXELFORMAT_R32F;d.usage.color_attachment=true;Color=sg_make_image(d);d.pixel_format=SG_PIXELFORMAT_DEPTH;d.usage={};d.usage.depth_stencil_attachment=true;Depth=sg_make_image(d);
            sg_view_desc v{};v.color_attachment.image=Color;ColorView=sg_make_view(v);v={};v.depth_stencil_attachment.image=Depth;DepthView=sg_make_view(v);v={};v.texture.image=Color;Texture=sg_make_view(v);sg_sampler_desc s{};s.min_filter=s.mag_filter=SG_FILTER_NEAREST;s.wrap_u=s.wrap_v=SG_WRAP_CLAMP_TO_EDGE;Sampler=sg_make_sampler(s);
            Require(sg_query_image_state(Color) == SG_RESOURCESTATE_VALID && sg_query_image_state(Depth) == SG_RESOURCESTATE_VALID && sg_query_view_state(ColorView) == SG_RESOURCESTATE_VALID && sg_query_view_state(DepthView) == SG_RESOURCESTATE_VALID && sg_query_view_state(Texture) == SG_RESOURCESTATE_VALID && sg_query_sampler_state(Sampler) == SG_RESOURCESTATE_VALID,"Cannot create directional shadow resources.");
        }catch (...) {Destroy();throw;}
    }
    void Destroy() noexcept {for (auto v:{ColorView,DepthView,Texture}) {if (v.id) {sg_destroy_view(v);}}for (auto i:{Color,Depth}) {if (i.id) {sg_destroy_image(i);}}if (Sampler.id) {sg_destroy_sampler(Sampler);}ColorView=DepthView=Texture={};Color=Depth={};Sampler={};}
    ~ShadowTargets() {Destroy();}
};
struct RenderSurface::Presenter {
    sg_shader Shader{};sg_pipeline Pipeline{},ColorOnlyPipeline{};sg_sampler Sampler{};
    sg_shader PostShader{};sg_pipeline PostPipeline{};
    Presenter() {
        try {
            Shader=sg_make_shader(present_shader_desc(sg_query_backend()));Require(sg_query_shader_state(Shader) == SG_RESOURCESTATE_VALID,"Cannot create presentation shader.");
            sg_pipeline_desc pipeline{};pipeline.shader=Shader;pipeline.sample_count=1;pipeline.label="quality-present";Pipeline=sg_make_pipeline(pipeline);
            pipeline.depth.pixel_format=SG_PIXELFORMAT_NONE;pipeline.label="quality-present-color-only";ColorOnlyPipeline=sg_make_pipeline(pipeline);
            sg_sampler_desc sampler{};sampler.min_filter=sampler.mag_filter=SG_FILTER_LINEAR;sampler.wrap_u=sampler.wrap_v=SG_WRAP_CLAMP_TO_EDGE;Sampler=sg_make_sampler(sampler);
            PostShader=sg_make_shader(post_shader_desc(sg_query_backend()));pipeline.shader=PostShader;pipeline.depth.pixel_format=SG_PIXELFORMAT_NONE;PostPipeline=sg_make_pipeline(pipeline);
            Require(sg_query_shader_state(PostShader) == SG_RESOURCESTATE_VALID && sg_query_pipeline_state(PostPipeline) == SG_RESOURCESTATE_VALID,"Cannot create post-processing pipeline.");
            Require(sg_query_pipeline_state(Pipeline) == SG_RESOURCESTATE_VALID && sg_query_pipeline_state(ColorOnlyPipeline) == SG_RESOURCESTATE_VALID && sg_query_sampler_state(Sampler) == SG_RESOURCESTATE_VALID,"Cannot create quality presentation resources.");
        } catch (...) {Destroy();throw;}
    }
    void Destroy() noexcept {if (PostPipeline.id) {sg_destroy_pipeline(PostPipeline);}if (PostShader.id) {sg_destroy_shader(PostShader);}if (Pipeline.id) {sg_destroy_pipeline(Pipeline);}if (ColorOnlyPipeline.id) {sg_destroy_pipeline(ColorOnlyPipeline);}if (Shader.id) {sg_destroy_shader(Shader);}if (Sampler.id) {sg_destroy_sampler(Sampler);}Pipeline=ColorOnlyPipeline=PostPipeline={};Shader=PostShader={};Sampler={};}
    ~Presenter() {Destroy();}
};
struct RenderSurface::Panorama {
    std::shared_ptr<const ImageAsset> Source;
    int Samples, TextureLimit;
    bool Hdr;
    sg_shader Shader{};
    sg_pipeline Pipeline{};
    sg_image Image{};
    sg_view View{};
    sg_sampler Sampler{};
    std::uint64_t Bytes = 0;

    Panorama(const EnvironmentPanorama& panorama, const RenderSettings& settings)
        : Source(panorama.Image), Samples(settings.MsaaSamples), TextureLimit(settings.MaxTextureSize), Hdr(settings.PostProcessing) {
        try {
            const auto packed = PackTexture(*Source, TextureLimit, true, false, false);
            sg_image_desc image{};
            image.width = packed.Width;
            image.height = packed.Height;
            image.pixel_format = SG_PIXELFORMAT_SRGB8A8;
            Bytes = static_cast<std::uint64_t>(packed.Width) * packed.Height * 4;
            image.data = {packed.Pixels.data(), static_cast<std::size_t>(Bytes)};
            image.label = "environment-panorama";
            Image = sg_make_image(image);
            RequireGpuResource(sg_query_image_state(Image), Image.id, ImagePool, "panorama texture");
            sg_view_desc view{};
            view.texture.image = Image;
            View = sg_make_view(view);
            RequireGpuResource(sg_query_view_state(View), View.id, ViewPool, "panorama texture view");
            sg_sampler_desc sampler{};
            sampler.min_filter = sampler.mag_filter = SG_FILTER_LINEAR;
            sampler.wrap_u = SG_WRAP_REPEAT;
            sampler.wrap_v = SG_WRAP_CLAMP_TO_EDGE;
            Sampler = sg_make_sampler(sampler);
            RequireGpuResource(sg_query_sampler_state(Sampler), Sampler.id, SamplerPool, "panorama sampler");
            Shader = sg_make_shader(panorama_shader_desc(sg_query_backend()));
            RequireGpuResource(sg_query_shader_state(Shader), Shader.id, ShaderPool, "panorama shader");
            sg_pipeline_desc pipeline{};
            pipeline.shader = Shader;
            pipeline.sample_count = Samples;
            pipeline.colors[0].pixel_format = Hdr ? SG_PIXELFORMAT_RGBA16F : sg_query_desc().environment.defaults.color_format;
            pipeline.depth.compare = SG_COMPAREFUNC_ALWAYS;
            pipeline.label = "environment-panorama";
            Pipeline = sg_make_pipeline(pipeline);
            RequireGpuResource(sg_query_pipeline_state(Pipeline), Pipeline.id, PipelinePool, "panorama pipeline");
        } catch (...) { Destroy(); throw; }
    }

    ~Panorama() { Destroy(); }
    void Destroy() noexcept {
        if (Pipeline.id) { sg_destroy_pipeline(Pipeline); }
        if (Shader.id) { sg_destroy_shader(Shader); }
        if (Sampler.id) { sg_destroy_sampler(Sampler); }
        if (View.id) { sg_destroy_view(View); }
        if (Image.id) { sg_destroy_image(Image); }
    }
    bool Matches(const EnvironmentPanorama& panorama, const RenderSettings& settings) const noexcept {
        return Source == panorama.Image && Samples == settings.MsaaSamples && Hdr == settings.PostProcessing &&
            TextureLimit == settings.MaxTextureSize;
    }
    void Draw(const EnvironmentPanorama& panorama, const Camera& camera, float aspect) const {
        const auto view = Mat4::LookAt(camera.Position, camera.Target, camera.Up).Elements;
        const auto y = std::tan(camera.VerticalFovRadians * .5f);
        const auto x = y * aspect;
        panorama_params_t params{};
        params.camera_right = {view[0] * x, view[4] * x, view[8] * x, 0};
        params.camera_up = {view[1] * y, view[5] * y, view[9] * y, 0};
        params.camera_forward = {-view[2], -view[6], -view[10], 0};
        params.panorama_options = {panorama.RotationRadians / (2 * std::numbers::pi_v<float>), panorama.Intensity, 0, 0};
        sg_bindings bindings{};
        bindings.views[VIEW_panorama_texture] = View;
        bindings.samplers[SMP_panorama_sampler] = Sampler;
        sg_apply_pipeline(Pipeline);
        sg_apply_bindings(bindings);
        sg_apply_uniforms(UB_panorama_params, SG_RANGE(params));
        sg_draw(0, 3, 1);
    }
};
struct RenderSurface::Atmosphere {
    int Samples;
    bool Hdr;
    sg_shader Shader{};
    sg_pipeline Pipeline{};

    explicit Atmosphere(const RenderSettings& settings) : Samples(settings.MsaaSamples), Hdr(settings.PostProcessing) {
        try {
            Shader = sg_make_shader(atmosphere_shader_desc(sg_query_backend()));
            RequireGpuResource(sg_query_shader_state(Shader), Shader.id, ShaderPool, "atmosphere shader");
            sg_pipeline_desc pipeline{};
            pipeline.shader = Shader;
            pipeline.sample_count = Samples;
            pipeline.colors[0].pixel_format = Hdr ? SG_PIXELFORMAT_RGBA16F : sg_query_desc().environment.defaults.color_format;
            // Only shade uncovered samples, including partial MSAA silhouettes.
            pipeline.depth.compare = SG_COMPAREFUNC_EQUAL;
            pipeline.label = "atmosphere-sky";
            Pipeline = sg_make_pipeline(pipeline);
            RequireGpuResource(sg_query_pipeline_state(Pipeline), Pipeline.id, PipelinePool, "atmosphere pipeline");
        } catch (...) { Destroy(); throw; }
    }
    ~Atmosphere() { Destroy(); }
    void Destroy() noexcept {
        if (Pipeline.id) { sg_destroy_pipeline(Pipeline); }
        if (Shader.id) { sg_destroy_shader(Shader); }
    }
    bool Matches(const RenderSettings& settings) const noexcept {
        return Samples == settings.MsaaSamples && Hdr == settings.PostProcessing;
    }
    atmosphere_params_t Parameters(const AtmosphereSky& sky, Vec3 sunlight, const Camera& camera,
                                   float aspect, int height, const RenderSettings& settings, bool reflection) const {
        const float y = std::tan(camera.VerticalFovRadians*.5f), x = y*aspect;
        const auto direction = [](Vec3 d, float sign, float w) -> ShaderVec4 {
            const double length = std::hypot(double(d.X),double(d.Y),double(d.Z));
            if (!std::isfinite(length) || length == 0) { throw std::invalid_argument("Invalid sky light direction."); }
            return {float(d.X*sign/length),float(d.Y*sign/length),float(d.Z*sign/length),w};
        };
        const auto& c = sky.Clouds;
        const float levels[]{20, 36, 56};
        atmosphere_params_t params{};
        if (!reflection) {
            const auto view = Mat4::LookAt(camera.Position, camera.Target, camera.Up).Elements;
            params.camera_right = {view[0]*x, view[4]*x, view[8]*x, 0};
            params.camera_up = {view[1]*y, view[5]*y, view[9]*y, 0};
            params.camera_forward = {-view[2], -view[6], -view[10], 0};
        }
        params.sun_direction = direction(sunlight, -1, sky.SunVisible ? 1.f : 0.f);
        params.moon_direction = direction(sky.MoonDirection, 1, sky.MoonAngularDiameterDegrees*std::numbers::pi_v<float>/360);
        params.sky_options = {std::clamp((camera.Position.Y-sky.GroundLevelMeters)*.001f, .001f, 79.9f),
            sky.Haze, sky.Exposure, Hdr ? 1.f : 0.f};
        params.celestials = {sky.MoonVisible ? 1.f : 0.f, sky.MoonPhase, sky.StarsIntensity,
            (reflection ? std::numbers::pi_v<float> : 2*y)/std::max(1,height)};
        params.cloud_layer = {c.Coverage,c.Density,c.BaseHeightMeters*.001f,c.ThicknessMeters*.001f};
        params.cloud_field = {(camera.Position.X-c.WindMetersPerSecond[0]*c.TimeSeconds)*.001f,
            (camera.Position.Z-c.WindMetersPerSecond[1]*c.TimeSeconds)*.001f, c.ScaleMeters*.001f,
            reflection ? 24.f : levels[static_cast<int>(settings.Textures)]};
        params.sky_pass.X = UsesSkyboxClouds(c,settings) ? 1.f : 0.f;
        return params;
    }
    static void Draw(sg_pipeline pipeline, const atmosphere_params_t& params) {
        sg_apply_pipeline(pipeline);
        sg_apply_uniforms(UB_atmosphere_params, SG_RANGE(params));
        sg_draw(0, 3, 1);
    }
};
struct RenderSurface::SkyReflection {
    int Width, Levels;
    bool Hdr;
    sg_image Image{}, Scratch{};
    sg_view Texture{};
    std::vector<sg_view> Attachments;
    sg_sampler Sampler{};
    sg_shader FilterShader{};
    sg_pipeline Pipeline{}, Filter{};
    std::optional<atmosphere_params_t> Previous;

    SkyReflection(const Atmosphere& atmosphere, int width, bool hdr)
        : Width(width), Levels(std::bit_width(static_cast<unsigned>(width))-1), Hdr(hdr), Attachments(Levels) {
        try {
            const auto format = Hdr ? SG_PIXELFORMAT_RGBA16F : SG_PIXELFORMAT_RGBA8;
            sg_image_desc image{};
            image.width = Width;
            image.height = Width/2;
            image.pixel_format = format;
            image.num_mipmaps = Levels;
            image.usage.copy_dst = true;
            image.label = "live-sky-radiance";
            Image = sg_make_image(image);
            RequireGpuResource(sg_query_image_state(Image),Image.id,ImagePool,"live sky texture");
            sg_view_desc view{};
            view.texture.image = Image;
            Texture = sg_make_view(view);
            RequireGpuResource(sg_query_view_state(Texture),Texture.id,ViewPool,"live sky texture view");
            image.usage = {};
            image.usage.color_attachment = true;
            image.usage.copy_src = true;
            image.label = "live-sky-filter-targets";
            Scratch = sg_make_image(image);
            RequireGpuResource(sg_query_image_state(Scratch),Scratch.id,ImagePool,"sky filter scratch texture");
            for (int mip=0; mip<Levels; ++mip) {
                view = {};
                view.color_attachment.image = Scratch;
                view.color_attachment.mip_level = mip;
                auto& attachment = Attachments[mip];
                attachment = sg_make_view(view);
                RequireGpuResource(sg_query_view_state(attachment),attachment.id,ViewPool,"sky filter attachment");
            }
            sg_sampler_desc sampler{};
            sampler.min_filter = sampler.mag_filter = SG_FILTER_LINEAR;
            sampler.mipmap_filter = SG_FILTER_LINEAR;
            sampler.wrap_u = SG_WRAP_REPEAT;
            sampler.wrap_v = SG_WRAP_CLAMP_TO_EDGE;
            Sampler = sg_make_sampler(sampler);
            RequireGpuResource(sg_query_sampler_state(Sampler),Sampler.id,SamplerPool,"live sky sampler");
            sg_pipeline_desc pipeline{};
            pipeline.shader = atmosphere.Shader;
            pipeline.colors[0].pixel_format = format;
            pipeline.depth.pixel_format = SG_PIXELFORMAT_NONE;
            pipeline.sample_count = 1;
            pipeline.label = "live-sky-reflection";
            Pipeline = sg_make_pipeline(pipeline);
            RequireGpuResource(sg_query_pipeline_state(Pipeline),Pipeline.id,PipelinePool,"live sky pipeline");
            if (Levels>1) {
                FilterShader = sg_make_shader(sky_filter_shader_desc(sg_query_backend()));
                RequireGpuResource(sg_query_shader_state(FilterShader),FilterShader.id,ShaderPool,"sky filter shader");
                pipeline.shader = FilterShader;
                pipeline.label = "live-sky-filter";
                Filter = sg_make_pipeline(pipeline);
                RequireGpuResource(sg_query_pipeline_state(Filter),Filter.id,PipelinePool,"sky filter pipeline");
            }
        } catch (...) { Destroy(); throw; }
    }
    ~SkyReflection() { Destroy(); }
    void Destroy() noexcept {
        if (Pipeline.id) { sg_destroy_pipeline(Pipeline); }
        if (Filter.id) { sg_destroy_pipeline(Filter); }
        if (FilterShader.id) { sg_destroy_shader(FilterShader); }
        if (Sampler.id) { sg_destroy_sampler(Sampler); }
        if (Texture.id) { sg_destroy_view(Texture); }
        for (auto attachment:Attachments) { if (attachment.id) { sg_destroy_view(attachment); } }
        if (Scratch.id) { sg_destroy_image(Scratch); }
        if (Image.id) { sg_destroy_image(Image); }
    }
    bool Refresh(atmosphere_params_t params) {
        params.sky_pass.Y = Hdr ? 0.f : 1.f/16;
        params.sky_pass.Z = sg_query_backend() == SG_BACKEND_GLES3 ? -1.f : 1.f;
        params.sky_pass.W = 1;
        if (Previous && std::memcmp(&*Previous,&params,sizeof(params)) == 0) { return false; }
        ProfileScope profileSkyReflection(FramePhase::SkyReflection);
        sg_bindings bindings{};
        bindings.views[VIEW_sky_radiance] = Texture;
        bindings.samplers[SMP_sky_radiance_sampler] = Sampler;
        for (int mip=0; mip<Levels; ++mip) {
            sg_pass pass{};
            pass.attachments.colors[0] = Attachments[mip];
            pass.action.colors[0].load_action = SG_LOADACTION_DONTCARE;
            sg_begin_pass(pass);
            if (mip == 0) {
                Atmosphere::Draw(Pipeline,params);
            } else {
                sky_filter_params_t filter{};
                filter.filter_options = {static_cast<float>(mip-1),params.sky_pass.Z,Hdr ? 0.f : 1.f,0};
                sg_apply_pipeline(Filter);
                sg_apply_bindings(bindings);
                sg_apply_uniforms(UB_sky_filter_params,SG_RANGE(filter));
                sg_draw(0,3,1);
            }
            sg_end_pass();
            sg_copy_image_to_image_desc copy{};
            copy.src.image = Scratch;
            copy.src.mip_level = mip;
            copy.dst.image = Image;
            copy.dst.mip_level = mip;
            sg_copy_image_to_image(&copy);
        }
        Previous = params;
        return true;
    }
    std::uint64_t Bytes() const noexcept { return SkyReflectionBytes(Width,Hdr); }
    SkyReflectionSampling Sampling() const noexcept { return {Texture,Sampler,!Hdr,Levels}; }
};
struct RenderSurface::DebugPreview {
    sg_shader Shader{};sg_pipeline Pipeline{};
    explicit DebugPreview(const RenderSettings& settings) {
        Shader=sg_make_shader(debug_preview_shader_desc(sg_query_backend()));sg_pipeline_desc p{};p.shader=Shader;p.sample_count=settings.MsaaSamples;p.colors[0].pixel_format=settings.PostProcessing ? SG_PIXELFORMAT_RGBA16F:sg_query_desc().environment.defaults.color_format;p.depth.compare=SG_COMPAREFUNC_ALWAYS;p.label="debug-shadow-preview";Pipeline=sg_make_pipeline(p);
        if (sg_query_shader_state(Shader) != SG_RESOURCESTATE_VALID || sg_query_pipeline_state(Pipeline) != SG_RESOURCESTATE_VALID) {if (Pipeline.id) {sg_destroy_pipeline(Pipeline);}if (Shader.id) {sg_destroy_shader(Shader);}throw std::runtime_error("Cannot create shadow preview.");}
    }
    ~DebugPreview() {if (Pipeline.id) {sg_destroy_pipeline(Pipeline);}if (Shader.id) {sg_destroy_shader(Shader);}}
};
struct RenderSurface::WaterRenderer {
    int Width,Height,ReflectionWidth,ReflectionHeight;
    Targets Reflection;
    sg_image SourceDepth, Opaque{};
    sg_view OpaqueView{};
    sg_shader Shader{};
    sg_pipeline Pipeline{};
    sg_sampler Nearest{};
    std::unique_ptr<SceneDepthResolve> Depth;
    std::uint64_t Bytes;

    WaterRenderer(int w,int h,const RenderSettings& s,sg_image depth)
        : Width(w),Height(h),ReflectionWidth(WaterReflectionSize(w,h,s.Textures)[0]),
          ReflectionHeight(WaterReflectionSize(w,h,s.Textures)[1]),
          Reflection(ReflectionWidth,ReflectionHeight,s.MsaaSamples,s.PostProcessing,false),
          SourceDepth(depth),Bytes(WaterTargetBytes(s,w,h,CanReduceSceneDepth(s.MsaaSamples))) {
        try {
            const auto defaults=sg_query_desc().environment.defaults;
            const auto format=s.PostProcessing ? SG_PIXELFORMAT_RGBA16F : defaults.color_format;
            sg_image_desc copy{};
            copy.width=w;copy.height=h;copy.pixel_format=format;copy.usage.copy_dst=true;copy.label="water-opaque-color";
            Opaque=sg_make_image(copy);
            RequireGpuResource(sg_query_image_state(Opaque),Opaque.id,ImagePool,"water opaque color");
            sg_view_desc view{};
            view.texture.image=Opaque;
            OpaqueView=sg_make_view(view);
            RequireGpuResource(sg_query_view_state(OpaqueView),OpaqueView.id,ViewPool,"water opaque color view");
            sg_sampler_desc nearest{};
            nearest.min_filter=nearest.mag_filter=SG_FILTER_NEAREST;
            nearest.wrap_u=nearest.wrap_v=SG_WRAP_CLAMP_TO_EDGE;
            Nearest=sg_make_sampler(nearest);
            RequireGpuResource(sg_query_sampler_state(Nearest),Nearest.id,SamplerPool,"water depth sampler");
            if (CanReduceSceneDepth(s.MsaaSamples)) {Depth=std::make_unique<SceneDepthResolve>(w,h,depth);}
            auto shader=*water_shader_desc(sg_query_backend());
            shader.views[VIEW_opaque_depth].texture.sample_type=SG_IMAGESAMPLETYPE_UNFILTERABLE_FLOAT;
            shader.samplers[SMP_water_nearest].sampler_type=SG_SAMPLERTYPE_NONFILTERING;
            Shader=sg_make_shader(shader);
            RequireGpuResource(sg_query_shader_state(Shader),Shader.id,ShaderPool,"water shader");
            sg_pipeline_desc pipe{};
            pipe.shader=Shader;pipe.colors[0].pixel_format=format;pipe.sample_count=s.MsaaSamples;
            pipe.depth.write_enabled=true;pipe.depth.compare=SG_COMPAREFUNC_LESS_EQUAL;
            pipe.label="lake-water";
            Pipeline=sg_make_pipeline(pipe);
            RequireGpuResource(sg_query_pipeline_state(Pipeline),Pipeline.id,PipelinePool,"water pipeline");
        } catch (...) {Destroy();throw;}
    }

    ~WaterRenderer() {Destroy();}
    void Destroy() noexcept {
        if (Pipeline.id) {sg_destroy_pipeline(Pipeline);}
        if (Shader.id) {sg_destroy_shader(Shader);}
        if (Nearest.id) {sg_destroy_sampler(Nearest);}
        if (OpaqueView.id) {sg_destroy_view(OpaqueView);}
        if (Opaque.id) {sg_destroy_image(Opaque);}
    }
    bool Matches(int width,int height,const RenderSettings& settings,sg_image sourceDepth) const noexcept {
        return Width==width && Height==height && SourceDepth.id==sourceDepth.id &&
            WaterReflectionSize(width,height,settings.Textures)==std::array{ReflectionWidth,ReflectionHeight};
    }
    static Camera Mirror(Camera camera,float height) noexcept {
        camera.Position.Y=2*height-camera.Position.Y;
        camera.Target.Y=2*height-camera.Target.Y;
        camera.Up.Y=-camera.Up.Y;
        return camera;
    }
    void CaptureOpaque(sg_image source) const {
        sg_copy_image_to_image_desc copy{};
        copy.src.image=source;copy.dst.image=Opaque;
        sg_copy_image_to_image(&copy);
        if (Depth) {Depth->Draw();}
    }
    void Draw(const WaterSurface& water,const Camera& camera,const Camera& mirrored,float aspect,
              const DirectionalLight& sun,sg_sampler linear,TextureQuality quality) const {
        const auto m=Mat4::LookAt(camera.Position,camera.Target,camera.Up).Elements;
        const auto sunLength=std::hypot(double(sun.Direction.X),double(sun.Direction.Y),double(sun.Direction.Z));
        water_vertex_t vertex{};
        vertex.view_projection=camera.ViewProjection(aspect);
        vertex.center={water.Center.X,water.Center.Y,water.Center.Z,0};
        vertex.half_size={water.HalfSizeMeters[0],water.HalfSizeMeters[1],0,0};
        water_fragment_t fragment{};
        fragment.view_projection_main=vertex.view_projection;
        fragment.view_projection_reflection=mirrored.ViewProjection(aspect);
        fragment.eye={camera.Position.X,camera.Position.Y,camera.Position.Z,0};
        fragment.camera_direction={-m[2],-m[6],-m[10],camera.Projection==CameraProjection::Orthographic ? 1.f : 0.f};
        fragment.depth_options={camera.NearPlane,camera.FarPlane,Depth ? 1.f : 0.f,
            sg_query_backend()==SG_BACKEND_GLES3 ? -1.f : 1.f};
        fragment.optical={water.ClarityMeters,water.RippleStrength,water.TimeSeconds*
            (2*std::numbers::pi_v<float>/1024),quality==TextureQuality::Low ? 1.f : 0.f};
        fragment.shallow={water.ShallowColor.X,water.ShallowColor.Y,water.ShallowColor.Z,0};
        fragment.deep={water.DeepColor.X,water.DeepColor.Y,water.DeepColor.Z,0};
        fragment.sun_dir={float(-sun.Direction.X/sunLength),float(-sun.Direction.Y/sunLength),
            float(-sun.Direction.Z/sunLength),sun.Intensity};
        fragment.sunlight={sun.Color.X,sun.Color.Y,sun.Color.Z,0};
        sg_bindings bindings{};
        bindings.views[VIEW_opaque_color]=OpaqueView;
        bindings.views[VIEW_opaque_depth]=Depth ? Depth->Texture() : OpaqueView;
        bindings.views[VIEW_reflection_color]=Reflection.Texture;
        bindings.samplers[SMP_water_linear]=linear;
        bindings.samplers[SMP_water_nearest]=Depth ? Depth->Sampler() : Nearest;
        sg_apply_pipeline(Pipeline);
        sg_apply_bindings(bindings);
        sg_apply_uniforms(UB_water_vertex,SG_RANGE(vertex));
        sg_apply_uniforms(UB_water_fragment,SG_RANGE(fragment));
        sg_draw(0,6,1);
    }
};
double RenderClockSeconds() noexcept {
    const auto now=std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
#if defined(__EMSCRIPTEN__)
    // Privacy-reduced browser timers may repeat within a render batch. Keep
    // timestamp ordering without inventing measurable frame duration.
    static double previous=0;previous=std::max(now,std::nextafter(previous,std::numeric_limits<double>::infinity()));return previous;
#else
    return now;
#endif
}
RenderSurface::RenderSurface() {
    state_.Requested=MakeDefaultQualityProfile();
    state_.RequestedSettings=ExpandQuality(state_.Requested).Value();
}
RenderSurface::~RenderSurface()=default;
sg_view RenderSurface::SceneTexture() const noexcept {
    if (cinematicPost_ && cinematicPost_->Texture().id) {return cinematicPost_->Texture();}
    return targets_ ? (targets_->PostTexture.id ? targets_->PostTexture:targets_->Texture):sg_view{};
}
sg_view RenderSurface::Texture() const noexcept {return uiRenderer_ ? uiRenderer_->Texture():SceneTexture();}
sg_image RenderSurface::ColorImage() const noexcept {
    if (uiRenderer_) {return uiRenderer_->Image();}
    if (cinematicPost_ && cinematicPost_->Image().id) {return cinematicPost_->Image();}
    return targets_ ? (targets_->PostColor.id ? targets_->PostColor:targets_->Color):sg_image{};
}
void RenderSurface::SetUi(const UiCanvas* canvas,float scale) {
    const auto revision=canvas ? canvas->Revision():0;
    if (ui_!=canvas || uiRevision_!=revision || uiScale_!=scale) {Invalidate();}
    ui_=canvas;uiRevision_=revision;uiScale_=scale;
}
Result<void> RenderSurface::Fail(lv::Error error) {state_.LastError=error;return Result<void>::Failure(std::move(error));}
void RenderSurface::RecordPoolExhaustion(unsigned item) noexcept {
    if (applying_ && !applyingPoolError_[0]) { DescribeFullPool(applyingPoolError_, sizeof(applyingPoolError_), item); }
}
Result<void> RenderSurface::ApplyQuality(const QualityProfile& profile,const Scene& scene,int width,int height) {
    if (!sg_isvalid() || sg_query_pass_state() != SG_PASSSTATE_NONE || applying_) {return Fail({ErrorCode::InvalidState,"Apply quality outside render passes on the graphics thread.","Apply from OnFrame or between frames.",{}});}
    const auto caps=QueryQualityCapabilities();auto resolved=ResolveQuality(profile,caps,std::max(1,width),std::max(1,height));
    if (!resolved) {return Fail(resolved.Error());}
    if (((debug_.View == DebugView::ShadowMap || debug_.View == DebugView::ShadowVisibility) && resolved.Value().Effective->Shadow == ShadowMode::Off) || (debug_.View >= DebugView::ShadowBlockers && debug_.View <= DebugView::ShadowPenumbra && resolved.Value().Effective->Shadow != ShadowMode::Pcss)) {return Fail({ErrorCode::UnsupportedFeature,"The selected shadow diagnostic requires compatible shadow settings.","Select Lit before disabling shadows.",{}});}
    applyingPoolError_[0] = '\0';
    applying_=true;struct Reset {bool& Flag;~Reset(){Flag=false;}}reset{applying_};
    try {
        auto next=std::move(resolved).Value();const auto& settings=*next.Effective;
        scene.ValidateLighting();
        scene.MainCamera.Cinematic.Validate();
        if(settings.Pbr&&!scene.RectLights.empty()&&!caps.RectAreaLighting){return Fail({ErrorCode::UnsupportedFeature,"Rectangle lighting lookup sampling is unavailable.","Disable PBR or use a device with filterable RGBA16F textures.",{}});}
        const auto atlas = settings.Shadow != ShadowMode::Off && settings.Lighting == LightingMode::Advanced ?
            ShadowLayout(scene) : LocalShadowLayout{};
        if (atlas.Faces && !caps.LocalShadowMapping) {return Fail({ErrorCode::UnsupportedFeature,"Local shadow mapping is unavailable.","Disable Point/Spot shadows or use a compatible native device.",{}});}
        if (atlas.Width() > caps.MaxRenderSize || atlas.Height() > caps.MaxRenderSize) {return Fail({ErrorCode::InsufficientResource,"Local shadow atlas exceeds the device extent.","Reduce Scene.LocalShadowResolution or shadowed light count.",{}});}
        const bool dof = debug_.View == DebugView::Lit && UsesDepthOfField(scene.MainCamera, settings.MsaaSamples);
        const bool depthPost = dof || (debug_.View==DebugView::Lit && settings.Ssao);
        const bool cinematic = depthPost || (debug_.View == DebugView::Lit && UsesCinematicPost(scene.MainCamera));
        const bool post=settings.PostProcessing || settings.Fxaa || settings.Ssao;
        const auto extra = cinematic ?
            CinematicTargetBytes(next.RenderWidth, next.RenderHeight, post, dof && !settings.Ssao) : 0;
        const auto waterBytes=scene.GetWaterSurface() && settings.Lighting!=LightingMode::Unlit ?
            WaterTargetBytes(settings,next.RenderWidth,next.RenderHeight,CanReduceSceneDepth(settings.MsaaSamples)) : 0;
        if (width > 0 && height > 0 && RenderTargetBytes(settings,next.RenderWidth,next.RenderHeight)+atlas.Bytes()+extra+waterBytes > caps.RenderTargetBudgetBytes) {
            return Fail({ErrorCode::InsufficientResource,"Render targets exceed the attachment budget.","Reduce the resolution, MSAA, shadow atlas size or cinematic effects.",{}});
        }
        const bool rebuild=!renderer_ || !state_.Effective || settings.MsaaSamples != state_.Effective->MsaaSamples || settings.MaxTextureSize != state_.Effective->MaxTextureSize || settings.Anisotropy != state_.Effective->Anisotropy || settings.PostProcessing != state_.Effective->PostProcessing || settings.Lod != state_.Effective->Lod || settings.Compression != state_.Effective->Compression || settings.Pbr != state_.Effective->Pbr || (settings.Shadow != ShadowMode::Off) != (state_.Effective->Shadow != ShadowMode::Off) || (settings.Lighting == LightingMode::Advanced) != (state_.Effective->Lighting == LightingMode::Advanced);
        const bool maskChanged=state_.Effective&&(settings.MaxTextureSize!=state_.Effective->MaxTextureSize||settings.Anisotropy!=state_.Effective->Anisotropy||settings.Compression!=state_.Effective->Compression);
        std::unique_ptr<Targets> targets;
        std::unique_ptr<CinematicPost> cinematicPost;
        const bool resize=!targets_ || next.RenderWidth != state_.RenderWidth || next.RenderHeight != state_.RenderHeight || !state_.Effective || settings.MsaaSamples != state_.Effective->MsaaSamples || settings.PostProcessing != state_.Effective->PostProcessing || post != bool(targets_->PostColor.id);
        if (resize && width > 0 && height > 0) {
            targets=std::make_unique<Targets>(next.RenderWidth,next.RenderHeight,settings.MsaaSamples,settings.PostProcessing,post);
            if (cinematic) {
                cinematicPost = std::make_unique<CinematicPost>(next.RenderWidth,next.RenderHeight,settings.PostProcessing,post,
                                                                depthPost ? targets->Depth : sg_image{});
            }
        }
        std::unique_ptr<ShadowTargets> shadow;const bool replaceShadow=!shadow_ || !state_.Effective || settings.ShadowResolution != state_.Effective->ShadowResolution || settings.Shadow == ShadowMode::Off || width <= 0 || height <= 0;
        if (replaceShadow && settings.Shadow != ShadowMode::Off && width > 0 && height > 0) {shadow=std::make_unique<ShadowTargets>(settings.ShadowResolution);}
        std::unique_ptr<SceneRenderer> renderer;
        if (rebuild) {
            if (!meshResources_) {meshResources_=CreateMeshResourceCache();}
            renderer=std::make_unique<SceneRenderer>(settings,meshResources_);
            renderer->Prepare(scene);
        }
        const auto& environment = scene.GetEnvironmentPanorama();
        const bool useSky = scene.GetAtmosphereSky().has_value();
        const bool usePanorama = !useSky && environment.Image;
        std::unique_ptr<Atmosphere> atmosphere;
        if (useSky && (!atmosphere_ || !atmosphere_->Matches(settings))) {
            atmosphere = std::make_unique<Atmosphere>(settings);
        }
        std::unique_ptr<Panorama> panorama;
        if (usePanorama && (!panorama_ || !panorama_->Matches(environment, settings))) {
            panorama = std::make_unique<Panorama>(environment, settings);
        }
        std::unique_ptr<Presenter> presenter;if (!presenter_) {presenter=std::make_unique<Presenter>();}
        std::unique_ptr<GraphicsTelemetry> telemetry;if (!telemetry_) {telemetry=std::make_unique<GraphicsTelemetry>();}
        const bool changed=state_.Effective && (state_.Requested != next.Requested || *state_.Effective != settings || next.RenderWidth != state_.RenderWidth || next.RenderHeight != state_.RenderHeight);
        if (changed && frameMonitor_.Snapshot(RenderClockSeconds()).SampleCount) {previousFrames_=frameMonitor_.Snapshot(RenderClockSeconds());previousFrames_->DebugRendering=debug_ != DebugOptions{} || !debugDraw_.Lines().empty();if (telemetry_) {previousFrames_->GpuFrameMs=telemetry_->GpuTime();}previousName_=state_.Requested.Name;}
        if (resize) {water_.reset();cinematicPost_.swap(cinematicPost);targets_.swap(targets);}if (rebuild) {renderer_.swap(renderer);}if (presenter) {presenter_.swap(presenter);}
        if (atmosphere || !useSky) { skyReflection_.reset(); atmosphere_.swap(atmosphere); }
        if (panorama || !usePanorama) { panorama_.swap(panorama); }
        if (rebuild || resize) {debugRenderer_.reset();debugPreview_.reset();}
        if (replaceShadow) {shadow_.swap(shadow);}
        if(maskChanged){if(shadow_){shadow_->Valid=false;}if(localShadow_){localShadow_->Invalidate();}}
        if (telemetry) {telemetry_.swap(telemetry);}if (changed) {frameMonitor_.Reset();telemetry_->ResetGpu();}
        renderer_->SetDrawSettings(settings);next.Applied=bool(targets_);
        if (!targets_) {next.RenderWidth=next.RenderHeight=0;}
        state_=std::move(next);outputWidth_=width;outputHeight_=height;failedWidth_=failedHeight_=-1;scheduler_.Invalidate();return Result<void>::Success();
    } catch (const GpuPoolExhausted& e) {return Fail({ErrorCode::InsufficientResource,e.what(),GpuPoolHint,{}});}
    catch (const std::bad_alloc& e) {return Fail({ErrorCode::InsufficientResource,e.what(),"Reduce quality and retry; previous resources are retained.",{}});}
    catch (const std::invalid_argument& e) {return Fail({ErrorCode::InvalidArgument,e.what(),"Check Scene lighting, material and transform inputs; previous settings/resources are retained.",{}});}
    catch (const std::exception& e) {
        if (applyingPoolError_[0]) { return Fail({ErrorCode::InsufficientResource, applyingPoolError_, GpuPoolHint, {}}); }
        return Fail({ErrorCode::Rendering,e.what(),"Quality application failed; previous settings/resources are retained.",{}});
    }
}
Result<void> RenderSurface::Resize(const Scene& scene,int width,int height) {
    if (width <= 0 || height <= 0) {uiRenderer_.reset();cinematicPost_.reset();water_.reset();targets_.reset();shadow_.reset();localShadow_.reset();skyReflection_.reset();state_.RenderWidth=state_.RenderHeight=0;state_.Applied=false;outputWidth_=width;outputHeight_=height;scheduler_.Invalidate();return Result<void>::Success();}
    if (targets_ && width == outputWidth_ && height == outputHeight_) {return Result<void>::Success();}
    if (width == failedWidth_ && height == failedHeight_ && state_.LastError) {return Result<void>::Failure(*state_.LastError);}
    auto result=ApplyQuality(state_.Requested,scene,width,height);if (!result) {failedWidth_=width;failedHeight_=height;outputWidth_=width;outputHeight_=height;scheduler_.Invalidate();}return result;
}
bool RenderSurface::Due(double now) const {return SecondsUntilDue(now)==0;}
double RenderSurface::SecondsUntilDue(double now) const {return scheduler_.SecondsUntilDue(now,state_.Effective ? state_.Effective->TargetFps:0);}
bool RenderSurface::Render(const Scene& scene,double now,bool force,const std::array<float,4>& clear,bool bypassPacing) {
    ProfileScope profileRender(FramePhase::Render);
    if (!targets_ || !renderer_ || !state_.Effective || (!bypassPacing && !Due(now))) {return false;}
    const auto cpuStart=RenderClockSeconds();
    scene.MainCamera.Cinematic.Validate();
    const bool lit = debug_.View == DebugView::Lit;
    const auto camera = lit ? scene.MainCamera.RenderPose() : scene.MainCamera;
    auto items = [&] {
        ProfileScope profilePrepare(FramePhase::Prepare);
        ProfileScope profileCollect(FramePhase::Collect);
        return scene.CollectRenderItems();
    }();
    ProfileScope profileHash(FramePhase::Hash);
    std::uint64_t signature=0;
    const auto mode=state_.Effective->OnDemand;
    std::uint64_t surfaces=14695981039346656037ull;
    const auto geometry = (shadow_ || mode != OnDemandMode::Off) ?
        SceneGeometrySignature(scene,items,mode != OnDemandMode::Off ? &surfaces : nullptr,
            state_.Effective->Pbr || HasEnvironmentLighting(scene,*state_.Effective)) : 0;
    if (mode != OnDemandMode::Off) {
        signature=SceneRenderSignature(scene,camera,geometry);
        signature^=surfaces;signature*=1099511628211ull;
        for (float value:clear) {signature^=std::bit_cast<std::uint32_t>(value);signature*=1099511628211ull;}
        if (!scheduler_.NeedsRender(mode,signature,dirty_ || force || bypassPacing) && !SceneHasActiveAnimation(scene,items)) {return false;}
    }
    profileHash.End();
    const auto layout=(shadow_&&state_.Effective->Lighting==LightingMode::Advanced) ? ShadowLayout(scene) : LocalShadowLayout{};
    const bool dof = lit && UsesDepthOfField(camera, state_.Effective->MsaaSamples);
    const bool ssao=lit && state_.Effective->Ssao;
    const bool depthPost=dof || ssao;
    const bool cinematic = depthPost || (lit && UsesCinematicPost(camera));
    const bool hdr = state_.Effective->PostProcessing;
    const bool post=targets_->PostAttachment.id!=0;
    const bool fxaa=lit && state_.Effective->Fxaa;
    const auto extra = cinematic ? CinematicTargetBytes(Width(), Height(), post, dof && !ssao) : 0;
    const auto aspect=static_cast<float>(std::max(1,outputWidth_))/std::max(1,outputHeight_);
    const auto& water=scene.GetWaterSurface();
    const auto& settings=*state_.Effective;
    bool drawWater=false;
    if (lit && water && settings.Lighting!=LightingMode::Unlit && camera.Position.Y>water->Center.Y) {
        const auto& p=water->Center;
        const auto& half=water->HalfSizeMeters;
        const Bounds bounds{{p.X-half[0],p.Y-.01f,p.Z-half[1]},{p.X+half[0],p.Y+.01f,p.Z+half[1]}};
        drawWater=IntersectsFrustum(bounds,Mat4::Identity(),camera.ViewProjection(aspect));
    }
    const auto waterBytes=drawWater ? WaterTargetBytes(settings,Width(),Height(),CanReduceSceneDepth(settings.MsaaSamples)) : 0;
    if ((cinematic || layout.Faces) &&
        RenderTargetBytes(settings,Width(),Height()) + layout.Bytes() + extra + waterBytes > state_.Capabilities.RenderTargetBudgetBytes) {
        throw std::length_error("Local shadows or cinematic effects exceed the attachment budget; reduce render or shadow resolution.");
    }
    if (!cinematic) { cinematicPost_.reset(); }
    else if (!cinematicPost_ || cinematicPost_->HasDepthTexture() != depthPost) {
        cinematicPost_ = std::make_unique<CinematicPost>(Width(), Height(), hdr, post, depthPost ? targets_->Depth : sg_image{});
    }
    const bool overlay=debug_.View != DebugView::ShadowMap && (debug_.ShowSkeleton || debug_.ShowBounds || debug_.ShowReferencePose || debug_.View == DebugView::Skeleton || debug_.View == DebugView::BoundingBox || !debugDraw_.Lines().empty());
    if (overlay && !debugRenderer_) {debugRenderer_=std::make_unique<DebugRenderer>(*state_.Effective);}
    if (!overlay) {debugRenderer_.reset();}
    if (debug_.View == DebugView::ShadowMap && !debugPreview_) {debugPreview_=std::make_unique<DebugPreview>(*state_.Effective);}
    telemetry_->BeginGpu(cpuStart,frameMonitor_);
    struct EndGpu {GraphicsTelemetry& Telemetry;~EndGpu() {Telemetry.EndGpu();}} gpuScope{*telemetry_};
    std::optional<Camera> mirrored;
    if (drawWater) {mirrored=WaterRenderer::Mirror(camera,water->Center.Y);}
    renderer_->SetDebugOptions(debug_);renderer_->SetViewport(aspect,state_.RenderHeight);
    {
        ProfileScope profilePrepare(FramePhase::Prepare);
        renderer_->Prepare(scene,std::move(items),camera,mirrored ? &*mirrored : nullptr);
    }
    const auto& environment = scene.GetEnvironmentPanorama();
    const auto& sky = scene.GetAtmosphereSky();
    if (sky && (!atmosphere_ || !atmosphere_->Matches(*state_.Effective))) {
        skyReflection_.reset();
        atmosphere_ = std::make_unique<Atmosphere>(*state_.Effective);
    } else if (!sky) { skyReflection_.reset(); atmosphere_.reset(); }
    if (!sky && environment.Image && (!panorama_ || !panorama_->Matches(environment, *state_.Effective))) {
        panorama_ = std::make_unique<Panorama>(environment, *state_.Effective);
    } else if (sky || !environment.Image) { panorama_.reset(); }
    const bool showBackground = debug_.View == DebugView::Lit || debug_.View == DebugView::Unlit;
    const bool drawAtmosphere = atmosphere_ && showBackground;
    const bool drawPanorama = panorama_ && showBackground;
    bool skyReflectionUpdated = false;
    if (lit && sky && renderer_->NeedsSkyReflection()) {
        const int width = SkyReflectionWidth(settings);
        const bool probeHdr = SkyReflectionHdr(settings,state_.Capabilities);
        const auto bytes = SkyReflectionBytes(width,probeHdr);
        if (RenderTargetBytes(settings,Width(),Height()) + layout.Bytes() + extra + bytes + waterBytes > state_.Capabilities.RenderTargetBudgetBytes) {
            throw std::length_error("The live sky reflection exceeds the attachment budget; reduce quality or sky reflections.");
        }
        if (!skyReflection_ || skyReflection_->Width != width || skyReflection_->Hdr != probeHdr) {
            skyReflection_ = std::make_unique<SkyReflection>(*atmosphere_,width,probeHdr);
        }
        skyReflectionUpdated = skyReflection_->Refresh(atmosphere_->Parameters(*sky,scene.Sun.Direction,camera,1,width/2,settings,true));
    } else {
        skyReflection_.reset();
    }
    auto assets=renderer_->GetStats().ResidentAssetSignature;
    if (panorama_) { HashResourceIdentity(assets, panorama_->Source.get()); }
    if (monitoredAssets_ && *monitoredAssets_ != assets) {frameMonitor_.Reset();telemetry_->ResetGpu();}
    monitoredAssets_=assets;ShadowSampling shadow;
    if (debugRenderer_) {debugRenderer_->Prepare(scene,renderer_->Items(),debug_,debugDraw_);}
    debugLines_=debugRenderer_ ? debugRenderer_->LineCount():0;debugCalls_=debugLines_ ? 1:0;
    renderer_->ResetShadowStatistics();
    if (shadow_) {
        const auto sun=scene.Sun.Direction;
        const std::array direction{sun.X,sun.Y,sun.Z};
        if (!shadow_->Valid||shadow_->Signature!=geometry||shadow_->Direction!=direction) {
            ProfileScope profileShadow(FramePhase::SunShadow);
            shadow_->ViewProjection=renderer_->ShadowViewProjection(scene,&shadow_->Extent);
            sg_pass p{};p.attachments.colors[0]=shadow_->ColorView;p.attachments.depth_stencil=shadow_->DepthView;p.action.colors[0].load_action=SG_LOADACTION_CLEAR;p.action.colors[0].clear_value={1,1,1,1};p.action.depth.load_action=SG_LOADACTION_CLEAR;p.action.depth.clear_value=1;sg_begin_pass(p);
            try {renderer_->DrawShadow(scene,shadow_->ViewProjection);}catch (...) {sg_end_pass();shadow_->Valid=false;throw;}
            sg_end_pass();
            shadow_->Signature=geometry;
            shadow_->Direction=direction;
            shadow_->Valid=true;
        }
        shadow.ViewProjection=shadow_->ViewProjection;
        shadow.Extent=shadow_->Extent;
        shadow.Texture=shadow_->Texture;
        shadow.Sampler=shadow_->Sampler;
        shadow.Settings=*state_.Effective;
    }
    if(layout.Faces) {
        if(!localShadow_||!localShadow_->Matches(layout)){auto next=std::make_unique<LocalShadowAtlas>(layout);localShadow_=std::move(next);}
        const auto before=renderer_->GetStats();shadow.Local=&localShadow_->Update(scene,*renderer_,geometry);const auto after=renderer_->GetStats();renderer_->SetLocalShadowStatistics(after.LastShadowDrawCalls-before.LastShadowDrawCalls,after.LastShadowTriangles-before.LastShadowTriangles);
    }else {localShadow_.reset();}

    const auto skySample=skyReflection_ ? skyReflection_->Sampling() : SkyReflectionSampling{};
    const auto drawBackground=[&](const Camera& view,int height) {
        if (drawAtmosphere) {
            Atmosphere::Draw(atmosphere_->Pipeline,atmosphere_->Parameters(*sky,scene.Sun.Direction,view,aspect,height,settings,false));
        } else if (drawPanorama) {
            panorama_->Draw(environment,view,aspect);
        }
    };
    lastWaterReflectionDraws_=lastWaterReflectionTriangles_=0;
    if (drawWater) {
        if (RenderTargetBytes(settings,Width(),Height())+layout.Bytes()+extra+waterBytes+
            (skyReflection_ ? skyReflection_->Bytes() : 0)>state_.Capabilities.RenderTargetBudgetBytes) {
            throw std::length_error("Water exceeds the attachment budget; reduce render resolution or quality.");
        }
        if (!water_ || !water_->Matches(Width(),Height(),settings,targets_->Depth)) {
            water_=std::make_unique<WaterRenderer>(Width(),Height(),settings,targets_->Depth);
        }
        const auto& reflection=water_->Reflection;
        ProfileScope profileReflection(FramePhase::Reflection);
        sg_pass pass{};
        pass.attachments.colors[0]=reflection.Attachment;
        pass.attachments.resolves[0]=reflection.Resolve;
        pass.attachments.depth_stencil=reflection.DepthAttachment;
        pass.action.colors[0].clear_value={clear[0],clear[1],clear[2],clear[3]};
        pass.action.depth.clear_value=1;
        if (reflection.Resolve.id) {pass.action.colors[0].store_action=SG_STOREACTION_DONTCARE;}
        sg_begin_pass(pass);
        try {
            if (drawPanorama) drawBackground(*mirrored,water_->ReflectionHeight);
            // Keep a narrow shore margin in the capture so filtering across its
            // clipped edge doesn't pull bright sky into the waterline.
            renderer_->Draw(scene,*mirrored,aspect,shadow,skySample,SceneColorPhase::Reflection,water->Center.Y-.09f,
                [&] {if (drawAtmosphere) drawBackground(*mirrored,water_->ReflectionHeight);});
        } catch (...) {sg_end_pass();throw;}
        sg_end_pass();
        const auto reflected=renderer_->GetStats();
        lastWaterReflectionDraws_=reflected.LastDrawCalls+(drawAtmosphere || drawPanorama ? 1 : 0);
        lastWaterReflectionTriangles_=reflected.LastTriangles+(drawAtmosphere || drawPanorama ? 1 : 0);
    } else {water_.reset();}

    sg_pass pass{};pass.attachments.colors[0]=targets_->Attachment;pass.attachments.resolves[0]=targets_->Resolve;pass.attachments.depth_stencil=targets_->DepthAttachment;
    pass.action.colors[0].load_action=SG_LOADACTION_CLEAR;pass.action.colors[0].clear_value={clear[0],clear[1],clear[2],clear[3]};pass.action.depth.load_action=SG_LOADACTION_CLEAR;pass.action.depth.clear_value=1;
    // Post, UI and presentation only read the resolved single-sample image.
    if (drawWater) {pass.action.colors[0].store_action=SG_STOREACTION_STORE;}
    else if (targets_->Resolve.id) {pass.action.colors[0].store_action=SG_STOREACTION_DONTCARE;}
    if (depthPost || drawWater) { pass.action.depth.store_action=SG_STOREACTION_STORE; }
    sg_begin_pass(pass);try {
        if (debug_.View == DebugView::ShadowMap) {sg_bindings b{};b.views[VIEW_debug_texture]=shadow_->Texture;b.samplers[SMP_debug_sampler]=shadow_->Sampler;sg_apply_pipeline(debugPreview_->Pipeline);sg_apply_bindings(b);sg_draw(0,3,1);}
        else {
            const auto background=[&] {
                ProfileScope profileSky(FramePhase::Sky);
                drawBackground(camera,state_.RenderHeight);
            };
            if (drawPanorama) background();
            renderer_->Draw(scene,camera,aspect,shadow,skySample,drawWater ? SceneColorPhase::Opaque : SceneColorPhase::All,
                0,[&] {if (drawAtmosphere) background();});
            if (!drawWater && debugRenderer_) {debugRenderer_->Draw(camera.ViewProjection(aspect),debug_.DepthTest);}
        }
    }catch (...) {sg_end_pass();throw;}sg_end_pass();
    if (drawWater) {
        ProfileScope profileWater(FramePhase::Water);
        water_->CaptureOpaque(targets_->Color);
        pass.action.colors[0].load_action=SG_LOADACTION_LOAD;
        if (targets_->Resolve.id) {pass.action.colors[0].store_action=SG_STOREACTION_DONTCARE;}
        pass.action.depth.load_action=SG_LOADACTION_LOAD;
        sg_begin_pass(pass);
        try {
            water_->Draw(*water,camera,*mirrored,aspect,scene.Sun,presenter_->Sampler,settings.Textures);
            profileWater.End();
            renderer_->Draw(scene,camera,aspect,shadow,skySample,SceneColorPhase::Transparent);
            if (debugRenderer_) {debugRenderer_->Draw(camera.ViewProjection(aspect),debug_.DepthTest);}
        } catch (...) {sg_end_pass();throw;}
        sg_end_pass();
    }
    if (cinematicPost_) {
        ProfileScope profilePost(FramePhase::Post);
        cinematicPost_->Draw(camera,aspect,targets_->Texture,presenter_->Sampler,targets_->PostAttachment,fxaa,dof,ssao);
    }
    else if (post) {
        ProfileScope profilePost(FramePhase::Post);
        sg_pass output{};
        output.attachments.colors[0]=targets_->PostAttachment;
        output.action.colors[0].load_action=SG_LOADACTION_DONTCARE;
        sg_bindings bindings{};
        bindings.views[VIEW_rendered_texture]=targets_->Texture;
        bindings.samplers[SMP_rendered_sampler]=presenter_->Sampler;
        post_params_t params{};
        params.post_options={1.f/Width(),1.f/Height(),lit && hdr ? 1.f:0.f,fxaa ? 1.f:0.f};
        sg_begin_pass(output);
        sg_apply_pipeline(presenter_->PostPipeline);
        sg_apply_bindings(bindings);
        sg_apply_uniforms(UB_post_params,SG_RANGE(params));
        sg_draw(0,3,1);
        sg_end_pass();
    }
    UiFrameDebugInfo uiDiagnostics;
    if (ui_ && !ui_->Empty()) {
        if (!uiRenderer_) {uiRenderer_=std::make_unique<UiRenderer>();}
        uiDiagnostics = uiRenderer_->Composite(*ui_,SceneTexture(),
            outputWidth_,outputHeight_,uiScale_);
    } else { uiRenderer_.reset(); }
    const auto cpuEnd=RenderClockSeconds();const auto stats=renderer_->GetStats();
    const auto extraDraws = (drawAtmosphere || drawPanorama ? 1u : 0u) +
        (skyReflectionUpdated ? static_cast<unsigned>(skyReflection_->Levels) : 0u) +
        (post || cinematic ? 1u : 0u) + (depthPost ? 1u : 0u) + (uiRenderer_ ? 1u : 0u) + (drawWater && water_->Depth ? 1u : 0u);
    frameMonitor_.Record(cpuEnd,(cpuEnd-cpuStart)*1000,(debug_.View == DebugView::ShadowMap ? 1:stats.LastDrawCalls+debugCalls_)+
        stats.LastShadowDrawCalls+extraDraws+lastWaterReflectionDraws_+(drawWater ? 1 : 0),
        (debug_.View == DebugView::ShadowMap ? 1:stats.LastTriangles)+stats.LastShadowTriangles+
        extraDraws+lastWaterReflectionTriangles_+(drawWater ? 2 : 0));
    const auto particleDiagnostics = renderer_->ParticleDiagnostics();
    lastParticleDiagnostics_.assign(particleDiagnostics.begin(), particleDiagnostics.end());
    lastInstancingDiagnostics_ = renderer_->InstancingDiagnostics();
    lastUiDiagnostics_ = uiDiagnostics;
    lastPanoramaDrawn_ = drawPanorama;
    lastAtmosphereDrawn_ = drawAtmosphere;
    lastSkyboxDrawn_ = drawAtmosphere && UsesSkyboxClouds(sky->Clouds,*state_.Effective);
    lastSkyReflectionUpdated_ = skyReflectionUpdated;
    FrameProfile::Rendered(assets);
    scheduler_.Submitted(now,signature);dirty_=false;++frames_;return true;
}
void RenderSurface::Present(bool hasDepth) const {
    if (!targets_ || !presenter_) {return;}sg_bindings bindings{};bindings.views[VIEW_rendered_texture]=Texture();bindings.samplers[SMP_rendered_sampler]=presenter_->Sampler;
    sg_apply_pipeline(hasDepth ? presenter_->Pipeline:presenter_->ColorOnlyPipeline);sg_apply_bindings(bindings);sg_draw(0,3,1);
}
TelemetrySnapshot RenderSurface::Telemetry(double now) {
    TelemetrySnapshot result;result.CapturedAtSeconds=now;result.Live=sg_isvalid();result.Quality=state_;
    if (telemetry_) {result.Hardware=telemetry_->Hardware();result.System=telemetry_->Sample(now,frameMonitor_);}
    result.Frames=frameMonitor_.Snapshot(now);
    result.Frames.DebugRendering=debug_ != DebugOptions{} || !debugDraw_.Lines().empty();
    if (telemetry_) {result.Frames.GpuFrameMs=telemetry_->GpuTime();if (!result.Frames.GpuSampleCount) {result.Frames.AverageGpuMs=result.Frames.P95GpuMs=result.Frames.GpuFrameMs;}}
    const auto stats=Stats();result.ResidentAssetSignature=stats.ResidentAssetSignature;result.Resident.TextureBytes=stats.LogicalTextureBytes;result.Resident.BufferBytes=stats.LogicalBufferBytes;
    result.Optimization=stats.Optimization;
    if (panorama_) {
        result.Resident.TextureBytes += panorama_->Bytes;
        HashResourceIdentity(result.ResidentAssetSignature, panorama_->Source.get());
    }
    if (targets_ && state_.Effective) {result.Resident.RenderTargetBytes=RenderTargetBytes(*state_.Effective,state_.RenderWidth,state_.RenderHeight);}
    if (skyReflection_) {result.Resident.RenderTargetBytes+=skyReflection_->Bytes();}
    if (water_) {result.Resident.RenderTargetBytes+=water_->Bytes;}
    if (cinematicPost_) {result.Resident.RenderTargetBytes+=CinematicTargetBytes(Width(),Height(),targets_->PostColor.id!=0,cinematicPost_->HasDepthTexture() && !state_.Effective->Ssao);}
    if (uiRenderer_) {result.Resident.RenderTargetBytes+=uiRenderer_->PixelBytes();result.Resident.TextureBytes+=uiRenderer_->PixelBytes();result.Resident.BufferBytes+=uiRenderer_->UploadBytes();}
    if(localShadow_) {result.Resident.RenderTargetBytes+=localShadow_->Bytes();}
    result.Resident.TotalBytes=result.Resident.TextureBytes+result.Resident.BufferBytes+result.Resident.RenderTargetBytes;
    result.PreviousQualityFrames=previousFrames_;result.PreviousQualityName=previousName_;return result;
}
void RenderSurface::Clear() noexcept {uiRenderer_.reset();ui_=nullptr;uiRevision_=0;lastUiDiagnostics_={};lastParticleDiagnostics_.clear();lastInstancingDiagnostics_.clear();lastPanoramaDrawn_=false;lastAtmosphereDrawn_=lastSkyboxDrawn_=lastSkyReflectionUpdated_=false;panorama_.reset();skyReflection_.reset();atmosphere_.reset();debugRenderer_.reset();debugPreview_.reset();debugDraw_.Clear();debug_={};debugLines_=debugCalls_=0;cinematicPost_.reset();water_.reset();lastWaterReflectionDraws_=lastWaterReflectionTriangles_=0;targets_.reset();shadow_.reset();localShadow_.reset();renderer_.reset();meshResources_.reset();presenter_.reset();telemetry_.reset();frameMonitor_.Reset();monitoredAssets_.reset();previousFrames_.reset();previousName_.clear();state_.Effective.reset();state_.Applied=false;state_.RenderWidth=state_.RenderHeight=0;scheduler_.Invalidate();}

Result<void> RenderSurface::SetDebugOptions(const DebugOptions& options) {
    if (!sg_isvalid() || sg_query_pass_state() != SG_PASSSTATE_NONE) {return Result<void>::Failure({ErrorCode::InvalidState,"Change debug options outside passes on the graphics thread.","Use OnFrame or between renders.",{}});}
    try {ValidateDebugOptions(options);}catch (const std::exception& e) {return Result<void>::Failure({ErrorCode::InvalidArgument,e.what(),"Select a valid view and palette index.",{}});}
    if (((options.View == DebugView::ShadowMap || options.View == DebugView::ShadowVisibility) && (!state_.Effective || state_.Effective->Shadow == ShadowMode::Off)) || (options.View >= DebugView::ShadowBlockers && options.View <= DebugView::ShadowPenumbra && (!state_.Effective || state_.Effective->Shadow != ShadowMode::Pcss))) {return Result<void>::Failure({ErrorCode::UnsupportedFeature,"The selected shadow diagnostic requires compatible shadow settings.","Apply a profile with supported shadows first.",{}});}
    if (debug_ != options) {debug_=options;frameMonitor_.Reset();if (telemetry_) {telemetry_->ResetGpu();}Invalidate();}return Result<void>::Success();
}
Result<void> RenderSurface::SetDebugDraw(const DebugDraw& commands) {
    if (!sg_isvalid() || sg_query_pass_state() != SG_PASSSTATE_NONE) {return Result<void>::Failure({ErrorCode::InvalidState,"Change debug commands outside passes.","Submit before rendering.",{}});}
    // A moving gizmo resubmits its lines every frame. Keep that workload in
    // one window, but separate different line counts and normal scene timing.
    const bool changed = debugDraw_.Lines().size() != commands.Lines().size();
    try {debugDraw_=commands;}
    catch (const std::bad_alloc& e) {return Result<void>::Failure({ErrorCode::InsufficientResource,e.what(),"Reduce debug line count.",{}});}
    if (changed) {
        frameMonitor_.Reset();
        if (telemetry_) telemetry_->ResetGpu();
    }
    Invalidate();
    return Result<void>::Success();
}
sg_view RenderSurface::InspectionTexture(int target) const noexcept {return target == 2 ? (shadow_ ? shadow_->Texture:sg_view{}):target == 1 ? (targets_ ? targets_->Texture:sg_view{}):Texture();}
sg_sampler RenderSurface::InspectionSampler(int target) const noexcept {return target == 2 ? (shadow_ ? shadow_->Sampler:sg_sampler{}):(presenter_ ? presenter_->Sampler:sg_sampler{});}
RenderDebugInfo RenderSurface::Inspect() const {
    RenderDebugInfo r;r.Live=sg_isvalid();r.Options=debug_;r.RenderedFrames=frames_;r.LineCount=debugLines_+(debug_.View == DebugView::Wireframe ? Stats().LastWireLines:0);r.LineDrawCalls=debugCalls_;
    if (!r.Live) {return r;}const auto stats=Stats();r.Optimization=stats.Optimization;
    r.ParticleEmitters = lastParticleDiagnostics_;
    r.Ui = lastUiDiagnostics_;
    r.Instancing = lastInstancingDiagnostics_;
    r.GpuPools = QueryGpuPools();
    if (atmosphere_) {
        if (lastAtmosphereDrawn_) { r.Passes.push_back({"Environment", "atmosphere",
            lastSkyboxDrawn_ ? "Spherical atmosphere and skybox clouds" : "Spherical atmosphere and volumetric clouds", 1, 1}); }
        InspectShader(r.Resources, atmosphere_->Shader, "atmosphere");
        InspectPipeline(r.Resources, atmosphere_->Pipeline, "Spherical atmosphere");
    }
    if (skyReflection_) {
        const auto draws = lastSkyReflectionUpdated_ ? static_cast<unsigned>(skyReflection_->Levels) : 0u;
        r.Passes.push_back({"Sky reflection", "atmosphere / sky_filter", "Live equirectangular sky radiance",draws,draws});
        InspectImage(r.Resources,skyReflection_->Image,"Live sky radiance");
        InspectImage(r.Resources,skyReflection_->Scratch,"Sky reflection filter targets",true);
        InspectPipeline(r.Resources,skyReflection_->Pipeline,"Live sky reflection");
    }
    if (panorama_) {
        if (lastPanoramaDrawn_) { r.Passes.push_back({"Environment", "panorama", "Equirectangular panorama", 1, 1}); }
        InspectImage(r.Resources, panorama_->Image, "Environment panorama");
        InspectShader(r.Resources, panorama_->Shader, "panorama");
        InspectPipeline(r.Resources, panorama_->Pipeline, "Environment panorama");
    }
    if (water_) {
        r.Passes.push_back({"Water reflection","mesh","Mirrored scene above the water plane",
            lastWaterReflectionDraws_,lastWaterReflectionTriangles_});
        r.Passes.push_back({"Water surface","water","Planar reflection, refraction and absorption",1,2});
        InspectImage(r.Resources,water_->Reflection.Color,"Water reflection color",true);
        InspectImage(r.Resources,water_->Opaque,"Water opaque color copy",true);
        if (water_->Depth) {InspectImage(r.Resources,water_->Depth->Image(),"Water opaque depth",true);}
    }
    if (shadow_) {r.Passes.push_back({"Sun shadow","shadow_mesh / shadow_skin","R32F + depth, masked triangles",stats.LastShadowDrawCalls-stats.LastLocalShadowDrawCalls,stats.LastShadowTriangles-stats.LastLocalShadowTriangles});InspectImage(r.Resources,shadow_->Color,"Shadow depth color",true);InspectImage(r.Resources,shadow_->Depth,"Shadow depth attachment",true);}
    if (targets_) {r.Passes.push_back({"Scene",debug_.View == DebugView::ShadowMap ? "debug_preview":"mesh / skin",DebugViewName(debug_.View),debug_.View == DebugView::ShadowMap ? 1:stats.LastDrawCalls,debug_.View == DebugView::ShadowMap ? 1:stats.LastTriangles});InspectImage(r.Resources,targets_->Color,"Resolved scene color",true);InspectImage(r.Resources,targets_->Msaa,"MSAA scene color",true);InspectImage(r.Resources,targets_->Depth,"Scene depth attachment",true);InspectImage(r.Resources,targets_->PostColor,"Final post output",true);}
    if (debugCalls_) {r.Passes.push_back({"Debug overlay","debug_lines",debug_.DepthTest ? "Depth-tested lines":"Always-visible lines",debugCalls_,0});}
    if (cinematicPost_) {
        if (cinematicPost_->HasDepthTexture()) {
            r.Passes.push_back({"Focus depth","depth_reduce","Half-resolution scene depth",1,1});
            InspectImage(r.Resources,cinematicPost_->ReducedDepth(),"Focus depth",true);
        }
        r.Passes.push_back({"Cinematic post",cinematicPost_->HasDepthTexture() ? "cinematic_dof" : "cinematic",state_.Effective->Ssao ? "Camera effects + SSAO" : "Camera effects",1,1});
        InspectImage(r.Resources,cinematicPost_->Image(),"Cinematic post output",true);
    } else if (targets_ && targets_->PostColor.id) {
        const auto& quality=*state_.Effective;
        const char* effect=quality.PostProcessing ? (quality.Fxaa ? "FXAA + Reinhard" : "Reinhard") : "FXAA";
        r.Passes.push_back({"Post","post",debug_.View == DebugView::Lit ? effect : "Diagnostic color copy",1,1});
    }
    if (uiRenderer_) {r.Passes.push_back({"UI overlay","ui","Full-resolution text and controls",1,1});InspectImage(r.Resources,uiRenderer_->Image(),"UI composite output",true);InspectImage(r.Resources,uiRenderer_->OverlayImage(),"UI bitmap",false);InspectBuffer(r.Resources,uiRenderer_->UploadBuffer(),"UI upload staging");}
    if (localShadow_) {r.Passes.push_back({"Local shadows","shadow_mesh / shadow_skin","Cached radial atlas with per-face culling",stats.LastLocalShadowDrawCalls,stats.LastLocalShadowTriangles});localShadow_->Inspect(r.Resources);}
    if (renderer_) {renderer_->Inspect(r.Resources);}if (debugRenderer_) {debugRenderer_->Inspect(r.Resources);}if (debugPreview_) {InspectShader(r.Resources,debugPreview_->Shader,"Shadow preview");InspectPipeline(r.Resources,debugPreview_->Pipeline,"Shadow preview");}
    for (const auto& resource:r.Resources) {if (resource.Kind == DebugResourceKind::Buffer && (resource.Name == "Wireframe edge indices" || resource.Name == "Debug line stream")) {r.DebugBufferBytes+=resource.Bytes;}}
    if (presenter_) {InspectShader(r.Resources,presenter_->Shader,"present");InspectPipeline(r.Resources,presenter_->Pipeline,"Host/swapchain present");InspectPipeline(r.Resources,presenter_->ColorOnlyPipeline,"Host color-only present");InspectShader(r.Resources,presenter_->PostShader,"post");InspectPipeline(r.Resources,presenter_->PostPipeline,"Post output");}
    std::unordered_set<std::uint64_t> seen;
    std::erase_if(r.Resources, [&](const DebugResource& entry) {
        return !seen.insert((std::uint64_t(entry.Kind) << 32) | entry.Id).second;
    });
    return r;
}
}
