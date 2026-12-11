#include <minvex/SceneIO.h>
#ifdef MINVEX_WARDROBE_REFERENCE_VIEWER
#include <minvex/Viewer.h>
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <stdexcept>

namespace {
using namespace lv;

struct Piece {
    const char* File;
    float Width=100, Length=100, ShoeLength=260;
    float SourceScale=1;
    GarmentFabric Fabric=GarmentFabric::Standard;
};
struct Look {
    const char* Key;
    const char* Name;
    HumanPreset Body;
    std::span<const Piece> Pieces;
    float ArmDrop;
    float Turn;
};

constexpr std::array street{Piece{"white-hoodie.glb"},Piece{"jogger-sweatpants.glb",100,92},
                            Piece{"black-ankle-boot.glb",100,100,260,1.04f}};
constexpr std::array utility{Piece{"white-crew-neck-t-shirt.glb"},Piece{"denim-shorts.glb"},Piece{"leather-work-boot.glb"}};
constexpr std::array casual{Piece{.File="denim-mini-skirt.glb",.Fabric=GarmentFabric::BodyHugging},
                            Piece{"crewneck-sweatshirt.glb"},
                            Piece{.File="black-high-heel-shoe.glb",.SourceScale=1.02f}};
constexpr std::array longSkirt{Piece{"long-maxi-skirt.glb"},Piece{"low-poly-blue-polo-shirt.glb"},Piece{"white-leather-sneaker.glb"}};
constexpr std::array dress{Piece{"vintage-athletic-dress-uniform.glb"},Piece{"white-leather-sneaker.glb"}};
constexpr std::array cloak{Piece{"athletic-gym-shorts.glb",86},Piece{"black-hooded-cloak.glb"},Piece{"white-leather-sneaker.glb"}};
constexpr std::array looks{
    Look{"street","Streetwear / joggers and ankle boots",HumanPreset::Male,street,71,22},
    Look{"utility","Utility / denim shorts and work boots",HumanPreset::Male,utility,73,-13},
    Look{"casual","Casual / fitted denim mini and high heels",HumanPreset::Female,casual,72,9},
    Look{"long-skirt","Long skirt / polo and pleated maxi",HumanPreset::Female,longSkirt,71,-10},
    Look{"dress","Vintage / athletic dress",HumanPreset::Female,dress,70,11},
    Look{"cloak","Outerwear / hooded cloak",HumanPreset::Male,cloak,78,-12},
};

template<class T>
T Require(Result<T> result) {
    if (!result) { throw std::runtime_error(result.Error().Message); }
    return std::move(result).Value();
}

Quaternion Rotation(Vec3 axis,float degrees) {
    const auto angle=degrees*std::numbers::pi_v<float>/360;
    const auto sine=std::sin(angle);
    return {axis.X*sine,axis.Y*sine,axis.Z*sine,std::cos(angle)};
}

Quaternion Combine(Quaternion q,Quaternion r) {
    return {q.W*r.X+q.X*r.W+q.Y*r.Z-q.Z*r.Y,q.W*r.Y-q.X*r.Z+q.Y*r.W+q.Z*r.X,
            q.W*r.Z+q.X*r.Y-q.Y*r.X+q.Z*r.W,q.W*r.W-q.X*r.X-q.Y*r.Y-q.Z*r.Z};
}

Quaternion RotationInRestSpace(const SkeletonAsset& skeleton,const EvaluatedPose& rest,JointId joint,Vec3 axis,float degrees) {
    const auto inverse=rest.Global[skeleton.Joints[joint].Parent].InverseAffine();
    const auto origin=inverse.TransformPoint({});
    const auto direction=inverse.TransformPoint(axis);
    return Rotation({direction.X-origin.X,direction.Y-origin.Y,direction.Z-origin.Z},degrees);
}

void RestArms(AnimationPlayer& player,float drop) {
    const auto& skeleton=player.Model()->Skeleton;
    const auto rest=ComposePose(skeleton,ReferencePoseBuffer(skeleton));
    for (const bool left:{true,false}) {
        const auto joint=FindSkeletonJoint(skeleton,left ? "UpperArm.L":"UpperArm.R");
        auto local=skeleton.Joints[joint].ReferenceLocal;
        local.Rotation=Combine(RotationInRestSpace(skeleton,rest,joint,{0,0,1},left ? -drop:drop),local.Rotation);
        player.SetJointOverride(joint,local);
    }
}

void Settle(Scene& scene) {
    for (int tick=0;tick<120;++tick) { scene.UpdateCloth(1./60); }
}

class WalkPreview {
public:
    explicit WalkPreview(Scene& scene) : scene_(scene) {
        for (const auto& look:looks) {
            const auto key=std::string("wardrobe.")+look.Key;
            const auto id=scene_.FindObjectByUserKey(key);
            if (!id) { throw std::runtime_error("The walking preview needs all six reference figures."); }
            auto& player=scene_.GetAnimation(id);
            const auto& model=*player.Model();
            const auto hips=FindSkeletonJoint(model.Skeleton,"Pelvis");
            auto& figure=figures_.emplace_back();
            figure.Id=id;
            figure.Station=scene_.GetObject(id).LocalTransform;
            figure.Standing=player.Overrides();
            figure.Pelvis=hips;
            figure.StandingPelvis=player.Evaluate().Global[hips].TransformPoint({});
            const auto clip=std::ranges::find(model.Animations,"Walking",&AnimationClip::Name);
            if (clip!=model.Animations.end() && clip->Duration>0) {
                figure.Clip=static_cast<std::size_t>(clip-model.Animations.begin());
            }
            const auto rest=ComposePose(model.Skeleton,ReferencePoseBuffer(model.Skeleton));
            constexpr std::array names{"Hip.L","Hip.R","Shin.L","Shin.R","Foot.L","Foot.R","UpperArm.L","UpperArm.R"};
            for (std::size_t i=0;i<names.size();++i) {
                const auto joint=FindSkeletonJoint(model.Skeleton,names[i]);
                auto local=model.Skeleton.Joints[joint].ReferenceLocal;
                const auto standing=std::ranges::find(figure.Standing.Joints,joint,&PoseJoint::Joint);
                if (standing!=figure.Standing.Joints.end()) { local=standing->Local; }
                figure.Joints[i]={joint,local,RotationInRestSpace(model.Skeleton,rest,joint,{1,0,0},180)};
            }
            for (const auto& piece:look.Pieces) {
                const auto garment=scene_.FindObjectByUserKey(key+"."+piece.File);
                if (garment && scene_.GetClothSurface(garment)) { cloth_.push_back(garment); }
            }
        }
    }

