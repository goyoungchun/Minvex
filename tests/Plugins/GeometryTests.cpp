#include <minvex/Geometry.h>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <numbers>

namespace {
using namespace lv;
constexpr double Pi = std::numbers::pi;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)
void Near(double actual, double expected, double tolerance = 1e-5) {
    if (!std::isfinite(actual) || std::abs(actual-expected) > tolerance)
        throw std::runtime_error("Got " + std::to_string(actual) + ", expected " + std::to_string(expected));
}
template<class F> void Reject(F f) {
    try { f(); } catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("Expected invalid geometry to be rejected.");
}
double CheckMesh(const MeshData& mesh) {
    ValidateMesh(mesh);
    for (const auto& v : mesh.Vertices)
        Near(std::hypot(v.Normal[0],v.Normal[1],v.Normal[2]),1);
    for (std::size_t i=0; i<mesh.Indices.size(); i+=3) {
        auto& a = mesh.Vertices[mesh.Indices[i]];
        auto& b = mesh.Vertices[mesh.Indices[i+1]];
        auto& c = mesh.Vertices[mesh.Indices[i+2]];
        double dot = 0;
        for (int k = 0; k<3; ++k) {
            auto j = (k+1)%3, l = (k+2)%3;
            auto x = (double(b.Position[j])-a.Position[j])*(double(c.Position[l])-a.Position[l]);
            auto y = (double(b.Position[l])-a.Position[l])*(double(c.Position[j])-a.Position[j]);
            dot += (x-y)*(a.Normal[k]+b.Normal[k]+c.Normal[k]);
        }
        CHECK(dot > 0);
    }
    return SolidVolume(mesh);
}

void Shapes() {
    Near(CheckMesh(MakeBox({2,3,4})),24);
    double circle = 16*std::sin(Pi/16);
    Near(CheckMesh(MakeCylinder(1,3)),3*circle);
    Near(CheckMesh(MakeCone(1,3)),circle);
    Near(CheckMesh(MakeSphere(1,64,16)),4*Pi/3,.02);
    Near(CheckMesh(MakeCapsule(1,4,64,16)),10*Pi/3,.04);
    Near(CheckMesh(MakeCapsule(1,2)),SolidVolume(MakeSphere(1)));
    const auto capsule = MakeGeometryModel(MakeCapsule(.5f,4));
    Near(capsule->ModelBounds.Max.Y,2);
    Near(capsule->ModelBounds.Min.X,-.5);
    Near(capsule->ModelBounds.Max.Z,.5);
    const ProfilePoint lathe[] = {{1,-1},{.5f,0},{1,1}};
    Near(CheckMesh(MakeRevolution(lathe)),circle*3.5/3);
    Reject([] { MakeBox({1,1,0}); });
    Reject([] { MakeSphere(NAN); });
    Reject([] { MakeCone(-1,2); });
    Reject([] { MakeCapsule(1,1); });
    Reject([] { MakeSphere(1,32,129); });
    Reject([] { MakeCylinder(1,1,257); });
    Reject([] { MakeCylinder(1,1,2); });
    Reject([] { const ProfilePoint p[] = {{1,0},{0,1},{1,2}}; MakeRevolution(p); });
}

void Paths() {
    const ProfilePoint lShape[] = {{0,0},{0,2},{1,2},{1,1},{2,1},{2,0}};
    Near(CheckMesh(MakeExtrusion(lShape,2)),6);
    const Vec3 line[] = {{0,0,0},{3,4,0}};
    Near(CheckMesh(MakeSweep(lShape,line)),15);
    const auto pipe = MakePipe(line,1,.5f,32);
    const double circle = 16*std::sin(Pi/16);
    Near(CheckMesh(pipe),5*.75*circle);
    Near(CheckMesh(MakeTube(line,1,32)),5*circle);
    const Vec3 curve[] = {{0,0,0},{1,1,0},{3,1,1},{4,0,2}};
    const auto path = SampleCatmullRom(curve,5);
    CHECK(path.size()==16 && path.front().X==0 && path[5].X==1 && path.back().Z==2);
    CHECK(CheckMesh(MakePipe(path,.05f,.03f)) > 0);
    const Vec3 loop[] = {{2,0,0},{0,2,1},{-2,0,0},{0,-2,0}};
    const auto closed = SampleCatmullRom(loop,8,true);
    CHECK(closed.size()==32);
    auto tube = MakeTube(closed,.12f,24,true);
    CHECK(CheckMesh(tube) > 0);
    CHECK(CheckMesh(MakePipe(closed,.12f,.09f,24,true)) > 0);
    for (std::size_t i=0;i<=24;++i) {
        auto& first = tube.Vertices[i];
        auto& last = tube.Vertices[closed.size()*25+i];
        CHECK(first.Position == last.Position && first.Normal == last.Normal);
        CHECK(first.TexCoord[1] == 0 && last.TexCoord[1] == 1);
    }
    const ProfilePoint square[] = {{-.1f,-.1f},{.1f,-.1f},{.1f,.1f},{-.1f,.1f}};
    CHECK(CheckMesh(MakeSweep(square,closed,true)) > 0);
    Reject([&] { MakePipe(line,.1f,.1f); });
    Reject([&] { MakeTube(line,.1f,12,true); });
    Reject([] { const Vec3 p[] = {{},{}}; MakeTube(p,1); });
    Reject([] { const Vec3 p[] = {{},{1,0,0},{}}; MakeTube(p,1); });
    Reject([] { const ProfilePoint p[] = {{0,0},{2,2},{0,2},{1,0}}; MakeExtrusion(p,1); });
    Reject([&] { SampleCatmullRom(loop,0); });
    Reject([] { std::vector<Vec3> p(4096); SampleCatmullRom(p,256); });
}

