#include "WardrobeScene.h"

#include <minvex/Viewer.h>

#include <chrono>
#include <cstdio>
#include <numeric>
#include <ranges>

namespace {
using namespace wardrobe;
using Clock = std::chrono::steady_clock;

template<class T> T Require(lv::Result<T> result) {
    if (!result) { throw std::runtime_error(result.Error().Message); }
    return std::move(result).Value();
}

template<class Scene> void UsePreviewContacts(Scene& scene) {
    if constexpr (requires { scene.SetClothRenderMeshRefinement(false); }) {
        scene.SetClothRenderMeshRefinement(false);
    } else {
        throw std::runtime_error("This SDK does not expose cloth render mesh refinement.");
    }
}

lv::UiId Control(lv::UiCanvas& ui, lv::UiKind kind, float x, float y, float width, float height, std::string text) {
    lv::UiElement element;
    element.Kind = kind;
    element.Text = std::move(text);
    element.Layout = {x,y,width,height};
    element.BlocksInput = kind != lv::UiKind::Text;
    element.Typography.Size = kind == lv::UiKind::Button ? 14.f : 16.f;
    element.Typography.Weight = kind == lv::UiKind::Button ? 600 : 400;
    element.Typography.Padding = {10,3,10,3};
    element.Normal.Radius.fill(6);
    if (kind == lv::UiKind::Panel) { element.Normal.Fill.fill({.044f,.063f,.086f,.97f}); }
    if (kind == lv::UiKind::Button) {
        element.Normal.Fill.fill({.11f,.22f,.31f,1});
        element.Hover = element.Normal;
        element.Hover->Fill.fill({.16f,.34f,.43f,1});
        element.Focused = element.Normal;
        element.Focused->Border = {.46f,.83f,.83f,1};
        element.Focused->BorderWidth = 2;
    }
    return Require(ui.Add(element));
}

using Style=lv::GarmentStyle;
constexpr std::uint64_t BenchmarkWarmup=30, BenchmarkIntervals=120;
constexpr std::array Street{Style::WideLegJeans,Style::Hoodie,Style::Sneaker,Style::BaseballCap};
constexpr std::array SportLeft{Style::GymShorts,Style::CrewNeckTee,Style::Sneaker,Style::Headphones};
constexpr std::array SportRight{Style::GymShorts,Style::FittedTee,Style::Sneaker,Style::Headphones};
constexpr std::array DressLeft{Style::WideLegJeans,Style::DressShirt,Style::Sneaker,Style::Eyeglasses};
constexpr std::array DressRight{Style::PleatedSkirt,Style::FittedTee,Style::HighHeel,Style::Eyeglasses,Style::Handbag};
struct Look {
    const char* Name;
    std::array<std::span<const Style>,2> Garments;
    const char* Description;
};
constexpr std::array Looks{
    Look{"캐주얼",{Street,Street},"남성 · 후디 / 와이드진\n여성 · 후디 / 와이드진\n모자와 스니커즈"},
    Look{"스포츠",{SportLeft,SportRight},"남성 · 크루넥 / 운동 반바지\n여성 · 슬림핏 / 운동 반바지\n헤드폰과 스니커즈"},
    Look{"외출복",{DressLeft,DressRight},"남성 · 셔츠 / 와이드진 / 스니커즈\n여성 · 슬림핏 / 치마 / 하이힐\n안경과 여성 핸드백"}
};

class Showcase {
public:
    Showcase(lv::Viewer& viewer,const std::filesystem::path& sources,std::array<lv::ModelHandle,2> bodies)
        : viewer_(viewer),scene_(viewer.GetScene()),sources_(sources),
          rigs_{AddBody(scene_,std::move(bodies[0]),lv::HumanPreset::Male,-.79f),
                AddBody(scene_,std::move(bodies[1]),lv::HumanPreset::Female,.79f)} {
        scene_.SetName(rigs_[0].Body,"Male | Left");
        scene_.SetName(rigs_[1].Body,"Female | Right");
        scene_.Sun={{-.47f,-.70f,-.54f},{1,.95f,.88f},1.22f,.55f};
        auto& ui=viewer_.GetUi();
        Control(ui,lv::UiKind::Panel,16,16,300,592,"");
        Control(ui,lv::UiKind::Text,26,23,280,32,"Minvex 착장 데모");
        Control(ui,lv::UiKind::Text,26,56,280,28,"왼쪽 남성  ·  오른쪽 여성");
        const auto band=[&](auto& buttons,const auto& labels,float y) {
            for (std::size_t i=0;i<buttons.size();++i) {
                buttons[i]=Control(ui,lv::UiKind::Button,26+94.f*i,y,88,35,labels[i]);
            }
        };
        band(lookButtons_,std::array{Looks[0].Name,Looks[1].Name,Looks[2].Name},96);
        band(motionButtons_,std::array{"걷기","달리기","앉기"},224);
        band(cameraButtons_,std::array{"정면","사선","옆면"},315);
        description_=Control(ui,lv::UiKind::Text,26,139,280,78,"");
        play_=Control(ui,lv::UiKind::Button,26,269,134,36,"일시정지");
        step_=Control(ui,lv::UiKind::Button,169,269,133,36,"한 프레임");
        automatic_=Control(ui,lv::UiKind::Button,26,362,134,36,"착장 순환 켜짐");
        contact_=Control(ui,lv::UiKind::Button,169,362,133,36,"관통 확인");
        status_=Control(ui,lv::UiKind::Text,26,411,280,34,"");
        report_=Control(ui,lv::UiKind::Text,26,448,280,130,"");
        ChangeLook(1);
        Require(viewer_.SetCamera(ThreeQuarterCamera(true)));
        DrawContact(false);
    }

