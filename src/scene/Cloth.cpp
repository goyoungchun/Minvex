#include <minvex/Scene.h>
#include <minvex/Garment.h>

#include "GarmentBodySurface.h"
#include "GarmentLayerContact.h"
#include "HandbagDynamics.h"
#include "core/SurfaceMath.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>

namespace lv {
namespace {

using namespace detail::cloth;

constexpr double StepSeconds = 1.0 / 120;
constexpr double MaxCatchup = 12 * StepSeconds;
constexpr float WorldLimit = 1e6f;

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
    Vector Rest, Position, Previous, Velocity, Force, ContactNormal, ContactVelocity;
    double InverseMass = 0;
    double DrapeWeight = 1;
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
    unsigned SharedSteps;
};

GarmentRegion WornRegion(const GarmentSpec& spec) {
    return spec.Style==GarmentStyle::Custom ? spec.Region : GetGarmentRegion(spec.Style);
}

struct ContactTimer {
    using Clock = std::chrono::steady_clock;
    double* Total;
    Clock::time_point Start;

    explicit ContactTimer(double* total) : Total(total), Start(total ? Clock::now() : Clock::time_point{}) {}
    ~ContactTimer() {
        if (Total) { *Total += std::chrono::duration<double,std::milli>(Clock::now()-Start).count(); }
    }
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
        particle.ContactVelocity = {};
    }
    if (environment.GroundHeight && particle.Position.Y < *environment.GroundHeight+thickness) {
        particle.Position.Y = *environment.GroundHeight+thickness;
        particle.ContactNormal = {0,1,0};
        particle.ContactVelocity = {};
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
    if (model->Garment && model->Garment->SimulationMesh) { return model->Garment->SimulationMesh->Geometry; }
    return mesh.Primitives.front().Geometry;
}

} // namespace

