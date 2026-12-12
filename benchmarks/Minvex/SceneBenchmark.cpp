#include <minvex/Scene.h>
#include <minvex/Terrain.h>
#include <minvex/Version.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <stdexcept>

namespace {
using Clock = std::chrono::steady_clock;
double Elapsed(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

constexpr int SampleCount = 60;
struct Timing {
    double First, Mean, P95;
};
template<class Operation>
Timing Measure(Operation run) {
    auto start = Clock::now();
    run(0);
    const double first = Elapsed(start);
    std::array<double, SampleCount> samples;
    for (int i = 0; i < SampleCount; ++i) {
        start = Clock::now();
        run(i + 1);
        samples[i] = Elapsed(start);
    }
    std::sort(samples.begin(), samples.end());
    return {first, std::accumulate(samples.begin(), samples.end(), 0.0) / SampleCount,
            samples[(SampleCount * 95 + 99) / 100 - 1]};
}
std::ostream& operator<<(std::ostream& out, Timing t) {
    return out << "{\"firstMs\":" << t.First << ",\"meanMs\":" << t.Mean << ",\"p95Ms\":" << t.P95 << "}";
}

void Benchmark(const std::filesystem::path& path) {
    lv::AssetRegistry registry;
    auto start = Clock::now();
    const auto model = registry.LoadModel(path);
    const double loadMs = Elapsed(start);
    if (model->Skins.empty() || model->Animations.empty()) {
        throw std::invalid_argument("Supply a skinned model with an animation clip.");
    }
    constexpr int instances = 1000;
    start = Clock::now();
    lv::Scene scene;
    for (int i = 0; i < instances; ++i) {
        const auto id = scene.AddModel(model, {{float(i % 40), 0, float(i / 40)}});
        scene.GetAnimation(id).Play(0);
    }
    const double buildMs = Elapsed(start);
    const auto animation = Measure([&](int) {
        scene.UpdateAnimations(1.0 / 60);
        const auto items = scene.CollectRenderItems();
        if (items.size() != instances || !items.back().Pose || items.back().Model != model) {
            throw std::runtime_error("Missing animated instance.");
        }
    });

    lv::TerrainGrid grid({257, 257, 1, 1});
    grid.GenerateMountain({28, 0.75, 17});
    lv::Scene terrain;
    const auto surface = terrain.AddModel(lv::MakeTerrainModel(grid));
    const auto picking = Measure([&](int i) {
        const float x = float(i * 73 % 256) + 0.25f, z = float(i * 31 % 256) + 0.5f;
        const auto hit = terrain.PickSurface({{x, 64, z}, {0, -1, 0}}, surface);
        if (!hit || hit->Triangle / 2 != std::size_t(z) * 256 + std::size_t(x)) {
            throw std::runtime_error("Terrain query selected the wrong cell.");
        }
    });
    const auto& build = lv::GetBuildInfo();
    std::cout << std::setprecision(12)
              << "{\n  \"format\":\"MinvexSceneBenchmark\",\"version\":1,\"engineVersion\":\"" << build.Version
              << "\",\n  \"compiler\":\"" << build.Compiler << "\",\"configuration\":\"" << build.Configuration
              << "\",\"pointerBits\":" << build.PointerBits
              << ",\n  \"modelContentHash\":\"" << std::hex << model->ContentHash << std::dec
              << "\",\"instances\":" << instances << ",\"samples\":" << SampleCount
              << ",\n  \"modelLoadMs\":" << loadMs << ",\"sceneBuildMs\":" << buildMs
              << ",\n  \"updateAndCollect\":" << animation
              << ",\n  \"terrainTriangles\":131072,\"terrainPick\":" << picking << "\n}\n";
}
} // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    try {
        if (argc != 2) { throw std::invalid_argument("Usage: minvex_scene_benchmark <AnimatedRibbon.gltf>"); }
        Benchmark(argv[1]);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
