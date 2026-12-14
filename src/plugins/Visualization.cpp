#include <minvex/Visualization.h>
#include "GeometryInternal.h"
#include "core/Utf8.h"
#include <iomanip>
#include <locale>
#include <sstream>

namespace lv {
namespace {
using namespace geometry;
void Validate(const ColorScale& s) {
    Positive(s.Maximum-s.Minimum);
    for (const auto& color : {s.Low,s.Middle,s.High,s.Missing})
        for (auto c : color) Require(c >= 0 && c <= 1,"Expected RGBA channels in [0,1].");
}
DataColor Sample(double value, const ColorScale& s) {
    if (std::isnan(value)) return s.Missing;
    Require(std::isfinite(value),"Infinite sample.");
    auto t = std::clamp((value-s.Minimum)/(s.Maximum-s.Minimum),0.,1.);
    const auto& a = t <= .5 ? s.Low : s.Middle;
    const auto& b = t <= .5 ? s.Middle : s.High;
    DataColor result;
    for (std::size_t i=0;i<4;++i) result[i] = std::lerp(a[i],b[i],float(t <= .5 ? t*2 : t*2-1));
    return result;
}
void Paint(Builder& out, std::size_t start, DataColor color) {
    for (auto i=start;i<out.mesh.Vertices.size();++i) out.mesh.Vertices[i].Color=color;
}
void Quad(Builder& out, Point a, Point b, Point c, Point d) {
    const auto normal = (b-a).Cross(c-a);
    auto i = out.Add(a,normal);
    out.Add(b,normal,1,0);
    out.Add(c,normal,1,1);
    out.Add(d,normal,0,1);
    out.Triangle(i,i+1,i+2);
    out.Triangle(i,i+2,i+3);
}
}

DataColor MapColor(double value, const ColorScale& scale) {
    Validate(scale);
    return Sample(value,scale);
}

std::vector<LegendEntry> ColorLegend(const ColorScale& scale, unsigned ticks) {
    Validate(scale);
    Require(ticks>=2 && ticks<=256,"Expected 2 to 256 ticks.");
    std::vector<LegendEntry> result;
    for (unsigned i=0;i<ticks;++i) {
        const auto v = std::lerp(scale.Minimum,scale.Maximum,double(i)/(ticks-1));
        result.push_back({v,Sample(v,scale)});
    }
    return result;
}

std::string FormatDataLabel(double value, std::string_view unit, unsigned decimals) {
    Require(decimals<=6 && unit.size()<=64 && unit.find('\0')==unit.npos && detail::ValidUtf8(unit) &&
            !std::isinf(value),"Invalid data label.");
    if (std::isnan(value)) return "N/A";
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    stream << std::fixed << std::setprecision(int(decimals)) << value;
    if (!unit.empty()) stream << ' ' << unit;
    return stream.str();
}

MeshData MakeHeatmap(std::span<const double> values, unsigned cols, const ColorScale& scale, float w, float h) {
    Validate(scale);
    Positive(w);
    Positive(h);
    Require(cols && !values.empty() && values.size()%cols==0 && values.size()<=MaxGeometryVertices/4,
            "Expected a rectangular heatmap within the vertex budget.");
    Builder out;
    for (std::size_t i=0;i<values.size();++i) {
        const double x=double(i%cols)*w, y=double(i/cols)*h;
        Quad(out,{x,y,0},{x+w,y,0},{x+w,y+h,0},{x,y+h,0});
        Paint(out,i*4,Sample(values[i],scale));
    }
    return out.Finish();
}

std::optional<MeshData> MakeBarChart(std::span<const double> values, const ColorScale& scale,
                                     float unitHeight, float depth, float pitch) {
    Validate(scale);
    Positive(unitHeight);
    Positive(pitch);
    Require(depth>=0 && std::isfinite(depth) && !values.empty() && values.size()<=MaxGeometryVertices/(depth ? 24 : 4),
            "Invalid chart depth or sample count.");
    Builder out;
    for (std::size_t i=0;i<values.size();++i) {
        if (std::isnan(values[i]) || values[i]==0) continue;
        const auto color=Sample(values[i],scale);
        const double x=double(i)*pitch, h=values[i]*unitHeight;
        const double l=x+.1*pitch, r=x+.9*pitch, b=std::min(0.,h), t=std::max(0.,h), z=depth*.5;
        auto start=out.mesh.Vertices.size();
        Quad(out,{l,b,z},{r,b,z},{r,t,z},{l,t,z});
        if (depth) {
            Quad(out,{r,b,-z},{l,b,-z},{l,t,-z},{r,t,-z});
            Quad(out,{l,b,-z},{l,b,z},{l,t,z},{l,t,-z});
            Quad(out,{r,b,z},{r,b,-z},{r,t,-z},{r,t,z});
            Quad(out,{l,t,z},{r,t,z},{r,t,-z},{l,t,-z});
            Quad(out,{l,b,-z},{r,b,-z},{r,b,z},{l,b,z});
        }
        Paint(out,start,color);
    }
    if (out.mesh.Indices.empty()) return std::nullopt;
    return out.Finish();
}

MeshData MakePointCloud(std::span<const CloudPoint> points, float radius, const ColorScale& scale) {
    Validate(scale);
    Positive(radius);
    Require(!points.empty() && points.size()<=MaxCloudPoints,"Invalid point count.");
    constexpr Point axes[] = {{1,0,0},{0,1,0},{-1,0,0},{0,-1,0},{0,0,1},{0,0,-1}};
    Builder out;
    out.mesh.Vertices.reserve(points.size()*6);
    out.mesh.Indices.reserve(points.size()*24);
    for (auto& point : points) {
        const auto center=From(point.Position);
        const auto base=static_cast<std::uint32_t>(out.mesh.Vertices.size());
        for (auto axis : axes) out.Add(center+axis*radius,axis);
        Paint(out,base,Sample(point.Value,scale));
        for (unsigned j=0;j<4;++j) {
            out.Triangle(base+4,base+j,base+(j+1)%4);
            out.Triangle(base+5,base+(j+1)%4,base+j);
        }
    }
    return out.Finish();
}

std::optional<MeshData> MakeVectorField(std::span<const FieldVector> vectors, float lengthScale,
                                        const ColorScale& scale) {
    Validate(scale);
    Positive(lengthScale);
    Require(!vectors.empty() && vectors.size()<=MaxFieldVectors,"Invalid vector count.");
    Builder out;
    for (auto& vector : vectors) {
        const auto start=out.mesh.Vertices.size();
        const Point p=From(vector.Origin), d=From(vector.Direction);
        (void)p.Float();
        const auto magnitude=d.Length();
        if (magnitude==0) continue;
        const auto n=d.Unit(), u=n.Cross(std::abs(n.x)<.9 ? Point{1,0,0} : Point{0,1,0}).Unit(), v=n.Cross(u);
        const auto length=magnitude*lengthScale;
        const Point tip=p+d*lengthScale, neck=p+d*(lengthScale*.7);
        const Point offsets[]={u,v,u*(-1),v*(-1)};
        for (unsigned j=0;j<4;++j) {
            auto a=offsets[j]*length,b=offsets[(j+1)%4]*length;
            Quad(out,p+a*.04,p+b*.04,neck+b*.04,neck+a*.04);
            Quad(out,neck+a*.04,neck+b*.04,neck+b*.115,neck+a*.115);
            auto left=neck+a*.115, right=neck+b*.115;
            auto normal=(right-left).Cross(tip-left);
            auto k=out.Add(left,normal);
            out.Add(right,normal);
            out.Add(tip,normal);
            out.Triangle(k,k+1,k+2);
        }
        Quad(out,p+u*(length*.04),p-v*(length*.04),p-u*(length*.04),p+v*(length*.04));
        Paint(out,start,Sample(magnitude,scale));
    }
    if (out.mesh.Indices.empty()) return std::nullopt;
    return out.Finish();
}

MeshData MakeTrajectory(std::span<const Vec3> samples, float radius, const ColorScale& scale, unsigned sides) {
    Validate(scale);
    auto mesh=MakeTube(samples,radius,sides);
    // V is normalized arc length on the tube wall. The two caps use planar UVs.
    const auto wall=samples.size()*(sides+1);
    for (std::size_t i=0;i<mesh.Vertices.size();++i) {
        auto& v=mesh.Vertices[i];
        double t=i<wall ? v.TexCoord[1] : double(i>=wall+sides+2);
        v.Color=Sample(std::lerp(scale.Minimum,scale.Maximum,t),scale);
    }
    return mesh;
}
} // namespace lv
