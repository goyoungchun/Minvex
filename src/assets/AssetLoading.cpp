#include <minvex/AssetLoading.h>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <cmath>
#include <algorithm>
namespace lv {
namespace {
Error ImportFailure(const std::filesystem::path& path) {try {throw;}catch (const ImportError& e) {return {e.Code == ImportErrorCode::Io ? ErrorCode::AssetLoad:e.Code == ImportErrorCode::ResourceLimit ? ErrorCode::InsufficientResource:e.Code == ImportErrorCode::UnsupportedFeature ? ErrorCode::UnsupportedFeature:ErrorCode::InvalidData,e.what(),"Correct the source and retry; the existing Scene was not changed.",path};}catch (const std::bad_alloc& e) {return {ErrorCode::InsufficientResource,e.what(),"Reduce import size.",path};}catch (const std::exception& e) {return {ErrorCode::InvalidData,e.what(),"Check the importer and source data.",path};}catch (...) {return {ErrorCode::AssetLoad,"Importer threw an unknown exception.","Check the custom importer.",path};}}
Error Unknown() {return {ErrorCode::InvalidHandle,"Unknown asset load ID.","Use an ID retained by this loader.",{}};}
void ValidateWatchedModel(const ModelHandle& model) {
    if (!model || !model->Id || model->SourcePath.empty()) {
        throw std::invalid_argument("Watch requires a prepared source asset.");
    }
}
auto FileStamp(const std::filesystem::path& path) {
    std::error_code error;
    const auto time = std::filesystem::last_write_time(path,error);
    const auto size = std::filesystem::file_size(path,error);
    return std::pair{time,size}; // Both non-throwing overloads return sentinels on error.
}
}
struct AssetLoader::Impl {
    struct Job {std::filesystem::path Path;ImportSettings Settings;ImporterRegistry Importers;AssetLoadSnapshot Snapshot;};
    mutable std::mutex Mutex;std::condition_variable_any Wake;std::deque<std::shared_ptr<Job>> Queue;std::unordered_map<AssetLoadId,std::shared_ptr<Job>> Jobs;AssetLoadId Next=1;
    std::jthread Worker;
    Impl():Worker([this](std::stop_token stop) {while (!stop.stop_requested()) {
        std::shared_ptr<Job> job;{std::unique_lock lock(Mutex);if (!Wake.wait(lock,stop,[&]{return !Queue.empty();})) {break;}job=Queue.front();Queue.pop_front();if (job->Snapshot.State == AssetLoadState::Cancelled) {continue;}job->Snapshot.State=AssetLoadState::Importing;}
        ModelHandle model;std::optional<Error> failure;try {model=job->Importers.Import(job->Path,job->Settings);}catch (...) {try {failure=ImportFailure(job->Path);}catch (...) {failure=Error{ErrorCode::InsufficientResource,"Import failure metadata allocation failed.","Reduce memory pressure.",{}};}}
        std::lock_guard lock(Mutex);if (job->Snapshot.State != AssetLoadState::Cancelled && !stop.stop_requested()) {job->Snapshot.Model=std::move(model);job->Snapshot.Failure=std::move(failure);job->Snapshot.State=job->Snapshot.Model ? AssetLoadState::Ready:AssetLoadState::Failed;}
    }}) {}
    ~Impl() {Worker.request_stop();Wake.notify_all();} // jthread joins before the other members are destroyed.
};
AssetLoader::AssetLoader():impl_(std::make_unique<Impl>()) {}AssetLoader::~AssetLoader()=default;
Result<AssetLoadId> AssetLoader::Submit(const std::filesystem::path& path,const ImportSettings& settings,ImporterRegistry importers) {
    try {
        if (!importers.Supports(path)) {
            return Result<AssetLoadId>::Failure({ErrorCode::UnsupportedFeature,"Unsupported import extension.","Choose a registered source format.",path});
        }
        auto job = std::make_shared<Impl::Job>();
        job->Path = std::filesystem::absolute(path).lexically_normal();
        job->Settings = settings;
        if (!settings.TextureDirectory.empty()) {
            job->Settings.TextureDirectory = std::filesystem::absolute(settings.TextureDirectory).lexically_normal();
        }
        job->Importers = std::move(importers);
        std::lock_guard lock(impl_->Mutex);
        if (impl_->Jobs.size() >= MaxRetainedJobs) {
            return Result<AssetLoadId>::Failure({ErrorCode::InsufficientResource,"At most 64 retained async jobs are supported.",
                                                "Forget finished jobs before submitting more.",path});
        }
        const auto id = impl_->Next++;
        impl_->Queue.push_back(job);
        try { impl_->Jobs.emplace(id,job); }
        catch (...) { impl_->Queue.pop_back(); throw; }
        impl_->Wake.notify_one();
        return Result<AssetLoadId>::Success(id);
    } catch (...) { return Result<AssetLoadId>::Failure(ImportFailure(path)); }
}
Result<AssetLoadSnapshot> AssetLoader::Poll(AssetLoadId id) const {std::lock_guard lock(impl_->Mutex);const auto it=impl_->Jobs.find(id);if (it == impl_->Jobs.end()) {return Result<AssetLoadSnapshot>::Failure(Unknown());}return Result<AssetLoadSnapshot>::Success(it->second->Snapshot);}
Result<void> AssetLoader::Cancel(AssetLoadId id) {
    AssetLoadSnapshot retired;
    {
        std::lock_guard lock(impl_->Mutex);
        const auto it = impl_->Jobs.find(id);
        if (it == impl_->Jobs.end()) { return Result<void>::Failure(Unknown()); }
        retired = std::move(it->second->Snapshot);
        it->second->Snapshot = {AssetLoadState::Cancelled,{},{}};
    }
    return Result<void>::Success();
}

Result<void> AssetLoader::Forget(AssetLoadId id) {
    // User importer captures and possibly large model buffers must be released
    // outside the mutex. A capture's destructor may itself query the loader.
    std::shared_ptr<Impl::Job> retired;
    {
        std::lock_guard lock(impl_->Mutex);
        const auto it = impl_->Jobs.find(id);
        if (it == impl_->Jobs.end()) { return Result<void>::Failure(Unknown()); }
        const auto state = it->second->Snapshot.State;
        if (state == AssetLoadState::Queued || state == AssetLoadState::Importing) {
            return Result<void>::Failure({ErrorCode::InvalidState,"Job is still importing.","Cancel it before forgetting.",{}});
        }
        retired = std::move(it->second);
        impl_->Jobs.erase(it);
        std::erase(impl_->Queue,retired);
    }
    return Result<void>::Success();
}

AssetHotReload::Entry AssetHotReload::Prepare(ModelHandle model, const Entry* previous) {
    Entry entry{std::move(model),{}};
    const auto add = [&](const std::filesystem::path& path) {
        if (entry.Files.contains(path)) { return; }
        // Changes during an import must be delivered even if its dependency
        // list changed. Only newly introduced files need a fresh baseline.
        if (previous) {
            const auto old = previous->Files.find(path);
            if (old != previous->Files.end()) { entry.Files.insert(*old); return; }
        }
        entry.Files.emplace(path,FileStamp(path));
    };
    add(entry.Model->SourcePath);
    for (const auto& path : entry.Model->Dependencies) { add(path); }
    for (const auto& path : entry.Model->MissingDependencies) { add(path); }
    return entry;
}

void AssetHotReload::Watch(ModelHandle model) {
    ValidateWatchedModel(model);
    for (auto& entry : entries_) {
        if (entry.Model->Id != model->Id) { continue; }
        if (entry.Model != model) { entry = Prepare(std::move(model),&entry); }
        return;
    }
    entries_.push_back(Prepare(std::move(model),nullptr));
}

void AssetHotReload::Synchronize(std::span<const ModelHandle> models) {
    // Viewer and Editor call this every frame. An unchanged registry needs
    // no allocations, metadata reads or pairwise ID comparisons.
    if (std::ranges::equal(models,entries_,{},std::identity{},&Entry::Model)) { return; }
    std::unordered_map<AssetId,std::size_t> positions;
    positions.reserve(models.size());
    std::vector<Entry> next;
    next.reserve(models.size());
    for (const auto& model : models) {
        ValidateWatchedModel(model);
        const auto [it,added] = positions.try_emplace(model->Id,next.size());
        if (added) { next.push_back({model,{}}); }
        else { next[it->second].Model = model; }
    }
    for (const auto& old : entries_) {
        const auto found = positions.find(old.Model->Id);
        if (found == positions.end()) { continue; }
        auto& entry = next[found->second];
        if (entry.Model == old.Model) { entry.Files = old.Files; }
        else { entry = Prepare(entry.Model,&old); }
    }
    for (auto& entry : next) {
        if (entry.Files.empty()) { entry = Prepare(entry.Model,nullptr); }
    }
    std::erase_if(pending_,[&](AssetId id) { return !positions.contains(id); });
    entries_.swap(next);
}

std::vector<AssetId> AssetHotReload::Poll(double now) {
    return PollBatch(now,entries_.size());
}

std::vector<AssetId> AssetHotReload::PollBatch(double now, std::size_t limit) {
    if (!std::isfinite(now) || now<0) { throw std::invalid_argument("Invalid hot-reload clock."); }
    if (lastPoll_ < 0 || now < lastPoll_ || now-lastPoll_ >= 1) {
        const std::unordered_set<AssetId> waiting(pending_.begin(),pending_.end());
        for (auto& entry : entries_) {
            bool dirty = false;
            for (auto& [path,stamp] : entry.Files) {
                const auto current = FileStamp(path);
                if (stamp != current) { stamp = current; dirty = true; }
            }
            if (dirty && !waiting.contains(entry.Model->Id)) { pending_.push_back(entry.Model->Id); }
        }
        lastPoll_ = now;
    }
    if (!limit || pending_.empty()) { return {}; }
    if (limit >= pending_.size()) { return std::exchange(pending_,{}); }
    std::vector<AssetId> changed(pending_.begin(),pending_.begin()+limit);
    pending_.erase(pending_.begin(),pending_.begin()+limit);
    return changed;
}
} // namespace lv
