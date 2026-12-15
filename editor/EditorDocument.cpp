#include <minvex/EditorDocument.h>
#include <minvex/Terrain.h>
#include "CameraController.h"

#include <algorithm>

namespace lv {
namespace {
template<typename Function>
auto Edit(Function function) -> Result<decltype(function())> {
    using T = decltype(function());
    try {
        if constexpr (std::is_void_v<T>) { function(); return Result<void>::Success(); }
        else { return Result<T>::Success(function()); }
    } catch (const AnimationEventOverflow& e) {
        return Result<T>::Failure({ErrorCode::InsufficientResource,e.what(),"Poll animation events before retrying the update.",{}});
    } catch (const AnimationEventCallbackError& e) {
        return Result<T>::Failure({ErrorCode::CallbackFailure,e.what(),"The callback snapshot was attempted once.",{}});
    } catch (const std::bad_alloc& e) {
        return Result<T>::Failure({ErrorCode::InsufficientResource,e.what(),"Reduce the document size and import budgets.",{}});
    } catch (const std::length_error& e) {
        return Result<T>::Failure({ErrorCode::InsufficientResource,e.what(),"Reduce the affected Scene resource budget.",{}});
    } catch (const ImportError& e) {
        const auto code = e.Code == ImportErrorCode::UnsupportedFeature ? ErrorCode::UnsupportedFeature :
            e.Code == ImportErrorCode::ResourceLimit ? ErrorCode::InsufficientResource :
            e.Code == ImportErrorCode::InvalidData ? ErrorCode::InvalidData : ErrorCode::AssetLoad;
        return Result<T>::Failure({code,e.what(),"Check the model path, dependencies and supported import features.",{}});
    } catch (const std::invalid_argument& e) {
        return Result<T>::Failure({ErrorCode::InvalidArgument,e.what(),"Check the object/asset handle, parent and numeric values.",{}});
    } catch (const std::exception& e) {
        return Result<T>::Failure({ErrorCode::InvalidState,e.what(),"Check the document state and available resources.",{}});
    }
}
}
void EditorDocument::Snapshot::RestoreTransform(SceneObject& object) noexcept {
    object.LocalTransform=Local;
    object.Parent=Parent;
    object.AttachmentSocket.swap(Socket);
}
std::unique_ptr<EditorDocument::Snapshot> EditorDocument::Capture(bool compact, ObjectId edited) const {
    auto s=std::make_unique<Snapshot>();
    s->Selection=selection_;
    s->Revision=revision_;
    s->Compact=compact;
    if (compact) {
        if (edited) {
            const auto& object=world_.GetObject(edited);
            s->Local=object.LocalTransform;
            s->Parent=object.Parent;
            s->Socket=object.AttachmentSocket;
            s->Edited=edited;
        }
        return s;
    }
    s->Registry=registry_;s->Library=library_;
    s->World.objects_=world_.objects_;s->World.userKeys_=world_.userKeys_;s->World.order_=world_.order_;s->World.MainCamera=world_.MainCamera;s->World.Sun=world_.Sun;s->World.Ambient=world_.Ambient;s->World.LocalShadowResolution=world_.LocalShadowResolution;s->World.PointLights=world_.PointLights;s->World.SpotLights=world_.SpotLights;s->World.RectLights=world_.RectLights;
    s->World.panorama_=world_.panorama_;
    s->World.atmosphereSky_=world_.atmosphereSky_;
    s->World.water_=world_.water_;
    s->World.environmentLighting_=world_.environmentLighting_;
    s->World.sectionPlane_=world_.sectionPlane_;
    world_.CopyParticleEffectsTo(s->World);
    world_.CopyGarmentClothTo(s->World);
    return s;
}
void EditorDocument::Restore(std::unique_ptr<Snapshot> s) noexcept {
    if (s->Compact) {
        if (s->Edited) s->RestoreTransform(world_.objects_.at(s->Edited));
        selection_=s->Selection;
        revision_=s->Revision;
        dirty_=revision_!=savedRevision_;
        return;
    }
    s->World.ReuseParticlePreviewsFrom(world_);
    registry_=std::move(s->Registry);world_=std::move(s->World);library_=std::move(s->Library);selection_=s->Selection;revision_=s->Revision;dirty_=revision_ != savedRevision_;
}
void EditorDocument::KeepUndo(std::unique_ptr<Snapshot> s) noexcept {
    s->World.ClearAnimationEventQueues();undo_.push_back(std::move(s));if (undo_.size()>32) {undo_.erase(undo_.begin());}redo_.clear();
}
void EditorDocument::ClearHistory() noexcept {undo_.clear();redo_.clear();pendingEdit_.reset();revision_=savedRevision_=nextRevision_=0;}
void EditorDocument::PrepareChange(ObjectId transformObject) {
    auto& before=*pendingEdit_;
    if (!before.Compact || (transformObject && before.Edited==transformObject)) return;
    // Promote before a second object or any other kind of mutation. Rebuild
    // the original group state even if the first drag already moved the object.
    auto next=Capture(transformObject && !before.Edited,transformObject);
    if (before.Edited) before.RestoreTransform(next->World.objects_.at(before.Edited));
    next->Selection=before.Selection;
    next->Revision=before.Revision;
    pendingEdit_=std::move(next);
}
template<class Function> auto EditorDocument::Change(Function function, ObjectId transformObject) -> Result<decltype(function())> {
    using T=decltype(function());
    if (pendingEdit_) {
        auto result=Edit([&]() -> T { PrepareChange(transformObject); return function(); });
        if (!result) (void)CancelEdit();
        return result;
    }
    return Edit([&]() -> T {
        auto before=Capture();undo_.reserve(undo_.size()+1);
        try {
            if constexpr (std::is_void_v<T>) {function();if (revision_ != before->Revision) {KeepUndo(std::move(before));}}
            else {auto result=function();if (revision_ != before->Revision) {KeepUndo(std::move(before));}return result;}
        }catch (...) {Restore(std::move(before));throw;}
    });
}
template<class Function> Result<void> EditorDocument::ChangeAnimation(ObjectId object,Function function) {return Change([&] {function(world_.GetAnimation(object));MarkChanged();});}
Result<void> EditorDocument::BeginEdit() {return BeginGroup(true);}
Result<void> EditorDocument::BeginGroup(bool allowCompact) {
    return Edit([&] {
        if (pendingEdit_) throw std::logic_error("An edit group is already active.");
        // Preview ticks on dynamic scenes also have to roll back on cancellation.
        const bool compact=allowCompact && !world_.particles_ && !world_.atmosphereSky_ && !world_.water_
            && world_.cloths_.empty() && world_.handbags_.empty()
            && std::none_of(world_.objects_.begin(),world_.objects_.end(),
                [](const auto& item) {return item.second.Animation.NeedsEvaluation();});
        undo_.reserve(undo_.size()+1);
        pendingEdit_=Capture(compact);
    });
}
Result<void> EditorDocument::CommitEdit() {return Edit([&] {if (!pendingEdit_) {throw std::logic_error("No edit group is active.");}if (revision_ != pendingEdit_->Revision) {KeepUndo(std::move(pendingEdit_));}pendingEdit_.reset();});}
Result<void> EditorDocument::CancelEdit() {return Edit([&] {if (!pendingEdit_) {throw std::logic_error("No edit group is active.");}Restore(std::move(pendingEdit_));world_.ClearAnimationEventQueues();});}
Result<void> EditorDocument::Undo() {
    return Edit([&] {
        if (!CanUndo()) throw std::logic_error("No committed edit is available to undo.");
        auto current=Capture(undo_.back()->Compact,undo_.back()->Edited);
        current->World.ClearAnimationEventQueues();
        redo_.push_back(std::move(current));
        Restore(std::move(undo_.back()));
        undo_.pop_back();
        world_.ClearAnimationEventQueues();
    });
}
Result<void> EditorDocument::Redo() {
    return Edit([&] {
        if (!CanRedo()) throw std::logic_error("No committed edit is available to redo.");
        auto current=Capture(redo_.back()->Compact,redo_.back()->Edited);
        current->World.ClearAnimationEventQueues();
        undo_.push_back(std::move(current));
        Restore(std::move(redo_.back()));
        redo_.pop_back();
        world_.ClearAnimationEventQueues();
    });
}
Result<void> EditorDocument::ClearUndoHistory() {return Edit([&] {if (pendingEdit_) {throw std::logic_error("Finish the active edit before clearing history.");}undo_.clear();redo_.clear();});}
void EditorDocument::New() {
    world_ = Scene{}; library_.clear(); registry_.Clear(); path_.clear(); selection_ = NoObject; dirty_ = false;
    ClearHistory();
}
Result<void> EditorDocument::Open(const std::filesystem::path& path) {
    auto absolute = Edit([&] { return std::filesystem::absolute(path).lexically_normal(); });
    if (!absolute) { return Result<void>::Failure(absolute.Error()); }
    AssetRegistry registry;
    auto loaded = LoadScene(path,registry);
    if (!loaded) { return Result<void>::Failure(loaded.Error()); }
    std::erase_if(loaded.Value().Assets,[](const ModelHandle& model) { return model->Terrain || model->Human || model->Garment; });
    world_ = std::move(loaded.Value().World); library_ = std::move(loaded.Value().Assets);
    registry_ = std::move(registry); path_ = std::move(absolute).Value(); selection_ = NoObject; dirty_ = false;
    ClearHistory();
    return Result<void>::Success();
}
Result<void> EditorDocument::Save(const std::filesystem::path& path) {
    if (pendingEdit_) {return Result<void>::Failure({ErrorCode::InvalidState,"Finish or cancel the active edit before saving.","Release the gizmo or press Escape.",path});}
    auto absolute = Edit([&] { return std::filesystem::absolute(path).lexically_normal(); });
    if (!absolute) { return Result<void>::Failure(absolute.Error()); }
    for (const auto& model:library_) {
        for (const auto& source:model->Dependencies) {
            std::error_code error;
            if (absolute.Value() == source.lexically_normal() || std::filesystem::equivalent(absolute.Value(),source,error)) {
                return Result<void>::Failure({ErrorCode::InvalidArgument,"A Scene cannot overwrite one of its source assets/resources.","Choose a different Scene file name.",absolute.Value()});
            }
        }
    }
    auto saved = SaveScene(world_,path,library_);
    if (saved) { path_ = std::move(absolute).Value(); savedRevision_=revision_;dirty_ = false; }
    return saved;
}
Result<ObjectId> EditorDocument::OpenModel(const std::filesystem::path& path,const ImportSettings& settings,float aspect) {
    auto preview=PreviewModel(path,settings);if (!preview) {return Result<ObjectId>::Failure(preview.Error());}return OpenPreparedModel(preview.Value(),aspect);
}
Result<ModelHandle> EditorDocument::PreviewModel(const std::filesystem::path& path,const ImportSettings& settings) const {
    auto result=Edit([&] {return registry_.PrepareModel(path,settings);});
    if (!result) {auto error=result.Error();error.SourcePath=path;return Result<ModelHandle>::Failure(std::move(error));}return result;
}
Result<ObjectId> EditorDocument::OpenPreparedModel(ModelHandle model,float aspect) {
    static_assert(std::is_nothrow_move_assignable_v<EditorDocument>);
    auto result = Edit([&] {
        EditorDocument next;
        const auto registered=next.registry_.AddPrepared(model);
        next.library_.push_back(registered);
        const auto id = next.world_.AddModel(registered);
        if (registered->Format == AssetFormat::Gltf) {
            next.world_.SetEnvironmentLighting({.Studio=true});
        }
        next.world_.MainCamera = detail::FitSceneCamera(next.world_,aspect);
        next.selection_ = id; next.MarkChanged();
        *this = std::move(next);
        return id;
    });
    if (!result) {auto error=result.Error();if (model) {error.SourcePath=model->SourcePath;}return Result<ObjectId>::Failure(std::move(error));}
    return result;
}
Result<AssetId> EditorDocument::CommitImport(ModelHandle model,bool place) {
    auto result=Change([&] {
        auto registry=registry_;const auto imported=registry.AddPrepared(model);auto library=library_;
        const bool added=std::find(library.begin(),library.end(),imported) == library.end();if (added) {library.push_back(imported);}
        ObjectId instance=NoObject;
        if (place) {
            instance=world_.AddModel(imported);
            const auto& environment=world_.GetEnvironmentLighting();
            if (world_.Size()==1 && imported->Format==AssetFormat::Gltf && !environment.Studio && !environment.Map) {
                world_.SetEnvironmentLighting({.Studio=true});
            }
        }
        registry_=std::move(registry);library_=std::move(library);if (place) {selection_=instance;}if (added || place) {MarkChanged();}return imported->Id;
    });
    if (!result) {auto error=result.Error();if (model) {error.SourcePath=model->SourcePath;}return Result<AssetId>::Failure(std::move(error));}return result;
}
Result<AssetId> EditorDocument::ImportModel(const std::filesystem::path& path, const ImportSettings& settings) {
    auto result = Change([&] {
        auto model = registry_.LoadModel(path,settings);
        if (std::find(library_.begin(),library_.end(),model) == library_.end()) { library_.push_back(model); MarkChanged(); }
        return model->Id;
    });
    if (!result) { auto error = result.Error(); error.SourcePath = path; return Result<AssetId>::Failure(std::move(error)); }
    return result;
}
Result<ObjectId> EditorDocument::PlaceModel(AssetId asset, const Transform& transform, ObjectId parent) {
    return Change([&] {
        auto model = registry_.Find(asset);
        if (!model) { throw std::invalid_argument("Asset is not imported in this document."); }
        const auto id = world_.AddModel(std::move(model),transform,parent); selection_ = id; MarkChanged(); return id;
    });
}
Result<void> EditorDocument::SetModel(ObjectId object, AssetId asset) {
    return Change([&] {
        auto model = asset ? registry_.Find(asset) : ModelHandle{};
        if (asset && !model) { throw std::invalid_argument("Asset is not imported in this document."); }
        if (world_.GetObject(object).Model == model) { return; }
        world_.SetModel(object,std::move(model));
        MarkChanged();
    });
}
Result<ObjectId> EditorDocument::CreateTerrain(const TerrainGrid& grid) {
    return Change([&] {
        const auto id = world_.AddModel(MakeTerrainModel(grid));
        world_.SetName(id,"Terrain");
        selection_ = id;
        MarkChanged();
        return id;
    });
}
Result<void> EditorDocument::SetTerrain(ObjectId object, const TerrainGrid& grid) {
    return Change([&] {
        const auto& previous = world_.GetObject(object);
        if (!previous.Model || !previous.Model->Terrain) { throw std::invalid_argument("Select an editable terrain object."); }
        auto overrides = previous.MaterialOverrides;
        const auto model = MakeTerrainModel(grid);
        for (auto& entry : overrides) {
            auto& material = entry.second;
            for (auto map : {&MaterialAsset::BaseColorTexture,&MaterialAsset::NormalTexture,
                             &MaterialAsset::MetallicRoughnessTexture,&MaterialAsset::EmissiveTexture,&MaterialAsset::OcclusionTexture}) {
                auto& index = material.*map;
                if (index && *index >= model->Textures.size()) { index.reset(); }
            }
        }
        world_.SetModel(object,model);
        world_.objects_.at(object).MaterialOverrides.swap(overrides);
        MarkChanged();
    });
}
Result<ObjectId> EditorDocument::CreateHuman(HumanPreset preset, const HumanMeasurements& measurements) {
    return Change([&] {
        const auto id = world_.AddModel(MakeHumanModel(preset, measurements));
        selection_ = id;
        MarkChanged();
        return id;
    });
}
Result<void> EditorDocument::SetHumanMeasurements(ObjectId object, const HumanMeasurements& measurements) {
    return Change([&] {
        const auto previous = world_.GetObject(object).Model;
        world_.SetHumanMeasurements(object, measurements);
        if (world_.GetObject(object).Model != previous) { MarkChanged(); }
    });
}
Result<ObjectId> EditorDocument::WearGarment(ObjectId human,const GarmentSpec& spec) {
    return Change([&] {
        selection_ = world_.WearGarment(human,spec);
        MarkChanged();
        return selection_;
    });
}
Result<void> EditorDocument::SetGarment(ObjectId object,const GarmentSpec& spec) {
    return Change([&] {
        const auto before = world_.GetObject(object).Model;
        world_.SetGarment(object,spec);
        if (before != world_.GetObject(object).Model) { MarkChanged(); }
    });
}
Result<void> EditorDocument::UpdateGarmentPreview(double deltaSeconds) {
    return Edit([&] { if (world_.HasGarmentDynamics()) { world_.UpdateCloth(deltaSeconds); } });
}
Result<void> EditorDocument::ReimportModel(AssetId asset) {
    auto previous = registry_.Find(asset);
    if (!previous) {return Result<void>::Failure({ErrorCode::InvalidHandle,"Asset is not imported in this document.","Use an Asset ID from the imported library.",{}});}
    auto result = Change([&] {
        auto registry = registry_;
        auto replacement = registry.ReimportModel(asset);
        auto library = library_;
        for (auto& model : library) {if (model == previous) {model = replacement;}}
        (void)world_.ReplaceModel(previous,replacement);
        registry_ = std::move(registry); library_.swap(library); MarkChanged();
    });
    if (!result) {auto error = result.Error(); error.SourcePath = previous->SourcePath;return Result<void>::Failure(std::move(error));}
    return result;
}
Result<ObjectId> EditorDocument::CreateObject(std::string name, ObjectId parent) {
    return Change([&] { const auto id = world_.CreateObject(std::move(name),parent); selection_ = id; MarkChanged(); return id; });
}
Result<ObjectId> EditorDocument::CreateParticleObject(ParticleEffectHandle effect, std::uint32_t seed, ObjectId parent) {
    return Change([&] {
        if (!effect) { throw std::invalid_argument("Choose an effect for the new particle object."); }
        const auto id = world_.CreateObject("Particle Effect", parent);
        world_.SetParticleEffect(id, std::move(effect), seed);
        world_.SeekParticles(id, 0);
        selection_ = id;
        MarkChanged();
        return id;
    });
}
Result<void> EditorDocument::SetParticleEffect(ObjectId object, ParticleEffectHandle effect, std::uint32_t seed) {
    return Change([&] {
        const auto previous = world_.GetParticleEffect(object);
        if (previous.Effect == effect && (!effect || previous.Seed == seed)) { return; }
        const auto time = previous ? world_.ParticleTime(object) : 0;
        world_.SetParticleEffect(object, effect, seed);
        if (effect) { world_.SeekParticles(object, time); }
        MarkChanged();
    });
}
Result<void> EditorDocument::SeekParticles(ObjectId object, double seconds) {
    return Edit([&] { world_.SeekParticles(object, seconds); });
}
Result<void> EditorDocument::UpdateParticles(double deltaSeconds) {
    return Edit([&] { world_.UpdateParticles(deltaSeconds); });
}
Result<ParticleEventBatch> EditorDocument::PollParticleEvents() {
    return Edit([&] { return world_.PollParticleEvents(); });
}
Result<void> EditorDocument::CommitReimport(AssetId asset,ModelHandle candidate) {
    const auto previous=registry_.Find(asset);if (!previous) {return Result<void>::Failure({ErrorCode::InvalidHandle,"Unknown imported asset.","Select an imported asset.",{}});}
    return Change([&] {auto registry=registry_;auto replacement=registry.ReplacePrepared(asset,std::move(candidate));auto library=library_;for (auto& model:library) {if (model == previous) {model=replacement;}}(void)world_.ReplaceModel(previous,replacement);registry_=std::move(registry);library_.swap(library);MarkChanged();});
}
Result<void> EditorDocument::Select(ObjectId object) {
    return Edit([&] { if (object) { (void)world_.GetObject(object); } selection_ = object; });
}
Result<void> EditorDocument::RemoveObject(ObjectId object) {
    return Change([&] { world_.RemoveObject(object); if (!world_.Contains(selection_)) { selection_ = NoObject; } MarkChanged(); });
}
Result<void> EditorDocument::RenameObject(ObjectId object, std::string name) {
    return Change([&] { world_.SetName(object,std::move(name)); MarkChanged(); });
}
Result<void> EditorDocument::SetParent(ObjectId object, ObjectId parent) {
    return Change([&] { world_.SetParent(object,parent); MarkChanged(); },object);
}
Result<void> EditorDocument::SetUserKey(ObjectId object, std::string key) {
    return Change([&] {
        if (world_.GetObject(object).UserKey == key) return;
        world_.SetUserKey(object, std::move(key));
        MarkChanged();
    });
}
Result<void> EditorDocument::SetTransform(ObjectId object, const Transform& transform) {
    return Change([&] { world_.SetTransform(object,transform); MarkChanged(); },object);
}
Result<void> EditorDocument::SetSharedSkeleton(ObjectId object, SharedSkeletonHandle skeleton) { return Change([&] { world_.SetSharedSkeleton(object, std::move(skeleton)); MarkChanged(); }); }
Result<void> EditorDocument::SetLeaderPose(ObjectId follower, ObjectId leader) { return Change([&] { world_.SetLeaderPose(follower, leader); MarkChanged(); }); }
Result<void> EditorDocument::SetSocket(ObjectId object, const SkeletonSocket& socket) { return Change([&] { world_.SetSocket(object, socket); MarkChanged(); }); }
Result<void> EditorDocument::RemoveSocket(ObjectId object, std::string_view name) { return Change([&] { world_.RemoveSocket(object, name); MarkChanged(); }); }
Result<ObjectId> EditorDocument::CreateAttachmentNode(ObjectId parent, std::string socket, const Transform& relative, std::string name) { return Change([&] { const auto id = world_.CreateAttachmentNode(parent, std::move(socket), relative, std::move(name)); selection_ = id; MarkChanged(); return id; }); }
Result<void> EditorDocument::AttachToSocket(ObjectId object, ObjectId parent, std::string socket, const Transform& relative) { return Change([&] { world_.AttachToSocket(object, parent, std::move(socket), relative); MarkChanged(); }); }
Result<void> EditorDocument::DetachFromSocket(ObjectId object, bool keepWorld) { return Change([&] { world_.DetachFromSocket(object, keepWorld); MarkChanged(); }); }
Result<void> EditorDocument::SetWorldTransform(ObjectId object,const Mat4& world) {
    return Change([&] {world_.SetWorldTransform(object,world);MarkChanged();},object);
}
Result<void> EditorDocument::SetVisible(ObjectId object, bool visible) {
    return Change([&] { world_.SetVisible(object,visible); MarkChanged(); });
}
Result<void> EditorDocument::SetCamera(const Camera& camera) {
    return Change([&] { (void)camera.ViewProjection(1); world_.MainCamera = camera; MarkChanged(); });
}
Result<void> EditorDocument::SetLight(const DirectionalLight& light) {
    return Change([&] { light.Validate(); world_.Sun = light; MarkChanged(); });
}
Result<void> EditorDocument::SetLocalLights(std::vector<PointLight> points,std::vector<SpotLight> spots) {
    return SetLocalLights(std::move(points),std::move(spots),world_.RectLights);
}
Result<void> EditorDocument::SetAmbientLight(const AmbientLight& light) {return Change([&] {light.Validate();world_.Ambient=light;MarkChanged();});}
Result<void> EditorDocument::SetEnvironmentLighting(EnvironmentLighting lighting) {
    return Change([&] {world_.SetEnvironmentLighting(std::move(lighting));MarkChanged();});
}
Result<void> EditorDocument::SetAtmosphereSky(std::optional<AtmosphereSky> sky) {
    return Change([&] { world_.SetAtmosphereSky(std::move(sky)); MarkChanged(); });
}
Result<void> EditorDocument::SetAtmospherePreset(AtmospherePreset preset) {
    return Change([&] { world_.SetAtmospherePreset(preset); MarkChanged(); });
}
Result<void> EditorDocument::SetWaterSurface(std::optional<WaterSurface> water) {
    return Change([&] { world_.SetWaterSurface(std::move(water)); MarkChanged(); });
}
Result<void> EditorDocument::SetLocalShadowResolution(int resolution) {return Change([&] {Scene candidate;candidate.LocalShadowResolution=resolution;candidate.ValidateLighting();world_.LocalShadowResolution=resolution;MarkChanged();});}
Result<void> EditorDocument::SetLocalLights(std::vector<PointLight> points,std::vector<SpotLight> spots,std::vector<RectLight> rects) {
    return Change([&] {Scene candidate;candidate.PointLights=std::move(points);candidate.SpotLights=std::move(spots);candidate.RectLights=std::move(rects);candidate.ValidateLighting();world_.PointLights=std::move(candidate.PointLights);world_.SpotLights=std::move(candidate.SpotLights);world_.RectLights=std::move(candidate.RectLights);MarkChanged();});
}
Result<void> EditorDocument::PlayAnimation(ObjectId object, std::size_t clip) { return ChangeAnimation(object,[&](auto& p) { p.Play(clip); }); }
Result<void> EditorDocument::CrossFadeAnimation(ObjectId object,std::size_t clip,double duration) {return ChangeAnimation(object,[&](auto& p) {p.CrossFade(clip,duration);});}
Result<void> EditorDocument::PlayBlendTree(ObjectId object,BlendTreeHandle tree,bool restart) {return ChangeAnimation(object,[&](auto& p){p.PlayBlendTree(std::move(tree),restart);});}
Result<void> EditorDocument::SetBlendParameter(ObjectId object,std::string_view name,float value) {return ChangeAnimation(object,[&](auto& p){p.SetBlendParameter(name,value);});}
Result<void> EditorDocument::SeekBlendTree(ObjectId object,double phase,AnimationSeekEvents events) {return ChangeAnimation(object,[&](auto& p){p.SeekBlendTree(phase,events);});}
Result<void> EditorDocument::SetAnimationEvents(ObjectId object,std::size_t clip,std::span<const AnimationEvent> events) {return ChangeAnimation(object,[&](auto& p){p.SetAnimationEvents(clip,events);});}
Result<void> EditorDocument::ResetAnimationEvents(ObjectId object,std::size_t clip) {return ChangeAnimation(object,[&](auto& p){p.ResetAnimationEvents(clip);});}
Result<std::vector<SceneAnimationEvent>> EditorDocument::PollAnimationEvents() {return Edit([&]{return world_.PollAnimationEvents();});}
Result<std::size_t> EditorDocument::DispatchAnimationEvents(std::function<void(const SceneAnimationEvent&)> callback) {return Edit([&]{return world_.DispatchAnimationEvents(std::move(callback));});}
Result<void> EditorDocument::SetAdditiveAnimation(ObjectId object,std::size_t clip,float weight,const PoseAsset& reference,std::span<const float> mask) {return ChangeAnimation(object,[&](auto& p){p.SetAdditiveAnimation(clip,weight,reference,mask);});}
Result<void> EditorDocument::RestoreAdditiveAnimation(ObjectId object,const AdditiveAnimationState& state) {return ChangeAnimation(object,[&](auto& p){p.RestoreAdditiveAnimation(state);});}
Result<void> EditorDocument::SetAdditiveWeight(ObjectId object,float weight) {return ChangeAnimation(object,[&](auto& p){p.SetAdditiveWeight(weight);});}
Result<void> EditorDocument::SetAdditiveMask(ObjectId object,std::span<const float> mask) {return ChangeAnimation(object,[&](auto& p){p.SetAdditiveMask(mask);});}
Result<void> EditorDocument::SeekAdditive(ObjectId object,double seconds) {return ChangeAnimation(object,[&](auto& p){p.SeekAdditive(seconds);});}
Result<void> EditorDocument::ClearAdditiveAnimation(ObjectId object) {return ChangeAnimation(object,[](auto& p){p.ClearAdditiveAnimation();});}
Result<void> EditorDocument::SetMaterial(ObjectId object,std::size_t index,const MaterialAsset& material) {return Change([&] {world_.SetMaterial(object,index,material);MarkChanged();});}
Result<void> EditorDocument::ResetMaterial(ObjectId object,std::size_t index) {return Change([&] {world_.ResetMaterial(object,index);MarkChanged();});}
Result<void> EditorDocument::SetMorphWeights(ObjectId object,JointId node,std::span<const float> weights) {return ChangeAnimation(object,[&](auto& player){player.SetMorphWeights(node,weights);});}
Result<void> EditorDocument::ClearMorphWeights(ObjectId object,JointId node) {return ChangeAnimation(object,[&](auto& player){player.ClearMorphWeights(node);});}
Result<void> EditorDocument::PauseAnimation(ObjectId object) { return ChangeAnimation(object,[](auto& p) { p.Pause(); }); }
Result<void> EditorDocument::ResumeAnimation(ObjectId object) { return ChangeAnimation(object,[](auto& p) { p.Resume(); }); }
Result<void> EditorDocument::StopAnimation(ObjectId object) { return ChangeAnimation(object,[](auto& p) { p.Stop(); }); }
Result<void> EditorDocument::SeekAnimation(ObjectId object, double seconds,AnimationSeekEvents events) { return ChangeAnimation(object,[&](auto& p) { p.Seek(seconds,events); }); }
Result<void> EditorDocument::SetAnimationSpeed(ObjectId object, double speed) { return ChangeAnimation(object,[&](auto& p) { p.SetSpeed(speed); }); }
Result<void> EditorDocument::SetAnimationLoop(ObjectId object, bool loop) { return ChangeAnimation(object,[&](auto& p) { p.SetLoop(loop); }); }
Result<void> EditorDocument::SetJointPose(ObjectId object, JointId joint, const Transform& local) { return ChangeAnimation(object,[&](auto& p) { p.SetJointOverride(joint,local); }); }
Result<void> EditorDocument::ClearJointPose(ObjectId object, JointId joint) { return ChangeAnimation(object,[&](auto& p) { p.ClearJointOverride(joint); }); }
Result<void> EditorDocument::ClearPoseOverrides(ObjectId object) { return ChangeAnimation(object,[](auto& p) { p.ClearOverrides(); }); }
Result<void> EditorDocument::ResetPose(ObjectId object) { return ChangeAnimation(object,[](auto& p) { p.ResetPose(); }); }
Result<void> EditorDocument::ApplyPose(ObjectId object, const PoseAsset& pose) { return ChangeAnimation(object,[&](auto& p) { p.ApplyPose(pose); }); }
Result<void> EditorDocument::UpdateAnimations(double deltaSeconds) {
    return Edit([&] { world_.UpdateAnimations(deltaSeconds); world_.AdvanceAtmosphere(deltaSeconds); world_.AdvanceWater(deltaSeconds); });
}
Result<void> EditorDocument::SavePoseFile(ObjectId object, const std::filesystem::path& path, bool overridesOnly) const {
    auto captured = Edit([&] {
        const auto& instance = world_.GetObject(object);
        if (!instance.Model) { throw std::invalid_argument("Select a model instance to save a pose."); }
        if (overridesOnly) { return instance.Animation.Overrides(); }
        if (!instance.LeaderPose) { return instance.Animation.CapturePose("Saved Pose"); }
        auto result = ReferencePose(instance.Model->Skeleton); result.Name = "Saved Pose";
        const auto pose = world_.EvaluatePose(object);
        for (auto& joint : result.Joints) { joint.Local = DecomposeTRS(pose.Local.at(joint.Joint)); }
        return result;
    });
    if (!captured) { return Result<void>::Failure(captured.Error()); }
    return lv::SavePose(captured.Value(),world_.GetObject(object).Model->Skeleton,path);
}
Result<void> EditorDocument::LoadPoseFile(ObjectId object, const std::filesystem::path& path) {
    auto selected = Edit([&] {
        const auto& instance = world_.GetObject(object);
        if (!instance.Model) { throw std::invalid_argument("Select a model instance to load a pose."); } return instance.Model;
    });
    if (!selected) { return Result<void>::Failure(selected.Error()); }
    auto loaded = lv::LoadPose(path,selected.Value()->Skeleton);
    if (!loaded) { return Result<void>::Failure(loaded.Error()); }
    return ApplyPose(object,loaded.Value());
}
} // namespace lv
