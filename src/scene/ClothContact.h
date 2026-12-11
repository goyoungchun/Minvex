#pragma once

#include <minvex/Mesh.h>

#include "ClothGeometry.h"

#include <optional>
#include <span>

namespace lv::detail {

class GarmentContactSurface;

namespace cloth {

class WaistContact;

std::optional<Vector> ProjectBox(Vector& point, const Bounds& box, double thickness);

struct StrainEdge {
    std::uint32_t A,B;
    float MoveA;
    double Limit;
};

void RefineClothBodyPatch(std::span<Vertex> vertices,std::span<const std::array<std::uint32_t,3>> triangles,
                          std::span<const std::uint32_t> seamRoots,
                          std::span<const std::vector<std::uint32_t>> incidentFaces,
                          const GarmentContactSurface& body,std::span<const char> pending,float tolerance);

void ResolveClothMeshContacts(std::span<Vertex> vertices, std::span<const Vertex> previous,
                              std::span<const std::array<std::uint32_t,3>> triangles,
                              std::span<const std::uint32_t> seamRoots,
                              std::span<const std::vector<std::uint32_t>> incidentFaces, std::span<const Bounds> boxes,
                              float thickness, const GarmentContactSurface* body,
                              std::span<const GarmentContactSurface> innerLayers,
                              std::span<const StrainEdge> strainEdges={},std::span<const WaistContact> waists={},
                              std::size_t footwearLayers=0);

} // namespace cloth
} // namespace lv::detail
