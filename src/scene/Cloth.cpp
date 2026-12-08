#include <minvex/Scene.h>
#include <minvex/Garment.h>

#include "GarmentBodySurface.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <stdexcept>

namespace lv {
namespace {

constexpr double StepSeconds = 1.0 / 120;
constexpr double MaxCatchup = 12 * StepSeconds;
constexpr double MinLength = 1e-8;
constexpr float WorldLimit = 1e6f;

struct Vector {
    double X = 0, Y = 0, Z = 0;
    Vector operator+(Vector b) const { return {X+b.X, Y+b.Y, Z+b.Z}; }
    Vector operator-(Vector b) const { return {X-b.X, Y-b.Y, Z-b.Z}; }
    Vector operator*(double s) const { return {X*s, Y*s, Z*s}; }
    Vector& operator+=(Vector b) { return *this = *this+b; }
    double Dot(Vector b) const { return X*b.X + Y*b.Y + Z*b.Z; }
    Vector Cross(Vector b) const { return {Y*b.Z-Z*b.Y, Z*b.X-X*b.Z, X*b.Y-Y*b.X}; }
    double Length() const { return std::sqrt(Dot(*this)); }
    std::array<float, 3> Array() const {
        return {static_cast<float>(X), static_cast<float>(Y), static_cast<float>(Z)};
    }
};

Vector ToVector(Vec3 p) { return {p.X, p.Y, p.Z}; }
Vec3 ToPoint(const std::array<float, 3>& p) { return {p[0], p[1], p[2]}; }
Vector TransformNormal(const Mat4& matrix, const std::array<float,3>& normal) {
    const auto& m = matrix.Elements;
    const auto n = ToVector(ToPoint(normal));
    return {m[0]*n.X+m[4]*n.Y+m[8]*n.Z, m[1]*n.X+m[5]*n.Y+m[9]*n.Z, m[2]*n.X+m[6]*n.Y+m[10]*n.Z};
}
Vector LimitSpeed(Vector v) {
    const auto speed = v.Length();
    return speed > 100 ? v*(100/speed) : v;
}
bool InRange(float value, float min, float max) { return value >= min && value <= max; }
void CheckVector(Vec3 v, float limit) {
    if (!InRange(v.X,-limit,limit) || !InRange(v.Y,-limit,limit) || !InRange(v.Z,-limit,limit)) {
        throw std::invalid_argument("Cloth vector is nonfinite or outside its supported range.");
    }
}
Vector WorldPoint(const Mat4& world, const std::array<float, 3>& p) {
    const auto point = world.TransformPoint(ToPoint(p));
    CheckVector(point, WorldLimit);
    return ToVector(point);
}

float MaxScale(const Mat4& matrix) {
    const auto& e = matrix.Elements;
    return std::max({std::hypot(e[0],e[1],e[2]),std::hypot(e[4],e[5],e[6]),std::hypot(e[8],e[9],e[10])});
}

void AddGarmentCapsules(std::vector<ClothCapsule>& capsules, const GarmentData& garment,
                       std::span<const Mat4> palette, const Mat4& bodyWorld) {
    for (std::size_t i = 0; i < garment.RestColliders.size() && capsules.size() < MaxClothCapsules; ++i) {
        const auto& rest = garment.RestColliders[i];
        const auto transform = bodyWorld*palette[garment.ColliderJoints.at(i)];
        const auto a = transform.TransformPoint(rest.Start), b = transform.TransformPoint(rest.End);
        CheckVector(a,WorldLimit); CheckVector(b,WorldLimit);
        const auto radius = rest.Radius*MaxScale(transform);
        if (!InRange(radius,1e-8f,WorldLimit)) { throw std::invalid_argument("Invalid garment collider scale."); }
        capsules.push_back({a,b,radius});
    }
}

struct Particle {
    Vector Rest, Position, Previous, Velocity, Force, ContactNormal;
    double InverseMass = 0;
};
struct Edge {
    std::uint32_t A, B;
    double RestLength, Lambda = 0;
};
struct BendAngle { double Cosine, Sine; };
struct Bend {
    std::array<std::uint32_t, 4> Indices; // Ordered edge endpoints, then the two opposite vertices.
    BendAngle RestAngle;
    double Lambda = 0;
};
using Triangle = std::array<std::uint32_t, 3>;
struct ClothLayer {
    const detail::GarmentContactSurface* Surface;
    float Thickness;
};

struct Hinge {
    Vector Axis, FirstNormal, SecondNormal, ToFirst, ToSecond;
    double Length;
    Hinge(Vector a, Vector b, Vector c, Vector d)
        : Axis(b-a), FirstNormal(Axis.Cross(c-a)), SecondNormal((d-a).Cross(Axis)),
          ToFirst(c-a), ToSecond(d-a), Length(Axis.Length()) {}
    BendAngle Angle(double normalProduct) const {
        return {FirstNormal.Dot(SecondNormal)/normalProduct,
                Axis.Dot(FirstNormal.Cross(SecondNormal))/(Length*normalProduct)};
    }
};

void SolveStretch(Edge& edge, std::vector<Particle>& particles, double alpha, double restLength) {
    auto& a = particles[edge.A];
    auto& b = particles[edge.B];
    const auto difference = b.Position-a.Position;
    const double length = difference.Length(), inverseMass = a.InverseMass+b.InverseMass;
    if (length <= MinLength || inverseMass == 0) { return; }
    // XPBD keeps compliance in units independent of the solver's iteration count.
    const double delta = (restLength-length-alpha*edge.Lambda)/(inverseMass+alpha);
    edge.Lambda += delta;
    const auto correction = difference*(delta/length);
    a.Position += correction*(-a.InverseMass);
    b.Position += correction*b.InverseMass;
}

void SolveBend(Bend& bend, std::vector<Particle>& particles, double alpha, BendAngle restAngle) {
    const auto& [a,b,c,d] = bend.Indices;
    const Hinge hinge(particles[a].Position, particles[b].Position, particles[c].Position, particles[d].Position);
    const double firstAreaSquared = hinge.FirstNormal.Dot(hinge.FirstNormal);
    const double secondAreaSquared = hinge.SecondNormal.Dot(hinge.SecondNormal);
    if (hinge.Length <= MinLength || firstAreaSquared <= 1e-20 || secondAreaSquared <= 1e-20) { return; }
    const auto gradC = hinge.FirstNormal*(-hinge.Length/firstAreaSquared);
    const auto gradD = hinge.SecondNormal*(-hinge.Length/secondAreaSquared);
    const double inverseLengthSquared = 1/(hinge.Length*hinge.Length);
    const double alongC = hinge.Axis.Dot(hinge.ToFirst)*inverseLengthSquared;
    const double alongD = hinge.Axis.Dot(hinge.ToSecond)*inverseLengthSquared;
    const auto gradB = gradC*(-alongC)+gradD*(-alongD);
    const std::array gradients{gradC*(-1)+gradD*(-1)-gradB, gradB, gradC, gradD};
    double inverseMass = 0;
    for (std::size_t i = 0; i < gradients.size(); ++i) {
        inverseMass += particles[bend.Indices[i]].InverseMass*gradients[i].Dot(gradients[i]);
    }
    if (inverseMass == 0) { return; }
    const auto angle = hinge.Angle(std::sqrt(firstAreaSquared*secondAreaSquared));
    // A periodic residual avoids reversing a large correction at the angle wrap.
    const double error = angle.Sine*restAngle.Cosine-angle.Cosine*restAngle.Sine;
    // Keep each linearized angular correction small at folded and skinny triangles.
    const double maxDelta = .15/inverseMass;
    const double delta = std::clamp((-error-alpha*bend.Lambda)/(inverseMass+alpha), -maxDelta, maxDelta);
    bend.Lambda += delta;
    for (std::size_t i = 0; i < gradients.size(); ++i) {
        auto& p = particles[bend.Indices[i]];
        p.Position += gradients[i]*(delta*p.InverseMass);
    }
}

void Collide(Particle& particle, const ClothEnvironment& environment, double thickness) {
    for (const auto& capsule : environment.Capsules) {
        const auto start = ToVector(capsule.Start);
        const auto axis = ToVector(capsule.End)-start;
        const double axisSquared = axis.Dot(axis);
        const auto offset = particle.Position-start;
        const double t = axisSquared > 0 ? std::clamp(offset.Dot(axis)/axisSquared, 0.0, 1.0) : 0.0;
        const auto closest = start+axis*t;
        const auto radial = particle.Position-closest;
        const double length = radial.Length(), radius = capsule.Radius+thickness;
        if (length >= radius) { continue; }
        auto normal = Vector{0,1,0};
        if (length > MinLength) {
            normal = radial*(1/length);
        } else if (axisSquared > 0) {
            const auto perpendicular = axis.Cross(std::abs(axis.Y) > .5*std::sqrt(axisSquared) ? Vector{1,0,0} : normal);
            normal = perpendicular*(1/perpendicular.Length());
        }
        particle.Position = closest+normal*radius;
        particle.ContactNormal = normal;
    }
    if (environment.GroundHeight && particle.Position.Y < *environment.GroundHeight+thickness) {
        particle.Position.Y = *environment.GroundHeight+thickness;
        particle.ContactNormal = {0,1,0};
    }
}

const MeshData& ClothMesh(const ModelHandle& model) {
    if (!model || model->Terrain || model->Parts.size() != 1 || !model->Animations.empty()) {
        throw std::invalid_argument("Cloth requires an unanimated model with a single mesh part.");
    }
    const auto& part = model->Parts.front();
    if (part.MeshIndex >= model->Meshes.size()) {
        throw std::invalid_argument("Cloth part references a missing mesh.");
    }
    const auto& mesh = model->Meshes[part.MeshIndex];
    if (part.SkinIndex || mesh.Primitives.size() != 1 || !mesh.MorphWeights.empty() ||
        mesh.Primitives.front().HasSkinning || !mesh.Primitives.front().MorphTargets.empty()) {
        throw std::invalid_argument("Cloth requires one primitive without skinning or morph targets.");
    }
    return mesh.Primitives.front().Geometry;
}

} // namespace

namespace detail {

struct ClothInstance {
    ClothMaterial Material;
    ClothEnvironment Environment;
    std::vector<std::uint32_t> SourcePins, Pins, VertexParticles;
    std::vector<std::uint32_t> ParticleVertices;
    std::vector<Vec3> PinOverrides;
    std::vector<Vector> PreviousPins;
    std::vector<Particle> Particles;
    std::vector<Edge> Edges;
    std::vector<Bend> Bends;
    std::vector<Triangle> Triangles;
    std::vector<Vertex> RenderTemplate;
    std::shared_ptr<const ClothSurface> Surface;
    ClothMotion Motion;
    double Remainder = 0;
    bool Mirrored = false;

