#include "NativeReadback.h"
#include "DisplayCapture.h"
#include "SkinningScene.h"

#include <cstdio>

namespace {
constexpr int Width = 1280, Height = 720;

template<class T>
T Require(lv::Result<T> result) {
    if (!result) { throw std::runtime_error(result.Error().Message + "\n" + result.Error().Hint); }
    return std::move(result).Value();
}

int CaptureArm() {
    capture::NativeReadback target(Width, Height, true);
    lv::EmbeddedRenderer renderer;
    const auto options = studio::Options();
    Require(renderer.Initialize(target.Context(),{options.Quality}));
    lv::Scene scene;
    const auto arm = skinning::Build(scene);
    auto& player = scene.GetAnimation(arm);
    const auto weights = lv::InspectBoneInfluences(*scene.GetObject(arm).Model);
    // Only the interior bellows rings should blend the two bones.
    constexpr auto blended = (skinning::detail::Strips-1)*skinning::detail::Sides;
    if (weights.MinimumWeightSum < .99999 || weights.MaximumWeightSum > 1.00001 ||
        weights.UnweightedVertices || !weights.InfluenceCounts[1] || weights.InfluenceCounts[2]!=blended) {
        throw std::runtime_error("The coupling needs rigid ends and two-bone blending with normalized weights.");
    }
    const auto checkTip = [&](lv::Vec3 expected) {
        const auto tip = scene.EvaluatePose(arm).Global.at(2).TransformPoint({1,0,0});
        if (std::hypot(tip.X-expected.X,tip.Y-expected.Y,tip.Z-expected.Z) > 1e-5f) {
            throw std::runtime_error("Unexpected position of the contact end.");
        }
    };

    lv::EmbeddedFrameOptions frame;
    frame.ForceRedraw = true;
    frame.ClearColor = options.ClearColor;
    const auto render = [&] {
        if (!Require(renderer.Render(scene, target.Target(), frame)).Presented) {
            throw std::runtime_error("No frame was rendered into the Host texture.");
        }
        return target.Pixels(renderer);
    };

    player.Play(0);
    checkTip({2,0,0});
    const auto straight = render();
    player.Seek(.5);
    checkTip({1+std::sqrt(.5f),std::sqrt(.5f),0});
    player.Seek(1); // The elbow reaches 90 degrees at the second key.
    checkTip({1,1,0});
    const auto bent = render();
    player.Seek(2);
    checkTip({2,0,0});
    if (render() != straight) { throw std::runtime_error("The loop did not return to its first frame."); }
    player.Seek(1);
    player.Stop();
    if (player.Time()!=0 || render()!=straight) { throw std::runtime_error("Stop() did not restore the first frame."); }

    // Count visible changes above 8-bit rounding noise in the linear image.
    std::size_t changedPixels = 0;
    for (std::size_t i = 0; i < straight.size(); i += 4) {
        for (int c = 0; c < 3; ++c) {
            if (std::abs(int(straight[i+c])-int(bent[i+c])) >= 16) { ++changedPixels; break; }
        }
    }
    if (changedPixels < Width*Height/50) {
        throw std::runtime_error("Fewer than 2% of pixels changed after a 90-degree bend.");
    }
    Require(renderer.Shutdown());
    capture::SavePpm("straight.ppm", Width, Height, straight);
    capture::SavePpm("bent.ppm", Width, Height, bent);
    std::printf("Saved straight.ppm and bent.ppm (%zu changed pixels, %zu two-bone vertices).\n",
                changedPixels,weights.InfluenceCounts[2]);
    return 0;
}
} // namespace

int main() {
    return capture::GraphicsScope([] {
        try { return CaptureArm(); }
        catch (const std::exception& error) {
            std::fprintf(stderr, "%s\n", error.what());
            return 1;
        }
    });
}
