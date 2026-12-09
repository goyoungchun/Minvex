#pragma once

#include <minvex/Animation.h>
#include <minvex/Skeleton.h>

namespace lv::detail {

inline Mat4 RotateFootAt(Vec3 joint,float radians) {
    return Mat4::Translation(joint)*Mat4::RotationX(radians)*Mat4::Translation({-joint.X,-joint.Y,-joint.Z});
}

inline void ArticulateHeeledFeet(EvaluatedPose& pose,const SkeletonAsset& skeleton,float lift) {
    const std::array feet{FindSkeletonJoint(skeleton,"Foot.L"),FindSkeletonJoint(skeleton,"Foot.R")};
    const std::array toes{FindSkeletonJoint(skeleton,"Toes.L"),FindSkeletonJoint(skeleton,"Toes.R")};
    constexpr float anklePitch=.73f,forefootExtension=-.70f;
    const auto elevation=Mat4::Translation({0,lift,0});
    std::array<Mat4,2> ankles,balls;
    for (std::size_t i=0;i<feet.size();++i) {
        ankles[i]=RotateFootAt(pose.Global[feet[i]].TransformPoint({}),anklePitch);
        const auto ball=(ankles[i]*pose.Global[toes[i]]).TransformPoint({});
        balls[i]=RotateFootAt(ball,forefootExtension)*ankles[i];
    }
    for (std::size_t i=0;i<pose.Global.size();++i) {
        auto& global=pose.Global[i];
        auto joint=static_cast<JointId>(i);
        while (joint!=NoJoint && joint!=feet[0] && joint!=feet[1] && joint!=toes[0] && joint!=toes[1]) {
            joint=skeleton.Joints[joint].Parent;
        }
        if (joint==toes[0] || joint==toes[1]) { global=balls[joint==toes[1]]*global; }
        else if (joint!=NoJoint) { global=ankles[joint==feet[1]]*global; }
        global=elevation*global;
    }
    for (std::size_t i=0;i<pose.Local.size();++i) {
        const auto parent=skeleton.Joints[i].Parent;
        pose.Local[i]=parent==NoJoint ? pose.Global[i] : pose.Global[parent].InverseAffine()*pose.Global[i];
    }
}

} // namespace lv::detail