    ClothInstance(const MeshData& mesh, const Mat4& world, std::span<const std::uint32_t> pins, const ClothMaterial& material)
        : Material(material), SourcePins(pins.begin(), pins.end()), RenderTemplate(mesh.Vertices),
          Mirrored(world.LinearDeterminant() < 0) {
        const auto normals = world.NormalMatrix();
        std::map<std::array<float, 3>, std::uint32_t> welded;
        for (auto& vertex : RenderTemplate) {
            const auto next = static_cast<std::uint32_t>(Particles.size());
            const auto index = material.WeldSeams ? welded.try_emplace(vertex.Position, next).first->second : next;
            VertexParticles.push_back(index);
            if (index == next) {
                ParticleVertices.push_back(static_cast<std::uint32_t>(VertexParticles.size()-1));
                const auto p = WorldPoint(world, vertex.Position);
                auto& particle = Particles.emplace_back();
                particle.Rest = particle.Position = p;
            }
            const auto normal = TransformNormal(normals, vertex.Normal);
            vertex.Normal = (normal*(1/normal.Length())).Array();
            vertex.Tangent = {1,0,0,0};
        }

        struct EdgeUse {
            std::uint32_t From, To, Opposite;
            bool Paired = false;
        };
        std::map<std::pair<std::uint32_t, std::uint32_t>, EdgeUse> connectivity;
        std::vector<double> masses(Particles.size());
        for (std::size_t i = 0; i < mesh.Indices.size(); i += 3) {
            const Triangle tri{VertexParticles[mesh.Indices[i]], VertexParticles[mesh.Indices[i+1]],
                               VertexParticles[mesh.Indices[i+2]]};
            const auto a = Particles[tri[0]].Rest, b = Particles[tri[1]].Rest, c = Particles[tri[2]].Rest;
            const double twiceArea = (b-a).Cross(c-a).Length();
            if (twiceArea <= 1e-10) {
                throw std::invalid_argument("Cloth triangle " + std::to_string(i/3) + " is degenerate at rest.");
            }
            Triangles.push_back(tri);
            for (unsigned j = 0; j < 3; ++j) {
                const auto from = tri[j], to = tri[(j+1)%3], other = tri[(j+2)%3];
                masses[from] += twiceArea*Material.SurfaceDensity/6;
                auto [it, inserted] = connectivity.try_emplace(std::minmax(from,to), EdgeUse{from,to,other});
                auto& edge = it->second;
                if (inserted) {
                    Edges.push_back({from,to,(Particles[to].Rest-Particles[from].Rest).Length()});
                } else {
                    if (edge.Paired || edge.From == from || edge.Opposite == other) {
                        throw std::invalid_argument("Cloth triangle " + std::to_string(i/3) + " has a non-manifold edge or inconsistent winding at source vertices " +
                            std::to_string(mesh.Indices[i+j]) + " and " + std::to_string(mesh.Indices[i+(j+1)%3]) + ".");
                    }
                    edge.Paired = true;
                    const Hinge hinge(Particles[to].Rest, Particles[from].Rest, Particles[edge.Opposite].Rest, Particles[other].Rest);
                    Bends.push_back({{to,from,edge.Opposite,other},hinge.Angle(hinge.FirstNormal.Length()*hinge.SecondNormal.Length())});
                }
            }
        }
        for (std::size_t i = 0; i < Particles.size(); ++i) {
            if (masses[i] == 0) {
                throw std::invalid_argument("Cloth source vertex " + std::to_string(ParticleVertices[i]) + " is unused.");
            }
            Particles[i].InverseMass = 1/masses[i];
        }
        for (const auto pin : pins) {
            if (pin >= VertexParticles.size() || Particles[VertexParticles[pin]].InverseMass == 0) {
                throw std::invalid_argument("Cloth pin " + std::to_string(pin) + " is out of range or repeats a particle.");
            }
            const auto index = VertexParticles[pin];
            Particles[index].InverseMass = 0;
            PreviousPins.push_back(Particles[index].Rest);
            Pins.push_back(index);
        }
        Publish(mesh);
    }

