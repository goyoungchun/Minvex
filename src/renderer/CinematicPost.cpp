#include "CinematicPost.h"
#include "MeshRenderer.h"
#include "present.glsl.h"
#if !defined(__EMSCRIPTEN__)
#include "cinematic_depth.glsl.h"
#endif

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace lv::detail {
namespace {
void Require(bool ok, const char* message) {
    if (!ok) { throw std::runtime_error(message); }
}

#if defined(__APPLE__)
// The generic shader translates the fetches to color texture reads. Metal
// requires depth-typed arguments when the attachment uses a depth format.
constexpr const char metalDepthReduce[] = R"(
#include <metal_stdlib>
using namespace metal;
fragment float main0(float4 pos [[position]], depth2d<float> scene [[texture(0)]]) {
    uint2 p=uint2(pos.xy)*2;
    uint2 end=uint2(scene.get_width(),scene.get_height())-1;
    return min(min(scene.read(p),scene.read(min(p+uint2(1,0),end))),
               min(scene.read(min(p+uint2(0,1),end)),scene.read(min(p+1,end))));
}
)";
constexpr const char metalDepthReduceMsaa[] = R"(
#include <metal_stdlib>
using namespace metal;
fragment float main0(float4 pos [[position]], depth2d_ms<float> scene [[texture(0)]]) {
    uint2 p=uint2(pos.xy)*2;
    uint2 end=uint2(scene.get_width(),scene.get_height())-1;
    return min(min(scene.read(p,0),scene.read(min(p+uint2(1,0),end),0)),
               min(scene.read(min(p+uint2(0,1),end),0),scene.read(min(p+1,end),0)));
}
)";
#endif
} // namespace

bool UsesCinematicPost(const Camera& camera) {
    const auto& c = camera.Cinematic;
    return c.Vignette > 0 || c.LetterboxAspect > 0 || c.LensFlare > 0 || camera.Effects.FadeOpacity() > 0 ||
           (c.FocusMode == DepthOfFieldMode::Manual && c.ApplyManualExposure);
}

bool UsesDepthOfField(const Camera& camera, int samples) {
    return camera.Projection == CameraProjection::Perspective && camera.Cinematic.FocusMode != DepthOfFieldMode::Off &&
        camera.Cinematic.MaxBlurPixels != 0 && CanReduceSceneDepth(samples);
}

bool CanReduceSceneDepth(int samples) {
#if defined(__EMSCRIPTEN__)
    (void)samples;
    return false;
#else
    const auto reduced = sg_query_pixelformat(SG_PIXELFORMAT_R32F);
    return reduced.render && reduced.sample && sg_query_pixelformat(sg_query_desc().environment.defaults.depth_format).sample &&
           (samples == 1 || sg_query_features().msaa_texture_bindings);
#endif
}

std::uint64_t CinematicTargetBytes(int width, int height, bool sharedPostTarget, bool depthOfField) {
    return (sharedPostTarget ? 0 : 4ull*width*height) +
           (depthOfField ? 4ull*((width+1)/2)*((height+1)/2) : 0);
}

CinematicPost::Target::~Target() {
    if (Texture.id) { sg_destroy_view(Texture); }
    if (Attachment.id) { sg_destroy_view(Attachment); }
    if (Image.id) { sg_destroy_image(Image); }
}

void CinematicPost::Target::Init(int width, int height, sg_pixel_format format, const char* label) {
    sg_image_desc image{};
    image.width = width;
    image.height = height;
    image.pixel_format = format;
    image.sample_count = 1;
    image.usage.color_attachment = true;
    image.label = label;
    Image = sg_make_image(image);
    Require(sg_query_image_state(Image) == SG_RESOURCESTATE_VALID, "Cannot create cinematic render target.");
    sg_view_desc view{};
    view.color_attachment.image = Image;
    Attachment = sg_make_view(view);
    view = {};
    view.texture.image = Image;
    Texture = sg_make_view(view);
    Require(sg_query_view_state(Attachment) == SG_RESOURCESTATE_VALID && sg_query_view_state(Texture) == SG_RESOURCESTATE_VALID,
            "Cannot create cinematic target views.");
}

CinematicPost::Program::~Program() {
    if (Pipeline.id) { sg_destroy_pipeline(Pipeline); }
    if (Shader.id) { sg_destroy_shader(Shader); }
}

