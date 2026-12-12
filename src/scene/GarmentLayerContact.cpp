#include "GarmentLayerContact.h"

#include <limits>
#include <numbers>

namespace lv::detail::cloth {

ShoeUpper::ShoeUpper(const MeshData& mesh,std::uint16_t joint) : Joint(joint) {
    Planes.push_back({0,0,std::numeric_limits<float>::lowest()});
    for (unsigned i=0;i<12;++i) {
        const float a=2*std::numbers::pi_v<float>*i/12;
        for (float slope:{.55f,1.5f,3.5f}) {
            Planes.push_back({slope*std::cos(a),slope*std::sin(a),std::numeric_limits<float>::lowest()});
        }
    }
    bool first=true;
    for (const auto& v:mesh.Vertices) {
        if (v.Joints[0]!=joint) { continue; }
        const auto p=ToPoint(v.Position);
        if (first) { Box={p,p}; first=false; }
        else { Include(Box,p); }
        for (auto& plane:Planes) {
            plane.Height=std::max(plane.Height,p.Y+plane.X*p.X+plane.Z*p.Z);
        }
    }
    Box=Expand(Box,.024f);
}

void ShoeUpper::SetPose(std::span<const Mat4> palette,const Mat4& world) {
    World=world*palette[Joint];
    Inverse=World.InverseAffine();
}

Vec3 ShoeUpper::Project(Vec3 point,float gap) const {
    const auto p=Inverse.TransformPoint(point);
    if (!Contains(Box,ToVector(p))) { return point; }
    const float dx=p.X-(Box.Min.X+Box.Max.X)*.5f;
    const float dz=p.Z-std::lerp(Box.Min.Z,Box.Max.Z,.32f);
    const float radius=std::max(.015f,std::hypot(dx,dz));
    const float sx=.55f*dx/radius,sz=.35f*dz/radius;
    float lift=std::numeric_limits<float>::max();
    for (const auto& plane:Planes) {
        const float depth=plane.Height+gap-p.Y-plane.X*p.X-plane.Z*p.Z;
        if (depth<=0) { return point; }
        const float along=1+plane.X*sx+plane.Z*sz;
        if (along>0) { lift=std::min(lift,depth/along); }
    }
    Vec3 projected{p.X+sx*lift,p.Y+lift,p.Z+sz*lift};
    // In a tall shaft the short exit is often through the sidewall.
    // Raising the cuff over the rim folds it back across the moving shin.
    if (Box.Max.Y-Box.Min.Y>.18f) {
        float distance=lift*std::hypot(1.f,sx,sz);
        for (const auto& plane:Planes) {
            if (plane.X*dx+plane.Z*dz<=0) { continue; }
            const float length=std::hypot(1.f,plane.X,plane.Z);
            const float depth=(plane.Height+gap*length-p.Y-plane.X*p.X-plane.Z*p.Z)/length;
            if (depth>=distance) { continue; }
            distance=depth;
            projected={p.X+plane.X*depth/length,p.Y+depth/length,p.Z+plane.Z*depth/length};
        }
    }
    return World.TransformPoint(projected);
}

double WaistContact::Slope(double forward) { return .42+.68*std::max(0.,forward); }


void WaistContact::CoverPanel(LapPoint a,LapPoint b,LapPoint c) {
    // Unwrap at the back seam before interpolating across a coarse panel.
    const auto wrap=[](double d) {
        // Input angles span one turn. At exactly half a turn keep the
        // original sign, as in remainder(d, LapSectors).
        return d>LapSectors*.5 ? d-LapSectors : d<-LapSectors*.5 ? d+LapSectors : d;
    };
    b.Angle=a.Angle+wrap(b.Angle-a.Angle);
    c.Angle=a.Angle+wrap(c.Angle-a.Angle);
    const auto bx=b.Angle-a.Angle,by=b.Row-a.Row,cx=c.Angle-a.Angle,cy=c.Row-a.Row;
    const auto det=bx*cy-by*cx;
    if (std::abs(det)<1e-8 || std::abs(b.Angle-c.Angle)>LapSectors*.5) { return; }
    const int left=static_cast<int>(std::ceil(std::min({a.Angle,b.Angle,c.Angle})));
    const int right=static_cast<int>(std::floor(std::max({a.Angle,b.Angle,c.Angle})));
    const int low=static_cast<int>(std::ceil(std::clamp(std::min({a.Row,b.Row,c.Row}),0.,double(LapRows))));
    const int high=static_cast<int>(std::floor(std::clamp(std::max({a.Row,b.Row,c.Row}),-1.,double(LapRows-1))));
    for (int row=low;row<=high;++row) {
        for (int i=left;i<=right;++i) {
            const double x=i-a.Angle,y=row-a.Row;
            const auto u=(x*cy-y*cx)/det,v=(bx*y-by*x)/det;
            if (u<0 || v<0 || u+v>1) { continue; }
            auto& radius=Lap[row][(i+LapSectors)%LapSectors];
            radius=std::max(radius,a.Radius+u*(b.Radius-a.Radius)+v*(c.Radius-a.Radius));
        }
    }
}

void WaistContact::FitLap(std::span<const LapPoint> points,std::span<const std::uint32_t> indices) {
    for (std::size_t i=0;i<indices.size();i+=3) {
        CoverPanel(points[indices[i]],points[indices[i+1]],points[indices[i+2]]);
    }
    auto samples=Lap;
    for (int row=0;row<LapRows;++row) {
        for (int i=0;i<LapSectors;++i) {
            samples[row][i]=std::max({Lap[row][i],Lap[row][(i+1)%LapSectors],Lap[row][(i+LapSectors-1)%LapSectors]});
        }
    }
    for (int row=0;row<LapRows;++row) {
        const auto& before=samples[std::max(row-1,0)];
        const auto& after=samples[std::min(row+1,LapRows-1)];
        for (int i=0;i<LapSectors;++i) {
            Lap[row][i]=std::max({before[i],samples[row][i],after[i]});
        }
    }
}

double WaistContact::Sector(Vector d) const {
    return (std::atan2(d.Dot(Front),d.Dot(Frame.Side))/(2*std::numbers::pi)+.5)*Sectors;
}

WaistContact::WaistContact(const ClothSurface& inner,std::span<const std::uint32_t> indices,Bounds region,
                           const WaistFrame& frame,double gap)
    : Region(region),Frame(frame),Front(frame.Side.Cross(frame.Up)),Gap(gap) {
    // Store only supports above the query height: a flared hem or a calf
    // well below a shirt must not determine the width of its waistband.
    Base=std::numeric_limits<double>::max();
    Top=-Base;
    for (const auto& v:inner.Vertices) {
        const auto y=(ToVector(ToPoint(v.Position))-Frame.Center).Dot(Frame.Up);
        Base=std::min(Base,y); Top=std::max(Top,y);
    }
    Step=std::max(.002,(Top-Base)/(Rows-1));
    std::vector<LapPoint> points;
    if (Settling()) {
        points.reserve(inner.Vertices.size());
        Lap.resize(LapRows);
        for (auto& ring:Lap) { ring.fill(-1); }
    }
    for (auto& row:Sections) { for (auto& sector:row) { sector.fill(-1e10); } }
    for (const auto& v:inner.Vertices) {
        const auto d=ToVector(ToPoint(v.Position))-Frame.Center;
        const double y=d.Dot(Frame.Up),r=(d-Frame.Up*y).Length();
        const int row=std::clamp(static_cast<int>((y-Base)/Step),0,Rows-1);
        const double u=Sector(d);
        if (!Lap.empty()) {
            const auto radial=d-Frame.Up*y;
            const auto h=(y-r*Slope(radial.Dot(Front)/std::max(r,MinLength)))/Frame.Scale;
            const auto angle=u*LapSectors/Sectors;
            points.push_back({angle-.5,(h+.65)/LapStep-.5,r});
            const int lapRow=static_cast<int>(std::floor((h+.65)/LapStep));
            if (lapRow>=0 && lapRow<LapRows) {
                auto& radius=Lap[lapRow][static_cast<int>(angle)%LapSectors];
                radius=std::max(radius,r);
            }
        }
        auto& section=Sections[row][static_cast<int>(u)%Sectors];
        for (unsigned j=0;j<Normals.size();++j) {
            section[j]=std::max(section[j],r*Normals[j][0]+y*Normals[j][1]);
        }
    }
    for (int row=Rows-1;row>=0;--row) {
        const auto samples=Sections[row];
        for (int i=0;i<Sectors;++i) {
            for (unsigned j=0;j<Normals.size();++j) {
                auto& value=Sections[row][i][j];
                for (int k:{-1,1}) { value=std::max(value,samples[(i+k+Sectors)%Sectors][j]); }
                if (row+1<Rows) { value=std::max(value,Sections[row+1][i][j]); }
            }
        }
    }
    // Keep the top rim in the field above the last occupied bin. The
    // vertical support plane then releases the shirt continuously.
    for (int row=1;row<Rows;++row) {
        for (int i=0;i<Sectors;++i) {
            if (Sections[row][i][0]<0) { Sections[row][i]=Sections[row-1][i]; }
        }
    }
    if (!Lap.empty()) { FitLap(points,indices); }
}

Vec3 WaistContact::Outward(Vec3 point) const {
    const auto d=ToVector(point)-Frame.Center;
    const auto radial=d-Frame.Up*d.Dot(Frame.Up);
    const auto along=radial*(1/std::max(radial.Length(),MinLength));
    const auto direction=along+Frame.Up*std::lerp(.25,Slope(along.Dot(Front)),Frame.Seated);
    return ToPoint((direction*(1/direction.Length())).Array());
}

Vec3 WaistContact::Project(Vec3 point,double hem,Vec3 guide) const {
    // Lap drape belongs to the torso hem. Sleeves at the same world
    // height use ordinary layer contact and keep following the arm.
    if (hem<=0) { return point; }
    auto p=ToVector(point);
    const double weight=hem*Frame.Seated;
    if (!Contains(Region,p) && !(weight>0 && Contains(Region,ToVector(guide)))) { return point; }
    // Above the actual inner rim there is no waistband support. Fade the
    // projected radial clearance there so it cannot inflate the abdomen.
    const double height=(p-Frame.Center).Dot(Frame.Up);
    const double padding=std::max(.008*Frame.Scale,Gap);
    const auto supportWeight=std::clamp((Top+2*padding-height)/padding,0.0,1.0);
    if (supportWeight<=0 && weight<=0) { return point; }
    if (weight>0) {
        // Use the panel's own skinned position to limit which part of the
        // lap it samples when a body contact displaces one corner far away.
        const auto offset=p-ToVector(guide);
        const auto keep=std::min(1.,.020*Frame.Scale/std::max(MinLength,offset.Length()));
        p=p-offset*((1-keep)*weight);
    }
    const auto delta=p-Frame.Center;
    const auto y=delta.Dot(Frame.Up);
    auto radial=delta-Frame.Up*y;
    const auto r=radial.Length();
    if (r<.001) { return point; }
    const auto u=Sector(delta);
    const auto i=static_cast<int>(u);
    const auto level=std::clamp((y-.009*Frame.Scale-Base)/Step,0.,double(Rows-1));
    const int row=static_cast<int>(level);
    double move=std::numeric_limits<double>::max();
    for (unsigned j=0;j<Normals.size();++j) {
        const auto [nx,ny]=Normals[j];
        const auto radius=[&](int h) {
            return std::lerp(Sections[h][i%Sectors][j],Sections[h][(i+1)%Sectors][j],u-i);
        };
        const auto extent=std::lerp(radius(row),radius(std::min(row+1,Rows-1)),level-row);
        const auto depth=extent+Gap-r*nx-y*ny;
        if (depth<=0) { move=0; break; }
        move=std::min(move,depth/(nx+.75*ny));
    }
    const auto cleared=p+(radial*(1/r)+Frame.Up*.75)*(move*supportWeight*std::min(1.,3*hem));
    if (Lap.empty() || weight<=0) { return ToPoint(cleared.Array()); }
    const auto slope=Slope(radial.Dot(Front)/r);
    const auto drop=.029*Frame.Scale;
    const auto angle=u*LapSectors/Sectors-.5;
    const int start=static_cast<int>(std::floor(angle));
    const auto sample=[&](int row,int sector) {
        const auto extent=Lap[row][(sector+LapSectors)%LapSectors];
        // At the open waistband smoothly release the drape constraint.
        return extent<0 ? r : extent+Gap;
    };
    const auto radius=[&](int row) {
        return std::lerp(sample(row,start),sample(row,start+1),angle-start);
    };
    // Sample the lap at the blended height. Blending two already projected
    // positions can cut straight through a fold as the knees rise.
    const auto base=cleared+(p-Frame.Up*drop-cleared)*weight;
    const auto along=radial*(1/r);
    const auto baseRadius=(base-Frame.Center).Dot(along);
    const auto levelLap=(((base-Frame.Center).Dot(Frame.Up)-baseRadius*slope)/Frame.Scale+.65)/LapStep-.5;
    if (levelLap<0 || levelLap>=LapRows-1) { return ToPoint(cleared.Array()); }
    const int lower=static_cast<int>(levelLap);
    const auto support=std::lerp(radius(lower),radius(lower+1),levelLap-lower);
    const auto shift=std::max(support-baseRadius,std::max(support-r,-.085*Frame.Scale)*weight);
    return ToPoint((base+(along+Frame.Up*slope)*shift).Array());
}

} // namespace lv::detail::cloth
