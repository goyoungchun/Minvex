#pragma once

#include <minvex/Scene.h>
#include <sokol_gfx.h>

namespace lv::detail {

bool UsesCinematicPost(const Camera& camera);
bool UsesDepthOfField(const Camera& camera, int samples);
std::uint64_t CinematicTargetBytes(int width, int height, bool hdr, bool depthOfField);

class CinematicPost final {
public:
    CinematicPost(int width, int height, bool hdr, sg_image sceneDepth);
    ~CinematicPost();
    CinematicPost(const CinematicPost&) = delete;
    CinematicPost& operator=(const CinematicPost&) = delete;

    bool HasDepthOfField() const noexcept { return sceneDepth_.id != 0; }
    sg_view Texture() const noexcept { return output_.Texture; }
    sg_image Image() const noexcept { return output_.Image; }
    sg_image ReducedDepth() const noexcept { return reduced_.Image; }
    void Draw(const Camera& camera, float aspect, sg_view color, sg_sampler linear, sg_view hdrOutput) const;

private:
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
    sg_view sceneDepth_{};
    sg_sampler nearest_{};
    Target output_, reduced_;
    Program effect_, depthReduce_;
    int width_, height_;
    bool hdr_;
};

} // namespace lv::detail
