#include "WardrobeScene.h"

#include <minvex/SceneIO.h>
#include <minvex/Terrain.h>
#include <minvex/Viewer.h>

#include <cstdio>
#include <string_view>

namespace {
using namespace lv;
using Style=GarmentStyle;
constexpr std::string_view WearerKey="fitting.wearer";
constexpr std::array<const char*,4> SlotKeys{"fitting.top","fitting.bottom","fitting.shoes","fitting.accessory"};
constexpr int WindowWidth=1240,WindowHeight=690;

template<class T> T Require(Result<T> result) {
    if (!result) { throw std::runtime_error(result.Error().Message); }
    return std::move(result).Value();
}

struct Choice {
    const char* Label;
    const char* File;
    Style Pattern;
    GarmentFabric Fabric=GarmentFabric::Standard;
};

constexpr std::array Tops{
    Choice{"슬림 티","womens-fitted-t-shirt.glb",Style::FittedTee},
    Choice{"폴로","low-poly-blue-polo-shirt.glb",Style::CrewNeckTee},
    Choice{"후디","white-hoodie.glb",Style::Hoodie},
    Choice{"셔츠","black-dress-shirt.glb",Style::DressShirt}};
constexpr std::array Bottoms{
    Choice{"데님 치마","denim-mini-skirt.glb",Style::PleatedSkirt,GarmentFabric::BodyHugging},
    Choice{"와이드진","baggy-wide-leg-jeans.glb",Style::WideLegJeans},
    Choice{"데님 쇼츠","denim-shorts.glb",Style::GymShorts},
    Choice{"롱스커트","long-maxi-skirt.glb",Style::PleatedSkirt}};
constexpr std::array Shoes{
    Choice{"스니커즈","white-leather-sneaker.glb",Style::Sneaker},
    Choice{"하이힐","black-high-heel-shoe.glb",Style::HighHeel},
    Choice{"워크부츠","leather-work-boot.glb",Style::Sneaker},
    Choice{"맨발",nullptr,Style::Sneaker}};
constexpr std::array Accessories{
    Choice{"없음",nullptr,Style::BaseballCap},
    Choice{"야구 모자","black-baseball-cap.glb",Style::BaseballCap},
    Choice{"안경","black-frame-eyeglasses.glb",Style::Eyeglasses}};
constexpr std::array<std::span<const Choice>,4> Choices{Tops,Bottoms,Shoes,Accessories};
constexpr std::array<const char*,4> SlotNames{"상의","하의","신발","액세서리"};
constexpr std::array<const char*,4> MotionLabels{"서기","걷기","달리기","앉기"};
constexpr std::array<const char*,3> ClipNames{"Walking","Slow Run","Stand To Sit"};
constexpr std::array Presets{HumanPreset::Female,HumanPreset::Male};

Mat4 ParentTransform(const SkeletonAsset& skeleton,const EvaluatedPose& rest,JointId joint) {
    const auto parent=skeleton.Joints[joint].Parent;
    return parent==NoJoint ? Mat4::Identity() : rest.Global.at(parent);
}

// Sample rotations around the model's anatomical axes, then convert them
// into the local frame stored by the animation clip.
class JointRotation {
public:
    JointRotation(const SkeletonAsset& skeleton,const EvaluatedPose& rest,const char* name)
        : Id(FindSkeletonJoint(skeleton,name)), Rest(skeleton.Joints[Id].ReferenceLocal),
          Parent(ParentTransform(skeleton,rest,Id)), Inverse(Parent.InverseAffine()) {
        Parent.Elements[12]=Parent.Elements[13]=Parent.Elements[14]=0;
        Inverse.Elements[12]=Inverse.Elements[13]=Inverse.Elements[14]=0;
    }

