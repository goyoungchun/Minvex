#include "ClothContact.h"
#include "ClothWork.h"

#include "GarmentBodySurface.h"
#include "GarmentLayerContact.h"
#include "core/SurfaceMath.h"

#include <bit>
#include <limits>
#include <numeric>

namespace lv::detail::cloth {

std::optional<Vector> ProjectBox(Vector& point, const Bounds& box, double thickness) {
    const Vector nearest{std::clamp(point.X,double(box.Min.X),double(box.Max.X)),
                         std::clamp(point.Y,double(box.Min.Y),double(box.Max.Y)),
                         std::clamp(point.Z,double(box.Min.Z),double(box.Max.Z))};
    const auto radial = point-nearest;
    const double squared = radial.Dot(radial);
    if (squared > 0) {
        if (squared >= thickness*thickness) { return std::nullopt; }
        const auto normal = radial*(1/std::sqrt(squared));
        point = nearest+normal*thickness;
        return normal;
    }

    const std::array distances{box.Max.Y-point.Y, point.Y-box.Min.Y, point.X-box.Min.X,
                               box.Max.X-point.X, point.Z-box.Min.Z, box.Max.Z-point.Z};
    constexpr std::array normals{Vector{0,1,0},Vector{0,-1,0},Vector{-1,0,0},
                                 Vector{1,0,0},Vector{0,0,-1},Vector{0,0,1}};
    const auto face = std::ranges::min_element(distances)-distances.begin();
    point += normals[face]*(distances[face]+thickness);
    return normals[face];
}

namespace {

using Triangle = std::array<std::uint32_t,3>;
constexpr std::array ContactSamples{
    std::array{1.f,0.f,0.f},std::array{0.f,1.f,0.f},std::array{0.f,0.f,1.f},
    std::array{.5f,.5f,0.f},std::array{0.f,.5f,.5f},std::array{.5f,0.f,.5f},
    std::array{1.f/3,1.f/3,1.f/3}};

struct ContactMesh {
    std::span<Vertex> Vertices;
    std::span<const Triangle> Triangles;
    std::span<const std::uint32_t> SeamRoots;
    std::span<const std::vector<std::uint32_t>> IncidentFaces;

    Vec3 Position(std::uint32_t root) const { return ToPoint(Vertices[root].Position); }

    Triangle Roots(const Triangle& triangle) const {
        return {SeamRoots[triangle[0]],SeamRoots[triangle[1]],SeamRoots[triangle[2]]};
    }

