#pragma once
#include <minvex/Geometry.h>

namespace lv {
struct PlanPoint { float X=0, Z=0; };
enum class OpeningKind { Door, Window };
struct WallOpening {
    OpeningKind Kind;
    float Offset, Width, Sill, Height; // Offset is the near edge measured along the wall.
};
struct PlanWall {
    PlanPoint Start, End;
    float Thickness=.2f;
    std::vector<WallOpening> Openings;
};
struct FloorPlan {
    std::vector<PlanPoint> Boundary; // Simple polygon, implicit closing edge.
    std::vector<PlanWall> Walls;
    float Height=3, SlabThickness=.2f, Elevation=0;
};
struct PlanMaterials {
    MaterialAsset Slab, Wall, Door, Window;
};
struct FloorInstance {
    ObjectId Root, Slab;
    std::vector<ObjectId> Walls, Doors, Windows; // Wall group IDs, then individual inserts.
};
// Units are metres. Local Y=0 at the top of the slab. Removing Root removes the whole floor.
FloorInstance AddFloorPlan(Scene& scene, const FloorPlan& plan, const PlanMaterials& materials = {},
                           ObjectId parent = NoObject);
} // namespace lv
