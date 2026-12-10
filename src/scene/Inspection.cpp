#include <minvex/Inspection.h>
#include "core/JsonFile.h"

#include <cmath>
#include <limits>

namespace lv {
namespace {
using Json = nlohmann::json;
constexpr std::size_t MaxViewBytes = 16*1024;

bool Finite(Vec3 v) { return std::isfinite(v.X) && std::isfinite(v.Y) && std::isfinite(v.Z); }
Json WriteVector(Vec3 v) { return Json::array({v.X,v.Y,v.Z}); }

float ReadFloat(const Json& value) {
    if (!value.is_number()) { throw std::invalid_argument("Expected a number in the inspection view."); }
    const auto number = value.get<double>();
    if (!std::isfinite(number) || std::abs(number) > std::numeric_limits<float>::max()) {
        throw std::invalid_argument("Inspection coordinates must be finite floats.");
    }
    return static_cast<float>(number);
}

Vec3 ReadVector(const Json& value) {
    if (!value.is_array() || value.size()!=3) { throw std::invalid_argument("Expected three inspection coordinates."); }
    return {ReadFloat(value[0]),ReadFloat(value[1]),ReadFloat(value[2])};
}

Json WriteCamera(const Camera& camera) {
    return {{"position",WriteVector(camera.Position)},{"target",WriteVector(camera.Target)},{"up",WriteVector(camera.Up)},
        {"projection",camera.Projection == CameraProjection::Perspective ? "perspective" : "orthographic"},
        {"fov",camera.VerticalFovRadians},{"orthographicHeight",camera.OrthographicHeight},
        {"near",camera.NearPlane},{"far",camera.FarPlane}};
}

void ReadCamera(Camera& camera,const Json& value) {
    const auto& projection=value.at("projection");
    if (projection!="perspective" && projection!="orthographic") { throw std::invalid_argument("Unknown inspection camera projection."); }
    camera.Projection=projection=="perspective" ? CameraProjection::Perspective : CameraProjection::Orthographic;
    camera.Position=ReadVector(value.at("position"));
    camera.Target=ReadVector(value.at("target"));
    camera.Up=ReadVector(value.at("up"));
    camera.VerticalFovRadians=ReadFloat(value.at("fov"));
    camera.OrthographicHeight=ReadFloat(value.at("orthographicHeight"));
    camera.NearPlane=ReadFloat(value.at("near"));
    camera.FarPlane=ReadFloat(value.at("far"));
}

Result<void> ViewError(const std::filesystem::path& path,ErrorCode code,std::string message) {
    return Result<void>::Failure({code,std::move(message),"Use an inspection sidecar for the same model and instance transform.",path});
}
}

AssemblyInspection::AssemblyInspection(Scene& scene,ObjectId object)
    : scene_(scene),object_(object),model_(scene.GetObject(object).Model) {
    if (!model_ || model_->Parts.empty()) { throw std::invalid_argument("Inspection requires a model with renderable parts."); }
}

const SceneObject& AssemblyInspection::Object() const {
    const auto& object=scene_.GetObject(object_);
    if (object.Model != model_) { throw std::logic_error("The inspected model changed. Bind inspection to the current model."); }
    return object;
}

std::string AssemblyInspection::PartName(std::size_t part) const {
    const auto& item=model_->Parts.at(part);
    if (item.Node != NoJoint && item.Node < model_->Nodes.size() && !model_->Nodes[item.Node].Name.empty()) {
        return model_->Nodes[item.Node].Name;
    }
    const auto& mesh=model_->Meshes.at(item.MeshIndex).Name;
    return mesh.empty() ? "Part "+std::to_string(part+1) : mesh;
}

void AssemblyInspection::Isolate(std::optional<std::size_t> part) {
    (void)Object();
    scene_.SetIsolatedPart(object_,part);
}

void AssemblyInspection::SetSection(std::optional<SectionPlane> plane) {
    (void)Object();
    scene_.SetSectionPlane(plane);
}

std::optional<SurfaceHit> AssemblyInspection::Pick(const Ray& ray) const {
    (void)Object();
    return scene_.PickSurface(ray,object_);
}

std::optional<SurfaceHit> AssemblyInspection::Measure(const Ray& ray) {
    auto hit=Pick(ray);
    if (hit) {
        if (pointCount_==points_.size()) { ClearMeasurement(); }
        points_[pointCount_++]=hit->Position;
    }
    return hit;
}

std::optional<double> AssemblyInspection::Distance() const noexcept {
    if (pointCount_!=2) { return std::nullopt; }
    const auto a=points_[0],b=points_[1];
    return std::hypot(double(a.X)-b.X,double(a.Y)-b.Y,double(a.Z)-b.Z);
}

InspectionView AssemblyInspection::Capture() const {
    return {scene_.MainCamera,Object().IsolatedPart,scene_.GetSectionPlane(),points_,pointCount_};
}

void AssemblyInspection::Restore(const InspectionView& view) {
    (void)Object();
    (void)view.CameraPose.ViewProjection(1);
    if (view.IsolatedPart && *view.IsolatedPart>=PartCount()) {
        throw std::invalid_argument("Inspection view refers to an unknown part.");
    }
    if (view.PointCount>view.Points.size()) { throw std::invalid_argument("Inspection view allows at most two points."); }
    for (std::size_t i=0;i<view.PointCount;++i) {
        if (!Finite(view.Points[i])) { throw std::invalid_argument("Inspection measurement points must be finite."); }
    }
    scene_.SetSectionPlane(view.Section);
    scene_.SetIsolatedPart(object_,view.IsolatedPart);
    scene_.MainCamera=view.CameraPose;
    points_=view.Points;
    pointCount_=view.PointCount;
}

Result<void> AssemblyInspection::Save(const std::filesystem::path& path) const {
    try {
        const auto view=Capture();
        (void)view.CameraPose.ViewProjection(1);
        if (!std::isfinite(view.CameraPose.VerticalFovRadians) || !std::isfinite(view.CameraPose.OrthographicHeight)) {
            return ViewError(path,ErrorCode::InvalidArgument,"The inspection camera contains an invalid lens value.");
        }
        if (!model_->ContentHash) { return ViewError(path,ErrorCode::UnsupportedFeature,"The model has no imported content identity."); }
        const auto destination=std::filesystem::weakly_canonical(path);
        const auto matches=[&](const std::filesystem::path& source) {
            if (source.empty()) { return false; }
            std::error_code error;
            return std::filesystem::weakly_canonical(source)==destination ||
                std::filesystem::equivalent(source,destination,error);
        };
        if (matches(model_->SourcePath)) { return ViewError(path,ErrorCode::InvalidArgument,"An inspection view cannot overwrite its model."); }
        for (const auto& dependency : model_->Dependencies) {
            if (matches(dependency)) { return ViewError(path,ErrorCode::InvalidArgument,"An inspection view cannot overwrite a model dependency."); }
        }
        Json root{{"format","MinvexInspection"},{"version",1},{"content",std::to_string(model_->ContentHash)},
            {"importVersion",model_->ImportVersion},{"modelTransform",scene_.GetWorldTransform(object_).Elements},
            {"camera",WriteCamera(view.CameraPose)},{"isolatedPart",nullptr},{"section",nullptr},{"points",Json::array()}};
        if (view.IsolatedPart) { root["isolatedPart"]=*view.IsolatedPart; }
        if (view.Section) {
            root["section"]={{"normal",WriteVector(view.Section->Normal)},{"offset",view.Section->Offset}};
        }
        for (const auto point : Points()) { root["points"].push_back(WriteVector(point)); }
        detail::WriteJsonFile(root,path,MaxViewBytes);
        return Result<void>::Success();
    } catch (const std::exception& error) {
        return ViewError(path,ErrorCode::SceneIo,error.what());
    }
}

Result<void> AssemblyInspection::Load(const std::filesystem::path& path) {
    try {
        auto view=Capture();
        const auto root=detail::ReadJsonFile(path,MaxViewBytes);
        if (root.at("format")!="MinvexInspection" || root.at("version")!=1) {
            throw std::invalid_argument("Unsupported inspection view format or version.");
        }
        const auto transform=scene_.GetWorldTransform(object_).Elements;
        const auto& savedTransform=root.at("modelTransform");
        if (!model_->ContentHash || root.at("content")!=std::to_string(model_->ContentHash) ||
            root.at("importVersion")!=model_->ImportVersion || !savedTransform.is_array() || savedTransform.size()!=transform.size()) {
            throw std::invalid_argument("The inspection view belongs to a different model.");
        }
        for (std::size_t i=0;i<transform.size();++i) {
            if (ReadFloat(savedTransform[i])!=transform[i]) {
                throw std::invalid_argument("The inspected instance transform has changed.");
            }
        }
        ReadCamera(view.CameraPose,root.at("camera"));
        const auto& isolated=root.at("isolatedPart");
        view.IsolatedPart.reset();
        if (!isolated.is_null()) {
            if (!isolated.is_number_unsigned() || isolated>=PartCount()) { throw std::invalid_argument("Unknown isolated part."); }
            view.IsolatedPart=isolated.get<std::size_t>();
        }
        const auto& section=root.at("section");
        view.Section.reset();
        if (!section.is_null()) {
            view.Section=SectionPlane{ReadVector(section.at("normal")),ReadFloat(section.at("offset"))};
        }
        const auto& points=root.at("points");
        if (!points.is_array() || points.size()>view.Points.size()) { throw std::invalid_argument("Invalid inspection point count."); }
        view.PointCount=points.size();
        for (std::size_t i=0;i<view.PointCount;++i) { view.Points[i]=ReadVector(points[i]); }
        Restore(view);
        return Result<void>::Success();
    } catch (const std::exception& error) {
        return ViewError(path,ErrorCode::InvalidData,error.what());
    }
}

} // namespace lv
