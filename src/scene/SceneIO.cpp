#include <minvex/SceneIO.h>
#include <minvex/PoseIO.h>
#include <minvex/Terrain.h>
#include <minvex/Garment.h>
#include "assets/HumanFields.h"
#include "core/Utf8Path.h"
#include "core/JsonFile.h"

#include <json.hpp>

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdio>
#include <cmath>
#include <limits>
#include <unordered_set>

namespace lv {
namespace {
using Json = nlohmann::json;
constexpr std::size_t MaxBytes = 16 * 1024 * 1024, MaxObjects = 65536, MaxAssets = 4096, MaxDepth = 256;
constexpr std::uint64_t SceneVersion = 13, TerrainSceneVersion = 14, ParticleSceneVersion = 15;
constexpr std::uint64_t AdvancedParticleSceneVersion = 16;
constexpr std::uint64_t ExtendedSceneVersion = 17;
constexpr std::uint64_t CollisionGroupsSceneVersion = 18;
constexpr std::uint64_t PbrMaterialSceneVersion = 19;
constexpr std::uint64_t CinematicCameraSceneVersion = 20;
constexpr std::uint64_t HumanSceneVersion = 21;
constexpr std::uint64_t GarmentSceneVersion = 22;
constexpr std::uint64_t StudioSceneVersion = 23;
constexpr std::uint64_t GarmentPoseSceneVersion = 24;
constexpr std::uint64_t TerrainSurfaceSceneVersion = 25;
constexpr std::uint64_t TerrainDetailSceneVersion = 26;
constexpr std::uint64_t AtmosphereSceneVersion = 27;
constexpr std::uint64_t DynamicSkySceneVersion = 28;
constexpr std::uint64_t WaterSceneVersion = 29;
constexpr std::uint64_t LargeTerrainTileSceneVersion = 29;
constexpr std::uint64_t GarmentFabricSceneVersion = 30;
constexpr std::uint64_t ExtendedGarmentSceneVersion = 31;
void Require(bool valid, const char* message) { if (!valid) { throw std::invalid_argument(message); } }
std::string Utf8(const std::filesystem::path& path) {
    const auto text = path.generic_u8string(); return {text.begin(),text.end()};
}
std::string String(const Json& value) {
    Require(value.is_string(),"Expected a JSON string.");
    auto text = value.get<std::string>();
    Require(text.size() <= 16384 && text.find('\0') == std::string::npos,"Scene string is too long or contains NUL.");
    return text;
}
std::uint64_t UInt(const Json& value, std::uint64_t max = UINT64_MAX) {
    Require(value.is_number_unsigned() || (value.is_number_integer() && value.get<std::int64_t>() >= 0),"Expected a nonnegative integer.");
    const auto number = value.get<std::uint64_t>();
    Require(number <= max,"Scene integer exceeds its supported range."); return number;
}
double Number(const Json& value) {
    Require(value.is_number(),"Expected a numeric value."); const auto number = value.get<double>();
    Require(std::isfinite(number),"Archive number is nonfinite."); return number;
}
float Float(const Json& value) {
    const auto number = Number(value);
    Require(std::isfinite(number) && std::abs(number) <= std::numeric_limits<float>::max(),"Scene number is nonfinite or too large.");
    return static_cast<float>(number);
}
Json WriteCinematicCamera(const CinematicCameraSettings& camera) {
    const char* focus = "off";
    if (camera.FocusMode == DepthOfFieldMode::Manual) { focus = "manual"; }
    if (camera.FocusMode == DepthOfFieldMode::Auto) { focus = "auto"; }
    return {{"focusMode",focus},{"focusDistance",camera.FocusDistance},{"aperture",camera.Aperture},
            {"shutterSeconds",camera.ShutterSeconds},{"iso",camera.ISO},{"applyManualExposure",camera.ApplyManualExposure},
            {"exposureCompensation",camera.ExposureCompensation},{"maxBlurPixels",camera.MaxBlurPixels},
            {"vignette",camera.Vignette},{"letterboxAspect",camera.LetterboxAspect},
            {"lensFlare",camera.LensFlare},{"flareThreshold",camera.FlareThreshold}};
}
CinematicCameraSettings ReadCinematicCamera(const Json& entry) {
    CinematicCameraSettings camera;
    const auto focus = String(entry.at("focusMode"));
    Require(focus == "off" || focus == "manual" || focus == "auto", "Unknown cinematic focus mode.");
    if (focus == "manual") { camera.FocusMode = DepthOfFieldMode::Manual; }
    if (focus == "auto") { camera.FocusMode = DepthOfFieldMode::Auto; }
    camera.FocusDistance = Float(entry.at("focusDistance"));
    camera.Aperture = Float(entry.at("aperture"));
    camera.ShutterSeconds = Float(entry.at("shutterSeconds"));
    camera.ISO = Float(entry.at("iso"));
    camera.ApplyManualExposure = entry.at("applyManualExposure").get<bool>();
    camera.ExposureCompensation = Float(entry.at("exposureCompensation"));
    camera.MaxBlurPixels = Float(entry.at("maxBlurPixels"));
    camera.Vignette = Float(entry.at("vignette"));
    camera.LetterboxAspect = Float(entry.at("letterboxAspect"));
    camera.LensFlare = Float(entry.at("lensFlare"));
    camera.FlareThreshold = Float(entry.at("flareThreshold"));
    camera.Validate();
    return camera;
}
std::string TextureHex(std::span<const std::byte> bytes) {
    constexpr std::string_view digits="0123456789abcdef";
    std::string result;
    result.reserve(bytes.size()*2);
    for (const auto byte:bytes) {
        const auto value=std::to_integer<unsigned>(byte);
        result.push_back(digits[value>>4]);
        result.push_back(digits[value&15]);
    }
    return result;
}
ImageAsset ReadTerrainImage(const Json& image,int limit) {
    const auto width=static_cast<int>(UInt(image.at("width"),limit));
    const auto height=static_cast<int>(UInt(image.at("height"),limit));
    const auto& data=image.at("rgba").get_ref<const std::string&>();
    Require(width>=2 && height>=2 && data.size()==static_cast<std::size_t>(width)*height*8,
            "Invalid terrain image dimensions or RGBA size.");
    const auto digit=[](char c) {
        if (c>='0' && c<='9') { return c-'0'; }
        if (c>='a' && c<='f') { return c-'a'+10; }
        throw std::invalid_argument("Invalid hex digit in terrain RGBA image.");
    };
    ImageAsset result{width,height,std::vector<std::uint8_t>(data.size()/2)};
    for (std::size_t i=0;i<result.Rgba.size();++i) {
        result.Rgba[i]=static_cast<std::uint8_t>(16*digit(data[i*2])+digit(data[i*2+1]));
    }
    return result;
}
bool HasTerrainDetail(const TerrainLayer& layer) {
    return layer.NormalImage || layer.NormalStrength!=0 || layer.Variation!=0;
}
bool HasLargeTerrainTile(const TerrainLayer& layer) {
    const auto large=[](const auto& image) {
        return image && std::max(image->Width,image->Height)>MaxTerrainPaintDimension;
    };
    return large(layer.Image) || large(layer.NormalImage);
}
Json TerrainImage(const ImageAsset& image) {
    return {{"width",image.Width},{"height",image.Height},
            {"rgba",TextureHex(std::as_bytes(std::span(image.Rgba)))}};
}
Json WriteTerrainSurface(const TerrainSurface& surface) {
    const auto& map=surface.Splat;
    Json layers=Json::array();
    for (const auto& layer:surface.Layers) {
        auto entry=Json{{"pattern",static_cast<unsigned>(layer.Pattern)},{"tint",layer.Tint},
                        {"tileMeters",layer.TileMeters},{"roughness",layer.Roughness}};
        if (layer.Image) { entry["image"]=TerrainImage(*layer.Image); }
        if (HasTerrainDetail(layer)) {
            entry["normalStrength"]=layer.NormalStrength;
            entry["variation"]=layer.Variation;
            if (layer.NormalImage) { entry["normalImage"]=TerrainImage(*layer.NormalImage); }
        }
        layers.push_back(std::move(entry));
    }
    return {{"layers",std::move(layers)},{"splat",{{"width",map.Width},{"height",map.Height},
        {"rgba",TextureHex(std::as_bytes(std::span(map.Weights)))}}}};
}
TerrainSurface ReadTerrainSurface(const Json& value,std::uint64_t version) {
    TerrainSurface surface;
    const auto map=ReadTerrainImage(value.at("splat"),MaxTerrainPaintDimension);
    const int limit=version>=LargeTerrainTileSceneVersion ? MaxTerrainTileDimension : MaxTerrainPaintDimension;
    surface.Splat={map.Width,map.Height,{}};
    surface.Splat.Weights.reserve(map.Rgba.size()/4);
    for (std::size_t i=0;i<map.Rgba.size();i+=4) {
        surface.Splat.Weights.push_back({map.Rgba[i],map.Rgba[i+1],map.Rgba[i+2],map.Rgba[i+3]});
    }
    const auto& layers=value.at("layers");
    Require(layers.is_array() && layers.size()==TerrainLayerCount,"A terrain surface requires four layers.");
    for (std::size_t i=0;i<TerrainLayerCount;++i) {
        const auto& entry=layers[i];
        auto& layer=surface.Layers[i];
        const auto& tint=entry.at("tint");
        Require(tint.is_array() && tint.size()==3,"A terrain layer tint must be RGB.");
        layer.Pattern=static_cast<TerrainTile>(UInt(entry.at("pattern"),static_cast<unsigned>(TerrainTile::Snow)));
        layer.Tint={Float(tint[0]),Float(tint[1]),Float(tint[2])};
        layer.TileMeters=Float(entry.at("tileMeters"));
        layer.Roughness=Float(entry.at("roughness"));
        if (entry.contains("image")) { layer.Image=std::make_shared<const ImageAsset>(ReadTerrainImage(entry.at("image"),limit)); }
        if (entry.contains("normalStrength") || entry.contains("variation") || entry.contains("normalImage")) {
            Require(version>=TerrainDetailSceneVersion,"Terrain normal maps and variation require Scene v26.");
            layer.NormalStrength=Float(entry.at("normalStrength"));
            layer.Variation=Float(entry.at("variation"));
            if (entry.contains("normalImage")) {
                layer.NormalImage=std::make_shared<const ImageAsset>(ReadTerrainImage(entry.at("normalImage"),limit));
            }
        }
    }
    return surface;
}
Json Terrain(const TerrainGrid& grid) {
    const auto& layout = grid.Layout();
    Json result={{"columns",layout.Columns},{"rows",layout.Rows},{"spacingX",layout.SpacingX},{"spacingZ",layout.SpacingZ},
            {"origin",Json::array({layout.Origin.Easting,layout.Origin.Northing,layout.Origin.Elevation})},
            {"heights",std::vector<double>(grid.Heights().begin(),grid.Heights().end())}};
    if (grid.Surface()) { result["surface"]=WriteTerrainSurface(*grid.Surface()); }
    return result;
}
TerrainGrid Terrain(const Json& json, std::uint64_t version) {
    const auto& origin = json.at("origin");
    const auto& heights = json.at("heights");
    const auto columns = static_cast<std::size_t>(UInt(json.at("columns"),MaxTerrainSamples));
    const auto rows = static_cast<std::size_t>(UInt(json.at("rows"),MaxTerrainSamples));
    Require(columns >= 2 && rows >= 2 && columns <= MaxTerrainSamples/rows && heights.is_array() &&
        heights.size() == columns*rows && origin.is_array() && origin.size() == 3,"Invalid embedded terrain layout.");
    std::vector<double> samples;
    samples.reserve(heights.size());
    for (const auto& height : heights) { samples.push_back(Number(height)); }
    TerrainGrid grid({columns,rows,Number(json.at("spacingX")),Number(json.at("spacingZ")),
                      {Number(origin[0]),Number(origin[1]),Number(origin[2])}},samples);
    if (json.contains("surface")) {
        Require(version>=TerrainSurfaceSceneVersion,"Explicit terrain surfaces require Scene v25.");
        grid.SetSurface(ReadTerrainSurface(json.at("surface"),version));
    }
    return grid;
}
Json Human(const HumanBody& body) {
    Json measurements = Json::object();
    for (const auto& field : detail::HumanFields) {
        if (const auto value = body.Requested.*field.Value; value != 0.f) { measurements[field.Key] = value; }
    }
    return {{"preset", body.Preset == HumanPreset::Male ? "male" : "female"}, {"measurements", measurements}};
}
ModelHandle Human(const Json& value) {
    const auto preset = String(value.at("preset"));
    Require(preset == "male" || preset == "female", "Unknown embedded human preset.");
    const auto& fields = value.at("measurements");
    Require(fields.is_object() && fields.size() <= std::size(detail::HumanFields), "Invalid human measurements.");
    HumanMeasurements request;
    for (const auto& [key, v] : fields.items()) {
        const auto field = std::find_if(std::begin(detail::HumanFields), std::end(detail::HumanFields),
            [&](const auto& entry) { return key == entry.Key; });
        Require(field != std::end(detail::HumanFields), "Unknown human measurement.");
        request.*(field->Value) = Float(v);
    }
    return MakeHumanModel(preset == "male" ? HumanPreset::Male : HumanPreset::Female, request);
}
Vec3 Vector(const Json& value) {
    Require(value.is_array() && value.size() == 3,"Expected a three-component vector.");
    return {Float(value[0]),Float(value[1]),Float(value[2])};
}
Json Local(const Transform& t) {
    (void)t.Matrix().NormalMatrix();
    return {{"position",Json::array({t.Position.X,t.Position.Y,t.Position.Z})},
        {"rotation",Json::array({t.Rotation.X,t.Rotation.Y,t.Rotation.Z,t.Rotation.W})},
        {"scale",Json::array({t.Scale.X,t.Scale.Y,t.Scale.Z})}};
}
Json Shadow(const LocalShadowSettings& s) {return {{"enabled",s.Enabled},{"filter",s.Filter==LocalShadowFilter::Hard ? "hard":"pcf"},{"near",s.NearPlane},{"depthBias",s.DepthBias},{"slopeBias",s.SlopeBias}};}
LocalShadowSettings Shadow(const Json& j) {
    const auto filter=String(j.at("filter"));Require(filter=="hard"||filter=="pcf","Unknown local shadow filter.");
    return {j.at("enabled").get<bool>(),filter=="hard" ? LocalShadowFilter::Hard:LocalShadowFilter::Pcf,Float(j.at("near")),Float(j.at("depthBias")),Float(j.at("slopeBias"))};
}
Transform Local(const Json& j) {
    const auto& q = j.at("rotation"); Require(q.is_array() && q.size() == 4,"Expected a quaternion.");
    Transform t{Vector(j.at("position")),{Float(q[0]),Float(q[1]),Float(q[2]),Float(q[3])},Vector(j.at("scale"))};
    (void)t.Matrix().NormalMatrix(); return t;
}
Json Sockets(std::span<const SkeletonSocket> sockets) {
    Json result = Json::array();
    for (const auto& socket : sockets) {
        auto value = Local(socket.LocalTransform); value["name"] = String(socket.Name); value["joint"] = String(socket.Joint); result.push_back(std::move(value));
    }
    return result;
}
std::vector<SkeletonSocket> Sockets(const Json& json) {
    Require(json.is_array() && json.size() <= 256, "Invalid socket array.");
    std::vector<SkeletonSocket> result; std::unordered_set<std::string> names;
    for (const auto& value : json) {
        SkeletonSocket socket{String(value.at("name")), String(value.at("joint")), Local(value)};
        Require(names.insert(socket.Name).second, "Duplicate socket name."); result.push_back(std::move(socket));
    }
    return result;
}
Json SharedSkeleton(const SharedSkeletonAsset& shared) {
    Json nodes = Json::array();
    for (const auto& joint : shared.Skeleton().Joints) {
        auto node = Local(joint.ReferenceLocal);
        node["name"] = String(joint.Name); node["parent"] = joint.Parent;
        node["editable"] = joint.Editable; node["bone"] = joint.IsJoint; node["matrixAuthored"] = joint.MatrixAuthored;
        node["matrix"] = joint.ReferenceMatrix.Elements; nodes.push_back(std::move(node));
    }
    return {{"nodes", nodes}, {"sockets", Sockets(shared.Sockets())}};
}
SharedSkeletonHandle SharedSkeleton(const Json& json) {
    const auto& nodes = json.at("nodes"); Require(nodes.is_array() && nodes.size() <= 65536, "Invalid shared skeleton node array.");
    SkeletonAsset skeleton;
    for (const auto& node : nodes) {
        SkeletonJoint joint; joint.Name = String(node.at("name")); joint.Parent = static_cast<JointId>(UInt(node.at("parent"), NoJoint));
        joint.ReferenceLocal = Local(node); joint.Editable = node.at("editable").get<bool>(); joint.IsJoint = node.at("bone").get<bool>(); joint.MatrixAuthored = node.at("matrixAuthored").get<bool>();
        const auto& matrix = node.at("matrix"); Require(matrix.is_array() && matrix.size() == 16, "Invalid skeleton reference matrix.");
        for (std::size_t i = 0; i < 16; ++i) { joint.ReferenceMatrix.Elements[i] = Float(matrix[i]); }
        skeleton.Joints.push_back(std::move(joint));
    }
    return CreateSharedSkeleton(std::move(skeleton), Sockets(json.at("sockets")));
}
Json Pose(const PoseAsset& pose, const SkeletonAsset& skeleton) {
    ValidatePose(skeleton,pose); char signature[17]; std::snprintf(signature,sizeof(signature),"%016llx",static_cast<unsigned long long>(pose.SkeletonSignature));
    Json json{{"name",String(pose.Name)},{"skeleton",signature},{"joints",Json::array()}};
    for (const auto& joint : pose.Joints) { auto entry = Local(joint.Local); entry["joint"] = joint.Joint; json["joints"].push_back(std::move(entry)); }
    return json;
}
PoseAsset Pose(const Json& json, const SkeletonAsset& skeleton) {
    PoseAsset pose; pose.Name = String(json.at("name")); const auto signature = String(json.at("skeleton"));
    const auto [end,error] = std::from_chars(signature.data(),signature.data()+signature.size(),pose.SkeletonSignature,16);
    Require(signature.size() == 16 && error == std::errc{} && end == signature.data()+signature.size(),"Invalid skeleton signature.");
    const auto& joints = json.at("joints"); Require(joints.is_array() && joints.size() <= skeleton.Joints.size(),"Invalid pose joint list.");
    for (const auto& joint : joints) { pose.Joints.push_back({static_cast<JointId>(UInt(joint.at("joint"),UINT32_MAX)),Local(joint)}); }
    ValidatePose(skeleton,pose); return pose;
}
Json Materials(const SceneObject& object) {
    Json result=Json::array();if (!object.Model) {Require(object.MaterialOverrides.empty(),"Empty object cannot have material overrides.");return result;}
    for (std::size_t index=0;index<object.Model->Materials.size();++index) {const auto found=object.MaterialOverrides.find(index);if (found == object.MaterialOverrides.end()) {continue;}const auto& m=found->second;ValidateMaterial(m,*object.Model);
        Json entry{{"index",index},{"sourceName",String(object.Model->Materials[index].Name)},{"name",String(m.Name)},{"baseColor",m.BaseColor},{"doubleSided",m.DoubleSided},{"unlit",m.Unlit},{"alphaCutoff",m.AlphaCutoff},{"normalScale",m.NormalScale},{"shading",static_cast<unsigned>(m.Shading)},{"metallic",m.MetallicFactor},{"roughness",m.RoughnessFactor},{"baseTexture",nullptr},{"normalTexture",nullptr},{"metallicRoughnessTexture",nullptr}};
        if (m.AlphaBlend) { entry["alphaBlend"] = true; }
        if (m.EmissiveFactor.X != 0 || m.EmissiveFactor.Y != 0 || m.EmissiveFactor.Z != 0 ||
            m.EmissiveStrength != 1 || m.EmissiveTexture || m.OcclusionStrength != 1 || m.OcclusionTexture) {
            entry["pbrMaps"] = {{"emissiveFactor",{m.EmissiveFactor.X,m.EmissiveFactor.Y,m.EmissiveFactor.Z}},{"emissiveStrength",m.EmissiveStrength},
                {"emissiveTexture",nullptr},{"occlusionStrength",m.OcclusionStrength},{"occlusionTexture",nullptr}};
            if (m.EmissiveTexture) { entry["pbrMaps"]["emissiveTexture"] = *m.EmissiveTexture; }
            if (m.OcclusionTexture) { entry["pbrMaps"]["occlusionTexture"] = *m.OcclusionTexture; }
        }
        if (m.BaseColorTexture) {entry["baseTexture"]=*m.BaseColorTexture;}if (m.NormalTexture) {entry["normalTexture"]=*m.NormalTexture;}if (m.MetallicRoughnessTexture) {entry["metallicRoughnessTexture"]=*m.MetallicRoughnessTexture;}result.push_back(std::move(entry));
    }Require(result.size() == object.MaterialOverrides.size(),"Invalid overridden material index.");return result;
}
void Materials(const Json& entries,Scene& scene,ObjectId id,std::uint64_t version) {
    const auto& object=scene.GetObject(id);Require(entries.is_array() && entries.size()<=(object.Model ? object.Model->Materials.size():0),"Invalid material override list.");std::unordered_set<std::size_t> seen;
    for (const auto& entry:entries) {const auto index=static_cast<std::size_t>(UInt(entry.at("index")));Require(seen.insert(index).second,"Duplicate material override index.");
        const auto& source=scene.GetMaterial(id,index);Require(String(entry.at("sourceName")) == source.Name,"Saved material identity changed.");auto m=source;m.Name=String(entry.at("name"));
        const auto& color=entry.at("baseColor");Require(color.is_array() && color.size() == 4,"Expected four material color components.");for (int i=0;i<4;++i) {m.BaseColor[i]=Float(color[i]);}
        m.DoubleSided=entry.at("doubleSided").get<bool>();m.Unlit=entry.at("unlit").get<bool>();m.AlphaCutoff=Float(entry.at("alphaCutoff"));m.NormalScale=Float(entry.at("normalScale"));m.Shading=static_cast<ShadingModel>(UInt(entry.at("shading"),2));m.MetallicFactor=Float(entry.at("metallic"));m.RoughnessFactor=Float(entry.at("roughness"));
        Require(version >= ExtendedSceneVersion || !entry.contains("alphaBlend"), "Alpha blend overrides require Scene v17.");
        m.AlphaBlend = entry.value("alphaBlend", false);
        const auto texture=[](const Json& object, const char* key)->std::optional<std::size_t> {
            const auto& value=object.at(key);
            return value.is_null() ? std::nullopt:std::optional<std::size_t>(static_cast<std::size_t>(UInt(value)));
        };
        m.BaseColorTexture=texture(entry,"baseTexture");m.NormalTexture=texture(entry,"normalTexture");m.MetallicRoughnessTexture=texture(entry,"metallicRoughnessTexture");
        Require(version >= PbrMaterialSceneVersion || !entry.contains("pbrMaps"), "PBR map overrides require Scene v19.");
        m.EmissiveFactor={};m.EmissiveStrength=1;m.EmissiveTexture.reset();m.OcclusionStrength=1;m.OcclusionTexture.reset();
        if (const auto maps = entry.find("pbrMaps"); maps != entry.end()) {
            m.EmissiveFactor = Vector(maps->at("emissiveFactor"));
            m.EmissiveStrength = Float(maps->at("emissiveStrength"));
            m.EmissiveTexture = texture(*maps,"emissiveTexture");
            m.OcclusionStrength = Float(maps->at("occlusionStrength"));
            m.OcclusionTexture = texture(*maps,"occlusionTexture");
        }
        scene.SetMaterial(id,index,m);
    }
}
std::string Fingerprint(std::uint64_t value) {char text[17];std::snprintf(text,sizeof(text),"%016llx",static_cast<unsigned long long>(value));return text;}
std::string MorphFingerprint(const ModelAsset& model) {return Fingerprint(MorphSignature(model));}
Json TreeDefinition(const BlendTreeAsset& tree) {
    const auto& d=tree.Description();Json result{{"name",String(d.Name)},{"x",String(d.ParameterX)},{"y",String(d.ParameterY)},{"kind",d.Kind==BlendTreeKind::Blend1D ? "1d":"2d"},{"signature",Fingerprint(tree.Signature())},{"samples",Json::array()}};
    for (const auto& s:d.Samples) {result["samples"].push_back({{"clip",s.Clip},{"x",s.X},{"y",s.Y}});}return result;
}
BlendTreeHandle TreeDefinition(const Json& json,const ModelAsset& model) {
    BlendTreeDesc d;d.Name=String(json.at("name"));d.ParameterX=String(json.at("x"));d.ParameterY=String(json.at("y"));const auto kind=String(json.at("kind"));Require(kind=="1d" || kind=="2d","Unknown Blend Tree kind.");d.Kind=kind=="1d" ? BlendTreeKind::Blend1D:BlendTreeKind::Blend2D;
    const auto& samples=json.at("samples");Require(samples.is_array() && samples.size()<=MaxBlendSamples,"Invalid tree samples.");for (const auto& s:samples) {d.Samples.push_back({static_cast<std::size_t>(UInt(s.at("clip"))),Float(s.at("x")),Float(s.at("y"))});}auto tree=CreateBlendTree(model,std::move(d));Require(String(json.at("signature"))==Fingerprint(tree->Signature()),"Saved tree skeleton/morph/clip identity changed.");return tree;
}
using TreeIds=std::unordered_map<const BlendTreeAsset*,std::size_t>;
using Trees=std::unordered_map<std::uint64_t,BlendTreeHandle>;
Json Events(const AnimationPlayer& player) {
    Json result=Json::array();for (const auto& track:player.EventOverrides()) {Json events=Json::array();for (const auto& event:track.Events) {events.push_back({{"time",event.TimeSeconds},{"name",String(event.Name)},{"payload",String(event.Payload)}});}result.push_back({{"clip",track.Clip},{"clipName",String(player.Model()->Animations.at(track.Clip).Name)},{"events",std::move(events)}});}return result;
}
void Events(const Json& json,AnimationPlayer& player) {
    Require(json.is_array() && json.size()<=MaxAnimationEventTracks,"Invalid event overlay list.");std::unordered_set<std::size_t> clips;
    for (const auto& track:json) {const auto clip=static_cast<std::size_t>(UInt(track.at("clip")));Require(clip<player.Model()->Animations.size() && clips.insert(clip).second && String(track.at("clipName"))==player.Model()->Animations[clip].Name,"Unknown/duplicate event overlay clip or stale identity.");const auto& saved=track.at("events");Require(saved.is_array() && saved.size()<=MaxAnimationEvents,"Invalid event marker count.");std::vector<AnimationEvent> events;for (const auto& event:saved) {events.push_back({Number(event.at("time")),String(event.at("name")),String(event.at("payload"))});}player.SetAnimationEvents(clip,events);}
}
Json Additive(const AdditiveAnimationState& a,const ModelAsset& model) {
    return {{"clip",a.Clip},{"clipName",String(model.Animations.at(a.Clip).Name)},{"time",a.Time},{"speed",a.Speed},{"loop",a.Loop},{"weight",a.Weight},{"state",static_cast<unsigned>(a.State)},{"reference",Pose(a.Reference,model.Skeleton)},{"mask",a.JointMask}};
}
AdditiveAnimationState Additive(const Json& json,const ModelAsset& model) {
    AdditiveAnimationState a;a.Clip=static_cast<std::size_t>(UInt(json.at("clip")));Require(a.Clip<model.Animations.size() && String(json.at("clipName"))==model.Animations[a.Clip].Name,"Saved additive clip identity changed.");a.Time=Number(json.at("time"));a.Speed=Number(json.at("speed"));a.Loop=json.at("loop").get<bool>();a.Weight=Float(json.at("weight"));a.State=static_cast<PlaybackState>(UInt(json.at("state"),2));a.Reference=Pose(json.at("reference"),model.Skeleton);
    const auto& mask=json.at("mask");Require(mask.is_array() && mask.size()<=model.Skeleton.Joints.size(),"Invalid additive mask.");for (const auto& value:mask) {a.JointMask.push_back(Float(value));}return a;
}
Json Morphs(const std::vector<MorphPose>& poses) {Json result=Json::array();for (const auto& pose:poses) {result.push_back({{"node",pose.Node},{"weights",pose.Weights}});}return result;}
std::vector<MorphPose> Morphs(const Json& json,const ModelAsset& model) {
    Require(json.is_array() && json.size()<=model.Nodes.size(),"Invalid morph pose list.");std::vector<MorphPose> result;std::unordered_set<JointId> seen;
    for (const auto& entry:json) {MorphPose pose;pose.Node=static_cast<JointId>(UInt(entry.at("node"),UINT32_MAX));Require(seen.insert(pose.Node).second,"Duplicate morph node.");const auto& weights=entry.at("weights");Require(weights.is_array() && weights.size()<=MaxMorphTargets,"Invalid morph weights.");for (const auto& weight:weights) {pose.Weights.push_back(Float(weight));}ValidateMorphWeights(model,pose.Node,pose.Weights);result.push_back(std::move(pose));}return result;
}
Json Animation(const SceneObject& object,const TreeIds& trees) {
    if (!object.Model) { return nullptr; }
    const auto& player = object.Animation;
    Require(player.Model() == object.Model,"Scene player was rebound to a foreign model; use Scene::SetModel.");
    (void)player.Evaluate();
    Json json{{"clip",nullptr},{"clipName",""},{"time",player.Time()},{"speed",player.Speed()},{"loop",player.Loop()},
        {"state",static_cast<int>(player.State())},{"overrides",Pose(player.Overrides(),object.Model->Skeleton)},{"blend",nullptr},{"tree",nullptr},{"additive",nullptr},{"eventOverrides",Events(player)},{"morphSignature",MorphFingerprint(*object.Model)},{"morphOverrides",Morphs(player.MorphOverrides())}};
    if (player.Additive()) {json["additive"]=Additive(*player.Additive(),*object.Model);}
    if (player.Tree()) {const auto& state=*player.Tree();ValidateBlendTree(*object.Model,*state.Tree);json["tree"]={{"id",trees.at(state.Tree.get())},{"phase",state.Phase},{"x",state.X},{"y",state.Y}};}
    if (player.Clip()) { json["clip"] = *player.Clip(); json["clipName"] = String(object.Model->Animations.at(*player.Clip()).Name); }
    if (player.Blend()) {
        const auto& blend=*player.Blend();
        json["blend"]={{"sourceClip",nullptr},{"sourceClipName",""},{"sourceTime",blend.SourceTime},{"duration",blend.Duration},{"elapsed",blend.Elapsed},{"sourcePose",nullptr},{"sourceMorph",Morphs(blend.SourceMorph)}};
        if (blend.SourceClip) {json["blend"]["sourceClip"]=*blend.SourceClip;json["blend"]["sourceClipName"]=String(object.Model->Animations.at(*blend.SourceClip).Name);}
        else {json["blend"]["sourcePose"]=Pose(blend.SourcePose,object.Model->Skeleton);}
    }
    return json;
}
void Animation(const Json& json, Scene& scene, ObjectId id, bool restoreBlend, bool restoreMorph,const Trees* trees,bool restoreAdditive,bool restoreEvents) {
    const auto& object = scene.GetObject(id);
    if (!object.Model) { Require(json.is_null(),"Empty object cannot have animation state."); return; }
    auto& player = scene.GetAnimation(id);
    if (restoreEvents) {Events(json.at("eventOverrides"),player);}
    player.SetSpeed(Number(json.at("speed"))); player.SetLoop(json.at("loop").get<bool>());
    const auto state = UInt(json.at("state"),2); const auto time = Number(json.at("time"));
    Require(std::isfinite(time) && time >= 0,"Invalid playback time.");
    if (trees && !json.at("tree").is_null()) {
        Require(json.at("clip").is_null() && String(json.at("clipName")).empty() && json.at("blend").is_null() && time==0,"Tree playback cannot also select a clip/cross-fade.");const auto& saved=json.at("tree");const auto tree=UInt(saved.at("id"));Require(trees->contains(tree),"Unknown Blend Tree ID.");player.PlayBlendTree(trees->at(tree));const auto& desc=player.Tree()->Tree->Description();player.SetBlendParameter(desc.ParameterX,Float(saved.at("x")));const auto y=Float(saved.at("y"));if (desc.Kind==BlendTreeKind::Blend2D) {player.SetBlendParameter(desc.ParameterY,y);}else {Require(y==0,"Blend1D Y parameter must be zero.");}
        if (state==static_cast<unsigned>(PlaybackState::Stopped)) {player.Stop();}else {player.Resume();if (state==static_cast<unsigned>(PlaybackState::Paused)) {player.Pause();}}player.SeekBlendTree(Number(saved.at("phase")));
    } else if (!json.at("clip").is_null()) {
        const auto clip = UInt(json.at("clip"));
        Require(clip < object.Model->Animations.size(),"Saved animation clip no longer exists.");
        Require(String(json.at("clipName")) == object.Model->Animations[clip].Name,"Saved animation clip identity has changed.");
        Require(time <= object.Model->Animations[clip].Duration,"Saved animation time exceeds duration.");
        player.Play(static_cast<std::size_t>(clip));
        if (state == static_cast<unsigned>(PlaybackState::Stopped)) { player.Stop(); }
        if (state == static_cast<unsigned>(PlaybackState::Paused)) { player.Pause(); }
        player.Seek(time);
    } else { Require(time == 0 && state == static_cast<unsigned>(PlaybackState::Stopped),"A clipless player must be stopped at time zero."); }
    if (restoreMorph) {const auto signature=String(json.at("morphSignature"));std::uint64_t fingerprint=0;const auto [end,error]=std::from_chars(signature.data(),signature.data()+signature.size(),fingerprint,16);Require(signature.size()==16 && error==std::errc{} && end==signature.data()+signature.size(),"Invalid morph signature.");const auto morphs=Morphs(json.at("morphOverrides"),*object.Model);if (player.Clip() || player.Tree() || !morphs.empty() || !json.at("blend").is_null()) {Require(fingerprint==MorphSignature(*object.Model),"Saved morph layout/defaults changed.");}for (const auto& pose:morphs) {player.SetMorphWeights(pose.Node,pose.Weights);}}
    player.ApplyPose(Pose(json.at("overrides"),object.Model->Skeleton));
    if (restoreBlend && !json.at("blend").is_null()) {
        const auto& saved=json.at("blend");AnimationBlendState blend;
        blend.SourceTime=Number(saved.at("sourceTime"));blend.Duration=Number(saved.at("duration"));blend.Elapsed=Number(saved.at("elapsed"));
        if (!saved.at("sourceClip").is_null()) {
            const auto source=UInt(saved.at("sourceClip"));Require(source<object.Model->Animations.size(),"Saved blend source clip no longer exists.");
            Require(String(saved.at("sourceClipName")) == object.Model->Animations[source].Name && saved.at("sourcePose").is_null(),"Saved blend source identity has changed.");blend.SourceClip=static_cast<std::size_t>(source);
        }else {Require(String(saved.at("sourceClipName")).empty(),"Frozen blend source must not name a clip.");blend.SourcePose=Pose(saved.at("sourcePose"),object.Model->Skeleton);}
        if (restoreMorph) {blend.SourceMorph=Morphs(saved.at("sourceMorph"),*object.Model);}else if (!blend.SourceClip) {for (std::size_t i=0;i<object.Model->Nodes.size();++i) {const auto& node=object.Model->Nodes[i];if (node.MeshIndex && !object.Model->Meshes[*node.MeshIndex].MorphWeights.empty()) {blend.SourceMorph.push_back({static_cast<JointId>(i),node.MorphWeights.empty() ? object.Model->Meshes[*node.MeshIndex].MorphWeights:node.MorphWeights});}}}
        player.RestoreBlend(blend);
    }
    if (restoreAdditive && !json.at("additive").is_null()) {player.RestoreAdditiveAnimation(Additive(json.at("additive"),*object.Model));}
    (void)player.Evaluate();
}
Json ReadJson(const std::filesystem::path& path) { return detail::ReadJsonFile(path,MaxBytes); }
void WriteJson(const Json& json,const std::filesystem::path& path) { detail::WriteJsonFile(json,path,MaxBytes); }
Json Vector(Vec3 value) {
    Require(std::isfinite(value.X) && std::isfinite(value.Y) && std::isfinite(value.Z),"Cannot serialize a nonfinite vector.");
    return Json::array({value.X,value.Y,value.Z});
}
Json WriteAtmosphere(const AtmosphereSky& sky) {
    sky.Validate();
    const auto& c = sky.Clouds;
    const auto mode = c.Mode == CloudRenderMode::Auto ? "auto" : c.Mode == CloudRenderMode::Skybox ? "skybox" : "volumetric";
    return {{"groundLevel",sky.GroundLevelMeters},{"haze",sky.Haze},{"exposure",sky.Exposure},
        {"reflectionIntensity",sky.ReflectionIntensity},
        {"sunVisible",sky.SunVisible},{"moonVisible",sky.MoonVisible},{"moonDirection",Vector(sky.MoonDirection)},
        {"moonDiameter",sky.MoonAngularDiameterDegrees},{"moonPhase",sky.MoonPhase},{"stars",sky.StarsIntensity},
        {"clouds",{{"coverage",c.Coverage},{"density",c.Density},{"baseHeight",c.BaseHeightMeters},
            {"thickness",c.ThicknessMeters},{"scale",c.ScaleMeters},
            {"wind",Json::array({c.WindMetersPerSecond[0],c.WindMetersPerSecond[1]})},{"time",c.TimeSeconds},
            {"mode",mode},{"animate",c.Animate},{"shadowStrength",c.ShadowStrength}}}};
}
AtmosphereSky ReadAtmosphere(const Json& j, std::uint64_t version) {
    AtmosphereSky sky;
    sky.GroundLevelMeters = Float(j.at("groundLevel"));
    sky.Haze = Float(j.at("haze"));
    sky.Exposure = Float(j.at("exposure"));
    sky.SunVisible = j.at("sunVisible").get<bool>();
    sky.MoonVisible = j.at("moonVisible").get<bool>();
    sky.MoonDirection = Vector(j.at("moonDirection"));
    sky.MoonAngularDiameterDegrees = Float(j.at("moonDiameter"));
    sky.MoonPhase = Float(j.at("moonPhase"));
    sky.StarsIntensity = Float(j.at("stars"));
    const auto& c = j.at("clouds");
    const auto& wind = c.at("wind");
    Require(wind.is_array() && wind.size() == 2, "Atmosphere wind requires two components.");
    sky.Clouds = {Float(c.at("coverage")), Float(c.at("density")), Float(c.at("baseHeight")),
        Float(c.at("thickness")), Float(c.at("scale")), {Float(wind[0]), Float(wind[1])}, Float(c.at("time"))};
    if (version >= DynamicSkySceneVersion) {
        const auto mode = c.at("mode").get<std::string>();
        Require(mode == "auto" || mode == "skybox" || mode == "volumetric","Unknown cloud render mode.");
        sky.Clouds.Mode = mode == "auto" ? CloudRenderMode::Auto : mode == "skybox" ? CloudRenderMode::Skybox : CloudRenderMode::Volumetric;
        sky.Clouds.Animate = c.at("animate").get<bool>();
        sky.Clouds.ShadowStrength = Float(c.at("shadowStrength"));
        sky.ReflectionIntensity = Float(j.at("reflectionIntensity"));
    } else {
        sky.Clouds.Mode = CloudRenderMode::Volumetric;
        sky.Clouds.Animate = false;
        sky.Clouds.ShadowStrength = 0;
        sky.ReflectionIntensity = 0;
    }
    return sky;
}
Json Settings(const ImportSettings& s) {
    return {{"generateMissingNormals",s.GenerateMissingNormals},{"maxFileBytes",s.MaxFileBytes},
        {"maxResourceBytes",s.MaxResourceBytes},{"maxVertices",s.MaxVertices},{"maxIndices",s.MaxIndices},
        {"maxNodes",s.MaxNodes},{"maxImageDimension",s.MaxImageDimension},
        {"importAnimations",s.ImportAnimations},{"importMaterials",s.ImportMaterials},
        {"animationBakeRate",s.AnimationBakeRate},{"maxAnimationSamples",s.MaxAnimationSamples},{"maxMorphTargets",s.MaxMorphTargets},{"textureDirectory",Utf8(s.TextureDirectory)}};
}
ImportSettings Settings(const Json& j) {
    ImportSettings s, ceiling;
    s.GenerateMissingNormals = j.at("generateMissingNormals").get<bool>();
    s.MaxFileBytes = static_cast<std::size_t>(UInt(j.at("maxFileBytes"),ceiling.MaxFileBytes));
    s.MaxResourceBytes = static_cast<std::size_t>(UInt(j.at("maxResourceBytes"),ceiling.MaxResourceBytes));
    s.MaxVertices = static_cast<std::size_t>(UInt(j.at("maxVertices"),ceiling.MaxVertices));
    s.MaxIndices = static_cast<std::size_t>(UInt(j.at("maxIndices"),ceiling.MaxIndices));
    s.MaxNodes = static_cast<std::size_t>(UInt(j.at("maxNodes"),ceiling.MaxNodes));
    s.MaxImageDimension = static_cast<int>(UInt(j.at("maxImageDimension"),ceiling.MaxImageDimension));
    Require(s.MaxFileBytes && s.MaxResourceBytes && s.MaxVertices && s.MaxIndices && s.MaxNodes && s.MaxImageDimension,"Import limits must be positive.");
    if (j.contains("maxMorphTargets")) {s.MaxMorphTargets=static_cast<std::size_t>(UInt(j.at("maxMorphTargets"),MaxMorphTargets));Require(s.MaxMorphTargets>0,"Invalid morph target budget.");}
    if (j.contains("importAnimations")) {s.ImportAnimations=j.at("importAnimations").get<bool>();}
    if (j.contains("importMaterials")) {s.ImportMaterials=j.at("importMaterials").get<bool>();}
    if (j.contains("animationBakeRate")) {s.AnimationBakeRate=Number(j.at("animationBakeRate"));Require(s.AnimationBakeRate>=1 && s.AnimationBakeRate<=240,"Invalid FBX bake rate.");}
    if (j.contains("maxAnimationSamples")) {s.MaxAnimationSamples=static_cast<std::size_t>(UInt(j.at("maxAnimationSamples"),ceiling.MaxAnimationSamples));Require(s.MaxAnimationSamples>0,"Animation sample budget must be positive.");}
    if (j.contains("textureDirectory")) {s.TextureDirectory=detail::PathFromUtf8(String(j.at("textureDirectory")));}
    return s;
}
Json SaveGarment(const GarmentData& garment,std::size_t body,std::size_t source) {
    const auto& spec = garment.Spec;
    const auto& fit = spec.Fit;
    Json result{{"style",static_cast<unsigned>(spec.Style)},{"body",body},
        {"size",fit.Size},{"shoeLengthMm",fit.ShoeLengthMm},{"widthPercent",fit.WidthPercent},
        {"lengthPercent",fit.LengthPercent},{"followBody",fit.FollowBody},{"simulateCloth",fit.SimulateCloth}};
    if (fit.FollowPose.has_value()) { result["followPose"] = *fit.FollowPose; }
    if (fit.Fabric!=GarmentFabric::Standard) { result["garmentFabric"]=static_cast<unsigned>(fit.Fabric); }
    if (source) {
        const auto& m = spec.CustomFabric;
        result["custom"] = {{"asset",source},{"reference",static_cast<unsigned>(spec.ReferenceBody)},
            {"region",static_cast<unsigned>(spec.Region)},{"pins",spec.CustomPins},
            {"offset",spec.OffsetMeters},{"rotation",spec.RotationDegrees},{"scale",spec.SourceScale},
            {"fabric",{{"density",m.SurfaceDensity},{"stretch",m.StretchCompliance},{"bend",m.BendCompliance},
                {"damping",m.Damping},{"airDrag",m.AirDrag},{"thickness",m.Thickness},{"friction",m.Friction},
                {"iterations",m.SolverIterations},{"weld",m.WeldSeams}}}};
    }
    return result;
}
ModelHandle ReadGarment(const Json& recipe,const std::unordered_map<std::uint64_t,ModelHandle>& models,std::uint64_t version) {
    const auto body = UInt(recipe.at("body"));
    Require(models.contains(body) && CanFitGarments(*models.at(body)),"Invalid garment body reference.");
    GarmentSpec spec;
    const auto lastStyle=version>=ExtendedGarmentSceneVersion ? GarmentStyle::HoodedCloak : GarmentStyle::Custom;
    spec.Style = static_cast<GarmentStyle>(UInt(recipe.at("style"),static_cast<unsigned>(lastStyle)));
    spec.Fit = {Float(recipe.at("size")),Float(recipe.at("shoeLengthMm")),Float(recipe.at("widthPercent")),
        Float(recipe.at("lengthPercent")),recipe.at("followBody").get<bool>(),recipe.at("simulateCloth").get<bool>(),{}};
    if (recipe.contains("followPose")) {
        Require(version >= GarmentPoseSceneVersion,"Explicit garment pose following requires Scene v24.");
        spec.Fit.FollowPose = recipe.at("followPose").get<bool>();
    }
    if (recipe.contains("garmentFabric")) {
        Require(version>=GarmentFabricSceneVersion,"Garment fabric presets require Scene v30.");
        spec.Fit.Fabric=static_cast<GarmentFabric>(UInt(recipe.at("garmentFabric"),static_cast<unsigned>(GarmentFabric::BodyHugging)));
    }
    Require(spec.Style != GarmentStyle::Custom || recipe.contains("custom"),"Invalid custom garment recipe.");
    if (recipe.contains("custom")) {
        const auto& custom = recipe.at("custom");
        const auto source = UInt(custom.at("asset"));
        Require(models.contains(source) && !models.at(source)->Garment,"Unknown garment source reference.");
        spec.Source = models.at(source);
        spec.ReferenceBody = static_cast<HumanPreset>(UInt(custom.at("reference"),static_cast<unsigned>(HumanPreset::Female)));
        spec.Region = static_cast<GarmentRegion>(UInt(custom.at("region"),static_cast<unsigned>(GarmentRegion::Hand)));
        const auto offset = Vector(custom.at("offset")), rotation = Vector(custom.at("rotation"));
        spec.OffsetMeters = {offset.X,offset.Y,offset.Z};
        spec.RotationDegrees = {rotation.X,rotation.Y,rotation.Z};
        spec.SourceScale = Float(custom.at("scale"));
        const auto& pins = custom.at("pins");
        Require(pins.is_array() && pins.size() <= MaxClothVertices,"Invalid garment pin list.");
        for (const auto& pin : pins) { spec.CustomPins.push_back(static_cast<std::uint32_t>(UInt(pin,MaxClothVertices-1))); }
        const auto& m = custom.at("fabric");
        spec.CustomFabric = {Float(m.at("density")),Float(m.at("stretch")),Float(m.at("bend")),Float(m.at("damping")),
            Float(m.at("airDrag")),Float(m.at("thickness")),Float(m.at("friction")),
            static_cast<unsigned>(UInt(m.at("iterations"),16)),m.at("weld").get<bool>()};
    }
    return MakeGarmentModel(models.at(body),spec);
}

void ValidateScene(const Scene& scene) {
    Require(scene.Size() <= MaxObjects,"Scene object limit exceeded.");
    (void)scene.MainCamera.ViewProjection(1); scene.ValidateLighting();
    for (auto id : scene.ObjectIds()) {
        std::size_t depth = 0;
        for (auto current = id; current; current = scene.GetObject(current).Parent) {
            Require(++depth <= MaxDepth,"Scene hierarchy exceeds 256 levels.");
        }
        depth = 0;
        for (auto current = id; current; current = scene.GetObject(current).LeaderPose) {
            Require(++depth <= MaxDepth, "Scene Leader Pose chain exceeds 256 levels.");
        }
        (void)scene.GetWorldTransform(id).NormalMatrix();
        (void)Materials(scene.GetObject(id));
    }
}
Error Failure(const std::filesystem::path& path) {
    try { throw; }
    catch (const std::bad_alloc& e) { return {ErrorCode::InsufficientResource,e.what(),"Reduce the scene size and resource budgets.",path}; }
    catch (const ImportError& e) {
        const auto code = e.Code == ImportErrorCode::UnsupportedFeature ? ErrorCode::UnsupportedFeature :
            e.Code == ImportErrorCode::ResourceLimit ? ErrorCode::InsufficientResource :
            e.Code == ImportErrorCode::InvalidData ? ErrorCode::InvalidData : ErrorCode::AssetLoad;
        return {code,e.what(),"Restore the referenced glTF/GLB and its resources, or check import settings.",path};
    }
    catch (const std::invalid_argument& e) { return {ErrorCode::InvalidData,e.what(),"Check the Minvex Scene/Pose schema, skeleton compatibility and supported limits.",path}; }
    catch (const Json::exception& e) { return {ErrorCode::InvalidData,e.what(),"Check the scene JSON field types, UTF-8 encoding and required fields.",path}; }
    catch (const std::exception& e) { return {ErrorCode::SceneIo,e.what(),"Check the scene path, permissions and available storage.",path}; }
}
} // namespace

namespace {
template<class T, class Write>
Json ParticleRangeJson(const ParticleRange<T>& range, Write write) {
    return Json::array({write(range.Min), write(range.Max)});
}

template<class T, class Read>
ParticleRange<T> ReadParticleRange(const Json& json, Read read) {
    Require(json.is_array() && json.size() == 2, "Invalid particle range.");
    return {read(json[0]), read(json[1])};
}

template<class T, class Write>
Json ParticleCurve(const std::vector<ParticleKey<T>>& keys, Write write) {
    auto result = Json::array();
    for (const auto& key : keys) { result.push_back(Json::array({key.Time, write(key.Value)})); }
    return result;
}

template<class T, class Read>
std::vector<ParticleKey<T>> ReadParticleCurve(const Json& json, Read read) {
    Require(json.is_array() && json.size() <= MaxParticleCurveKeys, "Invalid particle curve length.");
    std::vector<ParticleKey<T>> result;
    result.reserve(json.size());
    for (const auto& key : json) {
        Require(key.is_array() && key.size() == 2, "Invalid particle curve key.");
        result.push_back({Float(key[0]), read(key[1])});
    }
    return result;
}

bool HasAdvancedParticles(const ParticleEmitter& emitter) {
    const auto beam = emitter.Geometry.BeamTarget;
    return emitter.Collision.Source != ParticleColliderSource::Plane || emitter.Simulation != ParticleSimulation::Cpu ||
        emitter.Geometry.Type != ParticleRendererType::Sprite || emitter.Geometry.Mesh || beam.X != 0 || beam.Y != 1 || beam.Z != 0 ||
        emitter.EmitEvents || !emitter.EventRoutes.empty() || !emitter.Graph.Nodes.empty();
}

Json ParticleDefinition(const ParticleEffect& effect, const std::filesystem::path& base,
                        const std::filesystem::path& destination,
                        const std::unordered_map<const ModelAsset*,std::size_t>& assets) {
    auto emitters = Json::array();
    const auto vector = [](Vec3 value) { return Vector(value); };
    const auto scalar = [](float value) { return Json(value); };
    for (const auto& emitter : effect.Emitters()) {
        const auto& initial = emitter.Initial;
        const auto& spawn = emitter.Spawn;
        auto bursts = Json::array();
        for (const auto& burst : spawn.Bursts) { bursts.push_back(Json::array({burst.TimeSeconds, burst.Count})); }
        emitters.push_back({{"name", String(Json(emitter.Name))}, {"enabled", emitter.Enabled}, {"capacity", emitter.Capacity},
            {"space", static_cast<unsigned>(emitter.Space)}, {"blend", static_cast<unsigned>(emitter.Blend)},
            {"shape", static_cast<unsigned>(emitter.Shape)}, {"radius", emitter.Radius}, {"coneAngle", emitter.ConeAngle},
            {"radialSpeed", emitter.RadialSpeed}, {"drag", emitter.Drag}, {"aspectRatio", emitter.AspectRatio},
            {"maxDrawDistance", emitter.MaxDrawDistance},
            {"collision", {{"mode", static_cast<unsigned>(emitter.Collision.Mode)}, {"height", emitter.Collision.Height},
                           {"restitution", emitter.Collision.Restitution}}},
            {"trail", {{"seconds", emitter.Trail.Seconds}, {"segments", emitter.Trail.Segments}, {"width", emitter.Trail.Width}}},
            {"spawn", {{"rate", spawn.Rate}, {"duration", spawn.Duration}, {"delay", spawn.Delay},
                       {"cycles", spawn.Cycles}, {"bursts", std::move(bursts)}}},
            {"initial", {{"position", ParticleRangeJson(initial.Position, vector)}, {"velocity", ParticleRangeJson(initial.Velocity, vector)},
                         {"lifetime", ParticleRangeJson(initial.Lifetime, scalar)}, {"size", ParticleRangeJson(initial.Size, scalar)},
                         {"rotation", ParticleRangeJson(initial.Rotation, scalar)}, {"angularVelocity", ParticleRangeJson(initial.AngularVelocity, scalar)}}},
            {"acceleration", Vector(emitter.Acceleration)},
            {"color", ParticleCurve(emitter.ColorOverLife, [](const ParticleColor& color) { return Json(color); })},
            {"size", ParticleCurve(emitter.SizeOverLife, scalar)}});
        if (emitter.Collision.TargetGroups != AllParticleCollisionGroups) {
            emitters.back()["collision"]["targetGroups"] = emitter.Collision.TargetGroups;
        }
        const auto& flipbook = emitter.Flipbook;
        if (flipbook.Texture) {
            const auto& source = flipbook.Texture->Path();
            std::error_code error;
            Require(destination != source && !std::filesystem::equivalent(destination, source, error),
                    "A Scene cannot overwrite a source particle texture.");
            auto relative = std::filesystem::relative(source, base, error);
            if (error || relative.empty()) { relative = source; }
            emitters.back()["flipbook"] = {{"path", String(Utf8(relative))}, {"columns", flipbook.Columns},
                                           {"rows", flipbook.Rows}, {"cycles", flipbook.Cycles}};
        }
        if (HasAdvancedParticles(emitter)) {
            auto routes = Json::array(), nodes = Json::array();
            for (const auto& route : emitter.EventRoutes) {
                routes.push_back(Json::array({static_cast<unsigned>(route.Event), route.Target, route.Count}));
            }
            for (const auto& node : emitter.Graph.Nodes) {
                nodes.push_back(Json::array({static_cast<unsigned>(node.Op), node.A, node.B, node.Value}));
            }
            const auto& graph = emitter.Graph;
            emitters.back()["advanced"] = {
                {"collider", static_cast<unsigned>(emitter.Collision.Source)},
                {"simulation", static_cast<unsigned>(emitter.Simulation)},
                {"renderer", static_cast<unsigned>(emitter.Geometry.Type)},
                {"mesh", emitter.Geometry.Mesh ? assets.at(emitter.Geometry.Mesh.get()) : 0},
                {"beamTarget", Vector(emitter.Geometry.BeamTarget)}, {"emitEvents", emitter.EmitEvents},
                {"routes", std::move(routes)}, {"nodes", std::move(nodes)},
                {"outputs", Json::array({graph.Size, graph.Opacity, graph.Rotation, graph.Speed})}
            };
        }
    }
    return emitters;
}

struct ParticleTextures {
    std::unordered_map<std::filesystem::path, ParticleTextureHandle> Textures;
    std::size_t Bytes = 0;

