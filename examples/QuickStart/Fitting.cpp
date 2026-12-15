#include "../ExampleQuality.h"
#include "FitStudio.h"

#include <charconv>
#include <cstdio>
#include <fstream>
#include <locale>
#include <iomanip>
#include <sstream>

namespace {
using namespace lv;
template<class T> T Require(Result<T> result) {
    if (!result) { throw std::runtime_error(result.Error().Message); }
    return std::move(result).Value();
}
void Check(bool ok,const char* error) {
    if (!ok) { throw std::runtime_error(error); }
}

// Measure the same cuts as the viewer before opening the output file.
void SizeChart(const std::filesystem::path& exe,const std::filesystem::path& file) {
    AssetRegistry assets;
    const auto directory=wardrobe::SourceDirectory(exe);
    std::ostringstream csv;
    csv.imbue(std::locale::classic());
    csv<<std::fixed<<std::setprecision(2)
       <<"preset,garment,size,shoulder_width_cm,body_chest_cm,garment_chest_cm,chest_ease_cm,"
         "body_waist_cm,garment_waist_cm,waist_ease_cm,body_hips_cm,garment_hips_cm,hip_ease_cm,"
         "length_cm,sleeve_length_cm,inseam_cm\n";
    const auto cell=[&](std::optional<float> value) {
        csv<<',';
        if (value) { csv<<*value; }
    };
    for (auto preset:{HumanPreset::Male,HumanPreset::Female}) {
        const auto body=MakeHumanModel(preset);
        const auto write=[&](const fitting::Piece& piece) {
            auto spec=fitting::Pattern(assets,directory,piece,0);
            for (std::size_t i=0;i<fitting::Sizes.size();++i) {
                spec.Fit.Size=static_cast<float>(i)-1;
                const auto m=MeasureGarment(MakeGarmentModel(body,spec));
                csv<<(preset==HumanPreset::Male?"Male":"Female")<<','<<piece.File<<','<<fitting::Sizes[i]
                   <<','<<body->Human->Measurements.ShoulderWidthCm;
                for (const auto& cut:{m.Chest,m.Waist,m.Hips}) {
                    csv<<','<<cut.BodyCm;
                    cell(cut.GarmentCm);
                    cell(cut.EaseCm);
                }
                cell(m.LengthCm);
                cell(m.SleeveLengthCm);
                cell(m.InseamCm);
                csv<<'\n';
            }
        };
        for (const auto& piece:fitting::Tops) { write(piece); }
        for (const auto& piece:fitting::Bottoms) { write(piece); }
    }
    std::ofstream output(file);
    output.exceptions(std::ios::failbit|std::ios::badbit);
    output<<csv.str();
    output.close();
}

enum class Slot : std::size_t { Top, Bottom, Shoes, Head, Bag };
struct Group {
    const char* Name;
    std::span<const fitting::Piece> Items;
    int fitting::Look::*Index;
    ObjectId fitting::Outfit::*Object;
};
inline constexpr std::array Groups{
    Group{"상의",fitting::Tops,&fitting::Look::Top,&fitting::Outfit::Top},
    Group{"하의",fitting::Bottoms,&fitting::Look::Pants,&fitting::Outfit::Pants},
    Group{"신발",fitting::Footwear,&fitting::Look::Shoes,&fitting::Outfit::Shoes},
    Group{"머리",fitting::Headwear,&fitting::Look::Hat,&fitting::Outfit::Hat},
    Group{"가방",fitting::Bags,&fitting::Look::Bag,&fitting::Outfit::Bag}
};
inline constexpr std::array Motions{"서기","걷기","달리기","앉기"};

// Check the viewer's real catalog, including swaps on the same wearer.
void CheckCatalog(const std::filesystem::path& exe) {
    Scene scene;
    fitting::Studio studio;
    studio.Build(scene,exe);
    const auto& b=studio.B();
    const auto frozen=scene.GetClothSurface(studio.A().Top);
    // Even a clean SDK build must exercise partial and differently ordered
    // packs. Distinct durations make a silent replacement observable.
    {
        auto partial=std::make_shared<ModelAsset>(*scene.GetObject(b.Wearer).Model);
        const auto& clips=partial->Animations;
        auto sit=clips.at(2),walk=clips.at(0);
        sit.Duration+=.125;
        walk.Duration+=.25;
        partial->Animations={sit,walk};
        std::array<bool,3> used{};
        const auto selected=wardrobe_fitting::playback::Prepare(partial,true,used);
        Check(used==std::array{true,false,true} && selected->Animations[0].Duration==walk.Duration &&
              selected->Animations[1].Name=="Slow Run" && selected->Animations[2].Duration==sit.Duration,
              "The fitting room must preserve supplied takes and fill only missing slots.");
    }
    Check(studio.ClosestSize(scene,18)==2 && studio.ClosestSize(scene,9.65f)==0,
          "Changing the target must reselect a size from the fitted cuts.");
    std::size_t count=0;
    for (const auto& group:Groups) {
        for (std::size_t i=0;i<group.Items.size();++i) {
            const auto& item=group.Items[i];
            auto next=b.Style;
            next.*group.Index=static_cast<int>(i);
            studio.Edit(scene,next);
            const auto model=scene.GetObject(b.*group.Object).Model;
            const auto& spec=model->Garment->Spec;
            Check(spec.Source && spec.Source->SourcePath.filename()==item.File && spec.Style==item.Style,
                  "Unexpected garment after a catalog switch.");
            if (item.Style==GarmentStyle::PleatedSkirt) {
                const bool denim=std::string_view(item.File)=="denim-mini-skirt.glb";
                Check(fitting::LengthOnlySizing(spec)==denim,"Only the denim mini skirt should follow the hip contour.");
                if (denim) {
                    Check(!studio.ClosestSize(scene,fitting::HipEaseCm,true),"Hip ease cannot select a fitted skirt's length.");
                    auto longer=spec;
                    longer.Fit.Size=3;
                    const auto medium=MeasureGarment(model);
                    const auto xxl=MeasureGarment(MakeGarmentModel(model->Garment->Body,longer));
                    Check(medium.LengthCm && xxl.LengthCm && *xxl.LengthCm>*medium.LengthCm,
                          "The fitted skirt must still allow length changes.");
                }
            }
            if (item.Style==GarmentStyle::HoodedCloak) {
                Check(!studio.ClosestSize(scene,18),"An open cloak cannot reuse another top's size table.");
            }
            ++count;
        }
        auto empty=b.Style;
        empty.*group.Index=-1;
        studio.Edit(scene,empty);
        Check(b.*group.Object==NoObject,"Could not take off a garment.");
    }
    for (const auto& entry:GarmentCatalog()) {
        int found=0;
        for (const auto& group:Groups) {
            for (const auto& item:group.Items) {
                if (item.Style==entry.Style && std::string_view(item.File)==entry.Filename) { ++found; }
            }
        }
        Check(found==1,"The fitting room does not match the engine's garment catalog.");
    }
    Check(count==GarmentCatalog().size() && frozen==scene.GetClothSurface(studio.A().Top),"Catalog or reference mismatch.");
    auto look=fitting::InitialB;
    look.Bag=0;
    look.Hat=2;
    look.Shoes=3;
    studio.Edit(scene,look);
    studio.Pin(scene);
    Check(studio.A().Style==look && studio.A().Bag!=b.Bag && studio.A().Hat!=b.Hat,"Accessories were not copied independently.");
    Check(scene.InspectGarmentContact(b.Hat).Penetrations.empty(),"Headphone cushions intersect the head.");
    for (unsigned clip:{1u,2u,3u}) {
        studio.SelectMotion(scene,clip);
        const auto& take=scene.GetObject(b.Wearer).Model->Animations.at(clip-1);
        Check(take.Name==wardrobe_fitting::ClipNames[clip-1] && take.Duration>0,"Unexpected fitting take.");
        std::printf("%s (%s), %.3f s\n",take.Name.c_str(),studio.LocalMotion(clip)?"local FBX":"embedded",take.Duration);
        Check(studio.Playing() && studio.Motion()==clip,"Expected an active motion.");
        for (int tick=0;tick<4;++tick) {
            studio.Tick(scene,tick==0?1./15:1./30);
            if (tick==0 && take.Duration>1./15) {
                Check(std::abs(scene.GetAnimation(b.Wearer).Time()-1./15)<1.e-6,"Playback slowed on a long frame.");
            }
            Check(scene.IsHandbagHeld(b.Bag),"The moving wearer dropped the bag.");
        }
        studio.TogglePlayback(scene);
        Check(!studio.Playing(),"Playback did not pause.");
        studio.Tick(scene,1./30);
        studio.TogglePlayback(scene);
        Check(studio.Playing(),"Playback did not resume.");
    }
    studio.SelectMotion(scene,0);
    Check(!studio.Playing() && studio.Motion()==0,"Could not return to standing.");
    studio.Reset(scene);
    Check(b.Style==fitting::InitialB && !b.Bag && studio.A().Style==fitting::InitialA,"Reset did not restore both looks.");
    std::printf("Fitting room: %zu catalog assets, removal, copy, reset and three motions verified.\n",count);
}

class Fitting {
    Viewer& viewer_;
    Scene& scene_;
    UiCanvas& ui_;
    fitting::Studio studio_;
    UiId body_{},chest_{},apply_{},chestEase_{},hipEase_{},match_{},pin_{},rotate_{},reset_{},guide_{},summary_{},message_{};
    UiId targetLabel_{},lengthHint_{},play_{},waist_{},hips_{},shoulder_{};
    std::array<UiId,Groups.size()> tabs_{};
    std::array<UiId,9> pieces_{};
    std::array<UiId,Motions.size()> motions_{};
    Slot slot_=Slot::Top;
    bool Lower() const { return slot_==Slot::Bottom; }
    const Group& Current() const { return Groups[static_cast<std::size_t>(slot_)]; }
    bool CanSize() const {
        return (slot_==Slot::Top || Lower()) && studio_.B().Style.*Current().Index>=0;
    }
    ObjectId Selected() const { return studio_.B().*Current().Object; }
    struct Tape {
        ModelHandle Model;
        GarmentMeasurements Measurements;
        const GarmentMeasurements& Read(const Scene& scene,ObjectId id) {
            const auto model=id ? scene.GetObject(id).Model : ModelHandle{};
            if (model!=Model) {
                Measurements=model ? MeasureGarment(model) : GarmentMeasurements{};
                Model=model;
            }
            return Measurements;
        }
    } reference_,current_;
    float guideHeight_=0;
    std::optional<std::pair<float,float>> guideDirection_;
    std::array<UiId,5> sizes_{};
    std::array<UiId,4> colors_{};
    unsigned view_=0;
    bool guideVisible_=false;
    std::optional<std::pair<float,float>> down_;
    static constexpr UiColor Tile{.154f,.21f,.245f,1},Mint{.48f,.875f,.773f,1},Ink{.045f,.078f,.10f,1};
    UiId Add(UiKind kind,float x,float y,float w,float h,const std::string& label,UiColor fill=Tile,
             std::optional<UiNumberInput> number={}) {
        UiElement e;
        e.Kind=kind;
        e.Text=label;
        e.Layout={x,y,w,h};
        e.Number=number;
        e.Normal.Radius.fill(kind==UiKind::Panel ? 13.f : 6.f);
        e.Typography.Size=14;
        e.Typography.Weight=550;
        e.Typography.Padding={5,2,5,2};
        if (kind==UiKind::Text) {
            e.BlocksInput=false;
            e.Normal.Text=fill;
        } else {
            e.Normal.Fill.fill(fill);
            if (kind==UiKind::Button) {
                e.Typography.Horizontal=UiAlign::Center;
                if (fill==Mint) { e.Normal.Text=Ink; }
                e.Hover=e.Normal;
                e.Hover->Border={.94f,.94f,.94f,1};
                e.Hover->BorderWidth=1.5f;
            }
            e.Focused=e.Normal;
            e.Focused->Border=Mint;
            e.Focused->BorderWidth=2;
        }
        return Require(ui_.Add(e));
    }

