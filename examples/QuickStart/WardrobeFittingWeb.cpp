#include "WardrobeFittingScene.h"
#include <minvex/WebScene.h>

#include <json.hpp>

namespace {
using Json=nlohmann::json;
using wardrobe_fitting::FittingScene;

lv::Error Invalid(const char* message) {
    return {lv::ErrorCode::InvalidArgument,message,{},{}};
}

unsigned Index(const Json& value) {
    if (!value.is_number_unsigned() || value.get<std::uint64_t>()>255) {
        throw std::invalid_argument("Expected a non-negative option index.");
    }
    return value.get<unsigned>();
}
}

lv::WebSceneCallbacks lv::CreateWebSceneCallbacks() {
    auto fitting=std::make_shared<std::optional<FittingScene>>();
    WebSceneCallbacks callbacks;
    callbacks.OnInitialize=[fitting](Scene& scene) {
        const std::filesystem::path motions="/minvex/wardrobe/motions";
        const auto pack=std::filesystem::is_directory(motions) ? LoadHumanAnimationPack(motions) : HumanAnimationPackHandle{};
        fitting->emplace(scene,MINVEX_WARDROBE_GARMENTS,false,bool(pack),pack);
    };
    callbacks.AdvanceAnimations=false;
    callbacks.AdvanceCloth=false;
    callbacks.OnFrame=[fitting](Scene&,const ViewerFrameInfo& frame) { fitting->value().Tick(frame.DeltaTimeSeconds); };
    callbacks.OnCommand=[fitting](Scene&,std::string_view name,std::string_view payload) {
        auto& controller=fitting->value();
        try {
            if (name=="togglePlayback") { controller.TogglePlayback(); }
            else if (name=="body") { controller.SelectBody(Index(Json::parse(payload))); }
            else if (name=="motion") { controller.SelectMotion(Index(Json::parse(payload))); }
            else if (name=="garment") {
                const auto selection=Json::parse(payload);
                if (!selection.is_array() || selection.size()!=2) { throw std::invalid_argument("Expected [slot, option]."); }
                controller.SelectGarment(Index(selection[0]),Index(selection[1]));
            } else if (name=="precise") { controller.SetPrecise(Json::parse(payload).get<bool>()); }
            else { return Result<void>::Failure(Invalid("Unknown wardrobe command.")); }
        } catch (const Json::exception& error) {
            return Result<void>::Failure(Invalid(error.what()));
        } catch (const std::invalid_argument& error) {
            return Result<void>::Failure(Invalid(error.what()));
        }
        return Result<void>::Success();
    };
    callbacks.OnQuery=[fitting](const Scene& scene,std::string_view name) {
        const auto& controller=fitting->value();
        Json result;
        if (name=="controls") {
            result={{"bodies",{"여성","남성"}},{"motions",wardrobe_fitting::MotionLabels},{"garments",Json::array()}};
            for (std::size_t slot=0;slot<wardrobe_fitting::Choices.size();++slot) {
                Json labels=Json::array();
                for (const auto& option:wardrobe_fitting::Choices[slot]) { labels.push_back(option.Label); }
                result["garments"].push_back({{"label",wardrobe_fitting::SlotNames[slot]},{"options",std::move(labels)}});
            }
        } else if (name=="state") {
            const auto& player=scene.GetObject(controller.Wearer()).Animation;
            result={{"body",controller.Preset()},{"motion",controller.Motion()},{"garments",controller.Selections()},
                    {"playing",controller.Playing()},{"ended",controller.Ended()},{"precise",controller.Precise()},
                    {"authoredSitting",controller.AuthoredSitting()[controller.Preset()]},
                    {"time",player.Time()},{"handGoals",player.IKTargets().size()}};
        } else if (name=="handContact") {
            const auto wearer=controller.Wearer();
            const auto& skeleton=scene.GetObject(wearer).Model->Skeleton;
            const wardrobe::LapContact lap(scene,wearer,scene.EvaluatePose(wearer));
            result=Json::array();
            for (const bool left:{true,false}) {
                const auto hand=FindSkeletonJoint(skeleton,left ? "Palm.L" : "Palm.R");
                const auto hip=FindSkeletonJoint(skeleton,left ? "Hip.L" : "Hip.R");
                bool fabric=false;
                const auto error=lap.Lift(hand,hip,0,0,&fabric);
                result.push_back({{"fabric",fabric},{"errorMeters",error ? Json(*error) : Json(nullptr)}});
            }
        } else {
            return Result<std::string>::Failure(Invalid("Unknown wardrobe query."));
        }
        return Result<std::string>::Success(result.dump());
    };
    return callbacks;
}
