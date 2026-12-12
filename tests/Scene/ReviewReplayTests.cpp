#include "TestHarness.h"
#include <minvex/FitReview.h>
#include <minvex/RobotReplay.h>
#include "SkinningScene.h"
#include <numbers>
#include <sstream>

using namespace test;

namespace {
// An open-ended 30 cm diameter tube. Removing a strip leaves a front opening.
std::string Tube(bool open) {
    std::ostringstream obj;
    constexpr int sides=128;
    for (int i=0; i<sides; ++i) {
        const auto angle=i*(2*std::numbers::pi/sides);
        for (const float y : {1.f,1.45f}) {
            obj<<"v "<<.15*std::sin(angle)<<" "<<y<<" "<<.15*std::cos(angle)<<"\n";
        }
    }
    for (int i=open ? 8 : 0; i<sides; ++i) {
        const int a=i*2+1, b=(i+1)%sides*2+1;
        obj<<"f "<<a<<" "<<b<<" "<<b+1<<" "<<a+1<<"\n";
    }
    return obj.str();
}

void Measurements(const TemporaryDirectory& temp) {
    const auto body=lv::MakeHumanModel(lv::HumanPreset::Male,{.ChestCm=105});
    Rejects([] { (void)lv::MeasureGarment({}); },"measurement requires an asset");
    Rejects([&] { (void)lv::MeasureGarment(body); },"measurement requires a fitted garment");
    lv::AssetRegistry assets;
    lv::GarmentSpec spec;
    spec.Style=lv::GarmentStyle::Custom;
    spec.Fit.FollowBody=false;
    spec.Fit.SimulateCloth=false;
    const auto tube=temp.File("tube.obj"), open=temp.File("open.obj");
    Write(tube,Tube(false));
    Write(open,Tube(true));
    spec.Source=assets.LoadModel(tube);
    const auto measure=[&] { return lv::MeasureGarment(lv::MakeGarmentModel(body,spec)); };
    const auto fitted=measure();
    Check(fitted.Chest.HeightMeters>fitted.Waist.HeightMeters && fitted.Waist.HeightMeters>fitted.Hips.HeightMeters &&
          fitted.Chest.BodyCm==105 && fitted.Waist.BodyCm==body->Human->Measurements.WaistCm,
          "the measurement planes use both explicit and automatically resolved body dimensions");
    Check(fitted.Chest.GarmentCm && std::abs(*fitted.Chest.GarmentCm-30*std::numbers::pi)<.15 &&
          fitted.Chest.EaseCm && Near(*fitted.Chest.EaseCm,*fitted.Chest.GarmentCm-105),
          "the circular reference cut recovers its known circumference and preserves negative ease");
    Check(!fitted.Hips.GarmentCm && !fitted.Hips.EaseCm,"a hem above the hips leaves both measurements absent");
    auto rig=std::make_shared<lv::ModelAsset>(*body);
    rig->Human.reset();
    const auto imported=lv::MeasureGarment(lv::MakeGarmentModel(rig,spec));
    Check(imported.Chest.BodyCm>0 && imported.Waist.BodyCm>0 && imported.Hips.BodyCm>0 &&
          std::abs(imported.Chest.GarmentCm.value_or(0)-30*std::numbers::pi)<.15,
          "aligned imported rigs without human metadata use their own torso geometry");
    spec.Fit.WidthPercent=120;
    const auto wider=measure();
    Check(wider.Chest.EaseCm && *wider.Chest.EaseCm>0 &&
          std::abs(wider.Chest.GarmentCm.value_or(0)-36*std::numbers::pi)<.15,
          "grading the actual pattern changes the measured circumference and ease");
    spec.Source=assets.LoadModel(open);
    const auto gap=measure();
    Check(!gap.Chest.GarmentCm && !gap.Chest.EaseCm,"a front opening is not silently bridged as a closed garment");

    Check(!gap.LengthCm && !gap.SleeveLengthCm && !gap.InseamCm,
          "custom cuts without a known panel layout do not advertise length measurements");
}

void CatalogGrading() {
    lv::AssetRegistry assets;
    const auto catalog=std::filesystem::path(MINVEX_REVIEW_ASSETS)/"garments";
    using enum lv::GarmentStyle;
    for (const auto preset : {lv::HumanPreset::Female,lv::HumanPreset::Male}) {
        const auto body=lv::MakeHumanModel(preset);
        for (const auto& item : lv::GarmentCatalog()) {
            if (item.Style!=Hoodie && item.Style!=CrewNeckTee && item.Style!=FittedTee &&
                item.Style!=WideLegJeans && item.Style!=GymShorts) {
                continue;
            }
            const bool top=lv::GetGarmentRegion(item.Style)==lv::GarmentRegion::UpperBody;
            lv::GarmentSpec spec;
            spec.Style=item.Style;
            spec.Source=assets.LoadModel(catalog/item.Filename);
            auto renamed=std::make_shared<lv::ModelAsset>(*spec.Source);
            renamed->SourcePath="my-outfit.glb";
            float ease=0, length=0, extension=0;
            for (int size=-1; size<=3; ++size) {
                spec.Fit.Size=static_cast<float>(size);
                const auto model=lv::MakeGarmentModel(body,spec);
                const auto result=lv::MeasureGarment(model);
                const auto& section=top ? result.Chest : result.Hips;
                const auto span=top ? result.SleeveLengthCm : result.InseamCm;
                if (size==2) {
                    auto copy=spec;
                    copy.Source=renamed;
                    const auto moved=lv::MeasureGarment(lv::MakeGarmentModel(body,copy));
                    Check(moved.LengthCm==result.LengthCm && moved.SleeveLengthCm==result.SleeveLengthCm &&
                          moved.InseamCm==result.InseamCm && moved.Chest.EaseCm==result.Chest.EaseCm &&
                          moved.Hips.EaseCm==result.Hips.EaseCm,"renaming a catalog item preserves its cut");
                }
                Check(section.EaseCm && *section.EaseCm>ease && *section.EaseCm<50,
                      "catalog size steps add room at the chest or hips without counting sleeves");
                Check(result.LengthCm && *result.LengthCm>length+.25f && span && *span>extension+.20f,
                      "grading lengthens both the body and the sleeves or inner legs even above XL");
                Check(top ? !result.InseamCm : !result.SleeveLengthCm,"measurements match the garment region");
                const auto& [lo,hi]=model->ModelBounds;
                const float shoulder=body->Human->Measurements.ShoulderWidthCm;
                Check(top ? std::abs(span.value_or(0)-.5f*(100*(hi.X-lo.X)-shoulder))<.01f :
                            Near(result.LengthCm.value_or(0),100*(hi.Y-lo.Y)),
                      "projected lengths agree with the final fitted mesh");
                if (size>=0) {
                    Check(section.EaseCm.value_or(100)-ease<6.f && result.LengthCm.value_or(1000)-length<2.5f,
                          "one catalog grade stays within the intended width and length increments");
                }
                ease=section.EaseCm.value_or(0);
                length=result.LengthCm.value_or(0);
                extension=span.value_or(0);
            }
        }
    }
}
} // namespace