    void CopySeamPositions() const {
        for (std::size_t i=0;i<Vertices.size();++i) {
            Vertices[i].Position=Vertices[SeamRoots[i]].Position;
        }
    }
};

void SweepBoxVertex(Vector previous,Vector& position,const Bounds& box,double thickness) {
    const std::array start{previous.X,previous.Y,previous.Z};
    std::array end{position.X,position.Y,position.Z};
    const std::array lower{box.Min.X,box.Min.Y,box.Min.Z};
    const std::array upper{box.Max.X,box.Max.Y,box.Max.Z};
    double enter=-1,leave=1;
    std::size_t enteredAxis=0;
    double enteredPlane=0;
    for (std::size_t i=0;i<start.size();++i) {
        const auto delta=end[i]-start[i];
        if (delta==0) {
            if (start[i]<=lower[i] || start[i]>=upper[i]) { return; }
            continue;
        }
        const auto low=(lower[i]-start[i])/delta,high=(upper[i]-start[i])/delta;
        const auto entry=std::min(low,high);
        if (entry>enter) {
            enter=entry;
            enteredAxis=i;
            enteredPlane=delta>0 ? lower[i]-thickness : upper[i]+thickness;
        }
        leave=std::min(leave,std::max(low,high));
        if (enter>leave) { return; }
    }
    if (enter<0 || enter>1) { return; }
    end[enteredAxis]=enteredPlane;
    position={end[0],end[1],end[2]};
}

bool ClearBoxFaces(ContactMesh mesh, const Bounds& box, float thickness) {
    const auto vertices=mesh.Vertices;
    const auto inside = [&](const std::array<float,3>& p) {
        return p[0] > box.Min.X && p[0] < box.Max.X && p[1] > box.Min.Y && p[1] < box.Max.Y &&
               p[2] > box.Min.Z && p[2] < box.Max.Z;
    };
    const auto midpoint = [](auto a, auto b) {
        return std::array{(a[0]+b[0])*.5f,(a[1]+b[1])*.5f,(a[2]+b[2])*.5f};
    };
    const std::array lower{box.Min.X-thickness,box.Min.Y-thickness,box.Min.Z-thickness};
    const std::array upper{box.Max.X+thickness,box.Max.Y+thickness,box.Max.Z+thickness};
    bool changed=false;
    for (const auto& triangle : mesh.Triangles) {
        const auto roots=mesh.Roots(triangle);
        const auto a=vertices[roots[0]].Position,b=vertices[roots[1]].Position,c=vertices[roots[2]].Position;
        const std::array center{(a[0]+b[0]+c[0])/3,(a[1]+b[1]+c[1])/3,(a[2]+b[2]+c[2])/3};
        if (!inside(center) && !inside(midpoint(a,b)) && !inside(midpoint(b,c)) && !inside(midpoint(c,a))) { continue; }
        // Keep the face together when its vertices contact different sides of the box.
        // Choose the separating plane that requires the least movement of its corners.
        float least=std::numeric_limits<float>::infinity();
        std::size_t axis=0;
        bool high=false;
        for (std::size_t i=0;i<lower.size();++i) {
            const auto down=std::max({a[i],b[i],c[i]})-lower[i];
            const auto up=upper[i]-std::min({a[i],b[i],c[i]});
            if (down<least) { least=down; axis=i; high=false; }
            if (up<least) { least=up; axis=i; high=true; }
        }
        for (const auto root:roots) {
            auto& coordinate=vertices[root].Position[axis];
            coordinate=high ? std::max(coordinate,upper[axis]) : std::min(coordinate,lower[axis]);
        }
        changed=true;
    }
    mesh.CopySeamPositions();
    return changed;
}

void ResolveBodyContacts(ContactMesh mesh, const GarmentContactSurface& body, float tolerance, std::span<char> pending,
                         std::span<const StrainEdge> edges) {
    const auto vertices=mesh.Vertices;
    // A face only needs another test when one of its seam roots moves.
    std::vector<std::size_t> updated(vertices.size(),1),tested(mesh.Triangles.size()),testedVertex(vertices.size());
    // Classify the unmodified snapshot in parallel. A later correction to
    // any shared corner invalidates the result before that face is visited.
    constexpr std::size_t block=256;
    if (ParallelJobs && mesh.Triangles.size()>block) {
        RunJobs((mesh.Triangles.size()+block-1)/block,[&](std::size_t batch) {
            const auto end=std::min((batch+1)*block,mesh.Triangles.size());
            for (auto i=batch*block;i<end;++i) {
                const auto roots=mesh.Roots(mesh.Triangles[i]);
                const auto a=mesh.Position(roots[0]),b=mesh.Position(roots[1]),c=mesh.Position(roots[2]);
                tested[i]=1;
                for (std::size_t sample=0;sample<ContactSamples.size();++sample) {
                    // Only the first incident face owns the initial corner test.
                    if (sample<3 && mesh.IncidentFaces[roots[sample]].front()!=i) { continue; }
                    if (body.ContainsPoint(BlendPoint(a,b,c,ContactSamples[sample]))) {
                        tested[i]=0;
                        break;
                    }
                }
            }
        });
    }
    std::size_t revision=1;
    for (int pass=0;pass<18;++pass) {
        bool changed=false;
        bool deep=false;
        for (std::size_t faceId=0;faceId<mesh.Triangles.size();++faceId) {
            const auto& face=mesh.Triangles[faceId];
            const auto roots=mesh.Roots(face);
            if (tested[faceId]>=std::max({updated[roots[0]],updated[roots[1]],updated[roots[2]]})) { continue; }
            tested[faceId]=revision;
            for (std::size_t sample=0;sample<ContactSamples.size();++sample) {
                const auto& weights=ContactSamples[sample];
                // Adjacent faces share their corners, including welded UV seams.
                if (sample<3) {
                    const auto root=roots[sample];
                    if (testedVertex[root]==updated[root]) { continue; }
                    testedVertex[root]=updated[root];
                }
                const auto point=BlendPoint(ToPoint(vertices[roots[0]].Position),ToPoint(vertices[roots[1]].Position),
                                            ToPoint(vertices[roots[2]].Position),weights);
                const auto contact=body.Penetration(point,std::numeric_limits<float>::infinity());
                if (!contact) { continue; }
                pending[faceId]=true;
                if (contact->Depth<=tolerance) { continue; }
                deep|=contact->Depth>.008f;
                // At edge and face samples, favour the corners still behind
                // the contact plane. Repeatedly pushing the far corner of a
                // steep triangle can stretch it across the opposite limb.
                const auto delta=SubtractVector(contact->Surface,point);
                auto shares=weights;
                if (sample>=3) {
                    const float band=std::max(.003f,tolerance);
                    for (std::size_t i=0;i<3;++i) {
                        if (weights[i]==0) { continue; }
                        const auto d=SubtractVector(mesh.Position(roots[i]),point);
                        const auto ahead=DotVector(d,delta)/contact->Depth;
                        // Keep ordinary folds coupled. Fade out only the
                        // corner well beyond the material's contact band.
                        shares[i]*=std::clamp((contact->Depth+3*band-ahead)/band,0.f,1.f);
                    }
                }
                // Normalize by the original barycentric weights to keep the
                // requested sample displacement even when a corner is clear.
                auto divisor=DotVector(ToPoint(shares),ToPoint(weights));
                if (divisor<1e-6f) {
                    shares=weights;
                    divisor=DotVector(ToPoint(weights),ToPoint(weights));
                }
                // A sample spanning a closing fold can assign nearly all of
                // the correction to a corner with very little leverage.
                // Limit that corner's travel before solving its neighbours.
                const auto maximumShare=std::ranges::max(shares);
                const auto relaxation=std::min((contact->Depth+.003f)*.75f/divisor,.016f/maximumShare);
                const auto offset=ScaleVector(delta,relaxation/contact->Depth);
                ++revision;
                for (std::size_t i=0;i<roots.size();++i) {
                    if (shares[i]==0) { continue; }
                    auto& v=vertices[roots[i]];
                    const auto p=AddVector(ToPoint(v.Position),ScaleVector(offset,shares[i]));
                    v.Position={p.X,p.Y,p.Z};
                    updated[roots[i]]=revision;
                }
                changed=true;
            }
        }
        // In a closing joint, successive nearest-surface projections can
        // send neighbouring vertices to opposite sides of the limb. Couple
        // those constraints before the next pass selects a contact plane.
        if (changed && !edges.empty()) {
            for (int sweep=0;sweep<2;++sweep) {
                bool coupled=false;
                for (const auto& [a,b,moveA,limit]:edges) {
                    if (updated[a]==1 && updated[b]==1) { continue; }
                    const auto start=ToVector(mesh.Position(a)),end=ToVector(mesh.Position(b));
                    const auto edge=end-start;
                    const double bound=limit+.008;
                    if (edge.Dot(edge)<=bound*bound) { continue; }
                    const auto shift=edge*(1-bound/edge.Length());
                    vertices[a].Position=(start+shift*moveA).Array();
                    vertices[b].Position=(end-shift*(1-moveA)).Array();
                    updated[a]=updated[b]=++revision;
                    coupled=true;
                }
                if (!coupled) { break; }
            }
        }
        if (!changed || (pass>=5 && (!deep || edges.empty()))) { break; }
    }
    for (std::size_t i=0;i<mesh.Triangles.size();++i) {
        const auto roots=mesh.Roots(mesh.Triangles[i]);
        if (tested[i]<std::max({updated[roots[0]],updated[roots[1]],updated[roots[2]]})) { pending[i]=true; }
    }
    mesh.CopySeamPositions();
}

// A shared corner can move only when its entire fan stays clear of the inner layers.
std::optional<Vector> BlockingNormal(ContactMesh mesh,std::span<const GarmentContactSurface> layers,
                                     std::uint32_t root,Vec3 next) {
    if (layers.empty()) { return {}; }
    for (const auto face:mesh.IncidentFaces[root]) {
        const auto tri=mesh.Roots(mesh.Triangles[face]);
        std::array<Vec3,3> corners;
        for (std::size_t i=0;i<tri.size();++i) {
            corners[i]=tri[i]==root ? next : mesh.Position(tri[i]);
        }
        for (const auto& layer:layers) {
            if (const auto n=layer.CrossingNormal(corners)) { return ToVector(*n); }
        }
    }
    return {};
}

// Cache upper bounds for the seven depths on each face. A sample can move
// towards the interior by at most its travel distance. Re-query only when
// that bound can exceed the original peak. Unknown samples are tested in full.
using DepthBounds=std::array<float,ContactSamples.size()>;

// Overlapping fans repeatedly query identical positions in a fixed body pose.
// Cache only exact coordinates for the lifetime of one independent patch.
struct PatchQueries {
    const GarmentContactSurface& Body;
    struct Entry {
        Vec3 Point{};
        float Tolerance=-1;
        std::optional<BodyContact> Hit;
    };
    std::array<Entry,256> Entries{};

