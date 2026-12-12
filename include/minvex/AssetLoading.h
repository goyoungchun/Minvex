#pragma once
#include <minvex/Asset.h>
#include <minvex/Result.h>
#include <map>
#include <span>
namespace lv {
using AssetLoadId=std::uint64_t;
enum class AssetLoadState { Queued, Importing, Ready, Failed, Cancelled };
struct AssetLoadSnapshot {AssetLoadState State=AssetLoadState::Queued;ModelHandle Model;std::optional<Error> Failure;};
// One bounded CPU worker. Submit/Poll/Cancel/Forget are thread safe; never modifies a Registry/Scene/GPU.
// Cancel is immediate publication cancellation; a running third-party parser finishes privately.
// Destruction requests stop and joins the current import. Custom importer captures must be thread safe.
class AssetLoader final {
public:
    static constexpr std::size_t MaxRetainedJobs = 64;
    AssetLoader();~AssetLoader();
    AssetLoader(const AssetLoader&)=delete;AssetLoader& operator=(const AssetLoader&)=delete;
    // Up to 64 retained requests, including completed and cancelled ones.
    Result<AssetLoadId> Submit(const std::filesystem::path& path,const ImportSettings& settings={},ImporterRegistry importers={});
    Result<AssetLoadSnapshot> Poll(AssetLoadId id) const;
    Result<void> Cancel(AssetLoadId id);
    Result<void> Forget(AssetLoadId id); // Terminal jobs only; releases retained Model/Error.
private:
    struct Impl;std::unique_ptr<Impl> impl_;
};
// Metadata polling of source/loaded/missing dependencies, at most once per second. Owner thread only.
// Poll consumes the change event even if the caller's reload fails, preventing retry storms.
class AssetHotReload {
public:
    void Watch(ModelHandle model);
    // Replace the watch list by ID. Retained paths keep their unread changes.
    void Synchronize(std::span<const ModelHandle> models);
    void Clear() noexcept {entries_.clear();pending_.clear();lastPoll_=-1;}
    std::vector<AssetId> Poll(double now);
    // Poll at the same rate as Poll(), returning up to limit IDs. A zero
    // limit still observes changes. Undelivered IDs remain queued once each.
    std::vector<AssetId> PollBatch(double now, std::size_t limit);
private:
    using Stamp = std::pair<std::filesystem::file_time_type, std::uintmax_t>;
    struct Entry {
        ModelHandle Model;
        std::map<std::filesystem::path, Stamp> Files;
    };
    static Entry Prepare(ModelHandle model, const Entry* previous);
    std::vector<Entry> entries_;
    std::vector<AssetId> pending_;
    double lastPoll_ = -1;
};
}