    void Frame(const lv::ViewerFrameInfo& frame) {
        for (const auto id:Require(viewer_.GetUi().PollActivations())) { Activate(id); }
        if (playing_) {
            pending_=std::min(2*FrameSeconds,pending_+std::max(0.0,frame.DeltaTimeSeconds));
            if (pending_>=FrameSeconds) {
                const auto elapsed=pending_;
                pending_=0;
                if (time_>=Duration(motion_)) {
                    if (autoLooks_) { ChangeLook((look_+1)%Looks.size()); }
                    else { time_=0; }
                }
                Advance(elapsed);
            }
            if (frame.FrameNumber%8==0) { UpdateLabels(); }
        }
    }

    void Exercise(const std::filesystem::path& snapshot) {
        std::array<bool,static_cast<std::size_t>(Style::Custom)> visited{};
        for (std::size_t i=0;i<Looks.size();++i) {
            if (i!=look_) { ChangeLook(i); }
            const auto shoulder=[&](const BodyRig& rig) {
                const auto& body=*scene_.GetObject(rig.Body).Model;
                return scene_.EvaluatePose(rig.Body).Global[lv::FindSkeletonJoint(body.Skeleton,"UpperArm.L")].Elements;
            };
            const std::array reference{shoulder(rigs_[0]),shoulder(rigs_[1])};
            for (int frame=0;frame<38;++frame) { Advance(); }
            for (std::size_t side=0;side<rigs_.size();++side) {
                const auto& clips=scene_.GetObject(rigs_[side].Body).Model->Animations;
                if ((!clips.empty() && reference[side]==shoulder(rigs_[side])) ||
                    worn_[side].size()!=Looks[i].Garments[side].size()) {
                    throw std::runtime_error("A showcase outfit or body animation did not update.");
                }
                for (std::size_t j=0;j<worn_[side].size();++j) {
                    const auto id=worn_[side][j];
                    const auto& object=scene_.GetObject(id);
                    const auto& garment=*object.Model->Garment;
                    const auto style=Looks[i].Garments[side][j];
                    visited[static_cast<std::size_t>(style)]=true;
                    if (object.Parent!=rigs_[side].Body || !garment.Spec.Source || garment.Spec.Style!=style ||
                        (lv::IsFabricGarment(style) && !scene_.GetClothSurface(id))) {
                        throw std::runtime_error("A showcase garment lost its source or fit binding.");
                    }
                }
            }
            std::printf("Look %zu: %zu male / %zu female garments\n",i+1,worn_[0].size(),worn_[1].size());
            for (const auto motion : {Motion::Run, Motion::Sit}) {
                motion_=motion;
                ChangeLook(i);
                std::array<std::map<Style,lv::GarmentPenetration>,2> depths;
                std::array<std::size_t,2> crossings{},shoeCrossings{};
                for (int sample=1;sample<=8;++sample) {
                    const auto sampleTime=Duration(motion)*sample/9;
                    while (time_<sampleTime) { Advance(); }
                    for (std::size_t side=0;side<worn_.size();++side) {
                        const auto body=rigs_[side].Body;
                        const auto& model=*scene_.GetObject(body).Model;
                        const auto clip=scene_.GetAnimation(body).Clip();
                        const auto bottom=Looks[i].Garments[side].front();
                        if (motion==Motion::Sit && sample==8 && model.Human && clip &&
                            model.Animations[*clip].Name=="Stand To Sit" &&
                            (bottom==Style::WideLegJeans || bottom==Style::GymShorts)) {
                            const LapContact surface(scene_,body,scene_.EvaluatePose(body));
                            for (bool left:{true,false}) {
                                const auto hand=lv::FindSkeletonJoint(model.Skeleton,left?"Palm.L":"Palm.R");
                                const auto hip=lv::FindSkeletonJoint(model.Skeleton,left?"Hip.L":"Hip.R");
                                bool fabric=false;
                                const auto error=surface.Lift(hand,hip,0,0,&fabric);
                                if (!error || std::abs(*error)>.004f || fabric!=(bottom==Style::WideLegJeans)) {
                                    throw std::runtime_error("The settled hand missed its exposed or covered knee.");
                                }
                                std::printf("Resting hand %zu %s on %s: %.2f mm gap\n",side,left?"left":"right",
                                            fabric?"fabric":"skin",(fabric?1.5f:.3f)-1000*(*error));
                            }
                        }
                        const auto layers=scene_.InspectGarmentLayerContact(worn_[side][0],worn_[side][1]);
                        crossings[side]=std::max(crossings[side],layers.CrossingCount);
                        if (Looks[i].Garments[side][0]==Style::WideLegJeans) {
                            const auto cuff=scene_.InspectGarmentLayerContact(worn_[side][0],worn_[side][2]);
                            shoeCrossings[side]=std::max(shoeCrossings[side],cuff.CrossingCount);
                        }
                        for (const auto id:worn_[side]) {
                            const auto style=scene_.GetObject(id).Model->Garment->Spec.Style;
                            if (!lv::IsFabricGarment(style)) { continue; }
                            auto& depth=depths[side][style];
                            const auto report=scene_.InspectGarmentContact(id);
                            const auto peak=std::ranges::max_element(report.Penetrations,{},&lv::GarmentPenetration::Depth);
                            if (peak!=report.Penetrations.end() && peak->Depth>depth.Depth) {
                                depth=*peak;
                                const auto transform=scene_.GetWorldTransform(rigs_[side].Body).InverseAffine();
                                depth.Position=transform.TransformPoint(depth.Position);
                            }
                        }
                    }
                }
                for (std::size_t side=0;side<depths.size();++side) {
                    std::printf("%s %s waist: %zu peak triangle intersections\n",motion==Motion::Run ? "run" : "sit",
                                side==0 ? "male" : "female",crossings[side]);
                    if (Looks[i].Garments[side][0]==Style::WideLegJeans) {
                        std::printf("%s %s cuffs: %zu peak shoe intersections\n",motion==Motion::Run ? "run" : "sit",
                                    side==0 ? "male" : "female",shoeCrossings[side]);
                    }
                    for (const auto [style,depth]:depths[side]) {
                        std::printf("%s %s %s: %.2f mm (%.3f %.3f %.3f, triangle %u)\n",
                                    motion==Motion::Run ? "run" : "sit",side==0 ? "male" : "female",lv::GarmentName(style),
                                    depth.Depth*1000,depth.Position.X,depth.Position.Y,depth.Position.Z,depth.Triangle);
                    }
                }
            }
            motion_=Motion::Walk;
        }
        if (std::ranges::find(visited,false)!=visited.end()) { throw std::runtime_error("A supplied garment is missing from the showcase."); }
        DrawContact(true);
        DrawContact(false);
        ChangeLook(0);
        time_=Duration(motion_);
        Frame({0,FrameSeconds,Width,Height});
        if (look_!=1 || time_<=0) { throw std::runtime_error("The showcase did not advance automatically to the next outfit."); }
        ChangeLook(0);
        if (!snapshot.empty()) { Require(viewer_.SaveScene(snapshot)); }
    }

private:
    void ChangeLook(std::size_t index) {
        std::array<std::vector<lv::ModelHandle>,2> models;
        for (std::size_t side=0;side<rigs_.size();++side) {
            const auto& body=scene_.GetObject(rigs_[side].Body).Model;
            for (const auto style:Looks[index].Garments[side]) {
                auto& fitted=fittedModels_[side][static_cast<std::size_t>(style)];
                if (!fitted || fitted->Garment->Body!=body) {
                    lv::GarmentSpec spec;
                    spec.Style=style;
                    spec.ReferenceBody=side==0 ? lv::HumanPreset::Male : lv::HumanPreset::Female;
                    spec.Source=assets_.LoadModel(sources_/lv::GarmentSourceFilename(style));
                    fitted=lv::MakeGarmentModel(body,spec);
                }
                models[side].push_back(fitted);
            }
        }
        for (std::size_t side=0;side<rigs_.size();++side) {
            const auto& rig=rigs_[side];
            for (const auto id:worn_[side]) { scene_.RemoveObject(id); }
            worn_[side].clear();
            ApplyMotion(scene_,rig,motion_,0,index==2 && side==1);
            for (const auto& model:models[side]) {
                const auto id=scene_.AddModel(model,{},rig.Body);
                worn_[side].push_back(id);
                if (model->Garment->UsesCloth) {
                    lv::ClothEnvironment environment;
                    environment.GroundHeight=0.f;
                    environment.CollideWithInnerGarments=lv::GetGarmentRegion(model->Garment->Spec.Style)==lv::GarmentRegion::UpperBody;
                    environment.ShareLayerCorrection=true;
                    scene_.SetClothEnvironment(id,environment);
                }
            }
        }
        look_=index;
        time_=pending_=0;
        const int settleFrames=scene_.GetClothRenderMeshRefinement() ? 12 : 2;
        for (int frame=0;frame<settleFrames;++frame) { scene_.UpdateCloth(FrameSeconds); }
        auto& ui=viewer_.GetUi();
        Require(ui.SetRuntimeText(description_,Looks[index].Description));
        DrawContact(false);
        UpdateLabels();
    }

