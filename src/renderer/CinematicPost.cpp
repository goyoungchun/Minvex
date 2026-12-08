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
#if defined(__EMSCRIPTEN__)
    (void)camera;
    (void)samples;
    return false;
#else
    if (camera.Projection != CameraProjection::Perspective || camera.Cinematic.FocusMode == DepthOfFieldMode::Off ||
        camera.Cinematic.MaxBlurPixels == 0) { return false; }
    const auto reduced = sg_query_pixelformat(SG_PIXELFORMAT_R32F);
    return reduced.render && reduced.sample && sg_query_pixelformat(sg_query_desc().environment.defaults.depth_format).sample &&
           (samples == 1 || sg_query_features().msaa_texture_bindings);
#endif
}

std::uint64_t CinematicTargetBytes(int width, int height, bool hdr, bool depthOfField) {
    return (hdr ? 0 : 4ull*width*height) +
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

CinematicPost::CinematicPost(int width, int height, bool hdr, sg_image sceneDepth)
    : width_(width), height_(height), hdr_(hdr) {
    const auto backend = sg_query_backend();
    const auto outputFormat = sg_query_desc().environment.defaults.color_format;
    if (!hdr_) { output_.Init(width, height, outputFormat, "cinematic-output"); }
    if (!sceneDepth.id) {
        effect_.Init(*cinematic_shader_desc(backend), outputFormat, "cinematic-post");
        return;
    }
#if !defined(__EMSCRIPTEN__)
    reduced_.Init((width+1)/2, (height+1)/2, SG_PIXELFORMAT_R32F, "cinematic-half-depth");
    auto effect = *cinematic_dof_shader_desc(backend);
    effect.views[VIEW_focus_depth_texture].texture.sample_type = SG_IMAGESAMPLETYPE_UNFILTERABLE_FLOAT;
    effect.views[VIEW_autofocus_depth_texture].texture.sample_type = SG_IMAGESAMPLETYPE_UNFILTERABLE_FLOAT;
    effect.samplers[SMP_focus_depth_sampler].sampler_type = SG_SAMPLERTYPE_NONFILTERING;
    effect.samplers[SMP_autofocus_depth_sampler].sampler_type = SG_SAMPLERTYPE_NONFILTERING;
    effect_.Init(effect, outputFormat, "cinematic-dof");
    const bool multisampled = sg_query_image_desc(sceneDepth).sample_count > 1;
    auto depth = *(multisampled ? depth_reduce_msaa_shader_desc(backend) : depth_reduce_shader_desc(backend));
    const auto slot = multisampled ? VIEW_scene_depth_msaa : VIEW_scene_depth;
    depth.views[slot].texture.sample_type = SG_IMAGESAMPLETYPE_UNFILTERABLE_FLOAT;
    depth.samplers[SMP_scene_depth_sampler].sampler_type = SG_SAMPLERTYPE_NONFILTERING;
#if defined(__APPLE__)
    depth.fragment_func.source = multisampled ? metalDepthReduceMsaa : metalDepthReduce;
#endif
    depthReduce_.Init(depth, SG_PIXELFORMAT_R32F, "cinematic-depth-reduce");
    sg_view_desc view{};
    view.texture.image = sceneDepth;
    sg_sampler_desc sampler{};
    sampler.min_filter = sampler.mag_filter = SG_FILTER_NEAREST;
    sampler.wrap_u = sampler.wrap_v = SG_WRAP_CLAMP_TO_EDGE;
    try {
        sceneDepth_ = sg_make_view(view);
        nearest_ = sg_make_sampler(sampler);
        Require(sg_query_view_state(sceneDepth_) == SG_RESOURCESTATE_VALID && sg_query_sampler_state(nearest_) == SG_RESOURCESTATE_VALID,
                "Cannot create cinematic depth bindings.");
    } catch (...) {
        if (sceneDepth_.id) { sg_destroy_view(sceneDepth_); }
        if (nearest_.id) { sg_destroy_sampler(nearest_); }
        throw;
    }
#endif
}

CinematicPost::~CinematicPost() {
    if (sceneDepth_.id) { sg_destroy_view(sceneDepth_); }
    if (nearest_.id) { sg_destroy_sampler(nearest_); }
}

void CinematicPost::Draw(const Camera& camera, float aspect, sg_view color, sg_sampler linear, sg_view hdrOutput) const {
    const bool dof = HasDepthOfField();
#if !defined(__EMSCRIPTEN__)
    if (dof) {
        sg_pass pass{};
        pass.attachments.colors[0] = reduced_.Attachment;
        pass.action.colors[0].load_action = SG_LOADACTION_DONTCARE;
        sg_bindings bindings{};
        static_assert(VIEW_scene_depth == VIEW_scene_depth_msaa);
        bindings.views[VIEW_scene_depth] = sceneDepth_;
        bindings.samplers[SMP_scene_depth_sampler] = nearest_;
        sg_begin_pass(pass);
        sg_apply_pipeline(depthReduce_.Pipeline);
        sg_apply_bindings(bindings);
        sg_draw(0, 3, 1);
        sg_end_pass();
    }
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
    params.lens_options = {c.FlareThreshold, c.Aperture, focalLength, std::min(12.f, c.MaxBlurPixels*height/720.f)};
    focus_params_t focus{};
    focus.focus_options = {camera.NearPlane, camera.FarPlane, c.FocusDistance, c.FocusMode == DepthOfFieldMode::Auto ? 1.f : 0.f};

    sg_pass pass{};
    pass.attachments.colors[0] = hdr_ ? hdrOutput : output_.Attachment;
    pass.action.colors[0].load_action = SG_LOADACTION_DONTCARE;
    sg_bindings bindings{};
    bindings.views[VIEW_rendered_texture] = color;
    bindings.samplers[SMP_rendered_sampler] = linear;
    if (dof) {
        bindings.views[VIEW_focus_depth_texture] = bindings.views[VIEW_autofocus_depth_texture] = reduced_.Texture;
        bindings.samplers[SMP_focus_depth_sampler] = bindings.samplers[SMP_autofocus_depth_sampler] = nearest_;
    }
    sg_begin_pass(pass);
    sg_apply_pipeline(effect_.Pipeline);
    sg_apply_bindings(bindings);
    sg_apply_uniforms(UB_cinematic_params,SG_RANGE(params));
    if (dof) { sg_apply_uniforms(UB_focus_params,SG_RANGE(focus)); }
    sg_draw(0, 3, 1);
    sg_end_pass();
}
} // namespace lv::detail