    Quaternion At(float pitch,float roll,float yaw=0) const {
        const float radians=std::numbers::pi_v<float>/180.f;
        const float half=.5f*roll*radians;
        const auto z=Mat4::Rotation({0,0,std::sin(half),std::cos(half)});
        return DecomposeTRS(Inverse*Mat4::RotationX(pitch*radians)*z*Mat4::RotationY(yaw*radians)*
                            Parent*Mat4::Rotation(Rest.Rotation)).Rotation;
    }

    JointId Id;
    Transform Rest;
private:
    Mat4 Parent,Inverse;
};

PoseAsset Standing(const ModelAsset& model) {
    const auto& skeleton=model.Skeleton;
    const auto rest=ComposePose(skeleton,ReferencePoseBuffer(skeleton));
    PoseAsset pose;
    pose.Name="Standing fitting";
    pose.SkeletonSignature=skeleton.Signature;
    for (const bool left:{true,false}) {
        const JointRotation arm(skeleton,rest,left ? "UpperArm.L" : "UpperArm.R");
        auto local=arm.Rest;
        local.Rotation=arm.At(-4,left ? -71.f : 71.f);
        pose.Joints.push_back({arm.Id,local});
    }
    return pose;
}

AnimationClip DemoClip(const ModelAsset& model,unsigned motion) {
    const auto& skeleton=model.Skeleton;
    const auto rest=ComposePose(skeleton,ReferencePoseBuffer(skeleton));
    const bool seated=motion==2, run=motion==1;
    AnimationClip clip;
    clip.Name=ClipNames[motion];
    // The final key uses the same float representation as the clip duration.
    clip.Duration=seated ? 2.4f : run ? .68f : 1.16f;
    constexpr int samples=24;
    const auto pelvis=FindSkeletonJoint(skeleton,"Pelvis");
    const auto pelvisRest=skeleton.Joints[pelvis].ReferenceLocal;
    const auto hips=rest.Global[pelvis].TransformPoint({});
    const auto parent=ParentTransform(skeleton,rest,pelvis).InverseAffine();
    AnimationTrack height;
    height.Joint=pelvis;
    height.Path=AnimationPath::Translation;
    const auto bend=[](float phase) {
        const float t=std::clamp((phase-.12f)/.72f,0.f,1.f);
        return t*t*(3-2*t);
    };
    for (int i=0;i<=samples;++i) {
        const float phase=float(i)/samples;
        const float sink=seated ? -.38f*hips.Y*bend(phase) :
            (run ? .027f : .013f)*std::cos(phase*4*std::numbers::pi_v<float>);
        const auto position=parent.TransformPoint({hips.X,hips.Y+sink,hips.Z});
        height.Times.push_back(static_cast<float>(phase*clip.Duration));
        height.Values.push_back({pelvisRest.Position.X,position.Y,pelvisRest.Position.Z,0});
    }
    clip.Tracks.push_back(std::move(height));
    for (const bool left:{true,false}) {
        const std::array names=left ? std::array{"Hip.L","Shin.L","Foot.L","UpperArm.L","Forearm.L"}
                                   : std::array{"Hip.R","Shin.R","Foot.R","UpperArm.R","Forearm.R"};
        const float side=left ? 1.f : -1.f;
        for (std::size_t j=0;j<names.size();++j) {
            const JointRotation joint(skeleton,rest,names[j]);
            AnimationTrack track;
            track.Joint=joint.Id;
            track.Path=AnimationPath::Rotation;
            for (int i=0;i<=samples;++i) {
                const float phase=float(i)/samples;
                const float angle=phase*2*std::numbers::pi_v<float>;
                const float stride=side*std::cos(angle), lift=std::max(0.f,side*std::sin(angle));
                const float sit=bend(phase);
                const std::array pitch=seated ? std::array{-83*sit,92*sit,-9*sit,-4-18*sit,0.f} :
                    std::array{-(run ? 36.f : 23.f)*stride,5+(run ? 62.f : 37.f)*lift,
                               -lift*(run ? 23.f : 13.f),(run ? 27.f : 18.f)*stride-4,0.f};
                // Lower the upper arm before its sagittal swing. The forearm
                // reaches forward about the transverse axis of the T-pose,
                // which lowers with the shoulder and becomes the elbow hinge.
                const float adduction=seated ? 71+21*sit : (run ? 82.f : 79.f)-2*stride;
                const float flex=seated ? 9+40*sit : run ? 77-13*stride : 18-8*stride;
                const auto q=joint.At(pitch[j],j==3 ? -side*adduction : 0.f,j==4 ? -side*flex : 0.f);
                track.Times.push_back(static_cast<float>(phase*clip.Duration));
                track.Values.push_back({q.X,q.Y,q.Z,q.W});
            }
            clip.Tracks.push_back(std::move(track));
        }
        for (const std::string_view finger:{"Index","Middle","Ring","Pinky"}) {
            for (const int segment:{1,2,3}) {
                const auto name=std::string(finger)+std::to_string(segment)+(left ? ".L" : ".R");
                const JointRotation joint(skeleton,rest,name.c_str());
                const float curl=seated ? 7.f : run ? (segment==1 ? 28.f : 33.f) : 13.f;
                const auto q=joint.At(0,-side*curl);
                const std::array value{q.X,q.Y,q.Z,q.W};
                clip.Tracks.push_back({joint.Id,AnimationPath::Rotation,AnimationInterpolation::Linear,
                                       {0.f,static_cast<float>(clip.Duration)},{value,value}});
            }
        }
    }
    return clip;
}

ModelHandle BodyWithMotions(HumanPreset preset,bool useExternal,bool& authoredSitting) {
    auto body=std::make_shared<ModelAsset>(*MakeHumanModel(preset));
    std::vector<AnimationClip> clips;
    for (unsigned i=0;i<ClipNames.size();++i) {
        const auto source=std::ranges::find(body->Animations,ClipNames[i],&AnimationClip::Name);
        const bool authored=useExternal && source!=body->Animations.end() && source->Duration>0;
        if (i==2) { authoredSitting=authored; }
        clips.push_back(authored ? *source : DemoClip(*body,i));
    }
    body->Animations=std::move(clips);
    return body;
}

class FittingRoom {
public:
    FittingRoom(Scene& scene,UiCanvas& canvas,std::filesystem::path sources,bool precise,bool useExternal)
        : scene_(scene),ui_(canvas),sources_(std::move(sources)),precise_(precise),
          bodies_{BodyWithMotions(Presets[0],useExternal,authoredSitting_[0]),
                  BodyWithMotions(Presets[1],useExternal,authoredSitting_[1])},
          rig_(wardrobe::AddBody(scene_,bodies_[0],Presets[0],0)) {
        if (sources_.empty()) { throw std::runtime_error("The bundled garment directory could not be found."); }
        scene_.SetName(rig_.Body,"Fitting character");
        scene_.SetUserKey(rig_.Body,std::string(WearerKey));
        scene_.SetClothRenderMeshRefinement(precise);
        scene_.Sun={{-.39f,-.75f,-.54f},{1,.96f,.9f},1.27f,.48f};
        scene_.MainCamera=wardrobe::Camera(false,true);
        scene_.MainCamera.OrthographicHeight=2.18f;
        Stand();
        for (const auto slot:{1u,0u,2u,3u}) { Equip(slot,selected_[slot]); }
        BuildControls();
        Refresh();
    }

