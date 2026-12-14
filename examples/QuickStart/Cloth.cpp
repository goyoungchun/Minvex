#include "../ExampleQuality.h"
#include <minvex/Viewer.h>

#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <string_view>

namespace {
constexpr unsigned Columns = 19, Rows = 23;

lv::ModelHandle MannequinPart() {
    lv::MeshData mesh;
    constexpr unsigned segments = 24, rings = 11;
    constexpr float pi = std::numbers::pi_v<float>;
    const std::array color{.32f,.39f,.48f,1.f};
    mesh.Vertices.push_back({{0,1,0},{0,1,0},color});
    for (unsigned ring = 1; ring <= rings; ++ring) {
        const float latitude = pi*ring/(rings+1);
        for (unsigned col = 0; col < segments; ++col) {
            const float angle = 2*pi*col/segments;
            const std::array position{std::sin(latitude)*std::cos(angle),
                std::cos(latitude), std::sin(latitude)*std::sin(angle)};
            mesh.Vertices.push_back({position,position,color});
        }
    }
    const auto bottom = static_cast<unsigned>(mesh.Vertices.size());
    mesh.Vertices.push_back({{0,-1,0},{0,-1,0},color});
    for (unsigned col = 0; col < segments; ++col) {
        const auto next = (col+1)%segments;
        mesh.Indices.insert(mesh.Indices.end(), {0,1+next,1+col});
        for (unsigned ring = 0; ring+1 < rings; ++ring) {
            const auto a = 1+ring*segments+col, b = 1+ring*segments+next;
            mesh.Indices.insert(mesh.Indices.end(), {a,b,a+segments, b,b+segments,a+segments});
        }
        const auto lastRing = 1+(rings-1)*segments;
        mesh.Indices.insert(mesh.Indices.end(), {lastRing+col,lastRing+next,bottom});
    }
    auto model = std::make_shared<lv::ModelAsset>();
    model->Meshes.push_back({"Mannequin part", {{std::move(mesh)}}});
    model->Parts.push_back({0});
    model->Materials.emplace_back();
    model->ModelBounds = {{-1,-1,-1},{1,1,1}};
    return model;
}

lv::ObjectId AddMannequin(lv::Scene& scene) {
    const auto root = scene.CreateObject("Mannequin");
    const auto mesh = MannequinPart();
    const auto add = [&](lv::Vec3 position, lv::Vec3 size, float tilt = 0) {
        scene.AddModel(mesh, {position, {0,0,std::sin(tilt*.5f),std::cos(tilt*.5f)}, size}, root);
    };
    add({0,1.22f,.02f},{.235f,.38f,.17f});
    add({0,.92f,.02f},{.20f,.20f,.14f});
    add({0,1.69f,.02f},{.115f,.15f,.11f});
    for (float side : {-1.f, 1.f}) {
        add({side*.255f,1.27f,.02f},{.085f,.24f,.085f},side*.18f);
        add({side*.30f,.94f,.02f},{.07f,.17f,.07f},side*.12f);
        add({side*.10f,.55f,.02f},{.093f,.30f,.095f});
        add({side*.10f,.22f,.035f},{.072f,.24f,.08f});
    }
    return root;
}

lv::ModelHandle CapeModel() {
    lv::MeshData mesh;
    for (unsigned row = 0; row < Rows; ++row) {
        const float v = static_cast<float>(row)/(Rows-1);
        for (unsigned column = 0; column < Columns; ++column) {
            const float u = static_cast<float>(column)/(Columns-1);
            const float across = 2*u-1;
            const float x = across*(.23f+.20f*v);
            const float y = 1.57f-1.18f*v-.06f*across*across;
            const float z = -.20f-.11f*v+.035f*v*std::cos(19*across);
            const bool trim = column == 0 || column == Columns-1 || row == Rows-1;
            const std::array<float,4> color = trim ? std::array{.95f,.63f,.20f,1.f}
                : std::array{.07f,.55f+.045f*std::cos(19*across),.52f,1.f};
            mesh.Vertices.push_back({{x,y,z}, {0,0,-1}, color, {u,v}});
        }
    }
    for (unsigned row = 0; row+1 < Rows; ++row) {
        for (unsigned column = 0; column+1 < Columns; ++column) {
            const auto a = row*Columns+column;
            const auto b = a+1, c = a+Columns, d = c+1;
            mesh.Indices.insert(mesh.Indices.end(), {a,b,c, b,d,c});
        }
    }
    auto model = std::make_shared<lv::ModelAsset>();
    model->Format = lv::AssetFormat::Custom;
    model->Meshes.push_back({"Cape", {{std::move(mesh)}}});
    model->Parts.push_back({0});
    model->Materials.emplace_back().DoubleSided = true;
    model->ModelBounds = {{-.43f,.33f,-.345f},{.43f,1.57f,-.20f}};
    return model;
}
}