    bool Walking() const noexcept { return walking_; }

    void Toggle() {
        walking_=!walking_;
        remainder_=0;
        time_=0;
        for (const auto& figure:figures_) {
            auto& player=scene_.GetAnimation(figure.Id);
            player.ResetPose();
            scene_.SetTransform(figure.Id,figure.Station);
            if (!walking_) { player.ApplyPose(figure.Standing); }
            if (walking_ && figure.Clip) { player.Play(*figure.Clip); player.Pause(); }
        }
        if (walking_) { Sample(); }
        for (const auto id:cloth_) { scene_.ResetCloth(id); }
        // Publish the restored or starting pose even if the display tick is too short.
        scene_.UpdateCloth(StepSeconds);
        settleTicks_=walking_ ? 0 : 119;
    }

    void Advance(double elapsed) {
        if (!walking_ && !settleTicks_) { return; }
        remainder_=std::min(remainder_+elapsed,4*StepSeconds);
        while (remainder_>=StepSeconds && (walking_ || settleTicks_)) {
            remainder_-=StepSeconds;
            if (walking_) { time_+=StepSeconds; Sample(); }
            else { --settleTicks_; }
            scene_.UpdateCloth(StepSeconds);
        }
    }

private:
    static constexpr double StepSeconds=1./60;
    struct JointMotion { JointId Id; Transform Rest; Quaternion PitchAxis; };
    struct Figure {
        ObjectId Id;
        JointId Pelvis;
        Transform Station;
        PoseAsset Standing;
        Vec3 StandingPelvis;
        std::optional<std::size_t> Clip;
        std::array<JointMotion,8> Joints;
    };