namespace detail {

struct ClothInstance {
    struct WornShoes { ModelHandle Model; std::vector<ShoeUpper> Feet; };
    std::map<ObjectId,WornShoes> Shoes;
    ClothMaterial Material;
    ClothEnvironment Environment;
    std::vector<std::uint32_t> SourcePins, Pins, VertexParticles;
    std::vector<std::uint32_t> ParticleVertices;
    std::vector<Vec3> PinOverrides;
    std::vector<Vector> PreviousPins;
    std::vector<Particle> Particles;
    std::vector<Edge> Edges;
    std::vector<std::pair<std::uint32_t,std::uint32_t>> Boundaries;
    std::vector<std::pair<std::uint32_t,std::uint32_t>> BodyContactEdges;
    std::vector<Bend> Bends;
    std::vector<Triangle> Triangles;
    std::vector<Vertex> RenderTemplate;
    std::shared_ptr<const ClothSurface> Surface;
    std::shared_ptr<const GarmentSimulationMesh> RenderProxy;
    std::shared_ptr<const ClothSurface> DenseSurface;
    std::vector<Vertex> DenseTemplate;
    std::vector<Vec3> DenseOffsets;
    std::vector<float> HemWeights;
    std::vector<std::uint32_t> DenseNormalGroups;
    std::vector<Triangle> DenseTriangles;
    struct SkirtEdge { std::uint32_t A,B; Vec3 Rest; float MoveA; };
    std::vector<SkirtEdge> SkirtEdges;
    struct SleeveJoint { std::size_t Index; Vec3 Shoulder, Forearm; };
    std::array<SleeveJoint,2> SleeveJoints{};
    bool TailoredUpper = false;
    bool Jeans = false;
    bool Shorts = false;
    ClothMotion Motion;
    double Remainder = 0;
    bool Mirrored = false;
    std::optional<Bounds> CorrectedBodyEdges;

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
        for (const auto& [edge,use] : connectivity) {
            if (!use.Paired) { Boundaries.push_back(edge); }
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

    void AttachRenderMesh(const ModelAsset& model,const Mat4& world) {
        RenderProxy=model.Garment->SimulationMesh;
        TailoredUpper=GetGarmentRegion(model.Garment->Spec.Style)==GarmentRegion::UpperBody;
        Shorts=model.Garment->Spec.Style==GarmentStyle::GymShorts;
        if (TailoredUpper) {
            const auto& body=*model.Garment->Body;
            const auto& skin=body.Skins.front();
            const std::array shoulders{"UpperArm.L","UpperArm.R"},forearms{"Forearm.L","Forearm.R"};
            const auto joint=[&](const char* name) {
                const auto id=FindSkeletonJoint(body.Skeleton,name);
                return std::ranges::find(skin.Joints,id)-skin.Joints.begin();
            };
            for (std::size_t i=0;i<SleeveJoints.size();++i) {
                const auto a=joint(shoulders[i]),b=joint(forearms[i]);
                SleeveJoints[i]={static_cast<std::size_t>(a),skin.InverseBindMatrices[a].InverseAffine().TransformPoint({}),
                                 skin.InverseBindMatrices[b].InverseAffine().TransformPoint({})};
            }
        }
        const auto& render=model.Meshes[model.Parts.front().MeshIndex].Primitives.front().Geometry;
        DenseTemplate=render.Vertices;
        std::map<std::array<float,3>,std::uint32_t> seams;
        DenseNormalGroups.reserve(DenseTemplate.size());
        for (std::uint32_t i=0;i<DenseTemplate.size();++i) {
            DenseNormalGroups.push_back(seams.try_emplace(DenseTemplate[i].Position,i).first->second);
        }
        DenseTriangles.reserve(render.Indices.size()/3);
        for (std::size_t i=0;i<render.Indices.size();i+=3) {
            DenseTriangles.push_back({render.Indices[i],render.Indices[i+1],render.Indices[i+2]});
        }
        if (RenderProxy->Attachments.size()!=DenseTemplate.size() || std::ranges::any_of(RenderProxy->Attachments,
                [&](const auto& attachment){return attachment.Triangle>=Triangles.size();})) {
            throw std::invalid_argument("Invalid garment render bindings.");
        }
        if (model.Garment->Spec.Style==GarmentStyle::PleatedSkirt) {
            std::set<std::pair<std::uint32_t,std::uint32_t>> edges;
            for (const auto& tri:DenseTriangles) {
                for (unsigned j=0;j<3;++j) {
                    const auto a=DenseNormalGroups[tri[j]],b=DenseNormalGroups[tri[(j+1)%3]];
                    if (a!=b) { edges.emplace(std::min(a,b),std::max(a,b)); }
                }
            }
            const auto mobility=[&](std::uint32_t i) {
                const auto& binding=RenderProxy->Attachments[i];
                const auto& tri=Triangles[binding.Triangle];
                float free=0;
                for (unsigned k=0;k<3;++k) {
                    if (Particles[tri[k]].InverseMass>0) { free+=binding.Weights[k]; }
                }
                return free;
            };
            for (const auto& [a,b]:edges) {
                const auto ma=mobility(a),mb=mobility(b);
                if (ma+mb<1e-6f) { continue; }
                const auto rest=SubtractVector(ToPoint(DenseTemplate[b].Position),ToPoint(DenseTemplate[a].Position));
                SkirtEdges.push_back({a,b,rest,ma/(ma+mb)});
            }
        }
        const auto& mesh=RenderProxy->Geometry;
        DenseOffsets.reserve(DenseTemplate.size());
        for (std::size_t i=0;i<DenseTemplate.size();++i) {
            const auto& attachment=RenderProxy->Attachments[i];
            const auto at=attachment.Triangle*3;
            const auto a=ToPoint(mesh.Vertices[mesh.Indices[at]].Position);
            const auto b=ToPoint(mesh.Vertices[mesh.Indices[at+1]].Position);
            const auto c=ToPoint(mesh.Vertices[mesh.Indices[at+2]].Position);
            DenseOffsets.push_back(SubtractVector(ToPoint(DenseTemplate[i].Position),BlendPoint(a,b,c,attachment.Weights)));
        }
        PublishRenderMesh({},world,Surface->Revision);
    }

    static std::uint64_t NextRevision() {
        static std::atomic<std::uint64_t> revision{0};
        return revision.fetch_add(1,std::memory_order_relaxed)+1;
    }

    void StartInPose(const MeshData& mesh,std::span<const Mat4> palette,const Mat4& world) {
        for (std::size_t i=0;i<Particles.size();++i) {
            auto& particle=Particles[i];
            const auto position=world.TransformPoint(GarmentSkinPoint(mesh.Vertices[ParticleVertices[i]],palette));
            CheckVector(position,WorldLimit);
            particle.Position=particle.Previous=ToVector(position);
        }
        for (std::size_t i=0;i<Pins.size();++i) { PreviousPins[i]=Particles[Pins[i]].Position; }
        Publish(mesh,palette,world);
    }

    void PublishRenderMesh(std::span<const Mat4> palette,const Mat4& world,std::uint64_t revision,
                           const GarmentContactSurface* body=nullptr,const detail::SkirtEnvelope* skirt=nullptr,std::span<const WaistContact> waists={},double* layerTime=nullptr) {
        const auto worldOrigin=world.TransformPoint({});
        const auto worldNormal=world.NormalMatrix();
        std::vector<Mat4> worldPalette,normals;
        worldPalette.reserve(palette.size());
        normals.reserve(palette.size());
        for (const auto& matrix:palette) {
            worldPalette.push_back(world*matrix);
            normals.push_back(worldNormal*matrix.NormalMatrix());
        }
        auto dense=std::make_shared<ClothSurface>();
        dense->Vertices=DenseTemplate;
        dense->Revision=revision;
        dense->Mirrored=Mirrored;
        float maxDisplacement=0;
        std::vector<std::uint8_t> corrected(dense->Vertices.size());
        std::vector<Vec3> contactDirections(TailoredUpper && body ? dense->Vertices.size() : 0);
        const auto clear=[&](Vec3 point,Vec3 normal,const BodyContact& contact) {
            const auto offset=SubtractVector(contact.Surface,point);
            const auto sameSide=TailoredUpper && DotVector(offset,normal)<.4f*contact.Depth ?
                body->OutermostDistance(point,normal,.085f) : 0;
            return sameSide>0 ? AddVector(point,ScaleVector(normal,sameSide+.0045f)) :
                AddVector(contact.Surface,ScaleVector(offset,.0045f/contact.Depth));
        };
        for (std::size_t i=0;i<dense->Vertices.size();++i) {
            const auto& binding=RenderProxy->Attachments[i];
            const auto& [a,b,c]=Triangles[binding.Triangle];
            auto& v=dense->Vertices[i];
            const auto anchor=BlendPoint(ToPoint(Particles[a].Position.Array()),ToPoint(Particles[b].Position.Array()),
                                         ToPoint(Particles[c].Position.Array()),binding.Weights);
            const auto [x,y,z]=DenseOffsets[i];
            const auto [nx,ny,nz]=v.Normal;
            Vec3 skinned,normal;
            if (worldPalette.empty()) {
                skinned=SubtractVector(world.TransformPoint({x,y,z}),worldOrigin);
                normal=ToPoint(TransformNormal(worldNormal,v.Normal).Array());
            }
            else {
                for (std::size_t j=0;j<v.Weights.size();++j) {
                    const auto w=v.Weights[j];
                    if (w<=0) { continue; }
                    const auto& m=worldPalette[v.Joints[j]].Elements;
                    const auto& n=normals[v.Joints[j]].Elements;
                    skinned.X+=(m[0]*x+m[4]*y+m[8]*z)*w;
                    skinned.Y+=(m[1]*x+m[5]*y+m[9]*z)*w;
                    skinned.Z+=(m[2]*x+m[6]*y+m[10]*z)*w;
                    normal.X+=(n[0]*nx+n[4]*ny+n[8]*nz)*w;
                    normal.Y+=(n[1]*nx+n[5]*ny+n[9]*nz)*w;
                    normal.Z+=(n[2]*nx+n[6]*ny+n[10]*nz)*w;
                }
            }
            auto p=AddVector(anchor,skinned);
            const auto before=p;
            const auto length=std::sqrt(DotVector(normal,normal));
            if (skirt && body) {
                p=skirt->Project(p);
            } else if (body) {
                auto outward=length>1e-10f ? ScaleVector(normal,1/length) : Vec3{};
                if (!contactDirections.empty() && !worldPalette.empty()) {
                    const auto rest=ToPoint(DenseTemplate[i].Position);
                    const auto& sleeve=SleeveJoints[rest.X<0];
                    const auto arm=SubtractVector(sleeve.Forearm,sleeve.Shoulder);
                    const auto delta=SubtractVector(rest,sleeve.Shoulder);
                    const auto t=DotVector(delta,arm)/std::max(DotVector(arm,arm),1e-8f);
                    float armWeight=0;
                    for (std::size_t j=0;j<v.Joints.size();++j) {
                        if (v.Joints[j]==sleeve.Index) { armWeight+=v.Weights[j]; }
                    }
                    if (armWeight>.5f && t>-.16f && t<.62f && std::abs(delta.Y)<.16f) {
                        const auto& transform=worldPalette[sleeve.Index];
                        const auto toward=SubtractVector(delta,ScaleVector(arm,t));
                        const auto ray=SubtractVector(transform.TransformPoint(toward),transform.TransformPoint({}));
                        const auto radius=std::sqrt(DotVector(ray,ray));
                        if (radius>.011f) { outward=ScaleVector(ray,1/radius); }
                    }
                    contactDirections[i]=outward;
                }
                if (const auto contact=body->Penetration(p,.16f,.00025f)) {
                    p=clear(p,outward,*contact);
                }
            }
            for (const auto& [id,shoes]:Shoes) {
                for (const auto& foot:shoes.Feet) { p=foot.Project(p,.006f); }
            }
            v.Position={p.X,p.Y,p.Z};
            if (length>1e-10f) { v.Normal={normal.X/length,normal.Y/length,normal.Z/length}; }
            const auto delta=SubtractVector(p,before);
            corrected[DenseNormalGroups[i]]|=DotVector(delta,delta)>.000002f;
        }
        if (body && (skirt || TailoredUpper || Shorts)) {
            // Cloth can straddle a shoulder or knee with all three corners clear.
            // Share the face contact across the connected render vertices instead
            // of letting the face fold into a spike between separately moved corners.
            for (int pass=0;pass<2;++pass) {
                std::vector<Vec3> moves(dense->Vertices.size());
                std::vector<unsigned> counts(dense->Vertices.size());
                for (const auto& [a,b,c]:DenseTriangles) {
                    const auto ga=DenseNormalGroups[a],gb=DenseNormalGroups[b],gc=DenseNormalGroups[c];
                    const auto& va=dense->Vertices[a];
                    const auto& vb=dense->Vertices[b];
                    const auto& vc=dense->Vertices[c];
                    const auto pa=ToPoint(va.Position),pb=ToPoint(vb.Position),pc=ToPoint(vc.Position);
                    if (!corrected[ga] && !corrected[gb] && !corrected[gc]) {
                        const auto longEdge=[&](auto i,auto j,Vec3 from,Vec3 to) {
                            const auto edge=SubtractVector(from,to);
                            const auto rest=SubtractVector(ToPoint(DenseTemplate[i].Position),ToPoint(DenseTemplate[j].Position));
                            // Seated thighs can cross a broad panel even without stretching it.
                            const auto threshold=Shorts ? .0004f : std::max(.0004f,4*DotVector(rest,rest));
                            return DotVector(edge,edge)>=threshold;
                        };
                        if (!longEdge(a,b,pa,pb) && !longEdge(b,c,pb,pc) && !longEdge(c,a,pc,pa)) { continue; }
                    }
                    Vec3 worst;
                    const auto n=contactDirections.empty() ? Vec3{} :
                        AddVector(contactDirections[a],AddVector(contactDirections[b],contactDirections[c]));
                    const auto dir=ScaleVector(n,1/std::sqrt(std::max(1e-8f,DotVector(n,n))));
                    for (const auto point:{ScaleVector(AddVector(pa,AddVector(pb,pc)),1.f/3),
                                          ScaleVector(AddVector(pa,pb),.5f),ScaleVector(AddVector(pb,pc),.5f),
                                          ScaleVector(AddVector(pc,pa),.5f)}) {
                        const auto contact=body->Penetration(point,.12f,.001f);
                        if (!contact) { continue; }
                        const auto target=skirt ? skirt->Project(point) : clear(point,dir,*contact);
                        const auto offset=SubtractVector(target,point);
                        if (DotVector(offset,offset)>DotVector(worst,worst)) { worst=offset; }
                    }
                    if (DotVector(worst,worst)==0) { continue; }
                    for (const auto group:{ga,gb,gc}) {
                        moves[group]=AddVector(moves[group],worst);
                        ++counts[group];
                    }
                }
                for (std::size_t i=0;i<dense->Vertices.size();++i) {
                    const auto group=DenseNormalGroups[i];
                    if (counts[group]==0) { continue; }
                    auto& v=dense->Vertices[i];
                    const auto p=AddVector(ToPoint(v.Position),ScaleVector(moves[group],.85f/counts[group]));
                    v.Position={p.X,p.Y,p.Z};
                    corrected[group]=1;
                }
            }
        }
        if (skirt) {
            // A detailed pleat can cross two coarse panel triangles. Distribute
            // excess extension over its sewn edges after contact with the lap.
            for (int pass=0;pass<4;++pass) {
                for (const auto& [a,b,rest,moveA]:SkirtEdges) {
                    const auto edge=ToVector(ToPoint(dense->Vertices[b].Position))-ToVector(ToPoint(dense->Vertices[a].Position));
                    const auto limit=1.28*TransformNormal(world,ToVector(rest).Array()).Length();
                    const auto squared=edge.Dot(edge);
                    if (squared<=limit*limit || squared<1e-14) { continue; }
                    const auto correction=ToPoint((edge*(1-limit/std::sqrt(squared))).Array());
                    const auto pa=AddVector(ToPoint(dense->Vertices[a].Position),ScaleVector(correction,moveA));
                    const auto pb=SubtractVector(ToPoint(dense->Vertices[b].Position),ScaleVector(correction,1-moveA));
                    dense->Vertices[a].Position=ToVector(skirt->Project(pa)).Array();
                    dense->Vertices[b].Position=ToVector(skirt->Project(pb)).Array();
                }
            }
            for (std::size_t i=0;i<dense->Vertices.size();++i) {
                dense->Vertices[i].Position=dense->Vertices[DenseNormalGroups[i]].Position;
            }
        }
        for (const auto& waist:waists) {
            const ContactTimer measure(layerTime);
            for (std::size_t i=0;i<dense->Vertices.size();++i) {
                auto& v=dense->Vertices[i];
                const auto hem=HemWeights.empty() ? 0 : HemWeights[i];
                const auto p=ToPoint(v.Position);
                const auto guide=hem>0 && waist.Settling() ? GarmentSkinPoint(DenseTemplate[i],worldPalette) : p;
                v.Position=ToVector(waist.Project(p,hem,guide)).Array();
            }
        }
        for (std::size_t i=0;i<dense->Vertices.size();++i) {
            const auto p=ToPoint(dense->Vertices[i].Position);
            if (i==0) { dense->WorldBounds={p,p}; }
            else { Include(dense->WorldBounds,p); }
            if (!DenseSurface) { continue; }
            const auto delta=SubtractVector(p,ToPoint(DenseSurface->Vertices[i].Position));
            maxDisplacement=std::max(maxDisplacement,DotVector(delta,delta));
        }
        // Recalculate the lighting from the deformed fabric across UV seams.
        // Limit each triangle's influence so a stretched sliver cannot shade its whole neighborhood.
        std::vector<Vec3> smooth(dense->Vertices.size());
        for (const auto& [a,b,c]:DenseTriangles) {
            const auto p=ToVector(ToPoint(dense->Vertices[a].Position));
            const auto cross=(ToVector(ToPoint(dense->Vertices[b].Position))-p).Cross(ToVector(ToPoint(dense->Vertices[c].Position))-p);
            const auto area=cross.Length();
            if (area<1e-10f) { continue; }
            const auto face=ToPoint((cross*((Mirrored ? -1 : 1)*std::min(1.0,.00025/area))).Array());
            for (const auto i:{a,b,c}) { smooth[DenseNormalGroups[i]]=AddVector(smooth[DenseNormalGroups[i]],face); }
        }
        for (std::size_t i=0;i<dense->Vertices.size();++i) {
            auto& normal=dense->Vertices[i].Normal;
            const auto rest=ToPoint(normal),actual=smooth[DenseNormalGroups[i]];
            const auto length=std::sqrt(DotVector(actual,actual));
            if (length<1e-10f || DotVector(rest,actual)<=0) { continue; }
            const auto blended=AddVector(ScaleVector(rest,.32f),ScaleVector(actual,.68f/length));
            const auto unit=ScaleVector(blended,1/std::sqrt(DotVector(blended,blended)));
            normal={unit.X,unit.Y,unit.Z};
        }
        Motion.PeakPublishedDisplacement=std::sqrt(maxDisplacement);
        DenseSurface=std::move(dense);
    }

    void Publish(const MeshData& mesh,std::span<const Mat4> palette={},const Mat4& world=Mat4::Identity(),
                 const GarmentContactSurface* body=nullptr,const detail::SkirtEnvelope* skirt=nullptr,std::span<const WaistContact> waists={},double* layerTime=nullptr) {
        Motion.PeakPublishedDisplacement = 0;
        if (!RenderProxy) {
            for (const auto& waist:waists) {
                const ContactTimer measure(layerTime);
                for (std::size_t i=0;i<Particles.size();++i) {
                    auto& p=Particles[i];
                    const auto hem=HemWeights.empty() ? 0 : HemWeights[ParticleVertices[i]];
                    if (p.InverseMass==0) { continue; }
                    const auto point=ToPoint(p.Position.Array());
                    const auto guide=hem>0 && waist.Settling() ? world.TransformPoint(GarmentSkinPoint(mesh.Vertices[ParticleVertices[i]],palette)) : point;
                    p.Position=ToVector(waist.Project(point,hem,guide));
                }
            }
        }
        if ((RenderProxy || waists.empty()) && Surface && std::equal(VertexParticles.begin(), VertexParticles.end(), Surface->Vertices.begin(),
                [&](std::uint32_t index, const Vertex& vertex) { return Particles[index].Position.Array() == vertex.Position; })) {
            if (RenderProxy) { PublishRenderMesh(palette,world,NextRevision(),body,skirt,waists,layerTime); }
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
        double maximum = 0;
        for (std::size_t i = 0; i < next->Vertices.size(); ++i) {
            auto& vertex = next->Vertices[i];
            vertex.Position = Particles[VertexParticles[i]].Position.Array();
            if (Surface) {
                const auto offset = ToVector(ToPoint(vertex.Position))-ToVector(ToPoint(Surface->Vertices[i].Position));
                maximum = std::max(maximum,offset.Dot(offset));
            }
            const auto [x,y,z] = vertex.Position;
            auto& [min,max] = next->WorldBounds;
            if (i == 0) { min = max = {x,y,z}; }
            min = {std::min(min.X,x),std::min(min.Y,y),std::min(min.Z,z)};
            max = {std::max(max.X,x),std::max(max.Y,y),std::max(max.Z,z)};
            const double length = normals[i].Length();
            if (length > 1e-12) { vertex.Normal = (normals[i]*((Mirrored ? -1 : 1)/length)).Array(); }
        }
        next->Revision = NextRevision();
        next->Mirrored = Mirrored;
        Motion.PeakPublishedDisplacement = static_cast<float>(std::sqrt(maximum));
        Surface = std::move(next);
        if (RenderProxy) { PublishRenderMesh(palette,world,Surface->Revision,body,skirt,waists,layerTime); }
    }

    void Step(std::span<const Vector> targets, std::span<const Vector> guide,std::span<const Vector> guideNormals,
              std::span<const double> stretchTargets, std::span<const BendAngle> bendTargets, const ClothEnvironment& environment,
              double tether, double progress) {
        const auto wind = ToVector(Environment.WindVelocity);
        const auto gravity = ToVector(Environment.Gravity);
        const double attenuation = std::exp(-Material.Damping*StepSeconds);
        for (auto& particle : Particles) {
            particle.Force = {};
            particle.Previous = particle.Position;
            particle.ContactNormal = {};
            particle.ContactVelocity = {};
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
                    const double allowance=tether*particle.DrapeWeight;
                    if (distance > allowance) { particle.Position = guide[j]+offset*(allowance/distance); }
                    if (!guideNormals.empty()) {
                        const auto normal = guideNormals[j];
                        const double inward = (particle.Position-guide[j]).Dot(normal);
                        const double slack = allowance*.16;
                        if (inward < -slack) { particle.Position += normal*(-slack-inward); }
                    }
                }
                if (hasColliders) { Collide(particle,environment,Material.Thickness); }
            }
        }
    }