    void Publish(const MeshData& mesh) {
        if (Surface && std::equal(VertexParticles.begin(), VertexParticles.end(), Surface->Vertices.begin(),
                [&](std::uint32_t index, const Vertex& vertex) { return Particles[index].Position.Array() == vertex.Position; })) {
            return;
        }
        auto next = std::make_shared<ClothSurface>();
        next->Vertices = RenderTemplate;
        std::vector<Vector> normals(next->Vertices.size());
        for (std::size_t i = 0; i < Triangles.size(); ++i) {
            const auto& [a,b,c] = Triangles[i];
            const auto face = (Particles[b].Position-Particles[a].Position).Cross(Particles[c].Position-Particles[a].Position);
            for (unsigned j = 0; j < 3; ++j) { normals[mesh.Indices[3*i+j]] += face; }
        }
        for (std::size_t i = 0; i < next->Vertices.size(); ++i) {
            auto& vertex = next->Vertices[i];
            vertex.Position = Particles[VertexParticles[i]].Position.Array();
            const auto [x,y,z] = vertex.Position;
            auto& [min,max] = next->WorldBounds;
            if (i == 0) { min = max = {x,y,z}; }
            min = {std::min(min.X,x),std::min(min.Y,y),std::min(min.Z,z)};
            max = {std::max(max.X,x),std::max(max.Y,y),std::max(max.Z,z)};
            const double length = normals[i].Length();
            if (length > 1e-12) { vertex.Normal = (normals[i]*((Mirrored ? -1 : 1)/length)).Array(); }
        }
        static std::atomic<std::uint64_t> revision{0};
        next->Revision = revision.fetch_add(1, std::memory_order_relaxed)+1;
        next->Mirrored = Mirrored;
        Surface = std::move(next);
    }

