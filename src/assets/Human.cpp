#include <minvex/Human.h>

#include "HumanAnimation.h"
#include <minvex/Optimization.h>

#include "HumanFields.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace lv {
namespace {
constexpr std::uint8_t MaleData[]{
#include "Male.inc"
};
constexpr std::uint8_t FemaleData[]{
#include "Female.inc"
};

constexpr float SourceHeight = 2.f;
constexpr float PositionUnit = 1.f / 12000.f;
constexpr float ShoulderHeight = 1.625f;

struct RestJoint {
    std::string Name;
    JointId Parent;
    Vec3 Head;
    Quaternion Rotation;
};
struct SourceBody {
    MeshData Mesh;
    std::vector<RestJoint> Joints;
    Vec3 Hip, Knee, Ankle, Neck, Shoulder, Elbow, Wrist;

    explicit SourceBody(std::span<const std::uint8_t> data) {
        // Payload layout matches tools/PrepareHumanModels.py. Only compiled-in data is read.
        std::size_t offset = 0;
        const auto byte = [&] {
            if (offset == data.size()) { throw std::logic_error("Truncated built-in human geometry."); }
            return data[offset++];
        };
        const auto word = [&] {
            const auto low = byte();
            return low + 256 * byte();
        };
        const auto signedWord = [&] {
            const auto value = word();
            return static_cast<float>(value < 32768 ? value : value - 65536);
        };
        const auto position = [&] {
            return Vec3{signedWord() * PositionUnit, signedWord() * PositionUnit, signedWord() * PositionUnit};
        };
        const auto vertexCount = word();
        const auto indexCount = word();
        const auto jointCount = byte();
        for (JointId i = 0; i < jointCount; ++i) {
            const auto parent = byte();
            const auto nameLength = byte();
            const auto head = position();
            constexpr float unit = 1.f / 32767.f;
            const Quaternion rotation{signedWord() * unit, signedWord() * unit,
                                      signedWord() * unit, signedWord() * unit};
            if (nameLength > data.size() - offset) { throw std::logic_error("Truncated built-in human bone name."); }
            std::string name(reinterpret_cast<const char*>(data.data() + offset), nameLength);
            offset += nameLength;
            if (parent != 255 && parent >= i) { throw std::logic_error("Built-in human bone order is invalid."); }
            Joints.push_back({std::move(name), parent == 255 ? NoJoint : JointId(parent), head, rotation});
        }
        for (int i = 0; i < vertexCount; ++i) {
            const auto p = position();
            Vertex vertex{{p.X, p.Y, p.Z}, {0, 1, 0}, {1, 1, 1, 1}};
            for (auto& joint : vertex.Joints) { joint = byte(); }
            for (auto& weight : vertex.Weights) { weight = byte() / 255.f; }
            Mesh.Vertices.push_back(vertex);
        }
        for (int i = 0; i < indexCount; ++i) { Mesh.Indices.push_back(word()); }
        if (offset != data.size()) { throw std::logic_error("Unexpected bytes in built-in human geometry."); }
        Mesh = OptimizeMesh(Mesh).Geometry;

        const auto head = [&](std::string_view name) {
            const auto found = std::find_if(Joints.begin(), Joints.end(), [&](const auto& joint) { return joint.Name == name; });
            if (found == Joints.end()) { throw std::logic_error("Built-in human landmark is missing."); }
            return found->Head;
        };
        Hip = head("Hip.L"); Knee = head("Shin.L"); Ankle = head("Foot.L");
        Neck = head("Neck"); Shoulder = head("UpperArm.L"); Elbow = head("Forearm.L"); Wrist = head("Palm.L");
    }
};

const SourceBody& Source(HumanPreset preset) {
    switch (preset) {
        case HumanPreset::Male: { static const SourceBody body(MaleData); return body; }
        case HumanPreset::Female: { static const SourceBody body(FemaleData); return body; }
    }
    throw std::invalid_argument("Unknown human preset.");
}

float Use(float request, float preset) { return request == 0 ? preset : request; }

void Check(float value, float minimum, float maximum, const char* message) {
    if (!(value >= minimum && value <= maximum)) { throw std::invalid_argument(message); }
}

HumanMeasurements Resolve(HumanPreset preset, const HumanMeasurements& request, float& bulk) {
    for (const auto& field : detail::HumanFields) {
        if (!std::isfinite(request.*field.Value) || request.*field.Value < 0) {
            throw std::invalid_argument(std::string(field.Label) + " must be finite and nonnegative.");
        }
    }
    const HumanMeasurements base = preset == HumanPreset::Male ?
        HumanMeasurements{178, 75, 99, 84, 98, 92, 58, 56, 39.5f, 55, 37, 32, 27} :
        HumanMeasurements{165, 60, 90, 74, 96, 85, 54, 52, 34.f, 54, 35, 27, 23};
    HumanMeasurements m;
    m.HeightCm = Use(request.HeightCm, base.HeightCm);
    Check(m.HeightCm, 135, 215, "Height must be between 135 and 215 cm.");
    const float stature = m.HeightCm / base.HeightCm;
    const float baseWeight = base.WeightKg * stature * stature;
    m.WeightKg = Use(request.WeightKg, std::clamp(baseWeight, 35.f, 155.f));
    Check(m.WeightKg, 35, 155, "Weight must be between 35 and 155 kg.");
    bulk = std::clamp(std::cbrt(m.WeightKg / baseWeight), .8f, 1.35f);

    // If one vertical measurement is automatic, trade leg for torso length while
    // keeping the preset head/neck proportion. Explicit lengths share the height budget.
    const float bodyLength = (base.LegLengthCm + base.TorsoLengthCm) * stature;
    m.LegLengthCm = Use(request.LegLengthCm, bodyLength - Use(request.TorsoLengthCm, base.TorsoLengthCm * stature));
    m.TorsoLengthCm = Use(request.TorsoLengthCm, bodyLength - m.LegLengthCm);
    m.ArmLengthCm = Use(request.ArmLengthCm, base.ArmLengthCm * stature);
    m.ShoulderWidthCm = Use(request.ShoulderWidthCm, base.ShoulderWidthCm * stature);
    Check(m.LegLengthCm / m.HeightCm, .43f, .60f, "Leg length must be 43–60% of height.");
    Check(m.TorsoLengthCm / m.HeightCm, .23f, .40f, "Torso length must be 23–40% of height.");
    Check((m.HeightCm - m.LegLengthCm - m.TorsoLengthCm) / m.HeightCm, .125f, .225f,
          "Leg and torso lengths must leave 12.5–22.5% of height for the head and neck.");
    Check(m.ArmLengthCm / m.HeightCm, .255f, .405f, "Arm length must be 25.5–40.5% of height.");
    Check(m.ShoulderWidthCm / m.HeightCm, .165f, .285f, "Shoulder width must be 16.5–28.5% of height.");

    constexpr float HumanMeasurements::* girths[]{&HumanMeasurements::ChestCm, &HumanMeasurements::WaistCm,
        &HumanMeasurements::HipsCm, &HumanMeasurements::ThighCm, &HumanMeasurements::CalfCm,
        &HumanMeasurements::UpperArmCm, &HumanMeasurements::ForearmCm};
    for (const auto field : girths) {
        const float target = base.*field * stature;
        m.*field = Use(request.*field, target * bulk);
        Check(m.*field / target, .67f, 1.48f, "Circumference is outside the supported range for this preset and height.");
    }
    Check(m.WaistCm / m.ChestCm, .60f, 1.36f, "Waist and chest circumferences are incompatible.");
    Check(m.WaistCm / m.HipsCm, .56f, 1.30f, "Waist and hip circumferences are incompatible.");
    Check(m.CalfCm / m.ThighCm, .42f, .91f, "Calf and thigh circumferences are incompatible.");
    Check(m.ForearmCm / m.UpperArmCm, .56f, 1.17f, "Forearm and upper arm circumferences are incompatible.");
    return m;
}

float Smooth(float from, float to, float x) {
    const float t = std::clamp((x - from) / (to - from), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

struct Knot { float At, Value; };
float Profile(float x, std::initializer_list<Knot> knots) {
    const auto* a = knots.begin();
    for (auto b = a + 1; b != knots.end(); ++b, ++a) {
        if (x <= b->At) { return std::lerp(a->Value, b->Value, Smooth(a->At, b->At, x)); }
    }
    return a->Value;
}

Vec3 Point(const Vertex& v) { return {v.Position[0], v.Position[1], v.Position[2]}; }
Vec3 Difference(Vec3 a, Vec3 b) { return {a.X - b.X, a.Y - b.Y, a.Z - b.Z}; }
Vec3 Cross(Vec3 a, Vec3 b) { return {a.Y*b.Z - a.Z*b.Y, a.Z*b.X - a.X*b.Z, a.X*b.Y - a.Y*b.X}; }

enum Section { Chest, Waist, Hips, Thigh, Calf, UpperArm, Forearm, SectionCount };
struct Shaper {
    const SourceBody& Rest;
    HumanPreset Preset;
    HumanMeasurements Target;
    float Bulk, Unit, HipY, NeckY, ShoulderX, WristX, HandScale;
    const std::array<float, SectionCount> Landmarks;
    std::array<float, SectionCount> Radius{1, 1, 1, 1, 1, 1, 1};

    Shaper(const SourceBody& rest, HumanPreset preset, HumanMeasurements target, float bulk)
        : Rest(rest), Preset(preset), Target(target), Bulk(bulk), Unit(target.HeightCm / (100.f * SourceHeight)),
          HipY(target.LegLengthCm / 100.f), NeckY((target.LegLengthCm + target.TorsoLengthCm) / 100.f),
          ShoulderX(target.ShoulderWidthCm / 200.f), WristX(ShoulderX + target.ArmLengthCm / 100.f),
          HandScale((preset == HumanPreset::Male ? .88f : 1.12f) * Unit),
          Landmarks{1.495f, preset == HumanPreset::Male ? 1.225f : 1.315f, 1.075f, .79f, .365f,
                    std::lerp(rest.Shoulder.X, rest.Elbow.X, .53f), std::lerp(rest.Elbow.X, rest.Wrist.X, .41f)} {}

    float Height(float y) const {
        if (y <= Rest.Hip.Y) { return y * HipY / Rest.Hip.Y; }
        if (y <= Rest.Neck.Y) { return std::lerp(HipY, NeckY, (y - Rest.Hip.Y) / (Rest.Neck.Y - Rest.Hip.Y)); }
        return std::lerp(NeckY, Target.HeightCm / 100.f, (y - Rest.Neck.Y) / (SourceHeight - Rest.Neck.Y));
    }

    float ArmX(float x) const {
        if (x <= Rest.Shoulder.X) { return x * ShoulderX / Rest.Shoulder.X; }
        if (x <= Rest.Wrist.X) { return std::lerp(ShoulderX, WristX, (x - Rest.Shoulder.X) / (Rest.Wrist.X - Rest.Shoulder.X)); }
        return WristX + (x - Rest.Wrist.X) * HandScale;
    }

    Vec3 Move(Vec3 p) const {
        const float x = std::abs(p.X);
        // Feet, joints and the neck stay restrained while nearby soft tissue gains volume.
        const float jointBulk = std::lerp(1.f, Bulk, .32f);
        const float body = Profile(p.Y, {{.86f, jointBulk}, {Landmarks[Hips], Radius[Hips]},
            {Landmarks[Waist], Radius[Waist]}, {Landmarks[Chest], Radius[Chest]}, {1.65f, jointBulk}, {1.81f, 1.f}});
        const float leg = Profile(p.Y, {{Rest.Ankle.Y, 1.f}, {Landmarks[Calf], Radius[Calf]},
            {Rest.Knee.Y, jointBulk}, {Landmarks[Thigh], Radius[Thigh]}, {Rest.Hip.Y, Radius[Hips]}});
        const float pelvis = Smooth(.85f, 1.045f, p.Y);
        const float legCenter = p.Y <= Rest.Knee.Y ?
            std::lerp(Rest.Ankle.X, Rest.Knee.X, Smooth(Rest.Ankle.Y, Rest.Knee.Y, p.Y)) :
            std::lerp(Rest.Knee.X, Rest.Hip.X, Smooth(Rest.Knee.Y, Rest.Hip.Y, p.Y));
        // Around each leg's own axis, limit medial expansion by the body's midline.
        const float legX = x < legCenter ? x / std::lerp(leg, 1.f, x / legCenter) :
                                          legCenter + (x - legCenter) * leg;
        const float legZ = p.Y <= Rest.Knee.Y ?
            std::lerp(Rest.Ankle.Z, Rest.Knee.Z, Smooth(Rest.Ankle.Y, Rest.Knee.Y, p.Y)) :
            std::lerp(Rest.Knee.Z, Rest.Hip.Z, Smooth(Rest.Knee.Y, Rest.Hip.Y, p.Y));
        const float torsoZ = -.034f;
        const float chestProfile = Smooth(1.435f, 1.515f, p.Y) * (1.f - Smooth(1.545f, 1.63f, p.Y));
        const float pectoralDepth = Preset == HumanPreset::Male ?
            .028f * chestProfile * Smooth(torsoZ, .13f, p.Z) * Smooth(.015f, .11f, x) : 0.f;
        const Vec3 trunk{std::copysign(Unit * std::lerp(legX, x * body, pelvis), p.X), Height(p.Y),
            Unit * std::lerp(legZ + (p.Z - legZ) * leg, torsoZ + (p.Z - torsoZ) * body - pectoralDepth, pelvis)};

        const float armBlend = Smooth(.095f, Rest.Shoulder.X, x) * Smooth(1.515f, 1.57f, p.Y) *
                               (1.f - Smooth(1.69f, 1.76f, p.Y));
        const float arm = Profile(x, {{Rest.Shoulder.X, jointBulk}, {Landmarks[UpperArm], Radius[UpperArm]},
            {Rest.Elbow.X, jointBulk}, {Landmarks[Forearm], Radius[Forearm]}, {Rest.Wrist.X, 1.f}});
        const float armZ = x <= Rest.Elbow.X ?
            std::lerp(Rest.Shoulder.Z, Rest.Elbow.Z, Smooth(Rest.Shoulder.X, Rest.Elbow.X, x)) :
            std::lerp(Rest.Elbow.Z, Rest.Wrist.Z, Smooth(Rest.Elbow.X, Rest.Wrist.X, x));
        return {std::lerp(trunk.X, std::copysign(ArmX(x), p.X), armBlend),
                std::lerp(trunk.Y, Height(ShoulderHeight) + (p.Y - ShoulderHeight) * Unit * arm, armBlend),
                std::lerp(trunk.Z, (armZ + (p.Z - armZ) * arm) * Unit, armBlend)};
    }

    void Map(MeshData& mesh) const {
        for (std::size_t i = 0; i < mesh.Vertices.size(); ++i) {
            const auto p = Move(Point(Rest.Mesh.Vertices[i]));
            mesh.Vertices[i].Position = {p.X, p.Y, p.Z};
        }
    }

    float Measure(const MeshData& mesh, Section region) const {
        const bool alongArm = region >= UpperArm;
        const float cut = alongArm ? ArmX(Landmarks[region]) : Height(Landmarks[region]);
        const auto axis = [alongArm](Vec3 p) { return alongArm ? p.X : p.Y; };
        float length = 0;
        for (std::size_t i = 0; i < mesh.Indices.size(); i += 3) {
            const auto a = Point(mesh.Vertices[mesh.Indices[i]]);
            const auto b = Point(mesh.Vertices[mesh.Indices[i+1]]);
            const auto c = Point(mesh.Vertices[mesh.Indices[i+2]]);
            if (region == Thigh || region == Calf) {
                if (a.X + b.X + c.X < 0) { continue; }
            }
            if (alongArm) {
                // Only the positive-X arm. A wide torso or a leg can also cross this plane.
                const auto restA = Point(Rest.Mesh.Vertices[mesh.Indices[i]]);
                const auto restB = Point(Rest.Mesh.Vertices[mesh.Indices[i+1]]);
                const auto restC = Point(Rest.Mesh.Vertices[mesh.Indices[i+2]]);
                if (std::min({restA.X, restB.X, restC.X}) < Rest.Shoulder.X - .03f ||
                    std::min({restA.Y, restB.Y, restC.Y}) < 1.51f) { continue; }
            }
            std::array<Vec3, 2> points;
            std::size_t count = 0;
            const Vec3 ring[]{a, b, c, a};
            for (int edge = 0; edge < 3; ++edge) {
                const auto from = ring[edge], to = ring[edge+1];
                const float start = axis(from), end = axis(to);
                if ((start < cut) == (end < cut)) { continue; }
                const float t = (cut - start) / (end - start);
                points[count++] = {std::lerp(from.X, to.X, t), std::lerp(from.Y, to.Y, t), std::lerp(from.Z, to.Z, t)};
            }
            if (count == 2) {
                const auto d = Difference(points[1], points[0]);
                length += alongArm ? std::hypot(d.Y, d.Z) : std::hypot(d.X, d.Z);
            }
        }
        return length * 100.f;
    }

    void Fit(MeshData& mesh) {
        const float target[]{Target.ChestCm, Target.WaistCm, Target.HipsCm, Target.ThighCm,
                             Target.CalfCm, Target.UpperArmCm, Target.ForearmCm};
        for (int step = 0; step < 24; ++step) {
            Map(mesh);
            bool fitted = true;
            for (std::size_t i = 0; i < SectionCount; ++i) {
                const float current = Measure(mesh, static_cast<Section>(i));
                if (std::abs(current - target[i]) <= .25f) { continue; }
                fitted = false;
                Radius[i] = std::clamp(Radius[i] * std::lerp(1.f, target[i] / std::max(current, 1.f), .9f), .48f, 2.05f);
            }
            if (fitted) { return; }
        }
        throw std::invalid_argument("The requested circumferences cannot be fitted together on this human preset.");
    }
};

Bounds FinishGeometry(MeshData& mesh) {
    const float inf = std::numeric_limits<float>::infinity();
    Bounds bounds{{inf, inf, inf}, {-inf, -inf, -inf}};
    std::vector<Vec3> normals(mesh.Vertices.size());
    for (std::size_t i = 0; i < mesh.Indices.size(); i += 3) {
        const auto a = mesh.Indices[i], b = mesh.Indices[i+1], c = mesh.Indices[i+2];
        const auto origin = Point(mesh.Vertices[a]);
        const auto n = Cross(Difference(Point(mesh.Vertices[b]), origin), Difference(Point(mesh.Vertices[c]), origin));
        for (const auto index : {a, b, c}) {
            auto& normal = normals[index];
            normal = {normal.X + n.X, normal.Y + n.Y, normal.Z + n.Z};
        }
    }
    for (std::size_t i = 0; i < mesh.Vertices.size(); ++i) {
        auto& vertex = mesh.Vertices[i];
        const auto p = Point(vertex), n = normals[i];
        const auto length = std::hypot(n.X, n.Y, n.Z);
        if (length > 0.f) { vertex.Normal = {n.X / length, n.Y / length, n.Z / length}; }
        bounds.Min = {std::min(bounds.Min.X, p.X), std::min(bounds.Min.Y, p.Y), std::min(bounds.Min.Z, p.Z)};
        bounds.Max = {std::max(bounds.Max.X, p.X), std::max(bounds.Max.Y, p.Y), std::max(bounds.Max.Z, p.Z)};
    }
    return bounds;
}

void BuildRig(ModelAsset& model, const Shaper& shape) {
    SkinAsset skin;
    skin.Name = "Human rig";
    std::vector<Mat4> globals;
    for (const auto& bone : shape.Rest.Joints) {
        const auto parent = bone.Parent;
        const auto parentGlobal = parent == NoJoint ? Mat4::Identity() : globals[parent];
        const auto local = parentGlobal.InverseAffine().TransformPoint(shape.Move(bone.Head));
        const auto quantize = [](float m) { return std::round(m * 100000.f) / 100000.f; };
        const Transform reference{{quantize(local.X), quantize(local.Y), quantize(local.Z)}, bone.Rotation};
        const auto matrix = reference.Matrix();
        model.Nodes.push_back({bone.Name, parent == NoJoint ? std::nullopt : std::optional<std::size_t>(parent),
                               std::nullopt, matrix, std::nullopt, {}});
        skin.Joints.push_back(static_cast<JointId>(model.Skeleton.Joints.size()));
        model.Skeleton.Joints.push_back({bone.Name, parent, reference, matrix, true, true});
        globals.push_back(parentGlobal * matrix);
        skin.InverseBindMatrices.push_back(globals.back().InverseAffine());
    }
    model.Nodes.push_back({"Human mesh", std::nullopt, 0, Mat4::Identity(), 0, {}});
    model.Skeleton.Joints.push_back({"Human mesh"});
    model.Parts.push_back({0, Mat4::Identity(), static_cast<JointId>(model.Nodes.size()-1), 0});
    model.Skins.push_back(std::move(skin));
    model.Skeleton.Signature = SkeletonSignature(model.Skeleton);
}
ModelHandle BuildHumanModel(HumanPreset preset, const HumanMeasurements& request) {
    const auto& source = Source(preset);
    float bulk;
    auto measurements = Resolve(preset, request, bulk);
    Shaper shaper(source, preset, measurements, bulk);
    auto mesh = source.Mesh;
    shaper.Fit(mesh);
    auto model = std::make_shared<ModelAsset>();
    model->Format = AssetFormat::Custom;
    model->Human = std::make_shared<const HumanBody>(HumanBody{preset, request, measurements});
    model->ModelBounds = FinishGeometry(mesh);
    MeshAsset body;
    body.Name = HumanModelName(preset);
    body.Primitives.push_back({std::move(mesh), 0, true});
    model->Meshes.push_back(std::move(body));
    MaterialAsset material;
    material.Name = "Human body";
    material.BaseColor = {.52f, .59f, .65f, 1.f};
    material.Shading = ShadingModel::Pbr;
    material.MetallicFactor = 0.f;
    material.RoughnessFactor = .85f;
    model->Materials.push_back(std::move(material));
    BuildRig(*model, shaper);
    detail::AddDefaultHumanAnimations(*model);
    ValidateModel(*model);
    return model;
}
} // namespace

std::array<float, 3> detail::TorsoSectionHeights(const HumanBody& body) {
    const Shaper shape(Source(body.Preset), body.Preset, body.Measurements, 1.f);
    return {shape.Height(shape.Landmarks[Chest]), shape.Height(shape.Landmarks[Waist]),
            shape.Height(shape.Landmarks[Hips])};
}

const char* HumanModelName(HumanPreset preset) {
    switch (preset) {
        case HumanPreset::Male: return "Human (Male)";
        case HumanPreset::Female: return "Human (Female)";
    }
    throw std::invalid_argument("Unknown human preset.");
}

ModelHandle MakeHumanModel(HumanPreset preset, const HumanMeasurements& request) {
    if (request == HumanMeasurements{}) {
        switch (preset) {
            case HumanPreset::Male: { static const auto model = BuildHumanModel(preset, {}); return model; }
            case HumanPreset::Female: { static const auto model = BuildHumanModel(preset, {}); return model; }
        }
    }
    return BuildHumanModel(preset, request);
}
} // namespace lv
