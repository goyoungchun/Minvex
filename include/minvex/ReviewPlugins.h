#pragma once
#include <minvex/FitReview.h>
#include <minvex/Plugin.h>
#include <minvex/RobotReplay.h>

namespace lv {
// Target events by setting ObjectKey to id. Rebind the recording on each Start.
// "seek" is in seconds, "pause" takes 0 or 1. A seek replaces this tick's time advance.
Plugin MakeRobotReplayPlugin(std::string id,RobotRecording recording,
                             std::function<void(const RobotReplay&)> observe={});

// Resolve garment user keys against the current scene on the first tick and on "review".
// The review reference is valid only for the duration of the callback.
Plugin MakeFitReviewPlugin(std::string id,std::vector<std::string> garmentKeys,
                           std::function<void(const FitReview&)> observe,float toleranceMeters=.001f);
} // namespace lv
