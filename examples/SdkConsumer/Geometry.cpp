#include <minvex/Geometry.h>
#include <cmath>
#include <iostream>
#include <numbers>
#include <set>
#include <stdexcept>

int main() try {
    using namespace lv;
    // Drill a centered hole along Y, using the same plate for all twelve objects.
    auto plate = CombineSolids(MakeBox({2,.25f,2}),MakeCylinder(.5f,1,32),SolidOperation::Difference);
    if (!plate) throw std::runtime_error("Missing plate.");
    const double volume = SolidVolume(*plate);
    const double boreArea = 32 * .5 * .5 * .5 * std::sin(2 * std::numbers::pi / 32);
    if (std::abs(volume - (4-boreArea)*.25) > 1e-5) throw std::runtime_error("Unexpected bore volume.");

    Scene scene;
    auto model = MakeGeometryModel(std::move(*plate));
    auto plates = AddModelArray(scene,model,{},{4,1,3},{2.25f,0,2.25f});
    auto accent = scene.GetMaterial(plates.front(),0);
    accent.BaseColor = {0,.5f,.75f,1};
    scene.SetMaterial(plates.front(),0,accent);
    std::set<ModelHandle> unique;
    for (auto id : plates) unique.insert(scene.GetObject(id).Model);
    if (plates.size() != 12 || unique.size() != 1 || scene.GetMaterial(plates.back(),0).BaseColor == accent.BaseColor)
        throw std::runtime_error("Unexpected instance sharing.");

    // Only vertex and index data. Scene object, allocator and GPU costs are separate.
    const auto bytes = InspectModel(*model).GeometryBytes;
    if (!bytes) throw std::runtime_error("Missing geometry data.");
    std::cout << "Plate volume " << volume << ", " << plates.size() << " plates, "
              << unique.size() << " shared model, " << bytes << " geometry bytes ("
              << plates.size()*bytes << " if duplicated).\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