    void Advance(double elapsed=FrameSeconds) {
        time_=std::min(time_+elapsed,Duration(motion_));
        for (std::size_t side=0;side<rigs_.size();++side) {
            ApplyMotion(scene_,rigs_[side],motion_,time_,look_==2 && side==1);
        }
        scene_.UpdateCloth(elapsed);
    }

    void Activate(lv::UiId id) {
        if (const auto found=std::ranges::find(lookButtons_,id); found!=lookButtons_.end()) {
            autoLooks_=false;
            ChangeLook(found-lookButtons_.begin());
        } else if (const auto camera=std::ranges::find(cameraButtons_,id); camera!=cameraButtons_.end()) {
            const auto index=camera-cameraButtons_.begin();
            Require(viewer_.SetCamera(index==1 ? ThreeQuarterCamera(true) : Camera(index==2,true)));
        } else if (const auto motion=std::ranges::find(motionButtons_,id); motion!=motionButtons_.end()) {
            constexpr std::array motions{Motion::Walk,Motion::Run,Motion::Sit};
            motion_=motions[motion-motionButtons_.begin()];
            time_=pending_=0;
            playing_=true;
            DrawContact(false);
        } else if (id==play_) {
            playing_=!playing_;
            if (playing_) { DrawContact(false); }
        } else if (id==step_) {
            playing_=false;
            if (time_>=Duration(motion_)) { time_=0; }
            DrawContact(false);
            Advance();
        } else if (id==automatic_) {
            autoLooks_=!autoLooks_;
        } else if (id==contact_) {
            playing_=false;
            DrawContact(!showContact_);
        }
        UpdateLabels();
    }

