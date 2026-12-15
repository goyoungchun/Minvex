#include "WardrobeFittingScene.h"
#include "Studio.h"

#include <minvex/SceneIO.h>
#include <minvex/Viewer.h>

#include <cstdio>
#include <string_view>

namespace {
using namespace wardrobe_fitting;
constexpr int WindowWidth=1240,WindowHeight=690;

template<class T> T Require(Result<T> result) {
    if (!result) { throw std::runtime_error(result.Error().Message); }
    return std::move(result).Value();
}

class FittingRoom {
public:
    FittingRoom(Scene& scene,UiCanvas& canvas,std::filesystem::path sources,bool precise,bool useExternal)
        : scene_(scene),ui_(canvas),fitting_(scene,std::move(sources),precise,useExternal) {
        SetView(0);
        BuildControls();
        Refresh();
    }

    void Tick(double elapsed) {
        for (auto button:Require(ui_.PollActivations())) { Activate(button); }
        const bool playing=fitting_.Playing();
        fitting_.Tick(elapsed);
        if (playing!=fitting_.Playing()) { Refresh(); }
    }

    void Exercise(bool leaveSeated=false) {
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
        for (unsigned i:{1u,2u,3u,0u}) {
            const auto before=scene_.MainCamera.ViewProjection(1).Elements;
            click(viewButtons_[i]);
            check(before!=scene_.MainCamera.ViewProjection(1).Elements,"The inspection view did not change.");
        }
        for (unsigned preset=0;preset<Presets.size();++preset) {
            click(genderButtons_[preset]);
            check(scene_.GetObject(fitting_.Wearer()).Model->Human->Preset==Presets[preset],"Gender button did not change the body.");
            for (unsigned slot=0;slot<Choices.size();++slot) {
                for (unsigned option=0;option<Choices[slot].size();++option) {
                    click(garmentButtons_[slot][option]);
                    const auto& choice=Choices[slot][option];
                    const auto id=scene_.FindObjectByUserKey(SlotKeys[slot]);
                    if (!choice.File) { check(!id,"Clearing a garment left the slot occupied."); continue; }
                    const auto& object=scene_.GetObject(id);
                    const bool denimSkirt=std::string_view(choice.File)=="denim-mini-skirt.glb";
                    check(object.Parent==fitting_.Wearer() && object.Model->Garment->Spec.Source->SourcePath.filename()==choice.File &&
                          (object.Model->Garment->Spec.Fit.Fabric==GarmentFabric::BodyHugging)==denimSkirt &&
                          object.Model->Garment->Body==scene_.GetObject(fitting_.Wearer()).Model,
                          "Garment button did not fit the correct asset.");
                }
            }
        }
        click(garmentButtons_[2][1]);
        const auto foot=FindSkeletonJoint(scene_.GetObject(fitting_.Wearer()).Model->Skeleton,"Foot.L");
        for (unsigned motion=1;motion<=3;++motion) {
            click(motionButtons_[motion]);
            const auto start=scene_.EvaluatePose(fitting_.Wearer()).Global[foot].Elements;
            const auto cloth=scene_.GetClothSurface(fitting_.Garments()[0])->Revision;
            for (int frame=0;frame<28;++frame) { Tick(wardrobe::FrameSeconds); }
            check(scene_.GetAnimation(fitting_.Wearer()).Clip()==motion-1 &&
                  scene_.EvaluatePose(fitting_.Wearer()).Global[foot].Elements!=start &&
                  scene_.GetClothSurface(fitting_.Garments()[0])->Revision>cloth,"Animation button did not move the wearer and cloth.");
            if (motion!=3 || scene_.GetAnimation(fitting_.Wearer()).IKTargets().empty()) {
                const auto pose=scene_.EvaluatePose(fitting_.Wearer());
                const auto& skeleton=scene_.GetObject(fitting_.Wearer()).Model->Skeleton;
                const auto base=ComposePose(skeleton,scene_.GetAnimation(fitting_.Wearer()).EvaluateBasePose());
                for (const auto name:{"UpperArm.L","UpperArm.R","Forearm.L","Forearm.R","Palm.L","Palm.R"}) {
                    const auto joint=FindSkeletonJoint(skeleton,name);
                    check(std::ranges::equal(pose.Local[joint].Elements,base.Local[joint].Elements,
                                            [](float a,float b){return std::abs(a-b)<1e-5f;}),
                          "Playback must preserve the selected clip's arm tracks.");
                }
            }
            if (motion==2) {
                const auto pose=scene_.EvaluatePose(fitting_.Wearer());
                const auto joint=[&](const char* name) {
                    return pose.Global[FindSkeletonJoint(scene_.GetObject(fitting_.Wearer()).Model->Skeleton,name)].TransformPoint({});
                };
                const auto upper=joint("UpperArm.L"),elbow=joint("Forearm.L"),wrist=joint("Palm.L");
                const Vec3 a{elbow.X-upper.X,elbow.Y-upper.Y,elbow.Z-upper.Z};
                const Vec3 b{wrist.X-elbow.X,wrist.Y-elbow.Y,wrist.Z-elbow.Z};
                const float cosine=(a.X*b.X+a.Y*b.Y+a.Z*b.Z)/(std::hypot(a.X,a.Y,a.Z)*std::hypot(b.X,b.Y,b.Z));
                check(cosine<.65f && cosine>-.65f,"A running elbow must bend instead of twisting its long axis.");
            }
        }
        const auto beforeSwitch=fitting_.Garments();
        click(genderButtons_[0]);
        check(fitting_.Garments()==beforeSwitch && fitting_.Playing() && scene_.GetAnimation(fitting_.Wearer()).Clip()==2,
              "Changing body interrupted playback or replaced an outfit slot.");
        click(pause_);
        const auto currentFoot=FindSkeletonJoint(scene_.GetObject(fitting_.Wearer()).Model->Skeleton,"Foot.L");
        const auto paused=scene_.EvaluatePose(fitting_.Wearer()).Global[currentFoot].Elements;
        Tick(wardrobe::FrameSeconds);
        check(paused==scene_.EvaluatePose(fitting_.Wearer()).Global[currentFoot].Elements,"Pause did not hold the pose.");
        click(garmentButtons_[2][0]);
        click(pause_);
        for (int i=0;i<300 && fitting_.Playing();++i) { Tick(wardrobe::FrameSeconds); }
        for (const auto option:{1u,0u,3u}) {
            click(garmentButtons_[1][option]);
            for (int frame=0;frame<18;++frame) { Tick(wardrobe::FrameSeconds); }
            const auto& skeleton=scene_.GetObject(fitting_.Wearer()).Model->Skeleton;
            const auto& player=scene_.GetAnimation(fitting_.Wearer());
            check(!fitting_.Playing() && player.IKTargets().size()==2,"Changing a seated outfit must refresh both hand contacts.");
            const wardrobe::LapContact contact(scene_,fitting_.Wearer(),scene_.EvaluatePose(fitting_.Wearer()));
            for (const bool left:{true,false}) {
                const auto hand=FindSkeletonJoint(skeleton,left ? "Palm.L" : "Palm.R");
                const auto hip=FindSkeletonJoint(skeleton,left ? "Hip.L" : "Hip.R");
                bool fabric=false;
                const auto error=contact.Lift(hand,hip,0,0,&fabric);
                check(error && std::abs(*error)<.004f && fabric==(option!=0),
                      "A settled hand must rest on the covered or exposed knee.");
            }
        }
        if (leaveSeated) {
            std::puts("Seated garment and hand contacts ready for the native render check.");
            return;
        }
        click(motionButtons_[0]);
        check(scene_.GetAnimation(fitting_.Wearer()).IKTargets().empty(),"Standing must release seated hand contacts.");
        for (const auto gender:{0u,1u}) {
            click(genderButtons_[gender]);
            click(garmentButtons_[0][gender==0 ? 2 : 3]);
            click(garmentButtons_[1][gender==0 ? 1 : 3]);
            click(motionButtons_[3]);
            for (int frame=1;frame<=60;++frame) {
                Tick(1./30);
                if (frame%6!=0) { continue; }
                check(scene_.InspectGarmentLayerContact(fitting_.Garments()[0],fitting_.Garments()[1]).CrossingCount==0,
                      "The rendered layers must stay separate during preview playback.");
            }
        }
        click(motionButtons_[0]);
        click(genderButtons_[0]);
        for (unsigned slot=0;slot<Choices.size();++slot) { click(garmentButtons_[slot][0]); }
        const auto ids=scene_.ObjectIds();
        check(std::ranges::count_if(ids,[&](ObjectId id){return bool(scene_.GetObject(id).Model->Human);})==1,
              "The example must display one wearer.");
        std::puts("Both bodies, garment buttons, three clips, paused hand contacts and standing verified.");
    }

private:
    void SetView(unsigned index) {
        view_=index;
        auto camera=wardrobe::Camera(false,true);
        camera.OrthographicHeight=2.18f;
        const float yaw=std::array{0.f,studio::Pi*.25f,studio::Pi*.5f,studio::Pi}.at(index);
        const float s=std::sin(yaw),c=std::cos(yaw);
        // Keep the wearer on the right of the controls at every angle.
        camera.Target={-.48f*c,.91f,.48f*s};
        camera.Position={camera.Target.X+4*s,1.26f,camera.Target.Z+4*c};
        scene_.MainCamera=camera;
    }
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
        Control(UiKind::Panel,20,18,352,553,"");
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
        row("검수 시점",501,std::array{"정면","사선","측면","후면"},viewButtons_);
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
        select(genderButtons_,fitting_.Preset());
        for (unsigned slot=0;slot<Choices.size();++slot) { select(garmentButtons_[slot],fitting_.Selections()[slot]); }
        select(motionButtons_,fitting_.Motion());
        select(viewButtons_,view_);
        const bool ended=fitting_.Ended();
        Require(ui_.SetRuntimeText(pause_,fitting_.Motion() && !fitting_.Playing() ? (ended ? "다시 재생" : "계속 재생") : "일시정지"));
        const std::string state=std::string(MotionLabels[fitting_.Motion()])+
            (fitting_.Playing() ? " 재생 중" : ended ? " 완료" : fitting_.Motion() ? " 일시정지" : "");
        Require(ui_.SetRuntimeText(status_,state));
    }

