#include <minvex/Scene.h>
#include "core/HeelStance.h"
#include "ParticleColliders.h"
#include <algorithm>
#include <cmath>

namespace lv {
namespace {

float Ramp(float a,float b,float x) {
    const float t=std::clamp((x-a)/(b-a),0.f,1.f);
    return t*t*(3-2*t);
}

// Remove only the tilt of a planted shoe. Transporting its up vector to
// vertical preserves heading even if the character turns through 180 degrees.
Mat4 LevelFoot(Mat4 frame,float weight,Vec3 up={0,1,0}) {
    auto& m=frame.Elements;
    m[12]=m[13]=m[14]=0;
    if (weight==0) { return frame; }
    const auto axis=Vec3{m[5]*up.Z-m[6]*up.Y,m[6]*up.X-m[4]*up.Z,m[4]*up.Y-m[5]*up.X};
    const float sine=std::hypot(axis.X,axis.Y,axis.Z);
    const float cosine=m[4]*up.X+m[5]*up.Y+m[6]*up.Z;
    if (sine<1e-7f) {
        if (cosine>=0) { return frame; }
        const float length=std::hypot(m[0],m[1],m[2]);
        const float half=.5f*weight*std::acos(-1.f);
        const float scale=std::sin(half)/length;
        return Mat4::Rotation({m[0]*scale,m[1]*scale,m[2]*scale,std::cos(half)})*frame;
    }
    const auto half=.5f*weight*std::atan2(sine,cosine);
    const auto scale=std::sin(half)/sine;
    return Mat4::Rotation({axis.X*scale,axis.Y*scale,axis.Z*scale,std::cos(half)})*frame;
}

float SoleSupport(const Bounds& box,Vec3 normal,const Mat4& frame) {
    const auto& m=frame.Elements;
    const auto along=[&](int i) { return m[i]*normal.X+m[i+1]*normal.Y+m[i+2]*normal.Z; };
    return -std::min(along(0)*box.Min.X,along(0)*box.Max.X)
           -std::min(along(4)*box.Min.Y,along(4)*box.Max.Y)
           -std::min(along(8)*box.Min.Z,along(8)*box.Max.Z);
}

struct GroundPatch { Vec3 Position,Normal; };
struct HeelGround {
    const detail::ParticleColliders& Collider;
    Mat4 World, Local;

