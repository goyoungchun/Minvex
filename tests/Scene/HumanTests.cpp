#include "TestHarness.h"

#include <minvex/EditorDocument.h>

#include <limits>
#include <numbers>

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
                test::Check(info.Primitives == 1 && info.Vertices < 1800 && info.Indices < 10000 &&
                    !info.Images && model->SourcePath.empty(),"built-in style uses a compact generated mesh without external files");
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
                            const lv::EvaluatedPose& reference, const char* name, lv::Vec3 axis, float degrees) {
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

void BentLegContact() {
    lv::Scene scene;
    const auto body = lv::MakeHumanModel(lv::HumanPreset::Female);
    const auto human = scene.AddModel(body);
    lv::GarmentSpec spec;
    spec.Style = lv::GarmentStyle::WideLegJeans;
    const auto jeans = scene.WearGarment(human,spec);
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
    }
    for (unsigned frame = 0; frame < 60; ++frame) { scene.UpdateCloth(1.0/60); }
    const auto contact = scene.InspectGarmentContact(jeans);
    const auto& garment = *scene.GetObject(jeans).Model;
    std::printf("Seated jeans: %zu of %zu samples deeper than 1 mm, maximum %.3f mm\n",
                contact.Penetrations.size(),contact.SampleCount,1000*contact.MaxDepth);
    test::Check(contact.SampleCount > garment.Meshes[0].Primitives[0].Geometry.Vertices.size() && contact.MaxDepth < .025f,
                "seated wide-leg jeans retain bounded body penetration around the legs and hips");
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
    environment.CollideWithInnerGarments = true;
    scene.SetClothEnvironment(outer,environment);
    scene.UpdateCloth(1.0/60);
    test::Check(centerY(outer) >= centerY(inner)+.015f && test::Near(centerY(inner),2),
                "outer cloth separates from a previous inner snapshot while the inner garment remains in place");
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
}
} // namespace

int main() {
    try {
        Geometry(lv::HumanPreset::Male);
        Geometry(lv::HumanPreset::Female);
        Document();
        WardrobeCatalog();
        HoodieSettling(lv::HumanPreset::Male,true);
        HoodieSettling(lv::HumanPreset::Female,false);
        HoodieSettling(lv::HumanPreset::Male,true,true);
        GarmentContacts();
        BentLegContact();
        GarmentLayers();
        FitAndPersistence();
        lv::HumanMeasurements invalid;
        invalid.HeightCm = std::numeric_limits<float>::quiet_NaN();
        test::Rejects([&] { lv::MakeHumanModel(lv::HumanPreset::Male, invalid); }, "nonfinite measurements are rejected");
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        test::Check(false, "unexpected human model error");
    }
    return test::Finish();
}
