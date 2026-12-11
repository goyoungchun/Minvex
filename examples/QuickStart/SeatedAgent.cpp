#include "WardrobeScene.h"

#include <minvex/FitReview.h>
#include <minvex/Simulation.h>
#include <minvex/Viewer.h>

#include <cstdio>
#include <numeric>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

template<class T> T Require(lv::Result<T> result) {
    if (!result) { throw std::runtime_error(result.Error().Message); }
    return std::move(result).Value();
}

void Check(bool passed, const char* message) {
    if (!passed) { throw std::runtime_error(message); }
}

constexpr lv::NavigationLayout Grid{18, 12, .5f, {-4.5f, 0, -2.83f}};
constexpr lv::Vec3 Start{-3.25f, 0, 0}, Approach{2.75f, 0, 0};
constexpr std::array<lv::NavigationObstacle, 2> Walls{{{7, 0, 4, 5}, {7, 7, 4, 5}}};
constexpr float BodyRadius = .26f, RequiredClearance = .05f;
constexpr float RouteRadius = BodyRadius + RequiredClearance;
constexpr auto InvalidGoalColor = lv::UiColor{1, .25f, .17f, 1};
enum class Phase { Walking, Turning, Bending, Seated };
struct SeatContact { float MaxDepth = 0; std::size_t TopSamples = 0; };

lv::Bounds Footprint(lv::NavigationObstacle cells, float height) {
    const float x = Grid.Origin.X + cells.X * Grid.CellSize;
    const float z = Grid.Origin.Z + cells.Z * Grid.CellSize;
    return {{x, 0, z}, {x + cells.Width * Grid.CellSize, height, z + cells.Depth * Grid.CellSize}};
}

lv::NavigationObstacle Occupancy(lv::Bounds bounds) {
    const auto cell = [](float p, float origin) { return (p - origin) / Grid.CellSize; };
    const int x = static_cast<int>(std::floor(cell(bounds.Min.X, Grid.Origin.X)));
    const int z = static_cast<int>(std::floor(cell(bounds.Min.Z, Grid.Origin.Z)));
    const int right = static_cast<int>(std::ceil(cell(bounds.Max.X, Grid.Origin.X)));
    const int back = static_cast<int>(std::ceil(cell(bounds.Max.Z, Grid.Origin.Z)));
    return {x, z, right - x, back - z};
}

