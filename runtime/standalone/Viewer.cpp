#include "ViewerState.h"
#include <minvex/SceneIO.h>

#include <cmath>
#include <exception>
#include <algorithm>

namespace lv::detail {

Error CurrentException(ErrorCode fallback, const char* hint) {
    try { throw; }
    catch (const ImportError& error) {
        switch (error.Code) {
        case ImportErrorCode::Io: return {ErrorCode::AssetLoad, error.what(), "Check the model path and referenced resource files.", {}};
        case ImportErrorCode::InvalidData: return {ErrorCode::InvalidData, error.what(), "Validate the GLB/glTF, OBJ or FBX source and its dependencies.", {}};
        case ImportErrorCode::UnsupportedFeature: return {ErrorCode::UnsupportedFeature, error.what(), "Use supported GLB/glTF, OBJ or FBX mesh/material/animation features; inspect the import warnings.", {}};
        case ImportErrorCode::ResourceLimit: return {ErrorCode::InsufficientResource, error.what(), "Reduce the asset size or adjust ImportSettings limits.", {}};
        }
        return {fallback, error.what(), hint, {}};
    }
    catch (const AnimationEventOverflow& error) {return {ErrorCode::InsufficientResource,error.what(),"Poll or clear animation events before retrying the update.",{}};}
    catch (const AnimationEventCallbackError& error) {return {ErrorCode::CallbackFailure,error.what(),"Inspect the callback exception; the snapshot was attempted once.",{}};}
    catch (const std::bad_alloc& error) { return {ErrorCode::InsufficientResource, error.what(), "Reduce memory usage and retry.", {}}; }
    catch (const std::exception& error) { return {fallback, error.what(), hint, {}}; }
    catch (...) { return {fallback, "Operation failed with a non-standard exception.", hint, {}}; }
}

} // namespace lv::detail

namespace lv {
namespace {
Result<void> Ready(const detail::ViewerState& state) {
    if (std::this_thread::get_id() != state.Owner) {
        return Result<void>::Failure({ErrorCode::WrongThread, "Viewer operation called from a different thread.", "Use the Viewer on its construction thread; RequestClose/IsRunning may be used from another thread.", {}});
    }
    try { detail::ValidateViewerOptions(state.Options); }
    catch (...) { return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument, "Correct ViewerOptions before constructing the Viewer.")); }
    const auto quality=ExpandQuality(state.Options.Quality);if (!quality) {return Result<void>::Failure(quality.Error());}
    return Result<void>::Success();
}
Result<void> ObjectReady(const detail::ViewerState& state, ObjectId id) {
    auto ready = Ready(state);
    if (!ready) { return ready; }
    if (!state.World.Contains(id)) { return Result<void>::Failure({ErrorCode::InvalidHandle, "Model/object ID is not in this Viewer.", "Use a live ID returned by this Viewer or its Scene.", {}}); }
    return Result<void>::Success();
}
void ApplyModelPreviewLighting(detail::ViewerState& state, const ModelAsset& model) {
    const auto& environment = state.World.GetEnvironmentLighting();
    if (state.Options.AutoStudioLighting && state.World.Size() == 1 && model.Format == AssetFormat::Gltf &&
        !environment.Studio && !environment.Map) {
        state.World.SetEnvironmentLighting({.Studio=true});
    }
}
template<class Function>
auto QueryScreen(const detail::ViewerState& state, Function query) {
    using Value = decltype(query(ViewportSize{}));
    const auto ready = Ready(state);
    if (!ready) { return Result<Value>::Failure(ready.Error()); }
    const auto [width,height] = state.LogicalSize();
    try { return Result<Value>::Success(query({width,height})); }
    catch (...) { return Result<Value>::Failure(detail::CurrentException(ErrorCode::InvalidArgument,
        "Check the camera, logical viewport and input coordinates.")); }
}
}