void Arrays() {
    Scene scene;
    const auto parent = scene.CreateObject();
    scene.SetTransform(parent,{{1,2,3}});
    auto model = MakeGeometryModel(MakeCylinder(1,1));
    auto ids = AddModelArray(scene,model,{{2,0,0}},{3,2,2},{4,5,-6},parent);
    CHECK(ids.size()==12 && scene.Size()==13);
    for (std::size_t i=0;i<ids.size();++i) {
        CHECK(scene.GetObject(ids[i]).Model == model);
        auto p = scene.GetWorldTransform(ids[i]).TransformPoint({});
        Near(p.X,3.+4.*(i%3));
        Near(p.Y,2.+5.*((i/3)%2));
        Near(p.Z,3.-6.*(i/6));
    }
    auto changed = scene.GetMaterial(ids[0],0);
    changed.BaseColor[0] = .25f;
    scene.SetMaterial(ids[0],0,changed);
    CHECK(scene.GetMaterial(ids[1],0).BaseColor[0] == 1);
    Reject([&] { AddModelArray(scene,model,{},{0,1,1},{}); });
    Reject([&] { AddModelArray(scene,model,{},{4096,2,1},{}); });
    Reject([&] { AddModelArray(scene,model,{},{3,1,1},{std::numeric_limits<float>::max(),0,0}); });
    CHECK(scene.Size()==13);
}

void Solids() {
    using enum SolidOperation;
    auto cube = MakeBox({2,2,2});
    const auto volume = [&](const MeshData& right,SolidOperation op,Transform t = {}) {
        auto mesh = CombineSolids(cube,right,op,t);
        return mesh ? CheckMesh(*mesh) : 0.;
    };
    Near(volume(cube,Union,{{1,0,0}}),12);
    Near(volume(cube,Intersection,{{1,0,0}}),4);
    Near(volume(cube,Difference,{{1,0,0}}),4);
    Near(volume(cube,Union),8);
    Near(volume(cube,Intersection),8);
    Near(volume(cube,Difference),0);
    Near(volume(cube,Union,{{2,0,0}}),16);
    Near(volume(cube,Intersection,{{2,0,0}}),0);
    Near(volume(cube,Difference,{{2,0,0}}),8);
    Near(volume(cube,Union,{{3,0,0}}),16);
    Near(volume(cube,Intersection,{{3,0,0}}),0);
    Reject([&] { volume(cube,Union,{{2,2,0}}); });
    auto ball = MakeSphere(1);
    const Transform offset{{1,0,0}};
    Near(volume(ball,Intersection,offset),SolidVolume(ball)/2,1e-4);
    Near(volume(ball,Union,offset),8+SolidVolume(ball)/2,1e-4);
    Near(volume(ball,Difference,offset),8-SolidVolume(ball)/2,1e-4);
    const auto twoBalls = [&](SolidOperation op) {
        const auto mesh = CombineSolids(ball,ball,op,offset);
        CHECK(mesh.has_value());
        return CheckMesh(*mesh);
    };
    Near(twoBalls(Union)+twoBalls(Intersection),2*SolidVolume(ball),1e-4);
    Near(volume(cube,Difference,{{},{},{-.5f,.5f,.5f}}),7);
    auto cylinder = MakeCylinder(.5f,3,32);
    Near(volume(cylinder,Difference),8-8*std::sin(Pi/16),2e-5);
    const Transform tilt{{.3f,.2f,.1f},{.15f,.25f,.05f,1}};
    const double intersection = volume(cube,Intersection,tilt);
    CHECK(intersection > 0 && intersection < 8);
    Near(volume(cube,Union,tilt),16-intersection,1e-4);
    Near(volume(cube,Difference,tilt),8-intersection,1e-4);
    auto open = cube;
    open.Indices.resize(33);
    Reject([&] { SolidVolume(open); });
    Reject([&] { CombineSolids(cube,open,Union); });
    auto reversed = cube;
    std::swap(reversed.Indices[0],reversed.Indices[1]);
    Reject([&] { SolidVolume(reversed); });
    Reject([&] { CombineSolids(cube,MakePipe(std::array<Vec3,2>{{{0,-1,0},{0,1,0}}},1,.5f),Union); });
}
}

int main() try {
    Shapes();
    std::cout << "Primitives passed.\n";
    Paths();
    std::cout << "Paths passed.\n";
    Arrays();
    std::cout << "Arrays passed.\n";
    Solids();
    std::cout << "Solids passed.\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
