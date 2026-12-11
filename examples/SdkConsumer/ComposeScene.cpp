#include <minvex/Viewer.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <utility>

namespace {
template<class T> T Require(lv::Result<T> result) {
    if (!result) { throw std::runtime_error(result.Error().Message + "\n" + result.Error().Hint); }
    return std::move(result).Value();
}

void FrameRow(lv::Viewer& viewer, lv::Vec3 size) {
    auto& camera = viewer.GetScene().MainCamera;
    camera.Projection = lv::CameraProjection::Orthographic;
    camera.Target = {};
    camera.Position = {.65f, .58f, 1.65f};
    Require(viewer.FrameScene());

    // Fit the projected bounds of the entire row for a 16:9 preview.
    // FrameScene has already set the target, distance and clipping planes.
    constexpr lv::ViewportSize viewport{16, 9};
    float fill = 0;
    for (int corner = 0; corner < 8; ++corner) {
        const lv::Vec3 point{corner & 1 ? size.X : 0, corner & 2 ? size.Y : 0,
                             corner & 4 ? size.Z*.5f : -size.Z*.5f};
        const auto pixel = lv::WorldToScreen(camera, viewport, point);
        fill = std::max({fill, std::abs(2*pixel.X/viewport.Width-1), std::abs(2*pixel.Y/viewport.Height-1)});
    }
    if (fill > 0) { camera.OrthographicHeight *= fill*1.12f; }
}
}

#if defined(_WIN32)
int wmain(int argc, wchar_t* argv[]) {
#else
int main(int argc, char* argv[]) {
#endif
    if (argc < 3 || !std::filesystem::path(argv[1]).u8string().ends_with(u8".mvxscene.json")) {
        std::fputs("Usage: minvex_compose_scene OUTPUT.mvxscene.json MODEL [MODEL ...]\n", stderr);
        return 2;
    }
    try {
        lv::ViewerOptions options;
        options.AutoFrame = false; // Frame the completed row once.
        lv::Viewer viewer(options);
        auto& scene = viewer.GetScene();
        float nextX = 0;
        lv::Vec3 size{};
        for (int i = 2; i < argc; ++i) {
            const auto object = Require(viewer.AddModel(std::filesystem::path(argv[i])));
            const auto bounds = scene.GetModelBounds(object);
            const float width = bounds.Max.X - bounds.Min.X;
            const float height = bounds.Max.Y - bounds.Min.Y;
            const float depth = bounds.Max.Z - bounds.Min.Z;
            lv::Transform placement;
            placement.Position = {nextX - bounds.Min.X, -bounds.Min.Y, -(bounds.Min.Z + depth * .5f)};
            Require(viewer.SetTransform(object, placement));
            scene.SetUserKey(object, "item." + std::to_string(i - 1));
            size = {nextX + width, std::max(size.Y, height), std::max(size.Z, depth)};
            nextX += width + .15f * std::max({width, height, depth, .01f});
        }
        FrameRow(viewer, size);
        Require(viewer.SaveScene(std::filesystem::path(argv[1])));
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
