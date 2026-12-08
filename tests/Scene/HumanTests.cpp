#include "TestHarness.h"

#include <minvex/EditorDocument.h>

#include <limits>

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
