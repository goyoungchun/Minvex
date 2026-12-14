#pragma once
#include <minvex/Volume.h>
#include <minvex/Result.h>

namespace lv {
enum class FieldQuantity { Temperature, Concentration, Velocity };
struct FieldFrame {
    FieldQuantity Quantity=FieldQuantity::Temperature;
    double Seconds=0;
    unsigned Width=1, Height=1, Depth=1;
    Vec3 Origin{}, Spacing{1,1,1};
    std::vector<float> Values; // Kelvin or kg/m^3
    std::vector<Vec3> Velocity; // m/s, mutually exclusive with Values
    ScalarGrid Grid() const &; // Borrowed, scalar only
    ScalarGrid Grid() const && = delete;
};
Result<FieldFrame> LoadField(const std::filesystem::path& path);
std::vector<FieldVector> FlowVectors(const FieldFrame& field,unsigned stride=1);
// Educational explicit diffusion, constant coefficient (m^2/s), fixed boundary samples.
FieldFrame Diffuse(const FieldFrame& field,double diffusivity,double seconds);
} // namespace lv
