#include "TestHarness.h"
#include <minvex/Inspection.h>

using namespace test;

namespace {
void SectionAndMeasurement() {
    auto model=std::make_shared<lv::ModelAsset>();
    lv::MeshPrimitive primitive;
    primitive.Geometry=lv::MakeCube();
    model->Meshes.push_back({"Repeated mesh",{std::move(primitive)}});
    model->Materials.push_back({});
    model->Parts={{0,lv::Mat4::Translation({0,0,2})},{0,lv::Mat4::Translation({0,0,-2})}};
    lv::Scene scene;
    const auto object=scene.AddModel(model);
    lv::AssemblyInspection inspection(scene,object);
    const lv::Ray left{{-.2f,0,8},{0,0,-1}},right{{.2f,0,8},{0,0,-1}};
    Check(inspection.Pick(left).value().Part==0,"normal picking returns the closest of two mesh-node instances");
    inspection.Isolate(1);
    Check(inspection.Pick(left).value().Part==1 && scene.CollectRenderItems().front().VisibleParts().size()==1,
        "isolation keeps only the selected mesh-node instance, even for shared geometry");
    inspection.Isolate(std::nullopt);
    inspection.SetSection(lv::SectionPlane{{0,0,-4},0});
    Check(scene.GetSectionPlane()->Normal.Z==-1 && inspection.Pick(left).value().Part==1,
        "the discarded front surface does not block picking a visible part behind it");
    Check(inspection.Measure(left).has_value() && inspection.Measure(right).has_value() &&
        Near(inspection.Distance().value(),.4),"two surface hits report Euclidean world distance");
    Check(!inspection.Measure({{20,0,8},{0,0,-1}}) && inspection.Points().size()==2,
        "meeting no visible surface preserves the measurement");
    const auto saved=inspection.Capture();
    Check(inspection.Measure(right).has_value() && inspection.Points().size()==1,"the third hit starts a fresh measurement");
    auto invalid=saved;
    invalid.IsolatedPart=90;
    Rejects([&]{inspection.Restore(invalid);},"an out-of-range part is rejected before changing the view");
    Check(inspection.Points().size()==1 && scene.GetSectionPlane().has_value(),"invalid restore preserves current settings");
    inspection.Restore(saved);
    Check(inspection.Points().size()==2 && scene.GetSectionPlane().has_value(),"an in-memory snapshot restores the measure and plane");
    inspection.Isolate(1);
    scene.SetModel(object,std::make_shared<lv::ModelAsset>(*model));
    Check(!scene.GetObject(object).IsolatedPart,"model replacement clears its previous isolation");
}

void RoundTrip(const std::filesystem::path& source,const std::filesystem::path& sidecar,
               const std::filesystem::path& otherSource) {
    lv::AssetRegistry registry;
    const auto asset=registry.LoadModel(source);
    lv::Scene scene;
    const auto object=scene.AddModel(asset);
    lv::AssemblyInspection inspection(scene,object);
    Check(inspection.PartCount()>1 && !inspection.PartName(0).empty(),"the inspector discovers part names and counts from the GLB");
    const auto part=inspection.PartCount()-1;
    inspection.Isolate(part);
    inspection.SetSection(lv::SectionPlane{{0,1,0},.25f});
    auto view=inspection.Capture();
    view.CameraPose.Position={3,2,7};
    view.CameraPose.Projection=lv::CameraProjection::Orthographic;
    view.CameraPose.OrthographicHeight=6;
    view.PointCount=2;
    view.Points={lv::Vec3{1,2,3},lv::Vec3{4,2,3}};
    inspection.Restore(view);
    Check(bool(inspection.Save(sidecar)),"the GLB inspection can be written as a sidecar");
    Check(!inspection.Save(source),"the sidecar cannot overwrite the inspected GLB");

    lv::Scene reopened;
    const auto restoredId=reopened.AddModel(asset);
    lv::AssemblyInspection restored(reopened,restoredId);
    const auto loaded=restored.Load(sidecar);
    if (!loaded) { throw std::runtime_error(loaded.Error().Message); }
    const auto result=restored.Capture();
    Check(result.CameraPose.Position.X==3 && result.CameraPose.Projection==lv::CameraProjection::Orthographic &&
        result.CameraPose.OrthographicHeight==6 && result.IsolatedPart==part && result.Section->Offset==.25f &&
        Near(restored.Distance().value(),3),"a new inspection restores camera, isolation, section and measurement");
    lv::Transform moved;
    moved.Position.Y=1;
    reopened.SetTransform(restoredId,moved);
    Check(!restored.Load(sidecar) && restored.Capture().IsolatedPart==part,"a mismatched instance transform leaves the current view intact");

    lv::Scene other;
    lv::AssemblyInspection wrong(other,other.AddModel(registry.LoadModel(otherSource)));
    Check(!wrong.Load(sidecar) && !wrong.Capture().Section,"a sidecar cannot be restored on a different GLB");
}
}

int main() {
    try {
        SectionAndMeasurement();
        const auto assets=std::filesystem::path(MINVEX_INSPECTION_ASSETS);
        const auto gearbox=assets/"MaintenanceGearbox.glb",boxes=assets/"SharedBox.glb";
        TemporaryDirectory temp;
        RoundTrip(gearbox,temp.File("gearbox.mvxinspection.json"),boxes);
        RoundTrip(boxes,temp.File("boxes.mvxinspection.json"),gearbox);
    } catch (const std::exception& error) {
        Check(false,error.what());
    }
    return Finish();
}