    void Controls() {
        using enum UiKind;
        constexpr UiColor panel{.052f,.092f,.118f,.975f},caption{.77f,.84f,.88f,1};
        Add(Panel,12,12,316,696,"",panel);
        Add(Text,23,23,168,26,"Minvex   /   피팅룸",Mint);
        body_=Add(Button,24,56,142,32,"");
        pin_=Add(Button,172,56,144,32,"B → A 복사",Mint);
        reset_=Add(Button,224,21,92,27,"R   초기화");
        for (std::size_t i=0;i<tabs_.size();++i) {
            tabs_[i]=Add(Button,24+59.f*i,98,55,31,Groups[i].Name);
        }
        for (std::size_t i=0;i<pieces_.size();++i) {
            pieces_[i]=Add(Button,24+99.f*(i%3),136+33.f*(i/3),94,29,"");
        }
        for (std::size_t i=0;i<sizes_.size();++i) {
            sizes_[i]=Add(Button,24+59.f*i,245,55,30,fitting::Sizes[i]);
        }
        constexpr std::array swatch{UiColor{.13f,.61f,.56f,1},UiColor{.91f,.87f,.73f,1},
                                    UiColor{.91f,.33f,.15f,1},UiColor{.23f,.32f,.50f,1}};
        for (std::size_t i=0;i<colors_.size();++i) {
            colors_[i]=Add(Button,24+74.f*i,282,70,24,"",swatch[i]);
        }
        const auto measure=[&](float x,const char* name,double low,double high) {
            Add(Text,x-2,315,70,22,name,caption);
            return Add(NumberInput,x,340,69,32,"자동",Tile,UiNumberInput{std::nullopt,low,high,""});
        };
        chest_=measure(24,"가슴",80,115);
        waist_=measure(98,"허리",60,110);
        hips_=measure(172,"힙",80,125);
        shoulder_=measure(246,"어깨폭",30,46);
        Add(Text,20,378,148,30,"신체 치수  ·  cm",caption);
        apply_=Add(Button,172,378,144,30,"체형 적용");
        targetLabel_=Add(Text,20,414,296,24,"",caption);
        chestEase_=Add(NumberInput,24,440,142,32,"여유량",Tile,UiNumberInput{fitting::ChestEaseCm,0,45,"cm"});
        hipEase_=Add(NumberInput,24,440,142,32,"여유량",Tile,UiNumberInput{fitting::HipEaseCm,0,45,"cm"});
        match_=Add(Button,172,440,144,32,"가까운 사이즈",Mint);
        lengthHint_=Add(Text,20,414,296,58,"밀착 핏은 힙에 맞춰 폭을 정합니다.\nS–XXL로 길이만 조절할 수 있습니다.",caption);
        summary_=Add(Text,20,478,303,123,"",{1,1,1,1});
        guide_=Add(Button,24,607,142,30,"치수선");
        rotate_=Add(Button,172,607,144,30,"V   90° 회전");
        message_=Add(Text,20,642,300,56,"",Mint);
        const auto bar=[&](UiKind kind,float x,float y,float w,float h,const char* label,UiColor color) {
            const auto id=Add(kind,x,y,w,h,label,color);
            auto item=Require(ui_.Get(id));
            item.Layout.AnchorX=.5f;
            item.Layout.AnchorY=1;
            Require(ui_.Set(id,item));
            return id;
        };
        bar(Panel,-94,-63,516,51,"",panel);
        for (std::size_t i=0;i<motions_.size();++i) {
            motions_[i]=bar(Button,-84+97.f*i,-55,91,35,Motions[i],Tile);
        }
        play_=bar(Button,304,-55,108,35,"",Tile);
    }
    void Label(UiId id,std::string_view s) { Require(ui_.SetRuntimeText(id,s)); }
    void Highlight(UiId id,bool active,bool visible=true) {
        auto item=Require(ui_.Get(id));
        const auto fill=active ? Mint : Tile;
        if (item.Visible==visible && item.Normal.Fill.front()==fill) { return; }
        item.Visible=visible;
        item.Normal.Fill.fill(fill);
        item.Normal.Text=active ? Ink : UiColor{1,1,1,1};
        item.Hover->Fill=item.Normal.Fill;
        item.Hover->Text=item.Normal.Text;
        item.Focused->Fill=item.Normal.Fill;
        item.Focused->Text=item.Normal.Text;
        Require(ui_.Set(id,item));
    }
    void Visible(UiId id,bool visible) {
        auto item=Require(ui_.Get(id));
        if (item.Visible==visible) { return; }
        item.Visible=visible;
        Require(ui_.Set(id,item));
    }
    void PlaybackLabels() {
        for (unsigned i=0;i<motions_.size();++i) { Highlight(motions_[i],i==studio_.Motion()); }
        Label(play_,studio_.Playing()?"일시정지":studio_.Ended()?"다시 재생":studio_.Motion()?"계속 재생":"걷기 시작");
    }
    void Refresh(std::string_view message) {
        const auto& b=studio_.B();
        const auto& style=b.Style;
        Label(body_,style.Body==HumanPreset::Male ? "B   남성  ↔" : "B   여성  ↔");
        for (std::size_t i=0;i<tabs_.size();++i) { Highlight(tabs_[i],i==static_cast<std::size_t>(slot_)); }
        static constexpr std::array<std::array<const char*,8>,5> names{{
            {"후디","크루넥 티","맨투맨","슬림 티","폴로","셔츠","원피스","후드 망토"},
            {"와이드진","조거","데님 쇼츠","짐 쇼츠","플리츠","데님 스커트","롱스커트"},
            {"스니커즈","하이힐","앵클부츠","워크부츠"},
            {"모자","안경","헤드폰"},{"핸드백"}
        }};
        const auto count=Current().Items.size();
        for (std::size_t i=0;i<pieces_.size();++i) {
            const int index=i==count ? -1 : static_cast<int>(i);
            Highlight(pieces_[i],index==style.*Current().Index,i<=count);
            if (i<=count) { Label(pieces_[i],i==count?"벗기":names[static_cast<std::size_t>(slot_)][i]); }
        }
        const bool lower=Lower(),sizing=CanSize();
        const bool lengthOnly=sizing && fitting::LengthOnlySizing(scene_.GetObject(Selected()).Model->Garment->Spec);
        for (auto id:{targetLabel_,match_}) { Visible(id,sizing && !lengthOnly); }
        Visible(chestEase_,sizing && !lower);
        Visible(hipEase_,sizing && lower && !lengthOnly);
        Visible(lengthHint_,lengthOnly);
        Visible(guide_,sizing);
        for (int i=0;i<5;++i) { Highlight(sizes_[i],i==(lower?style.PantsSize:style.Size)+1,sizing); }
        for (int i=0;i<4;++i) {
            Visible(colors_[i],sizing);
            Label(colors_[i],i==(lower?style.PantsFinish:style.Finish) ? "●" : "");
        }
        PlaybackLabels();
        Label(message_,message);
        guideDirection_.reset();
        if (!sizing) {
            guideVisible_=false;
            Label(summary_,Selected() ? "선택한 아이템을 착용했습니다.\n상의와 하의에서 사이즈·색상·치수를\n조정할 수 있습니다." :
                                       "선택한 부위에 착용한 옷이 없습니다.\n위 목록에서 아이템을 골라 주세요.");
            DrawGuide();
            return;
        }
        Label(targetLabel_,lower?"B   목표 힙 여유량  ·  0–45 cm":"B   목표 가슴 여유량  ·  0–45 cm");
        const auto referenceId=studio_.A().*Current().Object;
        const auto& a=reference_.Read(scene_,referenceId);
        const auto& actual=current_.Read(scene_,Selected());
        const auto& section=lower?actual.Hips:actual.Chest;
        std::ostringstream out;
        out<<std::fixed<<std::setprecision(1);
        const auto row=[&](const char* name,const FitSection& cut) {
            out<<name<<"    ";
            if (!cut.BodyCm) { out<<"—"; return; }
            out<<cut.BodyCm<<"   ";
            if (cut.GarmentCm) { out<<*cut.GarmentCm<<"   "<<std::showpos<<*cut.EaseCm<<std::noshowpos; }
            else { out<<"—      —"; }
        };
        out<<"둘레 cm      신체     의상     여유\n";
        row(lower?"A 힙   ":"A 가슴",lower?a.Hips:a.Chest);
        out<<'\n';
        row(lower?"B 힙   ":"B 가슴",section); out<<'\n';
        row("B 허리",actual.Waist);
        const auto length=[&](const char* name,std::optional<float> value) {
            if (value) { out<<name<<*value<<" cm"; }
        };
        length("\nB 총장  ",actual.LengthCm);
        length(lower?"    인심  ":"    소매  ",lower?actual.InseamCm:actual.SleeveLengthCm);
        Label(summary_,out.str());
        Label(guide_,guideVisible_?"선 숨김":"치수선");
        guideHeight_=scene_.GetObject(b.Wearer).LocalTransform.Position.Y+section.HeightMeters;
        DrawGuide();
    }
    void DrawGuide() {
        DebugDraw lines;
        if (guideVisible_ && CanSize() && studio_.Motion()==0) {
            const auto& camera=scene_.MainCamera;
            const auto dx=camera.Position.X-camera.Target.X,dz=camera.Position.Z-camera.Target.Z;
            const float angle=std::atan2(dx,dz);
            const float pitch=std::atan2(camera.Position.Y-camera.Target.Y,std::hypot(dx,dz));
            const auto direction=std::pair{angle,pitch};
            if (guideDirection_==direction) { return; }
            guideDirection_=direction;
            const float s=std::sin(angle),c=std::cos(angle);
            const auto& b=studio_.B();
            const auto cloth=scene_.GetClothSurface(Selected());
            if (!cloth) { Require(viewer_.SetDebugDraw(lines)); return; }
            const auto bounds=cloth->WorldBounds;
            const auto center=scene_.GetObject(b.Wearer).LocalTransform.Position;
            const float radius=.5f*std::hypot(bounds.Max.X-bounds.Min.X,bounds.Max.Z-bounds.Min.Z);
            // Offset towards the eye along the orthographic view ray so the
            // marks never move off the measured section when the view tilts.
            const auto point=[&](float x,float y) {
                const float forward=radius*std::cos(pitch)-y*std::sin(pitch);
                return Vec3{center.X+s*forward+c*x,guideHeight_+radius*std::sin(pitch)+y*std::cos(pitch),
                            center.Z+c*forward-s*x};
            };
            constexpr DebugColor gold{1,.71f,.12f,1};
            lines.DrawLine(point(-radius,0),point(radius,0),gold);
            for (float x:{-radius,radius}) { lines.DrawLine(point(x,-.02f),point(x,.02f),gold); }
        }
        Require(viewer_.SetDebugDraw(lines));
    }

