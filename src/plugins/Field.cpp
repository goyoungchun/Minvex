#include <minvex/Field.h>
#include "Document.h"
#include "GeometryInternal.h"
#include "VolumeInternal.h"

namespace lv {
namespace {
using namespace detail::document;
void Validate(const FieldFrame& f) {
    Check(f.Seconds>=0 && std::isfinite(f.Seconds),"Invalid time.");
    if (f.Quantity==FieldQuantity::Velocity) {
        Check(f.Values.empty() && f.Velocity.size()<=MaxVolumeSamples,"Expected velocity samples only.");
        detail::ValidateVolumeLayout({f.Width,f.Height,f.Depth,f.Origin,f.Spacing,{}},f.Velocity.size());
        for (auto v:f.Velocity) geometry::From(v).Float();
    } else {
        Check((f.Quantity==FieldQuantity::Temperature || f.Quantity==FieldQuantity::Concentration) &&
              f.Velocity.empty(),"Expected a scalar field.");
        ValidateVolume({f.Width,f.Height,f.Depth,f.Origin,f.Spacing,f.Values});
        for (float v:f.Values) Check(v>=0,"Negative absolute temperature or concentration.");
    }
}
}
ScalarGrid FieldFrame::Grid() const & {
    Check(Quantity!=FieldQuantity::Velocity,"Velocity is a vector quantity.");
    Validate(*this);
    return {Width,Height,Depth,Origin,Spacing,Values};
}
Result<FieldFrame> LoadField(const std::filesystem::path& path) {
    return File<FieldFrame>(path,[&] {
        auto doc=detail::ReadJsonFile(path,32*1024*1024);
        Keys(doc,{"format","version","quantity","unit","seconds","size","origin","spacing","samples"});
        Header(doc,"MinvexField");
        FieldFrame f;
        auto quantity=Name(doc.at("quantity")),unit=Name(doc.at("unit"));
        if (quantity=="temperature" && unit=="K") f.Quantity=FieldQuantity::Temperature;
        else if (quantity=="concentration" && unit=="kg/m3") f.Quantity=FieldQuantity::Concentration;
        else if (quantity=="velocity" && unit=="m/s") f.Quantity=FieldQuantity::Velocity;
        else throw std::invalid_argument("Unsupported field quantity or unit.");
        f.Seconds=Number(doc.at("seconds"));
        const auto& shape=doc.at("size");
        Check(shape.is_array() && shape.size()==3,"Expected three dimensions.");
        unsigned i=0;
        for (auto side:{&f.Width,&f.Height,&f.Depth}) {
            const auto& d=shape.at(i++);
            Check(d.is_number_unsigned() && d>=1 && d<=512,"Invalid grid dimension.");
            *side=d.get<unsigned>();
        }
        f.Origin=Point(doc.at("origin"));
        f.Spacing=Point(doc.at("spacing"));
        auto& samples=doc.at("samples");
        Check(samples.is_array() && samples.size()<=MaxVolumeSamples &&
              samples.size()==std::size_t(f.Width)*f.Height*f.Depth,"Invalid field size.");
        for (auto& v:samples) {
            if (f.Quantity==FieldQuantity::Velocity) f.Velocity.push_back(Point(v));
            else {
                double t=Number(v);
                Check(t>=0 && t<=std::numeric_limits<float>::max(),"Invalid sample.");
                f.Values.push_back(float(t));
            }
        }
        Validate(f);
        return Result<FieldFrame>::Success(std::move(f));
    });
}
std::vector<FieldVector> FlowVectors(const FieldFrame& f,unsigned stride) {
    Check(f.Quantity==FieldQuantity::Velocity && stride>0 && stride<=512,"Expected flow data and stride 1..512.");
    Validate(f);
    std::vector<FieldVector> out;
    for (unsigned z=0;z<f.Depth;z+=stride) for (unsigned y=0;y<f.Height;y+=stride)
        for (unsigned x=0;x<f.Width;x+=stride) {
            Check(out.size()<MaxFieldVectors,"Use a larger sampling stride.");
            out.push_back({{float(f.Origin.X+x*double(f.Spacing.X)),float(f.Origin.Y+y*double(f.Spacing.Y)),
                            float(f.Origin.Z+z*double(f.Spacing.Z))},
                          f.Velocity[x+f.Width*(y+f.Height*z)]});
        }
    return out;
}
FieldFrame Diffuse(const FieldFrame& f,double diffusivity,double seconds) {
    const auto g=f.Grid();
    Check(diffusivity>0 && std::isfinite(diffusivity) && seconds>0 &&
          std::isfinite(f.Seconds+seconds) && f.Seconds+seconds>f.Seconds,"Invalid diffusion coefficient or time.");
    const unsigned sides[]{g.Width,g.Height,g.Depth},strides[]{1,g.Width,g.Width*g.Height};
    const double dx[]{g.Spacing.X,g.Spacing.Y,g.Spacing.Z};
    double weights[3]{},sum=0;
    for (unsigned d=0;d<3;++d) if (sides[d]>1) {
        weights[d]=diffusivity*seconds/(dx[d]*dx[d]);
        sum+=weights[d];
    }
    Check(sum>0 && sum<=.5,"Unstable or empty diffusion step.");
    auto next=f;
    next.Seconds+=seconds;
    for (std::size_t i=0;i<f.Values.size();++i) {
        double v=(1-2*sum)*f.Values[i];
        bool fixed=false;
        for (unsigned d=0;d<3;++d) if (sides[d]>1) {
            const auto k=strides[d],p=unsigned(i/k)%sides[d];
            if (!p || p+1==sides[d]) { fixed=true; break; }
            v+=weights[d]*(double(f.Values[i-k])+f.Values[i+k]);
        }
        if (!fixed) next.Values[i]=float(v);
    }
    return next;
}
} // namespace lv