Viewer::Viewer(ViewerOptions options) : state_(std::make_unique<detail::ViewerState>(std::move(options))) {}
Viewer::~Viewer() = default;
Result<void> Viewer::SetQuality(const QualityProfile& profile) {
    auto ready=Ready(*state_);if (!ready) {return ready;}const auto expanded=ExpandQuality(profile);if (!expanded) {return Result<void>::Failure(expanded.Error());}
    if (state_->ApplyQuality) {return state_->ApplyQuality(profile);}
    QualityState next;next.Requested=profile;next.RequestedSettings=expanded.Value();state_->Quality=std::move(next);state_->Options.Quality=profile;return Result<void>::Success();
}
Result<QualityState> Viewer::GetQuality() const {auto ready=Ready(*state_);if (!ready) {return Result<QualityState>::Failure(ready.Error());}return Result<QualityState>::Success(state_->Quality);}
Result<QualityCapabilities> Viewer::GetQualityCapabilities() const {
    auto ready=Ready(*state_);if (!ready) {return Result<QualityCapabilities>::Failure(ready.Error());}
    if (!detail::GraphicsRuntimeAvailable()) {return Result<QualityCapabilities>::Failure({ErrorCode::UnsupportedFeature,"This build has no graphics runtime.","Use the renderer build to query device quality capabilities.",{}});}
    if (!state_->Running.load() || !state_->Quality.Capabilities.GraphicsAvailable) {return Result<QualityCapabilities>::Failure({ErrorCode::InvalidState,"Quality capabilities require an active graphics context.","Query inside OnFrame or inspect the staged requested profile before Run.",{}});}
    return Result<QualityCapabilities>::Success(state_->Quality.Capabilities);
}
Result<void> Viewer::RequestRedraw() {auto ready=Ready(*state_);if (!ready) {return ready;}if (state_->Invalidate) {state_->Invalidate();}return Result<void>::Success();}
Result<void> Viewer::SetDebugOptions(const DebugOptions& options) {
    auto ready=Ready(*state_);if (!ready) {return ready;}try {ValidateDebugOptions(options);if (state_->ApplyDebug) {auto r=state_->ApplyDebug(options);if (!r) {return r;}}state_->Debug=options;return Result<void>::Success();}catch (...) {return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument,"Check debug options."));}
}
Result<DebugOptions> Viewer::GetDebugOptions() const {auto ready=Ready(*state_);if (!ready) {return Result<DebugOptions>::Failure(ready.Error());}return Result<DebugOptions>::Success(state_->Debug);}
Result<void> Viewer::SetDebugView(DebugView view) {auto options=GetDebugOptions();if (!options) {return Result<void>::Failure(options.Error());}options.Value().View=view;return SetDebugOptions(options.Value());}
Result<void> Viewer::SetShowSkeleton(bool show) {auto options=GetDebugOptions();if (!options) {return Result<void>::Failure(options.Error());}options.Value().ShowSkeleton=show;return SetDebugOptions(options.Value());}
Result<void> Viewer::SetDebugDraw(const DebugDraw& commands) {
    auto ready=Ready(*state_);if (!ready) {return ready;}try {DebugDraw copy=commands;if (state_->ApplyDebugDraw) {auto r=state_->ApplyDebugDraw(copy);if (!r) {return r;}}state_->DebugCommands=std::move(copy);return Result<void>::Success();}catch (...) {return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument,"Reduce debug command count."));}
}
Result<RenderDebugInfo> Viewer::GetRenderDebugInfo() const {
    auto ready=Ready(*state_);if (!ready) {return Result<RenderDebugInfo>::Failure(ready.Error());}try {if (state_->ReadDebug) {return Result<RenderDebugInfo>::Success(state_->ReadDebug());}return Result<RenderDebugInfo>::Failure({detail::GraphicsRuntimeAvailable() ? ErrorCode::InvalidState:ErrorCode::UnsupportedFeature,"Render inspection requires an active graphics session.","Query on the owner thread during OnFrame.",{}});}catch (...) {return Result<RenderDebugInfo>::Failure(detail::CurrentException(ErrorCode::Rendering,"Cannot inspect renderer resources."));}
}
Scene& Viewer::GetScene() noexcept { return state_->World; }
const Scene& Viewer::GetScene() const noexcept { return state_->World; }

Result<void> Viewer::OpenScene(const std::filesystem::path& path) {
    if (auto ready = Ready(*state_); !ready) { return ready; }
    try {
        AssetRegistry registry;
        registry.Importers() = state_->Assets.Importers();
        auto loaded = lv::LoadScene(path, registry);
        if (!loaded) { return Result<void>::Failure(loaded.Error()); }
        std::vector<detail::ViewerState::ArchivedAsset> library;
        library.reserve(loaded.Value().Assets.size());
        for (const auto& model : loaded.Value().Assets) {
            library.push_back({model->Id, model->Terrain || model->Human ? model : nullptr});
        }
        AssetHotReload watcher;
        if (state_->HotReload) { watcher.Synchronize(registry.Models()); }
        if (state_->Loader) {
            for (const auto& [job, options] : state_->PendingModels) {
                (void)options;
                (void)state_->Loader->Cancel(job);
                (void)state_->Loader->Forget(job);
            }
            for (const auto& reload : state_->Reloads) {
                (void)state_->Loader->Cancel(reload.Job);
                (void)state_->Loader->Forget(reload.Job);
            }
        }
        state_->PendingModels.clear();
        state_->Reloads.clear();
        state_->LastAssetError.reset();
        state_->Watcher = std::move(watcher);
        state_->Assets = std::move(registry);
        state_->World = std::move(loaded.Value().World);
        state_->SceneLibrary = std::move(library);
        state_->AutoFrame = false;
        state_->Controls.Reset();
        state_->PointerCapture = ViewerMouseButton::None;
        if (state_->Invalidate) { state_->Invalidate(); }
        return Result<void>::Success();
    } catch (...) {
        auto error = detail::CurrentException(ErrorCode::InvalidData, "Check the scene and its external asset references.");
        error.SourcePath = path;
        return Result<void>::Failure(std::move(error));
    }
}

Result<void> Viewer::SaveScene(const std::filesystem::path& path) const {
    if (auto ready = Ready(*state_); !ready) { return ready; }
    try {
        std::vector<ModelHandle> library;
        library.reserve(state_->SceneLibrary.size());
        for (const auto& asset : state_->SceneLibrary) {
            library.push_back(asset.Embedded ? asset.Embedded : state_->Assets.Find(asset.Id));
        }
        return lv::SaveScene(state_->World, path, library);
    } catch (...) {
        auto error = detail::CurrentException(ErrorCode::SceneIo, "Check the scene destination.");
        error.SourcePath = path;
        return Result<void>::Failure(std::move(error));
    }
}