    void Motion(unsigned index) {
        studio_.SelectMotion(scene_,index);
        guideVisible_=false;
        if (!index) { Refresh("서 있는 기준 자세로 돌아왔습니다."); return; }
        const std::string name=wardrobe_fitting::ClipNames.at(index-1);
        Refresh(name+(studio_.LocalMotion(index)?"  ·  로컬 FBX":"  ·  내장 모션")+"\nA와 치수표는 기준 자세를 유지합니다.");
    }
    void Activate(UiId id) {
        for (unsigned i=0;i<motions_.size();++i) {
            if (id==motions_[i]) { Motion(i); return; }
        }
        if (id==play_) {
            if (studio_.Motion()==0) { Motion(1); }
            else { studio_.TogglePlayback(scene_); PlaybackLabels(); }
            return;
        }
        for (std::size_t i=0;i<tabs_.size();++i) {
            if (id==tabs_[i]) {
                slot_=static_cast<Slot>(i);
                Refresh("아이템을 눌러 B의 착장을 바꿔 보세요.");
                return;
            }
        }
        auto next=studio_.B().Style;
        const auto clearBody=[&] {
            next.Chest=next.Waist=next.Hips=next.Shoulder=0;
            for (auto input:{chest_,waist_,hips_,shoulder_}) { Require(ui_.SetNumberInputValue(input,{})); }
        };
        const bool lower=Lower();
        std::string message="B 편집 중  ·  기준 자세 추정값";
        const auto piece=std::ranges::find(pieces_,id);
        if (piece!=pieces_.end()) {
            const auto i=static_cast<std::size_t>(piece-pieces_.begin());
            if (i>Current().Items.size()) { return; }
            next.*Current().Index=i==Current().Items.size() ? -1 : static_cast<int>(i);
            if (slot_==Slot::Top && next.Top>=0) {
                const auto pattern=Current().Items[i].Style;
                if (pattern==GarmentStyle::Dress || pattern==GarmentStyle::HoodedCloak) {
                    next.Pants=-1;
                    message="겹침을 줄이기 위해 하의를 벗겼습니다.\n하의 탭에서 다시 입힐 수 있습니다.";
                }
            }
        } else if (id==body_) {
            next.Body=next.Body==HumanPreset::Male ? HumanPreset::Female : HumanPreset::Male;
            clearBody();
        } else if (id==apply_) {
            const auto read=[&](UiId field,float& value,const char* hint) {
                const auto input=Require(ui_.GetNumberInput(field));
                if (input.State==UiNumberState::Invalid) { Refresh(hint); return false; }
                value=static_cast<float>(input.Value.value_or(0));
                return true;
            };
            if (!read(chest_,next.Chest,"가슴둘레 80–115 cm 또는 빈칸") ||
                !read(waist_,next.Waist,"허리둘레 60–110 cm 또는 빈칸") ||
                !read(hips_,next.Hips,"힙 둘레 80–125 cm 또는 빈칸") ||
                !read(shoulder_,next.Shoulder,"어깨폭 30–46 cm 또는 빈칸")) { return; }
        } else if (id==match_) {
            const auto target=Require(ui_.GetNumberInput(lower ? hipEase_ : chestEase_)).Value;
            if (!target) { Refresh("목표 여유량은 0–45 cm입니다."); return; }
            const auto best=studio_.ClosestSize(scene_,static_cast<float>(*target),lower);
            if (!best) { Refresh("선택한 부위를 측정할 수 없습니다."); return; }
            (lower?next.PantsSize:next.Size)=*best;
            message=std::string(lower?"목표와 가장 가까운 하의   ":"목표와 가장 가까운 상의   ")+fitting::Sizes[*best+1];
        } else if (id==pin_) {
            studio_.Pin(scene_);
            message="A에 현재 착장을 복사했습니다.";
        } else if (id==guide_) {
            if (studio_.Motion()!=0) { Motion(0); }
            guideVisible_=!guideVisible_;
        }
        else if (id==rotate_) {
            view_=(view_+1)%4;
            studio_.Turn(scene_,view_*studio::Pi*.5f);
        } else if (id==reset_) {
            studio_.Reset(scene_);
            next=studio_.B().Style;
            view_=0; guideVisible_=false; slot_=Slot::Top;
            Require(viewer_.SetCamera(fitting::View(true)));
            clearBody();
            Require(ui_.SetNumberInputValue(chestEase_,fitting::ChestEaseCm));
            Require(ui_.SetNumberInputValue(hipEase_,fitting::HipEaseCm));
        } else {
            for (int i=0;i<5;++i) { if (sizes_[i]==id) { (lower?next.PantsSize:next.Size)=i-1; } }
            for (int i=0;i<4;++i) { if (colors_[i]==id) { (lower?next.PantsFinish:next.Finish)=i; } }
        }
        try { studio_.Edit(scene_,next); }
        catch (const std::invalid_argument&) {
            if (id!=apply_) { throw; }
            message="현재 체형과 호환되지 않는 치수입니다.";
        }
        Refresh(message);
    }
    void Pointer(ViewerInputType type,float x,float y,float dx=0) {
        ViewerInputEvent event;
        event.Type=type;
        event.Button=type==ViewerInputType::MouseMove ? ViewerMouseButton::None : ViewerMouseButton::Left;
        event.X=x; event.Y=y; event.DeltaX=dx;
        Require(viewer_.ProcessInput(event));
    }
    void Click(float x,float y) {
        Pointer(ViewerInputType::MouseDown,x,y);
        Pointer(ViewerInputType::MouseUp,x,y);
    }
    void Drain() { for (auto id:Require(ui_.PollActivations())) { Activate(id); } }
    void Exercise(std::uint64_t frame) {
        const auto& b=studio_.B();
        if (frame==0) {
            Click(62,355);
            for (auto c:std::u32string_view(U"96.5")) {
                ViewerInputEvent event;
                event.Type=ViewerInputType::Character; event.Character=c;
                Require(viewer_.ProcessInput(event));
            }
            Require(ui_.SetNumberInputValue(waist_,82));
            Require(ui_.SetNumberInputValue(hips_,98));
            Require(ui_.SetNumberInputValue(shoulder_,42));
            Click(217,393); Drain();
            Check(scene_.GetObject(b.Wearer).Model->Human->Measurements.ChestCm==96.5f,"Body measurement was not applied.");
            const auto& m=scene_.GetObject(b.Wearer).Model->Human->Measurements;
            Check(m.WaistCm==82 && m.HipsCm==98 && m.ShoulderWidthCm==42,"Waist, hip or shoulder measurement was lost.");
            const auto at=Require(viewer_.WorldToScreen(scene_.GetWorldTransform(b.Wearer).TransformPoint({0,1.31f,0})));
            Click(at.X,at.Y);
            Check(Selected()==b.Top && guideVisible_,"Expected the right garment to be picked.");
            const auto camera=scene_.MainCamera.ViewProjection(1).Elements;
            Pointer(ViewerInputType::MouseDown,1100,332);
            Pointer(ViewerInputType::MouseMove,1130,332,30);
            Pointer(ViewerInputType::MouseUp,1130,332);
            Check(camera!=scene_.MainCamera.ViewProjection(1).Elements && Selected()==b.Top,"Orbit changed the selection.");
        } else if (frame==1) {
            Click(216,74); Drain();
            const auto frozen=scene_.GetClothSurface(studio_.A().Top);
            const auto camera=scene_.MainCamera.ViewProjection(1).Elements;
            Click(151,152); Drain();
            Click(214,457); Drain();
            Check(studio_.A().Style.Top==0 && b.Style.Top==1 && Selected()==b.Top,"The garment swap lost the selected slot.");
            Check(frozen==scene_.GetClothSurface(studio_.A().Top),"Reference cloth changed while editing B.");
            Check(camera==scene_.MainCamera.ViewProjection(1).Elements,"Outfit changes displaced the camera.");
            const auto size=b.Style.Size;
            Click(110,113); Drain();
            Check(Require(ui_.GetNumberInput(hipEase_)).Value==fitting::HipEaseCm &&
                  !Require(ui_.Get(chestEase_)).Visible,"The hip target must be independent of chest ease.");
            Click(162,260); Drain();
            Check(Selected()==b.Pants && b.Style.PantsSize==1 && b.Style.Size==size,"Pants sizing changed the top.");
            Click(267,183); Drain();
            Check(Require(ui_.Get(lengthHint_)).Visible && !Require(ui_.Get(hipEase_)).Visible &&
                  !Require(ui_.Get(match_)).Visible && Require(ui_.Get(guide_)).Visible,
                  "The fitted skirt must show length controls without a hip ease target.");
            Click(267,260); Drain();
            Check(b.Style.PantsSize==3,"The fitted skirt length could not be changed.");
            Click(66,152); Drain();
            Click(162,260); Drain();
            Check(!Require(ui_.Get(lengthHint_)).Visible && Require(ui_.Get(hipEase_)).Visible && Require(ui_.Get(match_)).Visible,
                  "Returning to jeans must restore hip ease matching.");
            Click(62,355);
            ViewerInputEvent reset;
            reset.Type=ViewerInputType::KeyDown; reset.Key=ViewerKey::R;
            Require(viewer_.ProcessInput(reset));
            Check(b.Style.PantsSize==1,"Shortcut interrupted numeric input.");
        } else if (frame==2) {
            const auto debug=Require(viewer_.GetRenderDebugInfo());
            for (const auto name:{"Scene","Debug overlay","UI overlay"}) {
                Check(std::ranges::any_of(debug.Passes,[&](const auto& p){return p.Name==name && p.DrawCalls>0;}),"Missing fitting pass.");
            }
            Check(debug.RenderedFrames>=2 && debug.LineCount==3,"Missing measurement guide.");
            Check(Require(viewer_.GetQuality()).Requested.Base==QualityPreset::Low,"Expected Low exercise quality.");
            Click(172,113); Drain();
            Click(151,152); Drain();
            Check(b.Style.Shoes==1 && Selected()==b.Shoes,"Footwear switch failed.");
            Click(231,113); Drain();
            Click(255,152); Drain();
            Check(b.Style.Hat==2 && Selected()==b.Hat,"Headwear switch failed.");
            Click(288,113); Drain();
            Click(65,152); Drain();
            Check(b.Bag && Selected()==b.Bag,"Handbag missing.");
            Click(151,152); Drain();
            Check(!b.Bag,"Handbag remained after removal.");
            for (unsigned clip=1;clip<=3;++clip) {
                Click(598+97.f*clip,681); Drain();
                Check(studio_.Motion()==clip && studio_.Playing(),"Motion button did not start playback.");
                studio_.Tick(scene_,1./30);
            }
            Click(989,681); Drain();
            Check(!studio_.Playing(),"Pause did not stop playback.");
            Click(989,681); Drain();
            Check(studio_.Playing(),"Resume did not restart playback.");
            Click(598,681); Drain();
            Check(!studio_.Playing() && studio_.Motion()==0,"Standing did not stop playback.");
        }
    }
public:
    Fitting(Viewer& viewer,const std::filesystem::path& exe)
        : viewer_(viewer),scene_(viewer.GetScene()),ui_(viewer.GetUi()) {
        studio_.Build(scene_,exe);
        Require(viewer.SetCamera(fitting::View(true)));
        Controls();
        Refresh("왼쪽 A는 비교용입니다.\n오른쪽 B의 의상과 동작을 선택하세요.");
    }
    bool Input(const ViewerInputEvent& e) {
        if (e.Type==ViewerInputType::KeyDown && !e.Repeat && !e.Shortcut) {
            for (auto input:{chest_,waist_,hips_,shoulder_,chestEase_,hipEase_}) { if (ui_.Focused()==input) { return false; } }
            switch (e.Key) {
            case ViewerKey::Digit0: Motion(0); return true;
            case ViewerKey::Digit1: Motion(1); return true;
            case ViewerKey::Digit2: Motion(2); return true;
            case ViewerKey::Digit3: Motion(3); return true;
            case ViewerKey::P: Activate(play_); return true;
            case ViewerKey::V: Activate(rotate_); return true;
            case ViewerKey::R: Activate(reset_); return true;
            case ViewerKey::C: {
                if (!CanSize()) { return false; }
                const auto& b=studio_.B();
                Activate(colors_[((Selected()==b.Pants?b.Style.PantsFinish:b.Style.Finish)+1)%4]);
                return true;
            }
            default: break;
            }
        }
        if (e.Type==ViewerInputType::FocusLost) { down_.reset(); }
        if (e.Type==ViewerInputType::MouseDown && e.Button==ViewerMouseButton::Left) { down_={{e.X,e.Y}}; }
        if (!down_) { return false; }
        if (std::hypot(e.X-down_->first,e.Y-down_->second)>4) { down_.reset(); return false; }
        if (e.Type==ViewerInputType::MouseMove) { return true; }
        if (e.Type==ViewerInputType::MouseUp && e.Button==ViewerMouseButton::Left) {
            down_.reset();
            const auto hit=Require(viewer_.PickSurface(e.X,e.Y));
            const auto& b=studio_.B();
            if (hit) {
                for (std::size_t i=0;i<Groups.size();++i) {
                    if (hit->Object!=b.*Groups[i].Object) { continue; }
                    slot_=static_cast<Slot>(i);
                    guideVisible_=CanSize() && studio_.Motion()==0;
                    Refresh("B에서 선택한 아이템을 편집합니다.");
                    return true;
                }
            }
        }
        return false;
    }
    void Frame(std::uint64_t frame,double delta,bool exercise) {
        Drain();
        const auto playing=studio_.Playing();
        studio_.Tick(scene_,delta);
        if (playing!=studio_.Playing()) { PlaybackLabels(); }
        if (exercise) { Exercise(frame); }
        if (guideVisible_ && CanSize() && studio_.Motion()==0) { DrawGuide(); }
        // Cut away the set when inspecting the garments from the back or below.
        const auto show=[&](const char* key,bool visible) {
            const auto id=scene_.FindObjectByUserKey(key);
            if (scene_.GetObject(id).Visible!=visible) { scene_.SetVisible(id,visible); }
        };
        const auto& camera=scene_.MainCamera;
        show("studio.wall",camera.Position.Z>camera.Target.Z);
        show("studio.stage",camera.Position.Y>0);
    }
};
} // namespace