int main(int argc, char** argv) {
    try {
        lv::ViewerRunOptions run;
        if (argc == 3 && std::string_view(argv[1]) == "--frames") {
            const std::string_view count(argv[2]);
            const auto [end, error] = std::from_chars(count.data(), count.data()+count.size(), run.FrameLimit);
            if (error != std::errc{} || end != count.data()+count.size() || run.FrameLimit == 0) { return 2; }
        } else if (argc != 1) {
            std::fputs("Usage: minvex_cloth [--frames N]\n", stderr);
            return 2;
        }

        lv::ViewerOptions options;
        options.Title = "Minvex Cloth";
        options.AutoFrame = false;
        options.Quality = minvex_examples::Quality(lv::QualityPreset::Low);
        lv::Viewer viewer(options);
        auto& scene = viewer.GetScene();
        scene.MainCamera.Position = {2.25f,1.45f,-3.0f};
        scene.MainCamera.Target = {0,.94f,0};
        scene.MainCamera.VerticalFovRadians = .69f;
        scene.Sun.Direction = {-.55f,-.75f,.4f};
        scene.Sun.Ambient = .40f;

        const auto body = AddMannequin(scene);
        const auto cape = scene.AddModel(CapeModel(), {}, body);
        scene.SetName(cape, "Cotton cape");
        const std::array<std::uint32_t, 10> pins{0,1,2,3,4,14,15,16,17,18};
        scene.SetCloth(cape, pins);

        lv::UiElement label;
        label.Text = "W  Wind   |   Space  Character motion   |   R  Reset";
        label.Layout.Width = 460;
        label.BlocksInput = false;
        viewer.GetUi().Add(label).Value();
        double time = 0, motionTime = 0;
        bool wind = true, moving = true;
        run.OnInput = [&](lv::Viewer&, const lv::ViewerInputEvent& event) {
            if (event.Type != lv::ViewerInputType::KeyDown || event.Repeat) { return false; }
            switch (event.Key) {
            case lv::ViewerKey::W: wind = !wind; return true;
            case lv::ViewerKey::Space: moving = !moving; return true;
            case lv::ViewerKey::R: scene.ResetCloth(cape); return true;
            default: return false;
            }
        };
        run.OnFrame = [&](lv::Viewer&, const lv::ViewerFrameInfo& frame) {
            time += frame.DeltaTimeSeconds;
            if (moving) { motionTime += frame.DeltaTimeSeconds; }
            lv::Transform pose;
            pose.Position.X = static_cast<float>(.23*std::sin(1.4*motionTime));
            const auto halfTurn = .18*std::sin(1.4*motionTime);
            pose.Rotation = {0, static_cast<float>(std::sin(halfTurn)), 0, static_cast<float>(std::cos(halfTurn))};
            scene.SetTransform(body, pose);

            const auto world = scene.GetWorldTransform(body);
            lv::ClothEnvironment environment;
            environment.GroundHeight = 0.f;
            if (wind) {
                environment.WindVelocity = {static_cast<float>(2.2*std::sin(2.1*time)), .65f,
                    static_cast<float>(-2.7-1.9*std::sin(3.3*time)-.55*std::sin(8.1*time))};
            }
            environment.Capsules = {
                {world.TransformPoint({0,.93f,.02f}), world.TransformPoint({0,1.41f,.02f}), .17f},
                {world.TransformPoint({-.18f,1.48f,0}), world.TransformPoint({.18f,1.48f,0}), .11f}};
            scene.SetClothEnvironment(cape, std::move(environment));
        };
        const auto result = viewer.Run(run);
        if (!result) {
            std::fprintf(stderr, "%s\n", result.Error().Message.c_str());
            return 1;
        }
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
