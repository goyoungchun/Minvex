#include <minvex/Exchange.h>
#include "Document.h"
#include "GeometryInternal.h"

namespace lv {
namespace {
using namespace detail::document;

EngineeringPoint Coordinates(const Json& p) {
    Check(p.is_array() && p.size()==3,"Expected three coordinates.");
    return {Number(p[0]),Number(p[1]),Number(p[2])};
}

std::size_t Index(const Json& value, std::size_t end) {
    Check(value.is_number_unsigned() && value.get<std::uint64_t>()<end,"Invalid exchange index.");
    return value.get<std::size_t>();
}

ModelHandle Surface(const Json& source, const EngineeringPoint& origin, std::size_t& remaining) {
    const auto& points=source.at("vertices");
    const auto& indices=source.at("indices");
    Check(points.is_array() && points.size()>=3 && points.size()<=MaxGeometryVertices &&
          indices.is_array() && !indices.empty() && indices.size()%3==0 && indices.size()<=remaining,
          "Invalid triangle list or excessive exchange size.");
    remaining-=indices.size();
    std::vector<geometry::Point> vertices;
    vertices.reserve(points.size());
    for (const auto& p : points) {
        auto q=Coordinates(p);
        geometry::Point local{q[0]-origin[0],q[1]-origin[1],q[2]-origin[2]};
        // Match the positions actually used by the renderer.
        vertices.push_back(geometry::From(local.Float()));
    }
    geometry::Builder out;
    out.mesh.Vertices.reserve(indices.size());
    out.mesh.Indices.reserve(indices.size());
    const auto at=[&](std::size_t i){return vertices[Index(indices[i],vertices.size())];};
    for (std::size_t i=0;i<indices.size();i+=3) {
        auto a=at(i), b=at(i+1), c=at(i+2);
        auto n=(b-a).Cross(c-a);
        // Poles of trimmed surfaces can have duplicate triangle corners.
        if (n.Length()==0) continue;
        auto k=out.Add(a,n);
        out.Add(b,n);
        out.Add(c,n);
        out.Triangle(k,k+1,k+2);
    }
    Check(!out.mesh.Indices.empty(),"Part has no nondegenerate triangles.");
    MaterialAsset finish;
    finish.DoubleSided=true;
    finish.BaseColor={.45f,.59f,.7f,1};
    finish.Shading=ShadingModel::Pbr;
    finish.RoughnessFactor=.45f;
    finish.MetallicFactor=.15f;
    return MakeGeometryModel(out.Finish(),finish);
}
}

Result<EngineeringModel> LoadExchange(const std::filesystem::path& path, std::optional<EngineeringPoint> origin) {
    return File<EngineeringModel>(path,[&] {
        auto doc=detail::ReadJsonFile(path,64*1024*1024);
        Keys(doc,{"format","version","source","unit","metersPerUnit","nodes"});
        Header(doc,"MinvexExchange");
        EngineeringModel result;
        result.Source=Name(doc.at("source"));
        Check(result.Source=="IFC" || result.Source=="STEP" || result.Source=="IGES","Unknown exchange source.");
        result.Unit=Name(doc.at("unit"));
        result.MetersPerUnit=Number(doc.at("metersPerUnit"));
        Check(result.MetersPerUnit>0,"Invalid source length unit.");
        const auto& list=doc.at("nodes");
        Check(list.is_array() && !list.empty() && list.size()<=4096,"Expected 1..4096 nodes.");
        std::vector<unsigned> depths;
        std::size_t remaining=MaxGeometryVertices;
        for (const auto& src : list) {
            Keys(src,{"name","kind","parent","bounds","vertices","indices","radii"});
            auto& node=result.Nodes.emplace_back();
            node.Name=src.at("name").get<std::string>();
            Check(!node.Name.empty() && ValidText(node.Name,1024),"Invalid exchange name.");
            node.Kind=Name(src.at("kind"));
            if (!src.at("parent").is_null()) node.Parent=Index(src.at("parent"),depths.size());
            auto depth=node.Parent ? depths[*node.Parent]+1 : 1u;
            Check(depth<=128,"Exchange hierarchy too deep.");
            depths.push_back(depth);
            if (src.contains("bounds")) {
                const auto& bounds=src.at("bounds");
                Check(bounds.is_array() && bounds.size()==2,"Invalid part bounds.");
                node.BoundsMeters=EngineeringBounds{Coordinates(bounds[0]),Coordinates(bounds[1])};
                for (double d : node.BoundsMeters->Size()) Check(std::isfinite(d) && d>=0,"Invalid extent.");
            }
            if (src.contains("radii")) {
                Check(src.at("radii").is_array() && src.at("radii").size()<=65536,"Invalid cylinder list.");
                for (const auto& value : src.at("radii")) {
                    auto radius=Number(value);
                    Check(radius>0,"Invalid cylinder radius.");
                    node.CylinderRadiiMeters.push_back(radius);
                }
            }
            Check(src.contains("vertices")==src.contains("indices"),"Incomplete exchange mesh.");
            if (src.contains("vertices")) {
                Check(node.BoundsMeters.has_value() && node.Kind!="IfcOpeningElement","Invalid surface node.");
                if (!origin) origin=node.BoundsMeters->Min;
                node.Model=Surface(src,*origin,remaining);
            }
        }
        Check(remaining<MaxGeometryVertices,"No mesh in document.");
        result.OriginMeters=*origin;
        return Result<EngineeringModel>::Success(std::move(result));
    });
}

EngineeringInstance AddExchange(Scene& scene, const EngineeringModel& model, ObjectId parent) {
    Check(!model.Nodes.empty() && model.Nodes.size()<=4096,"Invalid node count.");
    EngineeringInstance result{scene.CreateObject(model.Source,parent),{}};
    try {
        result.Objects.reserve(model.Nodes.size());
        for (const auto& node : model.Nodes) {
            Check(!node.Parent || *node.Parent<result.Objects.size(),"Invalid parent.");
            const auto p=node.Parent ? result.Objects[*node.Parent] : result.Root;
            auto id=scene.CreateObject(node.Name,p);
            if (node.Model) scene.SetModel(id,node.Model);
            result.Objects.push_back(id);
        }
    } catch (...) {
        scene.RemoveObject(result.Root);
        throw;
    }
    return result;
}
} // namespace lv