class Example {
public:
    Example(lv::Scene& scene, const std::filesystem::path& catalog, float size) : scene_(scene) {
        const auto human = lv::MakeHumanModel(lv::HumanPreset::Male);
        walk_ = FindClip(*human, "Walking");
        sit_ = FindClip(*human, "Stand To Sit");
        actor_ = scene_.CreateObject("Agent");
        rig_ = wardrobe::AddBody(scene_, human, lv::HumanPreset::Male, 0);
        scene_.SetParent(rig_.Body, actor_);
        scene_.GetAnimation(rig_.Body).SetLoop(false);

        auto cube = std::make_shared<lv::ModelAsset>();
        cube->ModelBounds = {{-.5f,-.5f,-.5f},{.5f,.5f,.5f}};
        cube->Meshes.push_back({"Box", {{lv::MakeCube(), 0, false}}});
        cube->Parts.push_back({0});
        cube->Materials.emplace_back();
        lv::ValidateModel(*cube);
        cube_ = std::move(cube);
        auto floor = Footprint({0,0,Grid.Width,Grid.Depth},0);
        floor.Min.Y = -.1f;
        floor_ = Box(floor, {.38f,.40f,.43f,1});
        for (std::size_t i = 0; i < Walls.size(); ++i) {
            simulation_.SetObstacle(static_cast<lv::NavigationObstacleId>(i), Walls[i]);
            barriers_[i] = Footprint(Walls[i], 1.1f);
            Box(barriers_[i], {.24f,.37f,.47f,1});
        }

        // Keep the clip's backward movement to the seat. Only Walking removes horizontal root motion.
        SampleSit(Duration(sit_));
        const auto hips = scene_.GetObject(rig_.Body).Animation.Evaluate().Global[rig_.Pelvis].TransformPoint({});
        const float top = hips.Y - .10f;
        const float x = Approach.X + hips.X, z = Approach.Z + hips.Z - .16f;
        seat_ = {{x-.64f,top-.09f,z-.27f},{x+.64f,top,z+.27f}};
        const auto seatCells = Occupancy(seat_);
        simulation_.SetObstacle(static_cast<lv::NavigationObstacleId>(Walls.size()), seatCells);
        barriers_.back() = Footprint(seatCells, .05f);
        Box(seat_, {.63f,.40f,.21f,1});
        for (float offset : {-.50f,.50f}) {
            Box({{x+offset-.06f,0,z-.21f},{x+offset+.06f,top-.09f,z+.21f}}, {.32f,.23f,.17f,1});
        }

        lv::AgentBehavior behavior;
        behavior.States.emplace_back().Action = lv::AgentAction::Move;
        agent_ = simulation_.AddAgent(Start, std::move(behavior),
            {.Radius=RouteRadius, .Speed=1.4f, .TurnSpeed=8, .ArrivalTolerance=.005f});
        scene_.SetTransform(actor_, {Start});
        SampleSit(0);
        lv::AssetRegistry assets;
        constexpr std::array styles{lv::GarmentStyle::WideLegJeans, lv::GarmentStyle::Hoodie};
        for (std::size_t i = 0; i < styles.size(); ++i) {
            lv::GarmentSpec spec;
            spec.Style = styles[i];
            spec.Fit.Size = size;
            spec.Fit.FollowBody = false;
            spec.Fit.FollowPose = true;
            spec.Source = assets.LoadModel(catalog / lv::GarmentSourceFilename(spec.Style));
            garments_[i] = scene_.WearGarment(rig_.Body, spec);
            lv::ClothEnvironment environment;
            environment.GroundHeight = 0.f;
            environment.ShareLayerCorrection = i == 1;
            environment.CollideWithInnerGarments = i == 1;
            environment.Boxes.push_back(seat_);
            scene_.SetClothEnvironment(garments_[i], std::move(environment));
        }
        scene_.SetEnvironmentLighting({.Studio=true});
        lv::Camera camera;
        camera.Position = {3.7f,6.7f,9.2f};
        camera.Target = {.5f,0,0};
        camera.Projection = lv::CameraProjection::Orthographic;
        camera.OrthographicHeight = 6.6f;
        scene_.MainCamera = camera;
        GoTo(Approach);
        if (rejected_) {
            char error[180];
            std::snprintf(error,sizeof(error),"Seat approach blocked by the %.2f m navigation footprint. Clip pelvis offset Z %.3f m, seat front Z %.3f m.",
                          RouteRadius,hips.Z,seat_.Max.Z);
            throw std::runtime_error(error);
        }
    }

