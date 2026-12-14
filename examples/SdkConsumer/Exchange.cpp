#include <minvex/Exchange.h>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void Check(bool ok) {
    if (!ok) throw std::runtime_error("Exchange fixture mismatch.");
}
void Near(double actual, double expected) {
    Check(std::abs(actual-expected)<1e-8);
}
}

#if defined(_WIN32)
int wmain(int argc,wchar_t** argv) try {
#else
int main(int argc,char** argv) try {
#endif
    using namespace lv;
    bool verify=argc==3 && std::filesystem::path(argv[2])=="--check-fixture";
    if (argc!=2 && !verify) throw std::runtime_error("Usage: minvex_sdk_exchange model.json [--check-fixture]");
    auto loaded=LoadExchange(argv[1]);
    if (!loaded) throw std::runtime_error(loaded.Error().Message);
    const auto& model=loaded.Value();
    Scene scene;
    auto group=AddExchange(scene,model);
    std::cout<<model.Source<<" in "<<model.Unit<<", "<<group.Objects.size()<<" nodes\n";
    for (const auto& node : model.Nodes) {
        if (!node.BoundsMeters) continue;
        const auto [x,y,z]=node.BoundsMeters->Size();
        std::cout<<node.Name<<"  "<<x<<" x "<<y<<" x "<<z<<" m\n";
        for (double radius:node.CylinderRadiiMeters) std::cout<<"Cylinder radius "<<radius<<" m\n";
    }
    if (!verify) return 0;
    const auto& nodes=model.Nodes;
    for (std::size_t i=0;i<nodes.size();++i)
        Check(scene.GetObject(group.Objects[i]).Parent==(nodes[i].Parent ? group.Objects[*nodes[i].Parent] : group.Root));
    if (model.Source=="IFC") {
        Near(model.MetersPerUnit,.001);
        Check(nodes.size()==7 && nodes[2].Kind=="IfcBuildingStorey" && nodes[3].Kind=="IfcBuildingStorey");
        Check(nodes[4].Parent==2 && nodes[5].Parent==4 && nodes[6].Parent==3 && !nodes[5].Model);
        Near(nodes[5].BoundsMeters.value().Size()[0],2);
        Near(nodes[6].BoundsMeters.value().Min[1],3);
        const auto hit=[&](float x,float y){return scene.PickSurface({{x,y,1},{0,0,-1}}).has_value();};
        Check(hit(.5f,1.5f) && !hit(2,1.5f) && hit(2,4.5f));
    } else {
        const bool step=model.Source=="STEP";
        Near(model.MetersPerUnit,step?.001:.0254);
        if (step) Check(nodes.size()==3 && nodes[0].Kind=="Assembly" && nodes[1].Parent==0 && nodes[2].Parent==0);
        const auto& part=nodes.at(step?1:0);
        Near(part.BoundsMeters.value().Size()[1],.0508);
        Near(part.BoundsMeters.value().Min[0],step?.0746:-.0254);
        Near(part.CylinderRadiiMeters.at(0),.0254);
    }
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