    void SolvePriorLayers(std::span<const ClothLayer> layers,unsigned remaining) {
        if (layers.empty()) { return; }
        for (auto& particle : Particles) {
            if (particle.InverseMass == 0) { continue; }
            for (const auto& layer : layers) {
                if (remaining <= layer.SharedSteps) { continue; }
                const auto p = ToPoint(particle.Position.Array());
                if (const auto contact = layer.Surface->ContactWithOuterLayer(p,layer.Thickness)) {
                    particle.Position = ToVector(contact->Surface);
                    particle.ContactNormal = ToVector(contact->Normal);
                }
            }
        }
    }

    void PrepareTrouserContacts(const MeshData& mesh,float waist,float height) {
        // The long crotch/inner-thigh triangles can cross the body between otherwise clear vertices.
        // Keep the additional samples local so the knee folds and hems still deform freely.
        const float minimumLength = .011f*height;
        for (const auto& edge : Edges) {
            const auto a = ToVector(ToPoint(mesh.Vertices[ParticleVertices[edge.A]].Position));
            const auto b = ToVector(ToPoint(mesh.Vertices[ParticleVertices[edge.B]].Position));
            const auto middle = (a+b)*.5;
            const auto delta = a-b;
            if (std::abs(middle.X) <= .046f*height && middle.Y >= waist-.21f*height &&
                delta.Dot(delta) >= minimumLength*minimumLength) {
                BodyContactEdges.emplace_back(edge.A,edge.B);
            }
        }
    }