    void UpdateLabels() {
        auto& ui=viewer_.GetUi();
        const char* motion=motion_==Motion::Walk ? "걷기" : motion_==Motion::Run ? "달리기" : "앉기";
        char line[100];
        std::snprintf(line,sizeof(line),"%s  ·  %s  %.2f s",Looks[look_].Name,motion,time_);
        Require(ui.SetRuntimeText(status_,line));
        Require(ui.SetRuntimeText(play_,playing_ ? "일시정지" : "재생"));
        Require(ui.SetRuntimeText(automatic_,autoLooks_ ? "착장 순환 켜짐" : "착장 순환 꺼짐"));
        Require(ui.SetRuntimeText(contact_,showContact_ ? "표시 지우기" : "관통 확인"));
    }

    void DrawContact(bool show) {
        showContact_=show;
        lv::DebugDraw lines;
        for (const auto& rig:rigs_) {
            const auto p=rig.Station.Position;
            const lv::DebugColor edge{.25f,.41f,.49f,1};
            lines.DrawLine({p.X-.28f,.002f,p.Z},{p.X+.28f,.002f,p.Z},edge);
            lines.DrawLine({p.X,.002f,p.Z-.20f},{p.X,.002f,p.Z+.20f},edge);
        }
        std::string report;
        if (show) {
            for (std::size_t side=0;side<rigs_.size();++side) {
                std::array<float,2> depth{};
                for (const auto id:worn_[side]) {
                    const auto& object=scene_.GetObject(id);
                    const auto style=object.Model->Garment->Spec.Style;
                    if (!lv::IsFabricGarment(style)) { continue; }
                    const auto contact=scene_.InspectGarmentContact(id);
                    const auto upper=lv::GetGarmentRegion(style)==lv::GarmentRegion::UpperBody;
                    depth[upper ? 0 : 1]=contact.MaxDepth*1000;
                    for (const auto& p:contact.Penetrations | std::views::take(180)) {
                        lines.DrawLine(p.Position,p.BodySurface,{1,.22f,.25f,1});
                    }
                }
                char row[90];
                std::snprintf(row,sizeof(row),"%s  상의 %.1f / 하의 %.1f mm\n",side==0 ? "남성" : "여성",depth[0],depth[1]);
                report+=row;
            }
        }
        lv::DebugOptions options;
        options.DepthTest=!show;
        Require(viewer_.SetDebugOptions(options));
        Require(viewer_.SetDebugDraw(lines));
        Require(viewer_.GetUi().SetRuntimeText(report_,report));
    }

    lv::Viewer& viewer_;
    lv::Scene& scene_;
    std::filesystem::path sources_;
    lv::AssetRegistry assets_;
    std::array<std::array<lv::ModelHandle,static_cast<std::size_t>(Style::Custom)>,2> fittedModels_;
    std::array<BodyRig,2> rigs_;
    std::array<std::vector<lv::ObjectId>,2> worn_;
    std::array<lv::UiId,3> lookButtons_{},motionButtons_{},cameraButtons_{};
    lv::UiId description_{},status_{},report_{},play_{},step_{},automatic_{},contact_{};
    Motion motion_=Motion::Walk;
    std::size_t look_=0;
    double time_=0,pending_=0;
    bool playing_=true,autoLooks_=true,showContact_=false;
};

class Demo {
public:
    Demo(lv::Viewer& viewer,Motion motion,const std::filesystem::path& sources,std::array<lv::ModelHandle,2> bodies,const Look& look)
        : viewer_(viewer),scene_(viewer.GetScene()),outfit_(scene_,sources,std::move(bodies),
          {look.Garments[0][0],look.Garments[0][1]},{look.Garments[1][0],look.Garments[1][1]}),motion_(motion) {
        auto& ui = viewer_.GetUi();
        Control(ui,lv::UiKind::Panel,16,16,306,570,"");
        Control(ui,lv::UiKind::Text,26,22,284,34,look.Garments[0][1]==Style::Hoodie ? "Hoodie M + wide-leg jeans M" : look.Name);
        Control(ui,lv::UiKind::Text,26,58,284,27,"Left / right body");
        const auto add = [&](Action action, float x, float y, float width, const char* label) {
            buttons_[static_cast<std::size_t>(action)] = Control(ui,lv::UiKind::Button,x,y,width,34,label);
        };
        add(Action::Run,26,97,87,"Run");
        add(Action::Sit,120,97,87,"Sit");
        add(Action::Pause,214,97,98,"Play");
        add(Action::Step,26,136,139,"Step 1/60 s");
        add(Action::Reset,173,136,139,"Reset");
        add(Action::Pattern,26,190,87,"Pattern");
        add(Action::Pose,120,190,87,"Pose");
        add(Action::Cloth,214,190,98,"Cloth");
        add(Action::Front,26,229,87,"Front");
        add(Action::ThreeQuarter,120,229,87,"3/4 view");
        add(Action::Side,214,229,98,"Side");
        add(Action::Contact,26,285,139,"Inspect contact");
        add(Action::Pins,173,285,139,"Show pins");
        add(Action::Weights,26,324,286,"Show pose weights");
        add(Action::Layers,26,363,286,"Layer collision: two-way");
        status_ = Control(ui,lv::UiKind::Text,26,406,286,38,"");
        report_ = Control(ui,lv::UiKind::Text,26,446,286,129,"");
        Require(viewer_.SetCamera(ThreeQuarterCamera(true)));
        Reset();
    }

