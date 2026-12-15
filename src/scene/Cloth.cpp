#include <minvex/Scene.h>
#include <minvex/Garment.h>

#include "ClothContact.h"
#include "ClothWork.h"
#include "GarmentBodySurface.h"
#include "GarmentLayerContact.h"
#include "HandbagDynamics.h"
#include "assets/GarmentPatterns.h"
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

struct BodySupport {
    Vector Point, Normal;
    double Correction = 0;
};

struct Particle {
    Vector Rest, Position, Previous, Velocity, Force, ContactNormal, ContactVelocity;
    std::optional<BodySupport> Support;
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

void CollideBoxes(Particle& particle, std::span<const Bounds> boxes, double thickness) {
    for (const auto& box : boxes) {
        if (auto normal = ProjectBox(particle.Position,box,thickness)) {
            particle.ContactNormal = *normal;
            particle.ContactVelocity = {};
        }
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
    CollideBoxes(particle,environment.Boxes,thickness);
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

Vec3 ProjectOutsideShoes(Vec3 point,float gap,std::span<const ShoeUpper> feet,const GarmentContactSurface* body) {
    for (const auto& foot:feet) {
        const auto next=foot.Project(point,gap);
        if (next.X==point.X && next.Y==point.Y && next.Z==point.Z) { continue; }
        // A boot can overlap the other leg's collision bounds during a stride.
        // Never pull clear fabric into that leg when resolving the shoe.
        if (body) {
            const auto newHit=body->Penetration(next,.12f,.001f);
            if (newHit) {
                const auto oldHit=body->Penetration(point,.12f,.001f);
                if (!oldHit || newHit->Depth>oldHit->Depth) { continue; }
            }
        }
        point=next;
    }
    return point;
}

struct ClothInstance {
    struct WornShoes {
        ModelHandle Model;
        std::vector<ShoeUpper> Feet;
        Mat4 World{};
        std::optional<GarmentContactSurface> Surface;
    };
    std::map<ObjectId,WornShoes> Shoes;
    ClothMaterial Material;
    ClothEnvironment Environment;
    std::vector<std::uint32_t> SourcePins, Pins, VertexParticles;
    std::vector<std::uint32_t> ParticleVertices;
    std::vector<Vec3> PinOverrides;
    std::vector<Vector> PreviousPins;
    std::vector<Vector> PreviousGuide;
    std::vector<Particle> Particles;
    std::vector<Edge> Edges;
    std::vector<std::pair<std::uint32_t,std::uint32_t>> Boundaries;
    std::vector<std::pair<std::uint32_t,std::uint32_t>> BodyContactEdges,CuffEdges;
    std::vector<Bend> Bends;
    std::vector<Triangle> Triangles;
    std::vector<Vertex> RenderTemplate;
    std::shared_ptr<const ClothSurface> Surface;
    std::shared_ptr<const GarmentSimulationMesh> RenderProxy;
    std::shared_ptr<const ClothSurface> DenseSurface;
    std::vector<Vertex> DenseTemplate;
    std::vector<Vec3> DenseOffsets;
    std::vector<float> HemWeights;
    std::vector<std::vector<std::uint32_t>> HemGroups;
    std::vector<float> SkirtWaistWeights;
    std::vector<std::uint32_t> DenseNormalGroups;
    std::vector<Triangle> DenseTriangles;
    std::vector<std::vector<std::uint32_t>> DenseIncidentFaces;
    struct RenderEdge { std::uint32_t A,B; Vec3 Rest; float MoveA; bool Sleeve; double Limit=0; };
    std::vector<RenderEdge> RenderEdges;
    std::vector<StrainEdge> StrainEdges;
    struct CachedLayer { ModelHandle Model; std::optional<GarmentContactSurface> Surface; };
    std::map<ObjectId,CachedLayer> DenseLayerCache;
    CachedLayer BodyCache;
    struct SleeveJoint { std::size_t Index,Elbow; Vec3 Shoulder, Forearm; };
    std::array<SleeveJoint,2> SleeveJoints{};
    struct ArmholeGuide {
        Triangle Corners{};
        std::array<float,3> Weights{};
        float Influence=0,Clearance=0,TorsoWeight=0;
    };
    std::vector<ArmholeGuide> Armholes,AbdomenGuides;
    std::vector<Triangle> ShoulderFaces;
    std::array<std::vector<std::uint32_t>,2> ElbowFaces;
    std::vector<std::array<std::uint32_t,2>> ArmholeEdges;
    float SleeveSupport=0;
    ModelHandle GuideBody;
    bool TailoredUpper = false;
    bool GuidedSleeves = false;
    bool LongGarment = false;
    bool CloseFit = false;
    bool Jeans = false;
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
        const auto style=model.Garment->Spec.Style;
        LongGarment=style==GarmentStyle::Dress || style==GarmentStyle::HoodedCloak;
        TailoredUpper=GetGarmentRegion(style)==GarmentRegion::UpperBody && style!=GarmentStyle::HoodedCloak;
        const auto& fit=model.Garment->Spec.Fit;
        CloseFit=fit.Fabric==GarmentFabric::BodyHugging;
        GuidedSleeves=TailoredUpper && fit.FollowPose.value_or(fit.FollowBody);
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
                SleeveJoints[i]={static_cast<std::size_t>(a),static_cast<std::size_t>(b),skin.InverseBindMatrices[a].InverseAffine().TransformPoint({}),
                                 skin.InverseBindMatrices[b].InverseAffine().TransformPoint({})};
            }
        }
        const auto& render=model.Meshes[model.Parts.front().MeshIndex].Primitives.front().Geometry;
        DenseTemplate=render.Vertices;
        if (style==GarmentStyle::PleatedSkirt) {
            const auto& bounds=model.Garment->Body->ModelBounds;
            const float height=bounds.Max.Y-bounds.Min.Y;
            const float waist=model.ModelBounds.Max.Y;
            SkirtWaistWeights.reserve(DenseTemplate.size());
            for (const auto& vertex:DenseTemplate) {
                const float t=std::clamp((waist-vertex.Position[1]-.023f*height)/(.052f*height),0.f,1.f);
                SkirtWaistWeights.push_back(1-t*t*(3-2*t));
            }
        }
        if (GuidedSleeves) {
            const auto width=GradePattern(model.Garment->Spec).Width;
            // The sleeve may grow looser but its crown must still cover the
            // deltoid. Dropping all support on XL leaves exposed shoulder triangles.
            SleeveSupport=fit.FollowBody ? std::clamp(.64f-1.65f*(width-1),.38f,.70f) : 0.f;
            // In a closed armpit, nearest points in the *posed* mesh can
            // switch from the ribs to the opposite side of the arm. Retain
            // the wearer's actual rest triangle across that transition.
            GuideBody=model.Garment->Body;
            const GarmentContactSurface skin(*GuideBody,{},Mat4::Identity());
            const bool fitAbdomen=fit.FollowBody && (style==GarmentStyle::FittedTee ||
                style==GarmentStyle::CrewNeckTee || style==GarmentStyle::DressShirt);
            const auto bellyJoint=FindSkeletonJoint(GuideBody->Skeleton,"Belly");
            const auto chestJoint=FindSkeletonJoint(GuideBody->Skeleton,"Chest");
            const auto& bodySkin=GuideBody->Skins.front();
            const auto bellyIndex=std::ranges::find(bodySkin.Joints,bellyJoint)-bodySkin.Joints.begin();
            const auto belly=bodySkin.InverseBindMatrices[bellyIndex].InverseAffine().TransformPoint({});
            const float stature=GuideBody->ModelBounds.Max.Y-GuideBody->ModelBounds.Min.Y;
            if (fitAbdomen) { AbdomenGuides.resize(DenseTemplate.size()); }
            Armholes.resize(DenseTemplate.size());
            for (std::size_t i=0;i<DenseTemplate.size();++i) {
                const auto p=ToPoint(DenseTemplate[i].Position);
                const auto& joint=SleeveJoints[p.X<0];
                if (fitAbdomen && p.Z>belly.Z && std::abs(p.Y-belly.Y)<.105f*stature &&
                    std::abs(p.X-belly.X)<.87f*std::abs(joint.Shoulder.X)) {
                    if (const auto patch=skin.NearestPatch(p,.10f*stature); patch && patch->Normal.Z>.45f) {
                        const auto taper=[](float u){u=std::clamp(u,0.f,1.f);return u*u*(3-2*u);};
                        const float vertical=taper((.105f-std::abs(p.Y-belly.Y)/stature)/.049f);
                        const float front=taper((patch->Normal.Z-.45f)/.30f);
                        const float strength=std::clamp((1.16f-width)/.16f,0.f,1.f);
                        const float gap=(style==GarmentStyle::FittedTee ? .006f :
                            style==GarmentStyle::CrewNeckTee ? .008f : .012f)*stature/1.7f;
                        AbdomenGuides[i]={patch->Triangle,patch->Weights,.97f*vertical*front*strength,gap};
                    }
                }
                const auto armLength=std::max(.01f,std::abs(joint.Forearm.X-joint.Shoulder.X));
                const auto reach=(std::abs(p.X)-std::abs(joint.Shoulder.X))/armLength;
                const auto drop=(joint.Shoulder.Y-p.Y)/armLength;
                // The torso guide should release the sleeve before the elbow
                // so a forearm fold can follow its own joint and clearance.
                const auto weight=std::clamp((reach+.4f)/.20f,0.f,1.f)*std::clamp((1.04f-reach)/.42f,0.f,1.f)*
                    std::clamp((drop+.40f)/.35f,0.f,1.f)*std::clamp((1.1f-drop)/.4f,0.f,1.f);
                if (weight==0) { continue; }
                if (const auto hit=skin.NearestPatch(p,.12f)) {
                    const auto height=DotVector(SubtractVector(p,hit->Surface),hit->Normal);
                    float torso=0;
                    const auto& vertex=DenseTemplate[i];
                    for (std::size_t j=0;j<vertex.Joints.size();++j) {
                        const auto jointId=bodySkin.Joints[vertex.Joints[j]];
                        if (jointId==chestJoint || jointId==bellyJoint) { torso+=vertex.Weights[j]; }
                    }
                    // Keep a little of the seam's original thickness without
                    // copying the wide rest gap into a closing joint.
                    Armholes[i]={hit->Triangle,hit->Weights,weight,std::clamp(height,.0038f,.0045f),torso};
                }
            }
        }
        std::map<std::array<float,3>,std::uint32_t> seams;
        DenseNormalGroups.reserve(DenseTemplate.size());
        for (std::uint32_t i=0;i<DenseTemplate.size();++i) {
            DenseNormalGroups.push_back(seams.try_emplace(DenseTemplate[i].Position,i).first->second);
        }
        std::vector<int> elbowSide(DenseTemplate.size(),-1);
        if (GuidedSleeves) {
            for (std::size_t i=0;i<DenseTemplate.size();++i) {
                const auto& v=DenseTemplate[i];
                const int side=v.Position[0]<0;
                const auto& joint=SleeveJoints[side];
                const auto span=SubtractVector(joint.Forearm,joint.Shoulder);
                const auto t=DotVector(SubtractVector(ToPoint(v.Position),joint.Shoulder),span)/
                    std::max(DotVector(span,span),1e-8f);
                float sleeve=0;
                for (std::size_t j=0;j<v.Weights.size();++j) {
                    if (v.Joints[j]==joint.Index || v.Joints[j]==joint.Elbow) { sleeve+=v.Weights[j]; }
                }
                if (t>.59f && t<1.47f && sleeve>.55f) { elbowSide[i]=side; }
            }
        }
        DenseTriangles.reserve(render.Indices.size()/3);
        DenseIncidentFaces.resize(DenseTemplate.size());
        for (std::size_t i=0;i<render.Indices.size();i+=3) {
            DenseTriangles.push_back({render.Indices[i],render.Indices[i+1],render.Indices[i+2]});
            const auto [a,b,c]=DenseTriangles.back();
            const Triangle roots{DenseNormalGroups[a],DenseNormalGroups[b],DenseNormalGroups[c]};
            if (SleeveSupport>0 && std::ranges::any_of(roots,[&](auto i){return Armholes[i].Influence>0;})) {
                ShoulderFaces.push_back(roots);
            }
            for (int side=0;side<2;++side) {
                if (std::ranges::any_of(roots,[&](auto i){return elbowSide[i]==side;})) {
                    ElbowFaces[side].push_back(static_cast<std::uint32_t>(i/3));
                }
            }
            for (const auto corner:DenseTriangles.back()) {
                DenseIncidentFaces[DenseNormalGroups[corner]].push_back(static_cast<std::uint32_t>(i/3));
            }
        }
        if (!HemWeights.empty()) {
            // Vertices in a group have disjoint incident triangles, so their
            // welded fans can be tested and updated concurrently.
            const auto unused=std::numeric_limits<std::uint32_t>::max();
            std::vector<std::uint32_t> groups(DenseTemplate.size(),unused), occupied;
            for (std::uint32_t root=0;root<groups.size();++root) {
                if (DenseNormalGroups[root]!=root || HemWeights[root]<.20f) { continue; }
                for (const auto face:DenseIncidentFaces[root]) {
                    for (const auto corner:DenseTriangles[face]) {
                        const auto group=groups[DenseNormalGroups[corner]];
                        if (group!=unused) { occupied[group]=root; }
                    }
                }
                const auto group=std::ranges::find_if(occupied,[&](auto used){return used!=root;})-occupied.begin();
                if (group==static_cast<std::ptrdiff_t>(occupied.size())) {
                    occupied.push_back(root);
                    HemGroups.emplace_back();
                }
                groups[root]=static_cast<std::uint32_t>(group);
                HemGroups[group].push_back(root);
            }
        }
        if (RenderProxy->Attachments.size()!=DenseTemplate.size() || std::ranges::any_of(RenderProxy->Attachments,
                [&](const auto& attachment){return attachment.Triangle>=Triangles.size();})) {
            throw std::invalid_argument("Invalid garment render bindings.");
        }
        {
            // Fitted sleeves have much less slack than a loose body panel.
            // Identify them from the skin, including cuffs and split UV seams.
            std::vector<bool> sleeve(DenseTemplate.size());
            if (TailoredUpper) {
                const auto& body=*model.Garment->Body;
                const auto& skin=body.Skins.front();
                std::vector<bool> arm(skin.Joints.size());
                for (std::size_t i=0;i<arm.size();++i) {
                    for (auto j=skin.Joints[i];j!=NoJoint;j=body.Skeleton.Joints[j].Parent) {
                        if (j==skin.Joints[SleeveJoints[0].Index] || j==skin.Joints[SleeveJoints[1].Index]) {
                            arm[i]=true;
                            break;
                        }
                    }
                }
                for (std::size_t i=0;i<DenseTemplate.size();++i) {
                    const auto& vertex=DenseTemplate[i];
                    float weight=0;
                    for (std::size_t j=0;j<vertex.Weights.size();++j) {
                        if (vertex.Weights[j]>0 && arm[vertex.Joints[j]]) { weight+=vertex.Weights[j]; }
                    }
                    // Torso-side armhole vertices can carry almost entirely chest
                    // weights. Keep them in the same strain solve as the sleeve.
                    const auto shoulder=SleeveJoints[vertex.Position[0]<0].Shoulder;
                    const bool armhole=std::abs(vertex.Position[0])>.7f*std::abs(shoulder.X) &&
                        vertex.Position[1]>shoulder.Y-.20f;
                    if (weight>.5f || armhole) { sleeve[DenseNormalGroups[i]]=true; }
                }
            }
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
                return free*(1.f-.9f*binding.SkinFollow);
            };
            for (const auto& [a,b]:edges) {
                const auto ma=mobility(a),mb=mobility(b);
                if (!TailoredUpper && ma+mb<1e-6f) { continue; }
                auto rest=SubtractVector(ToPoint(DenseTemplate[b].Position),ToPoint(DenseTemplate[a].Position));
                if (SleeveSupport>0 && (Armholes[a].Influence || Armholes[b].Influence)) {
                    // During transfer an edge can land on two different
                    // panels across the armpit. Do not treat the resulting
                    // span as slack available for further extension.
                    const auto& joint=SleeveJoints[DenseTemplate[a].Position[0]<0];
                    const auto span=.16f*std::abs(joint.Forearm.X-joint.Shoulder.X);
                    const auto length=std::sqrt(DotVector(rest,rest));
                    if (span>0 && length>span) { rest=ScaleVector(rest,span/length); }
                }
                // Pins constrain the simulation mesh. On the render mesh even
                // two pinned neighbours may separate during contact projection.
                const auto fraction=ma+mb<1e-6f ? .5f : ma/(ma+mb);
                const bool trim=RenderProxy->Attachments[a].SkinFollow>0 || RenderProxy->Attachments[b].SkinFollow>0;
                const float side=trim ? .04f : .2f;
                RenderEdges.push_back({a,b,rest,TailoredUpper ? std::clamp(fraction,side,1-side) : fraction,
                                       sleeve[a] || sleeve[b]});
                if (SleeveSupport>0 && Armholes[a].Influence>0 && Armholes[b].Influence>0) {
                    ArmholeEdges.push_back({a,b});
                }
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

    void ClearElbows(std::span<Vertex> vertices,const GarmentContactSurface& body,
                     std::span<const Mat4> palette,float scale) const {
        if (palette.empty()) { return; }
        const auto point=[&](auto i){return ToPoint(vertices[i].Position);};
        const auto rootsOf=[&](std::uint32_t face) {
            const auto [a,b,c]=DenseTriangles[face];
            return Triangle{DenseNormalGroups[a],DenseNormalGroups[b],DenseNormalGroups[c]};
        };
        std::vector<char> pending;
        const float gap=std::max(.0012f,Material.Thickness)*scale;
        for (std::size_t side=0;side<ElbowFaces.size();++side) {
            if (ElbowFaces[side].empty()) { continue; }
            const auto& [upper,lower,shoulder,forearm]=SleeveJoints[side];
            const auto axis=SubtractVector(forearm,shoulder);
            const auto rotate=[&](std::size_t joint) {
                return SubtractVector(palette[joint].TransformPoint(axis),palette[joint].TransformPoint({}));
            };
            const auto a=rotate(upper),b=rotate(lower);
            if (DotVector(a,b)>.64f*std::sqrt(DotVector(a,a)*DotVector(b,b))) { continue; }
            // Corners on a bent sleeve can clear independently while a long
            // edge or the middle of the triangle cuts across the elbow crease.
            struct Move { Vec3 Shift; float Depth=0; };
            std::vector<Move> moves(vertices.size());
            std::vector<bool> moved(vertices.size(),true);
            for (int pass=0;pass<3;++pass) {
                bool changed=false;
                for (const auto face:ElbowFaces[side]) {
                    const auto [i,j,k]=rootsOf(face);
                    if (!moved[i] && !moved[j] && !moved[k]) { continue; }
                    const auto p=point(i),q=point(j),r=point(k);
                    const std::array samples{p,q,r,BlendPoint(p,q,r,{.5f,.5f,0}),
                        BlendPoint(p,q,r,{0,.5f,.5f}),BlendPoint(p,q,r,{.5f,0,.5f}),
                        BlendPoint(p,q,r,{1.f/3,1.f/3,1.f/3})};
                    Vec3 escape,origin;
                    const auto deepest=[&](Vec3 shift,bool findEscape) {
                        float depth=0;
                        for (auto sample:samples) {
                            sample=AddVector(sample,shift);
                            if (const auto hit=body.Penetration(sample,.045f*scale,.0007f*scale);
                                hit && hit->Depth>depth) {
                                depth=hit->Depth;
                                if (findEscape) {
                                    escape=SubtractVector(hit->Surface,sample);
                                    origin=sample;
                                }
                            }
                        }
                        return depth;
                    };
                    const auto depth=deepest({},true);
                    if (depth<=0) { continue; }
                    if (pending.empty()) { pending.resize(DenseTriangles.size()); }
                    // A correction can move the shared seam into skin on
                    // an adjoining face. Refine the complete one-ring.
                    for (const auto root:{i,j,k}) {
                        for (const auto neighbor:DenseIncidentFaces[root]) { pending[neighbor]=true; }
                    }
                    const float limit=.023f*scale;
                    auto shift=ScaleVector(escape,std::min(depth+gap,limit)/depth);
                    auto remaining=deepest(shift,false);
                    if (remaining>.0015f*scale) {
                        // Nearest exits can land in the opposite half of the
                        // folded arm. Try directions along the fabric's side.
                        const auto normal=AddVector(ToPoint(vertices[i].Normal),
                            AddVector(ToPoint(vertices[j].Normal),ToPoint(vertices[k].Normal)));
                        const auto across=SubtractVector(origin,palette[upper].TransformPoint(forearm));
                        for (const auto& ray:{normal,across,AddVector(normal,ScaleVector(escape,1/depth))}) {
                            const auto size=std::sqrt(DotVector(ray,ray));
                            if (size<1e-6f) { continue; }
                            const auto direction=ScaleVector(ray,1/size);
                            const auto distance=body.OutermostDistance(origin,direction,limit);
                            const auto candidate=ScaleVector(direction,distance>0 ? std::min(distance+gap,limit) : limit);
                            const auto residual=deepest(candidate,false);
                            if (residual<remaining) { shift=candidate; remaining=residual; }
                            if (remaining<=.0015f*scale) { break; }
                        }
                    }
                    if (remaining>=.9f*depth) { continue; }
                    for (const auto index:{i,j,k}) {
                        if (moves[index].Depth<depth) { moves[index]={shift,depth}; }
                    }
                    changed=true;
                }
                if (!changed) { break; }
                for (std::size_t i=0;i<moves.size();++i) {
                    moved[i]=moves[i].Depth>0;
                    if (moves[i].Depth>0) {
                        vertices[i].Position=ToVector(AddVector(point(i),moves[i].Shift)).Array();
                    }
                    moves[i]={};
                }
            }
        }
        if (!pending.empty()) {
            RefineClothBodyPatch(vertices,DenseTriangles,DenseNormalGroups,DenseIncidentFaces,body,pending,.00065f*scale);
        }
    }

    void FitHemToLayers(std::span<Vertex> vertices,const GarmentContactSurface* body,
                        std::span<const GarmentContactSurface> layers,std::span<const WaistContact> waists,
                        float scale) const {
        if (waists.empty() || HemGroups.empty()) { return; }
        const auto inner=layers.last(waists.size());
        const auto position=[&](auto i){return ToPoint(vertices[i].Position);};
        const float reach=.05f*scale;
        const auto inBox=[&](Vec3 p) {
            return std::ranges::any_of(Environment.Boxes,[&](const auto& box) {
                return Contains(Expand(box,Material.Thickness),ToVector(p));
            });
        };
        const auto canMove=[&](std::uint32_t root,Vec3 target,float gap) {
            if ((body && body->ContainsPoint(target)) || inBox(target)) { return false; }
            const auto current=ToVector(position(root));
            const auto candidate=ToVector(target);
            for (const auto face:DenseIncidentFaces[root]) {
                const auto& [a,b,c]=DenseTriangles[face];
                const Triangle corners{DenseNormalGroups[a],DenseNormalGroups[b],DenseNormalGroups[c]};
                if (corners[0]==corners[1] || corners[1]==corners[2] || corners[2]==corners[0]) { continue; }
                const auto at=[&](auto i){return i==root ? target : position(i);};
                const std::array before{position(corners[0]),position(corners[1]),position(corners[2])};
                const std::array after{at(corners[0]),at(corners[1]),at(corners[2])};
                const auto normal=[](const auto& p) {
                    return ToVector(SubtractVector(p[1],p[0])).Cross(ToVector(SubtractVector(p[2],p[0])));
                };
                if (normal(before).Dot(normal(after))<=0) { return false; }
                for (const auto i:corners) {
                    if (i==root) { continue; }
                    const auto neighbour=ToVector(position(i));
                    const auto oldEdge=(neighbour-current).Length();
                    const auto newEdge=neighbour-candidate;
                    const auto limit=oldEdge+std::max(.0015*scale,.12*oldEdge);
                    if (newEdge.Dot(newEdge)>limit*limit) { return false; }
                }
                const auto center=BlendPoint(after[0],after[1],after[2],{1.f/3,1.f/3,1.f/3});
                if ((body && body->CrossingNormal(after)) || inBox(center)) { return false; }
                for (const auto& layer:layers) {
                    if (layer.CrossingNormal(after) || layer.NearestPatch(center,gap*.45f)) { return false; }
                }
            }
            return true;
        };
        // Tighten against the actual lower panel. Validate every incident
        // triangle of the welded corner to keep seams closed and folds clear.
        const auto fit=[&](std::uint32_t i) {
            const auto point=position(i);
            Vec3 move{};
            float gap=0;
            float best=std::numeric_limits<float>::infinity();
            for (std::size_t layer=0;layer<waists.size();++layer) {
                const auto& waist=waists[layer];
                if (!Contains(waist.Area(),ToVector(point))) { continue; }
                const auto outward=waist.Outward(point);
                const auto start=SubtractVector(point,ScaleVector(outward,reach));
                const auto hit=inner[layer].OutermostDistance(start,outward,reach+waist.Clearance());
                auto direction=outward;
                auto clearance=reach-hit;
                if (hit<=0) {
                    // A ray can miss the open rim. Pull toward the nearest
                    // edge only when it also brings the hem inward.
                    const auto patch=inner[layer].NearestPatch(point,.036f*scale);
                    if (!patch) { continue; }
                    const auto from=SubtractVector(point,patch->Surface);
                    clearance=std::sqrt(DotVector(from,from));
                    if (clearance<1e-6f || DotVector(from,outward)<.6f*clearance ||
                        DotVector(from,patch->Normal)<=0) { continue; }
                    direction=ScaleVector(from,1/clearance);
                }
                const auto distance=(clearance-waist.Clearance())*HemWeights[i];
                if (distance>=best) { continue; }
                move=ScaleVector(direction,-std::min(distance,.034f*scale));
                gap=waist.Clearance();
                best=distance;
            }
            if (!std::isfinite(best) || best<.0015f*scale) { return; }
            for (const float fraction:{1.f,.5f,.25f}) {
                const auto target=AddVector(point,ScaleVector(move,fraction));
                if (!canMove(i,target,gap)) { continue; }
                vertices[i].Position={target.X,target.Y,target.Z};
                break;
            }
        };
        constexpr std::size_t batchSize=96;
        for (const auto& group:HemGroups) {
            RunJobs((group.size()+batchSize-1)/batchSize,[&](std::size_t batch) {
                for (const auto i:std::span(group).subspan(batch*batchSize,std::min(batchSize,group.size()-batch*batchSize))) {
                    fit(i);
                }
            });
        }
        for (std::size_t i=0;i<vertices.size();++i) {
            vertices[i].Position=vertices[DenseNormalGroups[i]].Position;
        }
    }

    static std::uint64_t NextRevision() {
        static std::atomic<std::uint64_t> revision{0};
        return revision.fetch_add(1,std::memory_order_relaxed)+1;
    }

    void StartInPose(const MeshData& mesh,std::span<const Mat4> palette,const Mat4& world,const ModelAsset& wearer) {
        for (std::size_t i=0;i<Particles.size();++i) {
            auto& particle=Particles[i];
            const auto position=world.TransformPoint(GarmentSkinPoint(mesh.Vertices[ParticleVertices[i]],palette));
            CheckVector(position,WorldLimit);
            particle.Position=particle.Previous=ToVector(position);
        }
        for (std::size_t i=0;i<Pins.size();++i) { PreviousPins[i]=Particles[Pins[i]].Position; }
        GarmentContactSurface body(wearer,palette,world);
        body.PrepareDenseContact();
        Publish(mesh,palette,world,&body);
    }

    void ClearShoulders(std::span<Vertex> vertices,const GarmentContactSurface& body,float scale) const {
        // A coarse triangle may cut a rounded shoulder even when
        // its corners are outside. Keep one fabric thickness after
        // strain relaxation, before testing edges and interiors.
        const float gap=1.4f*Material.Thickness*scale;
        for (std::size_t i=0;i<vertices.size();++i) {
            if (DenseNormalGroups[i]!=i || !Armholes[i].Influence) { continue; }
            auto& v=vertices[i];
            const auto p=ToPoint(v.Position);
            if (const auto hit=body.NearestPatch(p,gap)) {
                const auto delta=SubtractVector(p,hit->Surface);
                const auto length=std::sqrt(DotVector(delta,delta));
                if (length>1e-6f && DotVector(delta,hit->Normal)>0) {
                    v.Position=ToVector(AddVector(hit->Surface,ScaleVector(delta,gap/length))).Array();
                }
            }
        }
        // The seven point samples can miss a narrow ridge between
        // two corners. Test the actual shoulder triangles, limiting
        // each pass to a single thickness at each welded vertex.
        std::vector<Vec3> shifts(vertices.size());
        for (int pass=0;pass<3;++pass) {
            bool crossing=false;
            bool deep=false;
            for (const auto& [a,b,c]:ShoulderFaces) {
                const auto point=[&](auto i){return ToPoint(vertices[i].Position);};
                const auto first=point(a),second=point(b),third=point(c);
                auto shift=body.SeparateOuterFace({first,second,third},gap*.4f);
                const auto center=BlendPoint(first,second,third,{1.f/3,1.f/3,1.f/3});
                float budget=.7f*gap;
                if (const auto hit=body.Penetration(center,.045f,.00025f)) {
                    // A folded triangle can sit entirely inside the arm.
                    // Move its corners together so the correction extends
                    // the seam less than three independent projections.
                    const auto outward=SubtractVector(hit->Surface,center);
                    if (DotVector(shift,outward)<.4f*hit->Depth*hit->Depth) {
                        shift=ScaleVector(outward,1+.4f*gap/hit->Depth);
                    }
                    budget=std::clamp(.55f*hit->Depth,budget,.012f*scale);
                    deep|=hit->Depth>1.5f*gap;
                }
                const auto length=std::sqrt(DotVector(shift,shift));
                if (length<1e-6f) { continue; }
                crossing=true;
                shift=ScaleVector(shift,std::min(1.f,budget/length));
                for (const auto i:{a,b,c}) {
                    if (DotVector(shifts[i],shifts[i])<DotVector(shift,shift)) { shifts[i]=shift; }
                }
            }
            if (!crossing) { break; }
            for (std::size_t i=0;i<shifts.size();++i) {
                auto& p=vertices[i].Position;
                p=ToVector(AddVector(ToPoint(p),shifts[i])).Array();
                shifts[i]={};
            }
            if (pass==1 && !deep) { break; }
        }
    }

    void PublishRenderMesh(std::span<const Mat4> palette,const Mat4& world,std::uint64_t revision,
                           const GarmentContactSurface* body=nullptr,const detail::SkirtEnvelope* skirt=nullptr,
                           std::span<const WaistContact> waists={},double* layerTime=nullptr,
                           std::span<const GarmentContactSurface> denseLayers={},bool refine=true) {
        const auto worldOrigin=world.TransformPoint({});
        const auto worldNormal=world.NormalMatrix();
        const auto worldScale=MaxScale(world);
        std::vector<Mat4> worldPalette,normals;
        worldPalette.reserve(palette.size());
        normals.reserve(palette.size());
        for (const auto& matrix:palette) {
            worldPalette.push_back(world*matrix);
            normals.push_back(worldNormal*matrix.NormalMatrix());
        }
        constexpr std::size_t elbowSteps=16;
        std::array<std::optional<std::array<Mat4,elbowSteps+1>>,2> elbowFrames;
        if (GuidedSleeves && !palette.empty()) {
            for (std::size_t side=0;side<elbowFrames.size();++side) {
                if (ElbowFaces[side].empty()) { continue; }
                const auto& bind=SleeveJoints[side];
                try {
                    const auto upper=DecomposeTRS(palette[bind.Index]);
                    const auto lower=DecomposeTRS(palette[bind.Elbow]);
                    auto& frames=elbowFrames[side].emplace();
                    for (std::size_t i=0;i<frames.size();++i) {
                        const float t=static_cast<float>(i)/elbowSteps;
                        const Vec3 scale{std::lerp(upper.Scale.X,lower.Scale.X,t),
                                         std::lerp(upper.Scale.Y,lower.Scale.Y,t),
                                         std::lerp(upper.Scale.Z,lower.Scale.Z,t)};
                        frames[i]=Mat4::Rotation(Slerp(upper.Rotation,lower.Rotation,t))*Mat4::Scale(scale);
                    }
                } catch (const std::invalid_argument&) {
                    // A sheared joint cannot be interpolated as TRS.
                    elbowFrames[side].reset();
                }
            }
        }
        auto dense=std::make_shared<ClothSurface>();
        dense->Vertices=DenseTemplate;
        dense->Revision=revision;
        dense->Mirrored=Mirrored;
        float maxDisplacement=0;
        std::array<float,2> guideInfluence{SleeveSupport,SleeveSupport};
        std::vector<Vec3> posedSkin;
        if (GuideBody && !worldPalette.empty()) {
            const auto& vertices=GuideBody->Meshes.front().Primitives.front().Geometry.Vertices;
            posedSkin.reserve(vertices.size());
            for (const auto& vertex:vertices) { posedSkin.push_back(GarmentSkinPoint(vertex,worldPalette)); }
        }
        const auto clear=[&](Vec3 point,Vec3 normal,const BodyContact& contact) {
            const auto offset=SubtractVector(contact.Surface,point);
            const auto sameSide=TailoredUpper && contact.Depth>.008f && DotVector(offset,normal)<.4f*contact.Depth ?
                body->OutermostDistance(point,normal,.085f) : 0;
            return sameSide>0 ? AddVector(point,ScaleVector(normal,sameSide+.0045f)) :
                AddVector(contact.Surface,ScaleVector(offset,.0045f/contact.Depth));
        };
        std::vector<Vec3> heldWaist(skirt && skirt->WaistHold>0 ? SkirtWaistWeights.size() : 0);
        const auto fitSkirt=[&](std::size_t i,Vec3 point) {
            auto fitted=skirt->Project(point);
            if (!heldWaist.empty() && SkirtWaistWeights[i]>0) {
                // A tilted leg envelope can swing a pinned waistband into
                // the rib cage. Follow the measured waist, tapering the hold
                // into the skirt panels that still need room around the legs.
                fitted=AddVector(fitted,ScaleVector(SubtractVector(heldWaist[i],fitted),skirt->WaistHold*SkirtWaistWeights[i]));
            }
            return fitted;
        };
        const auto fitVertex=[&](std::size_t i) {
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
            if (binding.SkinFollow>0 && !worldPalette.empty()) {
                const auto fitted=GarmentSkinPoint(DenseTemplate[i],worldPalette);
                p=AddVector(p,ScaleVector(SubtractVector(fitted,p),binding.SkinFollow));
            }
            if (GuidedSleeves && !worldPalette.empty()) {
                // Linear skinning shortens the radius in a bent elbow.
                // Interpolate the two rotations around the joint and restore
                // the panel's radius before looking for a skin contact.
                const auto& sleeve=SleeveJoints[v.Position[0]<0];
                const auto arm=SubtractVector(sleeve.Forearm,sleeve.Shoulder);
                const auto pos=ToPoint(v.Position);
                const auto t=DotVector(SubtractVector(pos,sleeve.Shoulder),arm)/std::max(DotVector(arm,arm),1e-8f);
                if (t>.45f && t<1.55f) {
                    const auto& upper=worldPalette[sleeve.Index];
                    const auto& lower=worldPalette[sleeve.Elbow];
                    const auto elbow=upper.TransformPoint(sleeve.Forearm);
                    const float blend=std::clamp((t-.65f)/.7f,0.f,1.f);
                    const auto amount=std::clamp((.55f-std::abs(t-1))/.25f,0.f,1.f);
                    if (const auto& frames=elbowFrames[v.Position[0]<0]; frames) {
                        // Interpolate rotations before transforming the
                        // cross-section. Blending transformed rays can flip
                        // the panel inward when the two shaft directions meet.
                        const auto key=blend*elbowSteps;
                        const auto segment=std::min(static_cast<std::size_t>(key),elbowSteps-1);
                        const auto offset=SubtractVector(pos,sleeve.Forearm);
                        const auto start=(*frames)[segment].TransformPoint(offset);
                        const auto end=(*frames)[segment+1].TransformPoint(offset);
                        const auto relative=AddVector(start,ScaleVector(SubtractVector(end,start),key-static_cast<float>(segment)));
                        const auto guide=AddVector(elbow,SubtractVector(world.TransformPoint(relative),worldOrigin));
                        p=AddVector(p,ScaleVector(SubtractVector(guide,p),amount*.88f));
                    } else {
                        const auto upperRay=SubtractVector(upper.TransformPoint(pos),elbow);
                        const auto lowerRay=SubtractVector(lower.TransformPoint(pos),elbow);
                        const auto ray=AddVector(ScaleVector(upperRay,1-blend),ScaleVector(lowerRay,blend));
                        const auto size=std::sqrt(DotVector(ray,ray));
                        if (size>1e-5f) {
                            const auto radius=std::sqrt(std::lerp(DotVector(upperRay,upperRay),DotVector(lowerRay,lowerRay),blend));
                            const auto guide=AddVector(elbow,ScaleVector(ray,radius/size));
                            p=AddVector(p,ScaleVector(SubtractVector(guide,p),amount*.85f));
                        }
                    }
                }
            }
            const auto length=std::sqrt(DotVector(normal,normal));
            if (const auto pressure=guideInfluence[v.Position[0]<0]; pressure>0 && !posedSkin.empty() && Armholes[i].Influence>0) {
                const auto& bind=Armholes[i];
                const auto first=posedSkin[bind.Corners[0]],second=posedSkin[bind.Corners[1]],third=posedSkin[bind.Corners[2]];
                const auto base=BlendPoint(first,second,third,bind.Weights);
                const auto n=(ToVector(second)-ToVector(first)).Cross(ToVector(third)-ToVector(first));
                const auto size=n.Length();
                if (size>1e-9f) {
                    const double gap=(Mirrored ? -1.0 : 1.0)*bind.Clearance*worldScale;
                    const auto guide=AddVector(base,ToPoint((n*(gap/size)).Array()));
                    const auto offset=SubtractVector(guide,p);
                    const float distance=std::sqrt(DotVector(offset,offset))/worldScale;
                    // The arm can drag a torso panel around its far side.
                    // Stabilize that panel when its rest attachment is far
                    // away, while leaving ordinary sleeve folds mobile.
                    const float separation=std::clamp((distance-.014f)/.044f,0.f,1.f);
                    const float torso=std::clamp((bind.TorsoWeight-.65f)/.32f,0.f,1.f);
                    const float strength=std::lerp(pressure,.98f,torso*separation);
                    p=AddVector(p,ScaleVector(offset,strength*bind.Influence*.94f));
                }
            }
            if (!AbdomenGuides.empty() && !posedSkin.empty() && AbdomenGuides[i].Influence>0) {
                const auto& bind=AbdomenGuides[i];
                const auto [first,second,third]=bind.Corners;
                const auto base=BlendPoint(posedSkin[first],posedSkin[second],posedSkin[third],bind.Weights);
                const auto edge=ToVector(posedSkin[second])-ToVector(posedSkin[first]);
                auto outward=edge.Cross(ToVector(posedSkin[third])-ToVector(posedSkin[first]));
                const auto area=outward.Length();
                if (area>1e-9) {
                    outward=outward*((Mirrored ? -1.0 : 1.0)/area);
                    const auto excess=(ToVector(p)-ToVector(base)).Dot(outward)-bind.Clearance*worldScale;
                    if (excess>0) {
                        p=ToPoint((ToVector(p)-outward*(std::min(excess,.070*worldScale)*bind.Influence)).Array());
                    }
                }
            }
            if (skirt) {
                if (!heldWaist.empty() && SkirtWaistWeights[i]>0) {
                    heldWaist[i]=GarmentSkinPoint(DenseTemplate[i],worldPalette);
                }
                p=fitSkirt(i,p);
            }
            if (const auto contact=body && (!skirt || LongGarment) ? body->Penetration(p,.16f,.00025f) : std::nullopt) {
                auto outward=length>1e-10f ? ScaleVector(normal,1/length) : Vec3{};
                if (TailoredUpper && !worldPalette.empty()) {
                    const auto rest=ToPoint(DenseTemplate[i].Position);
                    const auto& sleeve=SleeveJoints[rest.X<0];
                    const auto arm=SubtractVector(sleeve.Forearm,sleeve.Shoulder);
                    const auto delta=SubtractVector(rest,sleeve.Shoulder);
                    const auto t=DotVector(delta,arm)/std::max(DotVector(arm,arm),1e-8f);
                    float armWeight=0;
                    for (std::size_t j=0;j<v.Joints.size();++j) {
                        if (v.Joints[j]==sleeve.Index || v.Joints[j]==sleeve.Elbow) { armWeight+=v.Weights[j]; }
                    }
                    if (armWeight>.5f && t>-.16f && t<1.55f && std::abs(delta.Y)<.16f) {
                        const auto toward=SubtractVector(delta,ScaleVector(arm,t));
                        const auto rotate=[&](std::size_t joint) {
                            const auto& frame=worldPalette[joint];
                            return SubtractVector(frame.TransformPoint(toward),frame.TransformPoint({}));
                        };
                        // Preserve the sleeve's side when the arm doubles back
                        // at the elbow. A nearest point alone is ambiguous.
                        const float bend=std::clamp((t-.68f)/.64f,0.f,1.f);
                        const auto ray=AddVector(ScaleVector(rotate(sleeve.Index),1-bend),ScaleVector(rotate(sleeve.Elbow),bend));
                        const auto radius=std::sqrt(DotVector(ray,ray));
                        if (radius>.011f) { outward=ScaleVector(ray,1/radius); }
                    }
                }
                p=clear(p,outward,*contact);
            }
            v.Position={p.X,p.Y,p.Z};
            if (length>1e-10f) { v.Normal={normal.X/length,normal.Y/length,normal.Z/length}; }
        };
        const auto solve=[&] {
            constexpr std::size_t blockSize=512;
            RunJobs((dense->Vertices.size()+blockSize-1)/blockSize,[&](std::size_t batch) {
                const auto end=std::min(dense->Vertices.size(),(batch+1)*blockSize);
                for (auto i=batch*blockSize;i<end;++i) { fitVertex(i); }
            });
            StrainEdges.clear();
            if (skirt || (body && (refine || TailoredUpper))) {
                // Adjacent details can bind to different proxy panels and project
                // onto opposite sides of a limb. Spread excessive strain over the
                // welded edges before the final body and layer contact tests.
                const double scale=worldScale;
                // Projecting a skirt around both knees can move a neighbour back
                // across a corrected edge. Continue while severe strain remains.
                const int passes=!refine && !skirt ? 3 : skirt || TailoredUpper ? 8 : 4;
                for (int pass=0;pass<passes;++pass) {
                    bool changed=false;
                    bool severe=false;
                    for (auto& [a,b,rest,moveA,sleeve,limit]:RenderEdges) {
                        const bool trim=RenderProxy->Attachments[a].SkinFollow>0 || RenderProxy->Attachments[b].SkinFollow>0;
                        if (!refine && !skirt && !sleeve && !trim) { continue; }
                        const auto edge=ToVector(ToPoint(dense->Vertices[b].Position))-ToVector(ToPoint(dense->Vertices[a].Position));
                        if (!pass) {
                            const auto length=TransformNormal(world,ToVector(rest).Array()).Length();
                            limit=skirt ? 1.28*length : trim ? 1.19*length+.002*scale :
                                sleeve ? 1.3*length+.002*scale : 2*length+.015*scale;
                            if (refine && (TailoredUpper || (skirt && CloseFit))) {
                                StrainEdges.push_back({a,b,moveA,1.45*length+.003*scale});
                            } else if (refine && skirt && skirt->WaistHold>0) {
                                // A seated pleat can stretch again during final
                                // contact resolution, especially on short edges.
                                StrainEdges.push_back({a,b,moveA,1.7*length+.0005*scale});
                            }
                        }
                        const auto squared=edge.Dot(edge);
                        if (squared<=limit*limit || squared<1e-14) { continue; }
                        severe|=squared>2.25*limit*limit;
                        const auto correction=ToPoint((edge*(1-limit/std::sqrt(squared))).Array());
                        const auto pa=AddVector(ToPoint(dense->Vertices[a].Position),ScaleVector(correction,moveA));
                        const auto pb=SubtractVector(ToPoint(dense->Vertices[b].Position),ScaleVector(correction,1-moveA));
                        dense->Vertices[a].Position=ToVector(skirt ? fitSkirt(a,pa) : pa).Array();
                        dense->Vertices[b].Position=ToVector(skirt ? fitSkirt(b,pb) : pb).Array();
                        changed=true;
                    }
                    if (!changed || (pass>=3 && !severe)) { break; }
                }
                if (!ArmholeEdges.empty() && !posedSkin.empty()) {
                    // Smooth displacement over connected seam edges. Skin
                    // contact below can still separate the two sides of a fold.
                    std::vector<Vec3> correction(dense->Vertices.size());
                    std::vector<unsigned> neighbours(dense->Vertices.size());
                    const auto point=[&](auto i){return ToPoint(dense->Vertices[i].Position);};
                    const auto anchor=[&](auto i) {
                        const auto& bind=Armholes[i];
                        const auto& [a,b,c]=bind.Corners;
                        return BlendPoint(posedSkin[a],posedSkin[b],posedSkin[c],bind.Weights);
                    };
                    for (const auto& [a,b]:ArmholeEdges) {
                        if (Armholes[a].Corners!=Armholes[b].Corners) { continue; }
                        const auto change=SubtractVector(SubtractVector(point(a),anchor(a)),SubtractVector(point(b),anchor(b)));
                        correction[a]=SubtractVector(correction[a],change);
                        correction[b]=AddVector(correction[b],change);
                        ++neighbours[a];
                        ++neighbours[b];
                    }
                    for (std::size_t i=0;i<neighbours.size();++i) {
                        if (!neighbours[i]) { continue; }
                        const auto delta=ScaleVector(correction[i],SleeveSupport*Armholes[i].Influence*.55f/neighbours[i]);
                        const auto length=std::sqrt(DotVector(delta,delta));
                        const auto move=ScaleVector(delta,std::min(1.f,.0015f*worldScale/std::max(1e-8f,length)));
                        dense->Vertices[i].Position=ToVector(AddVector(point(i),move)).Array();
                    }
                }
                if (!ShoulderFaces.empty() && body) {
                    ClearShoulders(dense->Vertices,*body,static_cast<float>(scale));
                }
                if (body) { ClearElbows(dense->Vertices,*body,worldPalette,static_cast<float>(scale)); }
                for (std::size_t i=0;i<dense->Vertices.size();++i) {
                    dense->Vertices[i].Position=dense->Vertices[DenseNormalGroups[i]].Position;
                }
            }
            for (const auto& waist:waists) {
                const ContactTimer measure(layerTime);
                RunJobs((dense->Vertices.size()+blockSize-1)/blockSize,[&](std::size_t batch) {
                    const auto end=std::min(dense->Vertices.size(),(batch+1)*blockSize);
                    for (auto i=batch*blockSize;i<end;++i) {
                        auto& v=dense->Vertices[i];
                        const auto hem=HemWeights.empty() ? 0 : HemWeights[i];
                        const auto p=ToPoint(v.Position);
                        const auto guide=hem>0 && waist.Settling() ? GarmentSkinPoint(DenseTemplate[i],worldPalette) : p;
                        v.Position=ToVector(waist.Project(p,hem,guide)).Array();
                    }
                });
            }
            for (const auto& [id,shoes]:Shoes) {
                for (auto& vertex:dense->Vertices) {
                    const auto p=ProjectOutsideShoes(ToPoint(vertex.Position),.006f,shoes.Feet,body);
                    vertex.Position={p.X,p.Y,p.Z};
                }
            }
            // Check the published geometry after every fitting guide has run.
            const auto* renderBody=refine ? body : nullptr;
            if (renderBody || !denseLayers.empty() || !Environment.Boxes.empty()) {
                std::span<const Vertex> previous;
                if (DenseSurface) { previous = DenseSurface->Vertices; }
                ResolveClothMeshContacts(dense->Vertices,previous,DenseTriangles,DenseNormalGroups,
                                         DenseIncidentFaces,Environment.Boxes,Material.Thickness,renderBody,
                                         denseLayers,StrainEdges,waists,refine ? Shoes.size() : 0);
            }
            // UV and material seams may have duplicate render vertices. All
            // geometric corrections must end with a shared seam position.
            for (std::size_t i=0;i<dense->Vertices.size();++i) {
                dense->Vertices[i].Position=dense->Vertices[DenseNormalGroups[i]].Position;
            }
        };
        solve();
        if (GuideBody && !palette.empty() && body && refine) {
            // A sleeve trapped between two skin surfaces may have several
            // valid projections. Only retry a severely stretched armhole,
            // keeping the least distorted contact-corrected result.
            const auto excess=[&] {
                std::array<double,2> peak{};
                for (const auto& [a,b,moveA,limit]:StrainEdges) {
                    if (!Armholes[a].Influence && !Armholes[b].Influence) { continue; }
                    const auto delta=ToVector(ToPoint(dense->Vertices[a].Position))-ToVector(ToPoint(dense->Vertices[b].Position));
                    auto& worst=peak[DenseTemplate[a].Position[0]<0];
                    if (delta.Dot(delta)>(limit+worst)*(limit+worst)) { worst=delta.Length()-limit; }
                }
                return peak;
            };
            auto best=excess();
            const auto& bounds=GuideBody->ModelBounds;
            const auto threshold=.014*(bounds.Max.Y-bounds.Min.Y)*worldScale;
            for (const float pressure:{1.f,.5f,.75f,0.f}) {
                if (std::max(best[0],best[1])<=threshold) { break; }
                auto saved=std::move(dense->Vertices);
                dense->Vertices=DenseTemplate;
                for (unsigned side=0;side<2;++side) {
                    guideInfluence[side]=best[side]>threshold ? pressure : SleeveSupport;
                }
                solve();
                const auto candidate=excess();
                if (std::max(candidate[0],candidate[1])<std::max(best[0],best[1])) { best=candidate; }
                else { dense->Vertices=std::move(saved); }
            }
        }
        if (!waists.empty()) {
            const ContactTimer measure(layerTime);
            FitHemToLayers(dense->Vertices,body,denseLayers,waists,static_cast<float>(worldScale));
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
                 const GarmentContactSurface* body=nullptr,const detail::SkirtEnvelope* skirt=nullptr,
                 std::span<const WaistContact> waists={},double* layerTime=nullptr,
                 std::span<const GarmentContactSurface> denseLayers={},bool refine=true) {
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
                    CollideBoxes(p,Environment.Boxes,Material.Thickness);
                }
            }
        }
        if ((RenderProxy || waists.empty()) && Surface && std::equal(VertexParticles.begin(), VertexParticles.end(), Surface->Vertices.begin(),
                [&](std::uint32_t index, const Vertex& vertex) { return Particles[index].Position.Array() == vertex.Position; })) {
            if (RenderProxy) { PublishRenderMesh(palette,world,NextRevision(),body,skirt,waists,layerTime,denseLayers,refine); }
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
        if (RenderProxy) { PublishRenderMesh(palette,world,Surface->Revision,body,skirt,waists,layerTime,denseLayers,refine); }
    }

    void Step(std::span<const Vector> targets, std::span<const Vector> guide,std::span<const Vector> guideNormals,
              std::span<const double> stretchTargets, std::span<const BendAngle> bendTargets, const ClothEnvironment& environment,
              double tether, double progress,const GarmentContactSurface* fixedBody) {
        const auto wind = ToVector(Environment.WindVelocity);
        const auto gravity = ToVector(Environment.Gravity);
        const double attenuation = std::exp(-Material.Damping*StepSeconds);
        for (auto& particle : Particles) {
            particle.Force = {};
            particle.Previous = particle.Position;
            particle.ContactNormal = {};
            particle.ContactVelocity = {};
            particle.Support.reset();
            if (fixedBody && particle.InverseMass!=0) {
                constexpr float band=.025f;
                if (const auto contact=fixedBody->ContactWithOuterLayer(ToPoint(particle.Position.Array()),band)) {
                    const auto normal=ToVector(contact->Normal);
                    const auto support=ToVector(contact->Surface)-normal*(band-Material.Thickness);
                    particle.Support.emplace(support,normal);
                }
            }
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
        const bool hasColliders = environment.GroundHeight || !environment.Capsules.empty() || !environment.Boxes.empty();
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
                if (particle.Support) {
                    auto& support=*particle.Support;
                    const auto& normal=support.Normal;
                    const auto offset=particle.Position-support.Point;
                    const auto height=offset.Dot(normal);
                    const auto tangent=offset-normal*height;
                    if (height<0 && tangent.Dot(tangent)<.0016) {
                        particle.Position=particle.Position-normal*height;
                        support.Correction-=height;
                        particle.ContactNormal=normal;
                        particle.ContactVelocity={};
                    }
                }
            }
        }
    }

