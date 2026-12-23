#pragma once
#include <minvex/Animation.h>
#include <algorithm>
#include <cmath>
#include <utility>

namespace lv::detail {
// One cubic Hermite component between two keys. Tangents are multiplied by the key interval.
struct CubicSegment {
    double From, Out, To, In;
    double At(double t) const {
        const double t2 = t*t, t3 = t2*t;
        return (2*t3-3*t2+1)*From + (t3-2*t2+t)*Out + (3*t2-2*t3)*To + (t3-t2)*In;
    }
    // Exact extremes on [0,1], which can lie outside both keys.
    std::pair<double,double> Range() const {
        auto range = std::minmax({From, To});
        const auto include = [&](double t) {
            if (t > 0 && t < 1) { const auto v = At(t); range = {std::min(range.first, v), std::max(range.second, v)}; }
        };
        const double a = 3*(2*(From-To)+Out+In), b = 2*(3*(To-From)-2*Out-In);
        const double discriminant = b*b-4*a*Out;
        if (discriminant >= 0) {
            const double q = -.5*(b+std::copysign(std::sqrt(discriminant), b));
            if (a != 0) { include(q/a); }
            if (q != 0) { include(Out/q); }
        }
        return range;
    }
};

// A skeleton that passed ValidateSkeleton, with its signature. AnimationPlayer checks its
// immutable model once in Bind. The public pose functions check on every call.
struct Rig {
    const SkeletonAsset& Skeleton;
    std::uint64_t Signature;
};
Rig ValidateRig(const SkeletonAsset& skeleton);

// These stages still validate all pose values and signatures, but not the hierarchy again.
// Player samples immutable clips validated at Play/RestoreBlend; do not rescan every key each frame.
PoseBuffer SampleAnimation(Rig rig, const AnimationClip* clip, double seconds);
PoseBuffer SampleBlendTree(const ModelAsset& model, Rig rig, const BlendTreeAsset& tree, std::span<const float> weights, double phase);
void ValidatePose(Rig rig, const PoseAsset& pose);
void ValidatePoseBuffer(Rig rig, const PoseBuffer& pose);
PoseBuffer BlendPoses(Rig rig, const PoseBuffer& from, const PoseBuffer& to, float weight,
    std::span<const PoseChannels> channelMask = {});
PoseBuffer ApplyPoseOverrides(Rig rig, const PoseBuffer& base, const PoseAsset& overrides);
PoseBuffer ApplyAdditivePose(Rig rig, const PoseBuffer& base, const AdditivePose& delta, float weight,
    std::span<const float> jointMask = {});
PoseBuffer SolveTwoBoneIK(Rig rig, const PoseBuffer& pose, std::span<const TwoBoneIKTarget> targets);
FullBodyIKResult SolveFullBodyIK(Rig rig, const PoseBuffer& pose, const FullBodyIK& settings);
EvaluatedPose ComposePose(Rig rig, const PoseBuffer& pose);
}
