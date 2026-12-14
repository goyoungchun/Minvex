#pragma once
#include <minvex/Geometry.h>
#include <string>
#include <string_view>

namespace lv {
using DataColor = std::array<float,4>;
struct ColorScale {
    double Minimum = 0, Maximum = 1;
    DataColor Low{.016f,.25f,.95f,1}, Middle{.02f,.88f,.62f,1}, High{1,.085f,.018f,1};
    DataColor Missing{.28f,.3f,.32f,1};
};
struct LegendEntry { double Value; DataColor Color; };
DataColor MapColor(double value, const ColorScale& scale = {}); // NaN marks missing data.
std::vector<LegendEntry> ColorLegend(const ColorScale& scale, unsigned ticks = 5);
std::string FormatDataLabel(double value, std::string_view unit = {}, unsigned decimals = 1);

// XY cells start at the origin, X fastest. Bars grow from Y=0.
// Depth 0 draws flat bars. Missing and zero-height bars leave their slots empty.
MeshData MakeHeatmap(std::span<const double> values, unsigned columns, const ColorScale& scale = {},
                     float width = 1, float height = 1);
std::optional<MeshData> MakeBarChart(std::span<const double> values, const ColorScale& scale = {},
                                     float unitHeight = 1, float depth = 0, float pitch = 1);

inline constexpr std::size_t MaxCloudPoints = 65536, MaxFieldVectors = 16384;
struct CloudPoint { Vec3 Position; double Value = 0; };
struct FieldVector { Vec3 Origin, Direction; };
MeshData MakePointCloud(std::span<const CloudPoint> points, float radius, const ColorScale& scale = {});
std::optional<MeshData> MakeVectorField(std::span<const FieldVector> vectors, float lengthScale,
                                        const ColorScale& magnitudeScale = {});
MeshData MakeTrajectory(std::span<const Vec3> samples, float radius, const ColorScale& indexScale = {},
                        unsigned sides = 8);

// X-fastest scalar samples. A planar grid has one Z layer.
struct ScalarGrid {
    unsigned Width, Height, Depth = 1;
    Vec3 Origin{}, Spacing{1,1,1};
    std::span<const float> Values;
};
struct ContourSegment { Vec3 Start, End; };
inline constexpr std::size_t MaxGridSamples = 262144;
std::vector<ContourSegment> MakeContours(const ScalarGrid& grid, float level);
std::optional<MeshData> MakeIsoSurface(const ScalarGrid& grid, float level);
} // namespace lv