Result<ObjectId> Viewer::AddModel(const std::filesystem::path& path, const ModelOptions& options) {
    auto ready = Ready(*state_);
    if (!ready) { return Result<ObjectId>::Failure(ready.Error()); }
    if (options.Parent && !state_->World.Contains(options.Parent)) {
        return Result<ObjectId>::Failure({ErrorCode::InvalidHandle, "Model parent does not belong to this Viewer.", "Create the parent in GetScene() or use NoObject.", path});
    }
    try {
        (void)options.Transform.Matrix().NormalMatrix();
        const auto model = state_->Assets.LoadModel(path, options.Import);
        const auto id = state_->World.AddModel(model, options.Transform, options.Parent);
        if (state_->AutoFrame) {
            auto framed = FrameScene();
            if (!framed) {
                state_->World.RemoveObject(id);
                auto error = framed.Error(); error.SourcePath = path;
                return Result<ObjectId>::Failure(std::move(error));
            }
        }
        ApplyModelPreviewLighting(*state_,*model);
        return Result<ObjectId>::Success(id);
    } catch (...) {
        auto error = detail::CurrentException(ErrorCode::InvalidArgument, "Check the model transform and import settings.");
        error.SourcePath = path;
        return Result<ObjectId>::Failure(std::move(error));
    }
}

Result<void> Viewer::RemoveModel(ObjectId id) {
    auto ready = ObjectReady(*state_,id); if (!ready) { return ready; }
    if (!state_->World.GetObject(id).Model) { return Result<void>::Failure({ErrorCode::InvalidHandle, "Object has no model attached.", "Remove empty hierarchy groups through GetScene().RemoveObject().", {}}); }
    try { state_->World.RemoveObject(id); return Result<void>::Success(); }
    catch (...) { return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument, "Use a live model ID.")); }
}
Result<AssetLoadId> Viewer::AddModelAsync(const std::filesystem::path& path,const ModelOptions& options) {
    auto ready=Ready(*state_);if (!ready) {return Result<AssetLoadId>::Failure(ready.Error());}try {(void)options.Transform.Matrix().NormalMatrix();if (!state_->Loader) {state_->Loader=std::make_unique<AssetLoader>();}auto submitted=state_->Loader->Submit(path,options.Import,state_->Assets.Importers());if (submitted) {try {state_->PendingModels.emplace(submitted.Value(),options);}catch (...) {(void)state_->Loader->Cancel(submitted.Value());(void)state_->Loader->Forget(submitted.Value());throw;}}return submitted;}catch (...) {return Result<AssetLoadId>::Failure(detail::CurrentException(ErrorCode::InvalidArgument,"Check async import options."));}
}
Result<AssetLoadSnapshot> Viewer::GetAssetLoad(AssetLoadId id) const {auto ready=Ready(*state_);if (!ready) {return Result<AssetLoadSnapshot>::Failure(ready.Error());}if (!state_->Loader || !state_->PendingModels.contains(id)) {return Result<AssetLoadSnapshot>::Failure({ErrorCode::InvalidHandle,"Unknown Viewer asset request.","Use a pending AddModelAsync ID.",{}});}return state_->Loader->Poll(id);}
Result<void> Viewer::CancelModelLoad(AssetLoadId id) {auto job=GetAssetLoad(id);if (!job) {return Result<void>::Failure(job.Error());}(void)state_->Loader->Cancel(id);(void)state_->Loader->Forget(id);state_->PendingModels.erase(id);return Result<void>::Success();}
Result<ObjectId> Viewer::CommitModelLoad(AssetLoadId job) {
    auto status=GetAssetLoad(job);if (!status) {return Result<ObjectId>::Failure(status.Error());}if (status.Value().Failure) {return Result<ObjectId>::Failure(*status.Value().Failure);}if (status.Value().State != AssetLoadState::Ready) {return Result<ObjectId>::Failure({ErrorCode::InvalidState,"Asset request is not ready.","Poll for Ready before committing.",{}});}
    try {
        const auto& options = state_->PendingModels.at(job);
        auto registry = state_->Assets;
        const auto model = registry.AddPrepared(status.Value().Model);
        const auto object = state_->World.AddModel(model,options.Transform,options.Parent);
        if (state_->AutoFrame) {
            const auto fit = FrameScene();
            if (!fit) {
                state_->World.RemoveObject(object);
                return Result<ObjectId>::Failure(fit.Error());
            }
        }
        ApplyModelPreviewLighting(*state_,*model);
        state_->Assets=std::move(registry);
        (void)state_->Loader->Forget(job);
        state_->PendingModels.erase(job);
        if (state_->Invalidate) {state_->Invalidate();}
        return Result<ObjectId>::Success(object);
    } catch (...) {
        return Result<ObjectId>::Failure(detail::CurrentException(ErrorCode::InvalidArgument,"Cannot publish the prepared model; the request remains available."));
    }
}
Result<void> Viewer::SetHotReload(bool enabled) {auto ready=Ready(*state_);if (!ready) {return ready;}if (state_->HotReload == enabled) {return Result<void>::Success();}state_->HotReload=enabled;state_->Watcher.Clear();if (!enabled && state_->Loader) {for (const auto& r:state_->Reloads) {(void)state_->Loader->Cancel(r.Job);(void)state_->Loader->Forget(r.Job);}state_->Reloads.clear();}if (enabled) {state_->Watcher.Synchronize(state_->Assets.Models());}return Result<void>::Success();}
Result<std::optional<Error>> Viewer::GetAssetLoadError() const {auto ready=Ready(*state_);if (!ready) {return Result<std::optional<Error>>::Failure(ready.Error());}return Result<std::optional<Error>>::Success(state_->LastAssetError);}
Result<std::size_t> Viewer::PollHotReload(double now) {
    auto ready=Ready(*state_);if (!ready) {return Result<std::size_t>::Failure(ready.Error());}std::size_t count=0;if (!state_->HotReload) {return Result<std::size_t>::Success(0);}
    try {state_->Watcher.Synchronize(state_->Assets.Models());std::vector<ModelHandle> resubmit;
        const auto submit = [&](ModelHandle model) {
            if (!state_->Loader) { state_->Loader = std::make_unique<AssetLoader>(); }
            state_->Reloads.reserve(AssetLoader::MaxRetainedJobs);
            const auto job = state_->Loader->Submit(model->SourcePath,model->Settings,state_->Assets.Importers());
            if (!job) { state_->LastAssetError = job.Error(); return; }
            state_->Reloads.push_back({job.Value(),std::move(model)});
        };
        const auto available = AssetLoader::MaxRetainedJobs - state_->PendingModels.size() - state_->Reloads.size();
        for (const auto id : state_->Watcher.PollBatch(now,available)) {
            const auto pending = std::find_if(state_->Reloads.begin(),state_->Reloads.end(),
                [&](const auto& reload) { return reload.Before->Id == id; });
            if (pending != state_->Reloads.end()) { pending->Again = true; }
            else { submit(state_->Assets.Find(id)); }
        }
        for (std::size_t i=0;i<state_->Reloads.size();) {auto r=state_->Reloads[i];const auto job=state_->Loader->Poll(r.Job);if (!job) {throw std::runtime_error(job.Error().Message);}if (job.Value().State == AssetLoadState::Queued || job.Value().State == AssetLoadState::Importing) {++i;continue;}
            if (state_->Assets.Find(r.Before->Id) == r.Before) {if (job.Value().State == AssetLoadState::Ready) {try {auto registry=state_->Assets;const auto model=registry.ReplacePrepared(r.Before->Id,job.Value().Model);(void)state_->World.ReplaceModel(r.Before,model);state_->Assets=std::move(registry);++count;state_->LastAssetError.reset();if (state_->Invalidate) {state_->Invalidate();}}catch (...) {state_->LastAssetError=detail::CurrentException(ErrorCode::InvalidData,"Hot Reload retained the previous compatible asset.");}}else if (job.Value().Failure) {state_->LastAssetError=job.Value().Failure;}}
            (void)state_->Loader->Forget(r.Job);state_->Reloads.erase(state_->Reloads.begin()+i);if (r.Again) {const auto current=state_->Assets.Find(r.Before->Id);if (current) {resubmit.push_back(current);}}
        }for (auto& model:resubmit) {submit(model);}return Result<std::size_t>::Success(count);
    }catch (...) {state_->LastAssetError=detail::CurrentException(ErrorCode::InvalidData,"Hot Reload retained previous assets.");return Result<std::size_t>::Failure(*state_->LastAssetError);}
}