    void Sample() {
        for (const auto& figure:figures_) {
            auto& player=scene_.GetAnimation(figure.Id);
            if (figure.Clip) {
                const auto& clip=player.Model()->Animations[*figure.Clip];
                player.Seek(std::fmod(time_,clip.Duration));
            } else {
                const float a=static_cast<float>(time_*2*std::numbers::pi);
                const float stride=std::cos(a),lift=std::sin(a);
                const std::array angles{-22*stride,22*stride,7+39*std::max(0.f,lift),7+39*std::max(0.f,-lift),
                                        -12*lift,12*lift,16*stride,-16*stride};
                PoseAsset pose;
                pose.SkeletonSignature=player.Model()->Skeleton.Signature;
                for (std::size_t i=0;i<figure.Joints.size();++i) {
                    const auto& joint=figure.Joints[i];
                    auto transform=joint.Rest;
                    const auto& axis=joint.PitchAxis;
                    transform.Rotation=Combine(Rotation({axis.X,axis.Y,axis.Z},angles[i]),transform.Rotation);
                    pose.Joints.push_back({joint.Id,transform});
                }
                player.ApplyPose(pose);
            }
            const auto hips=player.Evaluate().Global[figure.Pelvis].TransformPoint({});
            const auto offset=Mat4::Rotation(figure.Station.Rotation).TransformPoint(
                {figure.StandingPelvis.X-hips.X,0,figure.StandingPelvis.Z-hips.Z});
            auto placement=figure.Station;
            placement.Position.X+=offset.X;
            placement.Position.Z+=offset.Z;
            scene_.SetTransform(figure.Id,placement);
        }
    }

