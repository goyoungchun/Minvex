#pragma once
#include <minvex/Debug.h>
#include <optional>

namespace lv {
struct FitSection {
    float HeightMeters = 0; // Horizontal cut in the wearer's reference pose.
    float BodyCm = 0; // Resolved HumanBody::Measurements, or a tape estimate on an imported rig.
    std::optional<float> GarmentCm; // Empty when the fitted mesh does not surround this cut.
    std::optional<float> EaseCm; // GarmentCm minus BodyCm. Negative means less room than the body.
};
struct GarmentMeasurements {
    FitSection Chest, Waist, Hips;
    // Projected spans of the fitted render mesh in the reference pose. Unsupported cuts
    // and accessories have no length. A sleeve is measured from the upper-arm joint.
    std::optional<float> LengthCm;       // Shoulder ridge to hem, or waistband to hem.
    std::optional<float> SleeveLengthCm; // Mean left/right reach along the T-pose arm axis.
    std::optional<float> InseamCm;       // Centre fork to the lowest trouser hem.
};

// Estimate fitted circumference on a MakeGarmentModel result before scene transforms,
// pose or simulation. A taut tape spans folds and uses a lower torso cut to limit sleeve
// influence. On imported rigs the chest, waist and pelvis heights come from the skeleton.
// These are geometric estimates, independent of stretch, fabric pressure or nominal sizing.
// Throws std::invalid_argument for a missing garment or an unmeasurable body section.
GarmentMeasurements MeasureGarment(const ModelHandle& garment);

struct FitReviewGarment {
    ObjectId Garment=NoObject;
    GarmentFitReport Fit;
    GarmentContactReport Contact;
};
struct FitReviewLayer {
    ObjectId First=NoObject,Second=NoObject;
    GarmentLayerContactReport Contact;
};
struct FitReview {
    float ToleranceMeters=.001f;
    std::vector<FitReviewGarment> Garments;
    std::vector<FitReviewLayer> Layers;
};

// Review one outfit (1..8 distinct garments on one wearer) at its current posed or simulated surface.
FitReview ReviewOutfit(const Scene& scene,std::span<const ObjectId> garments,float toleranceMeters=.001f);
// World-space marks for the deepest body samples and garment-layer intersections.
void DrawFitReview(const FitReview& review,DebugDraw& draw);
} // namespace lv