#ifdef _WIN32
int wmain(int argc,wchar_t** argv) try {
#else
int main(int argc,char** argv) try {
#endif
    if (argc==3 && std::filesystem::path(argv[1])=="--size-chart") {
        SizeChart(argv[0],argv[2]);
        return 0;
    }
    if (argc==2 && std::filesystem::path(argv[1])=="--check-catalog") {
        CheckCatalog(argv[0]);
        return 0;
    }
    lv::ViewerRunOptions run;
    run.AdvanceCloth=false;
    run.AdvanceAnimations=false;
    bool exercise=false;
    for (int i=1;i<argc;++i) {
        const std::filesystem::path arg(argv[i]);
        if (arg=="--exercise") { exercise=true; }
        else if (arg=="--frames" && i+1<argc) {
            const auto count=std::filesystem::path(argv[++i]).string();
            const auto [end,ec]=std::from_chars(count.data(),count.data()+count.size(),run.FrameLimit);
            if (ec!=std::errc{} || end!=count.data()+count.size() || !run.FrameLimit) { return 2; }
        } else { std::fputs("Usage: minvex_fitting [--frames N] [--exercise] | --size-chart file.csv | --check-catalog\n",stderr); return 2; }
    }
    auto options=studio::Options();
    options.Title="Minvex | Fit studio";
    options.GpuPools.Buffers=384;
    if (exercise) {
        run.FrameLimit=std::max<std::uint64_t>(3,run.FrameLimit);
        options.Quality=minvex_examples::Quality(lv::QualityPreset::Low);
        options.Quality.Overrides.Resolution=lv::ResolutionMode::Fixed;
        options.Quality.Overrides.FixedWidth=1280;
        options.Quality.Overrides.FixedHeight=720;
    }
    lv::Viewer viewer(options);
    Fitting app(viewer,argv[0]);
    run.OnInput=[&](lv::Viewer&,const lv::ViewerInputEvent& input) { return app.Input(input); };
    run.OnFrame=[&](lv::Viewer&,const lv::ViewerFrameInfo& frame) { app.Frame(frame.FrameNumber,frame.DeltaTimeSeconds,exercise); };
    Require(viewer.Run(run));
    const auto telemetry=Require(viewer.GetTelemetry());
    if (exercise) {
        Check(telemetry.Quality.RenderWidth==1280 && telemetry.Quality.RenderHeight==720,"Unexpected render extent.");
    }
    std::printf("Rendered %s at %dx%d\n",telemetry.Quality.Requested.Name.c_str(),telemetry.Quality.RenderWidth,telemetry.Quality.RenderHeight);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr,"%s\n",error.what()); return 1;
}
