#include <minvex/FitReview.h>
#include <algorithm>
#include <cmath>
#include <set>

namespace lv {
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