    std::optional<BodyContact> Query(Vec3 point,float tolerance=0) {
        const auto bits=[](float f){return std::bit_cast<std::uint32_t>(f);};
        const auto hash=bits(point.X)*73856093u ^ bits(point.Y)*19349663u ^ bits(point.Z)*83492791u;
        auto& entry=Entries[hash%Entries.size()];
        if (entry.Tolerance!=tolerance || entry.Point.X!=point.X || entry.Point.Y!=point.Y || entry.Point.Z!=point.Z) {
            entry={point,tolerance,Body.Penetration(point,std::numeric_limits<float>::infinity(),tolerance)};
        }
        return entry.Hit;
    }
};

struct Refinement {
    ContactMesh Mesh;
    const GarmentContactSurface& Body;
    std::span<const GarmentContactSurface> Layers;
    float Tolerance, Limit, LateTolerance;
    std::vector<DepthBounds> Depths;
    std::span<const char> Pending;

    bool AcceptMove(PatchQueries& queries,std::uint32_t root,Vec3 next,float peak) {
        const auto distance=static_cast<float>((ToVector(next)-ToVector(Mesh.Position(root))).Length());
        // Allow for rounding when storing world-space sample positions.
        const float slack=8*std::numeric_limits<float>::epsilon()*std::max({1.f,std::abs(next.X),std::abs(next.Y),std::abs(next.Z)});
        std::optional<float> cornerDepth;
        for (const auto face:Mesh.IncidentFaces[root]) {
            // A face outside the active patch will never get a correction of
            // its own. Do not move the residual into that neighbouring face.
            const float limit=Pending[face] ? peak : std::min(peak,.00075f);
            const auto tri=Mesh.Roots(Mesh.Triangles[face]);
            auto& bounds=Depths[face];
            for (std::size_t sample=0;sample<ContactSamples.size();++sample) {
                const auto& w=ContactSamples[sample];
                const auto weight=(tri[0]==root ? w[0] : 0)+(tri[1]==root ? w[1] : 0)+(tri[2]==root ? w[2] : 0);
                if (weight==0) { continue; }
                auto& depth=bounds[sample];
                depth+=distance*weight+slack;
                if (depth<=limit) { continue; }
                if (sample<3 && cornerDepth && *cornerDepth<limit) { depth=*cornerDepth; continue; }
                const auto at=[&](auto i){return i==root ? next : Mesh.Position(i);};
                const auto point=BlendPoint(at(tri[0]),at(tri[1]),at(tri[2]),w);
                const auto hit=queries.Query(point);
                depth=hit ? hit->Depth : 0;
                if (sample<3) { cornerDepth=depth; }
                if (depth>limit || (depth==limit && queries.Query(point,limit))) {
                    // None of this proposal was committed, so discard its bounds.
                    for (const auto id:Mesh.IncidentFaces[root]) { Depths[id].fill(std::numeric_limits<float>::infinity()); }
                    return false;
                }
            }
        }
        return true;
    }
};

Vector SlideVertex(Refinement& state,PatchQueries& queries,std::uint32_t root,Vec3 point,float weight,
                   const BodyContact& hit,float relaxation,float peak) {
    const auto vertex=ToVector(state.Mesh.Position(root));
    const auto wanted=(ToVector(hit.Surface)-ToVector(point))*(relaxation*(1+std::min(.002f,hit.Depth)/hit.Depth));
    for (const auto fraction:{1.,.5,.25}) {
        auto delta=wanted*fraction;
        for (int slide=0;slide<4;++slide) {
            const auto next=ToPoint((vertex+delta).Array());
            const auto normal=BlockingNormal(state.Mesh,state.Layers,root,next);
            if (!normal) {
                const auto after=queries.Query(ToPoint((ToVector(point)+delta*weight).Array()));
                if ((!after || after->Depth<hit.Depth) && state.AcceptMove(queries,root,next,peak)) { return delta; }
                break;
            }
            // Slide along the blocking triangle and retest every adjoining face.
            delta=delta-*normal*delta.Dot(*normal);
            if (delta.Length()<state.Tolerance) { break; }
        }
    }
    if (hit.Depth>.001f) {
        // In a closing joint the nearest normal can lead straight into
        // the opposite limb. Follow a short incident edge out of the fold,
        // checking all neighbouring samples before committing the move.
        for (const auto face:state.Mesh.IncidentFaces[root]) {
            for (const auto neighbour:state.Mesh.Roots(state.Mesh.Triangles[face])) {
                if (neighbour==root) { continue; }
                const auto edge=ToVector(state.Mesh.Position(neighbour))-vertex;
                const auto length=edge.Length();
                if (length<.0001) { continue; }
                const auto step=std::min(.45,(hit.Depth+.001)/length);
                for (const auto sign:{1.,-1.}) {
                    const auto delta=edge*(step*sign);
                    const auto after=queries.Query(ToPoint((ToVector(point)+delta*weight).Array()));
                    if (after && after->Depth>=hit.Depth) { continue; }
                    const auto next=ToPoint((vertex+delta).Array());
                    if (!BlockingNormal(state.Mesh,state.Layers,root,next) && state.AcceptMove(queries,root,next,peak)) { return delta; }
                }
            }
        }
    }
    return {};
}

struct ActiveFace { Triangle Roots; std::size_t LastClear; };

void RefinePatch(Refinement& state,std::span<ActiveFace> active,std::span<std::size_t> updated) {
    const auto mesh=state.Mesh;
    PatchQueries queries{state.Body};
    const auto tolerance=state.Tolerance;
    std::size_t revision=1;
    // A trial move may clear its own sample and drive a neighbour through a
    // different part of the wearer. Preserve the pre-refinement peak on the fan.
    constexpr int fullPasses=4, deepPasses=8;
    for (int pass=0;pass<fullPasses+deepPasses;++pass) {
        bool moved=false;
        for (auto& [roots,lastClear]:active) {
            if (lastClear>=std::max({updated[roots[0]],updated[roots[1]],updated[roots[2]]})) { continue; }
            lastClear=revision;
            for (const auto& weights:ContactSamples) {
                const auto sample=[&] {
                    return BlendPoint(mesh.Position(roots[0]),mesh.Position(roots[1]),mesh.Position(roots[2]),weights);
                };
                auto point=sample();
                auto hit=queries.Query(point,tolerance);
                if (!hit || (pass>=fullPasses && hit->Depth<=state.LateTolerance)) { continue; }
                lastClear=0;
                for (std::size_t i=0;i<roots.size();++i) {
                    if (weights[i]==0) { continue; }
                    // Dampen alternating projections in thin gaps. On the
                    // last passes only allow a decrease of the local peak.
                    const float peak=pass<fullPasses+4 ? state.Limit : std::min(state.Limit,hit->Depth);
                    const auto delta=SlideVertex(state,queries,roots[i],point,weights[i],*hit,
                                                 pass<fullPasses ? 1.f : .5f,peak);
                    if (delta.Dot(delta)==0) { continue; }
                    mesh.Vertices[roots[i]].Position=(ToVector(mesh.Position(roots[i]))+delta).Array();
                    updated[roots[i]]=++revision;
                    moved=true;
                    if (weights[i]==1 || i+1==roots.size()) { break; }
                    point=sample();
                    hit=queries.Query(point,tolerance);
                    if (!hit) { break; }
                }
            }
        }
        if (!moved) { break; }
    }
}

void RefineBodyContacts(ContactMesh mesh,const GarmentContactSurface& body,std::span<const GarmentContactSurface> layers,
                        std::span<const char> pending,float tolerance,float lateTolerance=.001f) {
    std::vector<ActiveFace> active;
    std::vector<std::size_t> updated(mesh.Vertices.size(),1);
    Refinement state{mesh,body,layers,tolerance,tolerance,lateTolerance,std::vector<DepthBounds>(mesh.Triangles.size()),pending};
    std::vector<std::size_t> contacts;
    for (std::size_t i=0;i<pending.size();++i) {
        if (pending[i]) { contacts.push_back(i); }
        else { state.Depths[i].fill(std::numeric_limits<float>::infinity()); }
    }
    constexpr std::size_t block=64;
    active.resize(contacts.size());
    std::vector<float> peaks((contacts.size()+block-1)/block);
    RunJobs(peaks.size(),[&](std::size_t batch) {
        float peak=0;
        const auto end=std::min((batch+1)*block,contacts.size());
        for (auto i=batch*block;i<end;++i) {
            const auto id=contacts[i];
            const auto tri=mesh.Roots(mesh.Triangles[id]);
            auto& depths=state.Depths[id];
            for (std::size_t sample=0;sample<ContactSamples.size();++sample) {
                const auto point=BlendPoint(mesh.Position(tri[0]),mesh.Position(tri[1]),mesh.Position(tri[2]),ContactSamples[sample]);
                if (const auto hit=body.Penetration(point,std::numeric_limits<float>::infinity())) {
                    depths[sample]=hit->Depth;
                }
            }
            const auto maximum=std::ranges::max(depths);
            peak=std::max(peak,maximum);
            active[i]={tri,maximum<=tolerance ? 1u : 0u};
        }
        peaks[batch]=peak;
    });
    for (const auto peak:peaks) { state.Limit=std::max(state.Limit,peak); }
    if (state.Limit<=tolerance) { return; }
    if (!ParallelJobs || active.size()<64) {
        RefinePatch(state,active,updated);
        return;
    }

    // Two active triangles interact if moving their corners can change the
    // same incident face. Keep each connected patch in original solve order.
    std::vector<std::size_t> parent(active.size());
    std::iota(parent.begin(),parent.end(),0);
    const auto find=[&](std::size_t i) {
        while (parent[i]!=i) {
            parent[i]=parent[parent[i]];
            i=parent[i];
        }
        return i;
    };
    std::vector<std::size_t> owner(mesh.Triangles.size(),active.size());
    for (std::size_t i=0;i<active.size();++i) {
        for (const auto root:active[i].Roots) {
            for (const auto face:mesh.IncidentFaces[root]) {
                auto& other=owner[face];
                if (other==active.size()) { other=i; }
                else { parent[find(other)]=find(i); }
            }
        }
    }
    std::vector<std::vector<ActiveFace>> patches;
    std::vector<std::size_t> index(active.size(),active.size());
    for (std::size_t i=0;i<active.size();++i) {
        auto& patch=index[find(i)];
        if (patch==active.size()) {
            patch=patches.size();
            patches.emplace_back();
        }
        patches[patch].push_back(active[i]);
    }
    RunJobs(patches.size(),[&](std::size_t i){ RefinePatch(state,patches[i],updated); });
}

void ResolveLayerContacts(ContactMesh mesh, const GarmentContactSurface& layer,const WaistContact* waist,
                          std::span<char> pending,const GarmentContactSurface* footwearWearer) {
    const auto vertices=mesh.Vertices;
    std::vector<std::size_t> updated(vertices.size(),1), tested(mesh.Triangles.size());
    std::size_t revision=1;
    const float gap=waist ? waist->Clearance() : .002f;
    for (int pass=0;pass<(waist ? 16 : 10);++pass) {
        bool changed=false;
        for (std::size_t i=0;i<mesh.Triangles.size();++i) {
            const auto roots=mesh.Roots(mesh.Triangles[i]);
            if (tested[i]>=std::max({updated[roots[0]],updated[roots[1]],updated[roots[2]]})) { continue; }
            tested[i]=revision;
            const std::array points{ToPoint(vertices[roots[0]].Position),
                ToPoint(vertices[roots[1]].Position),ToPoint(vertices[roots[2]].Position)};
            auto shift=layer.SeparateOuterFace(points,gap);
            if (waist) {
                const auto center=BlendPoint(points[0],points[1],points[2],{1.f/3,1.f/3,1.f/3});
                const auto length=std::sqrt(DotVector(shift,shift));
                if (length==0) {
                    // Coplanar panels can flicker without a triangle crossing.
                    const auto patch=layer.NearestPatch(center,2*gap);
                    if (!patch) { continue; }
                    const auto outward=waist->Outward(center);
                    const auto alignment=DotVector(patch->Normal,outward);
                    const auto height=DotVector(SubtractVector(center,patch->Surface),patch->Normal);
                    if (alignment<=.35f || height>=gap) { continue; }
                    shift=ScaleVector(outward,(gap-height)/alignment);
                } else {
                    // Exit the entire fold along the lap when the hit is on
                    // its underside or another correction left it crossing.
                    const auto outward=waist->Outward(center);
                    if (pass>=2 || DotVector(shift,outward)<.4f*length) {
                        float distance=0;
                        for (auto p:points) {
                            distance=std::max(distance,layer.OutermostDistance(p,outward,.06f*waist->Scale()));
                        }
                        shift=ScaleVector(outward,std::clamp(distance+gap,1.5f*gap,.022f*waist->Scale()));
                    }
                }
            }
            if (DotVector(shift,shift)==0) { continue; }
            if (footwearWearer) {
                // A slanted boot shaft can send the cloth through the opposite shin.
                // Check the swept correction against the wearer before moving the fan.
                const float distance=std::sqrt(DotVector(shift,shift));
                shift=ScaleVector(shift,std::min(1.f,.012f/distance));
                for (int attempt=0;attempt<4;++attempt) {
                    const bool deepens=std::ranges::any_of(ContactSamples,[&](const auto& weights) {
                        const auto sample=BlendPoint(points[0],points[1],points[2],weights);
                        const auto next=footwearWearer->Penetration(AddVector(sample,shift),.12f,.002f);
                        if (!next) { return false; }
                        const auto initial=footwearWearer->Penetration(sample,.12f,.002f);
                        return !initial || next->Depth>initial->Depth+.001f;
                    });
                    if (!deepens) { break; }
                    shift=ScaleVector(shift,attempt==3 ? 0.f : .5f);
                }
                if (DotVector(shift,shift)==0) { continue; }
            }
            ++revision;
            for (const auto root:roots) {
                auto& v=vertices[root];
                const auto p=AddVector(ToPoint(v.Position),shift);
                v.Position={p.X,p.Y,p.Z};
                updated[root]=revision;
            }
            changed=true;
        }
        if (!changed) { break; }
    }
    if (!pending.empty() && revision>1) {
        for (std::size_t i=0;i<mesh.Triangles.size();++i) {
            const auto f=mesh.Roots(mesh.Triangles[i]);
            if (std::max({updated[f[0]],updated[f[1]],updated[f[2]]})>1) { pending[i]=true; }
        }
    }
    mesh.CopySeamPositions();
}

// Contact projection can put neighbouring corners on different sides of a
// fold. Relax only the remaining long edges, testing the entire welded fan
// before accepting each endpoint, including the midpoint of the shared edge.
void RelaxStrain(ContactMesh mesh,const GarmentContactSurface& body,
                 std::span<const GarmentContactSurface> layers,std::span<const StrainEdge> edges) {
    const auto withinExistingDepth=[&](Vec3 previous,Vec3 next) {
        if (!body.ContainsPoint(next)) { return true; }
        if (!body.ContainsPoint(previous)) { return false; }
        constexpr auto reach=std::numeric_limits<float>::infinity();
        const auto oldContact=body.Penetration(previous,reach);
        const auto newContact=body.Penetration(next,reach);
        // Keep shortening a fold that already has skin contact, provided the
        // same sample moves toward the surface and no clear sample enters it.
        return oldContact && newContact && newContact->Depth<=oldContact->Depth;
    };
    const auto clear=[&](std::uint32_t root,Vec3 next) {
        if (!withinExistingDepth(mesh.Position(root),next)) { return false; }
        for (const auto face:mesh.IncidentFaces[root]) {
            const auto tri=mesh.Roots(mesh.Triangles[face]);
            const auto at=[&](auto i){return i==root ? next : mesh.Position(i);};
            for (std::size_t k=3;k<ContactSamples.size();++k) {
                const auto& w=ContactSamples[k];
                if ((tri[0]!=root || !w[0]) && (tri[1]!=root || !w[1]) && (tri[2]!=root || !w[2])) { continue; }
                const auto candidate=BlendPoint(at(tri[0]),at(tri[1]),at(tri[2]),w);
                if (body.ContainsPoint(candidate) &&
                    !withinExistingDepth(BlendPoint(mesh.Position(tri[0]),mesh.Position(tri[1]),mesh.Position(tri[2]),w),
                                         candidate)) { return false; }
            }
        }
        return !BlockingNormal(mesh,layers,root,next);
    };
    bool changed=false;
    for (int pass=0;pass<8;++pass) {
        bool moved=false;
        for (const auto& [a,b,moveA,limit]:edges) {
            const auto edge=ToVector(mesh.Position(b))-ToVector(mesh.Position(a));
            if (edge.Dot(edge)<=limit*limit) { continue; }
            const auto shift=edge*(1-limit/edge.Length());
            const auto move=[&](auto root,double weight) {
                if (!weight) { return; }
                const auto p=ToVector(mesh.Position(root));
                auto delta=shift*weight;
                // Slide along the skin or an inner layer when a straight
                // shortening step would put the edge back through the wearer.
                for (int attempt=0;attempt<4;++attempt) {
                    const auto next=ToPoint((p+delta).Array());
                    if (clear(root,next)) {
                        mesh.Vertices[root].Position={next.X,next.Y,next.Z};
                        moved=true;
                        return;
                    }
                    if (const auto entry=body.FirstEntry(mesh.Position(root),next)) {
                        const auto n=ToVector(entry->Normal);
                        delta=delta-n*delta.Dot(n);
                    } else if (const auto n=BlockingNormal(mesh,layers,root,next)) {
                        delta=delta-*n*delta.Dot(*n);
                    } else { delta=delta*.5; }
                    if (delta.Length()<.00005) { break; }
                }
            };
            move(a,moveA);
            move(b,moveA-1);
        }
        if (!moved) { break; }
        changed=true;
    }
    if (changed) { mesh.CopySeamPositions(); }
}

void ResolveBoxContacts(ContactMesh mesh, std::span<const Vertex> previous, std::span<const Bounds> boxes, float thickness) {
    const auto vertices=mesh.Vertices;
    for (std::size_t i=0;i<vertices.size();++i) {
        auto& vertex=vertices[i];
        auto point=ToVector(ToPoint(vertex.Position));
        for (const auto& box : boxes) {
            if (!previous.empty()) {
                SweepBoxVertex(ToVector(ToPoint(previous[i].Position)),point,box,thickness);
            }
            ProjectBox(point,box,thickness);
        }
        vertex.Position=point.Array();
    }
    for (const auto& box : boxes) {
        // Projecting each vertex alone still allows fabric to cut across a seat edge.
        for (int pass=0;pass<4;++pass) {
            if (!ClearBoxFaces(mesh,box,thickness)) { break; }
        }
    }
}

} // namespace

void RefineClothBodyPatch(std::span<Vertex> vertices,std::span<const Triangle> triangles,
                          std::span<const std::uint32_t> seamRoots,
                          std::span<const std::vector<std::uint32_t>> incidentFaces,
                          const GarmentContactSurface& body,std::span<const char> pending,float tolerance) {
    RefineBodyContacts({vertices,triangles,seamRoots,incidentFaces},body,{},pending,tolerance,tolerance);
}

void ResolveClothMeshContacts(std::span<Vertex> vertices, std::span<const Vertex> previous,
                              std::span<const Triangle> triangles, std::span<const std::uint32_t> seamRoots,
                              std::span<const std::vector<std::uint32_t>> incidentFaces, std::span<const Bounds> boxes, float thickness,
                              const GarmentContactSurface* body, std::span<const GarmentContactSurface> innerLayers,
                              std::span<const StrainEdge> strainEdges,std::span<const WaistContact> waists,
                              std::size_t footwearLayers) {
    const ContactMesh mesh{vertices,triangles,seamRoots,incidentFaces};
    // Fabric thickness controls the initial fit. Resolve the remaining sampled
    // contacts to a fraction of that thickness, capped at 50 micrometres.
    const float tolerance=std::min(thickness*.02f,.00005f);
    std::vector<char> pending(body ? triangles.size() : 0);
    if (body) { ResolveBodyContacts(mesh,*body,std::clamp(thickness,.001f,.007f),pending,strainEdges); }
    for (std::size_t i=0;i<innerLayers.size();++i) {
        // Shoe layers, if present, precede the lower garments.
        const auto remaining=innerLayers.size()-i;
        ResolveLayerContacts(mesh,innerLayers[i],remaining<=waists.size() ? &waists[waists.size()-remaining] : nullptr,
                             pending,i<footwearLayers ? body : nullptr);
    }
    if (body && std::ranges::any_of(pending,[](char p){return p!=0;})) {
        RefineBodyContacts(mesh,*body,innerLayers,pending,tolerance);
        mesh.CopySeamPositions();
    }
    if (body && !strainEdges.empty()) { RelaxStrain(mesh,*body,innerLayers,strainEdges); }
    if (!boxes.empty()) { ResolveBoxContacts(mesh,previous,boxes,thickness); }
}

} // namespace lv::detail::cloth
