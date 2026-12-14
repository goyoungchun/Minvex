#include <minvex/Visualization.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <numbers>

namespace {
using namespace lv;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)
template<class F> void Reject(F f) {
    try { f(); } catch (const std::invalid_argument&) {return;}
    throw std::runtime_error("Invalid data accepted.");
}
void Charts() {
    ColorScale scale{-10,10};
    const auto legend=ColorLegend(scale,3);
    const double values[]={-10,0,10,NAN};
    const auto heat=MakeHeatmap(values,2,scale,2,3);
    CHECK(heat.Vertices.size()==16 && heat.Indices.size()==24);
    CHECK(legend[0].Color==scale.Low && legend[1].Color==scale.Middle && legend[2].Color==scale.High);
    for (std::size_t i=0;i<3;++i)
        CHECK(legend[i].Value==values[i] && heat.Vertices[4*i].Color==legend[i].Color);
    CHECK(heat.Vertices[12].Color==scale.Missing && heat.Vertices[12].Position[1]==3);
    CHECK(MapColor(99,scale)==scale.High && MapColor(-11,scale)==scale.Low);
    CHECK(FormatDataLabel(0,"C",2)=="0.00 C" && FormatDataLabel(NAN,"W")=="N/A");
    auto flat=MakeBarChart(values,scale,.1f), solid=MakeBarChart(values,scale,.1f,.5f);
    CHECK(flat && flat->Indices.size()==12 && flat->Vertices[0].Position[1]==-1);
    CHECK(solid && std::abs(SolidVolume(*solid)-.8)<1e-6);
    const double blank[]={NAN,0};
    CHECK(!MakeBarChart(blank));
    Reject([&]{MakeHeatmap(values,3);});
    Reject([]{MapColor(INFINITY);});
    Reject([]{MapColor(0,{1,1});});
    Reject([]{ColorLegend({},1);});
}
void Space() {
    const FieldVector arrows[]={{{1,0,1},{0,2,0}},{{0,0,0},{-1,0,0}},{{},{}}};
    auto field=MakeVectorField(arrows,.5f,{0,2});
    CHECK(field && field->Vertices.size()==96 && SolidVolume(*field)>0);
    CHECK(field->Vertices[10].Position[1]==1 && field->Vertices[10].Color==ColorScale{}.High);
    CHECK(!MakeVectorField(std::span(arrows).last(1),1));
    const Vec3 path[]={{1,0,0},{2,0,0},{2,2,0}};
    auto tube=MakeTrajectory(path,.05f);
    CHECK(tube.Vertices.front().Color==ColorScale{}.Low && tube.Vertices.back().Color==ColorScale{}.High);
    std::vector<CloudPoint> cloud(MaxCloudPoints);
    for (std::size_t i=0;i<cloud.size();++i) cloud[i]={{float(i%256),float(i/256),1},double(i%2)};
    auto t=std::chrono::steady_clock::now();
    auto points=MakePointCloud(cloud,.125f);
    auto dt=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t);
    CHECK(points.Vertices.size()==cloud.size()*6 && points.Indices.size()==cloud.size()*24);
    CHECK(points.Vertices[6].Position[0]==1.125f && points.Vertices[6].Color==ColorScale{}.High);
    auto bytes=InspectModel(*MakeGeometryModel(std::move(points))).GeometryBytes;
    CHECK(bytes<=48*1024*1024);
    std::cout<<cloud.size()<<" samples, "<<bytes<<" geometry bytes, CPU generation "<<dt.count()<<" ms\n";
    cloud.emplace_back();
    Reject([&]{MakePointCloud(cloud,1);});
    Reject([]{MakeVectorField(std::vector<FieldVector>(MaxFieldVectors+1),1);});
}
void Fields() {
    const float plane[]={-1,0,1,-1,0,1,-1,0,1,-1,0,1};
    ScalarGrid grid{3,2,1,{-2,1,3},{2,4,5},std::span(plane).first(6)};
    auto contours=MakeContours(grid,0);
    CHECK(contours.size()==1 && contours[0].Start.X==0 && contours[0].End.Y==5);
    CHECK(MakeContours(grid,2).empty());
    grid.Depth=2;
    grid.Values=plane;
    auto slab=MakeIsoSurface(grid,.25f);
    CHECK(slab);
    for (auto& v : slab->Vertices) CHECK(v.Position[0]==.5f && v.Normal[0]==1);
    CHECK(!MakeIsoSurface(grid,-2));
    Reject([&]{MakeContours(grid,0);});
    Reject([&]{MakeIsoSurface(grid,NAN);});
    grid.Width=0xffffffffu;
    Reject([&]{MakeIsoSurface(grid,0);});

    constexpr unsigned n=25;
    std::vector<float> values;
    for (int z=-12;z<=12;++z) for (int y=-12;y<=12;++y) for (int x=-12;x<=12;++x)
        values.push_back(float(x*x+y*y+z*z)*.01f);
    auto sphere=MakeIsoSurface({n,n,n,{-1.2f,-1.2f,-1.2f},{.1f,.1f,.1f},values},1.f);
    CHECK(sphere);
    double error=0;
    for (auto& v:sphere->Vertices) {
        auto [x,y,z]=v.Position;
        error=std::max(error,std::abs(std::hypot(x,y,z)-1.));
        CHECK(x*v.Normal[0]+y*v.Normal[1]+z*v.Normal[2]>0);
    }
    auto volume=SolidVolume(*sphere);
    std::cout<<"Sphere max radius error "<<error<<", volume "<<volume<<"\n";
    CHECK(error<.004 && std::abs(volume-4*std::numbers::pi/3)<.04);
}
}
int main() try {
    Charts();
    Space();
    Fields();
    return 0;
} catch(const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
