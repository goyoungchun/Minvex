#include "TestHarness.h"
#include <minvex/Scene.h>
#include <limits>

void TestTwoBoneIK() {
    using namespace test;
    using namespace lv;
    auto model=std::make_shared<ModelAsset>();
    auto& sk=model->Skeleton;
    sk.Joints.resize(4);
    // Non-topological order, rotated and translated parent.
    sk.Joints[0].Parent=1;
    sk.Joints[1].Parent=2;
    sk.Joints[2].Parent=3;
    sk.Joints[0].ReferenceLocal.Position={1,0,0};
    sk.Joints[1].ReferenceLocal.Position={1,0,0};
    sk.Joints[3].ReferenceLocal={{3,0,0},{0,0,.70710678f,.70710678f}};
    const auto initial=ReferencePoseBuffer(sk);
    const auto solve=[&](TwoBoneIKTarget goal) {
        return ComposePose(sk,SolveTwoBoneIK(sk,initial,std::span(&goal,1)));
    };
    const auto distance=[](Vec3 p,Vec3 q){return std::hypot(p.X-q.X,p.Y-q.Y,p.Z-q.Z);};
    TwoBoneIKTarget goal{2,1,0,{3,1,0},Vec3{4,1,0}};
    auto fitted=solve(goal);
    const auto elbow=fitted.Global[1].TransformPoint({});
    Check(Near(distance(fitted.Global[0].TransformPoint({}),goal.Target),0) && elbow.X>3.8f &&
          Near(distance(elbow,goal.Target),1) && Near(distance(elbow,{3,0,0}),1),
          "IK reaches a model-space target on the guided side without changing segment lengths");
    Check(Near(fitted.Global[0].Elements[1],1),"IK preserves the original tip orientation");
    goal.Pole=Vec3{2,1,0};
    Check(solve(goal).Global[1].Elements[12]<2.2f,"changing the pole changes the bend side");
    goal.Weight=0;
    Check(SolveTwoBoneIK(sk,initial,std::span(&goal,1)).Channels==initial.Channels,"zero IK weight leaves sparse channels untouched");
    goal.Weight=.5f;
    const auto halfway=solve(goal).Global[0].TransformPoint({});
    Check(halfway.Y>1 && halfway.Y<2,"IK weights blend local rotations");
    goal.Weight=1;
    goal.PreserveTipRotation=false;
    const auto freeTip=SolveTwoBoneIK(sk,initial,std::span(&goal,1));
    Check(freeTip.Channels[0]==PoseChannels::None &&
          Near(distance(ComposePose(sk,freeTip).Global[0].TransformPoint({}),goal.Target),0),
          "a free tip follows its parent rotation without authoring a local channel");
    goal.PreserveTipRotation=true;
    auto second=goal;
    second.Target={3.5f,.25f,0};
    const auto ordered=ComposePose(sk,SolveTwoBoneIK(sk,initial,std::array{goal,second}));
    Check(Near(distance(ordered.Global[0].TransformPoint({}),second.Target),0),
          "overlapping goals use declaration order");
    auto scaled=initial;
    scaled.Channels[2]=PoseChannels::Scale;
    scaled.LocalTransforms[2].Scale={2,2,2};
    const auto scaledPose=ComposePose(sk,SolveTwoBoneIK(sk,scaled,std::span(&goal,1)));
    Check(Near(distance(scaledPose.Global[0].TransformPoint({}),goal.Target),0) &&
          Near(distance(scaledPose.Global[1].TransformPoint({}),goal.Target),2),
          "IK respects uniform scale on the chain");
    scaled.LocalTransforms[2].Scale.Y=1;
    Rejects([&]{(void)SolveTwoBoneIK(sk,scaled,std::span(&goal,1));},"nonuniform chain scale rejected");
    goal.Pole.reset();
    goal.Target={3,-5,0};
    Check(Near(solve(goal).Global[0].Elements[13],-2),"opposite unreachable target clamps at full extension");
    goal.Target={3,0,0};
    Check(Near(distance(solve(goal).Global[0].TransformPoint({}),goal.Target),0),"equal length limbs can fold to the root");
    auto shorter=initial;
    shorter.Channels[0]=PoseChannels::Translation;
    shorter.LocalTransforms[0].Position={.25f,0,0};
    const auto folded=ComposePose(sk,SolveTwoBoneIK(sk,shorter,std::span(&goal,1)));
    Check(Near(distance(folded.Global[0].TransformPoint({}),goal.Target),.75f),"inner reach clamps unequal segments");

    AnimationClip clip;
    clip.Duration=1;
    clip.Tracks.push_back({3,AnimationPath::Translation,AnimationInterpolation::Linear,{0,1},{{3,0,0,0},{4,0,0,0}}});
    model->Animations.push_back(clip);
    AnimationPlayer player;
    player.Bind(model);
    player.Play(0);
    goal.Target={3,1,0};
    player.SetIKTargets(std::span(&goal,1));
    auto copy=player;
    copy.ClearIKTargets();
    player.Update(.5);
    Check(Near(distance(player.Evaluate().Global[0].TransformPoint({}),goal.Target),0) &&
          Near(ComposePose(sk,player.EvaluatePoseBeforeIK()).Global[0].Elements[12],3.5f) &&
          Near(copy.Evaluate().Global[0].Elements[13],2),"runtime IK follows a moving parent without feeding back into the clip or copies");
    player.Rebind(model);
    Check(player.IKTargets().size()==1,"compatible rebind retains runtime IK goals");
    const auto reject=[&](TwoBoneIKTarget bad) {
        Rejects([&]{player.SetIKTargets(std::span(&bad,1));},"invalid IK configuration rejected");
    };
    auto bad=goal; bad.Middle=0; reject(bad);
    bad=goal; bad.Target.X=std::numeric_limits<float>::infinity(); reject(bad);
    bad=goal; bad.Weight=-1; reject(bad);
    bad=goal; bad.Pole=Vec3{0,NAN,0}; reject(bad);
    Check(Near(distance(player.Evaluate().Global[0].TransformPoint({}),goal.Target),0),"IK setter preserves valid goals on failure");
    player.ResetPose();
    Check(player.IKTargets().empty(),"reset clears IK state");
    FullBodyIK rig;
    rig.Segments={{1,0,2,.08f}};
    rig.Obstacles={{{3.06f,1.5f,0},{3.06f,1.5f,0},.1f}};
    const auto avoided=SolveFullBodyIK(sk,initial,rig);
    const auto after=ComposePose(sk,avoided.Pose);
    Check(avoided.InitialDepth>.12f && avoided.RemainingDepth<.0001f && avoided.Iterations>0 &&
          after.Global[0].Elements[12]<2.9f && Near(distance(after.Global[0].TransformPoint({}),after.Global[1].TransformPoint({})),1),
          "a capsule avoids a sphere under a rotated parent while preserving bone length");
    player.SetFullBodyIK(rig);
    rig.Obstacles.clear();
    Check(player.NeedsEvaluation() && player.GetFullBodyIK()->Obstacles.size()==1 &&
          Near(player.Evaluate().Global[0].Elements[12],after.Global[0].Elements[12]),
          "collision IK owns its settings and works without a clip or manual goals");
    player.Rebind(model);
    copy=player;
    copy.ClearFullBodyIK();
    Check(player.GetFullBodyIK() && !copy.GetFullBodyIK() && Near(copy.Evaluate().Global[0].Elements[12],3),
          "rebind keeps collision IK and a copy can clear it independently");
    rig.Boxes={{{3.04f,1.25f,-.1f},{3.14f,1.55f,.1f}}};
    const auto boxed=SolveFullBodyIK(sk,initial,rig);
    Check(boxed.InitialDepth>.04f && boxed.RemainingDepth<.0001f,"box closest point includes the middle of a limb");
    rig.Segments[0].Mobility=0;
    const auto pinned=SolveFullBodyIK(sk,initial,rig);
    Check(pinned.RemainingDepth==pinned.InitialDepth && pinned.Pose.Channels==initial.Channels,
          "unresolvable contact is reported without changing locked chains");
    rig.Segments[0].ChainRoot=0;
    Rejects([&]{player.SetFullBodyIK(rig);},"collision chain must follow the hierarchy");
    rig.Segments[0].ChainRoot=2;
    rig.Boxes[0].Max.X=NAN;
    Rejects([&]{player.SetFullBodyIK(rig);},"nonfinite obstacle bounds rejected");
    rig.Boxes.clear();
    rig.Iterations=33;
    Rejects([&]{player.SetFullBodyIK(rig);},"collision iterations are bounded");
    Check(player.GetFullBodyIK()->Obstacles.size()==1,"a rejected rig leaves the previous rig in use");
    player.ResetPose();
    Check(!player.GetFullBodyIK(),"reset removes collision IK");

    SkeletonAsset branches;
    branches.Joints.resize(5);
    for (JointId j=1;j<=2;++j) {
        const float side=j==1 ? 1.f : -1.f;
        branches.Joints[j].Parent=0;
        branches.Joints[j].ReferenceLocal.Position={0,side,0};
        branches.Joints[j+2].Parent=j;
        branches.Joints[j+2].ReferenceLocal.Position={1,-.94f*side,0};
    }
    const auto crossing=ReferencePoseBuffer(branches);
    FullBodyIK self;
    self.Segments={{1,3,0,.14f,1,1},{2,4,0,.14f,1,2}};
    const auto separated=SolveFullBodyIK(branches,crossing,self);
    Check(separated.InitialDepth>.15f && separated.RemainingDepth<.0001f &&
          separated.Pose.Channels[0]==PoseChannels::None && separated.Pose.Channels[1]==PoseChannels::Rotation &&
          separated.Pose.Channels[2]==PoseChannels::Rotation,"both branches move without rotating the common ancestor");
    self.Segments[0].Mask=1;
    Check(SolveFullBodyIK(branches,crossing,self).InitialDepth==0,"either mask can opt out of an intentional contact");
    self.Segments[0].Mask=~0u;
    self.SelfCollision=false;
    Check(SolveFullBodyIK(branches,crossing,self).Pose.Channels==crossing.Channels,"self collision is optional");
    FullBodyIK straight;
    straight.Segments={{0,0,2,.08f}};
    straight.Obstacles={{{3,2.05f,0},{3,2.05f,0},.1f}};
    const auto radial=SolveFullBodyIK(sk,initial,straight);
    Check(radial.InitialDepth>.12f && radial.RemainingDepth<.0001f,"a radial sphere contact can deflect a straight chain");
    auto zero=initial;
    zero.Channels[1]=PoseChannels::Translation;
    zero.LocalTransforms[1].Position={};
    Rejects([&]{(void)SolveTwoBoneIK(sk,zero,std::span(&goal,1));},"zero-length bone is rejected");
}