    void Tick(double elapsed) {
        for (auto button:Require(ui_.PollActivations())) { Activate(button); }
        const auto step=std::clamp(elapsed,0.,2*wardrobe::FrameSeconds);
        if ((!playing_ && !settling_) || step<=0) { return; }
        if (playing_) {
            const auto duration=bodies_[preset_]->Animations[motion_-1].Duration;
            time_+=step;
            if (motion_==3) {
                time_=std::min(time_,duration);
                if (time_>=duration) { playing_=false; settling_=12; Refresh(); }
            } else { time_=std::fmod(time_,duration); }
            Sample();
        }
        if (motion_==3) {
            const auto hands=authoredSitting_[preset_] ? wardrobe::HandContacts::SupportSampledHands :
                wardrobe::HandContacts::PlaceHandsOnLap;
            wardrobe::FitHandsToLap(scene_,rig_,{},hands);
        }
        // Keep playback light. Once the character has stopped, publish one
        // precise contact frame so close-fitting shoulders can be inspected.
        const bool reviewPose=!precise_ && !playing_ && settling_==1;
        if (reviewPose) { scene_.SetClothRenderMeshRefinement(true); }
        scene_.UpdateCloth(step);
        if (reviewPose) { scene_.SetClothRenderMeshRefinement(false); }
        if (settling_) { --settling_; }
    }

