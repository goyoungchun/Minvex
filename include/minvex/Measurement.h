#pragma once

#include <minvex/Math.h>
#include <minvex/Result.h>
#include <span>
#include <vector>

namespace lv {
enum class MeasurementKind { Distance, Angle, Area };
enum class LengthUnit { Meter, Centimeter, Millimeter };

// Fixed world points in meters. The angle vertex is the middle point.
// Area uses a simple planar boundary without repeating the first point.
struct Measurement {
    MeasurementKind Kind = MeasurementKind::Distance;
    std::vector<Vec3> Points;
    std::string Label;
};

// Returns a length, degrees, or a squared length. Throws invalid_argument
// for invalid geometry or labels. Unit does not affect angles.
double Measure(const Measurement& item, LengthUnit unit = LengthUnit::Meter);
Result<void> SaveMeasurements(const std::filesystem::path& path, std::span<const Measurement> items);
Result<std::vector<Measurement>> LoadMeasurements(const std::filesystem::path& path);
} // namespace lv
