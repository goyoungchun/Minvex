#include "TestHarness.h"
#include <minvex/ProductConfigurator.h>

using namespace test;

namespace {
void ExerciseCatalog(const std::filesystem::path& catalogPath,const std::filesystem::path& sidecar) {
    const auto loaded=lv::LoadProductCatalog(catalogPath);
    if (!loaded) { throw std::runtime_error(loaded.Error().Message); }
    auto catalog=loaded.Value();
    lv::AssetRegistry assets;
    const auto base=assets.LoadModel(catalog.Model);
    lv::Scene scene;
    const auto root=scene.AddModel(base);
    auto material=scene.GetMaterial(root,catalog.Material);
    material.BaseColor[3]=.7f;
    scene.SetMaterial(root,catalog.Material,material);
    lv::ProductConfigurator product(scene,root,assets,catalog);
    const auto baseCount=assets.Models().size();
    lv::ProductSelection graphite{"graphite",{{"tall","headphones"},{"short","glasses"}}};
    Check(product.Check(graphite) && assets.Models().size()==baseCount && scene.Size()==1,
        "checking catalog compatibility does not import or mount assets");
    const auto applied=product.Apply(graphite);
    if (!applied) { throw std::runtime_error(applied.Error().Message); }
    const auto headphones=product.Mounted("tall"),glasses=product.Mounted("short");
    const auto& fitted=scene.GetObject(headphones);
    const auto& finish=scene.GetMaterial(root,catalog.Material);
    Check(fitted.Parent==root && !fitted.AttachmentSocket.empty() && fitted.Visible &&
        scene.GetObject(glasses).Visible && scene.CollectRenderItems().size()==3,
        "two accessories mount through catalog-defined sockets");
    const auto world=scene.GetWorldTransform(headphones);
    const auto expected=scene.GetSocketWorldTransform(root,fitted.AttachmentSocket)*catalog.Slots[0].Options[0].Relative.Matrix();
    Check(world.Elements==expected.Elements,"the part follows the slot and option transforms");
    Check(Near(finish.BaseColor[0],.18f) && Near(finish.MetallicFactor,.45f) &&
        Near(finish.RoughnessFactor,.31f) && Near(finish.BaseColor[3],.7f) && finish.BaseColorTexture==material.BaseColorTexture,
        "finish overrides preserve the original texture and alpha");
    auto incompatible=graphite;
    incompatible.Finish="sand";
    Check(!product.Check(incompatible) && !product.Apply(incompatible) && product.Selection()==graphite &&
        scene.GetObject(headphones).Visible && Near(scene.GetMaterial(root,catalog.Material).BaseColor[0],.18f),
        "an incompatible change preserves the visible combination");

    lv::ProductSelection sand{"sand",{{"tall","glasses"}}};
    Check(product.Apply(sand) && !scene.GetObject(headphones).Visible && !scene.GetObject(glasses).Visible &&
        scene.GetObject(product.Mounted("tall")).Visible && product.Mounted("short")==lv::NoObject,
        "a compatible change can alter the finish and multiple slots together");
    const auto beforeReuse=scene.Size();
    Check(product.Apply(graphite) && product.Mounted("tall")==headphones && product.Mounted("short")==glasses &&
        scene.Size()==beforeReuse,"reselecting parts reuses their staged instances");
    Check(product.Save(sidecar).HasValue(),"saves the active selection");
    Check(!product.Save(catalogPath) && !product.Save(catalog.Model),"the selection cannot overwrite its catalog or model");
    Check(product.Apply({}).HasValue() && scene.CollectRenderItems().size()==1 &&
        scene.GetMaterial(root,catalog.Material).BaseColor==material.BaseColor,
        "original restores the caller's prior material override and empties the slots");

    lv::Scene reopened;
    const auto newRoot=reopened.AddModel(base);
    lv::ProductConfigurator fresh(reopened,newRoot,assets,catalog);
    Check(fresh.Load(sidecar) && fresh.Selection()==graphite && reopened.CollectRenderItems().size()==3,
        "the saved IDs restore both slots and finish on a fresh scene");

    auto otherCatalog=catalog;
    otherCatalog.Id="other";
    lv::Scene different;
    const auto otherRoot=different.AddModel(base);
    lv::ProductConfigurator other(different,otherRoot,assets,otherCatalog);
    Check(!other.Load(sidecar) && other.Selection().Parts.empty(),"mismatched catalog IDs leave the current selection intact");

    catalog.Slots[1].Options.push_back({"missing","Missing model",sidecar.parent_path()/"missing.glb"});
    lv::Scene recover;
    const auto recoverRoot=recover.AddModel(base);
    lv::ProductConfigurator resilient(recover,recoverRoot,assets,catalog);
    Check(resilient.Apply(graphite).HasValue(),"initial selection applies without decoding unopened options");
    const auto oldPart=resilient.Mounted("tall");
    sand.Parts["short"]="missing";
    Check(!resilient.Apply(sand) && resilient.Selection()==graphite && recover.GetObject(oldPart).Visible &&
        recover.CollectRenderItems().size()==3,"failed asset preparation leaves the applied finish and both mounts visible");
}

void ExerciseOtherGlb(const std::filesystem::path& assetsPath) {
    lv::AssetRegistry assets;
    lv::ProductCatalog catalog;
    catalog.Id="gearbox-sensor";
    catalog.Name="Gearbox sensor";
    catalog.Model=assetsPath/"MaintenanceGearbox.glb";
    catalog.Finishes.push_back({"orange","Orange",{.8f,.3f,.12f},.3f,.4f});
    lv::ProductSlot slot{"sensor","Housing sensor","housing"};
    slot.Options.push_back({"pack","Sensor pack",assetsPath/"SharedBox.glb",{{.7f,1.2f,0},{},{.2f,.2f,.2f}}});
    catalog.Slots.push_back(slot);
    lv::Scene scene;
    const auto model=assets.LoadModel(catalog.Model);
    const auto id=scene.AddModel(model);
    lv::ProductConfigurator product(scene,id,assets,catalog);
    Check(product.Apply({"orange",{{"sensor","pack"}}}) && product.Mounted("sensor") &&
        scene.CollectRenderItems().size()==2,"the same configurator works with an unrelated product GLB");
}
}

int main() {
    try {
        const auto assets=std::filesystem::path(MINVEX_PRODUCT_ASSETS);
        TemporaryDirectory temp;
        ExerciseCatalog(assets/"AccessoryStand.mvxcatalog.json",temp.File("stand.mvxproduct.json"));
        ExerciseOtherGlb(assets);
    } catch (const std::exception& error) {
        Check(false,error.what());
    }
    return Finish();
}