    void Exercise() {
        const auto check=[&](bool condition,const char* error) {
            if (!condition) { throw std::runtime_error(error); }
        };
        const auto click=[&](UiId button) {
            for (const auto [width,height]:{std::pair{960.f,600.f},std::pair{1240.f,690.f}}) {
                const auto layout=Require(ui_.ResolveLayout(width,height));
                const auto box=std::ranges::find(layout,button,&UiLayoutBox::Id);
                check(box!=layout.end(),"Fitting control has no layout.");
                const float x=box->Transform[4]+box->Width*.5f,y=box->Transform[5]+box->Height*.5f;
                check(x<width && y<height,"Fitting control is outside the viewport.");
            }
            const auto layout=Require(ui_.ResolveLayout(WindowWidth,WindowHeight));
            const auto box=std::ranges::find(layout,button,&UiLayoutBox::Id);
            const float x=box->Transform[4]+box->Width*.5f,y=box->Transform[5]+box->Height*.5f;
            Require(ui_.ProcessInput({UiInputType::Down,x,y},WindowWidth,WindowHeight));
            Require(ui_.ProcessInput({UiInputType::Up,x,y},WindowWidth,WindowHeight));
            Tick(0);
        };
        for (unsigned preset=0;preset<Presets.size();++preset) {
            click(genderButtons_[preset]);
            check(scene_.GetObject(rig_.Body).Model->Human->Preset==Presets[preset],"Gender button did not change the body.");
            for (unsigned slot=0;slot<Choices.size();++slot) {
                for (unsigned option=0;option<Choices[slot].size();++option) {
                    click(garmentButtons_[slot][option]);
                    const auto& choice=Choices[slot][option];
                    const auto id=scene_.FindObjectByUserKey(SlotKeys[slot]);
                    if (!choice.File) { check(!id,"Clearing a garment left the slot occupied."); continue; }
                    const auto& object=scene_.GetObject(id);
                    check(object.Parent==rig_.Body && object.Model->Garment->Spec.Source->SourcePath.filename()==choice.File &&
                          object.Model->Garment->Body==bodies_[preset],"Garment button did not fit the correct asset.");
                }
            }
        }
        click(garmentButtons_[2][1]);
        const auto foot=FindSkeletonJoint(bodies_[preset_]->Skeleton,"Foot.L");
        for (unsigned motion=1;motion<=3;++motion) {
            click(motionButtons_[motion]);
            const auto start=scene_.EvaluatePose(rig_.Body).Global[foot].Elements;
            const auto cloth=scene_.GetClothSurface(garments_[0])->Revision;
            for (int frame=0;frame<28;++frame) { Tick(wardrobe::FrameSeconds); }
            check(scene_.GetAnimation(rig_.Body).Clip()==motion-1 &&
                  scene_.EvaluatePose(rig_.Body).Global[foot].Elements!=start &&
                  scene_.GetClothSurface(garments_[0])->Revision>cloth,"Animation button did not move the wearer and cloth.");
            if (motion!=3 || scene_.GetAnimation(rig_.Body).IKTargets().empty()) {
                const auto pose=scene_.EvaluatePose(rig_.Body);
                const auto& skeleton=bodies_[preset_]->Skeleton;
                const auto base=ComposePose(skeleton,scene_.GetAnimation(rig_.Body).EvaluateBasePose());
                for (const auto name:{"UpperArm.L","UpperArm.R","Forearm.L","Forearm.R","Palm.L","Palm.R"}) {
                    const auto joint=FindSkeletonJoint(skeleton,name);
                    check(std::ranges::equal(pose.Local[joint].Elements,base.Local[joint].Elements,
                                            [](float a,float b){return std::abs(a-b)<1e-5f;}),
                          "Playback must preserve the selected clip's arm tracks.");
                }
            }
            if (motion==2) {
                const auto pose=scene_.EvaluatePose(rig_.Body);
                const auto joint=[&](const char* name) {
                    return pose.Global[FindSkeletonJoint(bodies_[preset_]->Skeleton,name)].TransformPoint({});
                };
                const auto upper=joint("UpperArm.L"),elbow=joint("Forearm.L"),wrist=joint("Palm.L");
                const Vec3 a{elbow.X-upper.X,elbow.Y-upper.Y,elbow.Z-upper.Z};
                const Vec3 b{wrist.X-elbow.X,wrist.Y-elbow.Y,wrist.Z-elbow.Z};
                const float cosine=(a.X*b.X+a.Y*b.Y+a.Z*b.Z)/(std::hypot(a.X,a.Y,a.Z)*std::hypot(b.X,b.Y,b.Z));
                check(cosine<.65f && cosine>-.65f,"A running elbow must bend instead of twisting its long axis.");
            }
        }
        const auto beforeSwitch=garments_;
        click(genderButtons_[0]);
        check(garments_==beforeSwitch && playing_ && scene_.GetAnimation(rig_.Body).Clip()==2,
              "Changing body interrupted playback or replaced an outfit slot.");
        click(pause_);
        const auto currentFoot=FindSkeletonJoint(bodies_[preset_]->Skeleton,"Foot.L");
        const auto paused=scene_.EvaluatePose(rig_.Body).Global[currentFoot].Elements;
        Tick(wardrobe::FrameSeconds);
        check(paused==scene_.EvaluatePose(rig_.Body).Global[currentFoot].Elements,"Pause did not hold the pose.");
        click(garmentButtons_[2][0]);
        time_=bodies_[preset_]->Animations[2].Duration;
        Sample();
        for (const auto option:{1u,3u,0u}) {
            click(garmentButtons_[1][option]);
            for (int frame=0;frame<18;++frame) { Tick(wardrobe::FrameSeconds); }
            const auto& skeleton=bodies_[preset_]->Skeleton;
            const auto& player=scene_.GetAnimation(rig_.Body);
            check(!playing_ && player.IKTargets().size()==2,"Changing a seated outfit must refresh both hand contacts.");
            const wardrobe::LapContact contact(scene_,rig_.Body,scene_.EvaluatePose(rig_.Body));
            for (const bool left:{true,false}) {
                const auto hand=FindSkeletonJoint(skeleton,left ? "Palm.L" : "Palm.R");
                const auto hip=FindSkeletonJoint(skeleton,left ? "Hip.L" : "Hip.R");
                bool fabric=false;
                const auto error=contact.Lift(hand,hip,0,0,&fabric);
                check(error && std::abs(*error)<.004f && fabric==(option!=0),
                      "A settled hand must rest on the covered or exposed knee.");
            }
        }
        click(motionButtons_[0]);
        check(scene_.GetAnimation(rig_.Body).IKTargets().empty(),"Standing must release seated hand contacts.");
        click(genderButtons_[0]);
        for (unsigned slot=0;slot<Choices.size();++slot) { click(garmentButtons_[slot][0]); }
        const auto ids=scene_.ObjectIds();
        check(std::ranges::count_if(ids,[&](ObjectId id){return bool(scene_.GetObject(id).Model->Human);})==1,
              "The example must display one wearer.");
        std::puts("Both bodies, garment buttons, three clips, paused hand contacts and standing verified.");
    }

private:
    UiId Control(UiKind kind,float x,float y,float w,float h,std::string text) {
        UiElement e;
        e.Kind=kind;
        e.Text=std::move(text);
        e.Layout={x,y,w,h};
        e.Typography.Size=kind==UiKind::Button ? 13.f : 14.f;
        e.Typography.Padding={6,2,6,2};
        e.BlocksInput=kind!=UiKind::Text;
        e.Normal.Text={.87f,.94f,.96f,1};
        if (kind==UiKind::Panel) {
            e.Normal.Fill.fill({.043f,.073f,.090f,.98f});
            e.Normal.Radius.fill(12);
        } else if (kind==UiKind::Button) {
            e.Typography.Horizontal=UiAlign::Center;
            e.Normal.Fill.fill({.11f,.19f,.22f,1});
            e.Normal.Radius.fill(6);
            e.Hover=e.Normal;
            e.Hover->Fill.fill({.18f,.31f,.36f,1});
            e.Focused=e.Normal;
            e.Focused->Border={.70f,.92f,.88f,1};
            e.Focused->BorderWidth=2;
        }
        return Require(ui_.Add(e));
    }