    Scene& scene_;
    std::vector<Figure> figures_;
    std::vector<ObjectId> cloth_;
    double time_=0, remainder_=0;
    unsigned settleTicks_=0;
    bool walking_=false;
};

void CheckWalk(Scene& scene) {
    WalkPreview preview(scene);
    const auto wearer=scene.FindObjectByUserKey("wardrobe.casual");
    const auto skirt=scene.FindObjectByUserKey("wardrobe.casual.denim-mini-skirt.glb");
    const auto& player=scene.GetAnimation(wearer);
    const auto joint=FindSkeletonJoint(player.Model()->Skeleton,"Foot.L");
    const auto resting=scene.EvaluatePose(wearer).Global[joint].Elements;
    const auto station=scene.GetObject(wearer).LocalTransform.Position;
    const auto revision=scene.GetClothSurface(skirt)->Revision;
    preview.Toggle();
    for (int i=0;i<22;++i) { preview.Advance(1./60); }
    if (!preview.Walking() || scene.EvaluatePose(wearer).Global[joint].Elements==resting ||
        scene.GetClothSurface(skirt)->Revision<=revision) {
        throw std::runtime_error("Walking did not animate the heeled wearer and skirt.");
    }
    preview.Toggle();
    const auto restored=scene.GetObject(wearer).LocalTransform.Position;
    if (preview.Walking() || scene.EvaluatePose(wearer).Global[joint].Elements!=resting ||
        station.X!=restored.X || station.Y!=restored.Y || station.Z!=restored.Z) {
        throw std::runtime_error("Walking preview did not return to the standing reference.");
    }
    std::puts("Walking moves the heeled wearer and fitted skirt and restores the standing pose.");
}

#ifdef MINVEX_WARDROBE_REFERENCE_VIEWER
UiId WalkButton(UiCanvas& ui) {
    UiElement button;
    button.Name="Walking preview";
    button.Text="Walk";
    button.Kind=UiKind::Button;
    button.Layout={0,-15,164,42};
    button.Layout.AnchorX=button.Layout.PivotX=.5f;
    button.Layout.AnchorY=button.Layout.PivotY=1.f;
    button.Typography.Horizontal=UiAlign::Center;
    button.Typography.Size=17;
    button.Typography.Weight=650;
    button.Typography.Padding.fill(0);
    button.Normal.Text={.07f,.16f,.21f,1};
    button.Normal.Fill.fill({.60f,.86f,.80f,1});
    button.Normal.Radius.fill(10);
    button.Hover=button.Normal;
    button.Hover->Fill.fill({.74f,.93f,.88f,1});
    button.Pressed=button.Normal;
    button.Pressed->Fill.fill({.45f,.74f,.68f,1});
    button.Focused=button.Normal;
    button.Focused->Border={1,1,1,1};
    button.Focused->BorderWidth=2;
    return Require(ui.Add(button));
}

void CheckWalkButton() {
    UiCanvas ui;
    const auto button=WalkButton(ui);
    for (const auto [width,height]:{std::pair{1440.f,810.f},std::pair{800.f,450.f}}) {
        const auto layout=Require(ui.ResolveLayout(width,height));
        const auto box=std::ranges::find(layout,button,&UiLayoutBox::Id);
        if (box==layout.end()) { throw std::runtime_error("Walking button has no layout."); }
        const float x=box->Transform[4]+box->Width*.5f,y=box->Transform[5]+box->Height*.5f;
        Require(ui.ProcessInput({UiInputType::Down,x,y},width,height));
        Require(ui.ProcessInput({UiInputType::Up,x,y},width,height));
        if (Require(ui.PollActivations())!=std::vector{button}) {
            throw std::runtime_error("Clicking Walk did not dispatch a button activation.");
        }
    }
}
#endif

void Inspect(Scene& scene,const std::filesystem::path& assets) {
    unsigned outfit=0;
    std::printf("outfit,asset,max_body_depth_mm,prior_layer_crossings\n");
    for (const auto& look:looks) {
        const auto wearer=scene.FindObjectByUserKey(std::string("wardrobe.")+look.Key);
        if (!wearer || !scene.GetObject(wearer).Model->Human) { throw std::runtime_error("A reference figure is missing."); }
        std::vector<ObjectId> worn;
        for (const auto& piece:look.Pieces) {
            const auto id=scene.FindObjectByUserKey(std::string("wardrobe.")+look.Key+"."+piece.File);
            if (!id) { throw std::runtime_error(std::string("Missing reference piece: ")+piece.File); }
            const auto& object=scene.GetObject(id);
            if (object.Parent!=wearer || !object.Model->Garment ||
                !std::filesystem::equivalent(object.Model->Garment->Spec.Source->SourcePath,assets/"garments"/piece.File) ||
                object.Model->Garment->Spec.Fit.Fabric!=piece.Fabric) {
                throw std::runtime_error("Reference garment did not retain its bundled source and wearer.");
            }
            const auto body=scene.InspectGarmentContact(id);
            std::size_t crossings=0;
            for (const auto inner:worn) { crossings+=scene.InspectGarmentLayerContact(inner,id).CrossingCount; }
            std::printf("%u,%s,%.3f,%zu\n",outfit+1,piece.File,1000*body.MaxDepth,crossings);
            const auto style=object.Model->Garment->Spec.Style;
            const bool footwear=GetGarmentRegion(style)==GarmentRegion::Footwear;
            if (crossings || body.MaxDepth>(footwear ? .008f : .003f)) {
                throw std::runtime_error(std::string("Standing reference contact exceeds the limit: ")+piece.File);
            }
            const auto bounds=scene.GetModelBounds(id);
            if ((style==GarmentStyle::Dress && bounds.Min.Y>.65f) ||
                (style==GarmentStyle::HoodedCloak && (bounds.Min.Y>.28f || bounds.Max.Y<1.68f))) {
                throw std::runtime_error("A long garment lost its standing silhouette.");
            }
            worn.push_back(id);
        }
        ++outfit;
    }
}

Scene Assemble(const std::filesystem::path& path,AssetRegistry& assets) {
    Scene scene;
    scene.MainCamera.Position={0,1.07f,7.f};
    scene.MainCamera.Target={0,1.07f,0};
    scene.MainCamera.Projection=CameraProjection::Orthographic;
    scene.MainCamera.OrthographicHeight=3.88f;
    scene.Sun={{-.38f,-.61f,-.69f},{1,.97f,.93f},1.19f,.57f};
    const auto stage=scene.AddModel(assets.LoadModel(path/"WardrobeReferenceStage.glb"));
    scene.SetName(stage,"Wardrobe display");
    std::array figures{MakeHumanModel(HumanPreset::Male,HumanMeasurements{174}),
                       MakeHumanModel(HumanPreset::Female,HumanMeasurements{170})};
    for (std::size_t i=0;i<looks.size();++i) {
        const auto& look=looks[i];
        Transform placement;
        placement.Position.X=(static_cast<float>(i)-2.5f)*1.06f;
        placement.Rotation=Rotation({0,1,0},look.Turn);
        const auto wearer=scene.AddModel(figures[look.Body==HumanPreset::Female],placement);
        const auto key=std::string("wardrobe.")+look.Key;
        scene.SetName(wearer,look.Name);
        scene.SetUserKey(wearer,key);
        RestArms(scene.GetAnimation(wearer),look.ArmDrop);
        for (const auto& piece:look.Pieces) {
            const auto catalog=GarmentCatalog();
            const auto found=std::ranges::find_if(catalog,[&](const auto& e){return std::string_view(e.Filename)==piece.File;});
            if (found==catalog.end()) { throw std::runtime_error(std::string("Unknown catalog piece: ")+piece.File); }
            GarmentSpec spec;
            spec.Style=found->Style;
            spec.Source=assets.LoadModel(path/"garments"/piece.File);
            spec.Fit.WidthPercent=piece.Width;
            spec.Fit.LengthPercent=piece.Length;
            spec.Fit.ShoeLengthMm=piece.ShoeLength;
            spec.Fit.Fabric=piece.Fabric;
            spec.SourceScale=piece.SourceScale;
            const auto id=scene.WearGarment(wearer,spec);
            scene.SetName(id,found->Name);
            scene.SetUserKey(id,key+"."+piece.File);
        }
    }
    return scene;
}
}