Result<void> Viewer::ReimportModel(ObjectId id) {
    auto ready = ObjectReady(*state_,id); if (!ready) {return ready;}
    const auto previous = state_->World.GetObject(id).Model;
    if (!previous || state_->Assets.Find(previous->Id) != previous) {return Result<void>::Failure({ErrorCode::InvalidHandle,"Model is not managed by this Viewer's AssetRegistry.","Use a file-backed instance from AddModel, CommitModelLoad or OpenScene.",{}});}
    try {
        auto registry = state_->Assets;
        auto replacement = registry.ReimportModel(previous->Id);
        (void)state_->World.ReplaceModel(previous,replacement);
        state_->Assets = std::move(registry);
        if (state_->Invalidate) { state_->Invalidate(); }
        return Result<void>::Success();
    }catch (...) {auto error = detail::CurrentException(ErrorCode::InvalidArgument,"Restore compatible skeleton/clip data or clear the affected animation and pose before reimporting.");error.SourcePath = previous->SourcePath;return Result<void>::Failure(std::move(error));}
}

Result<void> Viewer::SetTransform(ObjectId id, const Transform& transform) {
    auto ready = ObjectReady(*state_,id); if (!ready) { return ready; }
    try { state_->World.SetTransform(id,transform); return Result<void>::Success(); }
    catch (...) { return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument, "Use finite TRS values, nonzero scale and a nonzero quaternion.")); }
}

Result<void> Viewer::SetVisible(ObjectId id, bool visible) {
    auto ready = ObjectReady(*state_,id); if (!ready) { return ready; }
    state_->World.SetVisible(id,visible);
    return Result<void>::Success();
}