int main() {
    try {
        lv::Scene scene;
        const auto arm=skinning::AddArm(scene);
        scene.SetUserKey(arm,"arm");
        const auto recordingFile=std::filesystem::path(MINVEX_REVIEW_ASSETS)/"RobotArm.mvxreplay.json";
        auto parsed=lv::LoadRobotRecording(recordingFile);
        Check(bool(parsed),"sample recording loads");
        if (!parsed) { throw std::runtime_error(parsed.Error().Message); }
        lv::RobotReplay replay(scene,parsed.Value());
        replay.Seek(.5);
        const auto elbow=lv::FindSkeletonJoint(scene.GetObject(arm).Model->Skeleton,"Elbow");
        Check(Near(scene.GetAnimation(arm).EvaluatePose().LocalTransforms[elbow].Rotation.Z,
            std::sin(17.5f*std::numbers::pi_v<float>/360)),"seek interpolates the recorded local joint angle");
        Check(replay.Sensors()[0]==.2 && !replay.ActiveEvent(),"sensors hold their prior sample and no event is emitted early");
        Check(replay.SeekEvent(1)==arm && replay.Time()==2 && replay.ActiveEvent()==1 && replay.Sensors()[1]==1,
            "event jumps return the associated object and restore its sensor state");
        replay.Seek(100);
        Check(replay.Time()==5,"replay time clamps at the end");
        replay.Seek(0);
        Check(!replay.ActiveEvent() && replay.Sensors()[1]==0,"backward seeking removes later sensor and event states");
        auto invalid=parsed.Value();
        invalid.Samples[1].Time=0;
        Rejects([&]{lv::RobotReplay rejected(scene,invalid);},"duplicate sample times are rejected");
        scene.RemoveObject(arm);
        Rejects([&]{replay.Seek(1);},"removed replay targets reject further seeks");
        Check(replay.Time()==0,"failed replay seeks retain the cursor");
        TemporaryDirectory temporary;
        const auto badFile=temporary.File("invalid.mvxreplay.json");
        Write(badFile,Replace(Read(recordingFile),"\"time\":1","\"time\":true"));
        Check(!lv::LoadRobotRecording(badFile),"a boolean is rejected in a numeric time column");

        const auto wearer=scene.AddModel(lv::MakeHumanModel(lv::HumanPreset::Male));
        lv::GarmentSpec spec;
        spec.Style=lv::GarmentStyle::Hoodie;
        spec.Fit.SimulateCloth=false;
        spec.Fit.Size=-1;
        const auto hoodie=scene.WearGarment(wearer,spec);
        spec.Style=lv::GarmentStyle::WideLegJeans;
        const auto jeans=scene.WearGarment(wearer,spec);
        const std::array outfit{hoodie,jeans};
        const auto review=lv::ReviewOutfit(scene,outfit);
        Check(review.Garments.size()==2 && review.Layers.size()==1 && review.Garments[0].Fit.Requested.Size==-1 &&
            review.Garments[1].Contact.SampleCount>0,"fit review captures both garment reports and their layer comparison");
        lv::DebugDraw overlay;
        lv::DrawFitReview(review,overlay);
        Check(overlay.Lines().size()<=96*2+256,"contact overlay is bounded per garment and layer");
        Rejects([&]{(void)lv::ReviewOutfit(scene,std::array{hoodie,hoodie});},"duplicate outfits are rejected");
        Rejects([&]{(void)lv::ReviewOutfit(scene,outfit,-.1f);},"negative tolerance is rejected");
        const auto before=lv::MeasureGarment(scene.GetObject(hoodie).Model);
        scene.SetHumanMeasurements(wearer,{.ChestCm=112});
        const auto after=lv::MeasureGarment(scene.GetObject(hoodie).Model);
        Check(before.Chest.GarmentCm && after.Chest.GarmentCm && after.Chest.BodyCm==112 &&
              *after.Chest.GarmentCm>*before.Chest.GarmentCm,
              "refitting on the same wearer updates both the resolved body size and the garment cut");
        Measurements(temporary);
        CatalogGrading();
    } catch (const std::exception& error) { Check(false,error.what()); }
    return Finish();
}