    void Step(std::span<const Vector> targets, std::span<const Vector> guide,std::span<const Vector> guideNormals,
              std::span<const double> stretchTargets, std::span<const BendAngle> bendTargets, const ClothEnvironment& environment,
              const GarmentContactSurface* body, std::span<const ClothLayer> layers, double tether, double progress) {
        const auto wind = ToVector(Environment.WindVelocity);
        const auto gravity = ToVector(Environment.Gravity);
        const double attenuation = std::exp(-Material.Damping*StepSeconds);
        for (auto& particle : Particles) {
            particle.Force = {};
            particle.Previous = particle.Position;
            particle.ContactNormal = {};
        }
        for (std::size_t i = 0; i < Pins.size(); ++i) {
            auto& p = Particles[Pins[i]];
            p.Position = PreviousPins[i]+(targets[i]-PreviousPins[i])*progress;
            p.Velocity = LimitSpeed((p.Position-p.Previous)*(1/StepSeconds));
        }
        if (Material.AirDrag > 0) {
            for (const auto& [a,b,c] : Triangles) {
                auto& first = Particles[a];
                auto& second = Particles[b];
                auto& third = Particles[c];
                const auto areaVector = (second.Position-first.Position).Cross(third.Position-first.Position);
                const double twiceArea = areaVector.Length();
                if (twiceArea <= 1e-10) { continue; }
                const auto normal = areaVector*(1/twiceArea);
                const auto relative = LimitSpeed(wind-(first.Velocity+second.Velocity+third.Velocity)*(1.0/3));
                const auto normalSpeed = relative.Dot(normal);
                const auto pressure = normal*(normalSpeed*std::abs(normalSpeed));
                const auto shear = (relative-normal*normalSpeed)*(.02*relative.Length());
                // 1/2 of air density, half the cross-product area, split across the three vertices.
                const auto force = (pressure+shear)*(.10*twiceArea*Material.AirDrag);
                first.Force += force;
                second.Force += force;
                third.Force += force;
            }
        }
        for (auto& particle : Particles) {
            if (particle.InverseMass == 0) { continue; }
            particle.Velocity = LimitSpeed(particle.Velocity*attenuation +
                (gravity+particle.Force*particle.InverseMass)*StepSeconds);
            particle.Position += particle.Velocity*StepSeconds;
        }
        const double stretch = Material.StretchCompliance/(StepSeconds*StepSeconds);
        const double bend = Material.BendCompliance/(StepSeconds*StepSeconds);
        for (auto& edge : Edges) { edge.Lambda = 0; }
        for (auto& hinge : Bends) { hinge.Lambda = 0; }
        const bool hasColliders = environment.GroundHeight || !environment.Capsules.empty();
        for (unsigned i = 0; i < Material.SolverIterations; ++i) {
            for (std::size_t j = 0; j < Edges.size(); ++j) {
                SolveStretch(Edges[j],Particles,stretch,stretchTargets.empty() ? Edges[j].RestLength : stretchTargets[j]);
            }
            for (std::size_t j = 0; j < Bends.size(); ++j) {
                SolveBend(Bends[j],Particles,bend,bendTargets.empty() ? Bends[j].RestAngle : bendTargets[j]);
            }
            for (std::size_t j = 0; j < Particles.size() && (hasColliders || !guide.empty()); ++j) {
                auto& particle = Particles[j];
                if (particle.InverseMass == 0) { continue; }
                if (!guide.empty()) {
                    const auto offset = particle.Position-guide[j];
                    const double distance = offset.Length();
                    if (distance > tether) { particle.Position = guide[j]+offset*(tether/distance); }
                    if (!guideNormals.empty()) {
                        const auto normal = guideNormals[j];
                        const double inward = (particle.Position-guide[j]).Dot(normal);
                        const double slack = tether*.16;
                        if (inward < -slack) { particle.Position += normal*(-slack-inward); }
                    }
                }
                if (hasColliders) { Collide(particle,environment,Material.Thickness); }
            }
        }
        double peakDisplacementSquared = 0;
        for (auto& particle : Particles) {
            if (particle.InverseMass > 0) {
                for (const auto& layer : layers) {
                    const auto p = ToPoint(particle.Position.Array());
                    if (const auto contact = layer.Surface->ContactWithOuterLayer(p,layer.Thickness)) {
                        particle.Position = ToVector(contact->Surface);
                        particle.ContactNormal = ToVector(contact->Normal);
                    }
                }
            }
            if (body && particle.InverseMass > 0) {
                const auto point = ToPoint(particle.Position.Array());
                // The mesh resolves contacts missed by the coarse proxy near joints.
                if (const auto contact = body->Penetration(point,.10f,.0005f)) {
                    const auto normal = (ToVector(contact->Surface)-ToVector(point))*(1/contact->Depth);
                    particle.Position = ToVector(contact->Surface)+normal*Material.Thickness;
                    particle.ContactNormal = normal;
                }
            }
            const auto displacement = particle.Position-particle.Previous;
            peakDisplacementSquared = std::max(peakDisplacementSquared,displacement.Dot(displacement));
            if (particle.InverseMass == 0) { continue; }
            auto velocity = displacement*(1/StepSeconds);
            const auto normal = particle.ContactNormal;
            if (normal.Dot(normal) > 0) {
                const auto normalSpeed = velocity.Dot(normal);
                const auto outward = std::clamp(normalSpeed, 0.0, std::max(0.0, particle.Velocity.Dot(normal)));
                // Apply contact friction once per substep and suppress projection-induced bounce.
                velocity = (velocity-normal*normalSpeed)*(1-Material.Friction)+normal*outward;
            }
            particle.Velocity = LimitSpeed(velocity);
        }
        const auto peakSpeed = static_cast<float>(std::sqrt(peakDisplacementSquared)/StepSeconds);
        Motion.PeakSpeed = std::max(Motion.PeakSpeed,peakSpeed);
        Motion.SlowSeconds = peakSpeed <= ClothSettlingSpeed ? Motion.SlowSeconds+StepSeconds : 0;
    }