    const lv::AgentSnapshot& Agent() const { return simulation_.GetAgent(agent_); }
    double TickSeconds() const { return simulation_.TickSeconds(); }
    Phase GetPhase() const { return phase_; }
    double SitTime() const { return sitTime_; }
    double SitDuration() const { return Duration(sit_); }
    lv::ObjectId Floor() const { return floor_; }
    lv::FitReview Inspect() const { return lv::ReviewOutfit(scene_, garments_); }
    lv::ClothMotion Motion(std::size_t index) const { return scene_.GetClothMotion(garments_.at(index)).value(); }
    SeatContact InspectSeat(std::size_t index) const {
        const auto garment = garments_.at(index);
        const auto surface = scene_.GetClothSurface(garment);
        const auto& indices = scene_.GetObject(garment).Model->Meshes.front().Primitives.front().Geometry.Indices;
        SeatContact contact;
        const auto sample = [&](const std::array<float,3>& p) {
            const auto [x,y,z] = p;
            const float depth = std::min({x-seat_.Min.X,seat_.Max.X-x,y-seat_.Min.Y,seat_.Max.Y-y,
                                          z-seat_.Min.Z,seat_.Max.Z-z});
            contact.MaxDepth = std::max(contact.MaxDepth,depth);
            if (x >= seat_.Min.X && x <= seat_.Max.X && z >= seat_.Min.Z && z <= seat_.Max.Z &&
                y >= seat_.Max.Y-.001f && y <= seat_.Max.Y+.012f) { ++contact.TopSamples; }
        };
        const auto midpoint = [](auto a, auto b) {
            return std::array{std::midpoint(a[0],b[0]),std::midpoint(a[1],b[1]),std::midpoint(a[2],b[2])};
        };
        for (std::size_t i = 0; i < indices.size(); i += 3) {
            const auto a = surface->Vertices.at(indices[i]).Position;
            const auto b = surface->Vertices.at(indices[i+1]).Position;
            const auto c = surface->Vertices.at(indices[i+2]).Position;
            for (const auto& p : {a,b,c,midpoint(a,b),midpoint(b,c),midpoint(c,a),
                   std::array{(a[0]+b[0]+c[0])/3,(a[1]+b[1]+c[1])/3,(a[2]+b[2]+c[2])/3}}) { sample(p); }
        }
        return contact;
    }
    const lv::NavigationGrid& Navigation() const { return simulation_.Grid(); }
    bool Rejected() const { return rejected_.has_value(); }

    void GoTo(lv::Vec3 point) {
        rejected_ = Navigation().Trace(point, point, RouteRadius);
        if (rejected_) { return; }
        seatGoal_ = std::hypot(point.X-Approach.X,point.Z-Approach.Z) < .3f;
        simulation_.SetGoal(agent_, seatGoal_ ? Approach : point);
    }

    void Tick() {
        const double dt = TickSeconds();
        simulation_.Step();
        const auto& agent = Agent();
        if (phase_ == Phase::Walking) { heading_ = agent.Heading; }
        const bool arriving = seatGoal_ && agent.Status == lv::AgentStatus::Arrived;
        if (arriving && phase_ == Phase::Walking) { phase_ = Phase::Turning; }
        if (phase_ == Phase::Turning) {
            const auto turn = static_cast<float>(8 * dt);
            heading_ -= std::clamp(heading_, -turn, turn);
            if (heading_ == 0) { phase_ = Phase::Bending; }
        }

        // Apply simulation movement, sample the pose, then advance cloth on the same fixed tick.
        scene_.SetTransform(actor_, {agent.Position, {0,std::sin(heading_*.5f),0,std::cos(heading_*.5f)}});
        if (phase_ == Phase::Bending || phase_ == Phase::Seated) {
            sitTime_ = std::min(sitTime_ + dt, Duration(sit_));
            SampleSit(sitTime_);
            if (sitTime_ == Duration(sit_)) { phase_ = Phase::Seated; }
        } else if (agent.Speed > .001f) {
            walkTime_ = std::fmod(walkTime_ + dt, Duration(walk_));
            wardrobe::SampleInPlace(scene_, rig_, walk_, walkTime_);
        } else {
            SampleSit(0);
        }
        scene_.UpdateCloth(dt);
    }

