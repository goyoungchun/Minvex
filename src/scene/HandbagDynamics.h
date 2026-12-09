#pragma once

#include <minvex/Scene.h>

namespace lv::detail {

// Three mass points define the handle and two sides of the rigid leather body.
// Only the handle loses its inverse mass during a grasp.
struct HandbagDynamics {
    ModelHandle Model;
    ObjectId Wearer=NoObject;
    Mat4 World, Local, PreviousWorld, FromFrame;
    Bounds Shell, WorldBounds;
    Vec3 Handle, Target, PreviousTarget;
    std::array<Vec3,3> Points, Previous;
    std::array<float,3> RestLengths;
    std::vector<std::pair<Vec3,Vec3>> HandleSegments;
    std::array<std::array<JointId,3>,2> Fingers;
    JointId Palm=NoJoint;
    bool Held=false, Closed=false, Equipping=true;
    double Remainder=0;
    HandbagDynamics(ModelHandle model,ObjectId wearer,const Mat4& initial);
    void ReadGrip(const EvaluatedPose& pose,const Mat4& wearerWorld);
    void Step(Vec3 anchor,float dt);
    void Finish(Vec3 anchor);
    bool Contact(Vec3 point,float thickness,float inverseMass,Vec3& displacement,Vec3& velocity);
private:
    float LocalScale=1;
    Mat4 Frame() const;
    void Constrain(Vec3 anchor);
    void UpdateTransform();
};

} // namespace lv::detail
