#include "TestHarness.h"
#include "../../src/scene/ClothContact.h"
#include "../../src/scene/GarmentBodySurface.h"

#include <minvex/EditorDocument.h>
#include <minvex/Terrain.h>

#include <cstdlib>
#include <limits>
#include <numbers>
#include <numeric>
#include <string_view>

namespace {

float HorizontalGirth(const lv::MeshData& mesh, float y) {
    float perimeter = 0;
    for (std::size_t i = 0; i < mesh.Indices.size(); i += 3) {
        std::vector<std::array<float, 2>> points;
        for (std::size_t j = 0; j < 3; ++j) {
            const auto& a = mesh.Vertices[mesh.Indices[i+j]].Position;
            const auto& b = mesh.Vertices[mesh.Indices[i+(j+1)%3]].Position;
            if ((a[1] < y) == (b[1] < y)) { continue; }
            const float t = (y-a[1]) / (b[1]-a[1]);
            points.push_back({std::lerp(a[0], b[0], t), std::lerp(a[2], b[2], t)});
        }
        if (points.size() == 2) { perimeter += std::hypot(points[0][0]-points[1][0], points[0][1]-points[1][1]); }
    }
    return perimeter * 100.f;
}

void Geometry(lv::HumanPreset preset) {
    const auto original = lv::MakeHumanModel(preset);
    const auto rig=lv::MakeHumanoidIK(original->Skeleton);
    const auto restIK=lv::SolveFullBodyIK(original->Skeleton,lv::ReferencePoseBuffer(original->Skeleton),rig);
    test::Check(rig.Segments.size()==16 && restIK.RemainingDepth==0 && restIK.Iterations==0,
                "humanoid rig covers the trunk, head and both limbs without moving a clear rest pose");
    test::Check(original == lv::MakeHumanModel(preset), "default instances can share immutable model geometry");
    const auto base = original->Human->Measurements;
    lv::HumanMeasurements input;
    input.HeightCm = base.HeightCm + 8;
    input.WeightKg = base.WeightKg + 17;
    input.LegLengthCm = base.LegLengthCm + 7;
    input.TorsoLengthCm = base.TorsoLengthCm - 2;
    input.ArmLengthCm = base.ArmLengthCm + 6;
    input.ShoulderWidthCm = base.ShoulderWidthCm + 3;
    input.ChestCm = base.ChestCm + 10;
    input.WaistCm = base.WaistCm + 12;
    input.HipsCm = base.HipsCm + 6;
    const auto model = lv::MakeHumanModel(preset, input);
    const auto info = lv::InspectModel(*model);
    test::Check(info.Primitives == 1 && info.Materials == 1 && info.Images == 0 && info.Bones == 51 &&
        info.Indices / 3 <= 3170 && info.Vertices <= 1587, "compact textureless geometry retains the deform rig");
    test::Check(test::Near(model->ModelBounds.Min.Y, 0) && test::Near(model->ModelBounds.Max.Y, input.HeightCm/100),
                "height changes with feet grounded");
    const auto& skeleton = model->Skeleton;
    const auto joint = [&](const char* name) { return lv::FindSkeletonJoint(skeleton, name); };
    const auto pose = lv::ComposePose(skeleton, lv::ReferencePoseBuffer(skeleton));
    const auto head = [&](const char* name) { return pose.Global[joint(name)].TransformPoint({}); };
    test::Check(skeleton.Joints[joint("Foot.L")].Parent == joint("Shin.L") &&
        skeleton.Joints[joint("Foot.R")].Parent == joint("Shin.R"), "the feet are driven by the leg chains");
    test::Check(test::Near(head("Hip.L").Y, input.LegLengthCm/100) &&
        test::Near(head("Neck").Y-head("Hip.L").Y, input.TorsoLengthCm/100) &&
        test::Near(head("Palm.L").X-head("UpperArm.L").X, input.ArmLengthCm/100) &&
        test::Near(head("UpperArm.L").X-head("UpperArm.R").X, input.ShoulderWidthCm/100),
        "anatomical length controls relocate the bind joints");
    const auto& mesh = model->Meshes.front().Primitives.front().Geometry;
    const float sourceNeck = preset == lv::HumanPreset::Male ? 1.6792f : 1.6937f;
    const auto y = [&](float level) {
        return input.LegLengthCm/100 + (level - 1.0647f) / (sourceNeck - 1.0647f) * (input.TorsoLengthCm/100);
    };
    const float sourceWaist = preset == lv::HumanPreset::Male ? 1.225f : 1.315f;
    test::Check(std::abs(HorizontalGirth(mesh, y(1.495f)) - input.ChestCm) < .35f &&
        std::abs(HorizontalGirth(mesh, y(sourceWaist)) - input.WaistCm) < .35f &&
        std::abs(HorizontalGirth(mesh, y(1.075f)) - input.HipsCm) < .35f,
        "actual mesh chest, waist and hip sections match centimeter targets");
    const auto& skin = model->Skins.front();
    for (std::size_t i = 0; i < skin.Joints.size(); ++i) {
        const auto identity = pose.Global[skin.Joints[i]] * skin.InverseBindMatrices[i];
        for (std::size_t j = 0; j < identity.Elements.size(); ++j) {
            test::Check(test::Near(identity.Elements[j], float(j % 5 == 0)), "recomputed skin palette is identity at rest");
        }
    }
    lv::HumanMeasurements heavier;
    heavier.WeightKg = base.WeightKg + 22;
    const auto weighted = lv::MakeHumanModel(preset, heavier);
    test::Check(weighted->Human->Measurements.WaistCm > base.WaistCm && weighted->Human->Measurements.HeightCm == base.HeightCm,
                "weight changes automatic girths without changing height");
}

void Document() {
    test::TemporaryDirectory files;
    lv::EditorDocument document;
    const auto male = document.CreateHuman(lv::HumanPreset::Male).Value();
    const auto female = document.CreateHuman(lv::HumanPreset::Female).Value();
    const auto initial = document.GetScene().GetObject(male).Model;
    const auto untouched = document.GetScene().GetObject(female).Model;
    auto local = initial->Skeleton.Joints[0].ReferenceLocal;
    local.Position.Y += .08f;
    local.Rotation = {0, 0, 0, 1};
    test::Check(bool(document.SetJointPose(male, 0, local)), "manual pose can edit the built-in rig");
    auto material = initial->Materials.front();
    material.BaseColor[0] = .18f;
    test::Check(bool(document.SetMaterial(male, 0, material)), "human material supports per-instance edits");

    lv::HumanMeasurements request;
    request.HeightCm = 184;
    request.WaistCm = 90;
    test::Check(bool(document.SetHumanMeasurements(male, request)), "apply new dimensions");
    const auto shaped = document.GetScene().GetObject(male).Model;
    const auto& edited = document.GetScene().GetObject(male);
    test::Check(shaped != initial && document.GetScene().GetObject(female).Model == untouched &&
        shaped->Human->Requested == request && document.GetScene().GetMaterial(male, 0).BaseColor[0] == .18f,
        "per-instance reshape preserves other figures and material overrides");
    test::Check(!edited.Animation.Overrides().Joints.empty() &&
        test::Near(edited.Animation.Overrides().Joints.front().Local.Position.Y - shaped->Skeleton.Joints[0].ReferenceLocal.Position.Y, .08f),
        "manual pose is rebased to the new rest skeleton");
    auto invalid = request;
    invalid.TorsoLengthCm = 120;
    test::Check(!document.SetHumanMeasurements(male, invalid) && document.GetScene().GetObject(male).Model == shaped,
        "incompatible proportions leave the document unchanged");
    test::Check(bool(document.Undo()) && document.GetScene().GetObject(male).Model == initial && bool(document.Redo()) &&
        document.GetScene().GetObject(male).Model == shaped, "undo and redo recover matching geometry and reference poses");

    const auto path = files.File("humans.mvxscene.json");
    test::Check(bool(document.Save(path)), "save both humans in an embedded scene archive");
    lv::EditorDocument reopened;
    test::Check(bool(reopened.Open(path)), "reopen the scene without external models");
    const auto& scene = reopened.GetScene();
    const auto& restored = scene.GetObject(scene.ObjectIds().front());
    test::Check(restored.Model->Human->Requested == request && restored.Model->Skeleton.Signature == shaped->Skeleton.Signature &&
        restored.Animation.Overrides().Joints.size() == 1 && scene.GetMaterial(restored.Id, 0).BaseColor[0] == .18f &&
        reopened.Assets().empty(), "archive restores dimensions, manual pose, and material without registering a pathless file");
}

void WardrobeCatalog() {
    for (const auto preset : {lv::HumanPreset::Male,lv::HumanPreset::Female}) {
        lv::Scene scene;
        const auto body = scene.AddModel(lv::MakeHumanModel(preset));
        for (unsigned i = 0; i < static_cast<unsigned>(lv::GarmentStyle::Custom); ++i) {
            lv::GarmentSpec spec;
            spec.Style = static_cast<lv::GarmentStyle>(i);
            try {
                const auto id = scene.WearGarment(body,spec);
                const auto& model = scene.GetObject(id).Model;
                const auto info = lv::InspectModel(*model);
                const bool woven = lv::IsFabricGarment(spec.Style) || spec.Style == lv::GarmentStyle::BaseballCap;
                test::Check(info.Primitives == 1 && info.Vertices < 1800 && info.Indices < 10000 &&
                    model->SourcePath.empty() && model->Dependencies.empty(),"built-in style uses a compact generated mesh without external files");
                if (woven) {
                    test::Check(info.Images == 1 && info.ImageBytes == 64*64*4 && model->Materials.front().BaseColorTexture == 0,
                        "fabric styles carry their generated weave texture in the asset");
                }
                const auto before = scene.GetClothSurface(id);
                test::Check(bool(before) == lv::IsFabricGarment(spec.Style),"fabric and rigid styles use the correct deformation path");
                if (before) {
                    scene.UpdateCloth(1.0/30);
                    test::Check(scene.GetClothSurface(id)->Revision > before->Revision,"fabric vertices respond to simulation");
                }
                scene.RemoveObject(id);
            } catch (const std::exception& e) {
                std::fprintf(stderr,"%s: %s\n",lv::GarmentName(spec.Style),e.what());
                test::Check(false,"catalog pattern must fit and bind");
            }
        }
    }
}

void RotateInReferenceSpace(lv::PoseAsset& overrides, const lv::SkeletonAsset& skeleton,
                            const lv::EvaluatedPose& reference, std::string_view name, lv::Vec3 axis, float degrees) {
    const auto joint = lv::FindSkeletonJoint(skeleton,name);
    auto local = skeleton.Joints[joint].ReferenceLocal;
    const auto parentInverse = reference.Global[skeleton.Joints[joint].Parent].InverseAffine();
    const auto origin = parentInverse.TransformPoint({});
    const auto direction = parentInverse.TransformPoint(axis);
    const auto halfAngle = degrees*std::numbers::pi_v<float>/360;
    const auto sine = std::sin(halfAngle), cosine = std::cos(halfAngle);
    const auto x = (direction.X-origin.X)*sine, y = (direction.Y-origin.Y)*sine, z = (direction.Z-origin.Z)*sine;
    const auto q = local.Rotation;
    local.Rotation = {cosine*q.X+x*q.W+y*q.Z-z*q.Y,cosine*q.Y-x*q.Z+y*q.W+z*q.X,
                      cosine*q.Z+x*q.Y-y*q.X+z*q.W,cosine*q.W-x*q.X-y*q.Y-z*q.Z};
    overrides.Joints.push_back({joint,local});
}

void SeatedHeelContact(bool authored) {
    auto body=std::make_shared<lv::ModelAsset>(*lv::MakeHumanModel(lv::HumanPreset::Female));
    const auto& skeleton=body->Skeleton;
    const auto ref=lv::ComposePose(skeleton,lv::ReferencePoseBuffer(skeleton));
    const auto joint=[&](const char* name){return lv::FindSkeletonJoint(skeleton,name);};
    lv::PoseAsset sit;
    for (auto hip:{"Hip.L","Hip.R"}) { RotateInReferenceSpace(sit,skeleton,ref,hip,{1,0,0},-85); }
    for (auto knee:{"Shin.L","Shin.R"}) { RotateInReferenceSpace(sit,skeleton,ref,knee,{1,0,0},95); }
    lv::AnimationClip clip;
    clip.Name="Bent legs";
    clip.Duration=1;
    for (const auto& [id,local]:sit.Joints) {
        const auto q=local.Rotation;
        clip.Tracks.push_back({id,lv::AnimationPath::Rotation,lv::AnimationInterpolation::Linear,{0,1},
                              {{q.X,q.Y,q.Z,q.W},{q.X,q.Y,q.Z,q.W}}});
    }
    body->Animations={clip};
    lv::Scene scene;
    const auto wearer=scene.AddModel(body);
    lv::GarmentSpec spec;
    spec.Style=lv::GarmentStyle::HighHeel;
    lv::AssetRegistry assets;
    if (authored) {
        spec.Source=assets.LoadModel(std::filesystem::path(MINVEX_GARMENT_FIXTURE_DIR)/lv::GarmentSourceFilename(spec.Style));
    }
    const auto shoes=scene.WearGarment(wearer,spec);
    auto& player=scene.GetAnimation(wearer);
    if (authored) { player.Play(0); }
    else {
        lv::BlendTreeDesc desc;
        desc.Samples={{0,0,0}};
        player.PlayBlendTree(lv::CreateBlendTree(*body,desc));
    }
    const auto ankle=joint("Foot.L");
    auto root=skeleton.Joints[0].ReferenceLocal;
    root.Position.Y+=ref.Global[ankle].Elements[13]+.04f-player.Evaluate().Global[ankle].Elements[13];
    player.SetJointOverride(0,root);
    const auto raw=player.Evaluate();
    const auto seated=scene.EvaluatePose(wearer);
    const auto hip=joint("Hip.L");
    test::Check(test::Near(raw.Global[hip].Elements[13],seated.Global[hip].Elements[13]),
                "sitting in heels preserves seat height");
    const auto distance=[](const auto& pose,auto a,auto b) {
        const auto p=pose.Global[a].TransformPoint({}),q=pose.Global[b].TransformPoint({});
        return std::hypot(p.X-q.X,p.Y-q.Y,p.Z-q.Z);
    };
    for (const auto tip:{joint("Shin.L"),ankle,joint("Shin.R"),joint("Foot.R")}) {
        const auto parent=skeleton.Joints[tip].Parent;
        test::Check(test::Near(distance(raw,parent,tip),distance(seated,parent,tip)),"heel IK preserves segment lengths");
    }
    const auto& mesh=scene.GetObject(shoes).Model->Meshes.front().Primitives.front().Geometry;
    const auto palette=lv::detail::GarmentSkinPalette(*body,scene.EvaluatePose(shoes));
    for (const auto foot:{ankle,joint("Foot.R")}) {
        const auto origin=seated.Global[foot].TransformPoint({});
        float rear=1,front=1;
        for (const auto& v:mesh.Vertices) {
            if (body->Skins[0].Joints[v.Joints[0]]!=foot) { continue; }
            const auto p=lv::detail::GarmentSkinPoint(v,palette);
            auto& y=p.Z<origin.Z+.055f ? rear : front;
            y=std::min(y,p.Y);
        }
        test::Check(std::abs(rear)<.001f && std::abs(front)<.001f,"heel and forefoot meet the same floor during playback");
    }
    if (authored) {
        const auto measure=[&](auto height) {
            std::array<std::array<float,2>,2> lows{{{1,1},{1,1}}};
            const auto fitted=scene.EvaluatePose(shoes);
            const auto posed=lv::detail::GarmentSkinPalette(*body,fitted);
            for (const auto& v:mesh.Vertices) {
                const auto f=body->Skins[0].Joints[v.Joints[0]];
                if (f!=ankle && f!=joint("Foot.R")) { continue; }
                const auto p=lv::detail::GarmentSkinPoint(v,posed);
                const auto start=fitted.Global[f].TransformPoint({});
                auto& gap=lows[f!=ankle][p.Z>start.Z+.055f];
                gap=std::min(gap,p.Y-height(p));
            }
            return lows;
        };
        // Asymmetric plane, translated through its Scene object.
        lv::TerrainLayout layout;
        const std::array heights{.04,.04,.34,.34};
        lv::TerrainGrid grid(layout,heights);
        lv::Transform place;
        place.Position={-.5f,0,-.5f};
        const auto terrain=scene.AddModel(lv::MakeTerrainModel(grid),place);
        const auto slope=measure([](lv::Vec3 p){return .04f+.30f*(p.Z+.5f);});
        for (const auto& gaps:slope) {
            test::Check(std::abs(gaps[0])<.004f && std::abs(gaps[1])<.004f,"both ends of the shoe follow the actual slope");
        }
        scene.SetVisible(terrain,false);

        // A single rigid mesh with separate treads and a vertical riser.
        lv::MeshData steps;
        const auto quad=[&](lv::Vec3 a,lv::Vec3 b,lv::Vec3 c,lv::Vec3 d) {
            const auto first=static_cast<std::uint32_t>(steps.Vertices.size());
            for (const auto p:{a,b,c,d}) { steps.Vertices.push_back({{p.X,p.Y,p.Z}}); }
            for (unsigned i:{0u,1u,2u,0u,2u,3u}) { steps.Indices.push_back(first+i); }
        };
        quad({-1,-.06f,-1},{0,-.06f,-1},{0,-.06f,1},{-1,-.06f,1});
        quad({0,.10f,-1},{1,.10f,-1},{1,.10f,1},{0,.10f,1});
        quad({0,-.06f,-1},{0,.10f,-1},{0,.10f,1},{0,-.06f,1});
        auto stairModel=std::make_shared<lv::ModelAsset>();
        stairModel->Meshes.push_back({"Steps",{{std::move(steps)}}});
        stairModel->Parts.push_back({});
        stairModel->Materials.emplace_back();
        const auto stairs=scene.AddModel(stairModel);
        const auto treads=measure([](lv::Vec3 p){return p.X>0 ? .10f : -.06f;});
        for (const auto& gaps:treads) {
            test::Check(std::abs(gaps[0])<.003f && std::abs(gaps[1])<.003f,"each shoe independently finds its own stair tread");
        }
        scene.RemoveObject(stairs);
        test::Check(std::abs(scene.GetModelBounds(shoes).Min.Y)<.001f,"geometry removal invalidates cached ground");
    }
    scene.SetVisible(shoes,false);
    test::Check(scene.EvaluatePose(wearer).Global[ankle].Elements==raw.Global[ankle].Elements,
                "hiding heels restores the original animation without accumulating corrections");
    scene.SetVisible(shoes,true);
    player.SetJointOverride(0,skeleton.Joints[0].ReferenceLocal);
    test::Check(scene.GetModelBounds(shoes).Min.Y>.15f,"raised feet retain their airborne motion");
}

void AbdomenEase() {
    for (const auto preset:{lv::HumanPreset::Female,lv::HumanPreset::Male}) {
        const auto body=lv::MakeHumanModel(preset);
        const auto reference=lv::ComposePose(body->Skeleton,lv::ReferencePoseBuffer(body->Skeleton));
        const auto waist=reference.Global[lv::FindSkeletonJoint(body->Skeleton,"Belly")].TransformPoint({});
        const lv::detail::GarmentContactSurface skin(*body,{},lv::Mat4::Identity());
        const auto ease=[&](lv::GarmentStyle style,float width) {
            lv::GarmentSpec spec;
            spec.Style=style;
            spec.Fit.WidthPercent=width;
            const auto garment=lv::MakeGarmentModel(body,spec);
            const auto& mesh=garment->Meshes.front().Primitives.front().Geometry;
            const lv::detail::GarmentContactSurface fabric(mesh,lv::Mat4::Identity(),{});
            float total=0;
            for (const float offset:{-.025f,0.f,.025f}) {
                const lv::Vec3 from{waist.X,waist.Y+offset,waist.Z};
                total+=fabric.OutermostDistance(from,{0,0,1},.4f)-skin.OutermostDistance(from,{0,0,1},.4f);
            }
            return total/3;
        };
        const auto fitted=ease(lv::GarmentStyle::FittedTee,100.f);
        const auto loose=ease(lv::GarmentStyle::FittedTee,120.f);
        const auto fleece=ease(lv::GarmentStyle::Hoodie,100.f);
        std::printf("Abdomen ease (%s): fitted %.1f mm, width 120%% %.1f mm, hoodie %.1f mm\n",
                    preset==lv::HumanPreset::Female ? "female" : "male",1000*fitted,1000*loose,1000*fleece);
        test::Check(fitted>.001f && fitted<.018f && loose>fitted+.006f && fleece>fitted+.006f,
                    "fitted tees follow the abdomen, retaining explicit width and room for fleece");
    }
}

void StaticLowerClearance(lv::HumanPreset preset) {
    lv::Scene scene;
    lv::AssetRegistry assets;
    const auto wearer=scene.AddModel(lv::MakeHumanModel(preset));
    for (const auto& entry:lv::GarmentCatalog()) {
        if (lv::GetGarmentRegion(entry.Style)!=lv::GarmentRegion::LowerBody) { continue; }
        lv::GarmentSpec spec;
        spec.Style=entry.Style;
        spec.Fit.SimulateCloth=false;
        spec.Fit.Size=-1;
        spec.Fit.Fabric=entry.DefaultFabric;
        const auto check=[&] {
            const auto worn=scene.WearGarment(wearer,spec);
            const auto contact=scene.InspectGarmentContact(worn);
            if (!contact.SampleCount || !contact.Penetrations.empty()) {
                std::fprintf(stderr,"Small grade %s %s (%s): %zu/%zu penetrating, max depth %.4f mm\n",
                    preset==lv::HumanPreset::Female?"female":"male",entry.Filename,
                    spec.Source?"authored":"generated",contact.Penetrations.size(),
                    static_cast<std::size_t>(contact.SampleCount),1000.*contact.MaxDepth);
            }
            test::Check(contact.SampleCount>0 && contact.Penetrations.empty(),
                        "the smallest grade clears the standing wearer without cloth simulation");
            scene.RemoveObject(worn);
        };
        if (std::string_view(entry.Filename)==lv::GarmentSourceFilename(entry.Style)) { check(); }
        spec.Source=assets.LoadModel(std::filesystem::path(MINVEX_GARMENT_FIXTURE_DIR)/entry.Filename);
        check();
    }
}

void LowerBodyEase(lv::HumanPreset preset,const lv::HumanMeasurements& shape={}) {
    using lv::detail::GarmentContactSurface;
    const auto body=lv::MakeHumanModel(preset,shape);
    const auto rest=lv::ComposePose(body->Skeleton,lv::ReferencePoseBuffer(body->Skeleton));
    const auto joint=[&](const char* name) {
        return rest.Global[lv::FindSkeletonJoint(body->Skeleton,name)].TransformPoint({});
    };
    const GarmentContactSurface skin(*body,{},lv::Mat4::Identity());
    const auto ease=[&](const GarmentContactSurface& fabric,bool calf,float hem) {
        float sum=0;
        for (const bool left:{true,false}) {
            const auto knee=joint(left ? "Shin.L" : "Shin.R");
            const auto a=calf ? knee : joint(left ? "Hip.L" : "Hip.R");
            const auto b=calf ? joint(left ? "Foot.L" : "Foot.R") : knee;
            // Keep both sections above the turned edge of short garments.
            const float low=std::min(.50f,(a.Y-hem-.035f)/(a.Y-b.Y));
            for (const float t:{low-.12f,low}) {
                const lv::Vec3 center{std::lerp(a.X,b.X,t),std::lerp(a.Y,b.Y,t),std::lerp(a.Z,b.Z,t)};
                // An inward ray could reach the opposite leg.
                for (const auto direction:{lv::Vec3{left ? 1.f : -1.f,0,0},lv::Vec3{0,0,1},lv::Vec3{0,0,-1}}) {
                    const float radius=skin.OutermostDistance(center,direction,.4f,true);
                    const float outer=fabric.OutermostDistance(center,direction,.4f);
                    test::Check(radius>0 && outer>=radius-.001f,"each leg section clears the wearer on the side, front and back");
                    sum+=outer-radius;
                }
            }
        }
        return sum/12;
    };
    lv::AssetRegistry assets;
    lv::Scene scene;
    const auto wearer=scene.AddModel(body);
    const auto measure=[&](const char* file,lv::GarmentStyle style,lv::GarmentFabric fabric) {
        lv::GarmentSpec spec;
        spec.Style=style;
        spec.Source=assets.LoadModel(std::filesystem::path(MINVEX_GARMENT_FIXTURE_DIR)/file);
        spec.Fit.Fabric=fabric;
        const auto id=scene.WearGarment(wearer,spec);
        for (int frame=0;frame<4;++frame) { scene.UpdateCloth(1./60); }
        const auto& model=*scene.GetObject(id).Model;
        const GarmentContactSurface cloth(model.Meshes.front().Primitives.front().Geometry,*scene.GetClothSurface(id));
        const auto thigh=ease(cloth,false,model.ModelBounds.Min.Y);
        const auto calf=style==lv::GarmentStyle::WideLegJeans ? ease(cloth,true,model.ModelBounds.Min.Y) : 0.f;
        const auto contact=scene.InspectGarmentContact(id);
        std::printf("Lower ease (%s, %.0f cm thigh, %s, %s): thigh %.1f mm",
                    preset==lv::HumanPreset::Female ? "female" : "male",body->Human->Measurements.ThighCm,file,
                    fabric==lv::GarmentFabric::Standard ? "standard" : "fitted",1000*thigh);
        if (style==lv::GarmentStyle::WideLegJeans) { std::printf(", calf %.1f mm",1000*calf); }
        std::printf(", penetration %.2f mm\n",1000*contact.MaxDepth);
        test::Check(contact.SampleCount>0 && contact.Penetrations.empty(),"standing bottoms clear the pelvis and legs within 1 mm");
        scene.RemoveObject(id);
        return std::pair{thigh,calf};
    };
    float wideCalf=0,joggerCalf=0;
    for (const auto& item:lv::GarmentCatalog()) {
        const bool denimSkirt=std::string_view(item.Filename)=="denim-mini-skirt.glb";
        test::Check((item.DefaultFabric==lv::GarmentFabric::BodyHugging)==denimSkirt,
                    "only the denim skirt defaults to a body-hugging cut");
        if (item.Style!=lv::GarmentStyle::WideLegJeans && item.Style!=lv::GarmentStyle::GymShorts) { continue; }
        const auto [thigh,calf]=measure(item.Filename,item.Style,item.DefaultFabric);
        test::Check(thigh>.002f && thigh<.027f,"the trouser legs follow the thigh without ballooning");
        if (item.Style==lv::GarmentStyle::WideLegJeans) {
            test::Check(calf>.002f && calf<.035f,"long trousers follow the calf with room for the cut");
            if (std::string_view(item.Filename)=="jogger-sweatpants.glb") { joggerCalf=calf; }
            else { wideCalf=calf; }
        }
    }
    test::Check(wideCalf>joggerCalf+.004f,"wide denim preserves more calf room than joggers");
    const auto skirt=[&](lv::GarmentFabric fabric) {
        return measure("denim-mini-skirt.glb",lv::GarmentStyle::PleatedSkirt,fabric).first;
    };
    const auto standard=skirt(lv::GarmentFabric::Standard);
    const auto fitted=skirt(lv::GarmentFabric::BodyHugging);
    test::Check(fitted>.002f && fitted<.020f && fitted+.020f<standard,"the fitted denim skirt removes flare around the thighs");
}

void HoodieSettling(lv::HumanPreset preset, bool gravity, bool customCollar = false) {
    lv::Scene scene;
    const auto model = lv::MakeHumanModel(preset);
    const auto body = scene.AddModel(model);
    lv::GarmentSpec spec;
    spec.Style = lv::GarmentStyle::Hoodie;
    const auto hoodie = scene.WearGarment(body,spec);
    const auto garment = scene.GetObject(hoodie).Model;
    const auto& pins = garment->Garment->Pins;
    if (customCollar) {
        auto fabric = garment->Garment->Fabric;
        fabric.Damping = 6;
        fabric.BendCompliance = .06f;
        fabric.StretchCompliance = .000002f;
        fabric.SolverIterations = 7;
        scene.SetCloth(hoodie,pins,fabric);
    }
    lv::ClothEnvironment environment;
    if (!gravity) { environment.Gravity = {}; }
    scene.SetClothEnvironment(hoodie,environment);
    test::Check(!scene.GetClothMotion(hoodie)->IsSettled(),"a new cloth binding has no settling history");
    const auto& skeleton = model->Skeleton;
    const auto reference = scene.EvaluatePose(body);
    for (unsigned frame = 0; frame < 30; ++frame) { scene.UpdateCloth(1.0/60); }
    for (unsigned frame = 1; frame <= 30; ++frame) {
        const auto blend = frame/30.f;
        lv::PoseAsset overrides;
        overrides.SkeletonSignature = skeleton.Signature;
        RotateInReferenceSpace(overrides,skeleton,reference,"UpperArm.L",{0,0,1},-58*blend);
        RotateInReferenceSpace(overrides,skeleton,reference,"UpperArm.R",{0,0,1},58*blend);
        RotateInReferenceSpace(overrides,skeleton,reference,"Forearm.L",{0,1,0},-12*blend);
        RotateInReferenceSpace(overrides,skeleton,reference,"Forearm.R",{0,1,0},12*blend);
        scene.GetAnimation(body).ApplyPose(overrides);
        if (customCollar) {
            const auto pose = scene.EvaluatePose(body);
            const auto chest = lv::FindSkeletonJoint(skeleton,"Chest");
            const auto shoulder = lv::FindSkeletonJoint(skeleton,"UpperArm.L");
            const auto shoulderPosition = reference.Global[shoulder].TransformPoint({});
            const auto chestMatrix = pose.Global[chest]*reference.Global[chest].InverseAffine();
            const auto& skin = model->Skins.front();
            std::vector<lv::Vec3> targets;
            for (const auto pin : pins) {
                const auto& vertex = garment->Meshes[0].Primitives[0].Geometry.Vertices[pin];
                const auto [x,y,z] = vertex.Position;
                if (std::abs(x) < shoulderPosition.X+.10f && y > shoulderPosition.Y-.005f) {
                    targets.push_back(chestMatrix.TransformPoint({x,y,z}));
                    continue;
                }
                lv::Vec3 target;
                for (std::size_t j = 0; j < vertex.Weights.size(); ++j) {
                    const auto joint = vertex.Joints[j];
                    const auto palette = pose.Global[skin.Joints[joint]]*skin.InverseBindMatrices[joint];
                    const auto p = palette.TransformPoint({x,y,z});
                    const auto weight = vertex.Weights[j];
                    target = {target.X+p.X*weight,target.Y+p.Y*weight,target.Z+p.Z*weight};
                }
                targets.push_back(target);
            }
            scene.SetClothPinTargets(hoodie,targets);
        }
        scene.UpdateCloth(1.0/60);
    }
    test::Check(!scene.GetClothMotion(hoodie)->IsSettled(),"pose transition clears settling history");
    float peakSpeed = 0, peakSubstepSpeed = 0;
    bool finite = true;
    for (unsigned frame = 0; frame < 6*60; ++frame) {
        const auto previous = scene.GetClothSurface(hoodie);
        scene.UpdateCloth(1.0/60);
        const auto next = scene.GetClothSurface(hoodie);
        if (frame < 5*60) { continue; }
        peakSubstepSpeed = std::max(peakSubstepSpeed,scene.GetClothMotion(hoodie)->PeakSpeed);
        for (std::size_t i = 0; i < next->Vertices.size(); ++i) {
            const auto& a = previous->Vertices[i].Position;
            const auto& b = next->Vertices[i].Position;
            const auto speed = 60*std::hypot(b[0]-a[0],b[1]-a[1],b[2]-a[2]);
            finite &= std::isfinite(speed);
            peakSpeed = std::max(peakSpeed,speed);
        }
    }
    std::printf("Hoodie preset %d, gravity %d, custom collar %d: peak frame and step speed %.4f / %.4f m/s\n",
                static_cast<int>(preset),gravity,customCollar,peakSpeed,peakSubstepSpeed);
    test::Check(finite && peakSpeed <= lv::ClothSettlingSpeed && peakSubstepSpeed <= lv::ClothSettlingSpeed &&
                scene.GetClothMotion(hoodie)->SlowSeconds >= 1,"the hoodie stays below 30 mm/s throughout the sixth second");
    scene.ResetCloth(hoodie);
    test::Check(!scene.GetClothMotion(hoodie)->IsSettled(),"reset clears settling history");
}

void GarmentContacts() {
    test::TemporaryDirectory files;
    lv::EditorDocument doc;
    const auto human = doc.CreateHuman(lv::HumanPreset::Female).Value();
    const auto& scene = doc.GetScene();
    const auto file = files.File("contact-samples.obj");
    // One triangle inside the torso, one clear of the body.
    test::Write(file,"v 0 1.16 .02\nv .02 1.16 .02\nv .01 1.19 .02\n"
                     "v 1 1.16 1\nv 1.02 1.16 1\nv 1.01 1.19 1\nf 1 2 3\nf 4 5 6\n");
    doc.ImportModel(file).Value();
    lv::GarmentSpec spec;
    spec.Style = lv::GarmentStyle::Custom;
    spec.Source = doc.Assets().front();
    spec.ReferenceBody = lv::HumanPreset::Female;
    spec.Fit.FollowBody = false;
    spec.Fit.SimulateCloth = false;
    const auto garment = doc.WearGarment(human,spec).Value();
    const auto contact = scene.InspectGarmentContact(garment);
    test::Check(contact.SampleCount == 14 && contact.Penetrations.size() == 7 && contact.MaxDepth > .025f,
                "contact report classifies garment vertices, edge midpoints and face centers against the body");
    test::Check(scene.InspectGarmentContact(garment,contact.MaxDepth).Penetrations.empty(),"depth tolerance filters the report");
    doc.SetVisible(human,false).Value();
    doc.SetTransform(human,{{2,0,-1},{0,.70710678f,0,.70710678f}}).Value();
    const auto rotated = scene.InspectGarmentContact(garment);
    test::Check(rotated.Penetrations.size() == contact.Penetrations.size() && test::Near(rotated.MaxDepth,contact.MaxDepth),
                "contact report is independent of visibility and stable under world rotation and translation");
}

void DenseContactQueries() {
    using lv::detail::GarmentContactSurface;
    const auto human=lv::MakeHumanModel(lv::HumanPreset::Male);
    const auto& mesh=human->Meshes.front().Primitives.front().Geometry;
    std::vector<lv::Vec3> skin;
    for (const auto& v:mesh.Vertices) {
        const auto [x,y,z]=v.Position;
        skin.push_back({z+1.25f,y-.5f,-x-2.f});
    }
    const GarmentContactSurface reference(mesh.Indices,skin);
    GarmentContactSurface dense(mesh.Indices,skin);
    dense.PrepareDenseContact();
    dense.PrepareDenseContact();
    bool matches=true,shallow=false,deep=false,clear=false;
    for (std::size_t i=0;i<skin.size();i+=7) {
        const auto [x,y,z]=mesh.Vertices[i].Normal;
        for (float offset:{-.035f,-.002f,.003f}) {
            const lv::Vec3 point{skin[i].X+offset*z,skin[i].Y+offset*y,skin[i].Z-offset*x};
            for (float reach:{.001f,.01f,1.f}) {
                const auto expected=reference.Penetration(point,reach);
                const auto actual=dense.Penetration(point,reach);
                if (!expected) { clear=true; matches&=!actual; continue; }
                shallow|=expected->Depth<.005f;
                deep|=expected->Depth>.01f;
                matches&=actual && actual->Depth==expected->Depth &&
                         actual->Surface.X==expected->Surface.X && actual->Surface.Y==expected->Surface.Y &&
                         actual->Surface.Z==expected->Surface.Z;
            }
        }
    }
    test::Check(matches && shallow && deep && clear,
                "dense body queries preserve the reference closest point, distance and range cutoff on a transformed wearer");
}

void RenderContactAtSeam() {
    using lv::detail::GarmentContactSurface;
    using namespace lv::detail::cloth;
    const auto cube=lv::MakeCube();
    std::vector<lv::Vec3> skin;
    for (const auto& v:cube.Vertices) {
        skin.push_back({v.Position[0]-.5f,v.Position[1],v.Position[2]});
    }
    const GarmentContactSurface body(cube.Indices,skin);
    // A long edge on the clear side can contract without moving its pinned
    // endpoint. Both UV copies of the free corner must follow the correction.
    {
        std::array<lv::Vertex,4> cloth{};
        cloth[0].Position={.01f,.10f,0};
        cloth[1].Position={.01f,-.10f,0};
        cloth[2].Position={.01f,0,.03f};
        cloth[3]=cloth[0];
        const std::array<std::array<std::uint32_t,3>,1> faces{{{3,1,2}}};
        const std::array roots{0u,1u,2u,0u};
        const std::vector<std::vector<std::uint32_t>> fan{{0},{0},{0},{}};
        const std::array limits{StrainEdge{0,1,1,.05}};
        ResolveClothMeshContacts(cloth,{},faces,roots,fan,{},.006f,&body,{},limits);
        test::Check(std::abs(cloth[0].Position[1]-cloth[1].Position[1])<.0501f &&
                    cloth[1].Position[1]==-.1f && cloth[0].Position==cloth[3].Position,
                    "post-contact strain relaxation respects pins and seams");
    }
    // The long edge cuts the body even after one projection of its deep
    // corner. Correct the midpoint without dragging the clear end with it.
    {
        const std::array<std::array<std::uint32_t,3>,1> tri{{{0,1,2}}};
        const std::array roots{0u,1u,2u};
        const std::vector<std::vector<std::uint32_t>> fan(3,std::vector<std::uint32_t>{0});
        std::array<lv::Vertex,3> cloth{};
        cloth[0].Position={.03f,0,-.01f};
        cloth[1].Position={-.30f,0,0};
        cloth[2].Position={.03f,.01f,.01f};
        const auto original=cloth;
        ResolveClothMeshContacts(cloth,{},tri,roots,fan,{},.006f,&body,{});
        test::Check(cloth[0].Position==original[0].Position && cloth[2].Position==original[2].Position &&
                    cloth[1].Position[0]>=-.00005f,
                    "a deep fold clears the body without pulling its exposed corners into spikes");
    }
    // An inclined inner panel crosses the fabric just outside the body's x=0 face.
    // Its outward normal points towards the body. The common exterior is uphill.
    const std::array panel{lv::Vec3{-.1f,-.1f,-.1f},lv::Vec3{-.1f,-.1f,.1f},lv::Vec3{.1f,.1f,0}};
    const std::array layers{GarmentContactSurface(std::array{0u,1u,2u},panel)};
    const std::array faces{std::array{0u,1u,2u},std::array{4u,2u,3u}};
    const std::array roots{0u,1u,2u,3u,0u};
    std::vector<std::vector<std::uint32_t>> fan(roots.size());
    for (std::uint32_t i=0;i<faces.size();++i) {
        for (const auto v:faces[i]) { fan[roots[v]].push_back(i); }
    }
    for (const bool layered:{false,true}) {
        const float x=layered ? .002f : -.0015f;
        std::array<lv::Vertex,5> cloth{};
        cloth[0].Position={x,-.014f,-.008f};
        cloth[1].Position={x,.008f,-.008f};
        cloth[2].Position={x,.008f,.008f};
        cloth[3].Position={x,-.014f,.008f};
        cloth[4]=cloth[0];
        const auto panelCrossings=[&] {
            std::array<lv::Vec3,5> points;
            std::ranges::transform(cloth,points.begin(),[](const auto& v){return ToPoint(v.Position);});
            const GarmentContactSurface outer(std::array{0u,1u,2u,4u,2u,3u},points);
            return outer.Intersections(layers.front()).CrossingCount;
        };
        if (layered) { test::Check(panelCrossings()>0,"the inclined panel initially crosses the fabric"); }
        const auto inner=std::span(layers).first(layered ? 1 : 0);
        const auto initial=cloth;
        ResolveClothMeshContacts(cloth,{},faces,roots,fan,{},.006f,&body,inner);
        test::Check(cloth[0].Position==cloth[4].Position,"render contact preserves duplicated seam positions");
        test::Check(std::ranges::all_of(cloth,[](const auto& v) { return v.Position[0]>=-.00005f; }),
                    "both face interiors and their corners clear the flat wearer within the refinement tolerance");
        if (layered) { test::Check(panelCrossings()==0,"correcting the wearer clears the inner panel on both sides of a seam"); }

        // Interleave disconnected panels so neighbouring faces of a seam can
        // land in different query batches. Each must match the single panel.
        constexpr std::uint32_t copies=160;
        std::vector<lv::Vertex> batch;
        std::vector<std::uint32_t> seams;
        std::vector<std::array<std::uint32_t,3>> triangles;
        std::vector<std::vector<std::uint32_t>> incident(copies*roots.size());
        for (std::uint32_t i=0;i<copies;++i) {
            batch.insert(batch.end(),initial.begin(),initial.end());
            for (const auto root:roots) { seams.push_back(static_cast<std::uint32_t>(i*roots.size()+root)); }
        }
        for (const auto& face:faces) {
            for (std::uint32_t i=0;i<copies;++i) {
                auto shifted=face;
                for (auto& corner:shifted) {
                    corner+=static_cast<std::uint32_t>(i*roots.size());
                    incident[seams[corner]].push_back(static_cast<std::uint32_t>(triangles.size()));
                }
                triangles.push_back(shifted);
            }
        }
        GarmentContactSurface dense(cube.Indices,skin);
        dense.PrepareDenseContact();
        ResolveClothMeshContacts(batch,{},triangles,seams,incident,{},.006f,&dense,inner);
        bool matches=true;
        for (std::size_t i=0;i<batch.size();++i) { matches&=batch[i].Position==cloth[i%cloth.size()].Position; }
        test::Check(matches,"batched contact preserves the isolated panel solution at every seam");
    }
}

void ArmIKWithClothing() {
    lv::Scene scene;
    const auto model=lv::MakeHumanModel(lv::HumanPreset::Female);
    const auto wearer=scene.AddModel(model,{{2,0,-1}});
    lv::GarmentSpec shirt;
    shirt.Style=lv::GarmentStyle::FittedTee;
    lv::AssetRegistry assets;
    shirt.Source=assets.LoadModel(std::filesystem::path(MINVEX_GARMENT_FIXTURE_DIR)/lv::GarmentSourceFilename(shirt.Style));
    shirt.Fit.SimulateCloth=false;
    const auto clothing=scene.WearGarment(wearer,shirt);
    auto& player=scene.GetAnimation(wearer);
    const auto& skeleton=player.Model()->Skeleton;
    lv::TwoBoneIKTarget arm;
    arm.Root=lv::FindSkeletonJoint(skeleton,"UpperArm.L");
    arm.Middle=lv::FindSkeletonJoint(skeleton,"Forearm.L");
    arm.Tip=lv::FindSkeletonJoint(skeleton,"Palm.L");
    const auto rest=scene.EvaluatePose(wearer);
    const auto shoulder=rest.Global[arm.Root].TransformPoint({});
    const auto world=scene.GetWorldTransform(wearer);
    const auto target=world.TransformPoint({shoulder.X+.18f,shoulder.Y-.23f,shoulder.Z+.24f});
    arm.Target=world.InverseAffine().TransformPoint(target);
    arm.Pole=lv::Vec3{shoulder.X+.28f,shoulder.Y-.35f,shoulder.Z};
    player.SetIKTargets(std::array{arm});
    const auto hand=scene.EvaluatePose(wearer).Global[arm.Tip];
    const auto actual=world.TransformPoint(hand.TransformPoint({}));
    test::Check(std::hypot(actual.X-target.X,actual.Y-target.Y,actual.Z-target.Z)<1e-5f &&
                scene.EvaluatePose(clothing).Global.at(arm.Tip).Elements==hand.Elements,
                "the wearer and garment share the solved hand pose under a world transform");
    player.ClearIKTargets();
    test::Check(scene.EvaluatePose(clothing).Global.at(arm.Tip).Elements==rest.Global[arm.Tip].Elements,
                "clearing IK restores the original pose on the garment");

    // Simulated cloth publishes world vertices and does not own a skin.
    // Compare it against an identical wearer driven by a captured pose.
    shirt.Fit.SimulateCloth=true;
    scene.SetGarment(clothing,shirt);
    const auto other=scene.AddModel(model,{{2,0,-1}});
    const auto otherShirt=scene.WearGarment(other,shirt);
    scene.GetAnimation(wearer).SetIKTargets(std::array{arm});
    scene.GetAnimation(other).ApplyPose(scene.GetAnimation(wearer).CapturePose());
    scene.UpdateCloth(1./60);
    const auto a=scene.GetClothSurface(clothing),b=scene.GetClothSurface(otherShirt);
    test::Check(a && b && !a->Vertices.empty() &&
                std::ranges::equal(a->Vertices,b->Vertices,{},&lv::Vertex::Position,&lv::Vertex::Position),
                "simulated cloth sees the same IK pose as an explicit snapshot");
}

void MovingGarmentWithDistantBox() {
    lv::Scene scene;
    lv::AssetRegistry assets;
    const auto model=lv::MakeHumanModel(lv::HumanPreset::Female);
    lv::GarmentSpec shirt;
    shirt.Style=lv::GarmentStyle::FittedTee;
    shirt.Source=assets.LoadModel(std::filesystem::path(MINVEX_GARMENT_FIXTURE_DIR)/lv::GarmentSourceFilename(shirt.Style));
    const std::array wearers{scene.AddModel(model),scene.AddModel(model)};
    const std::array garments{scene.WearGarment(wearers[0],shirt),scene.WearGarment(wearers[1],shirt)};
    lv::ClothEnvironment environment;
    scene.SetClothEnvironment(garments[0],environment);
    environment.Boxes.push_back({{50,50,50},{51,51,51}});
    scene.SetClothEnvironment(garments[1],environment);
    const auto reference=scene.EvaluatePose(wearers[0]);
    test::Check(scene.GetClothRenderMeshRefinement(),"new scenes refine contacts on the rendered garment by default");
    for (int frame=1;frame<=8;++frame) {
        if (frame==4) { scene.SetClothRenderMeshRefinement(false); }
        if (frame==7) { scene.SetClothRenderMeshRefinement(true); }
        lv::PoseAsset pose;
        pose.SkeletonSignature=model->Skeleton.Signature;
        RotateInReferenceSpace(pose,model->Skeleton,reference,"UpperArm.R",{0,0,1},6.f*frame);
        for (auto wearer:wearers) { scene.GetAnimation(wearer).ApplyPose(pose); }
        scene.UpdateCloth(1.0/60);
        const auto a=scene.GetClothSurface(garments[0]), b=scene.GetClothSurface(garments[1]);
        test::Check(a && b && !a->Vertices.empty() && std::ranges::equal(a->Vertices,b->Vertices,{},&lv::Vertex::Position,&lv::Vertex::Position),
                    "moving garments have the same published surface with or without a distant box");
    }
}

void BentLegContact(lv::GarmentStyle style,const char* source=nullptr) {
    lv::Scene scene;
    const auto body = lv::MakeHumanModel(lv::HumanPreset::Female);
    const auto human = scene.AddModel(body);
    lv::GarmentSpec spec;
    spec.Style = style;
    lv::AssetRegistry assets;
    const bool skirt=style==lv::GarmentStyle::PleatedSkirt;
    lv::ObjectId top=lv::NoObject;
    if (skirt) {
        lv::GarmentSpec shirt;
        shirt.Style=lv::GarmentStyle::FittedTee;
        shirt.Source=assets.LoadModel(std::filesystem::path(MINVEX_GARMENT_FIXTURE_DIR)/lv::GarmentSourceFilename(shirt.Style));
        top=scene.WearGarment(human,shirt);
        source=lv::GarmentSourceFilename(style);
    }
    if (source) { spec.Source=assets.LoadModel(std::filesystem::path(MINVEX_GARMENT_FIXTURE_DIR)/source); }
    const auto worn = scene.WearGarment(human,spec);
    lv::ObjectId shoes=lv::NoObject;
    if (style==lv::GarmentStyle::WideLegJeans) {
        lv::GarmentSpec sneaker;
        sneaker.Style=lv::GarmentStyle::Sneaker;
        sneaker.Source=assets.LoadModel(std::filesystem::path(MINVEX_GARMENT_FIXTURE_DIR)/lv::GarmentSourceFilename(sneaker.Style));
        shoes=scene.WearGarment(human,sneaker);
    }
    const auto reference = scene.EvaluatePose(human);
    for (unsigned frame = 1; frame <= 60; ++frame) {
        lv::PoseAsset pose;
        pose.SkeletonSignature = body->Skeleton.Signature;
        const auto amount = frame/60.f;
        for (const auto name : {"Hip.L","Hip.R"}) {
            RotateInReferenceSpace(pose,body->Skeleton,reference,name,{1,0,0},-80*amount);
        }
        for (const auto name : {"Shin.L","Shin.R"}) {
            RotateInReferenceSpace(pose,body->Skeleton,reference,name,{1,0,0},91*amount);
        }
        scene.GetAnimation(human).ApplyPose(pose);
        scene.UpdateCloth(1.0/60);
        if (shoes) {
            test::Check(scene.InspectGarmentLayerContact(worn,shoes).CrossingCount==0,
                        "denim cuffs clear the shoes through the sitting transition");
        }
    }
    for (unsigned frame = 0; frame < 60; ++frame) { scene.UpdateCloth(1.0/60); }
    const auto contact = scene.InspectGarmentContact(worn);
    const auto& mesh=scene.GetObject(worn).Model->Meshes.front().Primitives.front().Geometry;
    std::printf("Seated %s: %zu of %zu samples deeper than 1 mm, maximum %.3f mm\n",
                lv::GarmentName(style),contact.Penetrations.size(),contact.SampleCount,1000*contact.MaxDepth);
    test::Check(contact.SampleCount>mesh.Vertices.size() && contact.MaxDepth<.005f,
                "seated garment clears the thighs and pelvis");
    if (skirt) {
        const auto posed=scene.GetClothSurface(worn);
        test::Check(scene.InspectGarmentLayerContact(top,worn).CrossingCount==0,
                    "the seated shirt clears the visible skirt even when the shirt was equipped first");
        const auto& shirt=scene.GetObject(top).Model->Meshes.front().Primitives.front().Geometry;
        const auto seated=scene.GetClothSurface(top);
        const lv::detail::GarmentContactSurface lap(mesh,*posed);
        const auto hem=std::ranges::min_element(shirt.Vertices,{},[](const lv::Vertex& v){return v.Position[1];})->Position[1];
        std::vector<float> gaps;
        for (std::size_t i=0;i<shirt.Vertices.size();++i) {
            if (shirt.Vertices[i].Position[1]>hem+.012f) { continue; }
            const auto [x,y,z]=seated->Vertices[i].Position;
            const auto patch=lap.NearestPatch({x,y,z},.08f);
            gaps.push_back(patch ? std::hypot(x-patch->Surface.X,y-patch->Surface.Y,z-patch->Surface.Z) : .08f);
        }
        std::ranges::sort(gaps);
        test::Check(!gaps.empty() && gaps[gaps.size()*9/10]<.028f,
                    "the seated hem follows the pleats around the lap as well as clearing them");
        std::size_t tested=0,overstretched=0;
        for (std::size_t i=0;i<mesh.Indices.size();++i) {
            const auto a=mesh.Indices[i],b=mesh.Indices[i-i%3+(i+1)%3];
            const auto length=[&](const auto& vertices) {
                const auto p=vertices[a].Position,q=vertices[b].Position;
                return std::hypot(p[0]-q[0],p[1]-q[1],p[2]-q[2]);
            };
            const auto rest=length(mesh.Vertices);
            if (rest<.002f) { continue; }
            ++tested;
            overstretched+=length(posed->Vertices)>2*rest;
        }
        test::Check(tested>0 && overstretched*1000<tested,"the seated lap preserves the pleated panels' edge lengths");
    }
}

void GarmentLayers() {
    test::TemporaryDirectory files;
    lv::EditorDocument doc;
    const auto human = doc.CreateHuman(lv::HumanPreset::Male).Value();
    const auto file = files.File("garment-layer.obj");
    test::Write(file,"v -.1 2 .7\nv -.1 2 .9\nv .1 2 .9\nv .1 2 .7\nv 0 2 .8\n"
                     "f 1 2 5\nf 2 3 5\nf 3 4 5\nf 4 1 5\n");
    doc.ImportModel(file).Value();
    lv::Scene scene;
    const auto body = scene.AddModel(doc.GetScene().GetObject(human).Model);
    lv::GarmentSpec spec;
    spec.Style = lv::GarmentStyle::Custom;
    spec.Source = doc.Assets().front();
    spec.Fit.FollowBody = false;
    spec.Region = lv::GarmentRegion::Head;
    const auto& primitive = spec.Source->Meshes.front().Primitives.front().Geometry;
    for (std::size_t i = 0; i < primitive.Vertices.size(); ++i) {
        const auto& p = primitive.Vertices[i].Position;
        if (std::abs(p[0]) > .05f) { spec.CustomPins.push_back(static_cast<std::uint32_t>(i)); }
    }
    const auto inner = scene.WearGarment(body,spec);
    spec.OffsetMeters[1] = -.004f;
    const auto outer = scene.WearGarment(body,spec);
    lv::ClothEnvironment environment;
    environment.Gravity = {};
    scene.SetClothEnvironment(inner,environment);
    scene.SetClothEnvironment(outer,environment);
    const auto centerY = [&](lv::ObjectId garment) {
        const auto surface = scene.GetClothSurface(garment);
        const auto v = std::ranges::find_if(surface->Vertices,[](const lv::Vertex& vertex) { return std::abs(vertex.Position[0]) < .05f; });
        return v->Position[1];
    };
    scene.UpdateCloth(1.0/60);
    test::Check(centerY(outer) < centerY(inner),"layer contact can remain disabled for independent garments");
    test::Check(scene.InspectGarmentLayerContact(inner,outer).CrossingCount == 0,
                "parallel surfaces do not count as layer crossings");
    environment.CollideWithInnerGarments = true;
    scene.SetClothEnvironment(outer,environment);
    scene.UpdateCloth(1.0/60);
    test::Check(centerY(outer) >= centerY(inner)+.015f && test::Near(centerY(inner),2),
                "outer cloth separates from a previous inner snapshot while the inner garment remains in place");
    scene.ResetCloth(inner);
    scene.ResetCloth(outer);
    environment.ShareLayerCorrection = true;
    scene.SetClothEnvironment(outer,environment);
    lv::ClothUpdateTiming timing;
    scene.UpdateCloth(1.0/120,timing);
    test::Check(centerY(outer) > 1.996f && centerY(inner) < 2.f,
                "shared layer contact moves the free vertices on both garments in one substep");
    test::Check(scene.GetClothMotion(inner)->PeakPublishedDisplacement > 0 &&
                scene.GetClothMotion(outer)->PeakPublishedDisplacement > 0 && timing.LayerCollisionMs > 0,
                "published displacement and layer timing include shared correction");
    spec.Fit.SimulateCloth = false;
    spec.RotationDegrees[2] = 90;
    spec.OffsetMeters = {2,2,0};
    const auto crossing = scene.WearGarment(body,spec);
    const auto report = scene.InspectGarmentLayerContact(inner,crossing);
    test::Check(report.CrossingCount > 0 && !report.Crossings.empty() &&
                report.CrossingCount == scene.InspectGarmentLayerContact(crossing,inner).CrossingCount,
                "posed and simulated triangle crossings are reported in either order");
    test::Rejects([&] { scene.InspectGarmentLayerContact(inner,inner); },"layer inspection rejects a repeated garment ID");
}

void FitAndPersistence() {
    test::TemporaryDirectory files;
    lv::EditorDocument doc;
    const auto human = doc.CreateHuman(lv::HumanPreset::Female).Value();
    const auto& scene = doc.GetScene();
    lv::GarmentSpec spec;
    spec.Style = lv::GarmentStyle::CrewNeckTee;
    spec.Fit.Size = -1;
    const auto shirt = doc.WearGarment(human,spec).Value();
    const auto small = scene.GetObject(shirt).Model;
    spec.Fit.Size = 2.5f;
    doc.SetGarment(shirt,spec).Value();
    const auto large = scene.GetObject(shirt).Model;
    test::Check(large->ModelBounds.Max.Z-large->ModelBounds.Min.Z > small->ModelBounds.Max.Z-small->ModelBounds.Min.Z,
                "fractional size increases garment depth");
    auto request = lv::HumanMeasurements{};
    request.ChestCm = 111;
    doc.SetHumanMeasurements(human,request).Value();
    const auto refit = scene.GetObject(shirt).Model;
    test::Check(refit->Garment->Spec.Fit == spec.Fit && refit->Garment->Body == scene.GetObject(human).Model &&
                refit->ModelBounds.Max.Z > large->ModelBounds.Max.Z,"changing chest measurement refits the same garment and preserves size");
    doc.Undo().Value();
    test::Check(scene.GetObject(shirt).Model == large && bool(scene.GetClothSurface(shirt)),"undo restores garment geometry and cloth");
    doc.Redo().Value();
    test::Check(scene.GetObject(shirt).Model == refit && bool(scene.GetClothSurface(shirt)),"redo restores the refitted garment");

    lv::GarmentSpec shoeSpec;
    shoeSpec.Style = lv::GarmentStyle::Sneaker;
    shoeSpec.Fit.ShoeLengthMm = 230;
    shoeSpec.Fit.FollowBody = false;
    const auto shoes = doc.WearGarment(human,shoeSpec).Value();
    const auto smallShoe = scene.GetObject(shoes).Model;
    shoeSpec.Fit.ShoeLengthMm = 290;
    doc.SetGarment(shoes,shoeSpec).Value();
    const auto largeShoe = scene.GetObject(shoes).Model;
    test::Check(test::Near(smallShoe->Garment->FittedShoeLengthMm,230) &&
                test::Near(largeShoe->Garment->FittedShoeLengthMm,290) &&
                largeShoe->ModelBounds.Max.Z > smallShoe->ModelBounds.Max.Z+.05f,"shoe size adjusts length in millimeters");
    shoeSpec.Fit.ShoeLengthMm = 230;
    shoeSpec.Fit.FollowBody = true;
    doc.SetGarment(shoes,shoeSpec).Value();
    const auto& adapted = scene.GetObject(shoes).Model->Garment->FitReport;
    test::Check(adapted.BodyAdapted && test::Near(adapted.Requested.ShoeLengthMm,230) &&
                test::Near(adapted.ShoeLengthAfterGradingMm,230) && adapted.AppliedShoeLengthMm > 230 &&
                adapted.ShoeLengthIncreasedForClearance,"foot clearance reports requested and applied lengths separately");
    shoeSpec.Fit.FollowBody = false;
    shoeSpec.Fit.LengthPercent = 110;
    doc.SetGarment(shoes,shoeSpec).Value();
    const auto& fixed = scene.GetObject(shoes).Model->Garment->FitReport;
    test::Check(!fixed.BodyAdapted && test::Near(fixed.ShoeLengthAfterGradingMm,253) &&
                test::Near(fixed.AppliedShoeLengthMm,253) && !fixed.ShoeLengthIncreasedForClearance,
                "fixed fitting retains deliberate grading without applying body clearance");

    const auto file = files.File("aligned-garment.obj");
    test::Write(file,"v -.19 .93 .15\nv .19 .93 .15\nv -.19 1.22 .16\nv .19 1.22 .16\n"
                     "vt 0 0\nvt 1 0\nvt 0 1\nvt 1 1\nf 1/1 2/2 3/3\nf 2/2 4/4 3/3\n");
    const auto sourceId = doc.ImportModel(file).Value();
    const auto library = doc.Assets().front();
    lv::GarmentSpec custom;
    custom.Style = lv::GarmentStyle::Custom;
    custom.Source = library;
    custom.ReferenceBody = lv::HumanPreset::Female;
    custom.OffsetMeters = {0,.01f,.015f};
    custom.CustomPins = {2,3};
    const auto customId = doc.WearGarment(human,custom).Value();
    const auto fittedCustom = scene.GetObject(customId).Model;
    test::Check(bool(scene.GetClothSurface(customId)) && fittedCustom->Garment->Spec.Source == library,
                "future imported cloth reuses the authored UVs and accepts chosen pins");
    custom.CustomPins = {0,0};
    test::Check(!doc.SetGarment(customId,custom) && scene.GetObject(customId).Model == fittedCustom &&
                bool(scene.GetClothSurface(customId)),"invalid custom pin edits preserve the previous instance");
    const auto revised = test::Replace(test::Read(file),"v .19 1.22 .16","v .19 1.22 .19");
    test::Write(file,revised);
    doc.ReimportModel(sourceId).Value();
    test::Check(scene.GetObject(customId).Model->Garment->Spec.Source == doc.Assets().front() &&
                scene.GetObject(customId).Model != fittedCustom && bool(scene.GetClothSurface(customId)),
                "reimport refits dependent custom garments and restores the fabric binding");
    const auto foot = lv::FindSkeletonJoint(largeShoe->Skeleton,"Foot.L");
    auto footPose = largeShoe->Skeleton.Joints[foot].ReferenceLocal;
    footPose.Position.Y += .11f;
    doc.SetJointPose(human,foot,footPose).Value();
    test::Check(scene.EvaluatePose(shoes).Global[foot].Elements == scene.EvaluatePose(human).Global[foot].Elements,
                "fitted shoes follow the feet of the same figure");
    doc.UpdateGarmentPreview(1.0/30).Value();

    const auto path = files.File("fitted.mvxscene.json");
    doc.Save(path).Value();
    lv::EditorDocument restored;
    restored.Open(path).Value();
    const auto& world = restored.GetScene();
    const auto ids = world.ObjectIds();
    const auto& reopenedShirt = world.GetObject(ids.at(1));
    const auto& reopenedCustom = world.GetObject(ids.at(3));
    test::Check(reopenedShirt.Parent == ids.at(0) && reopenedShirt.Model->Garment->Spec.Fit == spec.Fit &&
                bool(world.GetClothSurface(reopenedShirt.Id)),"scene round trip restores generated clothing and fabric binding");
    test::Check(reopenedCustom.Model->Garment->Spec.CustomPins == std::vector<std::uint32_t>{2,3} &&
                reopenedCustom.Model->Garment->Spec.OffsetMeters == custom.OffsetMeters &&
                restored.Assets().size() == 1 && bool(world.GetClothSurface(reopenedCustom.Id)),
                "scene round trip restores a future imported garment source and pin recipe");
    test::Check(!reopenedShirt.Model->Garment->Spec.Fit.FollowPose,
                "legacy recipe leaves the pose guide in its inherited mode");

    spec.Fit.FollowBody = false;
    doc.SetGarment(shirt,spec).Value();
    const auto fixedPattern = scene.GetObject(shirt).Model;
    spec.Fit.FollowPose = true;
    doc.SetGarment(shirt,spec).Value();
    const auto guided = scene.GetObject(shirt).Model;
    const auto& fixedVertices = fixedPattern->Meshes.front().Primitives.front().Geometry.Vertices;
    const auto& guidedVertices = guided->Meshes.front().Primitives.front().Geometry.Vertices;
    test::Check(!guided->Garment->FitReport.BodyAdapted &&
                std::ranges::equal(fixedVertices,guidedVertices,{},&lv::Vertex::Position,&lv::Vertex::Position),
                "the pose guide leaves the fixed pattern's rest vertices unchanged");
    doc.Save(path).Value();
    const auto saved = test::Read(path);
    test::Check(saved.find("\"version\": 24") != std::string::npos,
                "explicit pose following uses the v24 archive");
    restored.Open(path).Value();
    const auto& v24Shirt = world.GetObject(world.ObjectIds().at(1));
    test::Check(v24Shirt.Model->Garment->Spec.Fit == spec.Fit && world.GetClothSurface(v24Shirt.Id),
                "v24 restores fixed patterns with independently enabled pose following");
    test::Check(v24Shirt.Model->Garment->Spec.Fit.Fabric==lv::GarmentFabric::Standard,
                "legacy garment recipes retain their standard material");
    spec.Fit.FollowBody=true;
    spec.Fit.Fabric=lv::GarmentFabric::BodyHugging;
    doc.SetGarment(shirt,spec).Value();
    doc.Save(path).Value();
    restored.Open(path).Value();
    const auto& close=world.GetObject(world.ObjectIds().at(1));
    test::Check(test::Read(path).find("\"version\": 30")!=std::string::npos &&
                close.Model->Garment->Spec.Fit==spec.Fit && world.GetClothSurface(close.Id),
                "v30 restores a body-hugging garment and its simulation");
    test::Write(path,test::Replace(test::Read(path),"\"version\": 30","\"version\": 24"));
    test::Check(!restored.Open(path),"a v24 scene cannot silently change its garment fabric");
}

void IndependentOutfitCloth() {
    lv::Scene scene;
    const auto body=lv::MakeHumanModel(lv::HumanPreset::Male);
    const auto a=scene.AddModel(body);
    const auto b=scene.AddModel(body,{{2,0,0}});
    const auto first=scene.WearGarment(a,{});
    const auto second=scene.WearGarment(b,{});
    scene.UpdateCloth(1./60);
    const auto pinned=scene.GetClothSurface(first);
    const auto before=scene.GetClothSurface(second);
    const auto revision=before->Revision;
    scene.UpdateOutfitCloth(b,0);
    test::Check(scene.GetClothSurface(second)==before && before->Revision==revision,"zero outfit delta is a no-op");
    scene.UpdateOutfitCloth(b,1./60);
    test::Check(scene.GetClothSurface(second)->Revision>revision,"selected outfit advances");
    scene.SetTransform(b,{{4,0,0}});
    scene.ResetOutfitCloth(b);
    test::Check(scene.GetClothSurface(second)->WorldBounds.Min.X>2.5f &&
                scene.GetClothMotion(second)->PeakSpeed==0,"reset follows the moved wearer and clears momentum");
    test::Check(scene.GetClothSurface(first)==pinned,"changing the second outfit preserves the first surface");
    test::Rejects([&]{scene.ResetOutfitCloth(second);},"garment is not a wearer");
    test::Rejects([&]{scene.UpdateOutfitCloth(b,-1);},"outfit delta cannot be negative");
}

void RefitPreservesClothPins() {
    lv::Scene scene;
    const auto human=scene.AddModel(lv::MakeHumanModel(lv::HumanPreset::Female));
    lv::GarmentSpec spec;
    spec.Style=lv::GarmentStyle::CrewNeckTee;
    const auto shirt=scene.WearGarment(human,spec);
    const auto& model=*scene.GetObject(shirt).Model;
    const auto pins=model.Garment->Pins;
    const auto original=scene.GetClothSurface(shirt);
    std::vector<lv::Vec3> targets;
    for (const auto pin:pins) {
        const auto p=original->Vertices[pin].Position;
        targets.push_back({p[0],p[1]+.02f,p[2]});
    }
    scene.SetClothPinTargets(shirt,targets);
    spec.Fit.Size=1;
    scene.SetGarment(shirt,spec);
    scene.UpdateCloth(1.0/60);
    const auto refitted=scene.GetClothSurface(shirt);
    for (std::size_t i=0;i<pins.size();++i) {
        const auto p=refitted->Vertices[pins[i]].Position;
        if (test::Near(p[0],targets[i].X) && test::Near(p[1],targets[i].Y) && test::Near(p[2],targets[i].Z)) { continue; }
        test::Check(false,"resizing a fitted garment preserves explicit cloth pin targets");
        return;
    }
    test::Check(!pins.empty(),"resizing a fitted garment preserves explicit cloth pin targets");
}

// A UV island may duplicate positions, but both cuffs and the neckline (or
// the waistband and both hems) must belong to one piece of cloth.
bool JoinedPanels(const lv::MeshData& mesh,bool shorts) {
    std::vector<std::uint32_t> parent(mesh.Vertices.size());
    std::iota(parent.begin(),parent.end(),0);
    const auto root=[&](std::uint32_t i) {
        while (parent[i]!=i) { parent[i]=parent[parent[i]]; i=parent[i]; }
        return i;
    };
    std::map<std::array<float,3>,std::uint32_t> vertices;
    for (std::uint32_t i=0;i<parent.size();++i) {
        parent[i]=vertices.try_emplace(mesh.Vertices[i].Position,i).first->second;
    }
    for (std::size_t t=0;t<mesh.Indices.size();t+=3) {
        const auto a=root(mesh.Indices[t]);
        parent[root(mesh.Indices[t+1])]=a;
        parent[root(mesh.Indices[t+2])]=a;
    }
    const auto component=[&](auto score) {
        const auto it=std::ranges::max_element(mesh.Vertices,{},score);
        return root(static_cast<std::uint32_t>(it-mesh.Vertices.begin()));
    };
    if (shorts) {
        const auto waist=component([](const auto& v){ return v.Position[1]; });
        return std::ranges::all_of(parent,[&](auto i){ return root(i)==waist; });
    }
    const auto hem=component([](const auto& v){return -v.Position[1]-.15f*std::abs(v.Position[0]);});
    return hem==component([](const auto& v){return v.Position[0];}) &&
           hem==component([](const auto& v){return -v.Position[0];});
}

void AuthoredWardrobe() {
    const std::filesystem::path sources=MINVEX_GARMENT_FIXTURE_DIR;
    lv::AssetRegistry registry;
    lv::Scene scene;
    const auto body = scene.AddModel(lv::MakeHumanModel(lv::HumanPreset::Male));
    for (auto i=0u;i<static_cast<unsigned>(lv::GarmentStyle::Custom);++i) {
        lv::GarmentSpec spec;
        spec.Style=static_cast<lv::GarmentStyle>(i);
        spec.Source=registry.LoadModel(sources/lv::GarmentSourceFilename(spec.Style));
        const auto id=scene.WearGarment(body,spec);
        const auto& fitted=*scene.GetObject(id).Model;
        const auto& original=spec.Source->Meshes.front().Primitives.front().Geometry;
        const auto& render=fitted.Meshes.front().Primitives.front().Geometry;
        const auto copies=lv::GetGarmentRegion(spec.Style)==lv::GarmentRegion::Footwear ? 2u : 1u;
        test::Check(fitted.Garment->Spec.Source==spec.Source && render.Vertices.size()==copies*original.Vertices.size() &&
                    render.Indices.size()<=copies*original.Indices.size() && render.Indices.size()>copies*original.Indices.size()*4/5,
                    "catalog preserves the authored vertices and exterior topology");
        const auto sameUV=std::equal(original.Vertices.begin(),original.Vertices.end(),render.Vertices.begin(),
                                    [](const auto& a,const auto& b) { return a.TexCoord==b.TexCoord; });
        const auto sameImages=fitted.Images.size()==spec.Source->Images.size() &&
            std::equal(fitted.Images.begin(),fitted.Images.end(),spec.Source->Images.begin(),
                       [](const auto& a,const auto& b) { return a.Width==b.Width && a.Height==b.Height && a.Rgba==b.Rgba; });
        const auto& material=fitted.Materials.front();
        const auto& originalMaterial=spec.Source->Materials.front();
        test::Check(sameUV && sameImages && material.BaseColorTexture==originalMaterial.BaseColorTexture &&
                     material.NormalTexture==originalMaterial.NormalTexture &&
                     material.MetallicRoughnessTexture==originalMaterial.MetallicRoughnessTexture,
                    "catalog fitting preserves original UVs and texture maps");
        if (lv::IsFabricGarment(spec.Style)) {
            const auto proxy=fitted.Garment->SimulationMesh;
            const auto before=scene.GetClothSurface(id);
            scene.UpdateCloth(1.0/60);
            const auto after=scene.GetClothSurface(id);
            test::Check(proxy && proxy->Geometry.Vertices.size()<lv::MaxClothVertices &&
                        proxy->Geometry.Indices.size()/3<lv::MaxClothTriangles &&
                        proxy->Attachments.size()==render.Vertices.size() &&
                        before && after && before->Vertices.size()==render.Vertices.size() &&
                        after->Revision>before->Revision && after->Vertices.back().TexCoord==render.Vertices.back().TexCoord,
                        "cloth advances a lightweight proxy and publishes the original UV topology");
            if (lv::GetGarmentRegion(spec.Style)==lv::GarmentRegion::UpperBody || spec.Style==lv::GarmentStyle::GymShorts) {
                const bool shorts=spec.Style==lv::GarmentStyle::GymShorts;
                test::Check(JoinedPanels(render,shorts) && JoinedPanels(proxy->Geometry,shorts),
                            "sleeves or trouser legs are sewn into both the visible and simulated garment");
                test::Check(material.MetallicFactor==0 && material.RoughnessFactor>=.6f,
                            "cotton and nylon use a rough dielectric surface");
                std::map<std::array<float,3>,std::size_t> seams;
                bool continuous=true,hasSeams=false;
                for (std::size_t vertex=0;vertex<original.Vertices.size();++vertex) {
                    const auto [same,inserted]=seams.try_emplace(original.Vertices[vertex].Position,vertex);
                    if (inserted) { continue; }
                    const auto previous=same->second;
                    hasSeams=true;
                    continuous &= render.Vertices[previous].Joints==render.Vertices[vertex].Joints &&
                                  after->Vertices[previous].Position==after->Vertices[vertex].Position;
                }
                test::Check(hasSeams && continuous,"authored UV seams stay closed through fitting and cloth deformation");
                if (shorts || spec.Style==lv::GarmentStyle::CrewNeckTee) {
                    const auto meanHemHeight=[&](lv::Vec3 gravity) {
                        lv::ClothEnvironment environment;
                        environment.Gravity=gravity;
                        scene.SetClothEnvironment(id,environment);
                        scene.ResetCloth(id);
                        for (int frame=0;frame<18;++frame) { scene.UpdateCloth(1.0/60); }
                        const auto posed=scene.GetClothSurface(id);
                        const float bottom=fitted.ModelBounds.Min.Y+.025f;
                        double sum=0;
                        std::size_t count=0;
                        for (std::size_t j=0;j<render.Vertices.size();++j) {
                            if (render.Vertices[j].Position[1]>bottom) { continue; }
                            sum+=posed->Vertices[j].Position[1];
                            ++count;
                        }
                        return sum/count;
                    };
                    const auto weightless=meanHemHeight({});
                    const auto hanging=meanHemHeight(lv::ClothEnvironment{}.Gravity);
                    test::Check(hanging+.0001<weightless,"the free hem hangs lower under gravity in the same body pose");
                }
            }
        }
        scene.RemoveObject(id);
    }

    test::TemporaryDirectory files;
    lv::EditorDocument doc;
    const auto human=doc.CreateHuman(lv::HumanPreset::Female).Value();
    lv::GarmentSpec spec;
    spec.Style=lv::GarmentStyle::Hoodie;
    spec.Source=registry.LoadModel(sources/lv::GarmentSourceFilename(spec.Style));
    spec.OffsetMeters={.001f,.002f,.003f};
    doc.WearGarment(human,spec).Value();
    const auto path=files.File("authored-outfit.mvxscene.json");
    doc.Save(path).Value();
    lv::EditorDocument reopened;
    reopened.Open(path).Value();
    const auto& restored=reopened.GetScene();
    const auto id=restored.ObjectIds().at(1);
    const auto data=restored.GetObject(id).Model->Garment;
    test::Check(data->Spec.Style==spec.Style && data->Spec.Source &&
                data->Spec.Source->ContentHash==spec.Source->ContentHash && data->Spec.OffsetMeters==spec.OffsetMeters &&
                data->SimulationMesh && restored.GetClothSurface(id),"scene round trip restores the named style and the original GLB recipe");
}

void ImportedGarmentProportions() {
    const std::filesystem::path catalog=MINVEX_GARMENT_FIXTURE_DIR;
    lv::AssetRegistry assets;
    const auto body=lv::MakeHumanModel(lv::HumanPreset::Female);
    lv::GarmentSpec spec;
    spec.Style=lv::GarmentStyle::PleatedSkirt;
    spec.Source=assets.LoadModel(catalog/lv::GarmentSourceFilename(spec.Style));
    const auto supplied=lv::MakeGarmentModel(body,spec);
    const auto variant=[&](lv::Vec3 scale) {
        auto copy=std::make_shared<lv::ModelAsset>(*spec.Source);
        copy->SourcePath="imported.glb";
        copy->Parts.front().Transform=lv::Mat4::Scale(scale)*copy->Parts.front().Transform;
        auto recipe=spec;
        recipe.Source=std::move(copy);
        return lv::MakeGarmentModel(body,recipe);
    };
    const auto resized=variant({2,2,2});
    const auto& original=supplied->Meshes.front().Primitives.front().Geometry;
    const auto& renamed=resized->Meshes.front().Primitives.front().Geometry;
    test::Check(original.Indices==renamed.Indices &&
        std::ranges::equal(original.Vertices,renamed.Vertices,[](const auto& a,const auto& b) {
            return a.Position==b.Position && a.Joints==b.Joints && a.Weights==b.Weights;
        }),"renaming a static source and changing its units preserves the fit and wear openings");
    const auto mini=variant({1,.6f,1}),maxi=variant({1,1.6f,1});
    const auto& shortBounds=mini->ModelBounds;
    const auto& longBounds=maxi->ModelBounds;
    test::Check(shortBounds.Min.Y>longBounds.Min.Y+.25f && std::abs(shortBounds.Max.Y-longBounds.Max.Y)<.03f,
                "source proportions change skirt length while the waistband stays on the pelvis");
    const auto& skin=body->Skins.front();
    const auto followsShin=[&](const lv::Vertex& v) {
        for (std::size_t i=0;i<v.Joints.size();++i) {
            const auto& name=body->Skeleton.Joints[skin.Joints[v.Joints[i]]].Name;
            if (v.Weights[i]>.25f && (name=="Shin.L" || name=="Shin.R")) { return true; }
        }
        return false;
    };
    test::Check(std::ranges::any_of(maxi->Garment->SimulationMesh->Geometry.Vertices,followsShin) &&
                std::ranges::none_of(mini->Garment->SimulationMesh->Geometry.Vertices,followsShin),
                "only a skirt extending below the knees needs calf motion");
    auto fitted=spec;
    fitted.Fit.Fabric=lv::GarmentFabric::BodyHugging;
    const auto close=lv::MakeGarmentModel(body,fitted);
    const auto width=[](const auto& model){return model->ModelBounds.Max.X-model->ModelBounds.Min.X;};
    test::Check(width(close)<width(supplied)-.05f && close->Garment->Fabric.StretchCompliance<supplied->Garment->Fabric.StretchCompliance &&
                std::abs(close->ModelBounds.Min.Y-supplied->ModelBounds.Min.Y)<.025f,
                "the body-hugging preset removes flare while retaining the cut length");
    auto shape=body->Human->Measurements;
    shape.HipsCm+=8;
    const auto wider=lv::MakeGarmentModel(lv::MakeHumanModel(lv::HumanPreset::Female,shape),fitted);
    test::Check(width(wider)>width(close)+.01f,"a fitted skirt follows measured hip width");
    fitted.Fit.FollowBody=false;
    test::Rejects([&]{lv::MakeGarmentModel(body,fitted);},"the fitted fabric requires body grading");
    spec.Style=lv::GarmentStyle::Sneaker;
    spec.Source=assets.LoadModel(catalog/lv::GarmentSourceFilename(spec.Style));
    const auto shoe=variant({1,1,1}),boot=variant({1,1.8f,1});
    const auto& vertices=boot->Meshes.front().Primitives.front().Geometry.Vertices;
    test::Check(boot->ModelBounds.Max.Y>shoe->ModelBounds.Max.Y+.06f &&
                std::ranges::any_of(vertices,followsShin) &&
                std::ranges::none_of(vertices,[&](const auto& v) { return v.Position[1]<.02f && followsShin(v); }),
                "a tall shaft follows the shin while the sole stays on the foot");
}

void StructuredCollars() {
    lv::AssetRegistry assets;
    const std::filesystem::path catalog=MINVEX_GARMENT_FIXTURE_DIR;
    for (const auto preset:{lv::HumanPreset::Female,lv::HumanPreset::Male}) {
        auto body=lv::MakeHumanModel(preset);
        lv::Scene scene;
        scene.SetClothRenderMeshRefinement(false);
        const auto wearer=scene.AddModel(body);
        for (const auto [style,file]:{std::pair{lv::GarmentStyle::DressShirt,"black-dress-shirt.glb"},
                                     std::pair{lv::GarmentStyle::CrewNeckTee,"low-poly-blue-polo-shirt.glb"}}) {
            lv::GarmentSpec spec;
            spec.Style=style;
            spec.Source=assets.LoadModel(catalog/file);
            const auto top=scene.WearGarment(wearer,spec);
            const auto& fitted=*scene.GetObject(top).Model;
            test::Check(fitted.Materials.front().DoubleSided==spec.Source->Materials.front().DoubleSided,
                        "fitted cloth respects the author's treatment of back faces");
            const auto& mesh=fitted.Meshes.front().Primitives.front().Geometry;
            const auto& binds=fitted.Garment->SimulationMesh->Attachments;
            const auto rest=lv::ComposePose(body->Skeleton,lv::ReferencePoseBuffer(body->Skeleton));
            const auto neck=rest.Global[lv::FindSkeletonJoint(body->Skeleton,"Neck")].TransformPoint({});
            const auto height=body->ModelBounds.Max.Y-body->ModelBounds.Min.Y;
            for (std::size_t i=0;i<mesh.Vertices.size();++i) {
                if (binds[i].SkinFollow<.95f) { continue; }
                test::Check(mesh.Vertices[i].Position[2]-neck.Z<.092f*height,
                            "collar tips stay close to the wearer's neckline");
            }
            lv::PoseAsset arms;
            arms.SkeletonSignature=body->Skeleton.Signature;
            RotateInReferenceSpace(arms,body->Skeleton,rest,"UpperArm.L",{0,0,1},-73);
            RotateInReferenceSpace(arms,body->Skeleton,rest,"UpperArm.R",{0,0,1},73);
            RotateInReferenceSpace(arms,body->Skeleton,rest,"Forearm.L",{0,1,0},-67);
            scene.GetAnimation(wearer).ApplyPose(arms);
            scene.ResetCloth(top);
            for (int i=0;i<4;++i) { scene.UpdateCloth(1./60); }
            const auto surface=scene.GetClothSurface(top);
            const auto length=[](const auto& a,const auto& b) {
                return std::hypot(a[0]-b[0],a[1]-b[1],a[2]-b[2]);
            };
            unsigned collarEdges=0;
            float extra=0;
            for (std::size_t i=0;i<mesh.Indices.size();++i) {
                const auto a=mesh.Indices[i],b=mesh.Indices[i-i%3+(i+1)%3];
                if (std::min(binds[a].SkinFollow,binds[b].SkinFollow)<.95f) { continue; }
                const float change=length(surface->Vertices[a].Position,surface->Vertices[b].Position)-
                                   length(mesh.Vertices[a].Position,mesh.Vertices[b].Position);
                extra=std::max(extra,change);
                ++collarEdges;
            }
            test::Check(collarEdges>8 && extra<.012f,"collar folds retain their shape when sleeves move in preview");
            std::map<std::array<float,3>,std::array<float,3>> seams;
            bool closed=true;
            for (std::size_t i=0;i<mesh.Vertices.size();++i) {
                const auto& published=surface->Vertices[i].Position;
                const auto [seam,inserted]=seams.try_emplace(mesh.Vertices[i].Position,published);
                closed&=inserted || seam->second==published;
            }
            test::Check(closed,"coincident imported garment seams share their final preview position");
            scene.RemoveObject(top);
            scene.GetAnimation(wearer).ResetPose();
        }
    }
}

void ClothArmIKOrder() {
    lv::AssetRegistry assets;
    const std::filesystem::path catalog=MINVEX_GARMENT_FIXTURE_DIR;
    lv::Scene scene;
    scene.SetClothRenderMeshRefinement(false);
    const auto body=lv::MakeHumanModel(lv::HumanPreset::Male);
    const auto wearer=scene.AddModel(body);
    lv::GarmentSpec spec;
    spec.Style=lv::GarmentStyle::PleatedSkirt;
    spec.Source=assets.LoadModel(catalog/"long-maxi-skirt.glb");
    const auto lower=scene.WearGarment(wearer,spec);
    spec.Style=lv::GarmentStyle::DressShirt;
    spec.Source=assets.LoadModel(catalog/"black-dress-shirt.glb");
    const auto upper=scene.WearGarment(wearer,spec);
    const auto oldLower=scene.GetClothSurface(lower)->Revision;
    const auto oldUpper=scene.GetClothSurface(upper)->Revision;
    const auto& skeleton=body->Skeleton;
    const auto shoulder=lv::FindSkeletonJoint(skeleton,"UpperArm.L");
    const auto elbow=lv::FindSkeletonJoint(skeleton,"Forearm.L");
    const auto hand=lv::FindSkeletonJoint(skeleton,"Palm.L");
    auto target=scene.EvaluatePose(wearer).Global[hand].TransformPoint({});
    target.X-=.025f;
    target.Y-=.021f;
    std::uint64_t supportRevision=0;
    scene.UpdateClothWithArmIK(1./60,wearer,[&](const lv::Scene& frame) {
        supportRevision=frame.GetClothSurface(lower)->Revision;
        test::Check(supportRevision>oldLower && frame.GetClothSurface(upper)->Revision==oldUpper,
                    "hand contacts sample the current lower surface before the sleeves advance");
        return std::vector<lv::TwoBoneIKTarget>{{shoulder,elbow,hand,target}};
    });
    const auto tip=scene.EvaluatePose(wearer).Global[hand].TransformPoint({});
    test::Check(scene.GetClothSurface(lower)->Revision==supportRevision &&
                scene.GetClothSurface(upper)->Revision>oldUpper &&
                std::hypot(tip.X-target.X,tip.Y-target.Y,tip.Z-target.Z)<.001f,
                "the lower surface stays fixed through hand IK and sleeve fitting");
}

void SeatedSkirtWaistband() {
    lv::AssetRegistry assets;
    const std::filesystem::path catalog=MINVEX_GARMENT_FIXTURE_DIR;
    const auto body=lv::MakeHumanModel(lv::HumanPreset::Male);
    const auto& skeleton=body->Skeleton;
    const auto rest=lv::ComposePose(skeleton,lv::ReferencePoseBuffer(skeleton));
    lv::PoseAsset pose;
    pose.SkeletonSignature=skeleton.Signature;
    for (const auto hip:{"Hip.L","Hip.R"}) { RotateInReferenceSpace(pose,skeleton,rest,hip,{1,0,0},-90); }
    for (const auto knee:{"Shin.L","Shin.R"}) { RotateInReferenceSpace(pose,skeleton,rest,knee,{1,0,0},95); }
    RotateInReferenceSpace(pose,skeleton,rest,"Belly",{1,0,0},27);
    RotateInReferenceSpace(pose,skeleton,rest,"Chest",{1,0,0},32);
    lv::Scene scene;
    scene.SetClothRenderMeshRefinement(false);
    const auto wearer=scene.AddModel(body);
    scene.GetAnimation(wearer).ApplyPose(pose);
    const auto palette=lv::detail::GarmentSkinPalette(*body,scene.EvaluatePose(wearer));
    for (const auto [file,fabric]:{std::pair{"denim-mini-skirt.glb",lv::GarmentFabric::BodyHugging},
                                 std::pair{"long-maxi-skirt.glb",lv::GarmentFabric::Standard}}) {
        lv::GarmentSpec spec;
        spec.Style=lv::GarmentStyle::PleatedSkirt;
        spec.Source=assets.LoadModel(catalog/file);
        spec.Fit.Fabric=fabric;
        const auto lower=scene.WearGarment(wearer,spec);
        for (int frame=0;frame<4;++frame) { scene.UpdateCloth(1./60); }
        const auto& model=*scene.GetObject(lower).Model;
        const auto& vertices=model.Meshes.front().Primitives.front().Geometry.Vertices;
        const auto fitted=scene.GetClothSurface(lower);
        unsigned checked=0;
        float displaced=0;
        for (std::size_t i=0;i<vertices.size();++i) {
            if (vertices[i].Position[1]<model.ModelBounds.Max.Y-.028f) { continue; }
            const auto anchor=lv::detail::GarmentSkinPoint(vertices[i],palette);
            const auto [x,y,z]=fitted->Vertices[i].Position;
            displaced=std::max(displaced,std::hypot(x-anchor.X,y-anchor.Y,z-anchor.Z));
            ++checked;
        }
        test::Check(checked>12 && displaced<.005f,"a compressed seated skirt keeps its waistband on the pelvis");
        scene.RemoveObject(lower);
    }
}

void FittedShirtAndSkirt() {
    const std::filesystem::path catalog=MINVEX_GARMENT_FIXTURE_DIR;
    lv::AssetRegistry assets;
    const auto garment=[&](lv::GarmentStyle style) {
        lv::GarmentSpec spec;
        spec.Style=style;
        spec.Source=assets.LoadModel(catalog/lv::GarmentSourceFilename(style));
        return spec;
    };
    lv::Scene scene;
    const auto body=lv::MakeHumanModel(lv::HumanPreset::Female);
    const auto wearer=scene.AddModel(body);
    const auto shirt=scene.WearGarment(wearer,garment(lv::GarmentStyle::DressShirt));
    auto skirt=garment(lv::GarmentStyle::PleatedSkirt);
    skirt.Fit.Fabric=lv::GarmentFabric::BodyHugging;
    const auto lower=scene.WearGarment(wearer,skirt);
    const auto separated=[&] {
        return scene.InspectGarmentLayerContact(shirt,lower).CrossingCount==0 &&
               scene.InspectGarmentContact(shirt).MaxDepth<.003f && scene.InspectGarmentContact(lower).MaxDepth<.003f;
    };
    test::Check(separated(),"adding a fitted lower layer after a shirt clears the hem before a physics step");
    const auto& joints=body->Skins.front().Joints;
    const auto pose=scene.EvaluatePose(wearer);
    const auto shoulder=pose.Global[lv::FindSkeletonJoint(body->Skeleton,"UpperArm.L")].TransformPoint({});
    const auto chest=lv::FindSkeletonJoint(body->Skeleton,"Chest");
    const auto belly=lv::FindSkeletonJoint(body->Skeleton,"Belly");
    const auto& vertices=scene.GetObject(shirt).Model->Meshes.front().Primitives.front().Geometry.Vertices;
    std::size_t samples=0;
    float least=1;
    for (const auto& v:vertices) {
        const auto [x,y,z]=v.Position;
        if (z<.07f || std::abs(x)>.55f*shoulder.X || y>shoulder.Y-.10f || y<shoulder.Y-.23f) { continue; }
        float weight=0;
        for (unsigned j=0;j<4;++j) {
            if (joints[v.Joints[j]]==chest || joints[v.Joints[j]]==belly) { weight+=v.Weights[j]; }
        }
        least=std::min(least,weight);
        ++samples;
    }
    test::Check(samples>8 && least>.9f,"front panel follows the torso across the bust without sleeve weights");
    auto heels=garment(lv::GarmentStyle::HighHeel);
    scene.WearGarment(wearer,heels);
    test::Check(separated(),"changing heel height updates both layers in the new standing pose");
    const auto& indices=scene.GetObject(shirt).Model->Meshes.front().Primitives.front().Geometry.Indices;
    const auto hemTop=scene.GetObject(shirt).Model->ModelBounds.Min.Y+.14f;
    float armStretch=0,hemStretch=0,depth=0;
    std::size_t crossings=0;
    for (int frame=1;frame<=18;++frame) {
        const auto t=frame/18.f;
        lv::PoseAsset movement;
        movement.SkeletonSignature=body->Skeleton.Signature;
        RotateInReferenceSpace(movement,body->Skeleton,pose,"UpperArm.L",{0,0,1},-73*t);
        RotateInReferenceSpace(movement,body->Skeleton,pose,"UpperArm.R",{0,0,1},73*t);
        RotateInReferenceSpace(movement,body->Skeleton,pose,"Forearm.L",{0,1,0},-52*t);
        RotateInReferenceSpace(movement,body->Skeleton,pose,"Forearm.R",{0,1,0},52*t);
        scene.GetAnimation(wearer).ApplyPose(movement);
        scene.UpdateCloth(1./60);
        const auto surface=scene.GetClothSurface(shirt);
        for (std::size_t i=0;i<indices.size();++i) {
            const auto a=indices[i],b=indices[i-i%3+(i+1)%3];
            const auto length=[&](const auto& points) {
                const auto& p=points[a].Position;
                const auto& q=points[b].Position;
                return std::hypot(p[0]-q[0],p[1]-q[1],p[2]-q[2]);
            };
            const auto extra=length(surface->Vertices)-length(vertices);
            const auto& p=vertices[a].Position;
            if (std::abs(p[0])>.7f*shoulder.X && p[1]>shoulder.Y-.18f) { armStretch=std::max(armStretch,extra); }
            if (p[1]<hemTop) { hemStretch=std::max(hemStretch,extra); }
        }
        depth=std::max(depth,scene.InspectGarmentContact(shirt).MaxDepth);
        crossings+=scene.InspectGarmentLayerContact(shirt,lower).CrossingCount;
    }
    test::Check(armStretch<.060f && hemStretch<.050f && depth<.005f && !crossings,
                "lowering the arms keeps the shirt clear without pulling spikes out of the sleeves or hem");
    const auto palette=lv::detail::GarmentSkinPalette(*body,scene.EvaluatePose(wearer));
    const lv::detail::GarmentContactSurface skin(*body,palette,scene.GetWorldTransform(wearer));
    const auto fitted=scene.GetClothSurface(shirt);
    std::array<std::vector<float>,2> gaps;
    for (std::size_t i=0;i<vertices.size();++i) {
        const auto [x,y,z]=vertices[i].Position;
        if (std::abs(x)<.65f*shoulder.X || std::abs(x)>shoulder.X+.10f ||
            y<shoulder.Y-.16f || y>shoulder.Y+.13f) { continue; }
        const auto [a,b,c]=fitted->Vertices[i].Position;
        const auto hit=skin.NearestPatch({a,b,c},.20f);
        auto& samplesAtHeight=gaps[y<shoulder.Y-.015f];
        if (!hit) { samplesAtHeight.push_back(.20f); continue; }
        const auto p=hit->Surface;
        samplesAtHeight.push_back(std::hypot(a-p.X,b-p.Y,c-p.Z));
    }
    for (auto& distances:gaps) {
        std::ranges::sort(distances);
        test::Check(distances.size()>12 && distances[distances.size()/2]<.016f && distances[9*distances.size()/10]<.030f,
                    "the shoulder and underarm stay close to the posed wearer");
    }
    heels.Fit.Fabric=lv::GarmentFabric::BodyHugging;
    test::Rejects([&]{lv::MakeGarmentModel(body,heels);},"a rigid shoe cannot select fabric fitting");
}

void SkirtIgnoresHands() {
    // Importers preserve node order. Here both the finger and its parent
    // precede the upper arm, just as in a child-first glTF export.
    lv::ModelAsset body;
    body.Skeleton.Joints={{"Finger.L",1},{"Palm.L",2},{"UpperArm.L",4},{"UpperArm.R",4},{"Pelvis"}};
    body.Skins.emplace_back().Joints={4,0};
    auto& mesh=body.Meshes.emplace_back().Primitives.emplace_back().Geometry;
    for (std::uint16_t joint=0;joint<2;++joint) {
        const float x=joint==0 ? .2f : .45f;
        for (auto [y,z]:{std::pair{-1.f,-1.f},std::pair{1.f,-1.f},std::pair{0.f,1.f}}) {
            lv::Vertex v{};
            v.Position={x,y,z};
            v.Joints[0]=joint;
            mesh.Vertices.push_back(v);
        }
    }
    mesh.Indices={0,1,2,3,4,5};
    lv::detail::GarmentContactSurface bodySurface(body,{},lv::Mat4::Identity());
    test::Check(std::abs(bodySurface.OutermostDistance({},{1,0,0},.6f)-.45f)<1e-5f &&
                std::abs(bodySurface.OutermostDistance({},{1,0,0},.6f,true)-.2f)<1e-5f,
                "the skirt clears the pelvis without stretching to fingers on a child-first skeleton");
    bodySurface.PrepareDenseContact();
    const auto translated=lv::Mat4::Translation({1,0,0});
    bodySurface.RefitBody(body,{},translated);
    bodySurface.PrepareDenseContact();
    test::Check(std::abs(bodySurface.OutermostDistance({1,0,0},{1,0,0},.6f,true)-.2f)<1e-5f &&
                bodySurface.OutermostDistance({},{1,0,0},.6f)==0,
                "refitting a posed body updates bounds and retains anatomical masks");
    lv::ClothSurface fabric;
    fabric.Vertices=mesh.Vertices;
    lv::detail::GarmentContactSurface layer(mesh,fabric);
    for (auto& v:fabric.Vertices) { v.Position[0]+=.75f; }
    layer.RefitLayer(fabric);
    test::Check(layer.OutermostDistance({},{1,0,0},.6f)==0 &&
                std::abs(layer.OutermostDistance({.75f,0,0},{1,0,0},.6f)-.45f)<1e-5f,
                "refitting an inner layer queries its moved triangles");
}

void HandbagGripAndRelease() {
    lv::Scene scene;
    const auto model=lv::MakeHumanModel(lv::HumanPreset::Female);
    const auto human=scene.AddModel(model);
    const auto rest=scene.EvaluatePose(human);
    lv::PoseAsset closed;
    closed.SkeletonSignature=model->Skeleton.Signature;
    for (auto finger:{"Index","Middle"}) {
        for (int joint=1;joint<=3;++joint) {
            RotateInReferenceSpace(closed,model->Skeleton,rest,std::string(finger)+std::to_string(joint)+".R",
                                   {0,0,1},joint==1 ? 50.f : 76.f);
        }
    }
    scene.GetAnimation(human).ApplyPose(closed);
    lv::GarmentSpec spec;
    spec.Style=lv::GarmentStyle::Handbag;
    const auto bag=scene.WearGarment(human,spec);
    const auto palm=lv::FindSkeletonJoint(model->Skeleton,"Palm.R");
    const auto point=[&] { return scene.EvaluatePose(bag).Global[palm].TransformPoint({}); };
    for (int i=0;i<12;++i) { scene.UpdateCloth(1./60); }
    test::Check(!scene.HasCloth() && scene.HasGarmentDynamics() && scene.IsHandbagHeld(bag),
                "curled fingers support a bag even when no cloth is equipped");
    const auto raised=point();
    const auto& skin=model->Skins.front();
    const auto palmIndex=std::ranges::find(skin.Joints,palm)-skin.Joints.begin();
    const auto bagMatrix=[&] {
        return scene.GetWorldTransform(bag)*scene.EvaluatePose(bag).Global[palm]*skin.InverseBindMatrices[palmIndex];
    };
    lv::Vec3 grasp{};
    const auto hand=scene.EvaluatePose(human);
    for (const auto name:{"Index1.R","Index3.R","Middle1.R","Middle3.R"}) {
        const auto p=hand.Global[lv::FindSkeletonJoint(model->Skeleton,name)].TransformPoint({});
        grasp.X+=.25f*p.X; grasp.Y+=.25f*p.Y; grasp.Z+=.25f*p.Z;
    }
    const auto handle=bagMatrix().InverseAffine().TransformPoint(grasp);
    lv::PoseAsset open;
    open.SkeletonSignature=model->Skeleton.Signature;
    scene.GetAnimation(human).ApplyPose(open);
    for (int i=0;i<65;++i) { scene.UpdateCloth(1./60); }
    test::Check(!scene.IsHandbagHeld(bag) && point().Y<raised.Y-.25f,"opening the hand releases the handle under gravity");
    scene.GetAnimation(human).ApplyPose(closed);
    for (int i=0;i<30;++i) { scene.UpdateCloth(1./60); }
    test::Check(!scene.IsHandbagHeld(bag),"closing a distant hand does not retrieve a dropped bag");
    const auto dropped=bagMatrix().TransformPoint(handle);
    lv::Transform reach;
    reach.Position={dropped.X-grasp.X,dropped.Y-grasp.Y,dropped.Z-grasp.Z};
    scene.SetTransform(human,reach);
    scene.UpdateCloth(1./60);
    test::Check(scene.IsHandbagHeld(bag),"curled fingers can pick up the fallen handle at its actual world position");
    scene.RemoveObject(bag);
    test::Check(!scene.HasGarmentDynamics(),"removing the last bag clears its dynamics");
}

void HandbagMovesSkirt() {
    const std::filesystem::path sources=MINVEX_GARMENT_FIXTURE_DIR;
    lv::AssetRegistry assets;
    lv::Scene scene;
    const auto body=scene.AddModel(lv::MakeHumanModel(lv::HumanPreset::Female));
    lv::GarmentSpec spec;
    spec.ReferenceBody=lv::HumanPreset::Female;
    spec.Style=lv::GarmentStyle::PleatedSkirt;
    spec.Source=assets.LoadModel(sources/lv::GarmentSourceFilename(spec.Style));
    const auto skirt=scene.WearGarment(body,spec);
    spec.Style=lv::GarmentStyle::Handbag;
    spec.Source=assets.LoadModel(sources/lv::GarmentSourceFilename(spec.Style));
    const auto bag=scene.WearGarment(body,spec);
    const auto bounds=scene.GetObject(bag).Model->ModelBounds;
    const auto skirtBounds=scene.GetObject(skirt).Model->ModelBounds;
    const auto surface=scene.GetClothSurface(skirt);
    const auto height=(skirtBounds.Min.Y+skirtBounds.Max.Y)*.5f;
    float front=0;
    for (const auto& vertex:surface->Vertices) {
        if (std::abs(vertex.Position[0])<.04f && std::abs(vertex.Position[1]-height)<.025f) {
            front=std::max(front,vertex.Position[2]);
        }
    }
    lv::Transform position;
    position.Position={-(bounds.Min.X+bounds.Max.X)*.5f,height-std::lerp(bounds.Min.Y,bounds.Max.Y,.30f),
                       front-(bounds.Min.Z+bounds.Max.Z)*.5f};
    scene.SetTransform(bag,position);
    scene.SetVisible(bag,false);
    for (int i=0;i<12;++i) { scene.UpdateCloth(1.0/60); }
    const auto unobstructed=scene.GetClothSurface(skirt);
    scene.ResetCloth(skirt);
    scene.SetVisible(bag,true);
    for (int i=0;i<12;++i) { scene.UpdateCloth(1.0/60); }
    const auto obstructed=scene.GetClothSurface(skirt);
    lv::Scene empty;
    const auto otherBody=empty.AddModel(scene.GetObject(body).Model);
    const auto otherBag=empty.AddModel(scene.GetObject(bag).Model,position,otherBody);
    for (int i=0;i<12;++i) { empty.UpdateCloth(1./60); }
    const auto palm=lv::FindSkeletonJoint(scene.GetObject(body).Model->Skeleton,"Palm.R");
    const auto& skin=scene.GetObject(body).Model->Skins.front();
    const auto inverse=skin.InverseBindMatrices[std::ranges::find(skin.Joints,palm)-skin.Joints.begin()];
    const lv::Vec3 center{std::midpoint(bounds.Min.X,bounds.Max.X),std::lerp(bounds.Min.Y,bounds.Max.Y,.3f),
                          std::midpoint(bounds.Min.Z,bounds.Max.Z)};
    const auto free=(empty.GetWorldTransform(otherBag)*empty.EvaluatePose(otherBag).Global[palm]*inverse).TransformPoint(center);
    const auto hit=(scene.GetWorldTransform(bag)*scene.EvaluatePose(bag).Global[palm]*inverse).TransformPoint(center);
    const auto deflection=std::hypot(free.X-hit.X,free.Y-hit.Y,free.Z-hit.Z);
    std::printf("Bag deflection against skirt: %.3f mm\n",1000*deflection);
    test::Check(deflection>.003f,
                "an overlapping skirt deflects the mass of the bag");
    float movement=0;
    for (std::size_t i=0;i<unobstructed->Vertices.size();++i) {
        const auto& a=unobstructed->Vertices[i].Position;
        const auto& b=obstructed->Vertices[i].Position;
        if (std::abs(a[0])<.17f && a[2]>.075f && std::abs(a[1]-height)<.16f) {
            movement=std::max(movement,std::hypot(a[0]-b[0],a[1]-b[1],a[2]-b[2]));
        }
    }
    test::Check(movement>.010f,"a visible worn handbag physically moves the nearby skirt fabric");
}

void ImportedWearerFit() {
    const auto external=[](const lv::HumanMeasurements& measurements) {
        auto model=std::make_shared<lv::ModelAsset>(*lv::MakeHumanModel(lv::HumanPreset::Male,measurements));
        model->Human.reset();
        return model;
    };
    const auto reference=external({});
    lv::HumanMeasurements broader;
    broader.ChestCm=117;
    broader.WaistCm=103;
    broader.UpperArmCm=37;
    const auto changed=external(broader);
    test::Check(lv::CanFitGarments(*reference) && lv::CanFitGarments(*changed),
                "the aligned imported mesh can be a fitting body without generated-body metadata");
    const std::filesystem::path sources=MINVEX_GARMENT_FIXTURE_DIR;
    lv::AssetRegistry assets;
    lv::Scene scene;
    const auto wearer=scene.AddModel(reference);
    lv::GarmentSpec spec;
    spec.Style=lv::GarmentStyle::Hoodie;
    spec.Source=assets.LoadModel(sources/lv::GarmentSourceFilename(spec.Style));
    const auto worn=scene.WearGarment(wearer,spec);
    const auto first=scene.GetObject(worn).Model;
    scene.SetModel(wearer,changed);
    const auto refitted=scene.GetObject(worn).Model;
    const auto ribs=[&](const lv::ModelHandle& body,const lv::ModelHandle& top) {
        const auto pose=lv::ComposePose(body->Skeleton,lv::ReferencePoseBuffer(body->Skeleton));
        const auto shoulder=pose.Global[lv::FindSkeletonJoint(body->Skeleton,"UpperArm.L")].TransformPoint({});
        const auto chest=pose.Global[lv::FindSkeletonJoint(body->Skeleton,"Chest")].TransformPoint({});
        const auto& mesh=top->Meshes.front().Primitives.front().Geometry;
        std::vector<lv::Vec3> rest;
        for (const auto& v:mesh.Vertices) { rest.push_back({v.Position[0],v.Position[1],v.Position[2]}); }
        const lv::detail::GarmentContactSurface shirt(mesh.Indices,rest);
        const lv::detail::GarmentContactSurface skin(*body,{},lv::Mat4::Identity());
        for (float drop:{.09f,.11f,.13f}) {
            const lv::Vec3 center{chest.X,shoulder.Y-drop*(body->ModelBounds.Max.Y-body->ModelBounds.Min.Y),chest.Z};
            for (float sign:{-1.f,1.f}) {
                const auto radius=skin.OutermostDistance(center,{sign,0,0},.5f,true);
                const float ease=shirt.OutermostDistance(center,{sign,0,0},.5f)-radius;
                test::Check(radius>.05f && ease>.003f && ease<.04f,"the fitted fleece side seam follows the rib cage with wearing ease");
            }
        }
    };
    ribs(reference,first);
    ribs(changed,refitted);
    test::Check(refitted->Garment->Body==changed && refitted->Garment->Spec.Source==spec.Source &&
                refitted->ModelBounds.Max.Z-refitted->ModelBounds.Min.Z>first->ModelBounds.Max.Z-first->ModelBounds.Min.Z+.006f &&
                bool(scene.GetClothSurface(worn)),"replacing a skinned body refits the original cloth to its actual chest");
    test::Rejects([&] { scene.SetModel(wearer,spec.Source); },"a non-body replacement of a clothed wearer is rejected");
    test::Check(scene.GetObject(wearer).Model==changed && scene.GetObject(worn).Model==refitted,
                "failed wearer refit preserves the body and clothing");
    const auto arm=lv::FindSkeletonJoint(changed->Skeleton,"UpperArm.L");
    const auto forearm=lv::FindSkeletonJoint(changed->Skeleton,"Forearm.L");
    const auto elbow=scene.EvaluatePose(wearer).Global[forearm].TransformPoint({});
    const auto shoulder=scene.EvaluatePose(wearer).Global[arm].TransformPoint({});
    const auto& cloth=scene.GetClothSurface(worn)->Vertices;
    test::Check(std::ranges::none_of(cloth,[&](const auto& v) {
        return std::abs(v.Position[0])>shoulder.X+.14f && v.Position[1]<shoulder.Y-.17f;
    }),"the lifted sleeve is clear of the lower side panel in the T-pose");
    const auto& palette=changed->Skins.front().Joints;
    const auto blended=[&](const lv::Vertex& v,lv::JointId joint) {
        for (std::size_t i=0;i<v.Joints.size();++i) {
            if (palette[v.Joints[i]]==joint && v.Weights[i]>.16f && v.Weights[i]<.84f) { return true; }
        }
        return false;
    };
    const auto& guide=refitted->Garment->SimulationMesh->Geometry;
    const auto elbowHasBlend=[&](const auto& vertices) {
        return std::ranges::any_of(vertices,[&](const lv::Vertex& v) {
            return std::abs(v.Position[0]-elbow.X)<.065f && blended(v,arm) && blended(v,forearm);
        });
    };
    test::Check(elbowHasBlend(guide.Vertices) && elbowHasBlend(cloth),
                "the simulation and authored sleeve share the upper arm to forearm blend at the elbow");

    spec.Style=lv::GarmentStyle::HighHeel;
    spec.Source=assets.LoadModel(sources/lv::GarmentSourceFilename(spec.Style));
    const auto shoes=scene.WearGarment(wearer,spec);
    const auto foot=lv::FindSkeletonJoint(changed->Skeleton,"Foot.L");
    const auto toes=lv::FindSkeletonJoint(changed->Skeleton,"Toes.L");
    const auto drop=[&](const lv::EvaluatedPose& pose) { return pose.Global[toes].Elements[13]-pose.Global[foot].Elements[13]; };
    const auto heeled=scene.EvaluatePose(wearer);
    test::Check(std::abs(scene.GetModelBounds(shoes).Min.Y)<.004f,"the standing heel sole meets the ground");
    scene.SetVisible(shoes,false);
    const auto neutral=scene.EvaluatePose(wearer);
    test::Check(drop(heeled)<drop(neutral)-.04f,"authored heels pitch the feet only while worn");
    const auto second = scene.AddModel(changed);
    const auto secondNeutral = scene.EvaluatePose(second);
    scene.SetVisible(shoes,true);
    const auto checkStance = [&](float firstDrop, float secondDrop) {
        const auto items = scene.CollectRenderItems();
        const auto matches = [&](lv::ObjectId id, float expected) {
            return std::ranges::any_of(items,[&](const auto& item) {
                return item.Object == id && item.Pose && test::Near(drop(*item.Pose),expected);
            });
        };
        test::Check(matches(wearer,firstDrop) && matches(second,secondDrop),
                    "shared bodies resolve shoes per wearer after visibility and parent changes");
    };
    checkStance(drop(heeled),drop(secondNeutral));
    scene.SetParent(shoes,second);
    checkStance(drop(neutral),drop(scene.EvaluatePose(second)));
    scene.SetVisible(shoes,false);
    checkStance(drop(neutral),drop(secondNeutral));
    const auto& bentToes=heeled.Local[toes].Elements;
    const auto& neutralToes=neutral.Local[toes].Elements;
    float rotationChange=0;
    for (const auto i:{0,1,2,4,5,6,8,9,10}) {
        const auto delta=bentToes[i]-neutralToes[i];
        rotationChange+=delta*delta;
    }
    test::Check(rotationChange>.28f,"the forefoot extends independently at the ball of the foot in heels");
}
void LongGarmentPatterns() {
    lv::Scene scene;
    const auto body=lv::MakeHumanModel(lv::HumanPreset::Female);
    const auto wearer=scene.AddModel(body);
    for (const auto style:{lv::GarmentStyle::Dress,lv::GarmentStyle::HoodedCloak}) {
        lv::GarmentSpec recipe;
        recipe.Style=style;
        const auto worn=scene.WearGarment(wearer,recipe);
        scene.UpdateCloth(1./60);
        const auto& fitted=*scene.GetObject(worn).Model;
        const auto bounds=fitted.ModelBounds;
        test::Check(scene.GetClothSurface(worn)!=nullptr && bounds.Min.Y<.40f*body->ModelBounds.Max.Y,
                    "a long garment keeps its lower panel and binds to cloth");
        if (style==lv::GarmentStyle::HoodedCloak) {
            test::Check(bounds.Max.Y>body->ModelBounds.Max.Y,"the hood extends over the crown");
        }
        test::TemporaryDirectory temp;
        const auto path=temp.File("long-garment.mvxscene.json");
        lv::SaveScene(scene,path).Value();
        lv::AssetRegistry assets;
        const auto loaded=lv::LoadScene(path,assets).Value();
        auto found=false;
        for (const auto id:loaded.World.ObjectIds()) {
            const auto& model=loaded.World.GetObject(id).Model;
            found|=model->Garment && model->Garment->Spec.Style==style && loaded.World.GetClothSurface(id)!=nullptr;
        }
        test::Check(found,"Scene preserves the long garment pattern and cloth binding");
        scene.RemoveObject(worn);
    }
}

void RejectsInvalidMeasurements() {
    lv::HumanMeasurements invalid;
    invalid.HeightCm = std::numeric_limits<float>::quiet_NaN();
    test::Rejects([&] { lv::MakeHumanModel(lv::HumanPreset::Male, invalid); }, "nonfinite measurements are rejected");
}

struct Case { const char* Name; void (*Run)(); };
// Independent simulations. CTest runs interleaved shards of this list in parallel.
constexpr Case Cases[] = {
    {"Geometry(Male)", [] { Geometry(lv::HumanPreset::Male); }},
    {"Geometry(Female)", [] { Geometry(lv::HumanPreset::Female); }},
    {"Document()", [] { Document(); }},
    {"WardrobeCatalog()", [] { WardrobeCatalog(); }},
    {"AuthoredWardrobe()", [] { AuthoredWardrobe(); }},
    {"ImportedGarmentProportions()", [] { ImportedGarmentProportions(); }},
    {"LongGarmentPatterns()", [] { LongGarmentPatterns(); }},
    {"FittedShirtAndSkirt()", [] { FittedShirtAndSkirt(); }},
    {"StructuredCollars()", [] { StructuredCollars(); }},
    {"ClothArmIKOrder()", [] { ClothArmIKOrder(); }},
    {"SeatedSkirtWaistband()", [] { SeatedSkirtWaistband(); }},
    {"SkirtIgnoresHands()", [] { SkirtIgnoresHands(); }},
    {"HandbagMovesSkirt()", [] { HandbagMovesSkirt(); }},
    {"HandbagGripAndRelease()", [] { HandbagGripAndRelease(); }},
    {"ImportedWearerFit()", [] { ImportedWearerFit(); }},
    {"SeatedHeelContact(true)", [] { SeatedHeelContact(true); }},
    {"SeatedHeelContact(false)", [] { SeatedHeelContact(false); }},
    {"AbdomenEase()", [] { AbdomenEase(); }},
    {"StaticLowerClearance(Female)", [] { StaticLowerClearance(lv::HumanPreset::Female); }},
    {"StaticLowerClearance(Male)", [] { StaticLowerClearance(lv::HumanPreset::Male); }},
    {"LowerBodyEase(Female)", [] { LowerBodyEase(lv::HumanPreset::Female); }},
    {"LowerBodyEase(Male)", [] { LowerBodyEase(lv::HumanPreset::Male); }},
    {"LowerBodyEase(Female,{.ThighCm=46,.CalfCm=30})", [] { LowerBodyEase(lv::HumanPreset::Female,{.ThighCm=46,.CalfCm=30}); }},
    {"LowerBodyEase(Male,{.ThighCm=62,.CalfCm=42})", [] { LowerBodyEase(lv::HumanPreset::Male,{.ThighCm=62,.CalfCm=42}); }},
    {"HoodieSettling(Male,true)", [] { HoodieSettling(lv::HumanPreset::Male,true); }},
    {"HoodieSettling(Female,false)", [] { HoodieSettling(lv::HumanPreset::Female,false); }},
    {"HoodieSettling(Male,true,true)", [] { HoodieSettling(lv::HumanPreset::Male,true,true); }},
    {"GarmentContacts()", [] { GarmentContacts(); }},
    {"DenseContactQueries()", [] { DenseContactQueries(); }},
    {"RenderContactAtSeam()", [] { RenderContactAtSeam(); }},
    {"ArmIKWithClothing()", [] { ArmIKWithClothing(); }},
    {"MovingGarmentWithDistantBox()", [] { MovingGarmentWithDistantBox(); }},
    {"BentLegContact(WideLegJeans)", [] { BentLegContact(lv::GarmentStyle::WideLegJeans); }},
    {"BentLegContact(WideLegJeans,'baggy-wide-leg-jeans.glb')", [] { BentLegContact(lv::GarmentStyle::WideLegJeans,"baggy-wide-leg-jeans.glb"); }},
    {"BentLegContact(WideLegJeans,'jogger-sweatpants.glb')", [] { BentLegContact(lv::GarmentStyle::WideLegJeans,"jogger-sweatpants.glb"); }},
    {"BentLegContact(PleatedSkirt)", [] { BentLegContact(lv::GarmentStyle::PleatedSkirt); }},
    {"GarmentLayers()", [] { GarmentLayers(); }},
    {"FitAndPersistence()", [] { FitAndPersistence(); }},
    {"IndependentOutfitCloth()", [] { IndependentOutfitCloth(); }},
    {"RefitPreservesClothPins()", [] { RefitPreservesClothPins(); }},
    {"RejectsInvalidMeasurements()", RejectsInvalidMeasurements},
};
} // namespace

// Without arguments, run everything. "--shard I N" runs every Nth case from I.
int main(int argc, char** argv) {
    std::size_t first = 0, step = 1;
    if (argc == 4 && std::string_view(argv[1]) == "--shard") {
        first = std::strtoul(argv[2], nullptr, 10);
        step = std::strtoul(argv[3], nullptr, 10);
    }
    if (argc != 1 && (argc != 4 || step == 0 || first >= step || first >= std::size(Cases))) {
        std::fprintf(stderr, "Usage: minvex_human_tests [--shard INDEX COUNT]\n");
        return 2;
    }
    for (auto i = first; i < std::size(Cases); i += step) {
        const auto start = std::chrono::steady_clock::now();
        try { Cases[i].Run(); }
        catch (const std::exception& e) {
            std::fprintf(stderr, "%s: %s\n", Cases[i].Name, e.what());
            test::Check(false, "unexpected human model error");
        }
        const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - start;
        std::printf("%8.2f s  %s\n", elapsed.count(), Cases[i].Name);
    }
    return test::Finish();
}