Result<void> Viewer::PlayAnimation(ObjectId id, std::size_t clip) {
    auto ready = ObjectReady(*state_,id); if (!ready) { return ready; }
    try { state_->World.GetAnimation(id).Play(clip); return Result<void>::Success(); }
    catch (...) { return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument,"Use an animation clip from this model.")); }
}
Result<void> Viewer::CrossFadeAnimation(ObjectId id,std::size_t clip,double duration) {
    auto ready=Ready(*state_);if (!ready) {return ready;}
    try {state_->World.GetAnimation(id).CrossFade(clip,duration);return Result<void>::Success();}
    catch (...) {return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument,"Use a valid animation clip, nonnegative duration and compatible scale signs."));}
}
Result<void> Viewer::PlayBlendTree(ObjectId id,BlendTreeHandle tree,bool restart) {
    auto ready=Ready(*state_);if (!ready) {return ready;}try {state_->World.GetAnimation(id).PlayBlendTree(std::move(tree),restart);return Result<void>::Success();}catch (...) {return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument,"Use a Blend Tree compatible with this model."));}
}
Result<void> Viewer::SetBlendParameter(ObjectId id,std::string_view name,float value) {
    auto ready=Ready(*state_);if (!ready) {return ready;}try {state_->World.GetAnimation(id).SetBlendParameter(name,value);return Result<void>::Success();}catch (...) {return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument,"Use a tree parameter name and finite value."));}
}
Result<void> Viewer::SeekBlendTree(ObjectId id,double phase,AnimationSeekEvents events) {
    auto ready=Ready(*state_);if (!ready) {return ready;}try {state_->World.GetAnimation(id).SeekBlendTree(phase,events);return Result<void>::Success();}catch (...) {return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument,"Use a normalized tree phase in [0,1]."));}
}
Result<void> Viewer::SeekAnimation(ObjectId id,double seconds,AnimationSeekEvents events) {
    auto ready=Ready(*state_);if (!ready) {return ready;}try {state_->World.GetAnimation(id).Seek(seconds,events);return Result<void>::Success();}catch (...) {return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument,"Select a clip and use a nonnegative time."));}
}
Result<void> Viewer::SetAnimationEvents(ObjectId id,std::size_t clip,std::span<const AnimationEvent> events) {
    auto ready=Ready(*state_);if (!ready) {return ready;}try {state_->World.GetAnimation(id).SetAnimationEvents(clip,events);return Result<void>::Success();}catch (...) {return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument,"Use sorted events within clip duration and text budgets."));}
}
Result<void> Viewer::ResetAnimationEvents(ObjectId id,std::size_t clip) {
    auto ready=Ready(*state_);if (!ready) {return ready;}try {state_->World.GetAnimation(id).ResetAnimationEvents(clip);return Result<void>::Success();}catch (...) {return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument,"Use an event clip in this instance."));}
}
Result<std::vector<SceneAnimationEvent>> Viewer::PollAnimationEvents() {
    auto ready=Ready(*state_);if (!ready) {return Result<std::vector<SceneAnimationEvent>>::Failure(ready.Error());}try {return Result<std::vector<SceneAnimationEvent>>::Success(state_->World.PollAnimationEvents());}catch (...) {return Result<std::vector<SceneAnimationEvent>>::Failure(detail::CurrentException(ErrorCode::InvalidState,"Cannot collect animation events."));}
}
Result<std::size_t> Viewer::DispatchAnimationEvents(std::function<void(const SceneAnimationEvent&)> callback) {
    auto ready=Ready(*state_);if (!ready) {return Result<std::size_t>::Failure(ready.Error());}try {return Result<std::size_t>::Success(state_->World.DispatchAnimationEvents(std::move(callback)));}catch (...) {return Result<std::size_t>::Failure(detail::CurrentException(ErrorCode::InvalidArgument,"Provide a valid animation event callback."));}
}
Result<void> Viewer::ClearAnimationEventQueues() {
    auto ready=Ready(*state_);if (!ready) {return ready;}state_->World.ClearAnimationEventQueues();return Result<void>::Success();
}
Result<void> Viewer::SetAdditiveAnimation(ObjectId id,std::size_t clip,float weight,const PoseAsset& reference,std::span<const float> mask) {
    auto ready=Ready(*state_);if (!ready) {return ready;}try {state_->World.GetAnimation(id).SetAdditiveAnimation(clip,weight,reference,mask);return Result<void>::Success();}catch (...) {return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument,"Use a TRS clip, compatible reference pose and weights in [0,1]."));}
}
Result<void> Viewer::RestoreAdditiveAnimation(ObjectId id,const AdditiveAnimationState& state) {
    auto ready=Ready(*state_);if (!ready) {return ready;}try {state_->World.GetAnimation(id).RestoreAdditiveAnimation(state);return Result<void>::Success();}catch (...) {return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument,"Use a valid additive playback state and reference pose."));}
}
Result<void> Viewer::SetAdditiveWeight(ObjectId id,float weight) {
    auto ready=Ready(*state_);if (!ready) {return ready;}try {state_->World.GetAnimation(id).SetAdditiveWeight(weight);return Result<void>::Success();}catch (...) {return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument,"Select an additive layer and use weight in [0,1]."));}
}
Result<void> Viewer::SetAdditiveMask(ObjectId id,std::span<const float> mask) {
    auto ready=Ready(*state_);if (!ready) {return ready;}try {state_->World.GetAnimation(id).SetAdditiveMask(mask);return Result<void>::Success();}catch (...) {return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument,"Use one [0,1] weight per skeleton node, or an empty mask."));}
}
Result<void> Viewer::SeekAdditive(ObjectId id,double seconds) {
    auto ready=Ready(*state_);if (!ready) {return ready;}try {state_->World.GetAnimation(id).SeekAdditive(seconds);return Result<void>::Success();}catch (...) {return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument,"Select an additive layer and a finite nonnegative time."));}
}
Result<void> Viewer::ClearAdditiveAnimation(ObjectId id) {
    auto ready=Ready(*state_);if (!ready) {return ready;}try {state_->World.GetAnimation(id).ClearAdditiveAnimation();return Result<void>::Success();}catch (...) {return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument,"Use a model instance."));}
}
Result<void> Viewer::SetMaterial(ObjectId id,std::size_t index,const MaterialAsset& material) {
    auto ready=Ready(*state_);if (!ready) {return ready;}try {state_->World.SetMaterial(id,index,material);return Result<void>::Success();}
    catch (...) {return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument,"Use a valid instance material and model-local textures."));}
}
Result<void> Viewer::ResetMaterial(ObjectId id,std::size_t index) {
    auto ready=Ready(*state_);if (!ready) {return ready;}try {state_->World.ResetMaterial(id,index);return Result<void>::Success();}
    catch (...) {return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument,"Use a valid instance material index."));}
}
Result<void> Viewer::SetMorphWeights(ObjectId id,JointId node,std::span<const float> weights) {
    auto ready=Ready(*state_);if (!ready) {return ready;}try {state_->World.GetAnimation(id).SetMorphWeights(node,weights);return Result<void>::Success();}
    catch (...) {return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument,"Use the mesh node's target count and finite weights in [-100,100]."));}
}
Result<void> Viewer::ClearMorphWeights(ObjectId id,JointId node) {
    auto ready=Ready(*state_);if (!ready) {return ready;}try {state_->World.GetAnimation(id).ClearMorphWeights(node);return Result<void>::Success();}
    catch (...) {return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument,"Use a morph mesh node in this instance."));}
}
Result<void> Viewer::PauseAnimation(ObjectId id) {
    auto ready = ObjectReady(*state_,id); if (!ready) { return ready; }
    try { state_->World.GetAnimation(id).Pause(); return Result<void>::Success(); }
    catch (...) { return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument,"Use a model instance.")); }
}
Result<void> Viewer::StopAnimation(ObjectId id) {
    auto ready = ObjectReady(*state_,id); if (!ready) { return ready; }
    try { state_->World.GetAnimation(id).Stop(); return Result<void>::Success(); }
    catch (...) { return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument,"Use a model instance.")); }
}
Result<void> Viewer::SetPose(ObjectId id, const PoseAsset& pose) {
    auto ready = ObjectReady(*state_,id); if (!ready) { return ready; }
    try { state_->World.GetAnimation(id).ApplyPose(pose); return Result<void>::Success(); }
    catch (...) { return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument,"Use a compatible pose and finite nonsingular TRS.")); }
}
Result<void> Viewer::ResetPose(ObjectId id) {
    auto ready = ObjectReady(*state_,id); if (!ready) { return ready; }
    try { state_->World.GetAnimation(id).ResetPose(); return Result<void>::Success(); }
    catch (...) { return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument,"Use a model instance.")); }
}