    void BuildControls() {
        Control(UiKind::Panel,20,18,352,497,"");
        const auto title=Control(UiKind::Text,34,30,321,34,"Minvex 의상 피팅");
        auto heading=Require(ui_.Get(title));
        heading.Typography.Size=24;
        heading.Typography.Weight=650;
        Require(ui_.Set(title,heading));
        const auto row=[&](const char* caption,float y,auto labels,auto& buttons) {
            Control(UiKind::Text,34,y,318,22,caption);
            const float width=324.f/labels.size();
            for (std::size_t i=0;i<labels.size();++i) {
                buttons[i]=Control(UiKind::Button,34+width*i,y+25,width-5,32,labels[i]);
            }
        };
        row("성별",76,std::array{"여성","남성"},genderButtons_);
        for (unsigned slot=0;slot<Choices.size();++slot) {
            std::vector<const char*> labels;
            for (const auto& option:Choices[slot]) { labels.push_back(option.Label); }
            row(SlotNames[slot],141.f+63.f*slot,labels,garmentButtons_[slot]);
        }
        row("애니메이션",393,MotionLabels,motionButtons_);
        pause_=Control(UiKind::Button,34,463,101,34,"일시정지");
        status_=Control(UiKind::Text,143,463,206,33,"");
    }

    void Refresh() {
        const auto select=[&](auto buttons,unsigned active) {
            for (unsigned i=0;i<buttons.size();++i) {
                if (!buttons[i]) { continue; }
                auto item=Require(ui_.Get(buttons[i]));
                item.Normal.Fill.fill(i==active ? std::array{.37f,.71f,.66f,1.f} : std::array{.11f,.19f,.22f,1.f});
                item.Normal.Text=i==active ? std::array{.06f,.17f,.18f,1.f} : std::array{.87f,.94f,.96f,1.f};
                item.Hover->Fill.fill(i==active ? std::array{.49f,.79f,.74f,1.f} : std::array{.18f,.31f,.36f,1.f});
                item.Hover->Text=item.Normal.Text;
                item.Focused->Fill=item.Normal.Fill;
                item.Focused->Text=item.Normal.Text;
                Require(ui_.Set(buttons[i],item));
            }
        };
        select(genderButtons_,preset_);
        for (unsigned slot=0;slot<Choices.size();++slot) { select(garmentButtons_[slot],selected_[slot]); }
        select(motionButtons_,motion_);
        const bool ended=motion_==3 && time_>=bodies_[preset_]->Animations[2].Duration;
        Require(ui_.SetRuntimeText(pause_,motion_ && !playing_ ? (ended ? "다시 재생" : "계속 재생") : "일시정지"));
        const std::string state=std::string(MotionLabels[motion_])+
            (playing_ ? " 재생 중" : ended ? " 완료" : motion_ ? " 일시정지" : "");
        Require(ui_.SetRuntimeText(status_,state));
    }