    lv::DebugDraw Debug(const std::optional<lv::FitReview>& review) const {
        lv::DebugDraw draw;
        for (auto bounds : barriers_) {
            bounds.Min.Y = .025f;
            bounds.Max.Y = .04f;
            draw.DrawBox(bounds, {.93f,.70f,.29f,1});
        }
        const auto footprint = [&](lv::Vec3 p, float radius, lv::UiColor color) {
            draw.DrawBox({{p.X-radius,.04f,p.Z-radius},{p.X+radius,.065f,p.Z+radius}}, color);
        };
        auto from = Agent().Position;
        footprint(from, RouteRadius, {.43f,1,.79f,1});
        from.Y = .075f;
        for (auto to : simulation_.RemainingPath(agent_)) {
            to.Y = from.Y;
            draw.DrawLine(from, to, {.43f,1,.79f,1});
            from = to;
        }
        const auto blocked = rejected_ ? rejected_ : Agent().Blockage;
        if (blocked) { footprint(blocked->Position, RouteRadius, InvalidGoalColor); }
        if (review) { lv::DrawFitReview(*review, draw); }
        return draw;
    }

    std::string_view Status() const {
        if (rejected_) {
            return rejected_->Kind == lv::NavigationBlockKind::Boundary ? "Goal outside the safe walking area" :
                "Goal rejected: insufficient footprint clearance";
        }
        if (Agent().Status == lv::AgentStatus::Unreachable) { return "No route with the required clearance"; }
        if (phase_ == Phase::Turning) { return "Facing away from the bench"; }
        if (phase_ == Phase::Bending) { return "Sitting down"; }
        if (phase_ == Phase::Seated) {
            return Motion(0).IsSettled() && Motion(1).IsSettled() ? "Seated: cloth settled" : "Seated: cloth moving";
        }
        return "Click the floor to walk or click in front of the bench to sit";
    }

private:
    static std::size_t FindClip(const lv::ModelAsset& model, std::string_view name) {
        const auto clip = std::ranges::find(model.Animations, name, &lv::AnimationClip::Name);
        if (clip == model.Animations.end() || clip->Duration <= 0) {
            throw std::runtime_error("Set MINVEX_HUMAN_ANIMATION_DIR to a local FBX pack containing " + std::string(name) + ".");
        }
        return static_cast<std::size_t>(clip-model.Animations.begin());
    }

    double Duration(std::size_t clip) const { return scene_.GetObject(rig_.Body).Model->Animations.at(clip).Duration; }
    void SampleSit(double time) {
        auto& player = scene_.GetAnimation(rig_.Body);
        if (player.Clip() != sit_) { player.Play(sit_); player.Pause(); }
        player.Seek(time);
        scene_.SetTransform(rig_.Body, rig_.Station);
        std::optional<lv::Bounds> obstacle;
        if (seat_.Max.Y>seat_.Min.Y && (phase_==Phase::Bending || phase_==Phase::Seated)) {
            const auto inverse=scene_.GetWorldTransform(rig_.Body).InverseAffine();
            const auto first=inverse.TransformPoint(seat_.Min);
            obstacle=lv::Bounds{first,first};
            for (float x:{seat_.Min.X,seat_.Max.X}) {
                for (float y:{seat_.Min.Y,seat_.Max.Y}) {
                    for (float z:{seat_.Min.Z,seat_.Max.Z}) {
                        const auto p=inverse.TransformPoint({x,y,z});
                        for (auto k:{&lv::Vec3::X,&lv::Vec3::Y,&lv::Vec3::Z}) {
                            obstacle->Min.*k=std::min(obstacle->Min.*k,p.*k);
                            obstacle->Max.*k=std::max(obstacle->Max.*k,p.*k);
                        }
                    }
                }
            }
        }
        wardrobe::FitHandsToLap(scene_,rig_,obstacle);
    }
    lv::ObjectId Box(lv::Bounds bounds, lv::UiColor color) {
        const auto [min,max] = bounds;
        const auto object = scene_.AddModel(cube_, {{(min.X+max.X)/2,(min.Y+max.Y)/2,(min.Z+max.Z)/2},{},
                                                   {max.X-min.X,max.Y-min.Y,max.Z-min.Z}});
        auto material = cube_->Materials.front();
        material.BaseColor = color;
        scene_.SetMaterial(object, 0, material);
        return object;
    }