Result<void> Viewer::SetCamera(const Camera& camera) {
    auto ready = Ready(*state_); if (!ready) { return ready; }
    try {
        (void)camera.ViewProjection(state_->Aspect());
        state_->World.MainCamera = camera;
        state_->AutoFrame = false;
        state_->Controls.Reset();
        return Result<void>::Success();
    } catch (...) { return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument, "Use a valid camera projection and nonparallel view/up directions.")); }
}

Result<void> Viewer::SetCameraView(CameraView view) {
    auto ready = Ready(*state_); if (!ready) { return ready; }
    try { return SetCamera(MakeCameraView(state_->World.MainCamera, view)); }
    catch (...) { return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument, "Check the current camera and requested view.")); }
}

Result<void> Viewer::SetLight(const DirectionalLight& light) {
    auto ready = Ready(*state_); if (!ready) { return ready; }
    try { light.Validate(); state_->World.Sun = light; return Result<void>::Success(); }
    catch (...) { return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument, "Use a nonzero direction and finite, nonnegative light parameters.")); }
}

Result<void> Viewer::FrameScene() {
    auto ready = Ready(*state_);
    return ready ? Frame(NoObject) : ready;
}

Result<void> Viewer::FrameObject(ObjectId id) {
    auto ready = ObjectReady(*state_, id);
    return ready ? Frame(id) : ready;
}

Result<void> Viewer::Frame(ObjectId focus) {
    try {
        state_->World.MainCamera = detail::FitSceneCamera(state_->World, state_->Aspect(), focus);
        state_->AutoFrame = !focus && state_->Options.AutoFrame;
        state_->Controls.Reset();
        return Result<void>::Success();
    } catch (const detail::NoVisibleModelsError& error) {
        return Result<void>::Failure({ErrorCode::InvalidState, error.what(), "Add a model and make its parent hierarchy visible.", {}});
    } catch (...) { return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument, "Check visible Scene transforms and camera projection settings.")); }
}

Result<ObjectId> Viewer::PickObject(float x,float y) const {
    const auto ready=Ready(*state_);
    if (!ready) {return Result<ObjectId>::Failure(ready.Error());}
    if (!std::isfinite(x)||!std::isfinite(y)) {
        return Result<ObjectId>::Failure({ErrorCode::InvalidArgument,"Picking coordinates must be finite.","Pass a logical window position, such as ViewerInputEvent::X and Y.",{}});
    }
    const auto [width,height]=state_->LogicalSize();
    if (x<0||y<0||x>=width||y>=height) {return Result<ObjectId>::Success(NoObject);}
    try {
        return Result<ObjectId>::Success(detail::PickSceneObject(state_->World,width/height,2*(x/width)-1,1-2*(y/height)));
    } catch (...) {
        return Result<ObjectId>::Failure(detail::CurrentException(ErrorCode::InvalidArgument,"Check the camera and visible model bounds."));
    }
}

Result<ScreenPoint> Viewer::WorldToScreen(Vec3 world) const {
    return QueryScreen(*state_,[&](ViewportSize size) { return lv::WorldToScreen(state_->World.MainCamera,size,world); });
}

Result<Vec3> Viewer::ScreenToWorld(ScreenPoint point) const {
    return QueryScreen(*state_,[&](ViewportSize size) { return lv::ScreenToWorld(state_->World.MainCamera,size,point); });
}

Result<Ray> Viewer::ScreenRay(float x, float y) const {
    return QueryScreen(*state_,[&](ViewportSize size) { return lv::ScreenRay(state_->World.MainCamera,size,x,y); });
}