    unsigned DueSteps(double seconds) const {
        return static_cast<unsigned>((Remainder+seconds+1e-12)/StepSeconds);
    }

    void Advance(const MeshData& mesh, std::vector<Vector> targets, std::span<const Vector> guide,std::span<const Vector> guideNormals,
                 const ClothEnvironment& environment, const GarmentContactSurface* body, std::span<const ClothLayer> layers,
                 double tether, unsigned steps, double seconds) {
        Remainder = std::max(0.0, Remainder+seconds-steps*StepSeconds);
        if (steps == 0) { return; }
        Motion.PeakSpeed = 0;
        std::vector<double> stretchTargets;
        std::vector<BendAngle> bendTargets;
        if (!guide.empty()) {
            // Use the posed pattern so the elastic constraints and the guide agree around joints.
            stretchTargets.reserve(Edges.size());
            for (const auto& edge : Edges) {
                const auto length = (guide[edge.A]-guide[edge.B]).Length();
                stretchTargets.push_back(std::clamp(length,edge.RestLength*.5,edge.RestLength*2));
            }
            bendTargets.reserve(Bends.size());
            for (const auto& constraint : Bends) {
                const auto& [a,b,c,d] = constraint.Indices;
                const Hinge hinge(guide[a],guide[b],guide[c],guide[d]);
                const double normalProduct = hinge.FirstNormal.Length()*hinge.SecondNormal.Length();
                bendTargets.push_back(hinge.Length > MinLength && normalProduct > 1e-20 ?
                    hinge.Angle(normalProduct) : constraint.RestAngle);
            }
        }
        for (unsigned step = 1; step <= steps; ++step) {
            Step(targets,guide,guideNormals,stretchTargets,bendTargets,environment,body,layers,tether,double(step)/steps);
        }
        PreviousPins = std::move(targets);
        Publish(mesh);
    }
};
} // namespace detail

std::shared_ptr<detail::ClothInstance> Scene::PrepareCloth(const ModelHandle& model,const Mat4& world,
    std::span<const std::uint32_t> pins,const ClothMaterial& material) {
    const auto& mesh = ClothMesh(model);
    if (mesh.Vertices.size() > MaxClothVertices || mesh.Indices.size()/3 > MaxClothTriangles ||
        pins.size() > mesh.Vertices.size()) {
        throw std::invalid_argument("Cloth vertex, triangle or pin limit exceeded.");
    }
    ValidateMesh(mesh);
    material.Validate();
    return std::make_shared<detail::ClothInstance>(mesh,world*model->Parts.front().Transform,pins,material);
}

void Scene::SetCloth(ObjectId id, std::span<const std::uint32_t> pins, const ClothMaterial& material) {
    const auto& object = GetObject(id);
    if (!cloths_.contains(id) && cloths_.size() >= MaxClothInstances) {
        throw std::invalid_argument("Cloth instance limit exceeded.");
    }
    auto instance = PrepareCloth(object.Model,GetWorldTransform(id),pins,material);
    cloths_.insert_or_assign(id,std::move(instance));
}

void Scene::CopyGarmentClothTo(Scene& target) const {
    for (const auto& [id, cloth] : cloths_) {
        if (GetObject(id).Model->Garment) { target.cloths_.emplace(id,std::make_shared<detail::ClothInstance>(*cloth)); }
    }
}

detail::ClothInstance& Scene::RequireCloth(ObjectId id) {
    (void)GetObject(id);
    const auto it = cloths_.find(id);
    if (it == cloths_.end()) { throw std::invalid_argument("Object has no cloth binding."); }
    return *it->second;
}

void Scene::ClearCloth(ObjectId id) {
    (void)GetObject(id);
    cloths_.erase(id);
}

std::shared_ptr<const ClothSurface> Scene::GetClothSurface(ObjectId id) const {
    (void)GetObject(id);
    const auto it = cloths_.find(id);
    return it == cloths_.end() ? nullptr : it->second->Surface;
}

std::optional<ClothMotion> Scene::GetClothMotion(ObjectId id) const {
    (void)GetObject(id);
    const auto it = cloths_.find(id);
    if (it == cloths_.end()) { return std::nullopt; }
    return it->second->Motion;
}

std::vector<ClothCapsule> Scene::GetGarmentColliders(ObjectId id) const {
    const auto& object = GetObject(id);
    const auto wearer = GarmentWearer(object);
    const auto cloth = cloths_.find(id);
    if (!wearer || cloth == cloths_.end()) { return {}; }
    const auto& garment = *object.Model->Garment;
    const auto palette = detail::GarmentSkinPalette(*garment.Body,EvaluatePose(wearer));
    auto capsules = cloth->second->Environment.Capsules;
    const auto customCount = capsules.size();
    AddGarmentCapsules(capsules,garment,palette,GetWorldTransform(wearer));
    capsules.erase(capsules.begin(),capsules.begin()+customCount);
    return capsules;
}

void Scene::SetClothEnvironment(ObjectId id, ClothEnvironment environment) {
    auto& cloth = RequireCloth(id);
    CheckVector(environment.Gravity, 1000);
    CheckVector(environment.WindVelocity, 100);
    if (environment.Capsules.size() > MaxClothCapsules ||
        (environment.GroundHeight && !InRange(*environment.GroundHeight, -WorldLimit, WorldLimit))) {
        throw std::invalid_argument("Invalid cloth ground height or capsule count.");
    }
    for (const auto& capsule : environment.Capsules) {
        CheckVector(capsule.Start, WorldLimit);
        CheckVector(capsule.End, WorldLimit);
        if (!InRange(capsule.Radius, 1e-8f, WorldLimit)) {
            throw std::invalid_argument("Cloth capsules require a positive finite radius.");
        }
    }
    cloth.Environment = std::move(environment);
}

void Scene::SetClothPinTargets(ObjectId id, std::span<const Vec3> worldTargets) {
    auto& cloth = RequireCloth(id);
    if (!worldTargets.empty() && worldTargets.size() != cloth.Pins.size()) {
        throw std::invalid_argument("Cloth pin targets must match the binding's pin count.");
    }
    for (const auto p : worldTargets) { CheckVector(p, WorldLimit); }
    cloth.PinOverrides.assign(worldTargets.begin(), worldTargets.end());
}

void Scene::ResetCloth(ObjectId id) {
    const auto& previous = RequireCloth(id);
    const auto& object = GetObject(id);
    const auto world = GetWorldTransform(id)*object.Model->Parts.front().Transform;
    auto reset = std::make_shared<detail::ClothInstance>(ClothMesh(object.Model), world, previous.SourcePins, previous.Material);
    reset->Environment = previous.Environment;
    reset->PinOverrides = previous.PinOverrides;
    cloths_.at(id) = std::move(reset);
}

void Scene::UpdateCloth(double deltaSeconds) {
    if (!std::isfinite(deltaSeconds) || deltaSeconds < 0) {
        throw std::invalid_argument("Cloth delta must be finite and nonnegative.");
    }
    const double seconds = std::min(deltaSeconds, MaxCatchup);
    struct Update {
        detail::ClothInstance* Cloth;
        const MeshData* Mesh;
        unsigned Steps;
        std::vector<Vector> Targets;
        std::vector<Vector> Guide;
        std::vector<Vector> GuideNormals;
        ClothEnvironment Environment;
        std::vector<ClothLayer> Layers;
        const detail::GarmentContactSurface* Body = nullptr;
        double Tether = 0;
    };
    std::vector<Update> updates;
    updates.reserve(cloths_.size());
    PoseCache poses;
    std::map<ObjectId,detail::GarmentContactSurface> bodySurfaces;
    std::map<ObjectId,detail::GarmentContactSurface> layerSurfaces;
    for (auto& [id, instance] : cloths_) {
        const auto& object = GetObject(id);
        const auto& mesh = ClothMesh(object.Model);
        const auto steps = instance->DueSteps(seconds);
        auto& update = updates.emplace_back(Update{instance.get(),&mesh,steps,{},{},{},{},{}});
        if (!steps) { continue; }
        update.Environment = instance->Environment;
        const auto world = GetWorldTransform(id)*object.Model->Parts.front().Transform;
        const auto wearer = GarmentWearer(object);
        std::vector<Mat4> palette;
        if (wearer) {
            const auto& garment = *object.Model->Garment;
            const auto pose = ResolvePose(wearer,poses);
            palette = detail::GarmentSkinPalette(*garment.Body,*pose);
            const auto bodyWorld = GetWorldTransform(wearer);
            double allowance = .038;
            if (garment.Spec.Style == GarmentStyle::PleatedSkirt) { allowance = .085; }
            if (garment.Spec.Style == GarmentStyle::GymShorts) { allowance = .012; }
            update.Tether = allowance*MaxScale(world);
            AddGarmentCapsules(update.Environment.Capsules,garment,palette,bodyWorld);
            if (!garment.RestColliders.empty()) {
                update.Body = &bodySurfaces.try_emplace(wearer,*garment.Body,palette,bodyWorld).first->second;
            }
            if (instance->Environment.CollideWithInnerGarments) {
                // Sample the inner layers before updating any cloth, in scene creation order.
                for (const auto inner : order_) {
                    if (inner == id) { break; }
                    const auto found = cloths_.find(inner);
                    if (found == cloths_.end() || GarmentWearer(GetObject(inner)) != wearer) { continue; }
                    const auto& cloth = *found->second;
                    const auto& geometry = ClothMesh(GetObject(inner).Model);
                    const auto it = layerSurfaces.try_emplace(inner,geometry,*cloth.Surface).first;
                    update.Layers.push_back({&it->second,instance->Material.Thickness+cloth.Material.Thickness});
                }
            }
        }
        const auto target = [&](std::uint32_t index) {
            const auto& vertex = mesh.Vertices[index];
            const auto point = world.TransformPoint(detail::GarmentSkinPoint(vertex,palette));
            CheckVector(point,WorldLimit);
            return ToVector(point);
        };
        if (wearer && object.Model->Garment->Spec.Fit.FollowBody) {
            update.Guide.reserve(instance->Particles.size());
            for (auto index : instance->ParticleVertices) { update.Guide.push_back(target(index)); }
            if (object.Model->Garment->Spec.Style != GarmentStyle::Custom) {
                const auto worldNormal = world.NormalMatrix();
                update.GuideNormals.reserve(instance->Particles.size());
                for (auto index : instance->ParticleVertices) {
                    const auto& vertex = mesh.Vertices[index];
                    Vector n;
                    for (std::size_t i = 0; i < vertex.Joints.size(); ++i) {
                        if (vertex.Weights[i] > 0) {
                            n += TransformNormal(palette.at(vertex.Joints[i]),vertex.Normal)*vertex.Weights[i];
                        }
                    }
                    n = TransformNormal(worldNormal,n.Array());
                    const auto length = n.Length();
                    update.GuideNormals.push_back(length > 1e-8 ? n*(1/length) : Vector{});
                }
            }
        }
        update.Targets.reserve(instance->Pins.size());
        if (!instance->PinOverrides.empty()) {
            for (const auto pin : instance->PinOverrides) { update.Targets.push_back(ToVector(pin)); }
            if (!update.Guide.empty()) {
                // Explicit pins are part of the deformation that the elastic targets follow.
                for (std::size_t i = 0; i < instance->Pins.size(); ++i) { update.Guide[instance->Pins[i]] = update.Targets[i]; }
            }
        } else {
            for (const auto pin : instance->SourcePins) { update.Targets.push_back(target(pin)); }
        }
    }
    for (auto& update : updates) {
        update.Cloth->Advance(*update.Mesh,std::move(update.Targets),update.Guide,update.GuideNormals,
                              update.Environment,update.Body,update.Layers,update.Tether,update.Steps,seconds);
    }
}
} // namespace lv