void CinematicPost::Program::Init(const sg_shader_desc& shader, sg_pixel_format format, const char* label) {
    Shader = sg_make_shader(shader);
    Require(sg_query_shader_state(Shader) == SG_RESOURCESTATE_VALID, "Cannot create cinematic shader.");
    sg_pipeline_desc pipeline{};
    pipeline.shader = Shader;
    pipeline.sample_count = 1;
    pipeline.depth.pixel_format = SG_PIXELFORMAT_NONE;
    pipeline.colors[0].pixel_format = format;
    pipeline.label = label;
    Pipeline = sg_make_pipeline(pipeline);
    Require(sg_query_pipeline_state(Pipeline) == SG_RESOURCESTATE_VALID, "Cannot create cinematic pipeline.");
}

struct SceneDepthResolve::Impl {
    CinematicPost::Target Reduced;
    CinematicPost::Program Program;
    sg_view Source{};
    sg_sampler Nearest{};
    ~Impl() {
        if (Source.id) { sg_destroy_view(Source); }
        if (Nearest.id) { sg_destroy_sampler(Nearest); }
    }
};

SceneDepthResolve::SceneDepthResolve(int width,int height,sg_image sceneDepth) : impl_(std::make_unique<Impl>()) {
#if !defined(__EMSCRIPTEN__)
    impl_->Reduced.Init((width+1)/2,(height+1)/2,SG_PIXELFORMAT_R32F,"resolved-half-depth");
    const auto backend=sg_query_backend();
    const bool multisampled = sg_query_image_desc(sceneDepth).sample_count > 1;
    auto depth = *(multisampled ? depth_reduce_msaa_shader_desc(backend) : depth_reduce_shader_desc(backend));
    const auto slot = multisampled ? VIEW_scene_depth_msaa : VIEW_scene_depth;
    depth.views[slot].texture.sample_type = SG_IMAGESAMPLETYPE_UNFILTERABLE_FLOAT;
    depth.samplers[SMP_scene_depth_sampler].sampler_type = SG_SAMPLERTYPE_NONFILTERING;
#if defined(__APPLE__)
    depth.fragment_func.source = multisampled ? metalDepthReduceMsaa : metalDepthReduce;
#endif
    impl_->Program.Init(depth,SG_PIXELFORMAT_R32F,"scene-depth-reduce");
    sg_view_desc view{};
    view.texture.image = sceneDepth;
    sg_sampler_desc sampler{};
    sampler.min_filter = sampler.mag_filter = SG_FILTER_NEAREST;
    sampler.wrap_u = sampler.wrap_v = SG_WRAP_CLAMP_TO_EDGE;
    impl_->Source=sg_make_view(view);
    impl_->Nearest=sg_make_sampler(sampler);
    Require(sg_query_view_state(impl_->Source) == SG_RESOURCESTATE_VALID && sg_query_sampler_state(impl_->Nearest) == SG_RESOURCESTATE_VALID,
            "Cannot create opaque depth bindings.");
#else
    (void)width;(void)height;(void)sceneDepth;
#endif
}

SceneDepthResolve::~SceneDepthResolve()=default;
sg_view SceneDepthResolve::Texture() const noexcept {return impl_->Reduced.Texture;}
sg_sampler SceneDepthResolve::Sampler() const noexcept {return impl_->Nearest;}
sg_image SceneDepthResolve::Image() const noexcept {return impl_->Reduced.Image;}
void SceneDepthResolve::Draw() const {
#if !defined(__EMSCRIPTEN__)
    sg_pass pass{};
    pass.attachments.colors[0]=impl_->Reduced.Attachment;
    pass.action.colors[0].load_action=SG_LOADACTION_DONTCARE;
    sg_bindings bindings{};
    static_assert(VIEW_scene_depth == VIEW_scene_depth_msaa);
    bindings.views[VIEW_scene_depth]=impl_->Source;
    bindings.samplers[SMP_scene_depth_sampler]=impl_->Nearest;
    sg_begin_pass(pass);
    sg_apply_pipeline(impl_->Program.Pipeline);
    sg_apply_bindings(bindings);
    sg_draw(0,3,1);
    sg_end_pass();
#endif
}

