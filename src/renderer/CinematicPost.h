#pragma once

#include <minvex/Scene.h>
#include <sokol_gfx.h>
#include <memory>

namespace lv::detail {

bool UsesCinematicPost(const Camera& camera);
bool UsesDepthOfField(const Camera& camera, int samples);
std::uint64_t CinematicTargetBytes(int width, int height, bool sharedPostTarget, bool depthOfField);

bool CanReduceSceneDepth(int samples);
class SceneDepthResolve final {
public:
    SceneDepthResolve(int width,int height,sg_image depth);
    ~SceneDepthResolve();
    void Draw() const;
    sg_view Texture() const noexcept;
    sg_sampler Sampler() const noexcept;
    sg_image Image() const noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

class CinematicPost final {
public:
    CinematicPost(int width, int height, bool hdr, bool sharedPostTarget, sg_image sceneDepth);
    ~CinematicPost();
    CinematicPost(const CinematicPost&) = delete;
    CinematicPost& operator=(const CinematicPost&) = delete;

    bool HasDepthTexture() const noexcept { return bool(depth_); }
    sg_view Texture() const noexcept { return output_.Texture; }
    sg_image Image() const noexcept { return output_.Image; }
    sg_image ReducedDepth() const noexcept { return depth_ ? depth_->Image() : sg_image{}; }
    void Draw(const Camera& camera, float aspect, sg_view color, sg_sampler linear, sg_view sharedOutput, bool fxaa, bool dof, bool ssao) const;

private:
    friend class SceneDepthResolve;
    struct Target {
        sg_image Image{};
        sg_view Attachment{}, Texture{};
        ~Target();
        void Init(int width, int height, sg_pixel_format format, const char* label);
    };
    struct Program {
        sg_shader Shader{};
        sg_pipeline Pipeline{};
        ~Program();
        void Init(const sg_shader_desc& shader, sg_pixel_format format, const char* label);
    };
    std::unique_ptr<SceneDepthResolve> depth_;
    Target output_;
    Program effect_;
    int width_, height_;
    bool hdr_;
};

} // namespace lv::detail