    lv::Scene& scene_;
    lv::Simulation simulation_{lv::NavigationGrid{Grid}};
    lv::SimulationAgentId agent_{};
    lv::ModelHandle cube_;
    lv::ObjectId actor_{}, floor_{};
    wardrobe::BodyRig rig_{};
    std::array<lv::Bounds, Walls.size()+1> barriers_{};
    lv::Bounds seat_{};
    std::array<lv::ObjectId, 2> garments_{};
    std::optional<lv::NavigationBlock> rejected_;
    std::size_t walk_{}, sit_{};
    Phase phase_ = Phase::Walking;
    bool seatGoal_ = false;
    float heading_ = 0;
    double walkTime_ = 0, sitTime_ = 0;
};

bool Record(const Example& example, const char* size, const char* phase, double elapsed) {
    constexpr float MaxBodyDepthMm = 20.f;
    const auto review = example.Inspect();
    const auto crossings = review.Layers.at(0).Contact.CrossingCount;
    bool passed = crossings == 0;
    for (std::size_t i = 0; i < review.Garments.size(); ++i) {
        const auto& contact = review.Garments[i].Contact;
        const auto fit = review.Garments[i].Fit;
        const auto worst = std::ranges::max_element(contact.Penetrations, {}, &lv::GarmentPenetration::Depth);
        const auto motion = example.Motion(i);
        const auto seat = example.InspectSeat(i);
        const float depth = contact.MaxDepth * 1000;
        std::printf("%s,%s,%.3f,%s,%zu,%zu,%.3f,%zu,%.3f,%zu,%.4f,%.4f,%s,",
            size,phase,elapsed,i == 0 ? "jeans" : "hoodie",contact.SampleCount,contact.Penetrations.size(),
            depth,crossings,seat.MaxDepth*1000,seat.TopSamples,motion.PeakSpeed,
            motion.SlowSeconds,motion.IsSettled() ? "true" : "false");
        if (worst == contact.Penetrations.end()) { std::puts(",,,"); }
        else { std::printf("%u,%.5f,%.5f,%.5f\n",worst->Triangle,worst->Position.X,worst->Position.Y,worst->Position.Z); }
        passed &= !fit.BodyAdapted && fit.Requested.FollowPose == true && contact.SampleCount > 0 &&
                  std::isfinite(depth) && depth <= MaxBodyDepthMm && seat.MaxDepth <= .001f;
        if (example.GetPhase() == Phase::Seated) {
            passed &= motion.IsSettled() && (i != 0 || seat.TopSamples > 0);
        }
    }
    return passed;
}

void Exercise(const std::filesystem::path& catalog) {
    bool passed = true;
    std::puts("size,phase,elapsed_seconds,garment,samples,penetrations,body_max_mm,layer_crossings,seat_max_mm,seat_top_samples,peak_speed_mps,slow_seconds,settled,triangle,world_x,world_y,world_z");
    for (const float size : {-1.f, 1.f}) {
        lv::Scene scene;
        Example example(scene, catalog, size);
        const char* label = size < 0 ? "S" : "L";
        const auto path = example.Navigation().FindPath(Start, Approach, RouteRadius);
        Check(path.Status == lv::NavigationPathStatus::Found && path.Waypoints.size() == 1,
              "The 1 m passage did not clear a .26 m footprint with .05 m additional clearance.");
        const auto goal = example.Agent().Goal;
        example.GoTo({0,0,-1});
        Check(example.Rejected() && goal && example.Agent().Goal &&
              example.Agent().Goal->X == goal->X && example.Agent().Goal->Z == goal->Z,
              "A rejected floor click discarded the active destination.");
        example.GoTo(Approach);
        bool walked = false, bent = false;
        int tick = 0;
        for (; tick < 720 && example.GetPhase() != Phase::Seated;) {
            ++tick;
            const auto from = example.Agent().Position;
            example.Tick();
            Check(!example.Navigation().Trace(from, example.Agent().Position, RouteRadius),
                  "A movement segment did not maintain the required clearance.");
            if (!walked && tick >= 45 && example.Agent().Speed > .001f) {
                passed &= Record(example, label, "walking", tick*example.TickSeconds());
                walked = true;
            }
            if (!bent && example.GetPhase() == Phase::Bending && example.SitTime() >= .60 * example.SitDuration()) {
                passed &= Record(example, label, "bending", tick*example.TickSeconds());
                bent = true;
            }
        }
        Check(walked && bent && example.GetPhase() == Phase::Seated, "The agent did not finish the walk and seat transition.");
        for (int hold = 0; hold < 180 && !(example.Motion(0).IsSettled() && example.Motion(1).IsSettled()); ++hold) {
            example.Tick();
            ++tick;
        }
        passed &= Record(example, label, "seated", tick*example.TickSeconds());
    }
    Check(passed, "Fit quality gate failed. Required: body depth <= 20 mm, zero layer crossings, seat depth <= 1 mm, seat support and settled cloth.");
}

