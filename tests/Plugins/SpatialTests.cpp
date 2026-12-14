#include <minvex/Architecture.h>
#include <minvex/Exchange.h>
#include <minvex/Gis.h>
#include <cmath>
#include <fstream>
#include <iostream>

namespace {
using namespace lv;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (false)
template<class F> void Reject(F f) {
    try { f(); } catch (const std::invalid_argument&) {return;}
    throw std::runtime_error("Expected rejection.");
}
void Near(double a,double b,double eps=1e-8) {
    CHECK(std::isfinite(a) && std::abs(a-b)<=eps);
}
void Plan() {
    Scene scene;
    FloorPlan plan;
    plan.Boundary={{0,0},{5,0},{5,4},{0,4}};
    plan.Elevation=2;
    plan.Walls={{{0,0},{5,0},.2f,{{OpeningKind::Door,.5f,1,0,2},{OpeningKind::Window,2,2,1,1.4f}}},
                {{5,0},{5,4},.2f,{{OpeningKind::Window,1,1,1,1}}}};
    const auto floor=AddFloorPlan(scene,plan);
    CHECK(floor.Walls.size()==2 && floor.Doors.size()==1 && floor.Windows.size()==2);
    auto front=[&](float x,float y){return scene.PickSurface({{x,y,1},{0,0,-1}});};
    CHECK(front(1,3).value().Object==floor.Doors[0] && front(3,3.5f).value().Object==floor.Windows[0]);
    scene.SetVisible(floor.Doors[0],false);
    for (auto id:floor.Windows) scene.SetVisible(id,false);
    CHECK(!front(1,3) && !front(3,3.5f) && front(3,2.5f) && front(1,4.5f));
    CHECK(!scene.PickSurface({{6,3.5f,1.5f},{-1,0,0}}));
    CHECK(scene.PickSurface({{6,3.5f,3},{-1,0,0}}));
    auto support=scene.PickSurface({{2,10,2},{0,-1,0}});
    CHECK(support && support->Object==floor.Slab);
    Near(support->Position.Y,2,1e-5);
    auto n=scene.Size();
    plan.Walls.back().Openings.push_back({OpeningKind::Window,1,2,1.5f,1});
    Reject([&]{AddFloorPlan(scene,plan);});
    CHECK(scene.Size()==n);
    plan.Walls.back().Openings.back().Offset=5;
    Reject([&]{AddFloorPlan(scene,plan);});
    CHECK(scene.Size()==n);
    scene.RemoveObject(floor.Root);
    CHECK(scene.Size()==0);
    plan.Walls={{{0,0},{5,0},.2f,{{OpeningKind::Window,1,1,.1f,2.9f}}}};
    CHECK(AddFloorPlan(scene,plan).Windows.size()==1);
}

void Maps() {
    GeoPoint site{126.978,37.5665,32};
    MapFrame a(site), b({127,37.55,12});
    const auto target=GeoPoint{126.979,37.567,42};
    auto local=a.Local(target);
    CHECK(local.X>0 && local.Z<0 && local.Y==10);
    auto origin=a.Local(site);
    Near(origin.X,0);
    Near(origin.Z,0);
    auto changed=a.Rebase(local,b);
    Near(changed.Y,30);
    auto back=b.Geographic(changed);
    Near(back.Longitude,target.Longitude,1e-10);
    Near(back.Latitude,target.Latitude,1e-10);
    Near(back.Altitude,target.Altitude);
    std::cout<<"Rebase error (degrees) "<<std::hypot(target.Longitude-back.Longitude,target.Latitude-back.Latitude)<<"\n";
    Near(ProjectMercator({180,0}).East,20037508.342789244);
    Near(ProjectMercator({0,45}).North,5621521.486192066);
    Near(MapFrame({179.999,0}).Local({-179.999,0}).X,222.6389815865,1e-6);
    Reject([]{ProjectMercator({0,90});});
    Reject([]{GetTileBounds({1,0,0});});
    Reject([]{TileAt({},23);});
    CHECK(TileAt({0,0},1).X==1 && TileAt({0,0},1).Y==1 && TileAt({180,0},2).X==3);
    TileId id=TileAt(site,21);
    CHECK(id.X==1788276 && id.Y==812126);
    TileId next{id.X+1,id.Y,id.Zoom};
    auto bounds=GetTileBounds(id);
    CHECK(TileAt(bounds.NorthWest,21).X==id.X && TileAt(bounds.NorthWest,21).Y==id.Y);
    Near(bounds.SouthEast.Longitude,GetTileBounds(next).NorthWest.Longitude);
    const ImageAsset image{1,1,{0,0,0,255}};
    auto first=MakeMapTile(a,id,image,"Test raster"), second=MakeMapTile(a,next,image,"Test raster");
    CHECK(first.Attribution=="Test raster" && first.Model->Textures.size()==1);
    CHECK(first.Model->ModelBounds.Max.X==second.Model->ModelBounds.Min.X);
    const auto& vertices=first.Model->Meshes[0].Primitives[0].Geometry.Vertices;
    CHECK(vertices[0].TexCoord[1]==0 && vertices[1].TexCoord[1]==1 && vertices[1].Position[2]>vertices[0].Position[2]);
    Reject([&]{MakeMapTile(a,id,image,"  ");});
    Reject([&]{MakeMapTile(a,id,{},"Test");});
}

void Files() {
    auto path="spatial-test.json";
    std::ofstream(path)<<R"({"type":"GeometryCollection","geometries":[{"type":"MultiPoint","coordinates":[[1,2],[3,4,5]]},{"type":"Polygon","coordinates":[[[0,0],[5,0],[0,5],[0,0]],[[1,1],[1,2],[2,1],[1,1]]]}]})";
    auto geo=LoadGeoJson(path);
    CHECK(geo && geo.Value().size()==3 && geo.Value()[1].Paths.front()[0].Altitude==5 && geo.Value()[2].Paths.size()==2);
    for (auto doc:{R"({"type":"Point","coordinates":[181,0]})",
                  R"({"type":"Polygon","coordinates":[[[1,1],[2,1],[1,2],[2,2]]]})",
                  R"({"type":"LineString","coordinates":[[1,1]]})",
                  R"({"type":"Point","coordinates":[1,1],"crs":{}})"}) {
        std::ofstream(path)<<doc;
        CHECK(LoadGeoJson(path).Error().Code==ErrorCode::InvalidData);
    }
    const std::string prefix=R"({"format":"MinvexExchange","version":1,"source":"STEP","metersPerUnit":1,"unit":"m","nodes":[{"name":"A","kind":"Part","bounds":[[10000000,0,0],[10000000.001,1,0]],"vertices":[[10000000,0,0],[10000000.001,0,0],[10000000,1,0]],)";
    std::ofstream(path)<<prefix<<R"("parent":null,"indices":[0,1,2]}]})";
    auto loaded=LoadExchange(path);
    CHECK(loaded && loaded.Value().OriginMeters[0]==10000000);
    auto& model=loaded.Value();
    Near(model.Nodes[0].Model->ModelBounds.Max.X,.001);
    model.Nodes[0].Parent=0;
    Scene scene;
    Reject([&]{AddExchange(scene,model);});
    CHECK(scene.Size()==0);
    for (auto end:{R"("parent":0,"indices":[0,1,2]}]})", R"("parent":null,"indices":[0,1,3]}]})"}) {
        std::ofstream(path)<<prefix<<end;
        CHECK(LoadExchange(path).Error().Code==ErrorCode::InvalidData);
    }
}
}
int main() try {
    Plan();
    Maps();
    Files();
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
