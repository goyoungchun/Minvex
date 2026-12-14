#include <minvex/Architecture.h>
#include <minvex/Gis.h>
#include <cmath>
#include <iostream>

#if defined(_WIN32)
int wmain(int argc,wchar_t** argv) try {
#else
int main(int argc,char** argv) try {
#endif
    using namespace lv;
    const bool verify=argc==3 && std::filesystem::path(argv[2])=="--check-fixture";
    if (argc!=2 && !verify) throw std::invalid_argument("Usage: minvex_sdk_spatial site.geojson [--check-fixture]");
    auto geo=LoadGeoJson(argv[1]);
    if (!geo) throw std::runtime_error(geo.Error().Message);
    const auto& parcel=geo.Value().at(0);
    if (parcel.Shape!=GeoShape::Polygon || parcel.Paths.size()!=1)
        throw std::invalid_argument("Expected a simple building outline.");
    const auto& ring=parcel.Paths.front();
    MapFrame frame(ring.front());
    FloorPlan plan;
    for (std::size_t i=0;i+1<ring.size();++i) {
        auto p=frame.Local(ring[i]);
        plan.Boundary.push_back({float(p.X),float(p.Z)});
    }
    for (std::size_t i=0;i<plan.Boundary.size();++i)
        plan.Walls.push_back({plan.Boundary[i],plan.Boundary[(i+1)%plan.Boundary.size()],.2f,{}});
    plan.Walls.front().Openings={{OpeningKind::Door,.5f,1,0,2.1f},{OpeningKind::Window,2,1.5f,.9f,1.3f}};
    Scene scene;
    auto floor=AddFloorPlan(scene,plan);
    auto tile=TileAt(ring.front(),21);
    if (verify && (floor.Walls.size()!=4 || floor.Doors.size()!=1 || floor.Windows.size()!=1 ||
                   tile.Zoom!=21 || tile.X!=1788276 || tile.Y!=812126))
        throw std::runtime_error("Pavilion floor or tile mismatch.");
    std::cout<<parcel.Name<<"  "<<floor.Walls.size()<<" walls, "<<floor.Doors.size()<<" door, "
             <<floor.Windows.size()<<" window, XYZ "<<tile.Zoom<<"/"<<tile.X<<"/"<<tile.Y<<"\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
