#include <minvex/Scene.h>
#include <minvex/Human.h>
#include <minvex/Garment.h>
#include "core/Utf8.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <numbers>
#include <unordered_set>
#include <type_traits>

namespace lv {
namespace {
std::atomic<ObjectId> nextObjectId{1};

bool ValidUserText(std::string_view value, std::size_t maxBytes) noexcept {
    return value.size() <= maxBytes && value.find('\0') == std::string_view::npos && detail::ValidUtf8(value);
}
}

Mat4 Camera::ViewProjection(float aspect) const {
    Cinematic.Validate();
    const auto result=ProjectionMatrix(aspect) * Mat4::LookAt(Position, Target, Up);
    for (auto value:result.Elements) {if (!std::isfinite(value)) {throw std::invalid_argument("Camera matrix exceeds the supported numeric range.");}}return result;
}
Mat4 Camera::ProjectionMatrix(float aspect) const {
    if (!std::isfinite(OrthographicHeight) || OrthographicHeight <= 0 || !std::isfinite(VerticalFovRadians) || VerticalFovRadians <= 0 || VerticalFovRadians >= std::numbers::pi_v<float>) {throw std::invalid_argument("Camera requires a positive orthographic height and 0 < FOV < pi.");}
    if (Projection == CameraProjection::Perspective) {return Mat4::Perspective(VerticalFovRadians,aspect,NearPlane,FarPlane);}
    if (Projection == CameraProjection::Orthographic) {return Mat4::Orthographic(OrthographicHeight*aspect,OrthographicHeight,NearPlane,FarPlane);}
    throw std::invalid_argument("Unknown camera projection.");
}

Camera MakeCameraView(Camera camera, CameraView view) {
    (void)camera.ViewProjection(1);
    Vec3 direction;
    camera.Up = {0, 1, 0};
    switch (view) {
    case CameraView::Perspective: direction = {2, 1.5f, 2}; break;
    case CameraView::Front: direction = {0, 0, 1}; break;
    case CameraView::Back: direction = {0, 0, -1}; break;
    case CameraView::Left: direction = {-1, 0, 0}; break;
    case CameraView::Right: direction = {1, 0, 0}; break;
    case CameraView::Top: direction = {0, 1, 0}; camera.Up = {0, 0, -1}; break;
    case CameraView::Bottom: direction = {0, -1, 0}; camera.Up = {0, 0, 1}; break;
    default: throw std::invalid_argument("Unknown camera view.");
    }

    const double previousDistance = std::hypot(double(camera.Position.X) - camera.Target.X,
        double(camera.Position.Y) - camera.Target.Y, double(camera.Position.Z) - camera.Target.Z);
    const double perspectiveSpan = 2 * std::tan(double(camera.VerticalFovRadians) / 2);
    const auto nextProjection = view == CameraView::Perspective ? CameraProjection::Perspective : CameraProjection::Orthographic;
    double distance = previousDistance;
    if (nextProjection != camera.Projection) {
        if (nextProjection == CameraProjection::Orthographic) {
            camera.OrthographicHeight = static_cast<float>(previousDistance * perspectiveSpan);
        } else {
            distance = camera.OrthographicHeight / perspectiveSpan;
            const double delta = distance - previousDistance;
            camera.NearPlane = static_cast<float>(std::max(distance * .0001, camera.NearPlane + delta));
            camera.FarPlane = static_cast<float>(std::max(distance * 2, camera.FarPlane + delta));
        }
        camera.Projection = nextProjection;
    }
    const double scale = distance / std::hypot(double(direction.X), double(direction.Y), double(direction.Z));
    camera.Position = {static_cast<float>(camera.Target.X + direction.X * scale),
        static_cast<float>(camera.Target.Y + direction.Y * scale), static_cast<float>(camera.Target.Z + direction.Z * scale)};
    (void)camera.ViewProjection(1);
    return camera;
}

void DirectionalLight::Validate() const {
    const double length = std::hypot(double(Direction.X), double(Direction.Y), double(Direction.Z));
    if (!std::isfinite(length) || length == 0 || !std::isfinite(Intensity) || Intensity < 0 ||
        !std::isfinite(Ambient) || Ambient < 0 || !std::isfinite(Color.X) || !std::isfinite(Color.Y) ||
        !std::isfinite(Color.Z) || Color.X < 0 || Color.Y < 0 || Color.Z < 0) {
        throw std::invalid_argument("Directional light requires a finite nonzero direction and nonnegative color/intensity/ambient.");
    }
}

ObjectId Scene::CreateObject(std::string name, ObjectId parent) {
    if (parent) { (void)GetObject(parent); }
    const auto id = nextObjectId.fetch_add(1);
    SceneObject object;
    object.Id = id;
    object.Name = std::move(name);
    object.Parent = parent;
    order_.push_back(id);
    try { objects_.emplace(id, std::move(object)); }
    catch (...) { order_.pop_back(); throw; }
    return id;
}

void PointLight::Validate() const {
    if (!std::isfinite(Position.X) || !std::isfinite(Position.Y) || !std::isfinite(Position.Z) || !std::isfinite(Color.X) || !std::isfinite(Color.Y) || !std::isfinite(Color.Z) || Color.X < 0 || Color.Y < 0 || Color.Z < 0 || !std::isfinite(Intensity) || Intensity < 0 || !std::isfinite(Range) || Range <= 0) {throw std::invalid_argument("Local lights require finite position, nonnegative color/intensity and positive range.");}
    Shadow.Validate(Range);
}
void AmbientLight::Validate() const {
    if (!std::isfinite(Intensity)||Intensity<0||!std::isfinite(Color.X)||!std::isfinite(Color.Y)||!std::isfinite(Color.Z)||Color.X<0||Color.Y<0||Color.Z<0) {throw std::invalid_argument("Ambient light requires finite nonnegative color and intensity.");}
}
void LocalShadowSettings::Validate(float range) const {
    if ((Filter!=LocalShadowFilter::Hard&&Filter!=LocalShadowFilter::Pcf)||!std::isfinite(NearPlane)||NearPlane<=0||!std::isfinite(DepthBias)||DepthBias<0||!std::isfinite(SlopeBias)||SlopeBias<0||(Enabled&&NearPlane>=range)) {throw std::invalid_argument("Local shadows require a known filter, 0 < near < range and nonnegative finite world-space biases.");}
}
void SpotLight::Validate() const {
    PointLight{Position,Color,Intensity,Range}.Validate();const auto length=std::hypot(double(Direction.X),double(Direction.Y),double(Direction.Z));
    if (!std::isfinite(length) || length == 0 || !std::isfinite(InnerConeRadians) || !std::isfinite(OuterConeRadians) || InnerConeRadians < 0 || InnerConeRadians > OuterConeRadians || OuterConeRadians <= 0 || OuterConeRadians >= 1.570796327f) {throw std::invalid_argument("Spot lights require nonzero direction and 0 <= inner <= outer < pi/2 (outer > 0).");}
    Shadow.Validate(Range);
}
void RectLight::Validate() const {
    PointLight{Position,Color,Intensity,Range}.Validate();
    const double d=std::hypot(double(Direction.X),double(Direction.Y),double(Direction.Z)),u=std::hypot(double(Up.X),double(Up.Y),double(Up.Z));
    const double x=double(Direction.Y)*Up.Z-double(Direction.Z)*Up.Y,y=double(Direction.Z)*Up.X-double(Direction.X)*Up.Z,z=double(Direction.X)*Up.Y-double(Direction.Y)*Up.X;
    if (!std::isfinite(d)||!std::isfinite(u)||d==0||u==0||std::hypot(x,y,z)<=d*u*1e-6||!std::isfinite(Width)||!std::isfinite(Height)||Width<=0||Height<=0||Width>1e6f||Height>1e6f) {throw std::invalid_argument("Rect lights require independent finite direction/up vectors and dimensions in (0, 1000000].");}
}
void Scene::ValidateLighting() const {
    if (LocalShadowResolution!=128&&LocalShadowResolution!=256&&LocalShadowResolution!=512&&LocalShadowResolution!=1024) {throw std::invalid_argument("Local shadow resolution must be 128, 256, 512 or 1024.");}
    Sun.Validate();Ambient.Validate();if (PointLights.size()+SpotLights.size()+RectLights.size()>MaxLocalLights||RectLights.size()>MaxRectLights) {throw std::invalid_argument("A Scene supports at most 8 local lights, including at most 4 rectangle lights.");}
    std::size_t shadows=0;for (const auto& l:PointLights) {l.Validate();shadows+=l.Shadow.Enabled;}for (const auto& l:SpotLights) {l.Validate();shadows+=l.Shadow.Enabled;}for (const auto& l:RectLights) {l.Validate();}
    if (shadows>MaxShadowedLocalLights) {throw std::invalid_argument("A Scene supports at most 4 shadowed local lights.");}
}

ObjectId Scene::AddModel(ModelHandle model, const Transform& transform, ObjectId parent) {
    if (!model) { throw std::invalid_argument("AddModel requires a nonempty model handle."); }
    (void)transform.Matrix().NormalMatrix();
    AnimationPlayer animation; animation.Bind(model);
    const auto utf8Name = model->SourcePath.stem().generic_u8string();
    std::shared_ptr<detail::ClothInstance> fabric;
    if (const auto& garment = model->Garment) {
        if (parent && GetObject(parent).Model != garment->Body) {
            throw std::invalid_argument("The garment was fitted to a different human model.");
        }
        if (garment->UsesCloth) {
            if (cloths_.size() == MaxClothInstances) { throw std::invalid_argument("Scene cloth instance limit exceeded."); }
            const auto world = parent ? GetWorldTransform(parent)*transform.Matrix() : transform.Matrix();
            const auto pose=parent && garment->SimulationMesh ? std::optional{EvaluatePose(parent)} : std::nullopt;
            fabric = PrepareCloth(model,world,garment->Pins,garment->Fabric,pose ? &*pose : nullptr);
        }
    }
    const auto id = CreateObject(model->Human ? HumanModelName(model->Human->Preset) :
        model->Garment ? GarmentName(model->Garment->Spec.Style) : std::string(utf8Name.begin(), utf8Name.end()), parent);
    if (fabric) {
        try { cloths_.emplace(id,std::move(fabric)); }
        catch (...) { RemoveObject(id); throw; }
    }
    if (model->Garment && model->Garment->Spec.Style==GarmentStyle::Handbag) {
        try { handbags_.try_emplace(id); }
        catch (...) { RemoveObject(id); throw; }
    }
    auto& object = objects_.at(id);
    object.LocalTransform = transform;
    object.Model = std::move(model);
    object.Animation = std::move(animation);
    return id;
}

const SceneObject& Scene::GetObject(ObjectId id) const {
    const auto found = objects_.find(id);
    if (found == objects_.end()) { throw std::invalid_argument("Object handle does not belong to this Scene or was removed."); }
    return found->second;
}

bool Scene::Contains(ObjectId id) const noexcept { return objects_.contains(id); }

void Scene::SetName(ObjectId id, std::string name) { (void)GetObject(id); objects_.at(id).Name = std::move(name); }

void Scene::SetUserKey(ObjectId id, std::string key) {
    const auto& object = GetObject(id);
    if (!ValidUserText(key, MaxSceneUserKeyBytes)) { throw std::invalid_argument("Invalid Scene user key."); }
    if (object.UserKey == key) { return; }
    if (!key.empty() && !userKeys_.try_emplace(key, id).second) { throw std::invalid_argument("Scene user key already exists."); }
    if (!object.UserKey.empty()) { userKeys_.erase(object.UserKey); }
    objects_.at(id).UserKey = std::move(key);
}

ObjectId Scene::FindObjectByUserKey(std::string_view key) const noexcept {
    const auto found = userKeys_.find(key);
    return found == userKeys_.end() ? NoObject : found->second;
}

void Scene::SetUserMetadata(ObjectId id, std::string key, std::optional<std::string> value) {
    (void)GetObject(id);
    if (key.empty() || !ValidUserText(key, MaxSceneUserKeyBytes) || (value && !ValidUserText(*value, MaxSceneMetadataValueBytes))) {
        throw std::invalid_argument("Invalid Scene metadata key or value.");
    }
    auto& metadata = objects_.at(id).UserMetadata;
    if (!value) { metadata.erase(key); return; }
    if (metadata.size() >= MaxSceneObjectMetadataEntries && !metadata.contains(key)) {
        throw std::length_error("Scene object metadata entry limit exceeded.");
    }
    metadata.insert_or_assign(std::move(key), std::move(*value));
}

void Scene::SetEnvironmentPanorama(EnvironmentPanorama panorama) {
    if (!panorama.Image) { panorama_ = {}; return; }
    const auto& image = *panorama.Image;
    if (image.Width < 2 || image.Width > 8192 || image.Height != image.Width / 2 || image.Width % 2 != 0 ||
        image.Rgba.size() != static_cast<std::size_t>(image.Width) * image.Height * 4 ||
        !std::isfinite(panorama.RotationRadians) || !std::isfinite(panorama.Intensity) ||
        panorama.Intensity < 0 || panorama.Intensity > 16) {
        throw std::invalid_argument("Invalid equirectangular environment panorama.");
    }
    panorama.RotationRadians = std::remainder(panorama.RotationRadians, 2 * std::numbers::pi_v<float>);
    panorama_ = std::move(panorama);
}

void Scene::SetEnvironmentLighting(EnvironmentLighting lighting) {
    if ((lighting.Studio && lighting.Map) || !std::isfinite(lighting.RotationRadians) ||
        !std::isfinite(lighting.Intensity) || lighting.Intensity < 0 || lighting.Intensity > 16) {
        throw std::invalid_argument("Choose one environment source, a finite rotation, and intensity in [0,16].");
    }
    environmentLighting_ = std::move(lighting);
}

void AtmosphereSky::Validate() const {
    const auto inRange = [](float value, float low, float high) { return value >= low && value <= high; };
    const auto moonLength = std::hypot(double(MoonDirection.X), double(MoonDirection.Y), double(MoonDirection.Z));
    if (!inRange(GroundLevelMeters, -1e6f, 1e6f) || !inRange(Haze, 0, 1) ||
        !inRange(Exposure, .05f, 8) || !std::isfinite(moonLength) || moonLength == 0 ||
        !inRange(MoonAngularDiameterDegrees, .1f, 6) || !inRange(MoonPhase, 0, 1) ||
        !inRange(StarsIntensity, 0, 2) || !inRange(ReflectionIntensity, 0, 4)) {
        throw std::invalid_argument("Invalid atmosphere exposure, ground level, haze, Moon or stars.");
    }
    if (!inRange(Clouds.Coverage, 0, 1) || !inRange(Clouds.Density, 0, 3) ||
        !inRange(Clouds.BaseHeightMeters, 40, 15000) || !inRange(Clouds.ThicknessMeters, 100, 8000) ||
        !inRange(Clouds.ScaleMeters, 50, 20000) || !inRange(Clouds.WindMetersPerSecond[0], -60, 60) ||
        !inRange(Clouds.WindMetersPerSecond[1], -60, 60) || !inRange(Clouds.TimeSeconds, 0, 86400) ||
        !inRange(Clouds.ShadowStrength, 0, 1) ||
        (Clouds.Mode != CloudRenderMode::Auto && Clouds.Mode != CloudRenderMode::Skybox &&
         Clouds.Mode != CloudRenderMode::Volumetric)) {
        throw std::invalid_argument("Invalid volumetric cloud coverage, density, layer geometry, wind or time.");
    }
}

void Scene::SetAtmosphereSky(std::optional<AtmosphereSky> sky) {
    if (sky) { sky->Validate(); }
    atmosphereSky_ = std::move(sky);
}

void Scene::SetAtmospherePreset(AtmospherePreset preset) {
    AtmosphereSky sky;
    switch (preset) {
    case AtmospherePreset::Day:
        Sun = {{.38f, -.57f, .73f}, {1, .95f, .86f}, 2.1f, .18f};
        Ambient = {{.54f, .68f, 1}, .21f};
        break;
    case AtmospherePreset::GoldenHour:
        Sun = {{.56f, -.105f, .82f}, {1, .61f, .33f}, 1.65f, .15f};
        Ambient = {{.61f, .68f, 1}, .16f};
        sky.Haze = .42f;
        sky.Clouds.Coverage = .44f;
        break;
    case AtmospherePreset::Night:
        Sun = {{-.33f, .39f, -.86f}, {1, .83f, .64f}, 0, .025f};
        Ambient = {{.38f, .52f, 1}, .07f};
        sky.MoonAngularDiameterDegrees = 1.1f;
        sky.Clouds.Coverage = .32f;
        sky.StarsIntensity = 1;
        break;
    default:
        throw std::invalid_argument("Unknown atmosphere preset.");
    }
    SetAtmosphereSky(sky);
}

void Scene::AdvanceAtmosphere(double deltaSeconds) {
    if (!std::isfinite(deltaSeconds) || deltaSeconds < 0) {
        throw std::invalid_argument("The atmosphere step must be finite and nonnegative.");
    }
    if (!atmosphereSky_ || deltaSeconds == 0) { return; }
    auto& cloud = atmosphereSky_->Clouds;
    if (cloud.Animate && cloud.Coverage > 0 && cloud.Density > 0 &&
        (cloud.WindMetersPerSecond[0] != 0 || cloud.WindMetersPerSecond[1] != 0)) {
        cloud.TimeSeconds = static_cast<float>(std::fmod(cloud.TimeSeconds + deltaSeconds,86400.0));
    }
}

void WaterSurface::Validate() const {
    const auto range=[](float v,float low,float high) {return v>=low && v<=high;};
    const auto vector=[&](Vec3 v,float low,float high) {
        return range(v.X,low,high) && range(v.Y,low,high) && range(v.Z,low,high);
    };
    if (!vector(Center,-1e6f,1e6f) || !range(HalfSizeMeters[0],.1f,10000) || !range(HalfSizeMeters[1],.1f,10000) ||
        !vector(ShallowColor,0,1) || !vector(DeepColor,0,1) || !range(ClarityMeters,.1f,100) ||
        !range(RippleStrength,0,1) || !range(TimeSeconds,0,1024)) {
        throw std::invalid_argument("Invalid water surface size, position, color, clarity or ripple settings.");
    }
}

void Scene::SetWaterSurface(std::optional<WaterSurface> water) {
    if (water) { water->Validate(); }
    water_=std::move(water);
}

void Scene::AdvanceWater(double deltaSeconds) {
    if (!std::isfinite(deltaSeconds) || deltaSeconds<0) {
        throw std::invalid_argument("The water step must be finite and nonnegative.");
    }
    if (water_ && water_->Animate && water_->RippleStrength>0 && deltaSeconds>0) {
        water_->TimeSeconds=static_cast<float>(std::fmod(water_->TimeSeconds+deltaSeconds,1024.0));
    }
}

void Scene::SetParent(ObjectId id, ObjectId parent) {
    const auto& object = GetObject(id);
    if (object.Model && object.Model->Garment && parent && GetObject(parent).Model != object.Model->Garment->Body) {
        throw std::invalid_argument("Wear the garment on the target human to refit it.");
    }
    for (auto ancestor = parent; ancestor; ancestor = GetObject(ancestor).Parent) {
        if (ancestor == id) { throw std::invalid_argument("Scene parenting cannot create a cycle."); }
    }
    objects_.at(id).Parent = parent;
    objects_.at(id).AttachmentSocket.clear();
}

void Scene::SetTransform(ObjectId id, const Transform& transform) {
    (void)GetObject(id);
    (void)transform.Matrix().NormalMatrix();
    objects_.at(id).LocalTransform = transform;
    if (const auto it=handbags_.find(id);it!=handbags_.end()) { it->second.reset(); }
}

void Scene::SetVisible(ObjectId id, bool visible) { (void)GetObject(id); objects_.at(id).Visible = visible; }

SectionPlane SectionPlane::Normalized() const {
    const double length = std::hypot(double(Normal.X),double(Normal.Y),double(Normal.Z));
    if (!std::isfinite(length) || length <= 0 || !std::isfinite(Offset)) {
        throw std::invalid_argument("A section plane needs a finite nonzero direction and finite offset.");
    }
    return {{static_cast<float>(Normal.X/length),static_cast<float>(Normal.Y/length),
             static_cast<float>(Normal.Z/length)},Offset};
}

void Scene::SetSectionPlane(std::optional<SectionPlane> plane) {
    sectionPlane_ = plane ? std::optional{plane->Normalized()} : std::nullopt;
}

void Scene::SetIsolatedPart(ObjectId id, std::optional<std::size_t> part) {
    const auto& object = GetObject(id);
    if (part && (!object.Model || *part >= object.Model->Parts.size())) {
        throw std::invalid_argument("The isolated part must belong to the current model.");
    }
    objects_.at(id).IsolatedPart = part;
}

void Scene::SetModel(ObjectId id, ModelHandle model) {
    ValidateSocketModel(id, model); AnimationPlayer animation; animation.Bind(model);
    const auto& previous = GetObject(id);
    if (model && model->Garment && previous.Parent && GetObject(previous.Parent).Model != model->Garment->Body) {
        throw std::invalid_argument("The garment was fitted to a different human model.");
    }
    if (model && model->Garment && (previous.SharedSkeleton || previous.LeaderPose || !previous.AttachmentSocket.empty())) {
        throw std::invalid_argument("A fitted garment attaches directly to its human parent.");
    }
    if (!model && previous.SharedSkeleton) { throw std::invalid_argument("Clear Shared Skeleton before detaching its model."); }
    auto binding = previous.SharedSkeleton ? BindSkeleton(*previous.SharedSkeleton, model->Skeleton) : SkeletonBinding{};
    ValidateLeaderBinding(id, binding);
    struct Refit {ObjectId Id; ModelHandle Asset; AnimationPlayer Player;};
    std::vector<Refit> refits;
    std::optional<decltype(cloths_)> nextCloths;
    if (previous.Model && previous.Model!=model && !previous.Model->Skins.empty() && !previous.Model->Garment) {
        for (const auto childId:order_) {
            const auto& child=GetObject(childId);
            if (child.Parent!=id || GarmentWearer(child)!=id) { continue; }
            if (!model || !CanFitGarments(*model)) { throw std::invalid_argument("Replace a clothed body with a compatible fitting rig."); }
            auto asset=MakeGarmentModel(model,child.Model->Garment->Spec);
            const auto& fit=*asset->Garment;
            AnimationPlayer player;
            player.Bind(asset);
            if (fit.UsesCloth) {
                if (!nextCloths) { nextCloths=cloths_; }
                if (nextCloths->size()>=MaxClothInstances && !nextCloths->contains(childId)) {
                    throw std::invalid_argument("Scene cloth instance limit exceeded.");
                }
                nextCloths->insert_or_assign(childId,RefitCloth(childId,asset,GetWorldTransform(childId),fit.Pins,fit.Fabric));
            }
            refits.push_back({childId,std::move(asset),std::move(player)});
        }
    }
    if (model && model->Garment && model->Garment->UsesCloth) {
        if (cloths_.size() >= MaxClothInstances && !cloths_.contains(id)) {
            throw std::invalid_argument("Scene cloth instance limit exceeded.");
        }
        const auto& fit=*model->Garment;
        const auto* old=previous.Model ? previous.Model->Garment.get() : nullptr;
        const bool samePattern=old && old->Spec.Style==fit.Spec.Style && old->Spec.Source==fit.Spec.Source &&
            (fit.Spec.Style!=GarmentStyle::Custom || old->Spec.Region==fit.Spec.Region);
        const auto world=GetWorldTransform(id);
        std::shared_ptr<detail::ClothInstance> cloth;
        if (samePattern) {
            cloth=RefitCloth(id,model,world,fit.Pins,fit.Fabric);
        } else {
            const auto pose=previous.Parent && fit.SimulationMesh ? std::optional{EvaluatePose(previous.Parent)} : std::nullopt;
            cloth=PrepareCloth(model,world,fit.Pins,fit.Fabric,pose ? &*pose : nullptr);
        }
        cloths_.insert_or_assign(id,std::move(cloth));
    } else { cloths_.erase(id); }
    if (model && model->Garment && model->Garment->Spec.Style==GarmentStyle::Handbag) { handbags_[id].reset(); }
    else { handbags_.erase(id); }
    if (previous.Model != model) { objects_.at(id).IsolatedPart.reset(); }
    objects_.at(id).Model = std::move(model); objects_.at(id).Animation = std::move(animation);objects_.at(id).MaterialOverrides.clear();
    objects_.at(id).SkeletonMap = std::move(binding);
    if (nextCloths) { nextCloths->erase(id); cloths_.swap(*nextCloths); }
    for (auto& refit:refits) {
        auto& child=objects_.at(refit.Id);
        child.Model=std::move(refit.Asset);
        child.IsolatedPart.reset();
        child.Animation=std::move(refit.Player);
    }
    if (nextCloths) { UpdateClothImpl(0,nullptr,id); }
}
void Scene::SetHumanMeasurements(ObjectId id, const HumanMeasurements& measurements) {
    (void)GetObject(id);
    auto& object = objects_.at(id);
    const auto previous = object.Model;
    if (!previous || !previous->Human) { throw std::invalid_argument("Select a built-in human model."); }
    if (previous->Human->Requested == measurements) { return; }
    if (object.Animation.Model() != previous) { throw std::invalid_argument("Scene player was rebound outside its owning Scene."); }
    auto model = MakeHumanModel(previous->Human->Preset, measurements);
    ValidateSocketModel(id, model);
    auto binding = object.SharedSkeleton ? BindSkeleton(*object.SharedSkeleton, model->Skeleton) : SkeletonBinding{};
    ValidateLeaderBinding(id, binding);
    AnimationPlayer animation;
    if (previous->Skeleton.Signature == model->Skeleton.Signature) {
        animation = object.Animation;
        animation.Rebind(model);
    } else {
        animation.Bind(model);
        animation.SetSpeed(object.Animation.Speed());
        animation.SetLoop(object.Animation.Loop());
        for (const auto& edit : object.Animation.Overrides().Joints) {
            auto local = edit.Local;
            const auto from = previous->Skeleton.Joints[edit.Joint].ReferenceLocal.Position;
            const auto to = model->Skeleton.Joints[edit.Joint].ReferenceLocal.Position;
            local.Position = {to.X + (local.Position.X - from.X), to.Y + (local.Position.Y - from.Y),
                              to.Z + (local.Position.Z - from.Z)};
            animation.SetJointOverride(edit.Joint, local);
        }
    }
    struct FittedGarment { ObjectId Id; ModelHandle Model; AnimationPlayer Animation; };
    std::vector<FittedGarment> garments;
    for (const auto child : order_) {
        const auto& worn = GetObject(child);
        if (GarmentWearer(worn) != id) { continue; }
        auto fitted = MakeGarmentModel(model,worn.Model->Garment->Spec);
        AnimationPlayer player;
        player.Bind(fitted);
        garments.push_back({child,std::move(fitted),std::move(player)});
    }
    if (!garments.empty()) {
        auto cloths = cloths_;
        for (const auto& worn : garments) {
            const auto& garment = *worn.Model->Garment;
            if (!garment.UsesCloth) { continue; }
            if (cloths.size() >= MaxClothInstances && !cloths.contains(worn.Id)) {
                throw std::invalid_argument("Scene cloth instance limit exceeded.");
            }
            cloths.insert_or_assign(worn.Id,RefitCloth(worn.Id,worn.Model,GetWorldTransform(worn.Id),garment.Pins,garment.Fabric));
        }
        cloths_.swap(cloths);
    }
    object.Model = std::move(model);
    object.Animation = std::move(animation);
    object.SkeletonMap = std::move(binding);
    object.IsolatedPart.reset();
    for (auto& worn : garments) {
        auto& child = objects_.at(worn.Id);
        child.Model = std::move(worn.Model);
        child.IsolatedPart.reset();
        child.Animation = std::move(worn.Animation);
    }
    if (!garments.empty()) { UpdateClothImpl(0,nullptr,id); }
}

ObjectId Scene::GarmentWearer(const SceneObject& object) const {
    if (!object.Model || !object.Model->Garment || !object.Parent || !object.AttachmentSocket.empty()) { return NoObject; }
    return GetObject(object.Parent).Model == object.Model->Garment->Body ? object.Parent : NoObject;
}
ObjectId Scene::WearGarment(ObjectId human,const GarmentSpec& spec) {
    const auto model=MakeGarmentModel(GetObject(human).Model,spec);
    const auto previousHeels=WornHeels(GetObject(human));
    const auto id=AddModel(model,{},human);
    try {
        const bool changedStance=previousHeels!=WornHeels(GetObject(human));
        if (changedStance) {
            for (const auto other:order_) {
                const auto& worn=GetObject(other);
                if (cloths_.contains(other) && GarmentWearer(worn)==human && worn.Model->Garment->SimulationMesh) {
                    ResetCloth(other);
                }
            }
        }
        const bool footwear=GetGarmentRegion(spec.Style)==GarmentRegion::Footwear;
        if (changedStance || model->Garment->SimulationMesh || (footwear && HasCloth())) {
            UpdateClothImpl(0,nullptr,human);
        }
    } catch (...) { RemoveObject(id); throw; }
    return id;
}
void Scene::SetGarment(ObjectId id,const GarmentSpec& spec) {
    const auto& object = GetObject(id);
    if (!object.Model || !object.Model->Garment) { throw std::invalid_argument("Select a fitted garment."); }
    const auto& garment = *object.Model->Garment;
    if (garment.Spec == spec) { return; }
    auto model = MakeGarmentModel(garment.Body,spec);
    const bool keepMaterials = garment.Spec.Style == spec.Style && garment.Spec.Source == spec.Source;
    auto materials = keepMaterials ? object.MaterialOverrides : decltype(object.MaterialOverrides){};
    std::string name = object.Name;
    if (name == GarmentName(garment.Spec.Style)) { name = GarmentName(spec.Style); }
    SetModel(id,std::move(model));
    objects_.at(id).Name.swap(name);
    objects_.at(id).MaterialOverrides.swap(materials);
    if (const auto wearer=GarmentWearer(GetObject(id))) { UpdateClothImpl(0,nullptr,wearer); }
}
const MaterialAsset& Scene::GetMaterial(ObjectId id,std::size_t index) const {
    const auto& object=GetObject(id);if (!object.Model || index>=object.Model->Materials.size()) {throw std::invalid_argument("Material index does not belong to the model instance.");}
    const auto found=object.MaterialOverrides.find(index);return found == object.MaterialOverrides.end() ? object.Model->Materials[index]:found->second;
}
void Scene::SetMaterial(ObjectId id,std::size_t index,const MaterialAsset& material) {
    (void)GetMaterial(id,index);ValidateMaterial(material,*GetObject(id).Model);objects_.at(id).MaterialOverrides.insert_or_assign(index,material);
}
void Scene::ResetMaterial(ObjectId id,std::size_t index) {(void)GetMaterial(id,index);objects_.at(id).MaterialOverrides.erase(index);}
AnimationPlayer& Scene::GetAnimation(ObjectId id) {
    if (!GetObject(id).Model) { throw std::invalid_argument("Object has no model animation state."); }
    return objects_.at(id).Animation;
}
void Scene::UpdateAnimations(double deltaSeconds) {
    if (!std::isfinite(deltaSeconds) || deltaSeconds < 0) { throw std::invalid_argument("Animation delta must be finite and nonnegative."); }
    // Check all queue limits before advancing any independent player.
    for (auto id : order_) {
        const auto& object = objects_.at(id);
        if (object.Model && !object.LeaderPose) { object.Animation.CollectUpdateEvents(deltaSeconds,nullptr); }
    }
    for (auto id : order_) {
        auto& object = objects_.at(id);
        if (object.Model && !object.LeaderPose) { object.Animation.Update(deltaSeconds); }
    }
}
std::vector<SceneAnimationEvent> Scene::PollAnimationEvents() {
    std::vector<SceneAnimationEvent> result;for (auto id:order_) {const auto& player=objects_.at(id).Animation;for (const auto& event:player.PendingAnimationEvents()) {result.push_back({id,event});}}ClearAnimationEventQueues();return result;
}
void Scene::ClearAnimationEventQueues() noexcept {for (auto& [id,object]:objects_) {object.Animation.ClearAnimationEventQueue();}}
std::size_t Scene::DispatchAnimationEvents(std::function<void(const SceneAnimationEvent&)> callback) {
    if (!callback) {throw std::invalid_argument("Event dispatch requires a callback.");}const auto events=PollAnimationEvents();std::exception_ptr failure;
    for (const auto& event:events) {try {callback(event);}catch (...) {if (!failure) {failure=std::current_exception();}}}if (failure) {throw AnimationEventCallbackError(failure);}return events.size();
}

std::size_t Scene::ReplaceModel(ModelHandle previous, ModelHandle replacement) {
    static_assert(std::is_nothrow_move_assignable_v<AnimationPlayer>);
    if (!previous || !replacement) {throw std::invalid_argument("ReplaceModel requires nonempty model handles.");}
    if (previous == replacement) {return 0;}
    struct Replacement { ObjectId Id; ModelHandle Model; AnimationPlayer Player; SkeletonBinding Binding; };
    std::vector<Replacement> pending;
    std::optional<decltype(cloths_)> newCloths;
    for (auto id : order_) {
        const auto& object = objects_.at(id);
        const auto& model = object.Model;
        if (!model) { continue; }
        ModelHandle next;
        if (model == previous) {
            if (replacement->Garment || model->Garment) {
                throw std::invalid_argument("Use the garment and human measurement APIs to update fitted models.");
            }
            next = replacement;
        } else if (model->Garment && (model->Garment->Spec.Source == previous || model->Garment->Body == previous)) {
            auto spec = model->Garment->Spec;
            const bool sourceChanged=spec.Source==previous;
            if (sourceChanged) { spec.Source=replacement; }
            const auto body=model->Garment->Body==previous ? replacement : model->Garment->Body;
            next = MakeGarmentModel(body,spec);
            if (sourceChanged && !spec.CustomPins.empty()) {
                const auto& oldMesh = model->Meshes.front().Primitives.front().Geometry;
                const auto& newMesh = next->Meshes.front().Primitives.front().Geometry;
                if (oldMesh.Vertices.size() != newMesh.Vertices.size() || oldMesh.Indices != newMesh.Indices) {
                    throw std::invalid_argument("Garment source topology changed. Update its custom pin indices before reimporting.");
                }
            }
            if (next->Garment->UsesCloth && cloths_.contains(id)) {
                if (!newCloths) { newCloths = cloths_; }
                const auto& garment = *next->Garment;
                newCloths->insert_or_assign(id,RefitCloth(id,next,GetWorldTransform(id),garment.Pins,garment.Fabric));
            }
        } else { continue; }
        ValidateSocketModel(id,next);
        auto binding = object.SharedSkeleton ? BindSkeleton(*object.SharedSkeleton,next->Skeleton) : SkeletonBinding{};
        ValidateLeaderBinding(id,binding);
        if (object.Animation.Model() != model) {
            throw std::invalid_argument("Scene player was rebound outside its owning Scene.");
        }
        for (const auto& [index,material]:object.MaterialOverrides) {
            if (index>=next->Materials.size() || model->Materials.at(index).Name != next->Materials[index].Name) {throw std::invalid_argument("Reimport changed an overridden material identity.");}
            for (auto texture:{material.BaseColorTexture,material.NormalTexture,material.MetallicRoughnessTexture,material.EmissiveTexture,material.OcclusionTexture}) {
                if (texture && (*texture>=next->Textures.size() || model->Textures.at(*texture).ImageIndex != next->Textures[*texture].ImageIndex)) {throw std::invalid_argument("Reimport changed an overridden texture identity.");}
            }
            ValidateMaterial(material,*next);
        }
        auto player = object.Animation;
        if (next->Garment && next->Garment->Body!=model->Garment->Body) { player.Bind(next); }
        else { player.Rebind(next); }
        pending.push_back({id,std::move(next),std::move(player),std::move(binding)});
    }
    if (newCloths) { cloths_.swap(*newCloths); }
    for (auto& entry : pending) {
        auto& object = objects_.at(entry.Id);
        if (!entry.Model->Garment || !entry.Model->Garment->UsesCloth) { cloths_.erase(entry.Id); }
        object.Model = std::move(entry.Model);
        object.IsolatedPart.reset();
        object.Animation = std::move(entry.Player);
        object.SkeletonMap = std::move(entry.Binding);
    }
    return pending.size();
}

Mat4 Scene::GetWorldTransform(ObjectId id) const {
    auto result = Mat4::Identity();
    for (auto current = id; current; current = GetObject(current).Parent) {
        const auto& object = GetObject(current);
        result = AttachmentTransform(object) * object.LocalTransform.Matrix() * result;
    }
    if (!id) { (void)GetObject(id); }
    return result;
}

std::vector<RenderItem> Scene::CollectRenderItems() const {
    return CollectRenderItems(nullptr);
}

std::vector<RenderItem> Scene::CollectRenderItems(const std::array<std::uint32_t, 2>* colliderGroups, ObjectId only) const {
    if (only && !Contains(only)) { return {}; }
    const std::span<const ObjectId> ids = only ? std::span<const ObjectId>(&only, 1) : std::span<const ObjectId>(order_);
    PoseCache poses;
    struct State { Mat4 World = Mat4::Identity(); bool Visible = true; };
    std::unordered_map<ObjectId, State> parents;
    std::vector<const SceneObject*> pending;
    std::vector<RenderItem> result;
    result.reserve(ids.size());
    const auto evaluate = [&](State state, const SceneObject& object) {
        // Scene mutations already validate the TRS. A translated copy needs
        // neither quaternion normalization nor two general matrix products.
        const auto& t=object.LocalTransform;
        const auto& q=t.Rotation;
        const auto local = q.X==0 && q.Y==0 && q.Z==0 && q.W==1 && t.Scale.X==1 && t.Scale.Y==1 && t.Scale.Z==1
            ? Mat4::Translation(t.Position) : t.Matrix();
        if (object.AttachmentSocket.empty()) {
            state.World = object.Parent ? state.World * local : local;
        } else {
            state.World = state.World * AttachmentTransform(object, &poses) * local;
        }
        state.Visible = state.Visible && object.Visible;
        return state;
    };
    // Iterative parent-chain evaluation works even after reparenting to an object
    // created later. Store only ancestors used by multiple evaluations.
    for (const auto id : ids) {
        const auto& object = GetObject(id);
        if (colliderGroups && (!object.Model || !object.Visible || cloths_.contains(id) ||
            !(object.ParticleCollisionGroups & (*colliderGroups)[object.Model->Terrain ? 0 : 1]))) { continue; }
        State state;
        if (const auto cached = parents.empty() ? parents.end() : parents.find(id); cached != parents.end()) {
            state = cached->second;
        } else {
            for (auto parent = object.Parent; parent;) {
                if (const auto ancestor = parents.find(parent); ancestor != parents.end()) {
                    state = ancestor->second;
                    break;
                }
                pending.push_back(&GetObject(parent));
                parent = pending.back()->Parent;
            }
            for (auto it = pending.rbegin(); it != pending.rend(); ++it) {
                state = evaluate(state, **it);
                parents.emplace((*it)->Id, state);
            }
            pending.clear();
            state = evaluate(state, object);
        }
        if (object.Model && object.Animation.Model() != object.Model) { throw std::invalid_argument("Scene-owned player was rebound; use Scene::SetModel."); }
        if (state.Visible && object.Model) {
            auto cloth = cloths_.empty() ? nullptr : GetClothSurface(id);
            // NeedsEvaluation covers all skinned wearers. ResolvePose handles their stance.
            const auto pose = !cloth && (object.LeaderPose || object.Animation.NeedsEvaluation() || GarmentWearer(object))
                ? ResolvePose(id, poses) : nullptr;
            result.push_back({id, object.Model, state.World,&object.Animation,&object.MaterialOverrides,pose,std::move(cloth),object.IsolatedPart});
        }
    }
    return result;
}

void Scene::RemoveObject(ObjectId id) {
    (void)GetObject(id);
    std::unordered_set<ObjectId> removed{id};
    // Each object's ancestry is evaluated once via the same topological traversal.
    std::unordered_map<ObjectId, bool> membership;
    for (const auto candidate : order_) {
        std::vector<ObjectId> chain;
        auto current = candidate;
        while (current && !membership.contains(current) && current != id) {
            chain.push_back(current);
            current = GetObject(current).Parent;
        }
        const bool inSubtree = current == id || (current && membership.at(current));
        for (auto ancestor : chain) { membership[ancestor] = inSubtree; }
        if (inSubtree) { removed.insert(candidate); }
    }
    for (const auto removedId : removed) {
        EraseParticleEffect(removedId);
        cloths_.erase(removedId);
        handbags_.erase(removedId);
        const auto& key = objects_.at(removedId).UserKey;
        if (!key.empty()) { userKeys_.erase(key); }
        objects_.erase(removedId);
    }
    for (auto& [remainingId, object] : objects_) {
        (void)remainingId;
        if (removed.contains(object.LeaderPose)) { object.LeaderPose = NoObject; object.Animation.ClearAnimationEventQueue(); }
    }
    std::erase_if(order_, [&removed](ObjectId candidate) { return removed.contains(candidate); });
}

} // namespace lv