    void OnFrame(const lv::ViewerFrameInfo& frame, bool benchmark) {
        for (const auto id : Require(viewer_.GetUi().PollActivations())) {
            const auto button = std::ranges::find(buttons_,id);
            if (button != buttons_.end()) { Activate(static_cast<Action>(button-buttons_.begin())); }
        }
        if (benchmark && frame.FrameNumber == 0) {
            const auto expected=motion_==Motion::Run ? "Slow Run" : "Stand To Sit";
            for (const auto& avatar:outfit_.Avatars()) {
                const auto& player=scene_.GetAnimation(avatar.Body);
                if (!player.Clip() || player.Model()->Animations.at(*player.Clip()).Name!=expected ||
                    player.Model()->Animations.at(*player.Clip()).Duration<=0) {
                    throw std::runtime_error(std::string("Benchmark needs the requested clip on both bodies: ")+expected+
                                             ". Check MINVEX_HUMAN_ANIMATION_DIR.");
                }
            }
            playing_=true;
        }
        // DeltaTimeSeconds covers the preceding callback and presentation.
        // Pair it with the work that actually ran during that interval.
        if (benchmark && frame.FrameNumber > BenchmarkWarmup) {
            if (frame.FramebufferWidth != Width || frame.FramebufferHeight != Height) {
                throw std::runtime_error("Benchmark requires a 1280x720 framebuffer.");
            }
            cadence_.push_back(frame.DeltaTimeSeconds*1000);
            clothSamples_.push_back(lastClothMs_);
            poseTime_ += lastPoseMs_;
            clothTime_ += lastClothMs_;
            bodyTime_ += timing_.BodyCollisionMs;
            layerTime_ += timing_.LayerCollisionMs;
        }
        if (playing_) {
            if (!benchmark) { pending_=std::min(2*FrameSeconds,pending_+std::max(0.0,frame.DeltaTimeSeconds)); }
            else { pending_=FrameSeconds; }
            if (pending_>=FrameSeconds) {
                const auto elapsed=pending_;
                pending_=0;
                Step(elapsed);
                playing_ = time_ < Duration(motion_);
            }
            if (!benchmark && (time_ >= nextHud_ || !playing_)) { Refresh(); }
        }
    }

    void Benchmark() {
        std::ranges::sort(cadence_);
        std::ranges::sort(clothSamples_);
        const auto count = cadence_.size();
        if (count != BenchmarkIntervals) { throw std::runtime_error("Incomplete benchmark window."); }
        const auto mean = std::accumulate(cadence_.begin(),cadence_.end(),0.0)/count;
        const auto telemetry = Require(viewer_.GetTelemetry());
        std::printf("Low %dx%d | %zu frames | %.2f FPS | p95 %.2f ms\n"
                    "Mean CPU pose %.2f ms | cloth %.2f ms (body mesh %.2f ms, layers %.2f ms) | scene submission %.2f ms\n",
                    Width,Height,count,1000/mean,cadence_[(95*count+99)/100-1],poseTime_/count,clothTime_/count,
                    bodyTime_/count,layerTime_/count,telemetry.Frames.AverageCpuMs.Value.value_or(0));
        std::printf("Cloth p95 %.2f ms | %zu of %zu frame intervals over 1/30 s\n",
                    clothSamples_[(95*count+99)/100-1],
                    static_cast<std::size_t>(std::ranges::count_if(cadence_,[](double ms){return ms>1000./30;})),count);
    }

    void InspectMotion() {
        std::array<std::array<float,2>,2> deepest{};
        std::array<std::size_t,2> crossings{};
        const auto finalFrame=static_cast<int>(std::lround(Duration(motion_)/FrameSeconds));
        constexpr int samples=12, comparisonFrame=64;
        const int comparisonSample=static_cast<int>(std::lround(double(samples*comparisonFrame)/finalFrame));
        int frame=0;
        for (int sample=1;sample<=samples;++sample) {
            const int target=sample==comparisonSample ? comparisonFrame : sample*finalFrame/samples;
            while (frame<target) { Step(); ++frame; }
            for (std::size_t i = 0; i < deepest.size(); ++i) {
                const auto& [jeans,hoodie] = outfit_.Avatars()[i].Garments;
                const auto upperReport = scene_.InspectGarmentContact(hoodie);
                const auto lowerReport = scene_.InspectGarmentContact(jeans);
                const float upper = 1000*upperReport.MaxDepth, lower = 1000*lowerReport.MaxDepth;
                const auto pairs = scene_.InspectGarmentLayerContact(jeans,hoodie).CrossingCount;
                deepest[i][0] = std::max(deepest[i][0],upper);
                deepest[i][1] = std::max(deepest[i][1],lower);
                crossings[i] += pairs;
                std::printf("Frame %d %s | hoodie %.2f / jeans %.2f mm | %zu pairs\n",
                            frame,i == 0 ? "male" : "female",upper,lower,pairs);
            }
        }
        for (std::size_t i = 0; i < deepest.size(); ++i) {
            std::printf("Peak %s | hoodie %.2f / jeans %.2f mm | %zu pairs across 12 poses\n",
                        i == 0 ? "male" : "female",deepest[i][0],deepest[i][1],crossings[i]);
        }
    }