int main(int argc,char** argv) try {
#ifdef MINVEX_WARDROBE_REFERENCE_VIEWER
    if (argc==3 && std::string_view(argv[1])=="--view") {
        lv::ViewerOptions options;
        options.Title="Minvex - Garment Fitting Reference";
        options.Width=1440;
        options.Height=810;
        options.Quality.AllowFallback=true;
        options.Quality.Overrides.Pbr=true;
        options.Quality.Overrides.Shadow=lv::ShadowMode::Off;
        lv::Viewer viewer(options);
        Require(viewer.OpenScene(argv[2]));
        Settle(viewer.GetScene());
        WalkPreview preview(viewer.GetScene());
        const auto button=WalkButton(viewer.GetUi());
        const auto toggle=[&] {
            preview.Toggle();
            Require(viewer.GetUi().SetRuntimeText(button,preview.Walking() ? "Stand" : "Walk"));
        };
        lv::ViewerRunOptions run;
        run.AdvanceAnimations=false;
        run.AdvanceCloth=false;
        run.OnFrame=[&](lv::Viewer& app,const lv::ViewerFrameInfo& frame) {
            for (const auto activated:Require(app.GetUi().PollActivations())) {
                if (activated==button) { toggle(); }
            }
            preview.Advance(frame.DeltaTimeSeconds);
        };
        run.OnInput=[&](lv::Viewer&,const lv::ViewerInputEvent& event) {
            if (event.Type!=lv::ViewerInputType::KeyDown || event.Key!=lv::ViewerKey::Space ||
                event.Repeat || event.Shortcut) { return false; }
            toggle();
            return true;
        };
        Require(viewer.Run(run));
        return 0;
    }
#endif
    if (argc!=3 && argc!=4) {
        std::fprintf(stderr,"Usage: minvex_wardrobe_reference ASSET_DIRECTORY SCENE [--check]\n");
#ifdef MINVEX_WARDROBE_REFERENCE_VIEWER
        std::fprintf(stderr,"       minvex_wardrobe_reference --view SCENE\n");
#endif
        return 2;
    }
    const std::filesystem::path assetsPath=argv[1],scenePath=argv[2];
    if (argc==3) {
        lv::AssetRegistry sources;
        auto scene=Assemble(assetsPath,sources);
        Require(lv::SaveScene(scene,scenePath));
    } else if (std::string_view(argv[3])!="--check") {
        return 2;
    }
    lv::AssetRegistry reloadedAssets;
    auto archive=Require(lv::LoadScene(scenePath,reloadedAssets));
    for (const auto& entry:lv::GarmentCatalog()) {
        reloadedAssets.LoadModel(assetsPath/"garments"/entry.Filename);
    }
    Settle(archive.World);
    Inspect(archive.World,assetsPath);
    if (argc==4) {
#ifdef MINVEX_WARDROBE_REFERENCE_VIEWER
        CheckWalkButton();
#endif
        CheckWalk(archive.World);
    }
    return 0;
} catch(const std::exception& error) {
    std::fprintf(stderr,"%s\n",error.what());
    return 1;
}
