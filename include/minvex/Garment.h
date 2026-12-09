#pragma once

#include <minvex/Cloth.h>
#include <minvex/Human.h>

namespace lv {

enum class GarmentStyle {
    BaseballCap, WideLegJeans, Hoodie, Sneaker, PleatedSkirt, GymShorts,
    FittedTee, CrewNeckTee, Handbag, HighHeel, Headphones, Eyeglasses, DressShirt, Custom
};
enum class GarmentRegion { UpperBody, LowerBody, Footwear, Head, Hand };

struct GarmentFit {
    float Size = 0; // -1, 0, 1, 2, 3 are S, M, L, XL, XXL. Fractional values interpolate.
    float ShoeLengthMm = 260; // 230 to 290, including intermediate values.
    float WidthPercent = 100, LengthPercent = 100; // Additional pattern dimensions, 75 to 135%.
    bool FollowBody = true; // Refit the pattern. False uses the reference dimensions and places it on the wearer.
    bool SimulateCloth = true; // Built-in fabric styles and compatible custom meshes.
    bool operator==(const GarmentFit&) const = default;
};

struct GarmentSpec {
    GarmentStyle Style = GarmentStyle::CrewNeckTee;
    GarmentFit Fit;
    // Custom: one aligned static primitive in metres. A named style fits one static catalog mesh to that style.
    ModelHandle Source;
    HumanPreset ReferenceBody = HumanPreset::Male;
    GarmentRegion Region = GarmentRegion::UpperBody;
    // Align an imported asset to the reference figure before applying measurements.
    std::array<float,3> OffsetMeters{}, RotationDegrees{};
    float SourceScale = 1;
    // Empty chooses the top seam. Indices address the source primitive's vertices.
    std::vector<std::uint32_t> CustomPins;
    ClothMaterial CustomFabric;
    bool operator==(const GarmentSpec&) const = default;
};

struct GarmentFitReport {
    GarmentFit Requested;
    HumanPreset PatternReference = HumanPreset::Male;
    bool BodyAdapted = false; // Body measurements drive the pattern in the selected fit mode.
    Bounds RestBoundsMeters; // Fitted mesh before pose and simulation.
    float ShoeLengthAfterGradingMm = 0; // Requested length after the width/length grading rules.
    float AppliedShoeLengthMm = 0; // Exterior pattern length, before mesh details such as the sole.
    bool ShoeLengthIncreasedForClearance = false;
};

struct GarmentPenetration {
    std::uint32_t Triangle = 0; // Index in the garment's LOD0 triangle list.
    Vec3 Position; // Sample on the garment, in world metres.
    Vec3 BodySurface; // Closest point on the posed body, in world metres.
    float Depth = 0; // Distance to BodySurface in world metres.
};

struct GarmentContactReport {
    std::size_t SampleCount = 0;
    float MaxDepth = 0; // Among samples deeper than the requested tolerance.
    std::vector<GarmentPenetration> Penetrations;
};

struct GarmentLayerCrossing {
    Vec3 Start, End; // Noncoplanar intersection segment in world metres.
};

struct GarmentLayerContactReport {
    std::size_t CrossingCount = 0; // Triangle pairs crossing over 0.1 mm.
    std::vector<GarmentLayerCrossing> Crossings; // At most 256 segments for inspection.
};

struct GarmentRenderAttachment {
    std::uint32_t Triangle; // Simulation triangle index.
    std::array<float,3> Weights;
};

struct GarmentSimulationMesh {
    MeshData Geometry;
    std::vector<GarmentRenderAttachment> Attachments; // One per authored render vertex, in render order.
};

struct GarmentData {
    GarmentSpec Spec;
    ModelHandle Body;
    std::vector<std::uint32_t> Pins;
    std::vector<ClothCapsule> RestColliders; // Model space.
    std::vector<std::uint16_t> ColliderJoints; // Indices into the body's first skin.
    ClothMaterial Fabric;
    bool UsesCloth = false;
    float FittedShoeLengthMm = 0; // Exterior length, including body and material clearance.
    GarmentFitReport FitReport;
    std::shared_ptr<const GarmentSimulationMesh> SimulationMesh; // Optional proxy. Pins then index its vertices.
    float HeelLiftMeters = 0; // Standing pose lift for authored heels.
};

const char* GarmentName(GarmentStyle style);
GarmentRegion GetGarmentRegion(GarmentStyle style);
bool IsFabricGarment(GarmentStyle style);
// Filename of the supplied static GLB for a named style. Empty for Custom.
const char* GarmentSourceFilename(GarmentStyle style);
// Locates the shipped catalog near the executable or current directory. Empty when unavailable.
std::filesystem::path FindGarmentSourceDirectory(const std::filesystem::path& executable = {});

// Built-in figures and aligned, single-primitive skinned bodies with the fitting joint names.
bool CanFitGarments(const ModelAsset& body) noexcept;
// Builds an immutable asset for a body accepted by CanFitGarments.
// Invalid dimensions, source geometry or unsupported inputs throw std::invalid_argument.
ModelHandle MakeGarmentModel(const ModelHandle& body, const GarmentSpec& spec = {});

} // namespace lv
