#include <minvex/Volume.h>
#include "GeometryInternal.h"
#include "VolumeInternal.h"

namespace lv {
namespace {
using namespace geometry;
struct Layout {
    unsigned size[3], stride[3];
    double start[3], step[3];
    explicit Layout(const ScalarGrid& g):size{g.Width,g.Height,g.Depth},stride{1,g.Width,g.Width*g.Height},
        start{g.Origin.X,g.Origin.Y,g.Origin.Z}, step{g.Spacing.X,g.Spacing.Y,g.Spacing.Z} {}
    Point Vector(unsigned axis,double length) const {
        return {axis==0?length:0,axis==1?length:0,axis==2?length:0};
    }
};
VolumeImage Image(const ScalarGrid& g,VolumeAxis axis,unsigned slice,const ColorScale& scale,double extinction) {
    ValidateVolume(g);
    Layout l(g);
    const auto d=static_cast<unsigned>(axis);
    Require(d<3 && slice<l.size[d],"Invalid slice.");
    const unsigned u=d==0?2:0,v=d==1?2:1;
    const auto w=l.size[u], h=l.size[v];
    auto right=l.Vector(u,l.step[u]), down=l.Vector(v,-l.step[v]);
    auto origin=From(g.Origin)+l.Vector(d,slice*l.step[d])-down*(h-1);
    VolumeImage out{{int(w),int(h),{}},origin.Float(),right.Float(),down.Float()};
    auto& pixels=out.Image.Rgba;
    pixels.reserve(4*w*h);
    auto push=[&](double component) {
        pixels.push_back(static_cast<std::uint8_t>(std::lround(255*std::clamp(component,0.,1.))));
    };
    for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x) {
        const auto base=x*l.stride[u]+(h-1-y)*l.stride[v];
        if (extinction==0) {
            for (auto c:MapColor(g.Values[base+slice*l.stride[d]],scale)) push(c);
            continue;
        }
        double rgb[3]{}, opacity=0;
        for (unsigned k=0;k<l.size[d];++k) {
            const double sample=g.Values[base+k*l.stride[d]];
            const auto color=MapColor(sample,scale);
            const auto density=std::clamp((sample-scale.Minimum)/(scale.Maximum-scale.Minimum),0.,1.);
            if (!density || !color[3]) continue;
            const auto weight=(1-opacity)*-std::expm1(-extinction*l.step[d]*density*color[3]);
            for (int i=0;i<3;++i) rgb[i]+=color[i]*weight;
            opacity+=weight;
        }
        for (double c:rgb) push(opacity>0 ? c/opacity : 0.);
        push(opacity);
    }
    return out;
}
}
void detail::ValidateVolumeLayout(const ScalarGrid& g,std::size_t samples) {
    Layout l(g);
    for (unsigned i=0;i<3;++i) {
        Require(l.size[i]>=1 && l.size[i]<=512,"Volume side must be 1..512.");
        Positive(l.step[i]);
        l.Vector(i,l.start[i]-.5*l.step[i]).Float();
        l.Vector(i,l.start[i]+(l.size[i]-.5)*l.step[i]).Float();
    }
    Require(samples<=MaxVolumeSamples && samples==std::size_t(g.Width)*g.Height*g.Depth,
            "Invalid volume sample count.");
}
void ValidateVolume(const ScalarGrid& g) {
    detail::ValidateVolumeLayout(g,g.Values.size());
    for (float v:g.Values) Require(std::isfinite(v),"Nonfinite voxel.");
}
VolumeImage SliceVolume(const ScalarGrid& grid,VolumeAxis axis,unsigned index,const ColorScale& scale) {
    return Image(grid,axis,index,scale,0);
}
VolumeImage RenderVolume(const ScalarGrid& grid,VolumeAxis axis,double extinction,const ColorScale& scale) {
    Positive(extinction);
    return Image(grid,axis,0,scale,extinction);
}
std::optional<MeshData> MakeVoxelSurface(const ScalarGrid& grid,float threshold) {
    ValidateVolume(grid);
    Require(std::isfinite(threshold),"Invalid threshold.");
    Layout l(grid);
    Builder out;
    for (unsigned i=0;i<grid.Values.size();++i) {
        if (grid.Values[i]<threshold) continue;
        Point center=From(grid.Origin);
        for (unsigned d=0;d<3;++d) center=center+l.Vector(d,((i/l.stride[d])%l.size[d])*l.step[d]);
        for (unsigned d=0;d<3;++d) for (int sign:{-1,1}) {
            const auto p=(i/l.stride[d])%l.size[d];
            if ((sign<0 ? p>0 : p+1<l.size[d]) &&
                grid.Values[sign<0 ? i-l.stride[d] : i+l.stride[d]]>=threshold) continue;
            auto normal=l.Vector(d,sign);
            auto face=center+normal*(.5*l.step[d]);
            auto u=(d+1)%3, v=(d+2)%3;
            auto a=l.Vector(u,.5*l.step[u]), b=l.Vector(v,.5*sign*l.step[v]);
            auto k=out.Add(face-a-b,normal);
            out.Add(face+a-b,normal,1,0);
            out.Add(face+a+b,normal,1,1);
            out.Add(face-a+b,normal,0,1);
            out.Triangle(k,k+1,k+2);
            out.Triangle(k,k+2,k+3);
        }
    }
    if (out.mesh.Indices.empty()) return {};
    return out.Finish();
}
} // namespace lv
