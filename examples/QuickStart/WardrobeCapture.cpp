#include "NativeReadback.h"
#include "WardrobeScene.h"
#include <minvex/SceneIO.h>

#include <cstdio>
#include <filesystem>
#include <fstream>

namespace {
template<class T> T Require(lv::Result<T> result) {
    if (!result) { throw std::runtime_error(result.Error().Message); }
    return std::move(result).Value();
}

void SaveFrame(const std::filesystem::path& path, const std::vector<std::uint8_t>& rgba) {
    std::ofstream file(path,std::ios::binary);
    file << "P6\n" << wardrobe::Width << ' ' << wardrobe::Height << "\n255\n";
    std::vector<std::uint8_t> rgb;
    rgb.reserve(rgba.size()/4*3);
    for (std::size_t i = 0; i < rgba.size(); i += 4) {
        rgb.insert(rgb.end(),rgba.begin()+i,rgba.begin()+i+3);
    }
    file.write(reinterpret_cast<const char*>(rgb.data()),static_cast<std::streamsize>(rgb.size()));
    file.close();
    if (!file) { throw std::runtime_error("Could not write the wardrobe reference frame."); }
}

const lv::MeshData& Geometry(const lv::ModelAsset& model) {
    return model.Meshes.front().Primitives.front().Geometry;
}

std::vector<lv::Vec3> SkinnedPoints(const lv::ModelAsset& model,const lv::EvaluatedPose& pose) {
    const auto& skin=model.Skins.front();
    std::vector<lv::Mat4> palette;
    for (std::size_t i=0;i<skin.Joints.size();++i) {
        palette.push_back(pose.Global[skin.Joints[i]]*skin.InverseBindMatrices[i]);
    }
    std::vector<lv::Vec3> result;
    result.reserve(Geometry(model).Vertices.size());
    for (const auto& vertex:Geometry(model).Vertices) {
        const auto [x,y,z]=vertex.Position;
        lv::Vec3 point;
        for (std::size_t i=0;i<vertex.Weights.size();++i) {
            if (vertex.Weights[i]<=0) { continue; }
            const auto p=palette[vertex.Joints[i]].TransformPoint({x,y,z});
            point.X+=p.X*vertex.Weights[i];
            point.Y+=p.Y*vertex.Weights[i];
            point.Z+=p.Z*vertex.Weights[i];
        }
        result.push_back(point);
    }
    return result;
}

std::optional<float> LowestSurface(std::span<const lv::Vec3> points,const lv::MeshData& mesh,float x,float z,bool insole) {
    std::optional<float> lowest;
    for (std::size_t i=0;i<mesh.Indices.size();i+=3) {
        const auto a=points[mesh.Indices[i]],b=points[mesh.Indices[i+1]],c=points[mesh.Indices[i+2]];
        const float ux=b.X-a.X,uz=b.Z-a.Z,vx=c.X-a.X,vz=c.Z-a.Z;
        const auto area=ux*vz-uz*vx;
        if (std::abs(area)<1e-10f || (insole && area>0)) { continue; }
        const auto u=((x-a.X)*vz-(z-a.Z)*vx)/area;
        const auto v=(ux*(z-a.Z)-uz*(x-a.X))/area;
        if (u<0 || v<0 || u+v>1) { continue; }
        const auto y=a.Y+(b.Y-a.Y)*u+(c.Y-a.Y)*v;
        if (!lowest || y<*lowest) { lowest=y; }
    }
    return lowest;
}

void ReportFootbed(const lv::Scene& scene,lv::ObjectId wearer,lv::ObjectId heels) {
    const auto& body=*scene.GetObject(wearer).Model;
    const auto& shoes=*scene.GetObject(heels).Model;
    const auto pose=scene.EvaluatePose(wearer);
    const auto feet=SkinnedPoints(body,pose),footwear=SkinnedPoints(shoes,pose);
    for (const bool left:{true,false}) {
        const auto joint=[&](const char* name) { return pose.Global[lv::FindSkeletonJoint(body.Skeleton,name)].TransformPoint({}); };
        const auto ankle=joint(left ? "Foot.L" : "Foot.R"),ball=joint(left ? "Toes.L" : "Toes.R");
        float rear=ankle.Z;
        for (const auto p:feet) {
            if ((left ? p.X>0 : p.X<0) && p.Y<ankle.Y+.012f) { rear=std::min(rear,p.Z); }
        }
        std::printf("%s footbed gap in mm (heel / arch / ball)",left ? "Left" : "Right");
        for (const float t:{.16f,.55f,.94f}) {
            const float x=std::lerp(ankle.X,ball.X,t),z=std::lerp(rear,ball.Z,t);
            const auto skin=LowestSurface(feet,Geometry(body),x,z,false);
            const auto bed=LowestSurface(footwear,Geometry(shoes),x,z,true);
            if (skin && bed) { std::printf(" %+.2f",1000*(*skin-*bed)); }
            else { std::printf(" n/a"); }
        }
        std::puts("");
    }
}

int Capture(std::string_view option,const std::filesystem::path& sources,std::array<lv::ModelHandle,2> bodies) {
    capture::NativeReadback target(wardrobe::Width,wardrobe::Height,true);
    lv::EmbeddedRenderer renderer;
    auto quality=lv::MakeQualityProfile(lv::QualityPreset::Medium);
    quality.Overrides.Pbr=true;
    quality.Overrides.Shadow=lv::ShadowMode::Off;
    quality.AllowFallback=true;
    Require(renderer.Initialize(target.Context(),{quality}));
    lv::Scene scene;
    wardrobe::Wardrobe outfit(scene,sources,std::move(bodies));
    scene.Sun.Intensity=1.32f;
    scene.Sun.Ambient=.50f;
    const bool bend=option=="--catalog-flex",heelsOnly=option=="--heels";
    const bool catalog=option=="--catalog" || option=="--catalog-t" || bend || heelsOnly;
    const bool tPose=option=="--catalog-t";
    outfit.Reset(wardrobe::Motion::Run,catalog ? wardrobe::View::Pose : wardrobe::View::Cloth);
    lv::EmbeddedFrameOptions frame;
    frame.ClearColor = wardrobe::Backdrop;
    frame.ForceRedraw = true;
    const auto render = [&] {
        if (!Require(renderer.Render(scene,target.Target(),frame)).Presented) {
            throw std::runtime_error("No wardrobe reference frame was rendered.");
        }
        return target.Pixels(renderer);
    };
    if (catalog) {
        for (const auto& avatar : outfit.Avatars()) {
            scene.SetVisible(avatar.Body,false);
            for (const auto id : avatar.Garments) { scene.SetVisible(id,false); }
        }
        for (unsigned i = 0; i < static_cast<unsigned>(lv::GarmentStyle::Custom); ++i) {
            auto spec=outfit.Spec(static_cast<lv::GarmentStyle>(i));
            if ((bend && lv::GetGarmentRegion(spec.Style)!=lv::GarmentRegion::UpperBody) ||
                (heelsOnly && spec.Style!=lv::GarmentStyle::HighHeel)) { continue; }
            spec.Fit.SimulateCloth=!tPose;
            const bool female = spec.Style == lv::GarmentStyle::FittedTee || spec.Style == lv::GarmentStyle::PleatedSkirt ||
                                spec.Style == lv::GarmentStyle::HighHeel || spec.Style == lv::GarmentStyle::Handbag;
            const auto& avatar = outfit.Avatars()[female ? 1 : 0];
            outfit.Pose(wardrobe::Motion::Run,0,0);
            const auto garment = scene.WearGarment(avatar.Body,spec);
            scene.SetVisible(avatar.Body,true);
            if (scene.GetClothSurface(garment)) {
                const int steps=bend ? 78 : 48;
                for (int step = 1; step <= steps; ++step) {
                    const double seconds=bend ? std::max(0,step-24)*wardrobe::FrameSeconds : 0;
                    outfit.Pose(wardrobe::Motion::Run,seconds,wardrobe::Ease(step,0,27));
                    scene.UpdateCloth(wardrobe::FrameSeconds);
                }
            } else { outfit.Pose(wardrobe::Motion::Run,0,tPose ? 0.f : 1.f); }
            const auto [low,high] = scene.GetModelBounds(garment);
            auto camera = wardrobe::ThreeQuarterCamera();
            camera.Target = scene.GetWorldTransform(garment).TransformPoint({(low.X+high.X)*.5f,(low.Y+high.Y)*.5f,(low.Z+high.Z)*.5f});
            const float side = spec.Style == lv::GarmentStyle::Handbag ? -1.f : 1.f;
            camera.Position = {camera.Target.X+side*1.76f,camera.Target.Y+.42f,camera.Target.Z+3.4f};
            camera.OrthographicHeight = std::max((high.Y-low.Y)*1.52f,std::hypot(high.X-low.X,high.Z-low.Z)*1.02f);
            scene.MainCamera = camera;
            SaveFrame("garment-"+std::to_string(i)+".ppm",render());
            const auto report=scene.InspectGarmentContact(garment);
            std::printf("%s | %zu of %zu samples | %.2f mm\n",lv::GarmentName(spec.Style),
                        report.Penetrations.size(),report.SampleCount,report.MaxDepth*1000);
            if (report.MaxDepth>.015f) {
                const auto peak=std::ranges::max_element(report.Penetrations,{},&lv::GarmentPenetration::Depth);
                const auto& geometry=scene.GetObject(garment).Model->Meshes.front().Primitives.front().Geometry;
                const auto triangle=3*peak->Triangle;
                std::printf("  Triangle %u vertices %u %u %u at %.3f %.3f %.3f\n",peak->Triangle,
                            geometry.Indices[triangle],geometry.Indices[triangle+1],geometry.Indices[triangle+2],
                            peak->Position.X,peak->Position.Y,peak->Position.Z);
            }
            if (spec.Style==lv::GarmentStyle::HighHeel) {
                camera.Position={camera.Target.X+3.6f,camera.Target.Y+.10f,camera.Target.Z};
                scene.MainCamera=camera;
                SaveFrame("heels-side.ppm",render());
                ReportFootbed(scene,avatar.Body,garment);
                if (heelsOnly) {
                    lv::Scene fitting;
                    const auto wearer=fitting.AddModel(scene.GetObject(avatar.Body).Model,avatar.Station);
                    fitting.WearGarment(wearer,spec);
                    fitting.MainCamera=camera;
                    Require(lv::SaveScene(fitting,"heels.mvxscene.json"));
                    lv::AssetRegistry registry;
                    const auto saved=Require(lv::LoadScene("heels.mvxscene.json",registry));
                    if (saved.World.ObjectIds().size()!=2) { throw std::runtime_error("The heel fitting scene did not reopen."); }
                }
            }
            scene.RemoveObject(garment);
            scene.SetVisible(avatar.Body,false);
        }
        Require(renderer.Shutdown());
        std::puts(heelsOnly ? "Saved the standing heel fitting" : bend ? "Saved the bent-arm tops" : "Saved 13 source garment reference frames");
        return 0;
    }
    if (option == "--compare") {
        scene.MainCamera = wardrobe::ThreeQuarterCamera();
        SaveFrame("wardrobe-cloth.ppm",render());
        outfit.Reset(wardrobe::Motion::Run,wardrobe::View::Pose);
        SaveFrame("wardrobe-pose.ppm",render());
        outfit.Reset(wardrobe::Motion::Run,wardrobe::View::Pattern);
        SaveFrame("wardrobe-pattern.ppm",render());
        Require(renderer.Shutdown());
        std::puts("Saved wardrobe-pattern.ppm, wardrobe-pose.ppm and wardrobe-cloth.ppm");
        return 0;
    }
    std::vector<std::uint8_t> front;
    for (const bool side : {false,true}) {
        scene.MainCamera = wardrobe::Camera(side);
        const auto pixels = render();
        std::size_t foreground = 0;
        for (std::size_t i = 0; i < pixels.size(); i += 4) {
            const auto differs = [&](std::size_t channel) {
                return std::abs(int(pixels[i+channel])-int(pixels[channel])) > 24;
            };
            foreground += differs(0) || differs(1) || differs(2);
        }
        if (foreground < 2000 || pixels == front) {
            throw std::runtime_error("Expected distinct wardrobe silhouettes in the reference frames.");
        }
        SaveFrame(side ? "wardrobe-side.ppm" : "wardrobe-front.ppm",pixels);
        if (!side) { front = pixels; }
    }
    Require(renderer.Shutdown());
    if (option=="--outfit") {
        scene.MainCamera=wardrobe::ThreeQuarterCamera();
        const std::filesystem::path path="wardrobe.mvxscene.json";
        Require(lv::SaveScene(scene,path));
        lv::AssetRegistry registry;
        auto restored=Require(lv::LoadScene(path,registry));
        if (restored.World.ObjectIds().size()!=scene.ObjectIds().size() || !restored.World.HasCloth()) {
            throw std::runtime_error("Reopened wardrobe is missing the fitted clothing.");
        }
        std::puts("Saved and reopened wardrobe.mvxscene.json");
    }
    std::puts("Saved wardrobe-front.ppm and wardrobe-side.ppm");
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    const std::string_view option = argc >= 2 ? argv[1] : "";
    if (argc != 1 && ((argc != 2 && argc != 4) ||
        (option != "--compare" && option != "--catalog" && option != "--catalog-t" && option != "--catalog-flex" &&
         option != "--heels" && option != "--outfit"))) {
        std::fputs("Usage: minvex_wardrobe_capture [--compare | --catalog | --catalog-t | --catalog-flex | --heels | --outfit] [left.glb right.glb]\n",stderr);
        return 2;
    }
    return capture::GraphicsScope([&] {
        try {
            const auto source=wardrobe::SourceDirectory(argv[0]);
            if (source.empty()) { throw std::runtime_error("The supplied garment catalog could not be found."); }
            lv::AssetRegistry registry;
            std::array<lv::ModelHandle,2> bodies;
            if (argc==4) { bodies={registry.LoadModel(argv[2]),registry.LoadModel(argv[3])}; }
            return Capture(option,source,std::move(bodies));
        }
        catch (const std::exception& error) {
            std::fprintf(stderr,"%s\n",error.what());
            return 1;
        }
    });
}