    void Stand() {
        wardrobe::ResetBody(scene_,rig_);
        scene_.GetAnimation(rig_.Body).ApplyPose(Standing(*bodies_[preset_]));
    }

    void Sample() {
        auto& player=scene_.GetAnimation(rig_.Body);
        if (player.Clip()!=motion_-1) { player.ClearOverrides(); }
        wardrobe::SampleInPlace(scene_,rig_,motion_-1,time_,wardrobe::MotionContacts::PreserveArms);
    }

    void Equip(unsigned slot,unsigned option) {
        const auto& choice=Choices[slot][option];
        auto& id=garments_[slot];
        if (!choice.File) {
            if (id) { scene_.RemoveObject(id); id=NoObject; }
        } else {
            GarmentSpec spec;
            spec.Style=choice.Pattern;
            spec.Source=assets_.LoadModel(sources_/choice.File);
            spec.Fit.Fabric=choice.Fabric;
            if (id) { scene_.SetGarment(id,spec); }
            else {
                id=scene_.WearGarment(rig_.Body,spec);
                scene_.SetUserKey(id,SlotKeys[slot]);
            }
            scene_.SetName(id,choice.Label);
        }
        selected_[slot]=option;
        settling_=32;
    }

    void ChangeBody(unsigned preset) {
        if (preset==preset_) { return; }
        scene_.SetModel(rig_.Body,bodies_[preset]);
        preset_=preset;
        const auto& skeleton=bodies_[preset_]->Skeleton;
        const auto rest=ComposePose(skeleton,ReferencePoseBuffer(skeleton));
        rig_.Pelvis=FindSkeletonJoint(skeleton,"Pelvis");
        rig_.RestPelvis=rest.Global[rig_.Pelvis].TransformPoint({});
        rig_.Avoidance=MakeHumanoidIK(skeleton);
        Stand();
        if (motion_) {
            time_=std::min(time_,bodies_[preset_]->Animations[motion_-1].Duration);
            Sample();
        }
    }