    void ProjectBodyVertex(Particle& particle,const GarmentContactSurface& body) const {
        if (particle.InverseMass == 0) { return; }
        const auto point = ToPoint(particle.Position.Array());
        if (const auto contact = body.Penetration(point,.10f,.0005f)) {
            const auto normal = (ToVector(contact->Surface)-ToVector(point))*(1/contact->Depth);
            particle.Position = ToVector(contact->Surface)+normal*Material.Thickness;
            particle.ContactNormal = normal;
            particle.ContactVelocity = {};
        }
    }

    void SolveShoes() {
        for (const auto& [id,shoes]:Shoes) {
            for (const auto& foot:shoes.Feet) {
                for (auto& p:Particles) {
                    if (p.InverseMass==0) { continue; }
                    const auto point=ToPoint(p.Position.Array());
                    const auto next=foot.Project(point,Material.Thickness+.003f);
                    if (next.X==point.X && next.Y==point.Y && next.Z==point.Z) { continue; }
                    const auto delta=ToVector(next)-ToVector(point);
                    p.Position+=delta;
                    p.ContactNormal=delta*(1/std::max(delta.Length(),MinLength));
                }
            }
        }
    }

    void SolveBody(const GarmentContactSurface& body,const detail::SkirtEnvelope* skirt) {
        CorrectedBodyEdges.reset();
        if (skirt) {
            // A skirt encloses both legs. Keep each panel outside the whole wearer
            // along its radial direction, including when a knee has passed the panel.
            for (auto& particle:Particles) {
                if (particle.InverseMass==0) { continue; }
                const auto target=ToVector(skirt->Project(ToPoint(particle.Position.Array())));
                const auto offset=target-particle.Position;
                const auto length=offset.Length();
                if (length<=MinLength) { continue; }
                particle.Position=target;
                particle.ContactNormal=offset*(1/length);
                particle.ContactVelocity={};
            }
            return;
        }
        for (auto& particle : Particles) { ProjectBodyVertex(particle,body); }
        for (const auto& [i,j] : BodyContactEdges) {
            auto& a = Particles[i];
            auto& b = Particles[j];
            const auto inverseMass = a.InverseMass+b.InverseMass;
            if (inverseMass == 0) { continue; }
            const auto midpoint = (a.Position+b.Position)*.5;
            if (const auto contact = body.Penetration(ToPoint(midpoint.Array()),.055f,.001f)) {
                if (!CorrectedBodyEdges) {
                    const auto p = ToPoint(midpoint.Array());
                    CorrectedBodyEdges = Bounds{p,p};
                }
                const auto normal = (ToVector(contact->Surface)-midpoint)*(1/contact->Depth);
                const auto correction = normal*(2*std::min<double>(contact->Depth+Material.Thickness,.012)/inverseMass);
                const auto move = [&](Particle& particle) {
                    Include(*CorrectedBodyEdges,ToPoint(particle.Position.Array()));
                    if (particle.InverseMass == 0) { return; }
                    particle.Position += correction*particle.InverseMass;
                    particle.ContactNormal = normal;
                    ProjectBodyVertex(particle,body);
                    Include(*CorrectedBodyEdges,ToPoint(particle.Position.Array()));
                };
                move(a);
                move(b);
            }
        }
    }

