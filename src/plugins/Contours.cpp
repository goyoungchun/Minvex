#include <minvex/Visualization.h>
#include "GeometryInternal.h"
#include <set>

namespace lv {
namespace {
using namespace geometry;
using Index = std::uint32_t;
using Position = std::array<float,3>;

struct Field {
    const ScalarGrid& grid;
    float level;
    Field(const ScalarGrid& g, float iso) : grid(g), level(iso) {
        Require(g.Width>=2 && g.Height>=2 && g.Depth && g.Width<=MaxGridSamples/g.Height/g.Depth &&
                g.Width*g.Height*g.Depth==g.Values.size(),"Invalid grid shape or size.");
        Positive(g.Spacing.X);
        Positive(g.Spacing.Y);
        Positive(g.Spacing.Z);
        Require(std::isfinite(iso) && std::ranges::all_of(g.Values,[](float v){return std::isfinite(v);}),
                "Nonfinite scalar field.");
        (void)At(0).Float();
        (void)At(static_cast<Index>(g.Values.size()-1)).Float();
    }
    Point At(Index i) const {
        auto step=From(grid.Spacing);
        return From(grid.Origin)+Point{(i%grid.Width)*step.x,(i/grid.Width%grid.Height)*step.y,
                                       (i/grid.Width/grid.Height)*step.z};
    }
    // Always evaluate an edge in the same order, even in another cell.
    Position Cut(Index i, Index j) const {
        if (i>j) std::swap(i,j);
        const double a=grid.Values[i], b=grid.Values[j];
        auto p=At(i), q=At(j);
        auto v=(a==level ? p : b==level ? q : p+(q-p)*((level-a)/(b-a))).Float();
        return {v.X,v.Y,v.Z};
    }
};
}

std::vector<ContourSegment> MakeContours(const ScalarGrid& g, float level) {
    Require(g.Depth==1,"Contours require one XY layer.");
    Field f(g,level);
    std::set<std::array<Position,2>> segments;
    const auto triangle = [&](std::array<Index,3> face) {
        std::array<Position,2> cuts;
        unsigned n=0;
        for (unsigned i=0;i<3;++i) {
            auto a=face[i], b=face[(i+1)%3];
            if ((g.Values[a]<level)!=(g.Values[b]<level)) cuts[n++]=f.Cut(a,b);
        }
        if (n && cuts[0]!=cuts[1]) {
            if (cuts[1]<cuts[0]) std::swap(cuts[0],cuts[1]);
            segments.insert(cuts);
        }
    };
    const auto w=g.Width;
    for (Index y=0;y+1<g.Height;++y)
        for (Index x=0;x+1<w;++x) {
            auto a=y*w+x;
            triangle({a,a+1,a+w+1});
            triangle({a,a+w,a+w+1});
        }
    std::vector<ContourSegment> result;
    result.reserve(segments.size());
    for (auto& [a,b] : segments) result.push_back({From(a).Float(),From(b).Float()});
    return result;
}

std::optional<MeshData> MakeIsoSurface(const ScalarGrid& g, float level) {
    Require(g.Depth>=2,"Isosurfaces require a volume.");
    Field f(g,level);
    Builder out;
    // Six tetrahedra share a body diagonal. Adjacent cells choose identical face diagonals.
    const auto tetrahedron = [&](std::array<Index,4> ids) {
        Index low[4], high[4];
        unsigned l=0,h=0;
        for (auto id : ids) {
            if (g.Values[id]<level) low[l++]=id;
            else high[h++]=id;
        }
        if (!l || !h) return;
        auto direction=f.At(high[0])-f.At(low[0]);
        const auto face = [&](Point a, Point b, Point c) {
            auto normal=(b-a).Cross(c-a);
            if (!normal.Length()) return;
            if (normal.Dot(direction)<0) {
                std::swap(b,c);
                normal=normal*(-1);
            }
            auto i=out.Add(a,normal);
            out.Add(b,normal);
            out.Add(c,normal);
            out.Triangle(i,i+1,i+2);
        };
        auto cut=[&](unsigned i,unsigned j){return From(f.Cut(low[i],high[j]));};
        if (l==1) face(cut(0,0),cut(0,1),cut(0,2));
        else if (h==1) face(cut(0,0),cut(1,0),cut(2,0));
        else {
            auto a=cut(0,0), b=cut(0,1), c=cut(1,1), d=cut(1,0);
            face(a,b,c);
            face(a,c,d);
        }
    };
    const auto w=g.Width, layer=w*g.Height;
    const Index ring[]={1,1+w,w,w+layer,layer,1+layer};
    for (Index z=0;z+1<g.Depth;++z)
        for (Index y=0;y+1<g.Height;++y)
            for (Index x=0;x+1<w;++x) {
                auto a=z*layer+y*w+x;
                for (unsigned i=0;i<6;++i)
                    tetrahedron({a,a+ring[i],a+ring[(i+1)%6],a+layer+w+1});
            }
    if (out.mesh.Indices.empty()) return std::nullopt;
    return out.Finish();
}
} // namespace lv
