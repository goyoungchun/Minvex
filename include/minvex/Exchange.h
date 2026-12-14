#pragma once
#include <minvex/Scene.h>
#include <minvex/Result.h>
#include <array>
#include <optional>
#include <vector>

namespace lv {
using EngineeringPoint = std::array<double,3>;
struct EngineeringBounds {
    EngineeringPoint Min, Max;
    EngineeringPoint Size() const noexcept {
        return {Max[0]-Min[0],Max[1]-Min[1],Max[2]-Min[2]};
    }
};
struct EngineeringNode {
    std::string Name, Kind;
    std::optional<std::size_t> Parent; // Index of an earlier node.
    std::optional<EngineeringBounds> BoundsMeters; // Absolute, before rebasing.
    std::vector<double> CylinderRadiiMeters;
    ModelHandle Model; // Empty for groups and voids.
};
struct EngineeringModel {
    std::string Source, Unit;
    double MetersPerUnit = 1;
    EngineeringPoint OriginMeters{}; // Subtracted before float conversion.
    std::vector<EngineeringNode> Nodes;
};
struct EngineeringInstance {
    ObjectId Root;
    std::vector<ObjectId> Objects; // In document order.
};

// Reads the normalized result from MinvexExchange.py. No CAD kernel in the host.
Result<EngineeringModel> LoadExchange(const std::filesystem::path& path,
                                      std::optional<EngineeringPoint> originMeters = {});
EngineeringInstance AddExchange(Scene& scene, const EngineeringModel& model, ObjectId parent = NoObject);
} // namespace lv