    template<class Contact>
    void ForEachContactParticle(const Contact& contact) {
        constexpr std::size_t batchSize=384;
        RunJobs((Particles.size()+batchSize-1)/batchSize,[&](std::size_t batch) {
            const auto end=std::min((batch+1)*batchSize,Particles.size());
            for (auto i=batch*batchSize;i<end;++i) {
                auto& particle=Particles[i];
                if (particle.InverseMass!=0) { contact(particle,i); }
            }
        });
    }

    void SolvePriorLayers(std::span<const ClothLayer> layers,unsigned remaining) {
        if (layers.empty()) { return; }
        ForEachContactParticle([&](Particle& particle,std::size_t) {
            for (const auto& layer : layers) {
                if (remaining <= layer.SharedSteps) { continue; }
                const auto p = ToPoint(particle.Position.Array());
                if (const auto contact = layer.Surface->ContactWithOuterLayer(p,layer.Thickness)) {
                    particle.Position = ToVector(contact->Surface);
                    particle.ContactNormal = ToVector(contact->Normal);
                }
            }
        });
    }

    void PrepareTrouserContacts(const MeshData& mesh,float waist,float height) {
        // Coarse triangles can cross a bent leg between clear vertices. Authored
        // garments have a second contact pass on the dense mesh. Generated
        // patterns need the extra edge samples over the seat and knees as well.
        const float minimumLength = .011f*height;
        for (const auto& edge : Edges) {
            const auto a = ToVector(ToPoint(mesh.Vertices[ParticleVertices[edge.A]].Position));
            const auto b = ToVector(ToPoint(mesh.Vertices[ParticleVertices[edge.B]].Position));
            const auto middle = (a+b)*.5;
            const auto delta = a-b;
            if (Jeans && !RenderProxy && middle.Y<waist-.39f*height) {
                CuffEdges.emplace_back(edge.A,edge.B);
            }
            const bool innerThigh=std::abs(middle.X)<=.046f*height && middle.Y>=waist-.21f*height;
            if ((innerThigh || (!RenderProxy && middle.Y>=waist-.39f*height)) &&
                delta.Dot(delta) >= minimumLength*minimumLength) {
                BodyContactEdges.emplace_back(edge.A,edge.B);
            }
        }
    }