    void Exercise() {
        for (const auto& avatar : outfit_.Avatars()) {
            for (const auto id : avatar.Garments) {
                const auto surface = scene_.GetClothSurface(id);
                if (!surface || !surface->Revision || scene_.GetObject(id).Model->Garment->Spec.Fit.Size != 0) {
                    throw std::runtime_error("The default M outfit did not publish a cloth surface.");
                }
            }
        }
        const auto camera = scene_.MainCamera.ViewProjection(1).Elements;
        Activate(Action::Pattern);
        if (scene_.HasCloth()) { throw std::runtime_error("Pattern view retained cloth."); }
        Activate(Action::Pose);
        Activate(Action::Weights);
        if (scene_.HasCloth() || scene_.MainCamera.ViewProjection(1).Elements != camera) {
            throw std::runtime_error("Pose view changed the camera or kept cloth.");
        }
        Activate(Action::Cloth);
        for (const auto motion : {Motion::Run,Motion::Sit}) {
            for (const bool shared : {false,true}) {
                sharedLayers_ = shared;
                motion_ = motion;
                Reset();
                std::array<std::size_t,2> counts{};
                for (int sample = 0; sample < 12; ++sample) {
                    const int frames = motion == Motion::Run ? 14 : 16;
                    for (int i = 0; i < frames; ++i) { Step(); }
                    for (std::size_t i = 0; i < counts.size(); ++i) {
                        const auto& [jeans,hoodie] = outfit_.Avatars()[i].Garments;
                        counts[i] += scene_.InspectGarmentLayerContact(jeans,hoodie).CrossingCount;
                    }
                }
                std::printf("%s %s | 12 poses | male %zu / female %zu crossing pairs\n",
                    motion == Motion::Run ? "Run" : "Sit",shared ? "two-way" : "one-way",counts[0],counts[1]);
            }
            Activate(motion == Motion::Run ? Action::Run : Action::Sit);
            for (int i = 0; i < 63; ++i) { Step(); }
            Activate(Action::Step);
            Activate(Action::Contact);
            if (playing_ || std::abs(time_-64*FrameSeconds) > 1e-8) {
                throw std::runtime_error("Single frame or contact pause failed.");
            }
            for (const auto& avatar : outfit_.Avatars()) {
                const auto& [jeans,hoodie] = avatar.Garments;
                const auto contacts = scene_.InspectGarmentLayerContact(jeans,hoodie);
                const auto hoodieBody = scene_.InspectGarmentContact(hoodie);
                const auto jeansBody = scene_.InspectGarmentContact(jeans);
                const auto cloth = scene_.GetClothMotion(hoodie);
                const auto& clips=scene_.GetObject(avatar.Body).Model->Animations;
                if (!cloth || (!clips.empty() && cloth->PeakPublishedDisplacement <= 0) ||
                    hoodieBody.SampleCount == 0 || jeansBody.SampleCount == 0 ||
                    contacts.CrossingCount != scene_.InspectGarmentLayerContact(hoodie,jeans).CrossingCount) {
                    throw std::runtime_error("Motion or contact diagnostics failed.");
                }
                std::printf("%s body depth hoodie %.1f / jeans %.1f mm | garment pairs %zu\n",
                    motion == Motion::Run ? "Run" : "Sit",hoodieBody.MaxDepth*1000,jeansBody.MaxDepth*1000,contacts.CrossingCount);
            }
        }
        Activate(Action::Side);
    }

private:
    enum class Action { Run, Sit, Pause, Step, Reset, Pattern, Pose, Cloth, Front, ThreeQuarter, Side, Contact, Pins, Weights, Layers, Count };

    void Reset() {
        time_ = pending_ = 0;
        playing_ = contact_ = false;
        outfit_.Reset(motion_,view_,sharedLayers_);
        Refresh();
    }

    void Step(double elapsed=FrameSeconds) {
        if (view_ != View::Pattern) {
            time_ = std::min(time_+elapsed,Duration(motion_));
            const auto start = Clock::now();
            outfit_.Pose(motion_,time_);
            const auto posed = Clock::now();
            if (view_ == View::Cloth) { scene_.UpdateCloth(elapsed,timing_); }
            const auto end = Clock::now();
            lastPoseMs_ = std::chrono::duration<double,std::milli>(posed-start).count();
            lastClothMs_ = std::chrono::duration<double,std::milli>(end-posed).count();
        }
    }

    void Activate(Action action) {
        switch (action) {
        case Action::Run: case Action::Sit:
            motion_ = action == Action::Run ? Motion::Run : Motion::Sit;
            if (view_ == View::Pattern) { view_ = View::Pose; }
            Reset();
            playing_ = true;
            break;
        case Action::Pause:
            if (view_ == View::Pattern) { return; }
            if (time_ >= Duration(motion_)) { Reset(); }
            playing_ = !playing_;
            if (playing_) { contact_ = false; }
            pending_ = 0;
            break;
        case Action::Step: playing_ = false; pending_ = 0; Step(); break;
        case Action::Reset: Reset(); break;
        case Action::Pattern: case Action::Pose: case Action::Cloth:
            SetView(action == Action::Pattern ? View::Pattern : action == Action::Pose ? View::Pose : View::Cloth);
            break;
        case Action::Front: case Action::Side:
            Require(viewer_.SetCamera(Camera(action == Action::Side,true)));
            break;
        case Action::ThreeQuarter: Require(viewer_.SetCamera(ThreeQuarterCamera(true))); break;
        case Action::Contact: playing_ = false; pending_ = 0; contact_ = !contact_; break;
        case Action::Pins: pins_ = !pins_; break;
        case Action::Weights:
            if (view_ == View::Cloth) { SetView(View::Pose); }
            weights_ = !weights_;
            break;
        case Action::Layers:
            sharedLayers_ = !sharedLayers_;
            if (view_ == View::Cloth) { SeekCloth(time_); }
            break;
        case Action::Count: break;
        }
        Refresh();
    }

    void SetView(View view) {
        if (view == view_) { return; }
        const auto seconds = time_;
        view_ = view;
        if (view_ == View::Cloth) {
            weights_ = false;
            SeekCloth(seconds);
            return;
        }
        Reset();
        if (view_ == View::Pattern) { time_ = seconds; return; }
        time_ = seconds;
        outfit_.Pose(motion_,time_);
    }