    std::optional<GroundPatch> Sample(Vec3 point,float range) const {
        const auto center=World.TransformPoint(point);
        const auto& w=World.Elements;
        const float reach=range*std::hypot(w[4],w[5],w[6]);
        const Vec3 start{center.X,center.Y+reach,center.Z};
        const Vec3 end{center.X,center.Y-reach,center.Z};
        const auto hit=Collider.Trace(start,end,ParticleColliderSource::Scene,~0u,nullptr,.57f);
        if (!hit) { return {}; }
        const auto [x,y,z]=hit->Normal;
        // World normal to local normal uses the transpose of the world linear transform.
        Vec3 normal{x*w[0]+y*w[1]+z*w[2],x*w[4]+y*w[5]+z*w[6],x*w[8]+y*w[9]+z*w[10]};
        const float length=std::hypot(normal.X,normal.Y,normal.Z);
        if (normal.Y<.35f*length) { return {}; }
        return GroundPatch{Local.TransformPoint({center.X,std::lerp(start.Y,end.Y,hit->Fraction),center.Z}),
                           {normal.X/length,normal.Y/length,normal.Z/length}};
    }
};

// The clip, hand constraints and saved poses are all barefoot inputs. Solve
// once here, before the wearer, sockets and garments share the final pose.
EvaluatedPose FitHeeledPose(const SkeletonAsset& skeleton,const PoseBuffer& input,const GarmentData& heels,
                           const HeelGround& ground) {
    auto pose=ComposePose(skeleton,input);
    const auto rest=ComposePose(skeleton,ReferencePoseBuffer(skeleton));
    const auto joint=[&](const char* name){return FindSkeletonJoint(skeleton,name);};
    const std::array hips{joint("Hip.L"),joint("Hip.R")},knees{joint("Shin.L"),joint("Shin.R")};
    const std::array feet{joint("Foot.L"),joint("Foot.R")},toes{joint("Toes.L"),joint("Toes.R")};
    const auto at=[&](JointId j){return pose.Global[j].TransformPoint({});};
    const auto bind=[&](JointId j){return rest.Global[j].TransformPoint({});};
    const auto uniform=[&](JointId j) {
        const auto s=(input.Channels[j]&PoseChannels::Scale)==PoseChannels::None ?
            skeleton.Joints[j].ReferenceLocal.Scale : input.LocalTransforms[j].Scale;
        return s.X>0 && std::abs(s.Y-s.X)<=s.X*1e-5f && std::abs(s.Z-s.X)<=s.X*1e-5f;
    };
    const auto hasLength=[&](JointId j) {
        const auto& m=pose.Local[j].Elements;
        return std::hypot(m[12],m[13],m[14])>1e-8f;
    };
    // A single raised knee is a step. Both thighs folding and a low pelvis
    // gradually transfer the lift from the root to the legs.
    float seated=1;
    for (unsigned i=0;i<2;++i) {
        const auto h=hips[i],k=knees[i],f=feet[i];
        const auto& joints=skeleton.Joints;
        if (joints[f].Parent!=k || joints[k].Parent!=h || !joints[h].Editable ||
            !joints[k].Editable || !joints[f].Editable || !uniform(h) || !uniform(k) ||
            !hasLength(k) || !hasLength(f)) {
            detail::ArticulateHeeledFeet(pose,skeleton,heels.HeelLiftMeters);
            return pose;
        }
        const float thigh=std::max(.001f,bind(h).Y-bind(k).Y);
        const float fold=1-(at(h).Y-at(k).Y)/thigh;
        const float drop=(bind(h).Y-at(h).Y)/thigh;
        seated=std::min(seated,Ramp(.18f,.80f,fold)*Ramp(.12f,.64f,drop));
    }
    float lift=(1-seated)*heels.HeelLiftMeters;
    float lowestLift=-std::numeric_limits<float>::infinity(),highestLift=std::numeric_limits<float>::infinity();
    std::array<TwoBoneIKTarget,2> goals;
    std::array<Mat4,2> frames;
    for (unsigned i=0;i<2;++i) {
        const auto f=feet[i];
        const auto& shoe=heels.Heels[i];
        const auto& [lo,hi]=shoe.Extents;
        const float length=std::max(.01f,hi.Z-lo.Z);
        auto ankle=at(f);
        const float rise=ankle.Y-bind(f).Y;
        const auto footFrame=pose.Global[f]*rest.Global[f].InverseAffine();
        const auto heading=LevelFoot(footFrame,1);
        std::array<GroundPatch,7> patches;
        unsigned count=0;
        if (!ground.Collider.Empty()) {
            const float middleX=.5f*(lo.X+hi.X),middleZ=.5f*(lo.Z+hi.Z);
            for (const float z:{lo.Z,middleZ,hi.Z}) {
                for (const float x:{lo.X,middleX,hi.X}) {
                    if (x!=middleX && z==middleZ) { continue; }
                    const auto offset=heading.TransformPoint({x,0,z});
                    const auto patch=ground.Sample({ankle.X+offset.X,0,ankle.Z+offset.Z},1.30f*length);
                    if (patch) { patches[count++]=*patch; }
                }
            }
        }
        Vec3 up{0,1,0};
        bool sameSurface=count>0;
        for (unsigned j=1;j<count;++j) {
            const auto& first=patches[0];
            const auto& other=patches[j];
            const auto departure=detail::ParticleDot(first.Normal,detail::ParticleSubtract(other.Position,first.Position));
            if (std::abs(departure)>.008f || detail::ParticleDot(first.Normal,other.Normal)<.94f) {
                sameSurface=false;
                break;
            }
        }
        if (sameSurface) { up=patches[0].Normal; }
        float terrainRise=0;
        for (unsigned j=0;j<count;++j) {
            const auto& patch=patches[j];
            const float y=sameSurface ?
                patch.Position.Y-(up.X*(ankle.X-patch.Position.X)+up.Z*(ankle.Z-patch.Position.Z))/up.Y :
                patch.Position.Y;
            terrainRise=std::max(terrainRise,y);
        }
        const float plant=1-Ramp((.06f+.28f*seated)*length,(.25f+.30f*seated)*length,rise-terrainRise);
        frames[i]=LevelFoot(footFrame,plant,up);
        float floor=SoleSupport(shoe.Extents,{0,1,0},frames[i]);
        if (count) {
            floor=-std::numeric_limits<float>::infinity();
            for (unsigned j=0;j<count;++j) {
                const auto& patch=patches[j];
                const auto normal=sameSurface ? up : Vec3{0,1,0};
                const auto origin=detail::ParticleSubtract(patch.Position,{ankle.X,0,ankle.Z});
                floor=std::max(floor,(detail::ParticleDot(origin,normal)+SoleSupport(shoe.Extents,normal,frames[i]))/normal.Y);
            }
        }
        ankle.Y=std::max(floor,std::lerp(ankle.Y+lift,floor,plant));
        if (count && plant>.9f) {
            // An upper and a lower tread may need different ankle heights.
            // Move the pelvis only enough to keep the planted targets in reach.
            const auto hip=at(hips[i]),knee=at(knees[i]),foot=at(f);
            const auto lengthOf=[](Vec3 a,Vec3 b){return std::hypot(a.X-b.X,a.Y-b.Y,a.Z-b.Z);};
            const float reach=lengthOf(hip,knee)+lengthOf(knee,foot);
            const float horizontal=std::hypot(ankle.X-hip.X,ankle.Z-hip.Z);
            if (horizontal<reach) {
                const float vertical=std::sqrt((reach-horizontal)*(reach+horizontal));
                lowestLift=std::max(lowestLift,ankle.Y-hip.Y-vertical);
                highestLift=std::min(highestLift,ankle.Y-hip.Y+vertical);
            }
        }
        goals[i]={hips[i],knees[i],f,ankle,std::nullopt,1,false};
    }
    if (lowestLift<=highestLift) { lift=std::lerp(lift,std::clamp(lift,lowestLift,highestLift),1-seated); }
    for (auto& goal:goals) { goal.Target.Y-=lift; }
    pose=ComposePose(skeleton,SolveTwoBoneIK(skeleton,input,goals));
    std::array<Mat4,2> ankles,balls;
    for (unsigned i=0;i<2;++i) {
        const auto f=feet[i],t=toes[i];
        const float pitch=heels.Heels[i].PitchRadians;
        const auto a=bind(f);
        const auto frame=Mat4::Translation(at(f))*frames[i]*Mat4::RotationX(pitch)*Mat4::Translation({-a.X,-a.Y,-a.Z});
        const float extend=detail::HeelExtension*std::clamp(pitch/detail::HeelPitch,0.f,1.f);
        const auto ball=frame*detail::RotateFootAt(bind(t),extend);
        ankles[i]=frame*rest.Global[f]*pose.Global[f].InverseAffine();
        balls[i]=ball*rest.Global[t]*pose.Global[t].InverseAffine();
    }
    detail::ApplyHeelTransforms(pose,skeleton,lift,feet,toes,ankles,balls);
    return pose;
}
} // namespace

const GarmentData* Scene::WornHeels(const SceneObject& wearer, PoseCache* cache) const {
    if (!wearer.Model || wearer.Model->Skins.empty() || wearer.Model->Garment || wearer.LeaderPose) { return nullptr; }
    // An evaluation can cover thousands of skinned instances. Index visible shoes
    // once, keeping the first in creation order. No index survives a scene edit.
    if (!cache || !cache->Heels) {
        if (cache) { cache->Heels.emplace(); }
        for (const auto id : order_) {
            const auto& child = GetObject(id);
            if (!child.Visible || !child.Parent || !child.Model || !child.Model->Garment ||
                child.Model->Garment->Spec.Style != GarmentStyle::HighHeel) { continue; }
            if (const auto parent = GarmentWearer(child)) {
                if (cache) { cache->Heels->try_emplace(parent, child.Model->Garment.get()); }
                else if (parent == wearer.Id) { return child.Model->Garment.get(); }
            }
        }
    }
    if (cache) {
        const auto found = cache->Heels->find(wearer.Id);
        if (found != cache->Heels->end()) { return found->second; }
    }
    return nullptr;
}

void Scene::ValidateLeaderBinding(ObjectId id, const SkeletonBinding& binding) const {
    const auto& object = GetObject(id);
    const auto validate = [](const SkeletonBinding& follower, const SkeletonBinding& leader) {
        for (auto bone : follower.ModelToShared) {
            if (bone != NoJoint && (bone >= leader.SharedToModel.size() || leader.SharedToModel[bone] == NoJoint)) {
                throw std::invalid_argument("Replacement leader is missing a follower bone.");
            }
        }
    };
    if (object.LeaderPose) { validate(binding, GetObject(object.LeaderPose).SkeletonMap); }
    for (const auto& [otherId, other] : objects_) { (void)otherId; if (other.LeaderPose == id) { validate(other.SkeletonMap, binding); } }
}
void Scene::SetSharedSkeleton(ObjectId id, SharedSkeletonHandle skeleton) {
    const auto& object = GetObject(id);
    if (!object.Model) { throw std::invalid_argument("Shared Skeleton requires a model instance."); }
    if (skeleton && object.Model->Garment) { throw std::invalid_argument("A fitted garment uses its wearer's skeleton."); }
    if (skeleton == object.SharedSkeleton) { return; }
    if (object.LeaderPose) { throw std::invalid_argument("Clear Leader Pose before changing Shared Skeleton."); }
    for (const auto& [otherId, other] : objects_) {
        (void)otherId;
        if (other.LeaderPose == id) { throw std::invalid_argument("Clear followers before changing Shared Skeleton."); }
        if (other.Parent != id || other.AttachmentSocket.empty()) { continue; }
        bool found = false;
        for (const auto& socket : object.Sockets) { found |= socket.Name == other.AttachmentSocket; }
        if (skeleton) { for (const auto& socket : skeleton->Sockets()) { found |= socket.Name == other.AttachmentSocket; } }
        if (!found) { throw std::invalid_argument("Shared Skeleton change would orphan a socket attachment."); }
    }
    auto binding = skeleton ? BindSkeleton(*skeleton, object.Model->Skeleton) : SkeletonBinding{};
    auto& target = objects_.at(id); target.SharedSkeleton = std::move(skeleton); target.SkeletonMap = std::move(binding);
}

void Scene::SetLeaderPose(ObjectId follower, ObjectId leader) {
    const auto& object = GetObject(follower);
    if (leader) {
        const auto& source = GetObject(leader);
        if ((object.Model && object.Model->Garment) || (source.Model && source.Model->Garment)) {
            throw std::invalid_argument("A fitted garment follows its human parent.");
        }
        if (!object.Model || !source.Model || !object.SharedSkeleton || object.SharedSkeleton != source.SharedSkeleton) {
            throw std::invalid_argument("Leader and follower require the same Shared Skeleton handle.");
        }
        for (auto current = leader; current; current = GetObject(current).LeaderPose) {
            if (current == follower) { throw std::invalid_argument("Leader Pose cannot create a cycle."); }
        }
        for (auto bone : object.SkeletonMap.ModelToShared) {
            if (bone != NoJoint && source.SkeletonMap.SharedToModel.at(bone) == NoJoint) {
                throw std::invalid_argument("Leader is missing a follower bone.");
            }
        }
    }
    objects_.at(follower).LeaderPose = leader;
    objects_.at(follower).Animation.ClearAnimationEventQueue();
}

std::shared_ptr<const EvaluatedPose> Scene::ResolvePose(ObjectId id, PoseCache& evaluation) const {
    auto& cache = evaluation.Poses;
    const auto& requested = GetObject(id);
    if (const auto wearer = GarmentWearer(requested); wearer && !requested.Model->Skins.empty()) {
        if (const auto world=HandbagWorld(id)) {
            if (const auto it=cache.find(id);it!=cache.end()) { return it->second; }
            auto pose=std::make_shared<EvaluatedPose>(*ResolvePose(wearer,evaluation));
            const auto& skin=requested.Model->Skins.front();
            const auto bone=requested.Model->Meshes.front().Primitives.front().Geometry.Vertices.front().Joints[0];
            pose->Global[skin.Joints[bone]]=GetWorldTransform(id).InverseAffine()*(*world)*skin.InverseBindMatrices[bone].InverseAffine();
            cache.emplace(id,pose);
            return pose;
        }
        return ResolvePose(wearer,evaluation);
    }
    std::vector<ObjectId> chain;
    for (auto current = id; current && !cache.contains(current); current = GetObject(current).LeaderPose) { chain.push_back(current); }
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        const auto& object = GetObject(*it);
        if (!object.Model || object.Animation.Model() != object.Model) { throw std::invalid_argument("Scene pose requires its original model-bound player."); }
        if (!object.LeaderPose) {
            const auto* heels=WornHeels(object,&evaluation);
            const auto& player = object.Animation;
            std::shared_ptr<const EvaluatedPose> pose;
            if (heels) {
                if (!heelGround_) { heelGround_=std::make_unique<detail::ParticleColliders>(); }
                if (!evaluation.GroundPrepared) {
                    heelGround_->PrepareGround(*this);
                    evaluation.GroundPrepared = true;
                }
                const auto world=GetWorldTransform(object.Id);
                const HeelGround ground{*heelGround_,world,world.InverseAffine()};
                pose=std::make_shared<EvaluatedPose>(FitHeeledPose(object.Model->Skeleton,player.EvaluatePose(),*heels,ground));
            } else if (!player.Tree() && !player.Blend() && !player.Additive() && player.Overrides().Joints.empty() &&
                       player.IKTargets().empty() && !player.GetFullBodyIK()) {
                // A plain clip (or rest pose) depends only on the immutable model,
                // clip and exact time. Morph weights and event queues stay per player.
                const PoseCache::Sample key{object.Model.get(),player.Clip(),player.Time()};
                auto& sample = evaluation.Samples[key];
                if (!sample) { sample = std::make_shared<EvaluatedPose>(player.Evaluate()); }
                pose = sample;
            } else { pose=std::make_shared<EvaluatedPose>(player.Evaluate()); }
            cache.emplace(*it,std::move(pose));
            continue;
        }
        const auto& leader = GetObject(object.LeaderPose);
        if (object.Model == leader.Model) { cache.emplace(*it, cache.at(leader.Id)); continue; }
        const auto& source = *cache.at(leader.Id);
        const auto& skeleton = object.Model->Skeleton;
        auto pose = ComposePose(skeleton, ReferencePoseBuffer(skeleton));
        std::vector<bool> visited(skeleton.Joints.size(), false);
        for (std::size_t i = 0; i < skeleton.Joints.size(); ++i) {
            std::vector<JointId> nodes; auto current = static_cast<JointId>(i);
            while (current != NoJoint && !visited[current]) { nodes.push_back(current); current = skeleton.Joints[current].Parent; }
            auto parent = current == NoJoint ? Mat4::Identity() : pose.Global[current];
            for (auto node = nodes.rbegin(); node != nodes.rend(); ++node) {
                const auto bone = object.SkeletonMap.ModelToShared.at(*node);
                if (bone == NoJoint) { pose.Global[*node] = parent * pose.Local[*node]; }
                else {
                    pose.Global[*node] = source.Global.at(leader.SkeletonMap.SharedToModel.at(bone));
                    pose.Local[*node] = parent.InverseAffine() * pose.Global[*node];
                }
                (void)pose.Global[*node].NormalMatrix(); parent = pose.Global[*node]; visited[*node] = true;
            }
        }
        cache.emplace(*it, std::make_shared<EvaluatedPose>(std::move(pose)));
    }
    return cache.at(id);
}
} // namespace lv