    void ProjectBodyVertex(Particle& particle,const GarmentContactSurface& body,Vector outward={}) const {
        if (particle.InverseMass == 0) { return; }
        const auto point = ToPoint(particle.Position.Array());
        if (const auto contact = body.Penetration(point,.10f,.0005f)) {
            const auto normal = (ToVector(contact->Surface)-ToVector(point))*(1/contact->Depth);
            particle.Position = ToVector(contact->Surface)+normal*Material.Thickness;
            particle.ContactNormal = normal;
            particle.ContactVelocity = {};
            if (outward.Dot(outward)>0) {
                const auto delta=JointExit(body,particle.Position,outward);
                if (delta.Dot(delta)>0) {
                    particle.Position+=delta;
                    particle.ContactNormal=outward;
                }
            }
        }
    }

    void SolveShoes(const GarmentContactSurface* body) {
        for (const auto& [id,shoes]:Shoes) {
            for (auto& p:Particles) {
                if (p.InverseMass==0) { continue; }
                const auto point=ToPoint(p.Position.Array());
                const auto next=ProjectOutsideShoes(point,Material.Thickness+.003f,shoes.Feet,body);
                if (next.X==point.X && next.Y==point.Y && next.Z==point.Z) { continue; }
                const auto delta=ToVector(next)-ToVector(point);
                p.Position+=delta;
                p.ContactNormal=delta*(1/std::max(delta.Length(),MinLength));
                p.ContactVelocity={};
            }
            // A coarse cuff edge can cross the shoe between clear particles.
            for (const auto& [i,j]:CuffEdges) {
                auto& a=Particles[i];
                auto& b=Particles[j];
                if (!a.InverseMass || !b.InverseMass) { continue; }
                const auto mid=ToPoint(((a.Position+b.Position)*.5).Array());
                const auto next=ProjectOutsideShoes(mid,Material.Thickness,shoes.Feet,body);
                if (mid.X==next.X && mid.Y==next.Y && mid.Z==next.Z) { continue; }
                const auto delta=ToVector(next)-ToVector(mid);
                a.Position+=delta;
                b.Position+=delta;
                a.ContactNormal=b.ContactNormal=delta*(1/std::max(delta.Length(),MinLength));
                a.ContactVelocity=b.ContactVelocity={};
                if (body) { ProjectBodyVertex(a,*body); ProjectBodyVertex(b,*body); }
            }
        }
    }