    void FinishStep() {
        double peakDisplacementSquared = 0;
        for (auto& particle : Particles) {
            const auto displacement = particle.Position-particle.Previous;
            peakDisplacementSquared = std::max(peakDisplacementSquared,displacement.Dot(displacement));
            if (particle.InverseMass == 0) { continue; }
            auto velocity = displacement*(1/StepSeconds);
            const auto normal = particle.ContactNormal;
            if (normal.Dot(normal) > 0) {
                const auto relative=velocity-particle.ContactVelocity;
                const auto normalSpeed = relative.Dot(normal);
                const auto outward = std::clamp(normalSpeed,0.0,std::max(0.0,(particle.Velocity-particle.ContactVelocity).Dot(normal)));
                // Apply contact friction once per substep and suppress projection-induced bounce.
                velocity = (relative-normal*normalSpeed)*(1-Material.Friction)+normal*outward+particle.ContactVelocity;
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

    void PrepareAdvance(std::span<const Vector> guide,unsigned steps,double seconds,
                        std::vector<double>& stretchTargets,std::vector<BendAngle>& bendTargets) {
        Remainder = std::max(0.0, Remainder+seconds-steps*StepSeconds);
        if (steps == 0) { return; }
        Motion.PeakSpeed = 0;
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
    }
};

namespace {

Bounds ParticleRegion(const ClothInstance& cloth, float margin) {
    auto lower = cloth.Particles.front().Position;
    auto upper = lower;
    for (const auto& particle : cloth.Particles) {
        const auto p = particle.Position;
        lower = {std::min(lower.X,p.X),std::min(lower.Y,p.Y),std::min(lower.Z,p.Z)};
        upper = {std::max(upper.X,p.X),std::max(upper.Y,p.Y),std::max(upper.Z,p.Z)};
    }
    const Vector padding{margin,margin,margin};
    return {ToPoint((lower-padding).Array()),ToPoint((upper+padding).Array())};
}

void SolveBagContact(HandbagDynamics& bag,Vec3 anchor,ClothInstance& cloth,ClothUpdateTiming* timing) {
    const ContactTimer measure(timing ? &timing->BagCollisionMs : nullptr);
    const auto pad=cloth.Material.Thickness;
    if (timing) { ++timing->BagGarmentPairs; }
    if (!Overlaps(ParticleRegion(cloth,pad),bag.WorldBounds)) { return; }
    if (timing) {
        ++timing->BagOverlappingPairs;
        timing->BagSamplesConsidered+=cloth.Particles.size()+cloth.Edges.size();
    }
    auto region=Expand(bag.WorldBounds,pad);
    const auto sample=[&](Particle& a,Particle& b,double wb) {
        const double wa=1-wb;
        const auto p=a.Position*wa+b.Position*wb;
        if (!Contains(region,p)) { return; }
        if (timing) { ++timing->BagNarrowTests; }
        const auto mass=wa*wa*a.InverseMass+wb*wb*b.InverseMass;
        Vec3 shift,speed;
        if (!bag.Contact(ToPoint(p.Array()),pad,static_cast<float>(mass),shift,speed)) { return; }
        if (timing) { ++timing->BagContacts; }
        const auto d=ToVector(shift);
        const auto len=d.Length();
        const auto move=[&](Particle& particle,double weight) {
            if (weight<=0 || particle.InverseMass==0 || len<=MinLength) { return; }
            particle.Position+=d*(weight*particle.InverseMass/mass);
            particle.ContactNormal=d*(1/len);
            particle.ContactVelocity=LimitSpeed(ToVector(speed));
        };
        move(a,wa); move(b,wb);
        bag.Finish(anchor);
        region=Expand(bag.WorldBounds,pad);
    };
    for (auto& p:cloth.Particles) { sample(p,p,0); }
    // Each proxy edge is unique, so adjacent triangles share its contact.
    for (const auto& edge:cloth.Edges) { sample(cloth.Particles[edge.A],cloth.Particles[edge.B],.5); }
}
GarmentContactSurface LayerSurface(const ClothInstance& target,Bounds region) {
    std::vector<Vec3> points;
    points.reserve(target.Particles.size());
    for (const auto& particle : target.Particles) { points.push_back(ToPoint(particle.Position.Array())); }
    return GarmentContactSurface(target.Triangles,points,target.Mirrored,region);
}

void ShareLayerContacts(ClothInstance& moving, ClothInstance& target, bool outside, float gap,Bounds region) {
    const auto surface = LayerSurface(target,region);
    const auto sample = [&](Particle& a, Particle& b, double fraction) {
        const auto p = a.Position*(1-fraction)+b.Position*fraction;
        if (!Contains(region,p)) { return; }
        const auto contact = surface.ContactWithOuterLayer(ToPoint(p.Array()),gap,outside);
        if (!contact) { return; }
        const auto normal = ToVector(contact->Normal);
        const auto& [i,j,k] = contact->Triangle;
        const std::array<Particle*,5> particles{&a,&b,&target.Particles[i],&target.Particles[j],&target.Particles[k]};
        const std::array<double,5> weights{1-fraction,fraction,-contact->Weights[0],-contact->Weights[1],-contact->Weights[2]};
        double distance = 0, inverseMass = 0;
        for (std::size_t n = 0; n < particles.size(); ++n) {
            distance += particles[n]->Position.Dot(normal)*weights[n];
            inverseMass += particles[n]->InverseMass*weights[n]*weights[n];
        }
        if (distance >= gap || inverseMass == 0) { return; }
        const auto correction = std::min(gap-distance,.012)/inverseMass;
        for (std::size_t n = 0; n < particles.size(); ++n) {
            auto& particle = *particles[n];
            const auto offset = correction*particle.InverseMass*weights[n];
            if (offset != 0) {
                particle.Position += normal*offset;
                particle.ContactNormal = normal*std::copysign(1.0,offset);
            }
        }
    };
    if (outside) {
        for (auto& particle : moving.Particles) { sample(particle,particle,0); }
    }
    // Include both exposed hems. A boundary edge may cross even when its endpoints clear the other mesh.
    for (const auto& [a,b] : moving.Boundaries) { sample(moving.Particles[a],moving.Particles[b],.5); }
}

void SolveSharedLayers(ClothInstance& outer, ClothInstance& inner) {
    const float gap = outer.Material.Thickness+inner.Material.Thickness;
    const float pad=std::max(gap,.025f);
    const auto a=ParticleRegion(outer,pad),b=ParticleRegion(inner,pad);
    if (!Overlaps(a,b)) { return; }
    const Bounds region{{std::max(a.Min.X,b.Min.X),std::max(a.Min.Y,b.Min.Y),std::max(a.Min.Z,b.Min.Z)},
                        {std::min(a.Max.X,b.Max.X),std::min(a.Max.Y,b.Max.Y),std::min(a.Max.Z,b.Max.Z)}};
    ShareLayerContacts(outer,inner,true,gap,region);
    ShareLayerContacts(inner,outer,false,gap,region);
}

void SolveCorrectedInnerLayer(ClothInstance& outer,const ClothInstance& inner,const GarmentContactSurface* body) {
    const float gap = outer.Material.Thickness+inner.Material.Thickness;
    const auto region = Expand(*inner.CorrectedBodyEdges,std::max(.052f,2*gap));
    std::optional<GarmentContactSurface> surface;
    // The inner edge was just moved out of the wearer. Give that space to the corrected fabric.
    const auto sample = [&](Particle& first,Particle& second,double fraction) {
        const auto other = 1-fraction;
        const auto inverseMass = first.InverseMass*other*other+second.InverseMass*fraction*fraction;
        if (inverseMass == 0) { return; }
        const auto p = first.Position*other+second.Position*fraction;
        if (!Contains(region,p)) { return; }
        if (!surface) { surface.emplace(LayerSurface(inner,Expand(region,std::max(.025f,gap)))); }
        if (const auto contact = surface->ContactWithOuterLayer(ToPoint(p.Array()),gap)) {
            const auto normal = ToVector(contact->Normal);
            const auto depth = (ToVector(contact->Surface)-p).Dot(normal);
            const auto correction = normal*(std::clamp(depth,0.0,.012)/inverseMass);
            const auto move = [&](Particle& particle,double weight) {
                if (particle.InverseMass == 0 || weight == 0) { return; }
                particle.Position += correction*(particle.InverseMass*weight);
                particle.ContactNormal = normal;
                if (body) { outer.ProjectBodyVertex(particle,*body); }
            };
            move(first,other);
            move(second,fraction);
        }
    };
    for (auto& particle : outer.Particles) { sample(particle,particle,0); }
    for (const auto& [a,b] : outer.Boundaries) { sample(outer.Particles[a],outer.Particles[b],.5); }
}

} // namespace
} // namespace detail

std::shared_ptr<detail::ClothInstance> Scene::PrepareCloth(const ModelHandle& model,const Mat4& world,
    std::span<const std::uint32_t> pins,const ClothMaterial& material,const EvaluatedPose* pose) {
    const auto& mesh = ClothMesh(model);
    if (mesh.Vertices.size() > MaxClothVertices || mesh.Indices.size()/3 > MaxClothTriangles ||
        pins.size() > mesh.Vertices.size()) {
        throw std::invalid_argument("Cloth vertex, triangle or pin limit exceeded.");
    }
    ValidateMesh(mesh);
    material.Validate();
    const auto transform=world*model->Parts.front().Transform;
    auto cloth = std::make_shared<detail::ClothInstance>(mesh,transform,pins,material);
    const auto garment = model->Garment.get();
    cloth->Jeans=garment && garment->Spec.Style==GarmentStyle::WideLegJeans;
    if (garment && garment->Spec.Style!=GarmentStyle::Custom &&
        (GetGarmentRegion(garment->Spec.Style)==GarmentRegion::UpperBody || garment->Spec.Style==GarmentStyle::GymShorts)) {
        // Close to the neckline, cuffs or waistband there is little slack.
        // The free panels can lag the pose and drape under their own mass.
        const double transition=.19*MaxScale(transform);
        const auto& skin=garment->Body->Skins.front();
        const auto chest=FindSkeletonJoint(garment->Body->Skeleton,"Chest");
        const auto belly=FindSkeletonJoint(garment->Body->Skeleton,"Belly");
        const auto pelvis=FindSkeletonJoint(garment->Body->Skeleton,"Pelvis");
        for (std::size_t i=0;i<cloth->Particles.size();++i) {
            auto& particle=cloth->Particles[i];
            double nearest=transition;
            for (const auto pin:cloth->Pins) {
                nearest=std::min(nearest,(particle.Rest-cloth->Particles[pin].Rest).Length());
            }
            const double t=nearest/transition;
            particle.DrapeWeight=.12+.88*t*t*(3-2*t);
            if (GetGarmentRegion(garment->Spec.Style)==GarmentRegion::UpperBody) {
                const auto& v=mesh.Vertices[cloth->ParticleVertices[i]];
                // Supported fabric has less room to lift from the rib cage,
                // while the hem and sleeves retain their independent drape.
                const auto slack=garment->Spec.Style==GarmentStyle::Hoodie ? .72 : .46;
                double support=0,limb=0;
                for (unsigned j=0;j<4;++j) {
                    if (v.Weights[j]<=0) { continue; }
                    const auto joint=skin.Joints[v.Joints[j]];
                    if (joint==chest) { support+=v.Weights[j]; }
                    else if (joint!=belly && joint!=pelvis) { limb+=v.Weights[j]; }
                }
                particle.DrapeWeight*=std::lerp(1.,slack,support*std::max(0.,1-5*limb));
            }
        }
    }
    if (garment && WornRegion(garment->Spec)==GarmentRegion::UpperBody) {
        cloth->Environment.CollideWithInnerGarments=true;
        cloth->Environment.ShareLayerCorrection=true;
        const auto& vertices=model->Meshes[model->Parts.front().MeshIndex].Primitives.front().Geometry.Vertices;
        const auto& body=*garment->Body;
        const auto& joints=body.Skins.front().Joints;
        const std::array torsoJoints{FindSkeletonJoint(body.Skeleton,"Pelvis"),FindSkeletonJoint(body.Skeleton,"Belly"),
            FindSkeletonJoint(body.Skeleton,"Chest"),FindSkeletonJoint(body.Skeleton,"Hip.L"),FindSkeletonJoint(body.Skeleton,"Hip.R")};
        const auto rise=.20f*(body.ModelBounds.Max.Y-body.ModelBounds.Min.Y);
        cloth->HemWeights.reserve(vertices.size());
        float bottom=std::numeric_limits<float>::max();
        for (const auto& v:vertices) {
            float torso=0;
            for (std::size_t j=0;j<v.Weights.size();++j) {
                if (v.Weights[j]>0 && std::ranges::find(torsoJoints,joints[v.Joints[j]])!=torsoJoints.end()) { torso+=v.Weights[j]; }
            }
            cloth->HemWeights.push_back(torso);
            if (torso>.5f) { bottom=std::min(bottom,v.Position[1]); }
        }
        for (std::size_t i=0;i<vertices.size();++i) {
            const float t=std::clamp(1-(vertices[i].Position[1]-bottom)/std::max(rise,.001f),0.f,1.f);
            cloth->HemWeights[i]*=t*t*(3-2*t);
        }
    }
    if (garment && garment->SimulationMesh) {
        cloth->AttachRenderMesh(*model,transform);
        if (pose) { cloth->StartInPose(mesh,detail::GarmentSkinPalette(*garment->Body,*pose),transform); }
    }
    if (garment && garment->Body &&
        (garment->Spec.Style == GarmentStyle::WideLegJeans || garment->Spec.Style == GarmentStyle::GymShorts)) {
        const auto highest=std::ranges::max_element(mesh.Vertices,{},[](const Vertex& vertex){return vertex.Position[1];});
        const auto& [lo,hi]=garment->Body->ModelBounds;
        const auto height=garment->Body->Human ? garment->Body->Human->Measurements.HeightCm*.01f : hi.Y-lo.Y;
        cloth->PrepareTrouserContacts(mesh,highest->Position[1],height);
    }
    return cloth;
}

std::shared_ptr<detail::ClothInstance> Scene::RefitCloth(ObjectId id,const ModelHandle& model,const Mat4& world,
    std::span<const std::uint32_t> pins,const ClothMaterial& material) const {
    const auto parent=GetObject(id).Parent;
    const auto& fit=*model->Garment;
    const auto pose=fit.SimulationMesh && parent && GetObject(parent).Model==fit.Body ?
        std::optional{EvaluatePose(parent)} : std::nullopt;
    auto cloth=PrepareCloth(model,world,pins,material,pose ? &*pose : nullptr);
    if (const auto previous=cloths_.find(id); previous!=cloths_.end()) {
        cloth->Environment=previous->second->Environment;
        if (previous->second->SourcePins==cloth->SourcePins) { cloth->PinOverrides=previous->second->PinOverrides; }
    }
    return cloth;
}

void Scene::SetCloth(ObjectId id, std::span<const std::uint32_t> pins, const ClothMaterial& material) {
    const auto& object = GetObject(id);
    if (!cloths_.contains(id) && cloths_.size() >= MaxClothInstances) {
        throw std::invalid_argument("Cloth instance limit exceeded.");
    }
    auto instance = PrepareCloth(object.Model,GetWorldTransform(id),pins,material);
    cloths_.insert_or_assign(id,std::move(instance));
}

std::optional<Mat4> Scene::HandbagWorld(ObjectId id) const {
    const auto& object=GetObject(id);
    const auto it=handbags_.find(id);
    if (it==handbags_.end() || !it->second || it->second->Model!=object.Model || GarmentWearer(object)!=it->second->Wearer) { return {}; }
    return it->second->World;
}

bool Scene::IsHandbagHeld(ObjectId id) const {
    return HandbagWorld(id).has_value() && handbags_.at(id)->Held;
}

void Scene::CopyGarmentClothTo(Scene& target) const {
    for (const auto& [id,bag]:handbags_) { target.handbags_[id]=bag ? std::make_shared<detail::HandbagDynamics>(*bag) : nullptr; }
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
    if (it==cloths_.end()) { return nullptr; }
    return it->second->DenseSurface ? it->second->DenseSurface : it->second->Surface;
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
    const auto wearer=GarmentWearer(object);
    const auto pose=wearer && object.Model->Garment->SimulationMesh ? std::optional{EvaluatePose(wearer)} : std::nullopt;
    auto reset = PrepareCloth(object.Model,GetWorldTransform(id),previous.SourcePins,previous.Material,pose ? &*pose : nullptr);
    reset->Environment = previous.Environment;
    reset->PinOverrides = previous.PinOverrides;
    cloths_.at(id) = std::move(reset);
}

void Scene::UpdateCloth(double deltaSeconds) {
    UpdateClothImpl(deltaSeconds,nullptr);
}

void Scene::UpdateCloth(double deltaSeconds, ClothUpdateTiming& timing) {
    UpdateClothImpl(deltaSeconds,&timing);
}

void Scene::UpdateClothImpl(double deltaSeconds, ClothUpdateTiming* timing) {
    if (!std::isfinite(deltaSeconds) || deltaSeconds < 0) {
        throw std::invalid_argument("Cloth delta must be finite and nonnegative.");
    }
    const double seconds = std::min(deltaSeconds, MaxCatchup);
    if (timing) { *timing = {}; }
    if (!HasGarmentDynamics() || seconds==0) { return; }
    auto* bodyTime = timing ? &timing->BodyCollisionMs : nullptr;
    auto* layerTime = timing ? &timing->LayerCollisionMs : nullptr;
    struct WearerFrame {
        std::vector<ObjectId> Footwear, Bottoms;
        std::shared_ptr<const EvaluatedPose> Pose;
        std::vector<Mat4> Palette;
        Mat4 World;
        std::optional<detail::GarmentContactSurface> Body;
        std::optional<WaistFrame> Waist;
    };
    struct Update {
        detail::ClothInstance* Cloth;
        const MeshData* Mesh;
        unsigned Steps;
        bool Visible;
        std::vector<Vector> Targets;
        std::vector<Vector> Guide;
        std::vector<Vector> GuideNormals;
        ClothEnvironment Environment;
        std::vector<ClothLayer> Layers;
        const WearerFrame* Wearer = nullptr;
        std::span<const ObjectId> Bottoms;
        const detail::GarmentContactSurface* Body = nullptr;
        double Tether = 0;
        std::vector<double> StretchTargets;
        std::vector<BendAngle> BendTargets;
        std::span<const Mat4> RenderPalette;
        Mat4 RenderWorld=Mat4::Identity();
        std::optional<detail::SkirtEnvelope> Skirt;
    };
    std::vector<Update> updates;
    updates.reserve(cloths_.size());
    struct SharedPair {
        detail::ClothInstance* Outer;
        detail::ClothInstance* Inner;
        const detail::GarmentContactSurface* Body;
        unsigned CommonSteps;
    };
    std::vector<SharedPair> sharedLayers;
    PoseCache poses;
    struct BagStep { detail::HandbagDynamics* Bag; unsigned Steps; Vec3 Anchor; };
    std::vector<BagStep> bags;
    std::map<ObjectId,WearerFrame> wearers;
    std::map<ObjectId,detail::GarmentContactSurface> layerSurfaces;
    // Use scene creation order for deterministic resolution of multiple shared layers.
    std::vector<ObjectId> ordered;
    std::map<ObjectId,ClothSurface> skinnedBottoms;
    ordered.reserve(cloths_.size());
    for (const auto id:order_) {
        if (cloths_.contains(id)) { ordered.push_back(id); }
        const auto& object=GetObject(id);
        if (!object.Model || !object.Model->Garment) { continue; }
        const auto& spec=object.Model->Garment->Spec;
        const bool bottom=WornRegion(spec)==GarmentRegion::LowerBody;
        const bool shoe=spec.Style!=GarmentStyle::Custom && GetGarmentRegion(spec.Style)==GarmentRegion::Footwear;
        const bool handbag=spec.Style==GarmentStyle::Handbag;
        if (!bottom && !shoe && !handbag) { continue; }
        const auto wearer=GarmentWearer(object);
        if (!wearer || !HierarchyVisible(id)) { continue; }
        auto& frame=wearers[wearer];
        if (bottom) { frame.Bottoms.push_back(id); }
        if (shoe) { frame.Footwear.push_back(id); }
        if (!handbag) { continue; }
        const auto& body=*object.Model->Garment->Body;
        const auto pose=ResolvePose(wearer,poses);
        const auto bone=object.Model->Meshes.front().Primitives.front().Geometry.Vertices.front().Joints[0];
        auto& bag=handbags_[id];
        const bool fresh=!bag || bag->Model!=object.Model || bag->Wearer!=wearer;
        if (fresh) {
            const auto palm=body.Skins.front().Joints[bone];
            const auto initial=GetWorldTransform(id)*pose->Global[palm]*body.Skins.front().InverseBindMatrices[bone];
            bag=std::make_shared<detail::HandbagDynamics>(object.Model,wearer,initial);
        }
        bag->ReadGrip(*pose,GetWorldTransform(wearer));
        if (fresh) { bag->PreviousTarget=bag->Target; }
        bag->Remainder+=seconds;
        const auto steps=static_cast<unsigned>((bag->Remainder+1e-10)/StepSeconds);
        bag->Remainder-=steps*StepSeconds;
        if (steps) { bags.push_back({bag.get(),steps,{}}); }
    }
    for (const auto id : ordered) {
        auto& instance = cloths_.at(id);
        const auto& object = GetObject(id);
        const auto& mesh = ClothMesh(object.Model);
        const auto steps = instance->DueSteps(seconds);
        auto& update = updates.emplace_back();
        update.Cloth=instance.get();
        update.Mesh=&mesh;
        update.Steps=steps;
        update.Visible=HierarchyVisible(id);
        if (!steps) { continue; }
        update.Environment = instance->Environment;
        const auto world = GetWorldTransform(id)*object.Model->Parts.front().Transform;
        const auto wearer = GarmentWearer(object);
        if (!wearer) { instance->Shoes.clear(); }
        std::span<const Mat4> palette;
        if (wearer) {
            const auto& garment = *object.Model->Garment;
            auto& frame=wearers[wearer];
            if (!frame.Pose) {
                frame.Pose=ResolvePose(wearer,poses);
                frame.World=GetWorldTransform(wearer);
                frame.Palette=detail::GarmentSkinPalette(*garment.Body,*frame.Pose);
            }
            update.Wearer=&frame;
            palette=frame.Palette;
            const auto& bodyWorld=frame.World;
            const auto joint=[&](const char* name) {
                const auto index=FindSkeletonJoint(garment.Body->Skeleton,name);
                return ToVector(bodyWorld.TransformPoint(frame.Pose->Global[index].TransformPoint({})));
            };
            if (instance->Jeans) {
                const auto& worn=frame.Footwear;
                for (const auto other:worn) {
                    const auto& shoe=GetObject(other);
                    auto& cached=instance->Shoes[other];
                    if (cached.Model!=shoe.Model) {
                        detail::ClothInstance::WornShoes fitted{shoe.Model,{}};
                        const auto& part=shoe.Model->Parts.front();
                        const auto& geometry=shoe.Model->Meshes[part.MeshIndex].Primitives.front().Geometry;
                        std::set<std::uint16_t> joints;
                        for (const auto& v:geometry.Vertices) { joints.insert(v.Joints[0]); }
                        for (const auto footJoint:joints) { fitted.Feet.emplace_back(geometry,footJoint); }
                        cached=std::move(fitted);
                    }
                    const auto shoeWorld=GetWorldTransform(other);
                    for (auto& foot:cached.Feet) { foot.SetPose(palette,shoeWorld); }
                }
                std::erase_if(instance->Shoes,[&](const auto& entry){return std::ranges::find(worn,entry.first)==worn.end();});
            }
            double allowance = .038;
            if (garment.Spec.Style == GarmentStyle::PleatedSkirt) {
                allowance=.075;
            }
            if (garment.Spec.Style == GarmentStyle::GymShorts) { allowance = .032; }
            update.Tether = allowance*MaxScale(world);
            AddGarmentCapsules(update.Environment.Capsules,garment,palette,bodyWorld);
            if (!garment.RestColliders.empty()) {
                const ContactTimer measure(bodyTime);
                if (!frame.Body) { frame.Body.emplace(*garment.Body,palette,bodyWorld); }
                auto& surface=*frame.Body;
                if (instance->RenderProxy) { surface.PrepareDenseContact(); }
                update.Body=&surface;
                if (garment.Spec.Style==GarmentStyle::PleatedSkirt) {
                    const auto left=joint("Hip.L"),right=joint("Hip.R"),hip=(left+right)*.5;
                    const auto kneeL=joint("Shin.L"),kneeR=joint("Shin.R");
                    const auto legs=hip-(kneeL+kneeR)*.5;
                    const auto spine=joint("Chest")-hip;
                    const auto unit=[](Vector v) { return v*(1/std::max(MinLength,v.Length())); };
                    const auto up=unit(unit(spine)+unit(legs));
                    const auto side=unit((left-right)-up*(left-right).Dot(up));
                    const double length=((left-kneeL).Length()+(right-kneeR).Length())*.5;
                    if (length>MinLength && up.Length()>.99 && side.Length()>.99) {
                        update.Skirt=surface.FitSkirtEnvelope(ToPoint(hip.Array()),ToPoint(up.Array()),ToPoint(side.Array()),
                                                              static_cast<float>(length),.008f*MaxScale(bodyWorld));
                    }
                }
            }
            if (update.Visible && instance->Environment.CollideWithInnerGarments) {
                const ContactTimer measure(layerTime);
                // Sample the inner layers before updating any cloth, in scene creation order.
                const auto region=WornRegion(garment.Spec);
                const bool upper=region==GarmentRegion::UpperBody;
                if (upper && !frame.Bottoms.empty()) {
                    update.Bottoms=frame.Bottoms;
                    if (!frame.Waist) {
                        const auto origin=ToVector(bodyWorld.TransformPoint({}));
                        const auto up=ToVector(bodyWorld.TransformPoint({0,1,0}))-origin;
                        const auto vertical=up*(1/up.Length());
                        const auto horizontal=ToVector(bodyWorld.TransformPoint({1,0,0}))-origin;
                        const auto side=horizontal-vertical*horizontal.Dot(vertical);
                        const auto thighs=joint("Shin.L")+joint("Shin.R")-joint("Hip.L")-joint("Hip.R");
                        const auto bend=std::clamp((1+thighs.Dot(vertical)/std::max(thighs.Length(),MinLength)-.12)/.75,0.,1.);
                        frame.Waist=WaistFrame{joint("Pelvis"),vertical,side*(1/side.Length()),
                                              bend*bend*(3-2*bend),MaxScale(bodyWorld)};
                    }
                }
                bool earlier=true;
                for (const auto inner : ordered) {
                    if (inner==id) { earlier=false; continue; }
                    if (GarmentWearer(GetObject(inner)) != wearer || !HierarchyVisible(inner)) { continue; }
                    const auto& lower=GetObject(inner).Model->Garment->Spec;
                    const auto innerRegion=WornRegion(lower);
                    const bool waistPair=upper && innerRegion==GarmentRegion::LowerBody;
                    if (region==GarmentRegion::LowerBody && innerRegion==GarmentRegion::UpperBody) { continue; }
                    if (!earlier && !waistPair) { continue; }
                    auto& cloth = *cloths_.at(inner);
                    const auto common = std::min(steps,cloth.DueSteps(seconds));
                    if (instance->Environment.ShareLayerCorrection && common != 0) {
                        sharedLayers.push_back({instance.get(),&cloth,update.Body,common});
                        if (common == steps) { continue; }
                    }
                    const auto& geometry = ClothMesh(GetObject(inner).Model);
                    const auto it = layerSurfaces.try_emplace(inner,geometry,*cloth.Surface).first;
                    update.Layers.push_back({&it->second,instance->Material.Thickness+cloth.Material.Thickness,
                                             instance->Environment.ShareLayerCorrection ? common : 0u});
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
            if (object.Model->Garment->Spec.Style != GarmentStyle::Custom && !update.Skirt) {
                const auto worldNormal = world.NormalMatrix();
                update.GuideNormals.reserve(instance->Particles.size());
                for (auto index : instance->ParticleVertices) {
                    const auto& vertex = mesh.Vertices[index];
                    Vector n;
                    for (std::size_t i = 0; i < vertex.Joints.size(); ++i) {
                        if (vertex.Weights[i] > 0) {
                            n += TransformNormal(palette[vertex.Joints[i]],vertex.Normal)*vertex.Weights[i];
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
        if (instance->RenderProxy || !update.Bottoms.empty()) {
            update.RenderPalette=palette;
            update.RenderWorld=world;
        }
    }
    unsigned maxSteps = 0;
    for (const auto& entry:bags) { maxSteps=std::max(maxSteps,entry.Steps); }
    for (auto& update : updates) {
        update.Cloth->PrepareAdvance(update.Guide,update.Steps,seconds,update.StretchTargets,update.BendTargets);
        maxSteps = std::max(maxSteps,update.Steps);
    }
    // Align shorter schedules to the end of the update when a cloth was rebound between frames.
    for (unsigned remaining = maxSteps; remaining > 0; --remaining) {
        for (auto& [bag,steps,anchor]:bags) {
            if (remaining>steps) { continue; }
            const float t=float(steps-remaining+1)/steps;
            anchor=detail::AddVector(bag->PreviousTarget,detail::ScaleVector(detail::SubtractVector(bag->Target,bag->PreviousTarget),t));
            bag->Step(anchor,static_cast<float>(StepSeconds));
        }
        for (auto& update : updates) {
            if (remaining > update.Steps) { continue; }
            update.Cloth->Step(update.Targets,update.Guide,update.GuideNormals,update.StretchTargets,update.BendTargets,
                               update.Environment,update.Tether,double(update.Steps-remaining+1)/update.Steps);
            if (!update.Layers.empty()) {
                const ContactTimer measure(layerTime);
                update.Cloth->SolvePriorLayers(update.Layers,remaining);
            }
        }
        {
            const ContactTimer measure(sharedLayers.empty() ? nullptr : layerTime);
            for (const auto& pair : sharedLayers) {
                if (remaining <= pair.CommonSteps) { detail::SolveSharedLayers(*pair.Outer,*pair.Inner); }
            }
        }
        for (auto& update : updates) {
            if (remaining > update.Steps) { continue; }
            if (update.Body) {
                const ContactTimer measure(bodyTime);
                update.Cloth->SolveBody(*update.Body,update.Skirt ? &*update.Skirt : nullptr);
            }
            update.Cloth->SolveShoes();
        }
        for (const auto& pair : sharedLayers) {
            if (remaining <= pair.CommonSteps && pair.Inner->CorrectedBodyEdges) {
                const ContactTimer measure(layerTime);
                detail::SolveCorrectedInnerLayer(*pair.Outer,*pair.Inner,pair.Body);
            }
        }
        for (auto& [bag,steps,anchor]:bags) {
            if (remaining>steps) { continue; }
            for (auto& update:updates) {
                if (remaining>update.Steps || !update.Visible) { continue; }
                detail::SolveBagContact(*bag,anchor,*update.Cloth,timing);
            }
        }
        for (auto& update : updates) {
            if (remaining <= update.Steps) { update.Cloth->FinishStep(); }
        }
    }
    for (const auto& entry:bags) { entry.Bag->PreviousTarget=entry.Bag->Target; }
    // Publish the deformed inner surface before fitting the visible outer hem.
    std::stable_partition(updates.begin(),updates.end(),[](const auto& u){return u.Bottoms.empty();});
    for (auto& update : updates) {
        if (!update.Steps) { continue; }
        std::vector<WaistContact> waists;
        if (!update.Bottoms.empty()) {
            const ContactTimer measure(layerTime);
            const auto limit=detail::ParticleRegion(*update.Cloth,.035f);
            for (const auto inner:update.Bottoms) {
                const auto& model=*GetObject(inner).Model;
                const auto& part=model.Parts.front();
                const auto& mesh=model.Meshes[part.MeshIndex].Primitives.front().Geometry;
                const auto it=cloths_.find(inner);
                const auto* cloth=it==cloths_.end() ? nullptr : it->second.get();
                if (!cloth) {
                    const auto [entry,inserted]=skinnedBottoms.try_emplace(inner);
                    if (inserted) {
                        const auto objectWorld=GetWorldTransform(inner);
                        const auto world=part.SkinIndex ? objectWorld : objectWorld*part.Transform;
                        auto& surface=entry->second;
                        surface.Vertices.reserve(mesh.Vertices.size());
                        for (const auto& vertex:mesh.Vertices) {
                            const auto p=world.TransformPoint(part.SkinIndex ? detail::GarmentSkinPoint(vertex,update.Wearer->Palette) :
                                                               ToPoint(vertex.Position));
                            CheckVector(p,WorldLimit);
                            if (surface.Vertices.empty()) { surface.WorldBounds={p,p}; }
                            else { Include(surface.WorldBounds,p); }
                            surface.Vertices.emplace_back().Position={p.X,p.Y,p.Z};
                        }
                    }
                }
                const auto& innerSurface=cloth ? *(cloth->DenseSurface ? cloth->DenseSurface : cloth->Surface) : skinnedBottoms.at(inner);
                const auto& box=innerSurface.WorldBounds;
                if (!Overlaps(box,limit)) { continue; }
                const Bounds overlap{{std::max(box.Min.X,limit.Min.X),std::max(box.Min.Y,limit.Min.Y),std::max(box.Min.Z,limit.Min.Z)},
                                     {std::min(box.Max.X,limit.Max.X),std::min(box.Max.Y,limit.Max.Y),std::min(box.Max.Z,limit.Max.Z)}};
                const auto thickness=cloth ? cloth->Material.Thickness : model.Garment->Fabric.Thickness;
                waists.emplace_back(innerSurface,mesh.Indices,Expand(overlap,.035f),*update.Wearer->Waist,
                                    .003+thickness+update.Cloth->Material.Thickness);
            }
        }
        update.Cloth->PreviousPins = std::move(update.Targets);
        update.Cloth->Publish(*update.Mesh,update.RenderPalette,update.RenderWorld,update.Body,
                              update.Skirt ? &*update.Skirt : nullptr,waists,layerTime);
    }
}
} // namespace lv
