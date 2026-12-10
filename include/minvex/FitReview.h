#pragma once
#include <minvex/Debug.h>

namespace lv {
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