    void Activate(UiId button) {
        const auto index=[&](const auto& buttons) {
            return std::ranges::find(buttons,button)-buttons.begin();
        };
        if (button==pause_) {
            if (!motion_) { return; }
            if (!playing_ && motion_==3 && time_>=bodies_[preset_]->Animations[2].Duration) { time_=0; }
            playing_=!playing_;
            if (!playing_) { settling_=12; }
        } else if (const auto gender=index(genderButtons_);gender<2) {
            ChangeBody(static_cast<unsigned>(gender));
            ResetFabric();
        } else if (const auto motion=index(motionButtons_);motion<4) {
            motion_=static_cast<unsigned>(motion);
            time_=0;
            playing_=motion_!=0;
            Stand();
            if (playing_) { Sample(); }
            ResetFabric();
        } else {
            for (unsigned slot=0;slot<Choices.size();++slot) {
                const auto option=index(garmentButtons_[slot]);
                if (option>=static_cast<std::ptrdiff_t>(Choices[slot].size())) { continue; }
                if (selected_[slot]!=static_cast<unsigned>(option)) { Equip(slot,static_cast<unsigned>(option)); }
                break;
            }
        }
        Refresh();
    }

    void ResetFabric() {
        for (auto id:garments_) {
            if (id && scene_.GetClothSurface(id)) { scene_.ResetCloth(id); }
        }
        settling_=32;
    }