Result<std::optional<SurfaceHit>> Viewer::PickSurface(float x, float y, ObjectId object) const {
    return QueryScreen(*state_,[&](ViewportSize size) -> std::optional<SurfaceHit> {
        if (!std::isfinite(x) || !std::isfinite(y)) { throw std::invalid_argument("Picking coordinates must be finite."); }
        if (x < 0 || y < 0 || x >= size.Width || y >= size.Height) { return std::nullopt; }
        return state_->World.PickSurface(lv::ScreenRay(state_->World.MainCamera,size,x,y),object);
    });
}

Result<void> Viewer::CapturePointer(ViewerMouseButton button) {
    const auto ready = Ready(*state_);
    if (!ready) { return ready; }
    if (button != ViewerMouseButton::Left && button != ViewerMouseButton::Right && button != ViewerMouseButton::Middle) {
        return Result<void>::Failure({ErrorCode::InvalidArgument,"A mouse button is required for pointer capture.","Use Left, Right or Middle.",{}});
    }
    const auto* input = state_->DispatchingInput;
    if (!input || input->Type != ViewerInputType::MouseDown || input->Button != button ||
        (state_->PointerCapture != ViewerMouseButton::None && state_->PointerCapture != button)) {
        return Result<void>::Failure({ErrorCode::InvalidState,"Pointer capture requires the matching OnInput mouse press.",
            "Call CapturePointer from the initial MouseDown callback.",{}});
    }
    state_->Controls.Reset();
    state_->PointerCapture = button;
    return Result<void>::Success();
}

Result<void> Viewer::ReleasePointer() {
    const auto ready = Ready(*state_);
    if (!ready) { return ready; }
    state_->PointerCapture = ViewerMouseButton::None;
    return Result<void>::Success();
}

Result<ViewerMouseButton> Viewer::GetPointerCapture() const {
    const auto ready = Ready(*state_);
    if (!ready) { return Result<ViewerMouseButton>::Failure(ready.Error()); }
    return Result<ViewerMouseButton>::Success(state_->PointerCapture);
}

Result<void> Viewer::ProcessInput(const ViewerInputEvent& event) {
    auto ready = Ready(*state_); if (!ready) { return ready; }
    if (state_->DispatchingInput) { return Result<void>::Failure({ErrorCode::InvalidState,"Recursive input dispatch is not supported.","Change the camera or Scene directly inside OnInput instead of redispatching input.",{}}); }
    if (!std::isfinite(event.DeltaX) || !std::isfinite(event.DeltaY) || !std::isfinite(event.ScrollY)) {
        return Result<void>::Failure({ErrorCode::InvalidArgument, "Input deltas must be finite.", "Send logical pixel deltas and a finite wheel delta.", {}});
    }
    if (event.Type == ViewerInputType::Resized) {
        if (event.Width < 0 || event.Height < 0) { return Result<void>::Failure({ErrorCode::InvalidArgument, "Viewport dimensions cannot be negative.", "Use logical window dimensions; zero is allowed for a minimized window.", {}}); }
        if (state_->Running && (std::lround(state_->UiLogicalWidth) != event.Width ||
                               std::lround(state_->UiLogicalHeight) != event.Height)) {
            state_->UiLogicalWidth = static_cast<float>(event.Width);
            state_->UiLogicalHeight = static_cast<float>(event.Height);
        }
        state_->Width = event.Width; state_->Height = event.Height;
        state_->HasViewportSize = true;
    }
    if (event.Type == ViewerInputType::FocusLost) { state_->Controls.Reset(); }
    // Release a button already held by the camera even when a UI element or
    // OnInput consumes the event. Otherwise the next unconsumed move can drag.
    if (event.Type == ViewerInputType::MouseUp) {
        state_->Controls.Process(state_->World.MainCamera,event,state_->Options.CameraControls,state_->Height);
    }
    const bool captured = state_->PointerCapture != ViewerMouseButton::None;
    const bool capturedPointerEvent = captured && (event.Type == ViewerInputType::MouseDown ||
        event.Type == ViewerInputType::MouseUp || event.Type == ViewerInputType::MouseMove || event.Type == ViewerInputType::Scroll);
    if (event.Type == ViewerInputType::FocusLost || (event.Type == ViewerInputType::MouseUp && event.Button == state_->PointerCapture)) {
        state_->PointerCapture = ViewerMouseButton::None;
    }
    std::optional<UiInputType> uiType;
    if ((event.Type==ViewerInputType::MouseDown&&event.Button!=ViewerMouseButton::Left)||(event.Type==ViewerInputType::MouseUp&&event.Button!=ViewerMouseButton::Left)) {uiType=UiInputType::Move;}
    if (event.Type==ViewerInputType::Scroll) {uiType=UiInputType::Scroll;}
    if (event.Type==ViewerInputType::MouseMove) {uiType=UiInputType::Move;}
    if (event.Type==ViewerInputType::MouseDown&&event.Button==ViewerMouseButton::Left) {uiType=UiInputType::Down;}
    if (event.Type==ViewerInputType::MouseUp&&event.Button==ViewerMouseButton::Left) {uiType=UiInputType::Up;}
    if (event.Type==ViewerInputType::FocusLost) {uiType=UiInputType::Cancel;}
    if (event.Type==ViewerInputType::KeyDown&&event.Key==ViewerKey::Tab) {uiType=UiInputType::Tab;}
    if ((event.Key==ViewerKey::Enter||event.Key==ViewerKey::Space)&&event.Type==ViewerInputType::KeyDown) {uiType=UiInputType::ActivateDown;}
    if ((event.Key==ViewerKey::Enter||event.Key==ViewerKey::Space)&&event.Type==ViewerInputType::KeyUp) {uiType=UiInputType::ActivateUp;}
    char32_t character=event.Character;
    if (event.Type==ViewerInputType::Character) {uiType=UiInputType::Character;}
    if (event.Type==ViewerInputType::KeyDown) {
        switch (event.Key) {
        case ViewerKey::Backspace:uiType=UiInputType::Backspace;break;
        case ViewerKey::Delete:uiType=UiInputType::ClearNumber;break;
        case ViewerKey::Escape:uiType=UiInputType::Dismiss;break;
        case ViewerKey::A:if (event.Shortcut) {uiType=UiInputType::SelectAll;}break;
        // Suppress the frame-scene shortcut while editing a number.
        case ViewerKey::F:uiType=UiInputType::Character;character=U'f';break;
        default:break;
        }
    }
    if (!capturedPointerEvent&&uiType&&!state_->Ui.Empty()) {
        const auto [width,height]=state_->LogicalSize();
        const auto handled=state_->Ui.ProcessInput({*uiType,event.X,event.Y,event.Shift,event.Repeat,0,-event.ScrollY*32,character},width,height);
        if (!handled) {return Result<void>::Failure(handled.Error());}
        if (handled.Value()) {return Result<void>::Success();}
    }
    if (state_->ActiveRun && state_->ActiveRun->OnInput) {
        struct ResetDispatch { const ViewerInputEvent*& Input; ~ResetDispatch() { Input = nullptr; } } reset{state_->DispatchingInput};
        state_->DispatchingInput = &event;
        try { if (state_->ActiveRun->OnInput(*this,event)) { return Result<void>::Success(); } }
        catch (const std::exception& error) {
            state_->PointerCapture = ViewerMouseButton::None;
            return Result<void>::Failure({ErrorCode::CallbackFailure,error.what(),"Handle exceptions inside OnInput.",{}});
        }
        catch (...) {
            state_->PointerCapture = ViewerMouseButton::None;
            return Result<void>::Failure({ErrorCode::CallbackFailure,"OnInput threw a non-standard exception.","Handle exceptions inside OnInput.",{}});
        }
    }
    if (capturedPointerEvent || (state_->PointerCapture != ViewerMouseButton::None && event.Type == ViewerInputType::MouseDown)) {
        return Result<void>::Success();
    }
    if (event.Type == ViewerInputType::Resized) {
        if (event.Width > 0 && event.Height > 0 && state_->AutoFrame) {
            const auto framed = FrameScene();
            if (!framed && framed.Error().Code != ErrorCode::InvalidState) { return framed; }
        }
        return Result<void>::Success();
    }
    if (event.Type == ViewerInputType::FocusLost || event.Type == ViewerInputType::MouseUp) { return Result<void>::Success(); }
    if (!state_->Options.EnableDefaultInput) { return Result<void>::Success(); }
    if (event.Type == ViewerInputType::KeyDown && !event.Repeat) {
        if (event.Key == ViewerKey::Escape) { RequestClose(); }
        if (event.Key == ViewerKey::F) { return FrameScene(); }
    }
    try {
        if (state_->Controls.Process(state_->World.MainCamera,event,state_->Options.CameraControls,
            state_->Height > 0 ? state_->Height : state_->Options.Height)) { state_->AutoFrame = false; }
        return Result<void>::Success();
    } catch (...) { return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument, "Check the input viewport size and current camera.")); }
}

