#include <minvex/Architecture.h>
#include "GeometryInternal.h"

namespace lv {
namespace {
using namespace geometry;

struct Panel {
    double left, right, bottom, top;
};

std::vector<Panel> WallPanels(const PlanWall& wall, float length, float height) {
    Positive(length);
    Positive(wall.Thickness);
    Require(wall.Openings.size()<=64,"At most 64 openings per wall.");
    std::vector<double> cuts{0,length};
    std::vector<Panel> voids;
    for (auto& o:wall.Openings) {
        Require(o.Kind==OpeningKind::Door || o.Kind==OpeningKind::Window,"Invalid opening kind.");
        Positive(o.Width);
        Positive(o.Height);
        // Compare in the plan's own precision so adjacent decimal dimensions meet.
        const double right=o.Offset+o.Width, top=o.Sill+o.Height;
        Require(o.Offset>=0 && o.Sill>=0 && right>o.Offset && top>o.Sill &&
                right<=length && top<=height,"Opening exceeds wall.");
        Require(o.Kind!=OpeningKind::Door || o.Sill==0,"Doors start at floor level.");
        cuts.push_back(o.Offset);
        cuts.push_back(right);
        voids.push_back({o.Offset,right,o.Sill,top});
    }
    std::ranges::sort(cuts);
    std::ranges::sort(voids,{},&Panel::bottom);
    std::vector<Panel> result;
    for (std::size_t i=1;i<cuts.size();++i) {
        auto a=cuts[i-1], b=cuts[i];
        if (a==b) continue;
        double y=0;
        for (const auto& hole:voids) {
            if (hole.left>=b || hole.right<=a) continue;
            Require(hole.bottom>=y,"Overlapping openings.");
            if (hole.bottom>y) result.push_back({a,b,y,hole.bottom});
            y=hole.top;
        }
        if (height>y) result.push_back({a,b,y,height});
    }
    return result;
}
}

FloorInstance AddFloorPlan(Scene& scene, const FloorPlan& plan, const PlanMaterials& m, ObjectId parent) {
    Positive(plan.Height);
    Positive(plan.SlabThickness);
    Require(plan.Walls.size()<=256 && plan.Boundary.size()<=256 && std::isfinite(plan.Elevation),
            "Invalid floor size or elevation.");
    std::vector<ProfilePoint> profile;
    for (auto corner:plan.Boundary) profile.push_back({corner.X,-corner.Z});
    auto slab=MakeGeometryModel(MakeExtrusion(profile,plan.SlabThickness),m.Slab);
    auto solid=MakeGeometryModel(MakeBox({1,1,1}),m.Wall);
    auto door=MakeGeometryModel(MakeBox({1,1,1}),m.Door);
    auto glass=MakeGeometryModel(MakeBox({1,1,1}),m.Window);
    FloorInstance result{scene.CreateObject("Storey",parent),NoObject,{},{},{}};
    try {
        scene.SetTransform(result.Root,{{0,plan.Elevation,0}});
        const auto k=std::sqrt(.5f);
        result.Slab=scene.AddModel(slab,{{0,-plan.SlabThickness*.5f,0},{-k,0,0,k}},result.Root);
        std::size_t count=0;
        for (const auto& wall:plan.Walls) {
            double dx=double(wall.End.X)-wall.Start.X, dz=double(wall.End.Z)-wall.Start.Z;
            const auto length=std::hypot(dx,dz);
            Require(length<=std::numeric_limits<float>::max(),"Wall length outside float range.");
            auto panels=WallPanels(wall,float(length),plan.Height);
            count+=panels.size()+wall.Openings.size();
            Require(count<=4096,"Too many wall parts.");
            const double angle=-std::atan2(dz,dx)*.5;
            auto id=scene.CreateObject("Wall",result.Root);
            scene.SetTransform(id,{{wall.Start.X,0,wall.Start.Z},{0,float(std::sin(angle)),0,float(std::cos(angle))}});
            result.Walls.push_back(id);
            for (auto p:panels)
                scene.AddModel(solid,{{float((p.left+p.right)*.5),float((p.bottom+p.top)*.5),0},{},
                                     {float(p.right-p.left),float(p.top-p.bottom),wall.Thickness}},id);
            for (auto& o:wall.Openings) {
                bool window=o.Kind==OpeningKind::Window;
                Transform local{{o.Offset+.5f*o.Width,o.Sill+.5f*o.Height,0},{},
                                {o.Width,o.Height,wall.Thickness*(window?.14f:.45f)}};
                auto insert=scene.AddModel(window?glass:door,local,id);
                scene.SetName(insert,window?"Window":"Door");
                (window?result.Windows:result.Doors).push_back(insert);
            }
        }
        return result;
    } catch (...) {
        scene.RemoveObject(result.Root);
        throw;
    }
}
} // namespace lv