    ParticleTextureHandle Read(const std::filesystem::path& path) {
        auto canonical = std::filesystem::canonical(path);
        const auto found = Textures.find(canonical);
        if (found != Textures.end()) { return found->second; }
        Require(Textures.size() < 32, "Too many particle textures.");
        auto texture = LoadParticleTexture(canonical);
        Bytes += texture->Pixels().size();
        Require(Bytes <= 64 * 1024 * 1024, "Scene particle texture budget exceeded.");
        return Textures.emplace(std::move(canonical), std::move(texture)).first->second;
    }
};

ParticleEffectHandle ReadParticleDefinition(const Json& json, const std::filesystem::path& base,
                                            ParticleTextures& textures, std::uint64_t version,
                                            const std::unordered_map<std::uint64_t, ModelHandle>& assets) {
    Require(json.is_array() && !json.empty() && json.size() <= MaxParticleEmittersPerEffect, "Invalid particle emitter list.");
    std::vector<ParticleEmitter> emitters;
    emitters.reserve(json.size());
    const auto vector = [](const Json& value) { return Vector(value); };
    for (const auto& value : json) {
        ParticleEmitter emitter;
        emitter.Name = String(value.at("name"));
        emitter.Enabled = value.at("enabled").get<bool>();
        emitter.Capacity = static_cast<std::size_t>(UInt(value.at("capacity"), MaxParticlesPerEmitter));
        emitter.Space = static_cast<ParticleSpace>(UInt(value.at("space"), 1));
        emitter.Blend = static_cast<ParticleBlend>(UInt(value.at("blend"), 1));
        emitter.Shape = static_cast<ParticleShape>(UInt(value.at("shape"), 3));
        emitter.Radius = Float(value.at("radius"));
        emitter.ConeAngle = Float(value.at("coneAngle"));
        emitter.RadialSpeed = Float(value.at("radialSpeed"));
        emitter.Drag = Float(value.at("drag"));
        emitter.AspectRatio = Float(value.at("aspectRatio"));
        if (const auto distance = value.find("maxDrawDistance"); distance != value.end()) { emitter.MaxDrawDistance = Float(*distance); }
        if (const auto collision = value.find("collision"); collision != value.end()) {
            emitter.Collision = {static_cast<ParticleCollision>(UInt(collision->at("mode"), 2)),
                Float(collision->at("height")), Float(collision->at("restitution"))};
            if (collision->contains("targetGroups")) {
                Require(version >= CollisionGroupsSceneVersion, "Particle target groups require Scene v18.");
                emitter.Collision.TargetGroups = static_cast<std::uint32_t>(UInt(collision->at("targetGroups"), AllParticleCollisionGroups));
            }
        }
        if (const auto trail = value.find("trail"); trail != value.end()) {
            emitter.Trail = {Float(trail->at("seconds")), static_cast<std::uint16_t>(UInt(trail->at("segments"), 8)),
                Float(trail->at("width"))};
        }
        emitter.Acceleration = Vector(value.at("acceleration"));
        const auto& spawn = value.at("spawn");
        emitter.Spawn.Rate = Float(spawn.at("rate"));
        emitter.Spawn.Duration = Number(spawn.at("duration"));
        emitter.Spawn.Delay = Number(spawn.at("delay"));
        emitter.Spawn.Cycles = static_cast<std::uint32_t>(UInt(spawn.at("cycles"), UINT32_MAX));
        const auto& bursts = spawn.at("bursts");
        Require(bursts.is_array() && bursts.size() <= MaxParticleBursts, "Invalid particle burst list.");
        for (const auto& entry : bursts) {
            Require(entry.is_array() && entry.size() == 2, "Invalid particle burst.");
            emitter.Spawn.Bursts.push_back({Number(entry[0]), static_cast<std::uint32_t>(UInt(entry[1], UINT32_MAX))});
        }
        const auto& initial = value.at("initial");
        emitter.Initial.Position = ReadParticleRange<Vec3>(initial.at("position"), vector);
        emitter.Initial.Velocity = ReadParticleRange<Vec3>(initial.at("velocity"), vector);
        emitter.Initial.Lifetime = ReadParticleRange<float>(initial.at("lifetime"), Float);
        emitter.Initial.Size = ReadParticleRange<float>(initial.at("size"), Float);
        emitter.Initial.Rotation = ReadParticleRange<float>(initial.at("rotation"), Float);
        emitter.Initial.AngularVelocity = ReadParticleRange<float>(initial.at("angularVelocity"), Float);
        emitter.SizeOverLife = ReadParticleCurve<float>(value.at("size"), Float);
        emitter.ColorOverLife = ReadParticleCurve<ParticleColor>(value.at("color"), [](const Json& color) {
            Require(color.is_array() && color.size() == 4, "Invalid particle RGBA color.");
            return ParticleColor{Float(color[0]), Float(color[1]), Float(color[2]), Float(color[3])};
        });
        if (const auto flipbook = value.find("flipbook"); flipbook != value.end()) {
            const auto path = detail::PathFromUtf8(String(flipbook->at("path")));
            Require(!path.empty(), "Particle flipbook path is empty.");
            emitter.Flipbook.Texture = textures.Read(base / path);
            emitter.Flipbook.Columns = static_cast<std::uint16_t>(UInt(flipbook->at("columns"), 64));
            emitter.Flipbook.Rows = static_cast<std::uint16_t>(UInt(flipbook->at("rows"), 64));
            emitter.Flipbook.Cycles = static_cast<std::uint16_t>(UInt(flipbook->at("cycles"), 64));
        }
        if (const auto advanced = value.find("advanced"); advanced != value.end()) {
            Require(version >= AdvancedParticleSceneVersion, "Advanced particle modules require Scene v16.");
            emitter.Collision.Source = static_cast<ParticleColliderSource>(UInt(advanced->at("collider"), 3));
            emitter.Simulation = static_cast<ParticleSimulation>(UInt(advanced->at("simulation"), 1));
            emitter.Geometry.Type = static_cast<ParticleRendererType>(UInt(advanced->at("renderer"), 3));
            emitter.Geometry.BeamTarget = Vector(advanced->at("beamTarget"));
            const auto mesh = UInt(advanced->at("mesh"));
            Require(!mesh || assets.contains(mesh), "Unknown particle mesh asset ID.");
            if (mesh) { emitter.Geometry.Mesh = assets.at(mesh); }
            emitter.EmitEvents = advanced->at("emitEvents").get<bool>();
            const auto& routes = advanced->at("routes");
            Require(routes.is_array() && routes.size() <= MaxParticleEventRoutes, "Invalid particle event route list.");
            for (const auto& route : routes) {
                Require(route.is_array() && route.size() == 3, "Invalid particle event route.");
                emitter.EventRoutes.push_back({static_cast<ParticleEventKind>(UInt(route[0], 2)),
                    static_cast<std::uint8_t>(UInt(route[1], MaxParticleEmittersPerEffect - 1)),
                    static_cast<std::uint16_t>(UInt(route[2], MaxParticlesPerEmitter))});
            }
            const auto& nodes = advanced->at("nodes");
            Require(nodes.is_array() && nodes.size() <= MaxParticleGraphNodes, "Invalid particle graph node list.");
            const auto nodeIndex = [](const Json& index) { return static_cast<std::uint8_t>(UInt(index, NoParticleNode)); };
            for (const auto& node : nodes) {
                Require(node.is_array() && node.size() == 4, "Invalid particle graph node.");
                emitter.Graph.Nodes.push_back({static_cast<ParticleNodeOp>(UInt(node[0], 9)),
                    nodeIndex(node[1]), nodeIndex(node[2]), Float(node[3])});
            }
            const auto& outputs = advanced->at("outputs");
            Require(outputs.is_array() && outputs.size() == 4, "Invalid particle graph outputs.");
            emitter.Graph.Size = nodeIndex(outputs[0]); emitter.Graph.Opacity = nodeIndex(outputs[1]);
            emitter.Graph.Rotation = nodeIndex(outputs[2]); emitter.Graph.Speed = nodeIndex(outputs[3]);
        }
        emitters.push_back(std::move(emitter));
    }
    return MakeParticleEffect(std::move(emitters));
}
} // namespace

Result<void> SaveScene(const Scene& scene, const std::filesystem::path& path, std::span<const ModelHandle> library) {
    try {
        Require(!path.empty(),"Scene path is empty."); ValidateScene(scene);
        // Model sources are canonical. Resolve directory aliases (e.g. macOS
        // /var -> /private/var) before computing portable relative references.
        const auto base = std::filesystem::weakly_canonical(std::filesystem::absolute(path).parent_path());
        Json root{{"format","MinvexScene"},{"assets",Json::array()},{"objects",Json::array()},{"blendTrees",Json::array()},{"sharedSkeletons",Json::array()}};
        const bool hasParticles = scene.HasParticleEffects();
        auto version = hasParticles ? ParticleSceneVersion : SceneVersion;
        if (hasParticles) { root["particleEffects"] = Json::array(); }
        TreeIds trees;
        std::unordered_map<const ParticleEffect*,std::size_t> particleEffects;
        std::unordered_map<const SharedSkeletonAsset*, std::size_t> skeletons;
        std::unordered_map<const ModelAsset*,std::size_t> assetIds;
        const std::function<void(const ModelHandle&)> addAsset = [&](const ModelHandle& model) {
            Require(bool(model),"Asset library contains an empty model handle.");
            if (assetIds.contains(model.get())) { return; }
            if (const auto& garment = model->Garment) {
                Require(garment->Body && CanFitGarments(*garment->Body),"Invalid garment wearer asset.");
                addAsset(garment->Body);
                if (const auto& source = garment->Spec.Source) {
                    Require(!source->SourcePath.empty() && !source->Garment,"Save custom garment source geometry as an importable asset.");
                    const auto protect = [&](const std::filesystem::path& assetPath) {
                        std::error_code error;
                        const auto destination = base/path.filename();
                        Require(destination != assetPath && !std::filesystem::equivalent(destination,assetPath,error),
                                "A Scene cannot overwrite a custom garment source or dependency.");
                    };
                    protect(source->SourcePath);
                    for (const auto& dependency : source->Dependencies) { protect(dependency); }
                    addAsset(source);
                }
            }
            Require(assetIds.size() < MaxAssets,"Scene asset limit exceeded.");
            const auto id = assetIds.size()+1;
            if (const auto& garment = model->Garment) {
                version = std::max(version,GarmentSceneVersion);
                if (garment->Spec.Fit.FollowPose.has_value()) { version = std::max(version,GarmentPoseSceneVersion); }
                if (garment->Spec.Fit.Fabric!=GarmentFabric::Standard) { version=std::max(version,GarmentFabricSceneVersion); }
                if (garment->Spec.Style==GarmentStyle::Dress || garment->Spec.Style==GarmentStyle::HoodedCloak) {
                    version=std::max(version,ExtendedGarmentSceneVersion);
                }
                const auto source = garment->Spec.Source ? assetIds.at(garment->Spec.Source.get()) : 0;
                root["assets"].push_back({{"id",id},{"garment",SaveGarment(*garment,assetIds.at(garment->Body.get()),source)}});
                assetIds.emplace(model.get(),id);
                return;
            }
            if (model->Terrain) {
                version = std::max(version, TerrainSceneVersion);
                if (const auto& surface=model->Terrain->Surface()) {
                    version=std::max(version,std::ranges::any_of(surface->Layers,HasTerrainDetail) ?
                        TerrainDetailSceneVersion:TerrainSurfaceSceneVersion);
                    if (std::ranges::any_of(surface->Layers,HasLargeTerrainTile)) {
                        version=std::max(version,LargeTerrainTileSceneVersion);
                    }
                }
                root["assets"].push_back({{"id",id},{"terrain",Terrain(*model->Terrain)}});
                assetIds.emplace(model.get(),id);
                return;
            }
            if (model->Human) {
                version = std::max(version, HumanSceneVersion);
                root["assets"].push_back({{"id",id},{"human",Human(*model->Human)}});
                assetIds.emplace(model.get(),id);
                return;
            }
            auto sourceSettings=model->Settings;
            if (!sourceSettings.TextureDirectory.empty()) {auto relative=std::filesystem::relative(sourceSettings.TextureDirectory,base);if (!relative.empty()) {sourceSettings.TextureDirectory=std::move(relative);}}
            const auto settings = Settings(sourceSettings); (void)Settings(settings);
            auto relative = std::filesystem::relative(model->SourcePath,base);
            if (relative.empty()) { relative = model->SourcePath; }
            root["assets"].push_back({{"id",id},{"path",String(Utf8(relative))},{"import",settings}});
            assetIds.emplace(model.get(),id);
        };
        for (const auto& model : library) { addAsset(model); }
        const auto objects = scene.ObjectIds();
        std::unordered_map<ObjectId,std::size_t> ids;
        for (auto id : objects) { ids.emplace(id,ids.size()+1); }
        for (auto id : objects) {
            const auto& object = scene.GetObject(id); const auto& t = object.LocalTransform;
            if (object.SharedSkeleton && !skeletons.contains(object.SharedSkeleton.get())) {
                Require(skeletons.size() < 1024, "Scene Shared Skeleton limit exceeded.");
                const auto sharedId = skeletons.size() + 1; skeletons.emplace(object.SharedSkeleton.get(), sharedId);
                root["sharedSkeletons"].push_back({{"id", sharedId}, {"definition", SharedSkeleton(*object.SharedSkeleton)}});
            }
            if (object.Model) { addAsset(object.Model); }
            if (object.Model && object.Animation.Tree()) {const auto& tree=object.Animation.Tree()->Tree;if (!trees.contains(tree.get())) {Require(trees.size()<1024,"Scene tree limit exceeded.");const auto treeId=trees.size()+1;trees.emplace(tree.get(),treeId);root["blendTrees"].push_back({{"id",treeId},{"model",assetIds.at(object.Model.get())},{"definition",TreeDefinition(*tree)}});}}
            const Json rotation = Json::array({t.Rotation.X,t.Rotation.Y,t.Rotation.Z,t.Rotation.W});
            root["objects"].push_back({{"id",ids.at(id)},{"parent",object.Parent ? ids.at(object.Parent) : 0},
                {"name",String(object.Name)},{"visible",object.Visible},{"asset",object.Model ? assetIds.at(object.Model.get()) : 0},
                {"position",Vector(t.Position)},{"rotation",rotation},{"scale",Vector(t.Scale)},{"animation",Animation(object,trees)},{"materials",Materials(object)},
                {"sharedSkeleton", object.SharedSkeleton ? skeletons.at(object.SharedSkeleton.get()) : 0},
                {"leaderPose", object.LeaderPose ? ids.at(object.LeaderPose) : 0}, {"sockets", Sockets(object.Sockets)}, {"attachmentSocket", String(object.AttachmentSocket)}});
            if (!object.UserKey.empty()) { root["objects"].back()["userKey"] = object.UserKey; }
            if (!object.UserMetadata.empty()) { root["objects"].back()["metadata"] = object.UserMetadata; }
            const bool blends = std::ranges::any_of(object.MaterialOverrides, [](const auto& entry) { return entry.second.AlphaBlend; });
            if (!object.UserKey.empty() || !object.UserMetadata.empty() || blends) { version = std::max(version, ExtendedSceneVersion); }
            if (std::ranges::any_of(root["objects"].back()["materials"], [](const Json& material) { return material.contains("pbrMaps"); })) {
                version = std::max(version, PbrMaterialSceneVersion);
            }
            if (object.ParticleCollisionGroups != DefaultParticleCollisionGroup) {
                root["objects"].back()["particleCollisionGroups"] = object.ParticleCollisionGroups;
                version = std::max(version, CollisionGroupsSceneVersion);
            }
            if (hasParticles) {
                const auto binding = scene.GetParticleEffect(id);
                if (binding) {
                    const auto [entry, added] = particleEffects.try_emplace(binding.Effect.get(), particleEffects.size() + 1);
                    if (added) {
                        for (const auto& emitter : binding.Effect->Emitters()) {
                            if (HasAdvancedParticles(emitter)) { version = std::max(version, AdvancedParticleSceneVersion); }
                            if (emitter.Collision.TargetGroups != AllParticleCollisionGroups) { version = std::max(version, CollisionGroupsSceneVersion); }
                            if (emitter.Geometry.Mesh) {
                                Require(!emitter.Geometry.Mesh->SourcePath.empty() || emitter.Geometry.Mesh->Terrain || emitter.Geometry.Mesh->Human,
                                        "A custom particle mesh requires a Scene asset source.");
                                const auto protect = [&](const std::filesystem::path& source) {
                                    if (source.empty()) { return; }
                                    const auto destination = base / path.filename();
                                    std::error_code error;
                                    Require(destination != source && !std::filesystem::equivalent(destination, source, error),
                                            "A Scene cannot overwrite a source particle mesh or dependency.");
                                };
                                protect(emitter.Geometry.Mesh->SourcePath);
                                for (const auto& dependency : emitter.Geometry.Mesh->Dependencies) { protect(dependency); }
                                addAsset(emitter.Geometry.Mesh);
                            }
                        }
                        root["particleEffects"].push_back({{"id", entry->second},
                            {"emitters", ParticleDefinition(*binding.Effect, base, base / path.filename(), assetIds)}});
                    }
                    root["objects"].back()["particles"] = {{"effect", entry->second}, {"seed", binding.Seed}};
                }
            }
        }
        const auto& c = scene.MainCamera; const auto& l = scene.Sun;
        const bool cinematic = c.Cinematic != CinematicCameraSettings{};
        if (cinematic) { version = std::max(version, CinematicCameraSceneVersion); }
        const auto& environment = scene.GetEnvironmentLighting();
        if (environment.Studio) {
            version = std::max(version,StudioSceneVersion);
            root["studioLighting"] = {{"rotation",environment.RotationRadians},{"intensity",environment.Intensity}};
        }
        if (const auto& sky = scene.GetAtmosphereSky()) {
            version = std::max(version,DynamicSkySceneVersion);
            root["atmosphere"] = WriteAtmosphere(*sky);
        }
        if (const auto& water=scene.GetWaterSurface()) {
            version=std::max(version,WaterSceneVersion);
            root["water"]={{"center",Vector(water->Center)},
                {"halfSize",Json::array({water->HalfSizeMeters[0],water->HalfSizeMeters[1]})},
                {"shallow",Vector(water->ShallowColor)},{"deep",Vector(water->DeepColor)},
                {"clarity",water->ClarityMeters},{"ripples",water->RippleStrength},
                {"time",water->TimeSeconds},{"animate",water->Animate}};
        }
        root["version"] = version;
        if (version >= ParticleSceneVersion && !hasParticles) { root["particleEffects"] = Json::array(); }
        root["camera"] = {{"position",Vector(c.Position)},{"target",Vector(c.Target)},{"up",Vector(c.Up)},
            {"fov",c.VerticalFovRadians},{"near",c.NearPlane},{"far",c.FarPlane},{"projection",c.Projection == CameraProjection::Orthographic ? "orthographic":"perspective"},{"orthographicHeight",c.OrthographicHeight}};
        if (version >= CinematicCameraSceneVersion) { root["camera"]["cinematic"] = WriteCinematicCamera(c.Cinematic); }
        root["light"] = {{"direction",Vector(l.Direction)},{"color",Vector(l.Color)},{"intensity",l.Intensity},{"ambient",l.Ambient}};
        root["ambientLight"]={{"color",Vector(scene.Ambient.Color)},{"intensity",scene.Ambient.Intensity}};root["localShadowResolution"]=scene.LocalShadowResolution;
        root["pointLights"]=Json::array();for (const auto& light:scene.PointLights) {root["pointLights"].push_back({{"position",Vector(light.Position)},{"color",Vector(light.Color)},{"intensity",light.Intensity},{"range",light.Range},{"shadow",Shadow(light.Shadow)}});}
        root["spotLights"]=Json::array();for (const auto& light:scene.SpotLights) {root["spotLights"].push_back({{"position",Vector(light.Position)},{"direction",Vector(light.Direction)},{"color",Vector(light.Color)},{"intensity",light.Intensity},{"range",light.Range},{"inner",light.InnerConeRadians},{"outer",light.OuterConeRadians},{"shadow",Shadow(light.Shadow)}});}
        root["rectLights"]=Json::array();for (const auto& light:scene.RectLights) {root["rectLights"].push_back({{"position",Vector(light.Position)},{"direction",Vector(light.Direction)},{"up",Vector(light.Up)},{"color",Vector(light.Color)},{"intensity",light.Intensity},{"range",light.Range},{"width",light.Width},{"height",light.Height},{"twoSided",light.TwoSided}});}
        WriteJson(root,path);
        return Result<void>::Success();
    } catch (...) {
        return Result<void>::Failure(Failure(path));
    }
}

Result<SceneArchive> LoadScene(const std::filesystem::path& path, AssetRegistry& registry) {
    try {
        const auto root = ReadJson(path); const auto version = UInt(root.at("version"));
        Require(detail::MatchesDocumentFormat(root.at("format"), "MinvexScene") && (version >= 1 && version <= ExtendedGarmentSceneVersion),"Unsupported scene format/version.");
        const auto& assets = root.at("assets"); const auto& objects = root.at("objects");
        Require(assets.is_array() && assets.size() <= MaxAssets,"Invalid scene asset list.");
        Require(objects.is_array() && objects.size() <= MaxObjects,"Invalid scene object list.");
        SceneArchive archive;
        auto& scene = archive.World;
        std::unordered_map<std::uint64_t,ObjectId> ids;
        std::unordered_map<std::uint64_t,ModelHandle> models;
        std::unordered_map<std::uint64_t,std::size_t> assetIndices;
        for (std::size_t i = 0; i < assets.size(); ++i) {
            const auto id = UInt(assets[i].at("id"));
            Require(id && assetIndices.emplace(id,i).second,"Duplicate/zero asset ID.");
            const bool terrain = assets[i].contains("terrain"), human = assets[i].contains("human"), garment = assets[i].contains("garment");
            if (terrain || human || garment) {
                Require(unsigned(terrain)+unsigned(human)+unsigned(garment) == 1 &&
                    version >= (garment ? GarmentSceneVersion : human ? HumanSceneVersion : TerrainSceneVersion) &&
                    !assets[i].contains("path") && !assets[i].contains("import"),"Invalid embedded Scene asset.");
                continue;
            }
            (void)String(assets[i].at("path")); (void)Settings(assets[i].at("import"));
            if (version>=8) {Require(assets[i].at("import").contains("maxMorphTargets"),"Scene v8 is missing the morph budget.");}
            if (version>=4) {for (const auto* field:{"importAnimations","importMaterials","animationBakeRate","maxAnimationSamples","textureDirectory"}) {Require(assets[i].at("import").contains(field),"Scene v4 is missing Import settings.");}}
        }
        for (const auto& object : objects) {
            Require(version >= ParticleSceneVersion || !object.contains("particles"), "Particle bindings require Scene v15.");
            Require(version >= ExtendedSceneVersion || (!object.contains("userKey") && !object.contains("metadata")), "User keys and metadata require Scene v17.");
            const auto id = UInt(object.at("id"));
            Require(id && !ids.contains(id),"Duplicate/zero object ID.");
            const auto runtimeId = scene.CreateObject(String(object.at("name")));
            ids.emplace(id,runtimeId);
            if (object.contains("userKey")) { scene.SetUserKey(runtimeId, String(object.at("userKey"))); }
            if (object.contains("particleCollisionGroups")) {
                Require(version >= CollisionGroupsSceneVersion, "Particle collision groups require Scene v18.");
                scene.SetParticleCollisionGroups(runtimeId, static_cast<std::uint32_t>(UInt(object.at("particleCollisionGroups"), AllParticleCollisionGroups)));
            }
            if (object.contains("metadata")) {
                const auto& metadata = object.at("metadata");
                Require(metadata.is_object() && metadata.size() <= MaxSceneObjectMetadataEntries, "Invalid Scene metadata object.");
                for (const auto& [key, value] : metadata.items()) {
                    scene.SetUserMetadata(runtimeId, key, String(value));
                }
            }
            Transform t; t.Position = Vector(object.at("position")); t.Scale = Vector(object.at("scale"));
            const auto& rotation = object.at("rotation"); Require(rotation.is_array() && rotation.size() == 4,"Expected a quaternion.");
            t.Rotation = {Float(rotation[0]),Float(rotation[1]),Float(rotation[2]),Float(rotation[3])};
            scene.SetTransform(runtimeId,t); scene.SetVisible(runtimeId,object.at("visible").get<bool>());
            const auto asset = UInt(object.at("asset")); Require(!asset || assetIndices.contains(asset),"Object references an unknown asset.");
        }
        // Validate ancestry before assigning it, bounding adversarial chains/cycles.
        std::unordered_map<std::uint64_t,std::uint64_t> parents;
        for (const auto& object : objects) {
            const auto id = UInt(object.at("id")), parent = UInt(object.at("parent"));
            Require(!parent || ids.contains(parent),"Unknown parent ID."); parents.emplace(id,parent);
        }
        for (const auto& [id,parent] : parents) {
            std::size_t depth = 0;
            for (auto current = id; current; current = parents.at(current)) { Require(++depth <= MaxDepth,"Cyclic or too-deep scene hierarchy."); }
            if (parent) { scene.SetParent(ids.at(id),ids.at(parent)); }
        }
        const auto& c = root.at("camera");
        scene.MainCamera = {Vector(c.at("position")),Vector(c.at("target")),Vector(c.at("up")),Float(c.at("fov")),Float(c.at("near")),Float(c.at("far"))};
        if (version >= 5) {const auto projection=String(c.at("projection"));Require(projection == "perspective" || projection == "orthographic","Unknown camera projection.");scene.MainCamera.Projection=projection == "orthographic" ? CameraProjection::Orthographic:CameraProjection::Perspective;scene.MainCamera.OrthographicHeight=Float(c.at("orthographicHeight"));}
        Require(c.contains("cinematic") == (version >= CinematicCameraSceneVersion), "Cinematic camera settings require Scene v20 or later.");
        if (version >= CinematicCameraSceneVersion) {
            scene.MainCamera.Cinematic = ReadCinematicCamera(c.at("cinematic"));
        }
        const auto& l = root.at("light");
        scene.Sun = {Vector(l.at("direction")),Vector(l.at("color")),Float(l.at("intensity")),Float(l.at("ambient"))};
        const bool hasStudio = root.contains("studioLighting");
        Require((!hasStudio || version >= StudioSceneVersion) && (version != StudioSceneVersion || hasStudio),
            "Studio lighting requires Scene v23 or later.");
        if (hasStudio) {
            const auto& studio = root.at("studioLighting");
            scene.SetEnvironmentLighting({.RotationRadians=Float(studio.at("rotation")),
                .Intensity=Float(studio.at("intensity")),.Studio=true});
        }
        const bool hasAtmosphere = root.contains("atmosphere");
        Require((!hasAtmosphere || version >= AtmosphereSceneVersion) &&
                ((version != AtmosphereSceneVersion && version != DynamicSkySceneVersion) || hasAtmosphere),
                "Atmosphere requires Scene v27 or later.");
        if (hasAtmosphere) { scene.SetAtmosphereSky(ReadAtmosphere(root.at("atmosphere"),version)); }
        Require(!root.contains("water") || version >= WaterSceneVersion,"Water requires Scene v29.");
        if (root.contains("water")) {
            const auto& water=root.at("water");
            const auto& size=water.at("halfSize");
            Require(size.is_array() && size.size()==2,"Water half-size requires two components.");
            scene.SetWaterSurface(WaterSurface{Vector(water.at("center")),{Float(size[0]),Float(size[1])},
                Vector(water.at("shallow")),Vector(water.at("deep")),Float(water.at("clarity")),
                Float(water.at("ripples")),Float(water.at("time")),water.at("animate").get<bool>()});
        }
        if (version >= 3) {
            const auto& points=root.at("pointLights");const auto& spots=root.at("spotLights");Require(points.is_array() && spots.is_array() && points.size()+spots.size() <= MaxLocalLights,"Invalid local light arrays.");
            for (const auto& p:points) {scene.PointLights.push_back({Vector(p.at("position")),Vector(p.at("color")),Float(p.at("intensity")),Float(p.at("range"))});}
            for (const auto& p:spots) {scene.SpotLights.push_back({Vector(p.at("position")),Vector(p.at("direction")),Vector(p.at("color")),Float(p.at("intensity")),Float(p.at("range")),Float(p.at("inner")),Float(p.at("outer"))});}
        }
        if (version>=13) {
            const auto& ambient=root.at("ambientLight");scene.Ambient={Vector(ambient.at("color")),Float(ambient.at("intensity"))};scene.LocalShadowResolution=static_cast<int>(UInt(root.at("localShadowResolution"),1024));
            for (std::size_t i=0;i<scene.PointLights.size();++i) {scene.PointLights[i].Shadow=Shadow(root.at("pointLights")[i].at("shadow"));}
            for (std::size_t i=0;i<scene.SpotLights.size();++i) {scene.SpotLights[i].Shadow=Shadow(root.at("spotLights")[i].at("shadow"));}
            const auto& rects=root.at("rectLights");Require(rects.is_array()&&rects.size()<=MaxRectLights,"Invalid rectangle light array.");
            for (const auto& r:rects) {scene.RectLights.push_back({Vector(r.at("position")),Vector(r.at("direction")),Vector(r.at("up")),Vector(r.at("color")),Float(r.at("intensity")),Float(r.at("width")),Float(r.at("height")),Float(r.at("range")),r.at("twoSided").get<bool>()});}
        }
        ValidateScene(scene);
        const auto base = std::filesystem::weakly_canonical(std::filesystem::absolute(path).parent_path());
        for (const auto& asset : assets) {
            if (asset.contains("garment")) { continue; }
            if (asset.contains("terrain") || asset.contains("human")) {
                auto model = asset.contains("human") ? Human(asset.at("human")) : MakeTerrainModel(Terrain(asset.at("terrain"),version));
                models.emplace(UInt(asset.at("id")),model);
                archive.Assets.push_back(std::move(model));
                continue;
            }
            const auto reference = detail::PathFromUtf8(String(asset.at("path")));
            Require(!reference.empty(),"Empty asset path.");
            auto settings=Settings(asset.at("import"));if (!settings.TextureDirectory.empty() && settings.TextureDirectory.is_relative()) {settings.TextureDirectory=base/settings.TextureDirectory;}
            auto model = registry.LoadModel(base/reference,settings);
            models.emplace(UInt(asset.at("id")),model);
            if (std::find(archive.Assets.begin(),archive.Assets.end(),model) == archive.Assets.end()) { archive.Assets.push_back(std::move(model)); }
        }
        for (const auto& asset : assets) {
            if (!asset.contains("garment")) { continue; }
            auto model = ReadGarment(asset.at("garment"),models,version);
            models.emplace(UInt(asset.at("id")),model);
            archive.Assets.push_back(std::move(model));
        }
        Trees trees;
        if (version>=9) {const auto& saved=root.at("blendTrees");Require(saved.is_array() && saved.size()<=1024,"Invalid scene tree list.");for (const auto& entry:saved) {const auto id=UInt(entry.at("id")),asset=UInt(entry.at("model"));Require(id && !trees.contains(id) && models.contains(asset),"Invalid/duplicate tree ID or model reference.");trees.emplace(id,TreeDefinition(entry.at("definition"),*models.at(asset)));}}
        for (const auto& object : objects) {
            const auto asset = UInt(object.at("asset"));
            if (asset && !models.at(asset)->Garment) { scene.SetModel(ids.at(UInt(object.at("id"))),models.at(asset)); }
        }
        for (const auto& object : objects) {
            const auto asset = UInt(object.at("asset"));
            if (asset && models.at(asset)->Garment) { scene.SetModel(ids.at(UInt(object.at("id"))),models.at(asset)); }
            if (version >= 2) { Animation(object.at("animation"),scene,ids.at(UInt(object.at("id"))),version>=6,version>=8,version>=9 ? &trees:nullptr,version>=10,version>=11); }
            if (version>=7) {Materials(object.at("materials"),scene,ids.at(UInt(object.at("id"))),version);}
        }
        if (version >= 12) {
            std::unordered_map<std::uint64_t, SharedSkeletonHandle> skeletons;
            const auto& definitions = root.at("sharedSkeletons"); Require(definitions.is_array() && definitions.size() <= 1024, "Invalid shared skeleton list.");
            for (const auto& value : definitions) {
                const auto id = UInt(value.at("id")); Require(id && !skeletons.contains(id), "Duplicate/zero Shared Skeleton ID.");
                skeletons.emplace(id, SharedSkeleton(value.at("definition")));
            }
            std::unordered_map<std::uint64_t, std::uint64_t> leaders;
            for (const auto& object : objects) {
                const auto savedId = UInt(object.at("id")), id = ids.at(savedId), shared = UInt(object.at("sharedSkeleton")), leader = UInt(object.at("leaderPose"));
                Require(!shared || skeletons.contains(shared), "Unknown Shared Skeleton ID."); Require(!leader || ids.contains(leader), "Unknown Leader Pose object ID.");
                if (shared) { scene.SetSharedSkeleton(id, skeletons.at(shared)); }
                for (const auto& socket : Sockets(object.at("sockets"))) { scene.SetSocket(id, socket); }
                leaders.emplace(savedId, leader);
            }
            for (const auto& [id, leader] : leaders) {
                std::size_t depth = 0;
                for (auto current = id; current; current = leaders.at(current)) { Require(++depth <= MaxDepth, "Cyclic or too-deep Leader Pose chain."); }
                if (leader) { scene.SetLeaderPose(ids.at(id), ids.at(leader)); }
            }
            for (const auto& object : objects) {
                const auto name = String(object.at("attachmentSocket")); if (name.empty()) { continue; }
                const auto id = ids.at(UInt(object.at("id"))); const auto& instance = scene.GetObject(id);
                Require(instance.Parent != NoObject, "Socket attachment requires a parent.");
                scene.AttachToSocket(id, instance.Parent, name, instance.LocalTransform);
            }
        }
        if (version >= ParticleSceneVersion) {
            const auto& definitions = root.at("particleEffects");
            Require(definitions.is_array() && definitions.size() <= MaxParticleEmittersPerScene, "Invalid particle effect library.");
            std::unordered_map<std::uint64_t, ParticleEffectHandle> effects;
            ParticleTextures textures;
            for (const auto& definition : definitions) {
                const auto id = UInt(definition.at("id"));
                Require(id && !effects.contains(id), "Duplicate or zero particle effect ID.");
                effects.emplace(id, ReadParticleDefinition(definition.at("emitters"), base, textures, version, models));
            }
            for (const auto& object : objects) {
                const auto binding = object.find("particles");
                if (binding == object.end()) { continue; }
                const auto effect = UInt(binding->at("effect"));
                Require(effect && effects.contains(effect), "Unknown particle effect ID.");
                scene.SetParticleEffect(ids.at(UInt(object.at("id"))), effects.at(effect),
                    static_cast<std::uint32_t>(UInt(binding->at("seed"), UINT32_MAX)));
            }
        }
        ValidateScene(scene);
        return Result<SceneArchive>::Success(std::move(archive));
    } catch (...) { return Result<SceneArchive>::Failure(Failure(path)); }
}

Result<void> SavePose(const PoseAsset& pose, const SkeletonAsset& skeleton, const std::filesystem::path& path) {
    try {
        ValidateSkeleton(skeleton); auto root = Pose(pose,skeleton); root["format"] = "MinvexPose"; root["version"] = 1;
        WriteJson(root,path); return Result<void>::Success();
    } catch (...) { return Result<void>::Failure(Failure(path)); }
}
Result<PoseAsset> LoadPose(const std::filesystem::path& path, const SkeletonAsset& skeleton) {
    try {
        ValidateSkeleton(skeleton); const auto root = ReadJson(path);
        Require(detail::MatchesDocumentFormat(root.at("format"), "MinvexPose") && UInt(root.at("version")) == 1,"Unsupported pose format/version.");
        return Result<PoseAsset>::Success(Pose(root,skeleton));
    } catch (...) { return Result<PoseAsset>::Failure(Failure(path)); }
}

} // namespace lv