int Run(const std::filesystem::path& executable, bool exercise) {
    const auto catalog = wardrobe::SourceDirectory(executable);
    Check(!catalog.empty(), "Minvex garment catalog is missing.");
    if (exercise) { Exercise(catalog); return 0; }

    lv::ViewerOptions options;
    options.Title = "Minvex Seated Agent";
    options.AutoFrame = options.EnableDefaultInput = false;
    lv::Viewer viewer(options);
    Example example(viewer.GetScene(), catalog, -1);
    lv::UiElement status;
    status.Layout = {16,16,630,40};
    status.BlocksInput = false;
    const auto label = Require(viewer.GetUi().Add(status));
    double lag = 0;
    bool paused = false;
    std::optional<lv::FitReview> review;
    lv::ViewerRunOptions run;
    run.AdvanceAnimations = run.AdvanceCloth = false;
    run.OnInput = [&](lv::Viewer&, const lv::ViewerInputEvent& event) {
        if (event.Type == lv::ViewerInputType::KeyDown && event.Key == lv::ViewerKey::Space) {
            paused = !paused;
            lag = 0;
            review = paused ? std::optional{example.Inspect()} : std::nullopt;
            return true;
        }
        if (event.Type != lv::ViewerInputType::MouseDown || event.Button != lv::ViewerMouseButton::Left ||
            paused || example.GetPhase() != Phase::Walking) { return false; }
        const auto hit = Require(viewer.PickSurface(event.X,event.Y,example.Floor()));
        if (!hit) { return false; }
        example.GoTo(hit->Position);
        return true;
    };
    run.OnFrame = [&](lv::Viewer&, const lv::ViewerFrameInfo& frame) {
        if (!paused) { lag += std::clamp(frame.DeltaTimeSeconds,0.0,.10); }
        while (lag >= example.TickSeconds()) {
            example.Tick();
            lag -= example.TickSeconds();
        }
        if (!review && example.GetPhase() == Phase::Seated && example.Motion(0).IsSettled() &&
            example.Motion(1).IsSettled()) { review = example.Inspect(); }
        Require(viewer.SetDebugDraw(example.Debug(review)));
        Require(viewer.GetUi().SetRuntimeText(label, paused ? "Contact inspection paused | Space to resume" :
                                              std::string(example.Status()) + " | Space to inspect"));
    };
    Require(viewer.Run(run));
    return 0;
}
} // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    try {
        const bool exercise = argc == 2 && std::filesystem::path(argv[1]) == "--exercise";
        if (argc > 1 && !exercise) { throw std::invalid_argument("Usage: minvex_seated_agent [--exercise]"); }
        return Run(argv[0],exercise);
    } catch (const std::exception& e) {
        std::fprintf(stderr,"%s\n",e.what());
        return 1;
    }
}