    void SeekCloth(double seconds) {
        Reset();
        const auto frames = static_cast<int>(std::lround(seconds/FrameSeconds));
        for (int i = 0; i < frames; ++i) { Step(); }
    }

    void DrawPins(lv::DebugDraw& lines) const {
        for (const auto& avatar : outfit_.Avatars()) {
            const auto pose = scene_.EvaluatePose(avatar.Body);
            const auto& skin = scene_.GetObject(avatar.Body).Model->Skins.front();
            for (const auto id : avatar.Garments) {
                const auto& model = *scene_.GetObject(id).Model;
                const auto cloth = scene_.GetClothSurface(id);
                const auto proxy = model.Garment->SimulationMesh;
                const bool worldSurface = cloth && !proxy;
                const auto& vertices = worldSurface ? cloth->Vertices : proxy ? proxy->Geometry.Vertices :
                    model.Meshes.front().Primitives.front().Geometry.Vertices;
                const auto world = scene_.GetWorldTransform(id);
                for (const auto index : model.Garment->Pins) {
                    const auto& vertex = vertices[index];
                    const lv::Vec3 source{vertex.Position[0],vertex.Position[1],vertex.Position[2]};
                    auto p = source;
                    if (!worldSurface) {
                        lv::Vec3 skinned{};
                        for (std::size_t i = 0; i < vertex.Weights.size(); ++i) {
                            const auto joint = vertex.Joints[i];
                            const auto point = (pose.Global[skin.Joints[joint]]*skin.InverseBindMatrices[joint]).TransformPoint(source);
                            skinned.X += point.X*vertex.Weights[i];
                            skinned.Y += point.Y*vertex.Weights[i];
                            skinned.Z += point.Z*vertex.Weights[i];
                        }
                        p = world.TransformPoint(skinned);
                    }
                    lines.DrawLine({p.X-.004f,p.Y,p.Z},{p.X+.004f,p.Y,p.Z},{.12f,1,.75f,1});
                    lines.DrawLine({p.X,p.Y-.004f,p.Z},{p.X,p.Y+.004f,p.Z},{.12f,1,.75f,1});
                }
            }
        }
    }

    void Refresh() {
        auto& ui = viewer_.GetUi();
        const char* view = view_ == View::Pattern ? "Reference pattern" : view_ == View::Pose ? "Skinning" : "Cloth";
        char status[100];
        std::snprintf(status,sizeof(status),"%s  /  %s  /  %.2f s",view,motion_ == Motion::Run ? "Run" : "Sit",time_);
        Require(ui.SetRuntimeText(status_,status));
        Require(ui.SetRuntimeText(buttons_[static_cast<std::size_t>(Action::Pause)],playing_ ? "Pause" : "Play"));
        Require(ui.SetRuntimeText(buttons_[static_cast<std::size_t>(Action::Pins)],pins_ ? "Hide pins" : "Show pins"));
        Require(ui.SetRuntimeText(buttons_[static_cast<std::size_t>(Action::Weights)],weights_ ? "Hide pose weights" : "Show pose weights"));
        Require(ui.SetRuntimeText(buttons_[static_cast<std::size_t>(Action::Layers)],
                                  sharedLayers_ ? "Layer collision: two-way" : "Layer collision: one-way"));
        std::string report;
        lv::DebugDraw lines;
        if (pins_) { DrawPins(lines); }
        if (contact_) {
            report = "Body depth in mm (red)\nGarment triangle pairs (amber)\n";
            for (const auto& avatar : outfit_.Avatars()) {
                const auto& [jeans,hoodie] = avatar.Garments;
                const auto layers = scene_.InspectGarmentLayerContact(jeans,hoodie);
                for (const auto& crossing : layers.Crossings) { lines.DrawLine(crossing.Start,crossing.End,{1,.67f,.15f,1}); }
                const auto body = [&](lv::ObjectId id) {
                    const auto contact = scene_.InspectGarmentContact(id);
                    const auto count = std::min<std::size_t>(contact.Penetrations.size(),256);
                    for (std::size_t i = 0; i < count; ++i) {
                        const auto& point = contact.Penetrations[i];
                        lines.DrawLine(point.Position,point.BodySurface,{1,.22f,.25f,1});
                    }
                    return contact.MaxDepth*1000;
                };
                const auto hoodieDepth = body(hoodie), jeansDepth = body(jeans);
                char row[128];
                std::snprintf(row,sizeof(row),"%s  %.1f / %.1f  |  %zu\n",avatar.Body == outfit_.Avatars()[0].Body ? "Male" : "Female",
                    hoodieDepth,jeansDepth,layers.CrossingCount);
                report += row;
            }
        } else if (view_ == View::Cloth) {
            report = "Last cloth update (mm)\nTop / bottom vertex travel\n";
            for (const auto& avatar : outfit_.Avatars()) {
                char row[90];
                const auto travel = [&](lv::ObjectId id) { return 1000*scene_.GetClothMotion(id)->PeakPublishedDisplacement; };
                std::snprintf(row,sizeof(row),"%s  %.1f / %.1f\n",avatar.Body == outfit_.Avatars()[0].Body ? "Male" : "Female",
                    travel(avatar.Garments[1]),travel(avatar.Garments[0]));
                report += row;
            }
        }
        Require(ui.SetRuntimeText(report_,report));
        lv::DebugOptions debug;
        debug.DepthTest = false;
        debug.View = weights_ ? lv::DebugView::BoneWeight : lv::DebugView::Lit;
        Require(viewer_.SetDebugOptions(debug));
        Require(viewer_.SetDebugDraw(lines));
        nextHud_ = time_+.25;
    }

