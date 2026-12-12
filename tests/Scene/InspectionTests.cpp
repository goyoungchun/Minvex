#include "TestHarness.h"
#include <minvex/Inspection.h>
#include <minvex/ProductConfigurator.h>
#include <minvex/SceneIO.h>

#include <algorithm>

using namespace test;

namespace {
lv::MeshPrimitive Triangle(std::array<lv::Vec3,3> positions) {
    lv::MeshPrimitive primitive;
    for (const auto p : positions) {
        lv::Vertex vertex{};
        vertex.Position={p.X,p.Y,p.Z};
        vertex.Normal={0,0,1};
        vertex.Color={1,1,1,1};
        primitive.Geometry.Vertices.push_back(vertex);
    }
    primitive.Geometry.Indices={0,1,2};
    return primitive;
}

std::shared_ptr<lv::ModelAsset> RigidModel(std::initializer_list<lv::MeshPrimitive> primitives) {
    auto model=std::make_shared<lv::ModelAsset>();
    model->Meshes.push_back({"Part",primitives});
    model->Materials.push_back({});
    model->Parts.push_back({});
    return model;
}

void SurfaceInterference() {
    const auto sheet=Triangle({{{-1,-1,0},{1,-1,0},{0,1,0}}});
    const auto transverse=Triangle({{{0,-.5f,-1},{0,1.5f,-1},{0,.5f,1}}});
    const auto offset=Triangle({{{.8f,0,-1},{.8f,.9f,-1},{.8f,.45f,1}}});
    lv::Scene scene;
    const auto first=scene.AddModel(RigidModel({offset,sheet}));
    const auto second=scene.AddModel(RigidModel({transverse}));
    const std::array pairs{lv::AssemblyPartPair{{first,0},{second,0}},lv::AssemblyPartPair{{second,0},{first,0}}};
    auto check=lv::InspectAssemblyInterference(scene,pairs);
    Check(check && check.Value().size()==1 && check.Value()[0].Parts==pairs[0] && check.Value()[0].Crossings.size()==1,
        "a qualifying crossing in a later primitive reports one canonical pair");
    if (check && !check.Value().empty()) {
        const auto line=check.Value()[0].Crossings.front();
        Check(Near(line.Start.X,0) && Near(line.End.X,0) && Near(line.Start.Z,0) && Near(line.End.Z,0) &&
            Near(std::min(line.Start.Y,line.End.Y),0) && Near(std::max(line.Start.Y,line.End.Y),1),
            "the witness gives the expected world segment");
    }
    const auto lengthFiltered=lv::InspectAssemblyInterference(scene,pairs,{.MinimumCrossingMeters=1.01});
    Check(lengthFiltered && lengthFiltered.Value().empty(),"short surface crossings can be filtered by length");
    const std::array invalid{lv::AssemblyPartPair{{first,1},{second,0}}};
    Check(!lv::InspectAssemblyInterference(scene,invalid),"an invalid occurrence is rejected");

    const auto noCrossing=[&](lv::MeshPrimitive primitive,const char* description) {
        scene.SetModel(second,RigidModel({std::move(primitive)}));
        const auto result=lv::InspectAssemblyInterference(scene,pairs);
        Check(result && result.Value().empty(),description);
    };
    scene.SetModel(first,RigidModel({sheet}));
    noCrossing(offset,"overlapping bounding boxes alone do not report a crossing");
    noCrossing(sheet,"coplanar overlap is outside the surface crossing query");
    noCrossing(Triangle({{{-.5f,-1,0},{.5f,-1,0},{0,-1,1}}}),"edge contact is not a crossing");
    noCrossing(Triangle({{{0,1,0},{0,2,-1},{0,2,1}}}),"point contact is not a crossing");
    auto unsupported=transverse;
    unsupported.HasSkinning=true;
    scene.SetModel(second,RigidModel({unsupported}));
    const auto skinned=lv::InspectAssemblyInterference(scene,pairs);
    Check(!skinned && skinned.Error().Code==lv::ErrorCode::UnsupportedFeature,"deforming geometry is reported as unsupported");

    lv::MeshPrimitive cube;
    cube.Geometry=lv::MakeCube();
    scene.SetModel(first,RigidModel({cube}));
    scene.SetModel(second,RigidModel({cube}));
    scene.SetTransform(second,{.Scale={.5f,.5f,.5f}});
    const auto nested=lv::InspectAssemblyInterference(scene,pairs);
    Check(nested && nested.Value().empty(),"contained closed meshes have no crossing surfaces");
    scene.SetTransform(second,{.Position={3,0,0}});
    const auto separated=lv::InspectAssemblyInterference(scene,pairs);
    Check(separated && separated.Value().empty(),"separated parts complete with no crossings");

    const auto shared=RigidModel({sheet,transverse});
    shared->Parts.push_back({0,lv::Mat4::Translation({0,.35f,0})});
    const auto parent=scene.CreateObject();
    scene.SetTransform(parent,{.Position={2,3,4},.Scale={-2,1.5f,1}});
    const auto repeated=scene.AddModel(shared,{},parent);
    scene.SetIsolatedPart(repeated,0);
    scene.SetVisible(repeated,false);
    scene.SetSectionPlane(lv::SectionPlane{{0,0,1},10});
    const std::array repeatedPair{lv::AssemblyPartPair{{repeated,0},{repeated,1}}};
    const auto placed=lv::InspectAssemblyInterference(scene,repeatedPair);
    Check(placed && placed.Value().size()==1,"repeated occurrences respect inherited scale and ignore display filtering");
    if (placed && !placed.Value().empty()) {
        const auto line=placed.Value()[0].Crossings.front();
        Check(Near(line.Start.X,2) && Near(line.End.X,2) && Near(line.Start.Z,4) && Near(line.End.Z,4),
            "scaled occurrence witnesses are in world space");
    }

    const auto many=RigidModel({sheet});
    many->Meshes.front().Primitives.resize(lv::MaxAssemblyCrossingsPerPair+1,sheet);
    scene.SetModel(first,many);
    scene.SetModel(second,RigidModel({transverse}));
    scene.SetTransform(second,{});
    const auto sampled=lv::InspectAssemblyInterference(scene,pairs);
    Check(sampled && sampled.Value().size()==1 && sampled.Value()[0].MoreCrossings &&
        sampled.Value()[0].Crossings.size()==lv::MaxAssemblyCrossingsPerPair,"the report flags capped witnesses and retains the pair");
    const auto limited=lv::InspectAssemblyInterference(scene,pairs,{.MaxTrianglePairTests=1});
    Check(!limited && limited.Error().Code==lv::ErrorCode::InsufficientResource,"work exhaustion returns an error even after a crossing");
}

std::vector<lv::AssemblyPartPair> GearboxPairs(const lv::Scene& scene,lv::ObjectId gearbox,lv::ObjectId sensor) {
    std::vector<lv::AssemblyPartPair> pairs;
    for (std::size_t part=0;part<scene.GetObject(gearbox).Model->Parts.size();++part) {
        pairs.push_back({{gearbox,part},{sensor,0}});
    }
    return pairs;
}

void GearboxInterference(const std::filesystem::path& assets,const std::filesystem::path& selectionPath) {
    lv::AssetRegistry registry;
    auto catalog=lv::LoadProductCatalog(assets/"GearboxInterference.mvxcatalog.json").Value();
    lv::Scene scene;
    const auto gearbox=scene.AddModel(registry.LoadModel(catalog.Model));
    lv::ProductConfigurator configurator(scene,gearbox,registry,std::move(catalog));
    const lv::ProductSelection clear{"original",{{"sensor","clear"}}},crossing{"original",{{"sensor","crossing"}}};
    const auto inspect=[&](std::size_t expected) {
        const auto sensor=configurator.Mounted("sensor");
        const auto report=lv::InspectAssemblyInterference(scene,GearboxPairs(scene,gearbox,sensor));
        Check(report.HasValue(),report ? "The mounted sensor can be inspected." : report.Error().Message.c_str());
        if (!report) { return; }
        Check(report.Value().size()==expected,"the example detects exactly the intended number of mounted pairs");
        if (expected && report.Value().size()==1) {
            const auto ref=report.Value()[0].Parts.First;
            Check(ref.Object==gearbox && lv::AssemblyInspection(scene,gearbox).PartName(ref.Part)=="housing",
                "the reported sensor clash is on the housing");
        }
    };
    Check(configurator.Apply(clear).HasValue(),"the clear sensor option mounts");
    inspect(0);
    Check(configurator.Apply(crossing).HasValue() && configurator.Save(selectionPath).HasValue(),"the crossing option mounts and saves");
    inspect(1);
    Check(configurator.Apply(clear).HasValue(),"the clear sensor option can be mounted again");
    inspect(0);
    Check(configurator.Load(selectionPath).HasValue(),"the crossing option is restored");
    inspect(1);

    lv::AssetRegistry reopenedAssets;
    auto archive=lv::LoadScene(assets/"GearboxInterference.mvxscene.json",reopenedAssets).Value();
    const auto& reopened=archive.World;
    const auto clearGearbox=reopened.FindObjectByUserKey("gearbox.clear"),clearSensor=reopened.FindObjectByUserKey("sensor.clear");
    const auto crossingGearbox=reopened.FindObjectByUserKey("gearbox.crossing"),crossingSensor=reopened.FindObjectByUserKey("sensor.crossing");
    const auto clearReport=lv::InspectAssemblyInterference(reopened,GearboxPairs(reopened,clearGearbox,clearSensor));
    const auto crossingReport=lv::InspectAssemblyInterference(reopened,GearboxPairs(reopened,crossingGearbox,crossingSensor));
    Check(clearReport && clearReport.Value().empty() && crossingReport && crossingReport.Value().size()==1,
        "the saved comparison scene reopens with its clear and crossing mounts");
}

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
        SurfaceInterference();
        const auto assets=std::filesystem::path(MINVEX_INSPECTION_ASSETS);
        const auto gearbox=assets/"MaintenanceGearbox.glb",boxes=assets/"SharedBox.glb";
        TemporaryDirectory temp;
        RoundTrip(gearbox,temp.File("gearbox.mvxinspection.json"),boxes);
        RoundTrip(boxes,temp.File("boxes.mvxinspection.json"),gearbox);
        GearboxInterference(assets,temp.File("gearbox.mvxproduct.json"));
    } catch (const std::exception& error) {
        Check(false,error.what());
    }
    return Finish();
}
