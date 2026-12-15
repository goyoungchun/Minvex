#include "TestHarness.h"
#include <minvex/Scene.h>

#include <numbers>
#include <limits>

using namespace test;
namespace {

void TestTransforms() {
    lv::Transform transform;
    transform.Position = {2,3,4};
    transform.Scale = {2,3,4};
    const auto sine = std::sqrt(0.5f);
    transform.Rotation = {0,0,sine,sine};
    const auto point = transform.Matrix().TransformPoint({1,0,0});
    Check(Near(point.X, 2) && Near(point.Y, 5) && Near(point.Z, 4), "TRS applies scale then quaternion rotation then translation");
    auto scaledQuaternion = transform;
    scaledQuaternion.Rotation = {0,0,sine*4,sine*4};
    const auto normalizedPoint = scaledQuaternion.Matrix().TransformPoint({1,0,0});
    Check(Near(point.X, normalizedPoint.X) && Near(point.Y, normalizedPoint.Y), "non-unit quaternions are normalized");
    const auto normal = transform.Matrix().NormalMatrix();
    Check(Near(normal.Elements[1], 0.5f) && Near(normal.Elements[4], -1.0f/3), "inverse transpose handles rotation and nonuniform scale");
    auto shear = lv::Mat4::Identity();
    shear.Elements[4] = 2;
    const auto inverseTranspose = shear.NormalMatrix();
    Check(Near(inverseTranspose.Elements[1], -2), "normal matrix handles affine shear");
    auto mirrored = lv::Mat4::Scale({-2,3,4});
    Check(mirrored.LinearDeterminant() < 0 && Near(mirrored.NormalMatrix().Elements[0], -0.5f), "negative scale retains winding and normal handedness");
    Rejects([] { lv::Transform t; t.Scale.Y = 0; (void)t.Matrix(); }, "zero scales are rejected");
    Rejects([] { lv::Transform t; t.Rotation = {0,0,0,0}; (void)t.Matrix(); }, "zero quaternion is rejected");
    Rejects([] { auto m = lv::Mat4::Identity(); m.Elements[3] = 1; (void)m.NormalMatrix(); }, "projective model transform is rejected");
    Rejects([] { lv::Mat4 m; (void)m.NormalMatrix(); }, "singular normal transform is rejected");
}

void TestSharedAnimationSamples() {
    lv::AssetRegistry registry;
    const auto model = registry.LoadModel(Fixture("AnimatedRibbon.gltf"));
    lv::Scene scene;
    const auto first = scene.AddModel(model);
    const auto second = scene.AddModel(model,{{2,0,0}});
    auto& a = scene.GetAnimation(first);
    auto& b = scene.GetAnimation(second);
    a.Play(0);
    b.Play(0);
    scene.UpdateAnimations(.25);
    const auto initial = scene.CollectRenderItems();
    Check(initial[0].Pose && initial[0].Pose == initial[1].Pose && initial[0].Animation != initial[1].Animation,
          "equal clip samples share only the immutable model-space pose");
    const auto oldTip = initial[0].Pose->Global[2].Elements;
    const auto checkIndependent = [&] {
        const auto items = scene.CollectRenderItems();
        Check(items[0].Pose != items[1].Pose && items[0].Pose->Global[2].Elements == a.Evaluate().Global[2].Elements &&
              items[1].Pose->Global[2].Elements == b.Evaluate().Global[2].Elements,
              "different times, clips or layers produce the individual player's pose");
    };
    b.Pause();
    scene.UpdateAnimations(.125);
    checkIndependent();
    b.Play(1);
    b.Seek(a.Time());
    checkIndependent();
    b.Play(0);
    b.Seek(a.Time());
    auto joint = model->Skeleton.Joints[2].ReferenceLocal;
    joint.Position.X += 2;
    b.SetJointOverride(2,joint);
    checkIndependent();
    b.ClearOverrides();
    b.SetAdditiveAnimation(1,.5f);
    checkIndependent();
    b.ClearAdditiveAnimation();
    b.Seek(0);
    a.Seek(0);
    b.CrossFade(0,.5);
    checkIndependent();
    Check(initial[0].Pose->Global[2].Elements == oldTip, "prior snapshots remain valid after the next evaluation");
}

void TestScene() {
    lv::AssetRegistry registry;
    const auto model = registry.LoadModel(Fixture("SharedBox.glb"));
    lv::Scene scene;
    const auto root = scene.CreateObject("Root");
    lv::Transform parent; parent.Position = {10,0,0}; parent.Scale = {2,2,2};
    scene.SetTransform(root, parent);
    lv::Transform local; local.Position = {1,2,3};
    const auto first = scene.AddModel(model, local, root);
    const auto second = scene.AddModel(model);
    const auto child = scene.CreateObject("Child", first);
    Check(scene.Size() == 4 && scene.GetObject(first).Model == scene.GetObject(second).Model, "instances share one immutable asset");
    auto point = scene.GetWorldTransform(first).TransformPoint({0,0,0});
    Check(Near(point.X, 12) && Near(point.Y, 4) && Near(point.Z, 6), "world transform includes parent scale and translation");
    auto items = scene.CollectRenderItems();
    Check(items.size() == 2 && items[0].Object == first && items[1].Object == second, "render items have deterministic creation order");
    Check(Near(items[0].WorldTransform.Elements[12], 12), "collected world transform matches query");
    scene.SetVisible(root, false);
    Check(scene.CollectRenderItems().size() == 1, "hidden parent hides model descendants");
    scene.SetVisible(root, true);
    scene.SetVisible(first, false);
    Check(scene.CollectRenderItems().size() == 1, "visibility belongs to the instance, not the asset");
    scene.SetVisible(first, true);
    auto changed = local; changed.Position.X = 4;
    scene.SetTransform(first, changed);
    Check(Near(scene.GetObject(second).LocalTransform.Position.X, 0), "instance transforms are independent");
    scene.SetParent(first, second);
    Check(Near(scene.GetWorldTransform(first).Elements[12], 4), "reparenting to a later-created object updates world transform");
    for (auto next : {lv::Transform{{-7,2,1},{0,1,0,1},{-1,2,3}},lv::Transform{{3,0,1}},lv::Transform{}}) {
        scene.SetTransform(second,next);
        const auto gathered=scene.CollectRenderItems();
        Check(gathered.size()==2 && gathered[0].Object==first && gathered[1].Object==second &&
              gathered[0].WorldTransform.Elements==scene.GetWorldTransform(first).Elements &&
              gathered[1].WorldTransform.Elements==scene.GetWorldTransform(second).Elements,
              "translated and rotated parents retain exact matrices and creation order across changes");
    }
    Rejects([&] { scene.SetParent(second, child); }, "parenting cycle is rejected");
    Rejects([&] { scene.SetParent(first, first); }, "self parenting is rejected");
    Rejects([&] { scene.SetParent(first, 999999999); }, "invalid parent is rejected");
    Check(scene.GetObject(first).Parent == second, "failed reparenting preserves the hierarchy");
    scene.SetModel(second, {});
    Check(scene.CollectRenderItems().size() == 1, "model can be detached from an object");
    scene.SetModel(second, model);
    lv::Scene other;
    const auto otherId = other.AddModel(model);
    Check(otherId != first && !other.Contains(first), "object handles are unique across scenes");
    Rejects([&] { other.SetVisible(first, false); }, "cross-scene object handle is rejected");
    Rejects([&] { scene.AddModel({}); }, "empty model handle is rejected");
    Rejects([&] { (void)scene.GetWorldTransform(lv::NoObject); }, "invalid world transform handle is rejected");
    registry.Clear();
    Check(scene.GetObject(first).Model == model && other.GetObject(otherId).Model == model, "Scene retains assets after registry clear");
    scene.RemoveObject(second);
    Check(!scene.Contains(first) && !scene.Contains(child) && !scene.Contains(second) && scene.Contains(root), "remove deletes the entire reparented subtree");
    Rejects([&] { (void)scene.GetObject(first); }, "stale handle is rejected after deletion");
    Rejects([&] { scene.RemoveObject(first); }, "repeated removal is rejected");
    Check(scene.CollectRenderItems().empty(), "empty scene has no draw items");
    const auto newId = scene.AddModel(model);
    Check(newId != first, "deleted object IDs are never reused");
    scene.SetParent(newId, lv::NoObject);
    Check(scene.GetObject(newId).Parent == lv::NoObject, "object can be detached to the root");
    lv::Transform bad; bad.Scale.X = 0;
    Rejects([&] { scene.SetTransform(newId, bad); }, "bad transform does not enter a Scene");
    Check(Near(scene.GetObject(newId).LocalTransform.Scale.X, 1), "failed transform update preserves previous value");
}

void TestCameraLightAndDepth() {
    lv::Camera camera;
    const auto matrix = camera.ViewProjection(16.0f/9);
    Check(std::isfinite(matrix.Elements[0]), "default camera creates a finite projection");
    Rejects([&] { (void)camera.ViewProjection(0); }, "camera rejects zero aspect");
    camera.Projection=lv::CameraProjection::Orthographic;camera.OrthographicHeight=4;
    const auto ortho=camera.ProjectionMatrix(2);
    Check(Near(ortho.Elements[0],.25f) && Near(ortho.Elements[5],.5f) && Near(ortho.Elements[15],1),"orthographic full span and aspect produce affine projection");
    Check(Near(ortho.TransformPoint({0,0,-camera.NearPlane}).Z,0) && Near(ortho.TransformPoint({0,0,-camera.FarPlane}).Z,1),"orthographic RH depth maps near/far to zero/one");
    Check(Near(ortho.TransformPoint({1,1,-2}).X,ortho.TransformPoint({1,1,-20}).X),"orthographic apparent size does not depend on depth");
    camera.OrthographicHeight=0;Rejects([&] {(void)camera.ViewProjection(1);},"orthographic height must be positive");camera.OrthographicHeight=4;
    camera.Projection=static_cast<lv::CameraProjection>(99);Rejects([&] {(void)camera.ViewProjection(1);},"unknown camera projection is rejected");camera.Projection=lv::CameraProjection::Perspective;
    Rejects([&] {(void)lv::Mat4::Perspective(std::numeric_limits<float>::denorm_min(),1,.1f,100);},"projection overflow is rejected before rendering");
    camera.Target = camera.Position;
    Rejects([&] { (void)camera.ViewProjection(1); }, "camera rejects degenerate view");
    lv::DirectionalLight light;
    light.Validate(); Check(true, "default directional light is valid");
    light.Intensity = -1;
    Rejects([&] { light.Validate(); }, "negative light intensity is rejected");
    light = {}; light.Direction = {};
    Rejects([&] { light.Validate(); }, "zero light direction is rejected");
    lv::Scene deep;
    auto parent = deep.CreateObject();
    for (int i = 0; i < 2000; ++i) { parent = deep.CreateObject({}, parent); }
    Check(deep.CollectRenderItems().empty() && Near(deep.GetWorldTransform(parent).Elements[0], 1), "deep hierarchy evaluates without recursion");
    deep.RemoveObject(deep.GetObject(parent).Parent);
    Check(deep.Size() == 1999, "deep subtree removal is iterative");
}
void TestCinematicCamera() {
    lv::Camera camera;
    auto& settings = camera.Cinematic;
    Check(Near(settings.EV100(), 10), "default lens and shutter produce EV100 10");
    settings.ISO = 200;
    Check(Near(settings.EV100(), 9), "doubling ISO lowers EV100 by one stop");
    settings.Aperture = 8;
    Check(Near(settings.EV100(), 11), "doubling the f-number raises EV100 by two stops");
    settings.ShutterSeconds = 0;
    Rejects([&] { settings.Validate(); }, "zero shutter duration is rejected");
    settings = {};

    auto& effects = camera.Effects;
    const auto original = camera.ViewProjection(1).Elements;
    effects.PlayShake({1, .08f, .07f, 9, 42});
    auto copy = camera;
    effects.Advance(.15);
    copy.Effects.Advance(.15);
    const auto shaken = camera.RenderPose();
    Check(shaken.ViewProjection(1).Elements == copy.RenderPose().ViewProjection(1).Elements &&
          shaken.ViewProjection(1).Elements != original && camera.ViewProjection(1).Elements == original &&
          shaken.RenderPose().ViewProjection(1).Elements == shaken.ViewProjection(1).Elements,
          "shake is deterministic per shot and evaluated without changing the camera it was sampled from");
    effects.Advance(1);
    Check(camera.RenderPose().ViewProjection(1).Elements == original, "the camera returns to its authored pose at the end");

    effects.FadeOut(2);
    effects.Advance(.5);
    Check(Near(effects.FadeOpacity(), .25f), "fade out advances on the effect clock");
    Rejects([&] { effects.FadeIn(-1); }, "negative transition time is rejected");
    effects.FadeIn(1);
    effects.Advance(.5);
    Check(Near(effects.FadeOpacity(), .125f), "interrupted fade continues from the current opacity");
    effects.FadeOut(0);
    Check(Near(effects.FadeOpacity(), 1), "zero-second fade applies immediately");
}

void TestCloth() {
    const std::array color{1.f,1.f,1.f,1.f};
    const std::array normal{0.f,1.f,0.f};
    lv::MeshData mesh{{
        {{-.4f,0,0},normal,color}, {{.4f,0,0},normal,color},
        {{-.4f,0,.8f},normal,color}, {{.4f,0,.8f},normal,color}
    }, {0,2,1, 1,2,3}};
    auto model = std::make_shared<lv::ModelAsset>();
    model->Meshes.push_back({"Sheet", {{mesh}}});
    model->Parts.push_back({0, lv::Mat4::Translation({0,1,0})});
    model->Materials.emplace_back();

    lv::Scene scene;
    const auto parent = scene.CreateObject();
    const auto sheet = scene.AddModel(model, {}, parent);
    const auto still = scene.AddModel(model);
    const std::array<std::uint32_t,2> pins{0,1};
    const auto run = [&](int frames, double seconds) {
        for (int i = 0; i < frames; ++i) { scene.UpdateCloth(seconds); }
    };
    scene.SetCloth(sheet, pins);
    const auto rest = scene.GetClothSurface(sheet);
    Check(rest && Near(rest->WorldBounds.Min.Y,1) && !scene.GetClothSurface(still),
          "cloth starts in the part's world transform without affecting another instance");
    Check(scene.PickSurface({{0,2,.4f},{0,-1,0}},sheet).has_value(), "rest cloth is pickable");
    Rejects([&] { scene.SetCloth(sheet, std::array<std::uint32_t,2>{1,1}); }, "duplicate cloth pins are rejected");
    Rejects([&] { scene.SetClothPinTargets(sheet, std::array{lv::Vec3{}}); }, "pin target count must match pins");
    Rejects([&] { scene.UpdateCloth(std::numeric_limits<double>::quiet_NaN()); }, "cloth rejects nonfinite time");
    Check(scene.GetClothSurface(sheet) == rest, "invalid cloth operations preserve the published surface");
    run(1, 1.0/240);
    Check(scene.GetClothSurface(sheet) == rest, "partial step retains the previous surface");
    run(59, 1.0/60);
    const auto draped = scene.GetClothSurface(sheet);
    const auto& edge = draped->Vertices[2].Position;
    Check(draped->Vertices[0].Position == rest->Vertices[0].Position && edge[1] < .65f &&
          std::abs(std::hypot(edge[0]+.4f,edge[1]-1,edge[2])-.8f) < .035f,
          "pinned cloth sags under gravity and its edge holds its rest length");
    const auto& n = draped->Vertices[2].Normal;
    Check(Near(std::hypot(n[0],n[1],n[2]),1) && n != rest->Vertices[2].Normal,
          "cloth recomputes unit shading normals");
    Check(scene.GetModelBounds(sheet).Min.Y < .65f && Near(rest->WorldBounds.Min.Y,1),
          "bounds use the deformed surface, and retained snapshots are immutable");
    const auto& otherFree = draped->Vertices[3].Position;
    const auto pickX = (draped->Vertices[1].Position[0]+edge[0]+otherFree[0])/3;
    const auto pickHeight = (draped->Vertices[1].Position[1]+edge[1]+otherFree[1])/3;
    const auto pickDepth = (draped->Vertices[1].Position[2]+edge[2]+otherFree[2])/3;
    const auto deformedHit = scene.PickSurface({{pickX,pickHeight,2},{0,0,-1}},sheet);
    Check(deformedHit && Near(deformedHit->Position.Z,pickDepth) && pickHeight < .9f,
          "a ray below the rest shape hits the draped triangles");

    scene.ResetCloth(sheet);
    run(60, 1.0/60);
    const auto firstRun = scene.GetClothSurface(sheet);
    scene.ResetCloth(sheet);
    run(120, 1.0/120);
    Check(firstRun->Vertices[2].Position == scene.GetClothSurface(sheet)->Vertices[2].Position,
          "fixed substeps agree across frame partitions with stationary inputs");
    scene.ResetCloth(sheet);
    lv::ClothEnvironment wind;
    wind.Gravity = {};
    wind.WindVelocity = {0,6,0};
    scene.SetClothEnvironment(sheet, wind);
    run(20, 1.0/60);
    Check(scene.GetClothSurface(sheet)->WorldBounds.Max.Y > 1.2f, "wind pressure lifts the free edge");

    lv::Transform move; move.Position.X = 2;
    scene.SetTransform(parent, move);
    run(1, 1.0/60);
    Check(Near(scene.GetClothSurface(sheet)->Vertices[0].Position[0],1.6f), "pin follows a moved parent");
    scene.SetClothPinTargets(sheet,std::array{lv::Vec3{3,2,0},lv::Vec3{3.8f,2,0}});
    run(1, 1.0/60);
    Check(Near(scene.GetClothSurface(sheet)->Vertices[0].Position[0],3) &&
          Near(scene.GetClothSurface(sheet)->Vertices[0].Position[1],2), "world-space pin targets replace the parent frame");
    scene.SetClothPinTargets(sheet,{});
    scene.ResetCloth(sheet);
    const auto relocated = scene.PickSurface({{2,2,.4f},{0,-1,0}},sheet);
    Check(relocated && Near(relocated->Position.Y,1) &&
          !scene.PickSurface({{0,2,.4f},{0,-1,0}},sheet), "surface picking uses the published world-space cloth");

    const std::array<std::uint32_t,3> hingePins{0,1,2};
    lv::ClothMaterial stiff;
    stiff.BendCompliance = 0;
    scene.SetCloth(sheet,hingePins,stiff);
    run(25, 1.0/60);
    const auto stiffHeight = scene.GetClothSurface(sheet)->Vertices[3].Position[1];
    auto soft = stiff;
    soft.BendCompliance = 10000;
    scene.SetCloth(sheet,hingePins,soft);
    run(25, 1.0/60);
    Check(Near(stiffHeight,1) && scene.GetClothSurface(sheet)->Vertices[3].Position[1] < stiffHeight-.1f,
          "bend compliance controls folding independently of edge stretch");

    scene.SetCloth(sheet);
    lv::ClothEnvironment contacts;
    contacts.GroundHeight = .25f;
    contacts.Capsules = {{{1.6f,.5f,0},{1.6f,.5f,0},.25f}};
    scene.SetClothEnvironment(sheet, contacts);
    run(24, 1.0/60);
    const auto contact = scene.GetClothSurface(sheet);
    const auto& corner = contact->Vertices[0].Position;
    Check(contact->WorldBounds.Min.Y >= .2579f &&
          std::hypot(corner[0]-1.6f,corner[1]-.5f,corner[2]) >= .2579f,
          "unpinned cloth respects the floor and capsule thickness");
    scene.ResetCloth(sheet);
    lv::ClothEnvironment seat;
    seat.Boxes.push_back({{1,.30f,-.5f},{3,.60f,1.5f}});
    scene.SetClothEnvironment(sheet,seat);
    auto invalidSeat=seat;
    invalidSeat.Boxes.front().Min.Y=.60f;
    test::Rejects([&] { scene.SetClothEnvironment(sheet,invalidSeat); }, "a flat box is rejected");
    run(45,1.0/60);
    Check(scene.GetClothSurface(sheet)->WorldBounds.Min.Y >= .6079f,
          "a box top supports falling cloth and retains the configured thickness after a rejected update");
    scene.SetModel(sheet, model);
    Check(!scene.GetClothSurface(sheet), "model replacement releases the original topology binding");

    mesh.Vertices.push_back(mesh.Vertices[1]);
    mesh.Vertices.back().TexCoord = {.9f,.8f};
    mesh.Vertices.push_back(mesh.Vertices[2]);
    mesh.Indices = {0,2,1, 4,5,3};
    auto seamed = std::make_shared<lv::ModelAsset>(*model);
    seamed->Meshes[0].Primitives[0].Geometry = mesh;
    scene.SetModel(sheet,seamed);
    lv::ClothMaterial joined; joined.WeldSeams = true;
    scene.SetCloth(sheet,pins,joined);
    run(20, 1.0/60);
    const auto sewn = scene.GetClothSurface(sheet);
    Check(sewn->Vertices[1].Position == sewn->Vertices[4].Position &&
          sewn->Vertices[2].Position == sewn->Vertices[5].Position &&
          sewn->Vertices[4].TexCoord != sewn->Vertices[1].TexCoord,
          "welded seams share motion while preserving their UV split");
    scene.RemoveObject(parent);
    Check(!scene.HasCloth(), "removing the parent also releases the cloth binding");
}
} // namespace

int main() {
    try { TestTransforms(); TestScene(); TestSharedAnimationSamples(); TestCameraLightAndDepth(); TestCinematicCamera(); TestCloth(); }
    catch (const std::exception& error) { Check(false, error.what()); }
    return Finish();
}
