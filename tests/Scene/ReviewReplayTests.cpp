#include "TestHarness.h"
#include <minvex/FitReview.h>
#include <minvex/RobotReplay.h>
#include "SkinningScene.h"
#include <numbers>

using namespace test;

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
    } catch (const std::exception& error) { Check(false,error.what()); }
    return Finish();
}
