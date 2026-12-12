#pragma once
#include "Workcell.h"

// Same kinematics in the native Viewer, WebScene and deterministic captures.
// The payload changes parent only when both jaws meet it or it reaches a nest.
class ProceduralScene {
public:
    void Initialize(lv::Scene& scene) {
        *this = {};
        studio::Lighting(scene);
        studio::Floor(scene,0,2.12f);
        workcell::Table(scene);
        shoulder_ = workcell::Arm(scene);
        slide_ = workcell::Carriage(scene,shoulder_);
        right_ = workcell::RightJaw(scene,slide_);
        left_ = scene.AddModel(scene.GetObject(right_).Model,{},slide_);
        scene.SetName(left_,"Left jaw");
        payload_ = workcell::Payload(scene);
        scene.SetUserKey(shoulder_,"robot.shoulder");
        scene.SetUserKey(payload_,"robot.payload");
        Apply(scene,Stroke);
        scene.MainCamera = Camera();
    }

    static lv::Camera Camera() {
        lv::Camera camera;
        camera.Position = {-2.12f,3.08f,5.90f};
        camera.Target = {-.02f,.79f,.04f};
        camera.VerticalFovRadians = .51f;
        camera.FarPlane = 60;
        return camera;
    }

    void Turn(float direction) {
        if (!moving_) { target_ = std::clamp(target_ + direction*.45f,-1.35f,1.35f); }
    }
    void Transfer() {
        if (moving_) { return; }
        moving_ = true;
        startAngle_ = angle_;
        elapsed_ = 0;
    }

    void Update(lv::Scene& scene, double deltaSeconds) {
        if (!std::isfinite(deltaSeconds) || deltaSeconds < 0) {
            throw std::invalid_argument("A nonnegative, finite frame interval is required.");
        }
        if (!moving_) {
            const auto step = static_cast<float>(std::min(2.5*deltaSeconds,3.0));
            const auto next = angle_ + std::clamp(target_ - angle_,-step,step);
            if (next != angle_) { angle_ = next; Apply(scene,Stroke); }
            return;
        }

        // Smooth interpolation at absolute times keeps even a single long step
        // consistent with the same elapsed time split into many short steps.
        elapsed_ += deltaSeconds;
        const auto ramp = [&](double from,double to) {
            const auto t = static_cast<float>(std::clamp((elapsed_-from)/(to-from),0.,1.));
            return t*t*(3-2*t);
        };
        const float from = station_ * workcell::StationAngle;
        const float to = (1-station_) * workcell::StationAngle;
        angle_ = std::lerp(std::lerp(startAngle_,from,ramp(0,.8)),to,ramp(1.8,2.2));
        const float lift = 1-ramp(.8,1.2)+ramp(1.4,1.8)-ramp(2.2,2.6)+ramp(2.8,3.2);
        gap_ = std::lerp(Open,Closed,ramp(1.2,1.4)-ramp(2.6,2.8));
        Apply(scene,lift*Stroke);

        const bool grasp = elapsed_>=1.4 && elapsed_<2.6;
        if (grasp != holding_ || (elapsed_>=2.6 && !placed_)) {
            scene.SetParent(payload_,grasp ? slide_ : lv::NoObject);
            scene.SetTransform(payload_,grasp ? lv::Transform{{0,-ToolOffset,0}} : workcell::StationPose(1-station_));
            holding_ = grasp;
            placed_ = !grasp;
        }
        if (elapsed_>=3.2) {
            moving_ = placed_ = false;
            station_ = 1-station_;
            target_ = angle_;
        }
    }

    float Angle() const { return angle_; }
    float Gap() const { return gap_; }
    int Station() const { return station_; }
    bool Transferring() const { return moving_; }

private:
    static constexpr float ToolOffset=.42f, Stroke=.42f, Open=.46f, Closed=.30f;
    void Apply(lv::Scene& scene,float height) const {
        scene.SetTransform(shoulder_,{workcell::Pivot,studio::Rotate({0,1,0},angle_)});
        scene.SetTransform(slide_,{{workcell::Reach,workcell::SeatHeight+ToolOffset+height,0}});
        scene.SetTransform(left_,{{-gap_*.5f,0,0},{0,1,0,0}});
        scene.SetTransform(right_,{{gap_*.5f,0,0}});
    }

    lv::ObjectId shoulder_{},slide_{},left_{},right_{},payload_{};
    float angle_=0, target_=0, startAngle_=0, gap_=Open;
    int station_=0;
    bool moving_=false, holding_=false, placed_=false;
    double elapsed_=0;
};