Result<void> Viewer::Run(const ViewerRunOptions& options) {
    auto ready = Ready(*state_); if (!ready) { return ready; }
    if (state_->Running || state_->HasRun) {
        return Result<void>::Failure({ErrorCode::InvalidState, "This Viewer has already entered its standalone event loop.", "Use one standalone Run() session per process.", {}});
    }
    try {
        (void)state_->World.MainCamera.ViewProjection(state_->Aspect());
        state_->World.Sun.Validate();
        // Keep callbacks and limits alive/stable even if the caller edits its
        // original parameter object while the blocking session is running.
        const auto snapshot = options;
        return detail::RunStandalone(*this,*state_,snapshot);
    } catch (...) { return Result<void>::Failure(detail::CurrentException(ErrorCode::InvalidArgument, "Check the Scene camera, light and ViewerOptions.")); }
}

UiCanvas& Viewer::GetUi() noexcept {return state_->Ui;}
const UiCanvas& Viewer::GetUi() const noexcept {return state_->Ui;}

void Viewer::RequestClose() noexcept { if (state_->Running.load()) { state_->CloseRequested.store(true); } }
Result<TelemetrySnapshot> Viewer::GetTelemetry() const {
    if (std::this_thread::get_id() != state_->Owner) {return Result<TelemetrySnapshot>::Failure({ErrorCode::WrongThread,"Read telemetry on the Viewer owner thread.","Copy a snapshot before sharing it with other threads.",{}});}
    try {
        if (state_->ReadTelemetry) {return Result<TelemetrySnapshot>::Success(state_->ReadTelemetry());}
        if (state_->LastTelemetry) {return Result<TelemetrySnapshot>::Success(*state_->LastTelemetry);}
        return Result<TelemetrySnapshot>::Failure({detail::GraphicsRuntimeAvailable() ? ErrorCode::InvalidState:ErrorCode::UnsupportedFeature,"No graphics telemetry session is available.","Use SystemInfo/SystemMonitor without graphics, or query during/after Viewer::Run.",{}});
    } catch (...) {return Result<TelemetrySnapshot>::Failure(detail::CurrentException(ErrorCode::Rendering,"Cannot collect the telemetry snapshot."));}
}
bool Viewer::IsRunning() const noexcept { return state_->Running.load(); }

} // namespace lv
