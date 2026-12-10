#include <minvex/HumanAnimation.h>

#include "HumanAnimation.h"
#include "ImportCommon.h"
#include "../core/Utf8Path.h"

#include <ufbx.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cctype>
#include <cstdlib>
#include <optional>

namespace lv {
namespace {

constexpr std::size_t BodyBones = 22, Bones = BodyBones + 30;
constexpr std::size_t Hips = 0, LeftLeg = 14, RightLeg = 18;
constexpr std::size_t PackSampleLimit = 1'000'000;
constexpr double SampleRate = 30, MaxSeconds = 120;

struct BoneName { std::string Mixamo, Minvex; };

const std::array<BoneName, Bones>& BoneNames() {
    static const auto names = [] {
        std::array<BoneName, Bones> result{{
            {"Hips", "Pelvis"}, {"Spine", "Belly"}, {"Spine1", ""}, {"Spine2", "Chest"},
            {"Neck", "Neck"}, {"Head", "Head"},
            {"LeftShoulder", "Collar.L"}, {"LeftArm", "UpperArm.L"}, {"LeftForeArm", "Forearm.L"}, {"LeftHand", "Palm.L"},
            {"RightShoulder", "Collar.R"}, {"RightArm", "UpperArm.R"}, {"RightForeArm", "Forearm.R"}, {"RightHand", "Palm.R"},
            {"LeftUpLeg", "Hip.L"}, {"LeftLeg", "Shin.L"}, {"LeftFoot", "Foot.L"}, {"LeftToeBase", "Toes.L"},
            {"RightUpLeg", "Hip.R"}, {"RightLeg", "Shin.R"}, {"RightFoot", "Foot.R"}, {"RightToeBase", "Toes.R"}
        }};
        std::size_t index = BodyBones;
        for (const bool right : {false, true}) {
            for (const std::string_view finger : {"Thumb", "Index", "Middle", "Ring", "Pinky"}) {
                for (int joint = 1; joint <= 3; ++joint) {
                    const auto segment = std::string(finger) + std::to_string(joint);
                    result[index++] = {(right ? "RightHand" : "LeftHand") + segment, segment + (right ? ".R" : ".L")};
                }
            }
        }
        return result;
    }();
    return names;
}

std::string_view WithoutNamespace(std::string_view name) {
    const auto separator = name.rfind(':');
    return separator == std::string_view::npos ? name : name.substr(separator + 1);
}

Quaternion Product(Quaternion a, Quaternion b) {
    return {a.W*b.X + a.X*b.W + a.Y*b.Z - a.Z*b.Y, a.W*b.Y - a.X*b.Z + a.Y*b.W + a.Z*b.X,
            a.W*b.Z + a.X*b.Y - a.Y*b.X + a.Z*b.W, a.W*b.W - a.X*b.X - a.Y*b.Y - a.Z*b.Z};
}

Quaternion Inverse(Quaternion q) { return {-q.X, -q.Y, -q.Z, q.W}; }
Vec3 Difference(Vec3 a, Vec3 b) { return {a.X-b.X, a.Y-b.Y, a.Z-b.Z}; }
Vec3 Position(const ufbx_matrix& m) {
    return {static_cast<float>(m.cols[3].x), static_cast<float>(m.cols[3].y), static_cast<float>(m.cols[3].z)};
}

Quaternion Rotation(const ufbx_matrix& m) {
    const auto r = ufbx_matrix_to_transform(&m).rotation;
    const auto length = std::sqrt(r.x*r.x + r.y*r.y + r.z*r.z + r.w*r.w);
    if (!std::isfinite(length) || length <= 0) { detail::ImportInvalid("Invalid FBX motion rotation."); }
    return {static_cast<float>(r.x/length), static_cast<float>(r.y/length),
            static_cast<float>(r.z/length), static_cast<float>(r.w/length)};
}

float Facing(Vec3 left, Vec3 right) { return std::atan2(right.Z-left.Z, left.X-right.X); }

struct MotionFrame {
    std::array<Quaternion, Bones> WorldDelta;
    Vec3 HipsDelta;
};

struct MotionTake {
    std::string Name;
    double Duration;
    std::array<bool, Bones> Mapped{};
    std::vector<MotionFrame> Frames;
    float Height = 0, FacingAngle = 0;
};

MotionTake ReadTake(const std::filesystem::path& path, std::size_t sampleBudget) {
    ModelAsset scratch;
    scratch.Settings.MaxFileBytes = 32 * 1024 * 1024;
    detail::ImportContext input{scratch};
    const auto bytes = input.Read(path);
    ufbx_load_opts options{};
    options.file_format = UFBX_FILE_FORMAT_FBX;
    options.ignore_geometry = options.ignore_embedded = true;
    options.target_axes = ufbx_axes_right_handed_y_up;
    options.target_unit_meters = 1;
    options.space_conversion = UFBX_SPACE_CONVERSION_MODIFY_GEOMETRY;
    options.inherit_mode_handling = UFBX_INHERIT_MODE_HANDLING_HELPER_NODES;
    options.node_depth_limit = 128;
    options.temp_allocator.memory_limit = options.result_allocator.memory_limit = 128 * 1024 * 1024;
    ufbx_error error{};
    const std::unique_ptr<ufbx_scene, decltype(&ufbx_free_scene)> scene(
        ufbx_load_memory(bytes.data(), bytes.size(), &options, &error), ufbx_free_scene);
    if (!scene) { detail::ImportInvalid(std::string(error.description.data, error.description.length)); }
    if (scene->nodes.count > 256) { detail::ImportLimit("A human motion FBX may contain up to 256 nodes."); }

    // Mixamo motion-only exports can include a separate stationary "Take 001".
    const auto take = std::ranges::find_if(scene->anim_stacks, [](const auto* stack) {
        return std::string_view(stack->name.data, stack->name.length) == "mixamo.com";
    });
    const auto* stack = take != scene->anim_stacks.end() ? *take :
        scene->anim_stacks.count == 1 ? scene->anim_stacks[0] : nullptr;
    if (!stack) { detail::ImportInvalid("Expected one motion take or a Mixamo take named mixamo.com."); }
    const double seconds = stack->time_end - stack->time_begin;
    if (!std::isfinite(seconds) || seconds <= 0 || seconds > MaxSeconds) {
        detail::ImportInvalid("Human motion duration must be positive and at most 120 seconds.");
    }
    const auto intervals = static_cast<std::size_t>(std::ceil(seconds * SampleRate));
    if (intervals + 1 > sampleBudget / Bones) { detail::ImportLimit("Human motion pack exceeds its sample budget."); }
    MotionTake motion{.Name=detail::PathText(path.stem()), .Duration=seconds, .Frames={}};
    std::array<const ufbx_node*, Bones> mapped{};
    std::array<Quaternion, Bones> inverseRest{};
    const auto& names = BoneNames();
    for (std::size_t i = 0; i < names.size(); ++i) {
        for (const auto* node : scene->nodes) {
            if (!node->bone || WithoutNamespace({node->name.data, node->name.length}) != names[i].Mixamo) { continue; }
            if (mapped[i]) { detail::ImportInvalid("Duplicate Mixamo bone: " + names[i].Mixamo); }
            mapped[i] = node;
            inverseRest[i] = Inverse(Rotation(node->node_to_world));
        }
        motion.Mapped[i] = mapped[i] != nullptr;
        if (!mapped[i] && i < BodyBones && i != 2) { detail::ImportInvalid("Missing Mixamo bone: " + names[i].Mixamo); }
    }
    const auto hips = Position(mapped[Hips]->node_to_world);
    const auto left = Position(mapped[LeftLeg]->node_to_world), right = Position(mapped[RightLeg]->node_to_world);
    motion.FacingAngle = Facing(left, right);
    motion.Height = hips.Y - .5f * (Position(mapped[LeftLeg+3]->node_to_world).Y + Position(mapped[RightLeg+3]->node_to_world).Y);
    if (!std::isfinite(motion.Height) || motion.Height < .01f) { detail::ImportInvalid("Invalid Mixamo rest hip height."); }

    std::vector<const ufbx_node*> nodes(scene->nodes.begin(), scene->nodes.end());
    std::ranges::sort(nodes, {}, &ufbx_node::node_depth);
    std::vector<ufbx_matrix> globals(nodes.size());
    motion.Frames.reserve(intervals + 1);
    for (std::size_t i = 0; i <= intervals; ++i) {
        const auto time = stack->time_begin + seconds * static_cast<double>(i) / static_cast<double>(intervals);
        for (const auto* node : nodes) {
            const auto transform = ufbx_evaluate_transform(stack->anim, node, time);
            const auto local = ufbx_transform_to_matrix(&transform);
            globals[node->typed_id] = node->parent ? ufbx_matrix_mul(&globals[node->parent->typed_id], &local) : local;
        }
        auto& frame = motion.Frames.emplace_back();
        frame.HipsDelta = Difference(Position(globals[mapped[Hips]->typed_id]), hips);
        if (!std::isfinite(frame.HipsDelta.X) || !std::isfinite(frame.HipsDelta.Y) || !std::isfinite(frame.HipsDelta.Z)) {
            detail::ImportInvalid("Nonfinite Mixamo hip translation.");
        }
        for (std::size_t j = 0; j < mapped.size(); ++j) {
            if (mapped[j]) { frame.WorldDelta[j] = Product(Rotation(globals[mapped[j]->typed_id]), inverseRest[j]); }
        }
    }
    return motion;
}

using BoneMap = std::array<JointId, Bones>;

bool CanUseFallback(const ModelAsset& model) {
    return model.Settings.ImportAnimations && model.Animations.empty() && !model.Skins.empty() && !model.Garment;
}

std::optional<BoneMap> MapRig(const ModelAsset& model) {
    const auto& joints = model.Skeleton.Joints;
    const auto& names = BoneNames();
    const bool minvex = std::ranges::any_of(joints, [](const auto& joint) { return joint.IsJoint && joint.Name == "Pelvis"; });
    BoneMap rig;
    rig.fill(NoJoint);
    for (JointId id = 0; id < joints.size(); ++id) {
        const auto& joint = joints[id];
        if (!joint.IsJoint || !joint.Editable) { continue; }
        const auto name = minvex ? std::string_view(joint.Name) : WithoutNamespace(joint.Name);
        if (name.empty()) { continue; }
        const auto match = std::ranges::find_if(names, [&](const auto& bone) {
            return name == (minvex ? bone.Minvex : bone.Mixamo);
        });
        if (match == names.end()) { continue; }
        auto& slot = rig[static_cast<std::size_t>(match - names.begin())];
        if (slot != NoJoint) { return {}; }
        slot = id;
    }
    // Require a single biped hierarchy. Fingers and the intermediate spine bone are optional.
    constexpr std::array parents{-1,0,1,1,3,4,3,6,7,8,3,10,11,12,0,14,15,16,0,18,19,20};
    for (std::size_t i = 0; i < BodyBones; ++i) {
        if (i == 2 && rig[i] == NoJoint) { continue; }
        if (rig[i] == NoJoint) { return {}; }
        if (parents[i] < 0) { continue; }
        const auto expected = rig[static_cast<std::size_t>(parents[i])];
        auto ancestor = joints[rig[i]].Parent;
        while (ancestor != NoJoint && ancestor != expected) { ancestor = joints[ancestor].Parent; }
        if (ancestor != expected) { return {}; }
    }
    return rig;
}

struct TargetBone {
    JointId Id;
    std::size_t Source, Ancestor;
    Quaternion Rest, ParentFromAncestor;
};

std::vector<AnimationClip> Retarget(const ModelAsset& model, const BoneMap& rig,
                                    const std::vector<MotionTake>& takes) {
    const auto& skeleton = model.Skeleton;
    const auto& joints = skeleton.Joints;
    const auto rest = ComposePose(skeleton, ReferencePoseBuffer(skeleton));
    const auto position = [&](std::size_t i) { return rest.Global[rig[i]].TransformPoint({}); };
    const auto hips = position(Hips);
    const auto height = hips.Y - .5f * (position(LeftLeg+3).Y + position(RightLeg+3).Y);
    if (height < .01f) { return {}; }
    const auto facing = Facing(position(LeftLeg), position(RightLeg));
    const auto restMatrix = [&](JointId id) { return id == NoJoint ? Mat4::Identity() : rest.Global[id]; };
    const auto hipsParentInverse = restMatrix(joints[rig[Hips]].Parent).InverseAffine();
    const auto translationOrigin = hipsParentInverse.TransformPoint({});

    std::size_t budget = model.Settings.MaxAnimationSamples;
    std::vector<AnimationClip> clips;
    clips.reserve(takes.size());
    for (const auto& take : takes) {
        std::vector<std::size_t> slots;
        const auto depth = [&](std::size_t slot) {
            std::size_t result = 0;
            for (auto id = rig[slot]; id != NoJoint; id = joints[id].Parent) { ++result; }
            return result;
        };
        for (std::size_t i = 0; i < Bones; ++i) {
            if (rig[i] != NoJoint && take.Mapped[i]) { slots.push_back(i); }
        }
        std::ranges::stable_sort(slots, {}, depth);
        if (take.Frames.size() > budget / (slots.size()+1)) { detail::ImportLimit("Human fallback exceeds MaxAnimationSamples."); }
        budget -= take.Frames.size() * (slots.size()+1);

        AnimationClip clip{.Name=take.Name, .Duration=take.Duration, .Tracks={}, .MorphTracks={}, .Events={}};
        std::vector<TargetBone> bones;
        for (const auto slot : slots) {
            const auto id = rig[slot], parent = joints[id].Parent;
            auto ancestor = parent;
            auto match = bones.end();
            while (ancestor != NoJoint) {
                match = std::ranges::find(bones, ancestor, &TargetBone::Id);
                if (match != bones.end()) { break; }
                ancestor = joints[ancestor].Parent;
            }
            bones.push_back({id, slot, static_cast<std::size_t>(match-bones.begin()),
                DecomposeTRS(rest.Global[id]).Rotation,
                DecomposeTRS(restMatrix(ancestor).InverseAffine() * restMatrix(parent)).Rotation});
            // The current insertion index is also the sentinel for an unmapped parent.
            clip.Tracks.push_back({id, AnimationPath::Rotation, AnimationInterpolation::Linear, {}, {}});
        }
        auto& translation = clip.Tracks.emplace_back(AnimationTrack{rig[Hips], AnimationPath::Translation,
            AnimationInterpolation::Linear, {}, {}});
        for (auto& track : clip.Tracks) {
            track.Times.reserve(take.Frames.size());
            track.Values.reserve(take.Frames.size());
        }
        const auto yaw = facing - take.FacingAngle;
        const Quaternion alignment{0, std::sin(yaw*.5f), 0, std::cos(yaw*.5f)};
        const auto rotateMotion = Mat4::Rotation(alignment);
        const auto ratio = height / take.Height;
        std::array<Quaternion, Bones> global{};
        for (std::size_t frame = 0; frame < take.Frames.size(); ++frame) {
            const auto& sample = take.Frames[frame];
            const auto t = static_cast<float>(take.Duration * static_cast<double>(frame) /
                static_cast<double>(take.Frames.size()-1));
            for (std::size_t b = 0; b < bones.size(); ++b) {
                const auto& bone = bones[b];
                const auto delta = Product(Product(alignment, sample.WorldDelta[bone.Source]), Inverse(alignment));
                global[b] = Product(delta, bone.Rest);
                const auto animatedParent = bone.Ancestor == b ? bone.ParentFromAncestor :
                    Product(global[bone.Ancestor], bone.ParentFromAncestor);
                const auto rotation = Product(Inverse(animatedParent), global[b]);
                clip.Tracks[b].Times.push_back(t);
                clip.Tracks[b].Values.push_back({rotation.X, rotation.Y, rotation.Z, rotation.W});
            }
            const auto delta = rotateMotion.TransformPoint(sample.HipsDelta);
            const auto local = hipsParentInverse.TransformPoint({delta.X*ratio, delta.Y*ratio, delta.Z*ratio});
            const auto& base = joints[rig[Hips]].ReferenceLocal.Position;
            translation.Times.push_back(t);
            translation.Values.push_back({base.X + local.X - translationOrigin.X,
                base.Y + local.Y - translationOrigin.Y, base.Z + local.Z - translationOrigin.Z, 0});
        }
        // Float key times can round up past the imported double duration.
        clip.Duration = std::max(clip.Duration, static_cast<double>(translation.Times.back()));
        ValidateAnimation(skeleton, clip);
        clips.push_back(std::move(clip));
    }
    return clips;
}

} // namespace

class HumanAnimationPack {
public:
    std::vector<MotionTake> Takes;
};

HumanAnimationPackHandle LoadHumanAnimationPack(const std::filesystem::path& directory) {
    auto pack = std::make_shared<HumanAnimationPack>();
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        auto extension = detail::PathText(entry.path().extension());
        std::ranges::transform(extension, extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (extension != ".fbx" || !entry.is_regular_file()) { continue; }
        files.push_back(entry.path());
        if (files.size() > 32) { detail::ImportLimit("A human motion pack may contain up to 32 FBX files."); }
    }
    if (files.empty()) { detail::ImportInvalid("No FBX motions found in " + detail::PathText(directory)); }
    std::ranges::sort(files, {}, [](const auto& path) { return path.filename().u8string(); });
    std::size_t samples = PackSampleLimit;
    for (const auto& path : files) {
        try {
            auto motion = ReadTake(path, samples);
            if (!pack->Takes.empty() && pack->Takes.back().Name == motion.Name) {
                detail::ImportInvalid("Duplicate human motion clip name.");
            }
            samples -= motion.Frames.size() * Bones;
            pack->Takes.push_back(std::move(motion));
        } catch (const ImportError& error) {
            throw ImportError(error.Code, detail::PathText(path.filename()) + ": " + error.what());
        }
    }
    return pack;
}

ModelHandle WithHumanAnimations(const ModelHandle& model, const HumanAnimationPackHandle& pack) {
    if (!model || !pack || !CanUseFallback(*model)) { return model; }
    ValidateModel(*model);
    const auto rig = MapRig(*model);
    if (!rig) { return model; }
    auto clips = Retarget(*model, *rig, pack->Takes);
    if (clips.empty()) { return model; }
    auto result = std::make_shared<ModelAsset>(*model);
    result->Animations = std::move(clips);
    ValidateModel(*result);
    return result;
}

namespace detail {
namespace {
struct DefaultSource {
    HumanAnimationPackHandle Pack;
    std::string Warning;
};

DefaultSource LoadDefaultPack() {
    std::filesystem::path directory;
#ifdef _WIN32
    wchar_t* value = nullptr;
    std::size_t count = 0;
    if (_wdupenv_s(&value, &count, L"MINVEX_HUMAN_ANIMATION_DIR") == 0 && value) {
        const std::unique_ptr<wchar_t, decltype(&std::free)> owned(value, std::free);
        if (count > 1) { directory = value; }
    }
#elif !defined(__EMSCRIPTEN__)
    if (const auto* value = std::getenv("MINVEX_HUMAN_ANIMATION_DIR"); value && *value) { directory = PathFromUtf8(value); }
#endif
#ifdef MINVEX_LOCAL_HUMAN_ANIMATION_DIR
    if (directory.empty()) {
        const auto configured = PathFromUtf8(MINVEX_LOCAL_HUMAN_ANIMATION_DIR);
        std::error_code error;
        if (std::filesystem::is_directory(configured, error)) { directory = configured; }
    }
#endif
    if (directory.empty()) { return {}; }
    try { return {LoadHumanAnimationPack(directory), {}}; }
    catch (const ImportError& error) { return {{}, error.what()}; }
    catch (const std::filesystem::filesystem_error& error) { return {{}, error.what()}; }
}
} // namespace

void AddDefaultHumanAnimations(ModelAsset& model) {
    if (!CanUseFallback(model)) { return; }
    const auto rig = MapRig(model);
    if (!rig) { return; }
    static const auto source = LoadDefaultPack();
    if (!source.Warning.empty()) { model.Warnings.push_back("Human animation pack: " + source.Warning); }
    if (!source.Pack) { return; }
    try { model.Animations = Retarget(model, *rig, source.Pack->Takes); }
    catch (const ImportError& error) { model.Warnings.push_back(error.what()); }
    catch (const std::invalid_argument& error) { model.Warnings.push_back(error.what()); }
}

} // namespace detail
} // namespace lv
