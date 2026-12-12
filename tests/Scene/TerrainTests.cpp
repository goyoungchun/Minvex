#include "TestHarness.h"

#include <minvex/EditorDocument.h>
#include <minvex/Terrain.h>
#include <minvex/Viewer.h>
#if MINVEX_TEST_BOX_PHYSICS
#include <minvex/Physics.h>
#endif

#include <algorithm>
#include <numeric>

using namespace test;
namespace {
void GeometryNormals() {
    lv::TerrainGrid grid({6,5,2.5,1.25});
    for (std::size_t z=0;z<5;++z) {
        for (std::size_t x=0;x<6;++x) {grid.SetHeight(x,z,.42*(x*2.5)-.31*(z*1.25));}
    }
    const auto plane=grid.MakeMesh();
    const double length=std::hypot(.42,1.,.31);
    Check(std::ranges::all_of(plane.Vertices,[&](const lv::Vertex& vertex) {
        const auto& n=vertex.Normal;
        return Near(n[0],-.42/length) && Near(n[1],1/length) && Near(n[2],.31/length) &&
            Near(std::hypot(n[0],n[1],n[2]),1);
    }),"terrain normals match the metric height derivative on unequal X/Z spacing including boundaries");
    grid.SetHeight(2,2,grid.Heights()[14]+2);
    const auto edited=grid.MakeMesh();
    Check(edited.Vertices[13].Normal!=plane.Vertices[13].Normal &&
        edited.Vertices[15].Normal!=plane.Vertices[15].Normal &&
        edited.Vertices[0].Normal==plane.Vertices[0].Normal,
        "remeshing a sculpted height updates adjacent gradients and preserves distant normals");
}
void PresetAndBrush() {
    lv::TerrainGrid grid({33,25,1.5,2,{3500000,7200000,1000}});
    const lv::MountainPreset settings{28,0.75,17};
    grid.GenerateMountain(settings);
    Check(*std::ranges::max_element(grid.Heights()) == settings.MaximumHeight,"preset peak reaches the specified height");
    auto duplicate = grid;
    duplicate.GenerateMountain(settings);
    Check(std::ranges::equal(grid.Heights(),duplicate.Heights()),"same seed reproduces height samples exactly");
    duplicate.GenerateMountain({28,0.75,18});
    Check(!std::ranges::equal(grid.Heights(),duplicate.Heights()),"different seed changes rugged terrain");
    Check(grid.MakeMesh().Indices.size() == 32*24*6,"terrain mesh includes two triangles per cell");
    const auto original = lv::MakeTerrainModel(grid);
    const auto point = grid.Sample(24,24).value();
    const auto beforeContours = grid.Contours(2);
    Check(grid.ApplyBrush({lv::TerrainBrushMode::Raise,24,24,4,3}),"raise brush edits samples");
    Check(std::abs(grid.Sample(24,24)->Elevation-point.Elevation-3)<1e-10,"the edited point increases by three metres");
    Check(original->Terrain->Sample(24,24)->Elevation == point.Elevation,"published terrain keeps an immutable copy");
    const auto samePoint = [](lv::Vec3 a,lv::Vec3 b) { return a.X == b.X && a.Y == b.Y && a.Z == b.Z; };
    Check(!std::ranges::equal(grid.Contours(2),beforeContours,[&](const auto& a,const auto& b) {
        return samePoint(a.Start,b.Start) && samePoint(a.End,b.End);
    }),"contours follow the brush edit");
    Check(grid.ApplyBrush({lv::TerrainBrushMode::Smooth,24,24,4,1}) && grid.Sample(24,24)->Elevation<point.Elevation+3,
          "smooth brush uses adjacent samples");
    Check(grid.ApplyBrush({lv::TerrainBrushMode::Lower,24,24,4,1}),"lower brush edits samples");
    const auto edited = grid.Sample(24,24)->Elevation;
    Rejects([&] { grid.ApplyBrush({lv::TerrainBrushMode::Raise,24,24,4,1e9}); },"invalid brush rolls back atomically");
    Check(grid.Sample(24,24)->Elevation == edited,"invalid brush preserves grid");
    Check(!grid.Sample(-1,0) && !grid.Sample(0,49),"sample outside grid misses");
}

void ImportsAndPicking() {
    const auto path = std::filesystem::path(MINVEX_SURVEY_FIXTURE);
    const auto terrain = lv::LoadTerrainCsv(path);
    const auto a = terrain.Sample(5,2.5).value(), b = terrain.Sample(10,2.5).value();
    const auto distance = lv::MeasureSurvey(a,b);
    Check(a.Easting == 3500005 && a.Northing == 7200002.5 && a.Elevation == 1000,"CSV preserves double source coordinates and elevation");
    Check(distance.Horizontal == 5 && distance.ElevationChange == 12 && distance.Straight == 13,"survey fixture is a 5 / +12 / 13 metre slope");
    const auto malformed = test::TemporaryDirectory{};
    const auto duplicate = malformed.File("duplicates.csv");
    Write(duplicate,Replace(Read(path),"3500015,7200005,1012","3500010,7200005,1012"));
    Rejects([&] { (void)lv::LoadTerrainCsv(duplicate); },"CSV duplicate grid points fail");

    const auto heightmap = malformed.File("gray16.png");
    constexpr unsigned char png[]{
        0x89,0x50,0x4e,0x47,0x0d,0x0a,0x1a,0x0a,0x00,0x00,0x00,0x0d,0x49,0x48,0x44,0x52,
        0x00,0x00,0x00,0x02,0x00,0x00,0x00,0x02,0x10,0x00,0x00,0x00,0x00,0x07,0x4d,0x8e,0xbb,
        0x00,0x00,0x00,0x15,0x49,0x44,0x41,0x54,0x78,0x01,0x01,0x0a,0x00,0xf5,0xff,0x00,0x00,
        0x00,0x80,0x00,0x00,0x12,0x34,0xff,0xff,0x07,0x6b,0x02,0xc5,0x46,0x29,0x3a,0x19,0x00,
        0x00,0x00,0x00,0x49,0x45,0x4e,0x44,0xae,0x42,0x60,0x82};
    Write(heightmap,std::string(reinterpret_cast<const char*>(png),sizeof png));
    const auto decoded = lv::LoadTerrainHeightmap(heightmap,2,3,65535,{10,20,30});
    Check(decoded.Sample(2,0)->Elevation == 32768+30 && decoded.Sample(0,3)->Elevation == 4660+30,
          "16-bit PNG preserves height values and row order");

    lv::ViewerOptions options;
    options.AutoFrame = false;
    lv::Viewer viewer(options);
    auto& scene = viewer.GetScene();
    const auto parent = scene.CreateObject("Survey origin");
    scene.SetTransform(parent,{{2,3,4},{},{2,0.5f,1}});
    const auto id = scene.AddModel(lv::MakeTerrainModel(terrain),{},parent);
    const auto other = scene.AddModel(lv::MakeTerrainModel(terrain),{{2,10,4},{},{2,1,1}});
    lv::Camera camera;
    camera.Position = {17,40,6.5f};
    camera.Target = {17,6,6.5f};
    camera.Up = {0,0,-1};
    camera.OrthographicHeight = 25;
    for (const auto projection : {lv::CameraProjection::Perspective,lv::CameraProjection::Orthographic}) {
        camera.Projection = projection;
        viewer.SetCamera(camera).Value();
        lv::ViewerInputEvent resize;
        resize.Type = lv::ViewerInputType::Resized;
        resize.Width = 900;
        resize.Height = 475;
        viewer.ProcessInput(resize).Value();
        const auto screen = viewer.WorldToScreen(camera.Target).Value();
        Check(Near(screen.X,450) && Near(screen.Y,237.5f),"resized viewport uses logical pixel coordinates");
        const auto unprojected = viewer.ScreenToWorld(screen).Value();
        Check(Near(unprojected.X,17) && Near(unprojected.Y,6) && Near(unprojected.Z,6.5f),"screen unprojects to world");
        const auto closest = viewer.PickSurface(screen.X,screen.Y).Value();
        const auto hit = viewer.PickSurface(screen.X,screen.Y,id).Value();
        Check(closest && closest->Object == other,"unfiltered surface pick chooses nearest instance");
        Check(hit && hit->Object == id && Near(hit->Position.Y,6) && std::abs(hit->Distance-34)<1e-5,
              "filtered surface pick respects parent transform and reports world distance");
        Check(hit && std::abs(terrain.SampleTriangle(hit->Triangle,hit->Barycentric).Elevation-1006)<1e-5,
              "source triangle weights recover the double elevation");
        scene.SetVisible(parent,false);
        Check(!viewer.PickSurface(screen.X,screen.Y,id).Value(),"hidden ancestor excludes the surface");
        scene.SetVisible(parent,true);
        auto ray = viewer.ScreenRay(screen.X,screen.Y).Value();
        Check(!scene.PickSurface(ray,parent),"filtered pick only tests that object's geometry, even when its descendants hit");
        const auto removed = scene.CreateObject("Removed");
        scene.RemoveObject(removed);
        Check(!scene.PickSurface(ray,removed),"filtered pick with a removed object ID misses");
        ray.MaxDistance = 30;
        Check(!scene.PickSurface(ray,id),"surface intersection respects the ray range");
    }
    Check(!viewer.PickSurface(-1,15).Value(),"screen position outside viewport misses");
    Check(!viewer.CapturePointer(lv::ViewerMouseButton::Left) && viewer.ReleasePointer(),"capture requires an OnInput button press");
}

void IndexedPicking() {
    lv::TerrainGrid grid({22,18,.75,1.25});
    grid.GenerateMountain({4,.7,17});
    const auto terrain = lv::MakeTerrainModel(grid);
    // Split the same source order into small primitives to exercise the direct
    // triangle path as an independent reference for the bounds traversal.
    auto reference = std::make_shared<lv::ModelAsset>(*terrain);
    reference->Terrain.reset();
    auto& primitives = reference->Meshes.front().Primitives;
    const auto& mesh = terrain->Meshes.front().Primitives.front().Geometry;
    primitives.clear();
    constexpr std::size_t batch = 27;
    for (std::size_t i=0; i<mesh.Indices.size(); i+=batch*3) {
        auto& part = primitives.emplace_back().Geometry;
        part.Vertices = mesh.Vertices;
        part.Indices.assign(mesh.Indices.begin()+i,mesh.Indices.begin()+std::min(i+batch*3,mesh.Indices.size()));
    }
    lv::Scene scene;
    const auto parent = scene.CreateObject();
    const auto indexed = scene.AddModel(terrain,{},parent);
    const auto direct = scene.AddModel(reference,{},parent);
    int matches = 0, misses = 0;
    const auto compare = [&](lv::Ray ray) {
        const auto a = scene.PickSurface(ray,indexed), b = scene.PickSurface(ray,direct);
        Check((!a && !b) || (a && b && a->Triangle == b->Primitive*batch+b->Triangle &&
              a->Distance == b->Distance && a->Barycentric == b->Barycentric),
              "bounds traversal agrees with direct triangle tests in source order");
        if (b) { ++matches; } else { ++misses; }
    };
    for (const lv::Transform transform : {lv::Transform{},lv::Transform{{-5,2,3},{.1f,.2f,-.1f,1},{-2,.5f,1.5f}}}) {
        scene.SetTransform(parent,transform);
        const auto world = scene.GetWorldTransform(indexed);
        for (int i=0; i<48; ++i) {
            const float x = float(i*5%23)*.75f, z = float(i*7%19)*1.25f;
            const auto start = world.TransformPoint({x,10,z});
            const auto end = world.TransformPoint({x+(i%2)*.25f,0,z});
            compare({start,{end.X-start.X,end.Y-start.Y,end.Z-start.Z}});
        }
    }
    Check(matches>45 && misses>0,"test rays cover both hits and misses after mirrored parent changes");
    scene.SetTransform(parent,{});
    scene.SetVisible(direct,false);
    const auto other = scene.AddModel(terrain,{{0,5,0}});
    const lv::Ray down{{.25f,12,.25f},{0,-2,0}};
    Check(scene.PickSurface(down).value().Object == other,"nearer transformed instance reuses the local mesh index");
    scene.SetSectionPlane(lv::SectionPlane{{0,-1,0},-4});
    Check(scene.PickSurface(down).value().Object == indexed,"section clipping can reveal the farther instance");
    scene.SetSectionPlane({});
    scene.RemoveObject(other);
    auto flat = std::make_shared<lv::ModelAsset>(*lv::MakeTerrainModel(lv::TerrainGrid({22,18,.75,1.25})));
    flat->Id = terrain->Id;
    scene.SetModel(indexed,flat);
    const lv::Ray edge{{.75f,7,0},{0,-1,0},7,7};
    Check(scene.PickSurface(edge).value().Triangle == 0,"equal-distance edge hits retain the first source triangle");
    Check(!scene.PickSurface({edge.Origin,edge.Direction,0,6.99}),"ray interval clips indexed geometry");
    std::weak_ptr<const lv::ModelAsset> old = flat;
    flat.reset();
    scene.RemoveObject(indexed);
    Check(old.expired(),"the picking index does not keep a deleted model alive");
}

void TerrainDocument() {
    lv::EditorDocument document;
    lv::TerrainGrid grid({3,3,2,2,{3500000,7200000,1000}});
    const auto object = document.CreateTerrain(grid).Value();
    auto material = document.GetScene().GetMaterial(object,0);
    material.RoughnessFactor = 0.7f;
    document.SetMaterial(object,0,material).Value();
    document.BeginEdit().Value();
    grid.SetHeight(1,1,5);
    document.SetTerrain(object,grid).Value();
    document.CommitEdit().Value();
    document.Undo().Value();
    Check(document.GetScene().GetObject(object).Model->Terrain->Sample(2,2)->Elevation == 1000,"undo restores terrain height");
    document.Redo().Value();
    const auto temp = test::TemporaryDirectory{};
    const auto path = temp.File("mountain.mvxscene.json");
    document.Save(path).Value();
    lv::EditorDocument reopened;
    reopened.Open(path).Value();
    const auto loaded = reopened.GetScene().ObjectIds().at(0);
    Check(reopened.GetScene().GetObject(loaded).Model->Terrain->Sample(2,2)->Elevation == 1005,"edited terrain is embedded and reopens");
    Check(Near(reopened.GetScene().GetMaterial(loaded,0).RoughnessFactor,0.7f),"terrain edits and archives preserve material override");
}

void TerrainSurfaceContract() {
    const lv::TerrainLayout layout{33,33,1,1,{3500000,7200000,1000}};
    const lv::MountainPreset relief{12,.48,17};
    auto grid = lv::MakeTerrainDraft(layout,lv::TerrainSurfacePreset::Alpine,relief);
    const auto same = lv::MakeTerrainDraft(layout,lv::TerrainSurfacePreset::Alpine,relief);
    const auto desert = lv::MakeTerrainDraft(layout,lv::TerrainSurfacePreset::Desert,relief);
    const auto normalized = [](const auto& texel) { return std::accumulate(texel.begin(),texel.end(),0u)==255; };
    const auto& weights = grid.Surface()->Splat.Weights;
    Check(weights == same.Surface()->Splat.Weights && std::ranges::all_of(weights,normalized),
          "draft weights are deterministic and normalized");
    Check(std::ranges::any_of(weights,[](auto texel) { return texel[2]>0; }) &&
          std::ranges::any_of(weights,[](auto texel) { return texel[3]>0; }),"alpine draft has rock slopes and snowy elevation");
    Check(!std::ranges::equal(desert.Heights(),grid.Heights()) && desert.Surface()->Layers[0].Pattern==lv::TerrainTile::Sand,
          "desert draft changes the landform and material palette");

    const lv::TerrainSplatTexel base{255,0,0,0}, blue{0,0,255,0};
    const auto temp=test::TemporaryDirectory{};
    const auto pngPath=temp.File("Weights.png");
    constexpr unsigned char png[]{
        0x89,0x50,0x4e,0x47,0x0d,0x0a,0x1a,0x0a,0x00,0x00,0x00,0x0d,0x49,0x48,0x44,0x52,
        0x00,0x00,0x00,0x02,0x00,0x00,0x00,0x02,0x08,0x06,0x00,0x00,0x00,0x72,0xb6,0x0d,
        0x24,0x00,0x00,0x00,0x14,0x49,0x44,0x41,0x54,0x78,0x9c,0x63,0x60,0x00,0x01,0x26,
        0x46,0x06,0x86,0xff,0x60,0x16,0xc3,0x7f,0x00,0x09,0x2c,0x02,0x02,0x97,0x58,0xaa,
        0xf7,0x00,0x00,0x00,0x00,0x49,0x45,0x4e,0x44,0xae,0x42,0x60,0x82};
    Write(pngPath,std::string(reinterpret_cast<const char*>(png),sizeof png));
    grid.SetSplatMap(lv::LoadTerrainSplatMap(pngPath));
    Check(grid.Surface()->Splat.Weights[0]==base && grid.Surface()->Splat.Weights[1]==lv::TerrainSplatTexel{0,170,85,0},
          "empty mask pixels use layer R and authored weights preserve their ratios");
    Check(grid.Surface()->Splat.Weights[3]==lv::TerrainSplatTexel{0,0,0,255} &&
          lv::LoadTerrainTile(pngPath)->Rgba.back()==255,"PNG imports preserve row order and the fourth channel");
    const auto original = lv::MakeTerrainModel(grid);
    Check(!grid.ApplyPaint({2,-16,-16,4,1}) && grid.ApplyPaint({2,8,8,5,1}),"paint affects the brush footprint only");
    Check(grid.Surface()->Splat.Weights[0]==blue && grid.Surface()->Splat.Weights[1]==lv::TerrainSplatTexel{0,170,85,0} &&
          std::ranges::equal(grid.Heights(),original->Terrain->Heights()),"paint preserves distant pixels and all heights");
    Check(original->Terrain->Surface()->Splat.Weights[0]==base,"paint preserves the published snapshot");

    auto layer = grid.Surface()->Layers[2];
    layer.TileMeters=1.75f;
    layer.Image=std::make_shared<const lv::ImageAsset>(lv::ImageAsset{2,2,{65,82,90,255,65,82,90,255,65,82,90,255,65,82,90,255}});
    layer.NormalImage=std::make_shared<const lv::ImageAsset>(lv::ImageAsset{2,2,{128,128,255,255,120,140,250,255,128,128,255,255,128,128,255,255}});
    layer.NormalStrength=.9f;
    layer.Variation=.63f;
    grid.SetSurfaceLayer(2,layer);
    const auto model = lv::MakeTerrainModel(grid);
    Check(model->Images.size()==5 && model->Images[0].Rgba[2]==255 &&
          model->Images[1].Rgba.size()==128*128*4 && model->Textures[0].WrapU==lv::TextureWrap::ClampToEdge &&
          model->Textures[1].WrapU==lv::TextureWrap::Repeat,"mesh snapshot carries raw weights and repeatable material tiles");

    lv::EditorDocument doc;
    const auto id=doc.CreateTerrain(*original->Terrain).Value();
    doc.SetTerrain(id,grid).Value();
    doc.Undo().Value();
    Check(doc.GetScene().GetObject(id).Model->Terrain->Surface()->Splat.Weights[0]==base,"undo restores the material weights");
    doc.Redo().Value();
    const auto path=temp.File("Textured.mvxscene.json");
    doc.Save(path).Value();
    lv::EditorDocument reopened;
    reopened.Open(path).Value();
    const auto& saved=*reopened.GetScene().GetObject(reopened.GetScene().ObjectIds().at(0)).Model->Terrain->Surface();
    Check(saved.Splat.Weights==grid.Surface()->Splat.Weights && saved.Layers[2].TileMeters==1.75f &&
          saved.Layers[2].Image->Rgba==layer.Image->Rgba,"Scene round-trips painted weights, layer settings, and original tile pixels");
    Check(saved.Layers[2].NormalImage && saved.Layers[2].NormalImage->Rgba==layer.NormalImage->Rgba &&
          saved.Layers[2].NormalStrength==layer.NormalStrength && saved.Layers[2].Variation==layer.Variation &&
          Read(path).find("\"version\": 26")!=std::string::npos,"Scene v26 preserves the authored linear normal and variation");

    auto legacySurface=*grid.Surface();
    for (auto& old:legacySurface.Layers) {old.NormalImage.reset();old.NormalStrength=old.Variation=0;}
    grid.SetSurface(std::move(legacySurface));
    doc.SetTerrain(id,grid).Value();
    doc.Save(path).Value();
    reopened.Open(path).Value();
    const auto& old=*reopened.GetScene().GetObject(reopened.GetScene().ObjectIds().at(0)).Model->Terrain->Surface();
    Check(!old.Layers[2].NormalImage && old.Layers[2].NormalStrength==0 && old.Layers[2].Variation==0 &&
          Read(path).find("\"version\": 25")!=std::string::npos,"Scene v25 remains readable with its original sampling defaults");
    layer.NormalImage=std::make_shared<lv::ImageAsset>(lv::ImageAsset{320,2,std::vector<std::uint8_t>(320*2*4,128)});
    grid.SetSurfaceLayer(2,layer);
    doc.SetTerrain(id,grid).Value();
    doc.Save(path).Value();
    reopened.Open(path).Value();
    const auto& large=*reopened.GetScene().GetObject(reopened.GetScene().ObjectIds().at(0)).Model->Terrain->Surface();
    Check(large.Layers[2].NormalImage && large.Layers[2].NormalImage->Width==320 &&
        large.Layers[2].NormalImage->Rgba==layer.NormalImage->Rgba &&
        Read(path).find("\"version\": 29")!=std::string::npos,"v29 round-trips a larger tile without a water surface");
}

#if MINVEX_TEST_BOX_PHYSICS
void BoxPhysics() {
    const std::array<lv::PhysicsBox,5> boxes{{
        {{{-3,-1,-3},{3,0,3}},true},
        {{{-1,0,-1},{0.5f,0.25f,1}},true},
        {{{-0.5f,0,-1},{1,0.25f,1}},true},
        {{{-1,0.28f,-1},{1,1.28f,1}},false},
        {{{-0.5f,1.5f,-0.5f},{0.5f,2,0.5f}},false}}};
    auto contact = lv::CheckBoxSupport(boxes,3);
    Check(std::abs(contact.Gap-0.03)<1e-7 && !contact.CenterOverContact,"support measures a 3 cm gap");
    contact = lv::CheckBoxSupport(boxes,3,0.04);
    Check(contact.ContactFraction == 1 && contact.CenterOverContact,"overlapping supports are unioned without double counting");
    const auto preview = lv::PreviewBoxGravity(boxes);
    Check(boxes[3].Collider.Min.Y == 0.28f && preview[3].Box.Collider.Min.Y == 0.25f && preview[3].InContact,
          "gravity settles the lower box without modifying the plan");
    Check(preview[4].InContact && preview[4].Box.Collider.Min.Y == preview[3].Box.Collider.Max.Y,
          "upper box settles on lower box in the same preview");
    auto overlapping = boxes;
    overlapping[3].Collider.Min.Y = 0.2f;
    Rejects([&] { (void)lv::PreviewBoxGravity(overlapping); },"initial intersections are reported");
}
#endif
} // namespace

int main() {
    try {
        GeometryNormals();
        PresetAndBrush();
        ImportsAndPicking();
        IndexedPicking();
        TerrainDocument();
        TerrainSurfaceContract();
#if MINVEX_TEST_BOX_PHYSICS
        BoxPhysics();
#endif
    } catch (const std::exception& error) { Check(false,error.what()); }
    return Finish();
}
