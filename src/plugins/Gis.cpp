#include <minvex/Gis.h>
#include "Document.h"
#include "GeometryInternal.h"
#include <numbers>

namespace lv {
namespace {
using namespace detail::document;
constexpr double Radius=6378137., Half=Radius*std::numbers::pi, Radians=std::numbers::pi/180;
constexpr double LatLimit=85.0511287798066;
void ValidatePosition(GeoPoint p) {
    Check(std::abs(p.Longitude)<=180 && std::abs(p.Latitude)<=90 && std::isfinite(p.Altitude),
          "Expected finite WGS84 longitude, latitude and altitude.");
}
unsigned Side(unsigned zoom) {
    Check(zoom<=22,"Expected tile zoom in [0,22].");
    return 1u<<zoom;
}
double Wrap(double x) {
    Check(std::isfinite(x),"Nonfinite projected position.");
    return std::abs(x)<=Half ? x : std::remainder(x,2*Half);
}

struct GeoReader {
    std::vector<GeoFeature> features;
    std::size_t count=0;
    GeoPoint Position(const Json& p) {
        Check(p.is_array() && (p.size()==2 || p.size()==3) && ++count<=262144,"Invalid or excessive coordinates.");
        GeoPoint result{Number(p[0]),Number(p[1]),p.size()==3?Number(p[2]):0};
        ValidatePosition(result);
        return result;
    }
    std::vector<GeoPoint> Line(const Json& line, bool ring) {
        Check(line.is_array() && line.size()>=(ring?4u:2u),"Invalid line or ring.");
        std::vector<GeoPoint> path;
        for (auto& p:line) path.push_back(Position(p));
        if (ring) Check(path.front()==path.back(),"Polygon ring must be closed.");
        return path;
    }
    void Shape(std::string_view type, const Json& coords, const std::string& name) {
        Check(features.size()<16384 && coords.is_array() && !coords.empty(),"Invalid or excessive features.");
        GeoFeature f{GeoShape::Point,name,{}};
        if (type=="Point") f.Paths.push_back({Position(coords)});
        else if (type=="LineString") {
            f.Shape=GeoShape::LineString;
            f.Paths.push_back(Line(coords,false));
        } else if (type=="Polygon") {
            f.Shape=GeoShape::Polygon;
            for (auto& ring:coords) f.Paths.push_back(Line(ring,true));
        } else throw std::invalid_argument("Unknown geometry type.");
        features.push_back(std::move(f));
    }
    void Read(const Json& obj, unsigned depth=0, std::string name={}) {
        Check(depth<=16 && obj.is_object() && !obj.contains("crs"),"Expected GeoJSON without custom CRS.");
        auto type=Name(obj.at("type"));
        if (type=="FeatureCollection" || type=="GeometryCollection") {
            const bool collection=type=="FeatureCollection";
            const auto& list=obj.at(collection?"features":"geometries");
            Check(list.is_array() && (!collection || depth==0),"Invalid collection.");
            for (const auto& item:list) {
                Check(item.is_object() && (item.at("type")=="Feature")==collection,"Invalid collection member.");
                Read(item,depth+1,name);
            }
        } else if (type=="Feature") {
            auto& props=obj.at("properties");
            Check(props.is_null() || props.is_object(),"Invalid properties.");
            if (props.contains("name") && !props.at("name").is_null()) {
                name=props.at("name").get<std::string>();
                Check(ValidText(name,1024),"Invalid feature name.");
            }
            auto& g=obj.at("geometry");
            if (!g.is_null()) {
                Check(g.is_object() && g.at("type")!="Feature","Invalid feature geometry.");
                Read(g,depth+1,std::move(name));
            }
        } else {
            const auto& coords=obj.at("coordinates");
            if (type=="MultiPoint" || type=="MultiLineString" || type=="MultiPolygon") {
                Check(coords.is_array(),"Expected multiple coordinates.");
                for (const auto& part:coords) Shape(std::string_view(type).substr(5),part,name);
            } else Shape(type,coords,name);
        }
    }
};
}

Result<std::vector<GeoFeature>> LoadGeoJson(const std::filesystem::path& path) {
    return File<std::vector<GeoFeature>>(path,[&] {
        GeoReader parser;
        parser.Read(detail::ReadJsonFile(path,16*1024*1024));
        return Result<std::vector<GeoFeature>>::Success(std::move(parser.features));
    });
}

MercatorPoint ProjectMercator(GeoPoint p) {
    ValidatePosition(p);
    Check(std::abs(p.Latitude)<=LatLimit,"Latitude outside the XYZ tile domain.");
    return {p.Longitude/180*Half,std::clamp(Radius*std::asinh(std::tan(p.Latitude*Radians)),-Half,Half),p.Altitude};
}
GeoPoint UnprojectMercator(MercatorPoint p) {
    Check(std::abs(p.East)<=Half && std::abs(p.North)<=Half && std::isfinite(p.Altitude),
          "Outside the projected map.");
    return {p.East/Half*180,std::atan(std::sinh(p.North/Radius))/Radians,p.Altitude};
}
MapFrame::MapFrame(GeoPoint origin) : origin_(ProjectMercator(origin)),scale_(std::cos(origin.Latitude*Radians)) {}
MapPosition MapFrame::Local(GeoPoint p) const {
    auto v=ProjectMercator(p);
    const auto y=v.Altitude-origin_.Altitude;
    Check(std::isfinite(y),"Altitude difference exceeds double range.");
    return {Wrap(v.East-origin_.East)*scale_,y,(origin_.North-v.North)*scale_};
}
GeoPoint MapFrame::Geographic(MapPosition p) const {
    Check(std::abs(p.X)<=Half*scale_,"Local position exceeds half the world.");
    return UnprojectMercator({Wrap(origin_.East+p.X/scale_),origin_.North-p.Z/scale_,origin_.Altitude+p.Y});
}
MapPosition MapFrame::Rebase(MapPosition p, const MapFrame& next) const {
    return next.Local(Geographic(p));
}

TileId TileAt(GeoPoint p,unsigned zoom) {
    const auto n=Side(zoom);
    const auto v=ProjectMercator(p);
    const auto index=[&](double axis) {
        double coordinate=(axis/Half+1)*.5*n;
        // Preserve exact grid lines after inverse projection and round-off.
        const auto nearest=std::round(coordinate);
        if (std::abs(coordinate-nearest)<=8*std::numeric_limits<double>::epsilon()*n) coordinate=nearest;
        return std::min(n-1,static_cast<unsigned>(coordinate));
    };
    return {index(v.East),index(-v.North),zoom};
}
TileBounds GetTileBounds(TileId id) {
    const auto n=Side(id.Zoom);
    Check(id.X<n && id.Y<n,"Tile outside the zoom level.");
    const auto edge=[&](unsigned i){return (2.*i/n-1)*Half;};
    return {UnprojectMercator({edge(id.X),-edge(id.Y),0}),UnprojectMercator({edge(id.X+1),-edge(id.Y+1),0})};
}

MapTile MakeMapTile(const MapFrame& frame, TileId id, ImageAsset image, std::string attribution, float y) {
    Check(ValidText(attribution,1024) && attribution.find_first_not_of(" \t\r\n")!=std::string::npos,
          "A tile requires source attribution.");
    Check(image.Width>0 && image.Width<=4096 && image.Width==image.Height &&
          image.Rgba.size()==std::size_t(image.Width)*image.Height*4,"Expected square RGBA8 tile.");
    auto bounds=GetTileBounds(id);
    auto nw=frame.Local(bounds.NorthWest), se=frame.Local(bounds.SouthEast);
    // Unwrap the whole tile consistently around its center, even at the antimeridian.
    const auto center=frame.Local({(bounds.NorthWest.Longitude+bounds.SouthEast.Longitude)*.5,0,0});
    const auto width=2*Half*std::cos(frame.Geographic({}).Latitude*Radians)/Side(id.Zoom);
    if (nw.X>=se.X || center.X<nw.X || center.X>se.X) {
        nw.X=center.X-width*.5;
        se.X=center.X+width*.5;
    }
    geometry::Builder out;
    const geometry::Point up{0,1,0};
    out.Add({nw.X,y,nw.Z},up,0,0);
    out.Add({nw.X,y,se.Z},up,0,1);
    out.Add({se.X,y,se.Z},up,1,1);
    out.Add({se.X,y,nw.Z},up,1,0);
    out.Triangle(0,1,2);
    out.Triangle(0,2,3);
    auto model=std::make_shared<ModelAsset>(*MakeGeometryModel(out.Finish()));
    model->Images.push_back(std::move(image));
    model->Textures.push_back({0,TextureWrap::ClampToEdge,TextureWrap::ClampToEdge});
    model->Materials[0].BaseColorTexture=0;
    model->Materials[0].Unlit=true;
    ValidateModel(*model);
    return {std::move(model),std::move(attribution)};
}
} // namespace lv
