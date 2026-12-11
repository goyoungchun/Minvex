#pragma once

#include <minvex/Math.h>
#include <minvex/Mesh.h>

#include <cstddef>
#include <optional>
#include <stdexcept>

namespace lv {

inline constexpr std::size_t MaxClothInstances = 16;
inline constexpr std::size_t MaxClothVertices = 8192;
inline constexpr std::size_t MaxClothTriangles = 16384;
inline constexpr std::size_t MaxClothCapsules = 16;
inline constexpr std::size_t MaxClothBoxes = 16;

struct ClothMaterial {
    float SurfaceDensity = 0.20f; // kg/m². Triangle area determines the particle masses.
    float StretchCompliance = 0.00002f; // Larger values allow more stretch and shear.
    float BendCompliance = 4.0f; // Larger values let adjacent triangles fold more easily.
    float Damping = 1.5f; // Velocity decay per second.
    float AirDrag = 1.0f; // Multiplier on aerodynamic pressure and drag.
    float Thickness = 0.008f; // Collision offset in world metres.
    float Friction = 0.25f; // Contact velocity loss, in [0,1].
    unsigned SolverIterations = 6; // Per 1/120 s step, in [1,16].
    bool WeldSeams = false; // Share particles at exactly coincident rest positions, preserving render UVs.
    bool operator==(const ClothMaterial&) const = default;
    void Validate() const {
        const auto inRange = [](float value,float low,float high) { return value >= low && value <= high; };
        if (!inRange(SurfaceDensity,.001f,100) || !inRange(StretchCompliance,0,10) ||
            !inRange(BendCompliance,0,10000) || !inRange(Damping,0,100) || !inRange(AirDrag,0,10) ||
            !inRange(Thickness,0,1) || !inRange(Friction,0,1) || SolverIterations < 1 || SolverIterations > 16) {
            throw std::invalid_argument("Invalid cloth material or solver iteration count.");
        }
    }
};

struct ClothCapsule {
    Vec3 Start{}, End{}; // World-space axis endpoints. Coincident endpoints form a sphere.
    float Radius = 0.2f;
};

struct ClothEnvironment {
    Vec3 Gravity{0,-9.80665f,0}; // World m/s².
    Vec3 WindVelocity{}; // World m/s. Change this over time to drive gusts.
    std::optional<float> GroundHeight; // Optional horizontal collision plane at world Y.
    std::vector<ClothCapsule> Capsules;
    // Simulated tops follow visible bottoms on the same wearer, independent of equip order.
    // Custom garments use GarmentSpec::Region. Simulated pairs default to two-way contact.
    // Other layers use earlier simulated garments on the same wearer.
    bool CollideWithInnerGarments = false;
    // Requires CollideWithInnerGarments. Contacts share corrections between movable particles.
    bool ShareLayerCorrection = false;
    std::vector<Bounds> Boxes; // Static axis-aligned world-space colliders, with positive extents on all axes.
};

struct ClothSurface {
    std::vector<Vertex> Vertices; // World space, in the source primitive's vertex order.
    Bounds WorldBounds;
    std::uint64_t Revision = 0;
    bool Mirrored = false;
};

inline constexpr float ClothSettlingSpeed = .03f; // World metres per second.
struct ClothMotion {
    float PeakSpeed = 0; // Fastest particle, including pins, across the most recent simulated update.
    double SlowSeconds = 0; // Consecutive simulated time at or below ClothSettlingSpeed.
    float PeakPublishedDisplacement = 0; // Max world-space vertex displacement since the preceding published surface, in metres.
    bool IsSettled() const noexcept { return SlowSeconds >= .5; }
};

struct ClothUpdateTiming {
    double BodyCollisionMs = 0; // Posed collision surface preparation and mesh contact.
    double LayerCollisionMs = 0; // Layer surface preparation and contact resolution.
    double BagCollisionMs=0; // Garment broad phase and rigid bag contact, including its reaction.
    std::size_t BagGarmentPairs=0, BagOverlappingPairs=0;
    std::size_t BagSamplesConsidered=0, BagNarrowTests=0, BagContacts=0; // Vertices and edge midpoints in overlapping pairs.
};

} // namespace lv