    void Activate(UiId button) {
        const auto index=[&](const auto& buttons) {
            return std::ranges::find(buttons,button)-buttons.begin();
        };
        if (button==pause_) { fitting_.TogglePlayback(); }
        else if (const auto view=index(viewButtons_);view<4) { SetView(static_cast<unsigned>(view)); }
        else if (const auto gender=index(genderButtons_);gender<2) { fitting_.SelectBody(static_cast<unsigned>(gender)); }
        else if (const auto motion=index(motionButtons_);motion<4) { fitting_.SelectMotion(static_cast<unsigned>(motion)); }
        else {
            for (unsigned slot=0;slot<Choices.size();++slot) {
                const auto option=index(garmentButtons_[slot]);
                if (option>=static_cast<std::ptrdiff_t>(Choices[slot].size())) { continue; }
                fitting_.SelectGarment(slot,static_cast<unsigned>(option));
                break;
            }
        }
        Refresh();
    }

    Scene& scene_;
    UiCanvas& ui_;
    FittingScene fitting_;
    std::array<UiId,2> genderButtons_{};
    std::array<std::array<UiId,4>,4> garmentButtons_{};
    std::array<UiId,4> motionButtons_{};
    std::array<UiId,4> viewButtons_{};
    unsigned view_=0;
    UiId pause_{},status_{};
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
                (slot==1 && object.Model->Garment->Spec.Fit.Fabric!=GarmentFabric::BodyHugging) ||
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
    auto options=studio::Options();
    options.Width=WindowWidth;
    options.Height=WindowHeight;
    options.Title="Minvex | Wardrobe Fitting";
    options.AutoStudioLighting=false;
    Viewer viewer(options);
    FittingRoom room(viewer.GetScene(),viewer.GetUi(),sources,option=="--precise",!windowTest);
    studio::Lighting(viewer.GetScene());
    studio::Floor(viewer.GetScene(),-.028f,1.1f);
    Require(viewer.SetCamera(viewer.GetScene().MainCamera));
    if (windowTest) { room.Exercise(true); }
    ViewerRunOptions run;
    run.AdvanceAnimations=false;
    run.AdvanceCloth=false;
    run.FrameLimit=windowTest ? 4 : 0;
    run.OnFrame=[&](Viewer& active,const ViewerFrameInfo& frame) {
        room.Tick(frame.DeltaTimeSeconds);
        if (windowTest && frame.FrameNumber==3) {
            const auto caps=Require(active.GetQualityCapabilities());
#if defined(__APPLE__)
            constexpr auto expected=GraphicsBackend::Metal;
#else
            constexpr auto expected=GraphicsBackend::D3D11;
#endif
            if (caps.Backend!=expected) { throw std::runtime_error("The fitting example did not use its native backend."); }
            const auto debug=Require(active.GetRenderDebugInfo());
            if (debug.RenderedFrames<2 || std::ranges::none_of(debug.Passes,[](const auto& pass) {
                return pass.Name=="Scene" && pass.DrawCalls>0;
            })) { throw std::runtime_error("The fitting example did not render."); }
            const auto& scene=active.GetScene();
            if (scene.GetObject(scene.FindObjectByUserKey(WearerKey)).Animation.IKTargets().size()!=2 ||
                !scene.GetClothSurface(scene.FindObjectByUserKey(SlotKeys[1]))) {
                throw std::runtime_error("The seated render check requires both hand contacts and a published skirt.");
            }
        }
    };
    Require(viewer.Run(run));
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr,"%s\n",error.what());
    return 1;
}
