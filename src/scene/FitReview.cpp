#include <minvex/FitReview.h>
#include "../assets/GarmentPatterns.h"
#include "../assets/HumanFields.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <set>

namespace lv {
namespace {
struct Point { float X, Z; };
float Cross(Point a, Point b) { return a.X*b.Z - a.Z*b.X; }
constexpr std::size_t count = 128;
constexpr float step = 2.f * std::numbers::pi_v<float> / count;
using Ring = std::array<float, count>;
const auto directions = [] {
    std::array<Point, count> rays;
    for (std::size_t i = 0; i < count; ++i) {
        const float angle = static_cast<float>(i) * step;
        rays[i] = {std::cos(angle), std::sin(angle)};
    }
    return rays;
}();

// Cut triangles at a fixed height, then take the first hit looking out from the torso.
// A second layer, a pocket or a separate sleeve cannot add another loop to the tape.
std::optional<Ring> Trace(const MeshData& mesh, float height, Point center) {
    Ring radius;
    radius.fill(std::numeric_limits<float>::infinity());
    for (std::size_t i = 0; i < mesh.Indices.size(); i += 3) {
        std::array<Point, 2> cut;
        std::size_t hits = 0;
        for (std::size_t j = 0; j < 3; ++j) {
            const auto& a = mesh.Vertices.at(mesh.Indices.at(i+j)).Position;
            const auto& b = mesh.Vertices.at(mesh.Indices.at(i+(j+1)%3)).Position;
            if ((a[1] < height) == (b[1] < height)) { continue; }
            const float t = (height-a[1])/(b[1]-a[1]);
            cut[hits++] = {std::lerp(a[0], b[0], t)-center.X, std::lerp(a[2], b[2], t)-center.Z};
        }
        if (hits != 2) { continue; }
        const Point edge{cut[1].X-cut[0].X, cut[1].Z-cut[0].Z};
        for (std::size_t j = 0; j < count; ++j) {
            const float denominator = Cross(directions[j], edge);
            if (denominator == 0) { continue; }
            const float u = Cross(cut[0], directions[j])/denominator;
            if (u < -1.e-5f || u > 1.00001f) { continue; }
            const float distance = Cross(cut[0], edge)/denominator;
            if (distance > 0) { radius[j] = std::min(radius[j], distance); }
        }
    }
    if (!std::ranges::all_of(radius, [](float r) { return std::isfinite(r); })) { return std::nullopt; }
    return radius;
}

float TapeCm(const Ring& radius) {
    // Cauchy's perimeter formula integrates projected widths, spanning folds like a taut tape.
    float widthSum = 0;
    for (std::size_t i = 0; i < count/2; ++i) {
        float lo = 0, hi = 0;
        for (std::size_t j = 0; j < count; ++j) {
            const float projection = radius[j] * directions[(j+count-i)%count].X;
            lo = std::min(lo, projection);
            hi = std::max(hi, projection);
        }
        widthSum += hi-lo;
    }
    return widthSum * step * 100.f;
}

// At an armhole a lateral ray can reach the cuff through the inside of the sleeve.
// Continue the side seam from below the armhole, allowing for the wearer's chest taper.
void LimitSleeves(Ring& chest, const MeshData& mesh, const detail::GarmentFigure& figure,
                  float height, float bodyWidth) {
    const float drop = .05f * figure.Height;
    const auto lower = figure.Section(height-drop);
    const auto torso = Trace(mesh, height-drop, {lower.X, lower.Z});
    if (!torso) { return; }
    float halfWidth = 0;
    for (std::size_t i = 0; i < count; ++i) {
        halfWidth = std::max(halfWidth, std::abs(directions[i].X) * (*torso)[i]);
    }
    const auto limit = halfWidth + std::max(.25f*drop, bodyWidth-lower.Width);
    for (std::size_t i = 0; i < count; ++i) {
        const float x = std::abs(directions[i].X);
        if (chest[i]*x > limit) { chest[i] = limit/x; }
    }
}

void MeasureSpans(GarmentMeasurements& result, const detail::GarmentFigure& figure,
                  const ModelAsset& garment, const MeshData& mesh) {
    const auto style = garment.Garment->Spec.Style;
    if (style == GarmentStyle::Custom || !IsFabricGarment(style) || style == GarmentStyle::HoodedCloak) { return; }
    const auto& [lo, hi] = garment.ModelBounds;
    if (GetGarmentRegion(style) == GarmentRegion::UpperBody) {
        const auto left = figure.Joint("UpperArm.L"), right = figure.Joint("UpperArm.R");
        float shoulder = lo.Y, hem = hi.Y;
        for (const auto& vertex : mesh.Vertices) {
            const auto& [x, y, z] = vertex.Position;
            const auto joint = x < 0 ? right : left;
            const float side = std::abs(x / joint.X);
            if (side < .95f) { hem = std::min(hem, y); }
            // A hood or the back of a raised collar can be higher than the shoulder seam.
            if (side > .50f && side < .85f && z >= joint.Z - .025f * figure.Height) {
                shoulder = std::max(shoulder, y);
            }
        }
        if (shoulder > hem) { result.LengthCm = 100.f * (shoulder - hem); }
        if (hi.X > left.X && lo.X < right.X) {
            result.SleeveLengthCm = 50.f * ((hi.X - left.X) + (right.X - lo.X));
        }
        return;
    }
    result.LengthCm = 100.f * (hi.Y - lo.Y);
    if (style == GarmentStyle::PleatedSkirt) { return; }
    // Intersect the mesh with the centre plane. A close leg can approach the centre
    // without actually joining its opposite, so a band of nearby vertices is unreliable.
    const float mid = figure.Joint("Pelvis").X;
    float fork = hi.Y;
    for (std::size_t i = 0; i < mesh.Indices.size(); i += 3) {
        for (std::size_t j = 0; j < 3; ++j) {
            const auto& a = mesh.Vertices.at(mesh.Indices.at(i+j)).Position;
            const auto& b = mesh.Vertices.at(mesh.Indices.at(i+(j+1)%3)).Position;
            if ((a[0] < mid) == (b[0] < mid)) { continue; }
            fork = std::min(fork, std::lerp(a[1], b[1], (mid-a[0]) / (b[0]-a[0])));
        }
    }
    if (fork > lo.Y && fork < hi.Y) { result.InseamCm = 100.f * (fork - lo.Y); }
}
} // namespace

GarmentMeasurements MeasureGarment(const ModelHandle& garment) {
    if (!garment || !garment->Garment || !garment->Garment->Body ||
        garment->Meshes.empty() || garment->Meshes.front().Primitives.empty() ||
        garment->Garment->Body->Meshes.empty() || garment->Garment->Body->Meshes.front().Primitives.empty()) {
        throw std::invalid_argument("Measure a fitted garment with its reference body.");
    }
    const auto& body = *garment->Garment->Body;
    const detail::GarmentFigure figure(body);
    const auto heights = body.Human ? detail::TorsoSectionHeights(*body.Human) :
        std::array{figure.Joint("Chest").Y, figure.Waist, figure.Hip};
    const auto& mesh = garment->Meshes.front().Primitives.front().Geometry;
    const auto measure = [&](float y, float HumanMeasurements::* field) {
        const auto section = figure.Section(y);
        const Point center{section.X, section.Z};
        FitSection result;
        result.HeightMeters = y;
        if (body.Human) {
            result.BodyCm = body.Human->Measurements.*field;
        } else {
            const auto torso = Trace(figure.BodyMesh, y, center);
            if (!torso) { throw std::invalid_argument("The reference body must surround each torso section."); }
            result.BodyCm = TapeCm(*torso);
        }
        if (auto ring = Trace(mesh, y, center)) {
            if (field == &HumanMeasurements::ChestCm) { LimitSleeves(*ring, mesh, figure, y, section.Width); }
            result.GarmentCm = TapeCm(*ring);
            result.EaseCm = *result.GarmentCm - result.BodyCm;
        }
        return result;
    };
    GarmentMeasurements result;
    result.Chest = measure(heights[0], &HumanMeasurements::ChestCm);
    result.Waist = measure(heights[1], &HumanMeasurements::WaistCm);
    result.Hips = measure(heights[2], &HumanMeasurements::HipsCm);
    MeasureSpans(result, figure, *garment, mesh);
    return result;
}

FitReview ReviewOutfit(const Scene& scene,std::span<const ObjectId> garments,float tolerance) {
    if (garments.empty() || garments.size()>8 || tolerance<0 || !std::isfinite(tolerance)) {
        throw std::invalid_argument("Fit review requires 1..8 garments and a finite nonnegative tolerance.");
    }
    const auto wearer=scene.GetObject(garments.front()).Parent;
    std::set<ObjectId> unique;
    for (const auto id:garments) {
        const auto& item=scene.GetObject(id);
        if (!item.Model || !item.Model->Garment || !wearer || item.Parent!=wearer || !unique.insert(id).second) {
            throw std::invalid_argument("Review distinct fitted garments on one wearer.");
        }
    }
    FitReview result{.ToleranceMeters=tolerance};
    for (const auto id:garments) {
        result.Garments.push_back({id,scene.GetObject(id).Model->Garment->FitReport,scene.InspectGarmentContact(id,tolerance)});
    }
    for (std::size_t a=0;a<garments.size();++a) {
        for (std::size_t b=a+1;b<garments.size();++b) {
            result.Layers.push_back({garments[a],garments[b],scene.InspectGarmentLayerContact(garments[a],garments[b])});
        }
    }
    return result;
}

void DrawFitReview(const FitReview& review,DebugDraw& draw) {
    auto next=draw;
    for (const auto& item:review.Garments) {
        std::vector<const GarmentPenetration*> points;
        for (const auto& sample:item.Contact.Penetrations) { points.push_back(&sample); }
        const auto last=points.begin()+std::min<std::size_t>(96,points.size());
        std::partial_sort(points.begin(),last,points.end(),[](const auto* a,const auto* b){return a->Depth>b->Depth;});
        for (auto it=points.begin();it!=last;++it) {
            const auto& hit=**it;
            next.DrawLine(hit.Position,hit.BodySurface,{1,.24f,.09f,1});
        }
    }
    for (const auto& pair:review.Layers) {
        for (const auto& segment:pair.Contact.Crossings) {
            next.DrawLine(segment.Start,segment.End,{.75f,.34f,1,1});
        }
    }
    draw=std::move(next);
}
} // namespace lv