    // At a bent hip or knee the nearest skin surface can be covered by
    // the other side of the joint. Look for a local exit along the posed
    // panel normal instead of alternating between the two surfaces.
    Vector JointExit(const GarmentContactSurface& body,Vector position,Vector normal) const {
        const auto point=ToPoint(position.Array());
        if (!body.ContainsPoint(point)) { return {}; }
        const auto distance=body.OutermostDistance(point,ToPoint(normal.Array()),.035f,true);
        if (distance<=0) { return {}; }
        const auto delta=normal*(distance+Material.Thickness);
        return body.ContainsPoint(ToPoint((position+delta).Array())) ? Vector{} : delta;
    }

    void SolveBody(const GarmentContactSurface& body,const detail::SkirtEnvelope* skirt,bool nearSupport,
                   std::span<const Vector> guideNormals) {
        CorrectedBodyEdges.reset();
        const bool checkJoints=Jeans && !guideNormals.empty() && !nearSupport;
        if (skirt) {
            // A skirt encloses both legs. Keep each panel outside the whole wearer
            // along its radial direction, including when a knee has passed the panel.
            ForEachContactParticle([&](Particle& particle,std::size_t) {
                const auto target=ToVector(skirt->Project(ToPoint(particle.Position.Array())));
                const auto offset=target-particle.Position;
                const auto length=offset.Length();
                if (length<=MinLength) { return; }
                particle.Position=target;
                particle.ContactNormal=offset*(1/length);
                particle.ContactVelocity={};
            });
            if (!LongGarment) { return; }
        }
        ForEachContactParticle([&](Particle& particle,std::size_t i) {
            if (RenderProxy && nearSupport) {
                if (const auto entry=body.FirstEntry(ToPoint(particle.Previous.Array()),ToPoint(particle.Position.Array()))) {
                    const auto normal=ToVector(entry->Normal);
                    const auto offset=particle.Position-ToVector(entry->Position);
                    const auto depth=Material.Thickness-offset.Dot(normal);
                    particle.Position+=normal*depth;
                    particle.ContactNormal=normal;
                    particle.ContactVelocity={};
                }
            }
            ProjectBodyVertex(particle,body,checkJoints ? guideNormals[i] : Vector{});
        });
        // Swept contacts keep the proxy on the body's side of a nearby rigid support.
        // Applying a second proxy edge correction can drive a supported fold into it.
        if (RenderProxy && nearSupport) { return; }
        const bool visiblePanels=checkJoints && !RenderProxy;
        const auto projectEdge=[&](std::uint32_t i,std::uint32_t j) {
            auto& a = Particles[i];
            auto& b = Particles[j];
            const auto inverseMass = a.InverseMass+b.InverseMass;
            if (inverseMass == 0) { return; }
            const auto midpoint = (a.Position+b.Position)*.5;
            const float tolerance=visiblePanels ? .0005f : .001f;
            if (const auto contact = body.Penetration(ToPoint(midpoint.Array()),.055f,tolerance)) {
                if (!CorrectedBodyEdges) {
                    const auto p = ToPoint(midpoint.Array());
                    CorrectedBodyEdges = Bounds{p,p};
                }
                const auto normal = (ToVector(contact->Surface)-midpoint)*(1/contact->Depth);
                const auto correction = normal*(2*std::min<double>(contact->Depth+Material.Thickness,.012)/inverseMass);
                const auto move = [&](Particle& particle,std::size_t index) {
                    Include(*CorrectedBodyEdges,ToPoint(particle.Position.Array()));
                    if (particle.InverseMass == 0) { return; }
                    particle.Position += correction*particle.InverseMass;
                    particle.ContactNormal = normal;
                    ProjectBodyVertex(particle,body,checkJoints ? guideNormals[index] : Vector{});
                    Include(*CorrectedBodyEdges,ToPoint(particle.Position.Array()));
                };
                move(a,i);
                move(b,j);
                if (visiblePanels && a.InverseMass && b.InverseMass) {
                    const auto outward=guideNormals[i]+guideNormals[j];
                    const auto length=outward.Length();
                    if (length<MinLength) { return; }
                    const auto delta=JointExit(body,(a.Position+b.Position)*.5,outward*(1/length));
                    if (delta.Dot(delta)==0) { return; }
                    a.Position+=delta;
                    b.Position+=delta;
                    a.ContactNormal=b.ContactNormal=outward*(1/length);
                    a.ContactVelocity=b.ContactVelocity={};
                    ProjectBodyVertex(a,body,guideNormals[i]);
                    ProjectBodyVertex(b,body,guideNormals[j]);
                    Include(*CorrectedBodyEdges,ToPoint(a.Position.Array()));
                    Include(*CorrectedBodyEdges,ToPoint(b.Position.Array()));
                }
            }
        };
        for (const auto& [i,j]:BodyContactEdges) { projectEdge(i,j); }
        if (visiblePanels && CorrectedBodyEdges) {
            // Revisit only edges that may have moved during the first pass.
            const auto bounds=Expand(*CorrectedBodyEdges,Material.Thickness);
            for (const auto& [i,j]:BodyContactEdges) {
                if (Contains(bounds,Particles[i].Position) || Contains(bounds,Particles[j].Position)) { projectEdge(i,j); }
            }
        }
    }

