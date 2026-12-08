#include "GraphicsTestTarget.h"
#include "TestHarness.h"

#include <algorithm>

namespace {
void Run() {
    constexpr int extent = 96;
    const auto pixel = [](int x, int y) { return 4*(extent*y+x); };
    test::GraphicsTestTarget target(extent, extent);
    lv::EmbeddedRenderer renderer;
    lv::EmbeddedOptions options;
    options.Quality = lv::MakeQualityProfile(lv::QualityPreset::Low);
    options.Quality.Overrides.OnDemand = lv::OnDemandMode::On;
    options.Quality.Overrides.TargetFps = 0;
    options.Quality.Overrides.Instancing = true;
    options.Quality.Overrides.Shadow = lv::ShadowMode::Basic;
    renderer.Initialize(target.Context(), options).Value();

    lv::Scene scene;
    scene.MainCamera.Position = {0,0,3};
    scene.MainCamera.Projection = lv::CameraProjection::Orthographic;
    scene.MainCamera.OrthographicHeight = 2;
    const std::array color{1.f,0.f,0.f,1.f};
    const std::array normal{0.f,0.f,1.f};
    // Source vertex order differs from first use in the index list.
    lv::MeshData mesh{{
        {{-.24f,-.24f,0},normal,color}, {{.24f,-.24f,0},normal,color},
        {{-.24f,.24f,0},normal,color}, {{.24f,.24f,0},normal,color}
    }, {3,2,0, 3,0,1}};
    auto model = std::make_shared<lv::ModelAsset>();
    model->Meshes.push_back({"Cloth", {{mesh}}});
    model->Parts.push_back({0});
    model->Materials.emplace_back().Unlit = true;
    model->ModelBounds = {{-.24f,-.24f,0},{.24f,.24f,0}};
    const auto cloth = scene.AddModel(model);
    lv::Transform left;
    left.Position.X = -.66f;
    scene.AddModel(model, left);
    scene.SetCloth(cloth, std::array<std::uint32_t,4>{0,1,2,3});

    lv::EmbeddedFrameOptions frame;
    frame.ClearColor = {0,0,0,1};
    renderer.Render(scene, target.Target(), frame).Value();
    const auto initial = target.Pixels(renderer);
    test::Check(initial[pixel(48,48)] > 200 && initial[pixel(16,48)] > 200 && initial[pixel(80,48)] == 0,
                "rest and shared rigid instance both appear at their own positions");
    test::Check(!renderer.Render(scene, target.Target(), frame).Value().SceneRendered,
                "an unchanged cloth snapshot permits on-demand reuse");

    const std::array moved{
        lv::Vec3{.42f,-.24f,0}, lv::Vec3{.90f,-.24f,0}, lv::Vec3{.42f,.24f,0}, lv::Vec3{.90f,.24f,0}};
    scene.SetClothPinTargets(cloth, moved);
    renderer.Update(scene, 1.0/60).Value();
    test::Check(renderer.Render(scene, target.Target(), frame).Value().SceneRendered, "pin motion invalidates the cached frame");
    const auto later = target.Pixels(renderer);
    test::Check(later[pixel(48,48)] == 0 && later[pixel(16,48)] > 200 && later[pixel(80,48)] > 200,
                "rendering reads the remapped deformed vertices without replacing the shared asset");
    const auto debug = renderer.GetRenderDebugInfo().Value();
    const auto boundStream = std::any_of(debug.Resources.begin(), debug.Resources.end(),
        [](const lv::DebugResource& resource) { return resource.Name == "Cloth vertices"; });
    const auto shadow = std::any_of(debug.Passes.begin(), debug.Passes.end(),
        [](const lv::DebugPass& pass) { return pass.Name == "Sun shadow" && pass.DrawCalls >= 2; });
    test::Check(boundStream, "the renderer reports its cloth vertex stream");
    test::Check(shadow, "a cloth deformation invalidates the shadow cache and submits a caster");
    scene.ClearCloth(cloth);
    renderer.Render(scene, target.Target(), frame).Value();
    test::Check(target.Pixels(renderer)[pixel(48,48)] > 200, "clearing cloth restores the rigid mesh");
    const auto cleared = renderer.GetRenderDebugInfo().Value();
    test::Check(std::none_of(cleared.Resources.begin(), cleared.Resources.end(),
        [](const lv::DebugResource& resource) { return resource.Name == "Cloth vertices"; }),
        "clearing cloth releases the stream from the renderer");
}
}

int main() {
    try { Run(); }
    catch (const std::exception& error) { test::Check(false, error.what()); }
    return test::Finish();
}