CinematicPost::CinematicPost(int width,int height,bool hdr,bool sharedPostTarget,sg_image sceneDepth)
    : width_(width),height_(height),hdr_(hdr) {
    const auto backend=sg_query_backend();
    const auto format=sg_query_desc().environment.defaults.color_format;
    if (!sharedPostTarget) {output_.Init(width,height,format,"cinematic-output");}
    if (!sceneDepth.id) {effect_.Init(*cinematic_shader_desc(backend),format,"cinematic-post");return;}
#if !defined(__EMSCRIPTEN__)
    depth_=std::make_unique<SceneDepthResolve>(width,height,sceneDepth);
    auto effect=*cinematic_dof_shader_desc(backend);
    effect.views[VIEW_focus_depth_texture].texture.sample_type=SG_IMAGESAMPLETYPE_UNFILTERABLE_FLOAT;
    effect.views[VIEW_autofocus_depth_texture].texture.sample_type=SG_IMAGESAMPLETYPE_UNFILTERABLE_FLOAT;
    effect.samplers[SMP_focus_depth_sampler].sampler_type=SG_SAMPLERTYPE_NONFILTERING;
    effect.samplers[SMP_autofocus_depth_sampler].sampler_type=SG_SAMPLERTYPE_NONFILTERING;
    effect_.Init(effect,format,"cinematic-dof");
#endif
}
CinematicPost::~CinematicPost()=default;

void CinematicPost::Draw(const Camera& camera, float aspect, sg_view color, sg_sampler linear, sg_view sharedOutput, bool fxaa, bool dof, bool ssao) const {
#if !defined(__EMSCRIPTEN__)
    if (depth_) {depth_->Draw();}
#endif

    const auto& c = camera.Cinematic;
    const float exposure = c.FocusMode == DepthOfFieldMode::Manual && c.ApplyManualExposure ?
        std::exp2(std::clamp(10.f - c.EV100() + c.ExposureCompensation, -16.f, 16.f)) : 1.f;
    const float bars = c.LetterboxAspect > aspect ? .5f*(1-aspect/c.LetterboxAspect) : 0;
    const float height = static_cast<float>(height_);
    const float focalLength = .012f / std::max(std::tan(camera.VerticalFovRadians*.5f), .0001f);
    cinematic_params_t params{};
    params.frame_options = {1.f/width_, 1.f/height, hdr_ ? 1.f : 0.f, exposure};
    params.mask_options = {c.Vignette, bars, camera.Effects.FadeOpacity(), c.LensFlare};
    params.lens_options = {c.FlareThreshold, c.Aperture, focalLength, dof ? std::min(12.f, c.MaxBlurPixels*height/720.f) : 0.f};
    const bool ortho = camera.Projection==CameraProjection::Orthographic;
    const float span = ortho ? camera.OrthographicHeight : 2.f*std::tan(camera.VerticalFovRadians*.5f);
    const float contact=ssao ? (dof || UsesCinematicPost(camera) ? 1.f : 2.f) : 0.f;
    params.filter_options = {fxaa ? 1.f : 0.f,contact,ortho ? -span : span,aspect};
    focus_params_t focus{};
    focus.focus_options = {camera.NearPlane, camera.FarPlane, c.FocusDistance, dof && c.FocusMode == DepthOfFieldMode::Auto ? 1.f : 0.f};

    sg_pass pass{};
    pass.attachments.colors[0] = sharedOutput.id ? sharedOutput : output_.Attachment;
    pass.action.colors[0].load_action = SG_LOADACTION_DONTCARE;
    sg_bindings bindings{};
    bindings.views[VIEW_rendered_texture] = color;
    bindings.samplers[SMP_rendered_sampler] = linear;
    if (depth_) {
        bindings.views[VIEW_focus_depth_texture] = bindings.views[VIEW_autofocus_depth_texture] = depth_->Texture();
        bindings.samplers[SMP_focus_depth_sampler] = bindings.samplers[SMP_autofocus_depth_sampler] = depth_->Sampler();
    }
    sg_begin_pass(pass);
    sg_apply_pipeline(effect_.Pipeline);
    sg_apply_bindings(bindings);
    sg_apply_uniforms(UB_cinematic_params,SG_RANGE(params));
    if (depth_) { sg_apply_uniforms(UB_focus_params,SG_RANGE(focus)); }
    sg_draw(0, 3, 1);
    sg_end_pass();
}
} // namespace lv::detail