    lv::Viewer& viewer_;
    lv::Scene& scene_;
    Wardrobe outfit_;
    std::array<lv::UiId,static_cast<std::size_t>(Action::Count)> buttons_{};
    lv::UiId status_{}, report_{};
    View view_ = View::Cloth;
    Motion motion_ = Motion::Run;
    bool playing_ = false, contact_ = false, pins_ = false, weights_ = false, sharedLayers_ = true;
    double time_ = 0, pending_ = 0, nextHud_ = 0;
    double poseTime_ = 0, clothTime_ = 0, lastPoseMs_ = 0, lastClothMs_ = 0;
    double bodyTime_ = 0, layerTime_ = 0;
    lv::ClothUpdateTiming timing_;
    std::vector<double> cadence_,clothSamples_;
};
} // namespace

int main(int argc, char** argv) {
    try {
        std::array<lv::ModelHandle,2> bodies;
        if (argc>=4 && std::string_view(argv[argc-3])=="--bodies") {
            lv::AssetRegistry registry;
            bodies={registry.LoadModel(argv[argc-2]),registry.LoadModel(argv[argc-1])};
            argc-=3;
        }
        const auto mode=argc>1 ? std::string_view(argv[argc-1]) : std::string_view{};
        const bool preview=mode=="--preview",precise=mode=="--precise";
        if (preview || precise) { --argc; }
        const std::string_view command = argc > 1 ? argv[1] : "";
        const bool exercise = command == "--exercise", benchmark = command == "--benchmark";
        const bool inspect = command == "--inspect-motion";
        const bool showcaseTest=command=="--showcase-test";
        const bool showcase=command=="--showcase" || showcaseTest;
        const std::string_view motion = argc > 2 ? argv[2] : "run";
        const std::string_view outfit=benchmark && argc==4 ? argv[3] : "street";
        const auto look=outfit=="street" ? 0u : outfit=="sport" ? 1u : outfit=="dress" ? 2u : 3u;
        if (!(argc == 1 || (argc == 2 && (command=="--showcase" || (exercise && !bodies[0]))) ||
              (showcaseTest && argc<=3) || (((benchmark && argc<=4 && look<Looks.size()) || (inspect && argc<=3)) &&
                                           (motion == "run" || motion == "sit")))) {
            std::fprintf(stderr,"Usage: minvex_wardrobe [--showcase | --showcase-test [snapshot] | --exercise | --benchmark [run | sit] [street | sport | dress] | --inspect-motion [run | sit]] [--preview | --precise] [--bodies left.glb right.glb]\n");
            return 2;
        }
        lv::ViewerOptions options;
        options.Title = showcase ? "Minvex | Outfit Motion Showcase" : "Minvex | Wardrobe fitting";
        options.Width = wardrobe::Width;
        options.Height = wardrobe::Height;
        options.HighDpi = false;
        options.AutoFrame = false;
        options.ClearColor = wardrobe::Backdrop;
        if (benchmark || exercise) {
            options.Quality = lv::MakeQualityProfile(lv::QualityPreset::Low);
        } else {
            options.Quality.Overrides.Pbr=true;
            options.Quality.Overrides.Shadow=lv::ShadowMode::Off;
            options.Quality.AllowFallback=true;
        }
        options.Quality.Overrides.TargetFps = 60;
        lv::Viewer viewer(options);
        if (preview || (!precise && (argc==1 || command=="--showcase"))) { UsePreviewContacts(viewer.GetScene()); }
        const auto sources=exercise ? std::filesystem::path{} : SourceDirectory(argv[0]);
        if (!exercise && sources.empty()) { throw std::runtime_error("The supplied garment catalog could not be found."); }
        if (showcase) {
            Showcase app(viewer,sources,std::move(bodies));
            if (showcaseTest) { app.Exercise(argc==3 ? std::filesystem::path(argv[2]) : std::filesystem::path{}); }
            lv::ViewerRunOptions run;
            run.AdvanceCloth=false;
            run.AdvanceAnimations=false;
            run.FrameLimit=showcaseTest ? 6 : 0;
            run.OnFrame=[&](lv::Viewer&,const lv::ViewerFrameInfo& frame) {
                app.Frame(frame);
                if (showcaseTest && frame.FrameNumber==4) {
                    const auto debug=Require(viewer.GetRenderDebugInfo());
                    if (debug.RenderedFrames<2 || std::ranges::none_of(debug.Passes,[](const auto& pass) {
                        return pass.Name=="Scene" && pass.DrawCalls>0;
                    })) { throw std::runtime_error("The animated outfits were not rendered."); }
                    std::puts("Showcase outfits, automatic switching and rendering verified");
                }
            };
            Require(viewer.Run(run));
            return 0;
        }
        Demo demo(viewer,motion == "sit" ? Motion::Sit : Motion::Run,sources,std::move(bodies),Looks[look]);
        if (inspect) { demo.InspectMotion(); return 0; }
        if (exercise) { demo.Exercise(); }
        lv::ViewerRunOptions run;
        run.AdvanceCloth = false;
        // The final callback measures the preceding frame's full interval.
        run.FrameLimit = exercise ? 3 : benchmark ? BenchmarkWarmup+BenchmarkIntervals+1 : 0;
        run.OnFrame = [&](lv::Viewer&, const lv::ViewerFrameInfo& frame) { demo.OnFrame(frame,benchmark); };
        Require(viewer.Run(run));
        if (benchmark) {
            std::printf("Benchmark %s / %s / %s\n",motion.data(),outfit.data(),preview ? "preview" : "precise");
            demo.Benchmark();
        }
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr,"%s\n",error.what());
        return 1;
    }
}