    void RelaxFixedContact(const GarmentContactSurface& body,std::span<const double> stretchTargets) {
        const auto energy=[&](double fraction) {
            const auto at=[&](const Particle& p) { return p.Previous+(p.Position-p.Previous)*fraction; };
            double result=0;
            const auto gravity=ToVector(Environment.Gravity);
            constexpr double contactStiffness=100000.;
            for (const auto& p:Particles) {
                if (p.InverseMass==0) { continue; }
                auto point=at(p);
                result-=gravity.Dot(point)/p.InverseMass;
                if (const auto contact=body.Penetration(ToPoint(point.Array()),.15f,.0005f)) {
                    result+=contactStiffness*contact->Depth*contact->Depth;
                }
                for (const auto& box:Environment.Boxes) {
                    auto projected=point;
                    if (ProjectBox(projected,box,0)) {
                        const auto offset=projected-point;
                        result+=contactStiffness*offset.Dot(offset);
                    }
                }
            }
            const double stiffness=.5/std::max<double>(Material.StretchCompliance,1e-7);
            for (std::size_t i=0;i<Edges.size();++i) {
                const auto& edge=Edges[i];
                const auto length=(at(Particles[edge.A])-at(Particles[edge.B])).Length();
                const auto extension=length-stretchTargets[i];
                result+=stiffness*extension*extension;
            }
            return result;
        };
        // The stationary contact solve dissipates energy. Backtrack when a
        // competing projection would make the fabric stretch or penetrate more.
        const auto start=energy(0);
        double fraction=1;
        for (;fraction>.0625;fraction*=.5) {
            if (energy(fraction)<start) { break; }
        }
        if (fraction==1) { return; }
        if (fraction<=.0625) { fraction=0; }
        for (auto& p:Particles) {
            if (p.InverseMass!=0) { p.Position=p.Previous+(p.Position-p.Previous)*fraction; }
        }
    }

