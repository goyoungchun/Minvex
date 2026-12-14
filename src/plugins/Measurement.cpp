#include <minvex/Measurement.h>
#include "Document.h"
#include <array>
#include <numbers>

namespace lv {
namespace {
using namespace detail::document;
constexpr std::size_t MaxBytes = 4 * 1024 * 1024, MaxItems = 1024, MaxPoints = 256;
constexpr std::array<std::string_view,3> Names{"distance","angle","area"};
struct Vector { double X,Y,Z; };

Vector Difference(Vec3 a, Vec3 b) {
    return {double(a.X)-b.X,double(a.Y)-b.Y,double(a.Z)-b.Z};
}
Vector Cross(Vector a, Vector b) {
    return {a.Y*b.Z - a.Z*b.Y, a.Z*b.X - a.X*b.Z, a.X*b.Y - a.Y*b.X};
}
double Dot(Vector a, Vector b) { return a.X*b.X + a.Y*b.Y + a.Z*b.Z; }
double Length(Vector v) { return std::hypot(v.X,v.Y,v.Z); }

struct Flat { double X, Y; };
double Side(Flat a, Flat b, Flat c) {
    return (b.X-a.X)*(c.Y-a.Y) - (b.Y-a.Y)*(c.X-a.X);
}
bool Intersects(Flat a, Flat b, Flat c, Flat d) {
    if (std::max(a.X,b.X) < std::min(c.X,d.X) || std::max(c.X,d.X) < std::min(a.X,b.X) ||
        std::max(a.Y,b.Y) < std::min(c.Y,d.Y) || std::max(c.Y,d.Y) < std::min(a.Y,b.Y)) return false;
    return Side(a,b,c)*Side(a,b,d) <= 0 && Side(c,d,a)*Side(c,d,b) <= 0;
}

double PolygonArea(std::span<const Vec3> points) {
    const auto n = points.size();
    Check(n >= 3 && n <= MaxPoints, "Area requires 3 to 256 boundary points.");
    Vector normal{};
    double extent = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const auto a = Difference(points[i], points[0]);
        const auto b = Difference(points[(i+1)%n], points[0]);
        const auto face = Cross(a,b);
        normal.X += face.X;
        normal.Y += face.Y;
        normal.Z += face.Z;
        extent = std::max(extent, Length(a));
    }
    const auto twiceArea = Length(normal);
    Check(twiceArea > extent*extent*1e-12, "Degenerate area.");
    // Drop the dominant normal axis to check crossings, retaining the 3D area.
    const auto x = std::abs(normal.X), y = std::abs(normal.Y), z = std::abs(normal.Z);
    std::vector<Flat> flat;
    for (auto p : points) {
        auto v = Difference(p, points[0]);
        Check(std::abs(Dot(normal,v)) <= twiceArea*extent*1e-6, "Area boundary is not planar.");
        flat.push_back(x >= y && x >= z ? Flat{v.Y,v.Z} : y >= z ? Flat{v.X,v.Z} : Flat{v.X,v.Y});
    }
    for (std::size_t i = 0; i < n; ++i) {
        auto a = flat[i], b = flat[(i+1)%n];
        Check(Side(a,b,flat[(i+2)%n]) != 0, "Repeated or collinear boundary point.");
        for (std::size_t j = i+2; j < n; ++j) {
            if (i == 0 && j == n-1) continue;
            if (Intersects(a,b,flat[j],flat[(j+1)%n]))
                throw std::invalid_argument("Area boundary intersects itself.");
        }
    }
    return twiceArea*.5;
}
}

double Measure(const Measurement& item, LengthUnit unit) {
    double scale = 1;
    switch (unit) {
    case LengthUnit::Meter: break;
    case LengthUnit::Centimeter: scale = 100; break;
    case LengthUnit::Millimeter: scale = 1000; break;
    default: throw std::invalid_argument("Unknown length unit.");
    }
    Check(ValidText(item.Label,1024), "Invalid measurement label.");
    const auto& p = item.Points;
    Check(p.size() <= MaxPoints, "Too many measurement points.");
    for (auto point : p) (void)Mat4::Translation(point);
    switch (item.Kind) {
    case MeasurementKind::Distance: {
        Check(p.size() == 2, "Distance requires two points.");
        auto distance = Length(Difference(p[0],p[1]));
        Check(distance > 0, "Distance endpoints coincide.");
        return distance*scale;
    }
    case MeasurementKind::Angle: {
        Check(p.size() == 3, "Angle requires three points.");
        auto a = Difference(p[0],p[1]), b = Difference(p[2],p[1]);
        Check(Length(a) > 0 && Length(b) > 0, "Zero-length angle arm.");
        return std::atan2(Length(Cross(a,b)), Dot(a,b)) * 180 / std::numbers::pi;
    }
    case MeasurementKind::Area: return PolygonArea(p)*scale*scale;
    default: throw std::invalid_argument("Unknown measurement type.");
    }
}

Result<void> SaveMeasurements(const std::filesystem::path& path, std::span<const Measurement> items) {
    return detail::document::File<void>(path, [&] {
        Check(items.size() <= MaxItems, "Too many measurements.");
        auto list = Json::array();
        for (const auto& item : items) {
            (void)Measure(item);
            auto points = Json::array();
            for (auto p : item.Points) points.push_back({p.X,p.Y,p.Z});
            list.push_back({{"kind",Names[static_cast<std::size_t>(item.Kind)]},
                            {"label",item.Label},{"points",std::move(points)}});
        }
        detail::WriteJsonFile({{"format","MinvexMeasurements"},{"version",1},{"items",std::move(list)}}, path, MaxBytes);
        return Result<void>::Success();
    });
}

Result<std::vector<Measurement>> LoadMeasurements(const std::filesystem::path& path) {
    return detail::document::File<std::vector<Measurement>>(path, [&] {
        auto root = detail::ReadJsonFile(path, MaxBytes);
        Keys(root, {"format","version","items"});
        Header(root, "MinvexMeasurements");
        const auto& list = root.at("items");
        Check(list.is_array() && list.size() <= MaxItems, "Invalid measurements array.");
        std::vector<Measurement> items;
        for (const auto& obj : list) {
            Keys(obj, {"kind","points","label"});
            const auto type = std::ranges::find(Names, Name(obj.at("kind")));
            Check(type != Names.end(), "Unknown measurement type.");
            const auto& points = obj.at("points");
            Check(points.is_array() && points.size() <= MaxPoints, "Invalid measurement points.");
            auto& item = items.emplace_back();
            item.Kind = static_cast<MeasurementKind>(type - Names.begin());
            item.Label = obj.at("label").get<std::string>();
            for (const auto& p : points) item.Points.push_back(Point(p));
            (void)Measure(item);
        }
        return Result<std::vector<Measurement>>::Success(std::move(items));
    });
}
} // namespace lv