    Scene& scene_;
    UiCanvas& ui_;
    std::filesystem::path sources_;
    bool precise_;
    AssetRegistry assets_;
    std::array<bool,2> authoredSitting_{};
    std::array<ModelHandle,2> bodies_;
    wardrobe::BodyRig rig_;
    std::array<ObjectId,4> garments_{};
    std::array<unsigned,4> selected_{0,0,0,0};
    std::array<UiId,2> genderButtons_{};
    std::array<std::array<UiId,4>,4> garmentButtons_{};
    std::array<UiId,4> motionButtons_{};
    UiId pause_{},status_{};
    unsigned preset_=0,motion_=0,settling_=0;
    double time_=0;
    bool playing_=false;
};
} // namespace

int main(int argc,char** argv) try {
    const std::string_view option=argc>1 ? argv[1] : "";
    const bool exercise=option=="--exercise" || option=="--exercise-window";
    const bool windowTest=option=="--exercise-window";
    const bool save=option=="--save-example",check=option=="--check-example";
    if (!((argc==1) || (argc==2 && (exercise || option=="--precise")) || (argc==3 && (save || check)))) {
        std::fputs("Usage: minvex_wardrobe_fitting [--precise | --exercise | --exercise-window | --save-example SCENE | --check-example SCENE]\n",stderr);
        return 2;
    }
    if (check) {
        AssetRegistry assets;
        const auto archive=Require(LoadScene(argv[2],assets));
        const auto& scene=archive.World;
        const auto wearer=scene.FindObjectByUserKey(WearerKey);
        if (!wearer || scene.Size()!=4 || !scene.GetObject(wearer).Model->Human) {
            throw std::runtime_error("The sample scene must contain one wearer and three garments.");
        }
        for (unsigned slot=0;slot<3;++slot) {
            const auto& object=scene.GetObject(scene.FindObjectByUserKey(SlotKeys[slot]));
            if (object.Parent!=wearer || !object.Model->Garment ||
                object.Model->Garment->Spec.Source->SourcePath.filename()!=Choices[slot][0].File) {
                throw std::runtime_error("The sample scene did not preserve its garment references.");
            }
        }
        std::puts("The registered fitting scene reopened with its original assets.");
        return 0;
    }
    const auto sources=wardrobe::SourceDirectory(argv[0]);
    if (save || (exercise && !windowTest)) {
        Scene scene;
        UiCanvas ui;
        FittingRoom room(scene,ui,sources,save,false);
        if (save) { Require(SaveScene(scene,argv[2])); }
        else { room.Exercise(); }
        return 0;
    }
    ViewerOptions options;
    options.Width=WindowWidth;
    options.Height=WindowHeight;
    options.Title="Minvex | Wardrobe Fitting";
    options.ClearColor=wardrobe::Backdrop;
    options.AutoFrame=false;
    options.AutoStudioLighting=false;
    options.Quality.Overrides.Pbr=true;
    options.Quality.Overrides.Shadow=ShadowMode::Off;
    options.Quality.AllowFallback=true;
    Viewer viewer(options);
    FittingRoom room(viewer.GetScene(),viewer.GetUi(),sources,option=="--precise",!windowTest);
    Require(viewer.SetCamera(viewer.GetScene().MainCamera));
    if (windowTest) { room.Exercise(); }
    ViewerRunOptions run;
    run.AdvanceAnimations=false;
    run.AdvanceCloth=false;
    run.FrameLimit=windowTest ? 4 : 0;
    run.OnFrame=[&](Viewer& active,const ViewerFrameInfo& frame) {
        room.Tick(frame.DeltaTimeSeconds);
        if (windowTest && frame.FrameNumber==3) {
            const auto debug=Require(active.GetRenderDebugInfo());
            if (debug.RenderedFrames<2 || std::ranges::none_of(debug.Passes,[](const auto& pass) {
                return pass.Name=="Scene" && pass.DrawCalls>0;
            })) { throw std::runtime_error("The fitting example did not render."); }
        }
    };
    Require(viewer.Run(run));
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr,"%s\n",error.what());
    return 1;
}