    void ApplyFixedSupport(Particle& particle, const GarmentContactSurface& body) const {
        // Relax competing constraints before measuring the substep displacement.
        particle.Position=particle.Previous+(particle.Position-particle.Previous)*.35;
        if (particle.Support && particle.Support->Correction>0) {
            const auto& support=*particle.Support;
            const auto displacement=particle.Position-particle.Previous;
            const auto tangent=displacement-support.Normal*displacement.Dot(support.Normal);
            const auto distance=tangent.Length();
            if (distance>MinLength) {
                const auto friction=std::min(distance,Material.Friction*support.Correction);
                particle.Position=particle.Position-tangent*(friction/distance);
            }
        }

        CollideBoxes(particle,Environment.Boxes,Material.Thickness);
        const auto penetrates=[&](Vector position) {
            return body.Penetration(ToPoint(position.Array()),.16f,.0005f).has_value();
        };
        if (!penetrates(particle.Position)) { return; }
        if (penetrates(particle.Previous)) {
            ProjectBodyVertex(particle,body);
            CollideBoxes(particle,Environment.Boxes,Material.Thickness);
            return;
        }

        // Stay on the starting side if relaxation cuts across a curved surface.
        const auto move=particle.Position-particle.Previous;
        double low=0,high=1;
        for (int cut=0;cut<6;++cut) {
            const auto fraction=(low+high)*.5;
            if (penetrates(particle.Previous+move*fraction)) { high=fraction; }
            else { low=fraction; }
        }
        particle.Position=particle.Previous+move*low;
    }

    void FinishStep(std::span<const Bounds> boxes, const GarmentContactSurface* fixedBody,
                    std::span<const double> stretchTargets) {
        if (!boxes.empty()) {
            for (auto& particle : Particles) {
                if (particle.InverseMass!=0) { CollideBoxes(particle,boxes,Material.Thickness); }
            }
        }
        if (fixedBody) {
            for (auto& particle : Particles) {
                if (particle.InverseMass!=0) { ApplyFixedSupport(particle,*fixedBody); }
            }
            RelaxFixedContact(*fixedBody,stretchTargets);
        }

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
            particle.Velocity = LimitSpeed(fixedBody ? velocity*.65 : velocity);
        }
        const auto peakSpeed = static_cast<float>(std::sqrt(peakDisplacementSquared)/StepSeconds);
        Motion.PeakSpeed = std::max(Motion.PeakSpeed,peakSpeed);
        Motion.SlowSeconds = peakSpeed <= ClothSettlingSpeed ? Motion.SlowSeconds+StepSeconds : 0;
    }

    unsigned DueSteps(double seconds) const {
        return static_cast<unsigned>((Remainder+seconds+1e-12)/StepSeconds);
    }

    const GarmentContactSurface* PrepareFixedSupport(const GarmentContactSurface* body, ClothEnvironment& environment,
                                                   std::span<const Vector> guide, std::span<const Vector> targets) {
        if (!body || environment.Boxes.empty() || guide.empty()) { return nullptr; }
        const auto same=[](Vector a,Vector b) { return a.X==b.X && a.Y==b.Y && a.Z==b.Z; };
        const bool fixed=std::ranges::equal(PreviousGuide,guide,same) &&
            std::ranges::equal(PreviousPins,targets,same) && ToVector(environment.WindVelocity).Length()<1e-6;
        PreviousGuide.assign(guide.begin(),guide.end());
        if (!fixed) { return nullptr; }

        // A fixed body uses its surface as support. Keep any explicit capsule colliders.
        environment.Capsules.resize(Environment.Capsules.size());
        return body;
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
        double distance = 0, inverseMass = 0, maxResponse = 0;
        for (std::size_t n = 0; n < particles.size(); ++n) {
            distance += particles[n]->Position.Dot(normal)*weights[n];
            inverseMass += particles[n]->InverseMass*weights[n]*weights[n];
            maxResponse=std::max(maxResponse,particles[n]->InverseMass*std::abs(weights[n]));
        }
        if (distance >= gap || inverseMass == 0) { return; }
        // Near a pinned seam the only free corner can have arbitrarily
        // small barycentric weight. Bound the actual corner displacement,
        // preserving the relative mass response of both layers.
        const auto correction = std::min((gap-distance)/inverseMass,.012/maxResponse);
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
                double support=0,abdomen=0,limb=0;
                for (unsigned j=0;j<4;++j) {
                    if (v.Weights[j]<=0) { continue; }
                    const auto joint=skin.Joints[v.Joints[j]];
                    if (joint==chest) { support+=v.Weights[j]; }
                    else if (joint==belly) { abdomen+=v.Weights[j]; }
                    else if (joint!=pelvis) { limb+=v.Weights[j]; }
                }
                particle.DrapeWeight*=std::lerp(1.,slack,support*std::max(0.,1-5*limb));
                const auto& fit=garment->Spec.Fit;
                const auto style=garment->Spec.Style;
                if (fit.FollowBody && (style==GarmentStyle::FittedTee || style==GarmentStyle::CrewNeckTee ||
                                       style==GarmentStyle::DressShirt)) {
                    const auto width=fit.WidthPercent*.01f*(1+.075f*fit.Size);
                    const auto strength=std::clamp((1.17f-width)/.17f,0.f,1.f);
                    particle.DrapeWeight*=1-(style==GarmentStyle::FittedTee ? .72 : .55)*
                        strength*abdomen*std::max(0.,1-4*limb);
                }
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
        if (pose) { cloth->StartInPose(mesh,detail::GarmentSkinPalette(*garment->Body,*pose),transform,*garment->Body); }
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
    target.refineClothRenderMesh_ = refineClothRenderMesh_;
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
    if (environment.Capsules.size() > MaxClothCapsules || environment.Boxes.size() > MaxClothBoxes ||
        (environment.GroundHeight && !InRange(*environment.GroundHeight, -WorldLimit, WorldLimit))) {
        throw std::invalid_argument("Invalid cloth ground height or collider count.");
    }
    for (const auto& capsule : environment.Capsules) {
        CheckVector(capsule.Start, WorldLimit);
        CheckVector(capsule.End, WorldLimit);
        if (!InRange(capsule.Radius, 1e-8f, WorldLimit)) {
            throw std::invalid_argument("Cloth capsules require a positive finite radius.");
        }
    }
    for (const auto& box : environment.Boxes) {
        CheckVector(box.Min, WorldLimit);
        CheckVector(box.Max, WorldLimit);
        if (box.Min.X >= box.Max.X || box.Min.Y >= box.Max.Y || box.Min.Z >= box.Max.Z) {
            throw std::invalid_argument("Cloth boxes require positive extents.");
        }
    }
    cloth.Environment = std::move(environment);
    cloth.PreviousGuide.clear();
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

void Scene::ResetOutfitCloth(ObjectId wearer) {
    const auto& model=GetObject(wearer).Model;
    if (!model || !CanFitGarments(*model)) { throw std::invalid_argument("Select a compatible garment wearer."); }
    for (const auto id:order_) {
        if (cloths_.contains(id) && GarmentWearer(GetObject(id))==wearer) { ResetCloth(id); }
    }
    // Publish the render proxies in the new pose without advancing the clock.
    UpdateClothImpl(0,nullptr,wearer);
}

void Scene::UpdateOutfitCloth(ObjectId wearer,double deltaSeconds) {
    const auto& model=GetObject(wearer).Model;
    if (!model || !CanFitGarments(*model)) { throw std::invalid_argument("Select a compatible garment wearer."); }
    if (deltaSeconds!=0) { UpdateClothImpl(deltaSeconds,nullptr,wearer); }
}

void Scene::UpdateCloth(double deltaSeconds) {
    UpdateClothImpl(deltaSeconds,nullptr);
}

void Scene::UpdateCloth(double deltaSeconds, ClothUpdateTiming& timing) {
    UpdateClothImpl(deltaSeconds,&timing);
}

void Scene::UpdateClothWithArmIK(double seconds,ObjectId wearer,
                                 const std::function<std::vector<TwoBoneIKTarget>(const Scene&)>& contacts) {
    if (!std::isfinite(seconds) || seconds<0) {
        throw std::invalid_argument("Cloth delta must be finite and nonnegative.");
    }
    const auto& object=GetObject(wearer);
    auto& player=GetAnimation(wearer);
    if (!contacts || object.LeaderPose || player.GetFullBodyIK()) {
        throw std::invalid_argument("Cloth arm IK needs a callback and an independent wearer with full-body IK disabled.");
    }
    if (seconds==0) { return; }
    const auto& skeleton=object.Model->Skeleton;
    const std::array chains{
        std::array{FindSkeletonJoint(skeleton,"UpperArm.L"),FindSkeletonJoint(skeleton,"Forearm.L"),FindSkeletonJoint(skeleton,"Palm.L")},
        std::array{FindSkeletonJoint(skeleton,"UpperArm.R"),FindSkeletonJoint(skeleton,"Forearm.R"),FindSkeletonJoint(skeleton,"Palm.R")}};
    const auto isArm=[&](const TwoBoneIKTarget& target) {
        return std::ranges::find(chains,std::array{target.Root,target.Middle,target.Tip})!=chains.end();
    };
    std::vector<TwoBoneIKTarget> preserved;
    for (const auto& target:player.IKTargets()) {
        if (!isArm(target)) { preserved.push_back(target); }
    }
    if (preserved.size()!=player.IKTargets().size()) { player.SetIKTargets(preserved); }
    UpdateClothImpl(seconds,nullptr,NoObject,wearer,ClothPass::BeforeArmIK);
    auto targets=contacts(*this);
    if (!std::ranges::all_of(targets,isArm)) { throw std::invalid_argument("Cloth arm contacts must target the wearer's arms."); }
    preserved.insert(preserved.end(),targets.begin(),targets.end());
    player.SetIKTargets(preserved);
    UpdateClothImpl(seconds,nullptr,NoObject,wearer,ClothPass::AfterArmIK);
}

void Scene::UpdateClothImpl(double deltaSeconds, ClothUpdateTiming* timing, ObjectId wearerFilter,
                            ObjectId armWearer, ClothPass pass) {
    if (!std::isfinite(deltaSeconds) || deltaSeconds < 0) {
        throw std::invalid_argument("Cloth delta must be finite and nonnegative.");
    }
    const double seconds = std::min(deltaSeconds, MaxCatchup);
    const auto fitWearer=seconds==0 ? wearerFilter : NoObject;
    if (timing) { *timing = {}; }
    if (!HasGarmentDynamics() || (seconds==0 && !fitWearer)) { return; }
    auto* bodyTime = timing ? &timing->BodyCollisionMs : nullptr;
    auto* layerTime = timing ? &timing->LayerCollisionMs : nullptr;
    struct SharedPair {
        detail::ClothInstance* Outer;
        detail::ClothInstance* Inner;
        const detail::GarmentContactSurface* Body;
        unsigned CommonSteps;
    };
    struct WearerFrame {
        std::vector<SharedPair> SharedLayers;
        double LayerMs=0;
        std::vector<ObjectId> Footwear, Bottoms;
        std::shared_ptr<const EvaluatedPose> Pose;
        std::vector<Mat4> Palette;
        Mat4 World;
        detail::GarmentContactSurface* Body=nullptr;
        detail::ClothInstance::CachedLayer* Cache=nullptr;
        ModelHandle Model;
        bool Dense=false;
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
        bool FitWaist = false;
        double BodyMs=0,LayerMs=0;
        const detail::GarmentContactSurface* Body = nullptr;
        bool NearSupport = false;
        double Tether = 0;
        std::vector<double> StretchTargets;
        std::vector<BendAngle> BendTargets;
        std::span<const Mat4> RenderPalette;
        Mat4 RenderWorld=Mat4::Identity();
        std::optional<detail::SkirtEnvelope> Skirt;
        const detail::GarmentContactSurface* FixedBody = nullptr;
    };
    std::vector<Update> updates;
    updates.reserve(cloths_.size());
    std::vector<WearerFrame*> sharedWearers;
    PoseCache poses;
    struct BagStep { detail::HandbagDynamics* Bag; unsigned Steps; Vec3 Anchor; };
    std::vector<BagStep> bags;
    std::map<ObjectId,WearerFrame> wearers;
    std::map<ObjectId,detail::GarmentContactSurface> layerSurfaces;
    // Use scene creation order for deterministic resolution of multiple shared layers.
    std::vector<ObjectId> ordered;
    std::map<ObjectId,ClothSurface> skinnedBottoms;
    const auto scheduled=[&](bool afterArmIK) {
        return pass==ClothPass::All || afterArmIK==(pass==ClothPass::AfterArmIK);
    };
    ordered.reserve(cloths_.size());
    for (const auto id:order_) {
        const auto& object=GetObject(id);
        const auto wearer=GarmentWearer(object);
        // Filter before scheduling steps, contact pairs or handbag updates.
        if (wearerFilter && wearer!=wearerFilter) { continue; }
        if (cloths_.contains(id) && (!fitWearer || cloths_.at(id)->RenderProxy)) {
            const bool upper=armWearer && wearer==armWearer && WornRegion(object.Model->Garment->Spec)==GarmentRegion::UpperBody;
            if (scheduled(upper)) { ordered.push_back(id); }
        }
        if (!object.Model || !object.Model->Garment) { continue; }
        const auto& spec=object.Model->Garment->Spec;
        const bool bottom=WornRegion(spec)==GarmentRegion::LowerBody;
        const bool shoe=spec.Style!=GarmentStyle::Custom && GetGarmentRegion(spec.Style)==GarmentRegion::Footwear;
        const bool handbag=spec.Style==GarmentStyle::Handbag;
        if (!bottom && !shoe && !handbag) { continue; }
        if (!wearer || !HierarchyVisible(id)) { continue; }
        auto& frame=wearers[wearer];
        if (bottom) { frame.Bottoms.push_back(id); }
        if (shoe) { frame.Footwear.push_back(id); }
        if (!handbag || fitWearer || !scheduled(wearer==armWearer)) { continue; }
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
    // Resolve the shared pose cache on the calling thread. Independent
    // wearers can then refit their exact triangle bounds concurrently.
    std::vector<WearerFrame*> surfaces;
    for (const auto id:ordered) {
        auto& cloth=*cloths_.at(id);
        const auto& object=GetObject(id);
        const auto wearer=GarmentWearer(object);
        if (!wearer || (!fitWearer && !cloth.DueSteps(seconds)) || object.Model->Garment->RestColliders.empty()) { continue; }
        auto& frame=wearers[wearer];
        frame.Dense|=bool(cloth.RenderProxy) && (wearer!=armWearer || pass!=ClothPass::BeforeArmIK);
        if (frame.Cache) { continue; }
        frame.Cache=&cloth.BodyCache;
        frame.Model=object.Model->Garment->Body;
        frame.Pose=ResolvePose(wearer,poses);
        frame.World=GetWorldTransform(wearer);
        frame.Palette=detail::GarmentSkinPalette(*frame.Model,*frame.Pose);
        surfaces.push_back(&frame);
    }
    {
        const ContactTimer measure(bodyTime);
        RunJobs(surfaces.size(),[&](std::size_t i) {
            auto& frame=*surfaces[i];
            auto& cache=*frame.Cache;
            if (cache.Model==frame.Model && cache.Surface) { cache.Surface->RefitBody(*frame.Model,frame.Palette,frame.World); }
            else {
                cache.Surface.emplace(*frame.Model,frame.Palette,frame.World);
                cache.Model=frame.Model;
            }
            frame.Body=&*cache.Surface;
            if (frame.Dense) { frame.Body->PrepareDenseContact(); }
        });
    }
    for (const auto id : ordered) {
        auto& instance = cloths_.at(id);
        const auto& object = GetObject(id);
        const auto& mesh = ClothMesh(object.Model);
        const auto steps = fitWearer ? 0u : instance->DueSteps(seconds);
        auto& update = updates.emplace_back();
        update.Cloth=instance.get();
        update.Mesh=&mesh;
        update.Steps=steps;
        update.Visible=HierarchyVisible(id);
        if (!steps && !fitWearer) { continue; }
        update.Environment = instance->Environment;
        const auto world = GetWorldTransform(id)*object.Model->Parts.front().Transform;
        const auto wearer = GarmentWearer(object);
        if (!wearer) { instance->Shoes.clear(); }
        std::span<const Mat4> palette;
        if (wearer) {
            const auto& garment = *object.Model->Garment;
            const bool longGarment=garment.Spec.Style==GarmentStyle::Dress || garment.Spec.Style==GarmentStyle::HoodedCloak;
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
                    cached.World=GetWorldTransform(other);
                    for (auto& foot:cached.Feet) { foot.SetPose(palette,cached.World); }
                }
                std::erase_if(instance->Shoes,[&](const auto& entry){return std::ranges::find(worn,entry.first)==worn.end();});
            }
            double allowance = .038;
            if (garment.Spec.Style == GarmentStyle::PleatedSkirt) {
                allowance=.075;
            }
            if (garment.Spec.Style == GarmentStyle::GymShorts) { allowance = .032; }
            const bool close=garment.Spec.Fit.Fabric==GarmentFabric::BodyHugging;
            update.Tether = (close ? .006 : allowance)*MaxScale(world);
            AddGarmentCapsules(update.Environment.Capsules,garment,palette,bodyWorld);
            if (!garment.RestColliders.empty()) {
                const ContactTimer measure(bodyTime);
                auto& surface=*frame.Body;
                update.Body=&surface;
                if (garment.Spec.Style==GarmentStyle::PleatedSkirt || longGarment) {
                    const auto left=joint("Hip.L"),right=joint("Hip.R"),hip=(left+right)*.5;
                    const auto kneeL=joint("Shin.L"),kneeR=joint("Shin.R");
                    const auto legs=hip-(kneeL+kneeR)*.5;
                    const auto spine=joint("Chest")-hip;
                    const auto unit=[](Vector v) { return v*(1/std::max(MinLength,v.Length())); };
                    const auto spineUp=unit(spine),legUp=unit(legs);
                    const auto up=unit(spineUp+legUp);
                    const auto side=unit((left-right)-up*(left-right).Dot(up));
                    const double length=((left-kneeL).Length()+(right-kneeR).Length())*.5;
                    if (length>MinLength && up.Length()>.99 && side.Length()>.99) {
                        update.Skirt=surface.FitSkirtEnvelope(ToPoint(hip.Array()),ToPoint(up.Array()),ToPoint(side.Array()),
                                                              static_cast<float>(length),
                                                              (close ? .005f : longGarment ? .016f : .008f)*MaxScale(bodyWorld),longGarment);
                        if (!longGarment) {
                            const double t=std::clamp((.70-spineUp.Dot(legUp))/.65,0.,1.);
                            update.Skirt->WaistHold=static_cast<float>(t*t*(3-2*t));
                        }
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
                    update.FitWaist=garment.Spec.Style!=GarmentStyle::Dress && garment.Spec.Style!=GarmentStyle::HoodedCloak;
                    if (update.FitWaist && !frame.Waist) {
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
                if (fitWearer) {
                    update.RenderPalette=palette;
                    update.RenderWorld=world;
                    continue;
                }
                if (pass==ClothPass::AfterArmIK && upper) {
                    // The lap used by the IK solve stays fixed while the
                    // outer garment advances with the corrected arm pose.
                    for (const auto support:update.Bottoms) {
                        const auto inner=cloths_.find(support);
                        if (inner==cloths_.end()) { continue; }
                        const auto& geometry=ClothMesh(GetObject(support).Model);
                        const auto entry=layerSurfaces.try_emplace(support,geometry,*inner->second->Surface).first;
                        update.Layers.push_back({&entry->second,instance->Material.Thickness+inner->second->Material.Thickness,0});
                    }
                }
                bool earlier=true;
                for (const auto inner : ordered) {
                    if (inner==id) { earlier=false; continue; }
                    if (GarmentWearer(GetObject(inner)) != wearer || !HierarchyVisible(inner)) { continue; }
                    const auto& lower=GetObject(inner).Model->Garment->Spec;
                    const auto innerRegion=WornRegion(lower);
                    if (longGarment && innerRegion==GarmentRegion::LowerBody) { continue; }
                    const bool waistPair=upper && innerRegion==GarmentRegion::LowerBody;
                    if (region==GarmentRegion::LowerBody && innerRegion==GarmentRegion::UpperBody) { continue; }
                    if (!earlier && !waistPair) { continue; }
                    auto& cloth = *cloths_.at(inner);
                    const auto common = std::min(steps,cloth.DueSteps(seconds));
                    if (instance->Environment.ShareLayerCorrection && common != 0) {
                        if (frame.SharedLayers.empty()) { sharedWearers.push_back(&frame); }
                        frame.SharedLayers.push_back({instance.get(),&cloth,update.Body,common});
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
        if (wearer && object.Model->Garment->Spec.Fit.FollowPose.value_or(object.Model->Garment->Spec.Fit.FollowBody)) {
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
    RunJobs(updates.size(),[&](std::size_t i) {
        if (fitWearer) { return; }
        auto& update=updates[i];
        if (update.Steps && update.Body) {
            update.NearSupport=std::ranges::any_of(update.Environment.Boxes,[&](const Bounds& box) {
                return update.Body->OverlapsBounds(Expand(box,update.Cloth->Material.Thickness));
            });
        }
        if (update.NearSupport) {
            update.FixedBody=update.Cloth->PrepareFixedSupport(update.Body,update.Environment,update.Guide,update.Targets);
        } else if (update.Steps) {
            update.Cloth->PreviousGuide.clear();
        }
        update.Cloth->PrepareAdvance(update.Guide,update.Steps,seconds,update.StretchTargets,update.BendTargets);
    });
    for (const auto& update:updates) { maxSteps=std::max(maxSteps,update.Steps); }
    // Align shorter schedules to the end of the update when a cloth was rebound between frames.
    for (unsigned remaining = maxSteps; remaining > 0; --remaining) {
        for (auto& [bag,steps,anchor]:bags) {
            if (remaining>steps) { continue; }
            const float t=float(steps-remaining+1)/steps;
            anchor=detail::AddVector(bag->PreviousTarget,detail::ScaleVector(detail::SubtractVector(bag->Target,bag->PreviousTarget),t));
            bag->Step(anchor,static_cast<float>(StepSeconds));
        }
        RunJobs(updates.size(),[&](std::size_t i) {
            auto& update=updates[i];
            if (remaining > update.Steps) { return; }
            update.Cloth->Step(update.Targets,update.Guide,update.GuideNormals,update.StretchTargets,update.BendTargets,
                               update.Environment,update.Tether,double(update.Steps-remaining+1)/update.Steps,
                               update.FixedBody);
            if (!update.Layers.empty()) {
                const ContactTimer measure(timing ? &update.LayerMs : nullptr);
                update.Cloth->SolvePriorLayers(update.Layers,remaining);
            }
        });
        // Pairs on the same wearer can change each other's particles.
        RunJobs(sharedWearers.size(),[&](std::size_t i) {
            auto& wearer=*sharedWearers[i];
            const ContactTimer measure(timing ? &wearer.LayerMs : nullptr);
            for (const auto& pair:wearer.SharedLayers) {
                if (remaining <= pair.CommonSteps) { detail::SolveSharedLayers(*pair.Outer,*pair.Inner); }
            }
        });
        RunJobs(updates.size(),[&](std::size_t i) {
            auto& update=updates[i];
            if (remaining > update.Steps) { return; }
            if (update.Body) {
                const ContactTimer measure(timing ? &update.BodyMs : nullptr);
                update.Cloth->SolveBody(*update.Body,update.Skirt ? &*update.Skirt : nullptr,update.NearSupport,update.GuideNormals);
            }
            update.Cloth->SolveShoes(update.Body);
        });
        RunJobs(sharedWearers.size(),[&](std::size_t i) {
            auto& wearer=*sharedWearers[i];
            for (const auto& pair:wearer.SharedLayers) {
                if (remaining <= pair.CommonSteps && pair.Inner->CorrectedBodyEdges) {
                    const ContactTimer measure(timing ? &wearer.LayerMs : nullptr);
                    detail::SolveCorrectedInnerLayer(*pair.Outer,*pair.Inner,pair.Body);
                }
            }
        });
        for (auto& [bag,steps,anchor]:bags) {
            if (remaining>steps) { continue; }
            for (auto& update:updates) {
                if (remaining>update.Steps || !update.Visible) { continue; }
                detail::SolveBagContact(*bag,anchor,*update.Cloth,timing);
            }
        }
        for (auto& update : updates) {
            if (remaining > update.Steps) { continue; }
            update.Cloth->FinishStep(update.Environment.Boxes,update.FixedBody,update.StretchTargets);
        }
    }
    for (const auto& entry:bags) { entry.Bag->PreviousTarget=entry.Bag->Target; }
    // Publish the deformed inner surface before fitting the visible outer hem.
    const auto outer=std::stable_partition(updates.begin(),updates.end(),[](const auto& u){return u.Bottoms.empty();});
    // Gather static layers on the scene thread, including any attachment transforms.
    for (auto it=outer;it!=updates.end();++it) {
        const ContactTimer measure(layerTime);
        for (const auto inner:it->Bottoms) {
            if (cloths_.contains(inner)) { continue; }
            const auto [entry,inserted]=skinnedBottoms.try_emplace(inner);
            if (!inserted) { continue; }
            const auto& model=*GetObject(inner).Model;
            const auto& part=model.Parts.front();
            const auto& mesh=model.Meshes[part.MeshIndex].Primitives.front().Geometry;
            const auto objectWorld=GetWorldTransform(inner);
            const auto world=part.SkinIndex ? objectWorld : objectWorld*part.Transform;
            auto& surface=entry->second;
            surface.Vertices.reserve(mesh.Vertices.size());
            for (const auto& vertex:mesh.Vertices) {
                const auto p=world.TransformPoint(part.SkinIndex ? detail::GarmentSkinPoint(vertex,it->Wearer->Palette) :
                                                   ToPoint(vertex.Position));
                CheckVector(p,WorldLimit);
                if (surface.Vertices.empty()) { surface.WorldBounds={p,p}; }
                else { Include(surface.WorldBounds,p); }
                surface.Vertices.emplace_back().Position={p.X,p.Y,p.Z};
            }
        }
    }
    const auto publish=[&](Update& update) {
        if (!update.Steps && !fitWearer) { return; }
        auto* publishLayerTime=timing ? &update.LayerMs : nullptr;
        std::vector<WaistContact> waists;
        std::vector<detail::GarmentContactSurface> denseLayers;
        std::vector<std::pair<detail::ClothInstance::CachedLayer*,std::size_t>> borrowed;
        const bool refine=refineClothRenderMesh_ && update.Cloth->RenderProxy;
        const bool resolveLayers=refine || (update.FitWaist && update.Cloth->RenderProxy);
        auto& cache=update.Cloth->DenseLayerCache;
        std::erase_if(cache,[&](const auto& item) {
            return !resolveLayers || std::ranges::find(update.Bottoms,item.first)==update.Bottoms.end();
        });
        if (refine) {
            for (auto& [id,shoe]:update.Cloth->Shoes) {
                const auto& part=shoe.Model->Parts.front();
                const auto& mesh=shoe.Model->Meshes[part.MeshIndex].Primitives.front().Geometry;
                const auto world=part.SkinIndex ? shoe.World : shoe.World*part.Transform;
                const auto palette=part.SkinIndex ? update.RenderPalette : std::span<const Mat4>{};
                if (shoe.Surface) {
                    shoe.Surface->RefitMesh(mesh,world,palette);
                    denseLayers.push_back(std::move(*shoe.Surface));
                    shoe.Surface.reset();
                } else {
                    denseLayers.emplace_back(mesh,world,palette);
                }
            }
        }
        if (!update.Bottoms.empty()) {
            const ContactTimer measure(publishLayerTime);
            const auto limit=detail::ParticleRegion(*update.Cloth,.035f);
            for (const auto inner:update.Bottoms) {
                const auto& model=*GetObject(inner).Model;
                const auto& part=model.Parts.front();
                const auto& mesh=model.Meshes[part.MeshIndex].Primitives.front().Geometry;
                const auto it=cloths_.find(inner);
                const auto* cloth=it==cloths_.end() ? nullptr : it->second.get();
                const auto& innerSurface=cloth ? *(cloth->DenseSurface ? cloth->DenseSurface : cloth->Surface) : skinnedBottoms.at(inner);
                const auto& box=innerSurface.WorldBounds;
                if (!Overlaps(box,limit)) { continue; }
                const Bounds overlap{{std::max(box.Min.X,limit.Min.X),std::max(box.Min.Y,limit.Min.Y),std::max(box.Min.Z,limit.Min.Z)},
                                     {std::min(box.Max.X,limit.Max.X),std::min(box.Max.Y,limit.Max.Y),std::min(box.Max.Z,limit.Max.Z)}};
                const auto thickness=cloth ? cloth->Material.Thickness : model.Garment->Fabric.Thickness;
                if (!update.FitWaist && update.Skirt) {
                    // Cover both sides of the inner waistband and hem, including
                    // samples that fall between adjacent cross-section rows.
                    detail::GarmentContactSurface(mesh,innerSurface).ExtendSkirtEnvelope(*update.Skirt,2);
                    continue;
                }
                RunJobs(static_cast<std::size_t>(resolveLayers)+update.FitWaist,[&](std::size_t job) {
                    if (job==0 && update.FitWaist) {
                        // Both rendered surfaces already include their fit against the body.
                        // Keep only a thin visual clearance between the two layers.
                        const auto& frame=*update.Wearer->Waist;
                        const auto gap=std::clamp(.20*(thickness+update.Cloth->Material.Thickness),
                                                  .0015*frame.Scale,.0025*frame.Scale);
                        waists.emplace_back(innerSurface,mesh.Indices,Expand(overlap,.035f),frame,gap);
                    } else {
                        auto& entry=cache[inner];
                        const auto handle=GetObject(inner).Model;
                        if (entry.Model==handle && entry.Surface) {
                            entry.Surface->RefitLayer(innerSurface);
                            denseLayers.push_back(std::move(*entry.Surface));
                            entry.Surface.reset();
                        } else {
                            denseLayers.emplace_back(mesh,innerSurface);
                            entry.Model=handle;
                        }
                        borrowed.emplace_back(&entry,denseLayers.size()-1);
                    }
                });
            }
        }
        if (!fitWearer) { update.Cloth->PreviousPins = std::move(update.Targets); }
        update.Cloth->Publish(*update.Mesh,update.RenderPalette,update.RenderWorld,update.Body,
                              update.Skirt ? &*update.Skirt : nullptr,waists,publishLayerTime,denseLayers,refine);
        if (refine) {
            std::size_t index=0;
            for (auto& [id,shoe]:update.Cloth->Shoes) { shoe.Surface.emplace(std::move(denseLayers[index++])); }
        }
        for (auto [entry,index]:borrowed) { entry->Surface.emplace(std::move(denseLayers[index])); }
    };
    RunJobs(outer-updates.begin(),[&](std::size_t i) { publish(updates[i]); });
    RunJobs(updates.end()-outer,[&](std::size_t i) { publish(outer[i]); });
    if (timing) {
        for (const auto* wearer:sharedWearers) { timing->LayerCollisionMs+=wearer->LayerMs; }
        for (const auto& update:updates) {
            timing->BodyCollisionMs+=update.BodyMs;
            timing->LayerCollisionMs+=update.LayerMs;
        }
    }
}
} // namespace lv
