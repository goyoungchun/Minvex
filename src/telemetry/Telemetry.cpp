#include <minvex/Telemetry.h>
#include <minvex/Optimization.h>
#include "ResourceSignature.h"
#include "optimization/IndexPacking.h"
#include "renderer/LightMath.h"
#include "renderer/MaterialTextures.h"
#include "renderer/WaterQuality.h"
#include "assets/EnvironmentMap.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_set>

namespace lv {
namespace {
void Time(double t) {if (!std::isfinite(t) || t < 0) {throw std::invalid_argument("Telemetry clocks must be finite and nonnegative.");}}
Metric<double> Measured(double v, const char* source) {return {v,MetricStatus::Measured,source};}
double Percentile(std::vector<double> values) {std::sort(values.begin(),values.end());return values[static_cast<std::size_t>(std::ceil(values.size()*.95))-1];}
std::uint64_t Add(std::uint64_t a,std::uint64_t b) {if (b > UINT64_MAX-a) {throw std::invalid_argument("Resource estimate overflow.");}return a+b;}
std::uint64_t Multiply(std::uint64_t a,std::uint64_t b) {if (a && b > UINT64_MAX/a) {throw std::invalid_argument("Resource estimate overflow.");}return a*b;}
ResourceCost Cost(const Scene& scene,const QualityState& quality,std::uint64_t& signature,int& skyReflectionWidth) {
    scene.ValidateLighting();
    signature=14695981039346656037ull;
    ResourceCost cost;const auto& settings=*quality.Effective;
    cost.RenderTargetBytes=RenderTargetBytes(settings,quality.RenderWidth,quality.RenderHeight);
    if(settings.Lighting==LightingMode::Advanced){if(settings.Pbr&&!scene.RectLights.empty()){cost.TextureBytes+=65536;}if(settings.Shadow!=ShadowMode::Off){cost.RenderTargetBytes+=detail::ShadowLayout(scene).Bytes();}}
    std::unordered_set<const ModelAsset*> assets,terrainNormalArrays;
    std::unordered_map<const ModelAsset*,std::unordered_set<std::size_t>> meshes,images;
    bool usesMeshFallback = false;
    const bool environment = detail::HasEnvironmentLighting(scene,settings);
    bool needsEnvironment = false;
    const auto items = scene.CollectRenderItems();
    for (const auto& item:items) {
        if (assets.insert(item.Model.get()).second) {detail::HashResourceIdentity(signature,item.Model.get());}
        const auto& asset=*item.Model;
        for (const auto& part:asset.Parts) {
            const bool firstMesh=meshes[item.Model.get()].insert(part.MeshIndex).second;
            for (const auto& primitive:asset.Meshes.at(part.MeshIndex).Primitives) {
                if (firstMesh) {
                    cost.BufferBytes=Add(cost.BufferBytes,Add(Multiply(primitive.Geometry.Vertices.size(),sizeof(Vertex)),Multiply(primitive.Geometry.Indices.size(),detail::IndexElementBytes(primitive.Geometry.Vertices.size()))));
                    if (settings.Lod) {for (const auto& lod:primitive.Lods) {cost.BufferBytes=Add(cost.BufferBytes,Multiply(lod.Indices.size(),detail::IndexElementBytes(primitive.Geometry.Vertices.size())));}}cost.BufferBytes=Add(cost.BufferBytes,Multiply(Multiply(primitive.Geometry.Vertices.size(),primitive.MorphTargets.size()),48));
                    usesMeshFallback = true;
                }
                const auto& material = scene.GetMaterial(item.Object,primitive.MaterialIndex);
                needsEnvironment |= environment && detail::UsesPbrMaterial(material);
                const auto textures = detail::SelectMaterialTextures(material,settings,environment);
                const auto countImage = [&](std::optional<std::size_t> texture, bool linear, bool allowCompression=true) {
                    if (!texture) { return; }
                    const auto imageIndex=asset.Textures.at(*texture).ImageIndex;const auto key=imageIndex+(linear ? asset.Images.size():0);
                    if (!images[item.Model.get()].insert(key).second) { return; }
                    const auto& image=asset.Images.at(imageIndex);int w=image.Width,h=image.Height;
                    if (w<=0 || h<=0 || w>32768 || h>32768 || Multiply(Multiply(w,h),4)!=image.Rgba.size()) {throw std::invalid_argument("Invalid source image in resource estimate.");}
                    while (w>settings.MaxTextureSize || h>settings.MaxTextureSize) {w=std::max(1,w/2);h=std::max(1,h/2);}
                    cost.TextureBytes=Add(cost.TextureBytes,TextureMipBytes(w,h,allowCompression &&
                        settings.Compression==TextureCompression::Bc3 && w>=4 && h>=4 && w%4==0 && h%4==0));
                };
                if (const auto* surface=detail::TerrainSurfaceFor(asset)) {
                    countImage(detail::TerrainSplatTexture,true,false);
                    for (std::size_t i=0;i<TerrainLayerCount;++i) { countImage(detail::FirstTerrainTileTexture+i,false); }
                    if (terrainNormalArrays.insert(&asset).second) {
                        const auto [w,h]=detail::TerrainNormalExtent(*surface,settings.MaxTextureSize);
                        if (w) {cost.TextureBytes=Add(cost.TextureBytes,Multiply(TerrainLayerCount,TextureMipBytes(w,h,false)));}
                    }
                }
                countImage(textures.Base,false);
                countImage(textures.Normal,true);
                countImage(textures.MetallicRoughness,true);
                countImage(textures.Emissive,false);
                countImage(textures.Occlusion,true);
            }
        }
    }
    if (usesMeshFallback) {cost.TextureBytes=Add(cost.TextureBytes,detail::MeshFallbackTextureBytes);}
    if (needsEnvironment && detail::HasSkyReflections(scene,settings)) {
        skyReflectionWidth=detail::SkyReflectionWidth(settings);
        cost.RenderTargetBytes = Add(cost.RenderTargetBytes,detail::SkyReflectionBytes(skyReflectionWidth,
            detail::SkyReflectionHdr(settings,quality.Capabilities)));
    } else if (needsEnvironment) {
        const bool detailed = settings.Textures != TextureQuality::Low && settings.MaxTextureSize >= EnvironmentMap::DetailedWidth;
        const auto texels = EnvironmentMap::Texels + (detailed ? EnvironmentMap::DetailedBaseTexels : 0);
        cost.TextureBytes=Add(cost.TextureBytes,texels*8); // Conservative RGBA16F footprint.
        detail::HashEnvironmentResources(signature,scene.GetEnvironmentLighting());
    }
    detail::HashMaterialResources(signature,items,settings,environment);
    detail::HashLightAllocations(signature,scene,settings.Lighting==LightingMode::Advanced,settings.Shadow!=ShadowMode::Off);
    if (const auto& panorama = scene.GetEnvironmentPanorama().Image; panorama && !scene.GetAtmosphereSky()) {
        detail::HashResourceIdentity(signature, panorama.get());
        int width = panorama->Width, height = panorama->Height;
        while (width > settings.MaxTextureSize || height > settings.MaxTextureSize) {
            width = std::max(1, width / 2);
            height = std::max(1, height / 2);
        }
        cost.TextureBytes = Add(cost.TextureBytes, Multiply(Multiply(width, height), 4));
    }
    cost.TotalBytes=Add(cost.RenderTargetBytes,Add(cost.TextureBytes,cost.BufferBytes));return cost;
}
}
void FrameMonitor::Record(double now,double cpuMs,std::uint64_t draws,std::uint64_t triangles) {
    Time(now);Time(cpuMs);
    if (!samples_.empty() && now <= samples_.back().Time) {throw std::invalid_argument("Frame timestamps must strictly increase.");}
    if (!samples_.empty() && now-samples_.back().Time > 2) {samples_.clear();}
    if (samples_.size() == 240) {samples_.erase(samples_.begin());}
    samples_.push_back({now,cpuMs,draws,triangles});++total_;
}
void FrameMonitor::RecordGpu(double now,double ms) {
    Time(now);Time(ms);
    if (!gpuSamples_.empty() && now <= gpuSamples_.back().Time) {throw std::invalid_argument("GPU submission timestamps must strictly increase.");}
    if (!gpuSamples_.empty() && now-gpuSamples_.back().Time > 2) {gpuSamples_.clear();}
    if (gpuSamples_.size() == 240) {gpuSamples_.erase(gpuSamples_.begin());}
    gpuSamples_.push_back({now,ms});
}
FrameStatistics FrameMonitor::Snapshot(double now) const {
    Time(now);FrameStatistics result;result.CapturedAtSeconds=now;result.TotalRenderedFrames=total_;result.SampleCount=samples_.size();
    if (!gpuSamples_.empty()) {
        if (now < gpuSamples_.back().Time) {throw std::invalid_argument("Snapshot time precedes the latest GPU submission.");}
        result.GpuSampleCount=gpuSamples_.size();result.LastGpuSampleAtSeconds=gpuSamples_.back().Time;
        double total=0;std::vector<double> values;values.reserve(gpuSamples_.size());
        for (const auto& sample:gpuSamples_) {total+=sample.Ms;values.push_back(sample.Ms);}
        result.GpuFrameMs=Measured(gpuSamples_.back().Ms,"Latest asynchronous scene GPU timestamp");
        result.AverageGpuMs=Measured(total/gpuSamples_.size(),"Rolling mean asynchronous scene GPU ms");
        result.P95GpuMs=Measured(Percentile(values),"Nearest-rank rolling P95 asynchronous scene GPU ms");
    }
    if (samples_.empty()) {return result;}
    if (now < samples_.back().Time) {throw std::invalid_argument("Snapshot time precedes the latest frame.");}
    const auto& last=samples_.back();result.LastCpuSampleAtSeconds=last.Time;result.DrawCalls=last.Draws;result.Triangles=last.Triangles;
    result.CpuFrameMs=Measured(last.Cpu,"CPU scene submission wall clock");
    double total=0;std::vector<double> cpu,periods;cpu.reserve(samples_.size());
    for (std::size_t i=0;i<samples_.size();++i) {const auto& s=samples_[i];total+=s.Cpu;cpu.push_back(s.Cpu);if (i) {periods.push_back((s.Time-samples_[i-1].Time)*1000);}}
    result.AverageCpuMs=Measured(total/samples_.size(),"Rolling mean scene submission CPU ms");result.P95CpuMs=Measured(Percentile(cpu),"Nearest-rank rolling P95 CPU ms");
    if (!periods.empty()) {const auto interval=samples_.back().Time-samples_.front().Time;
        result.AverageFps=Measured((samples_.size()-1)/interval,"Rolling submissions / elapsed wall time");
        result.AverageFrameMs=Measured(interval*1000/(samples_.size()-1),"Submission cadence including pacing and idle");
        result.P95FrameMs=Measured(Percentile(periods),"Nearest-rank rolling P95 submission interval");
        result.Fps=Measured(now-last.Time > 2 ? 0:1000/periods.back(),"Latest submission cadence; zero after 2 seconds idle");
    } else if (now-last.Time > 2) {result.Fps=Measured(0,"No submissions for 2 seconds");}
    return result;
}
void FrameMonitor::Reset() noexcept {samples_.clear();gpuSamples_.clear();total_=0;}
Result<QualityEstimate> EstimateQualityResources(const QualityProfile& p,const QualityCapabilities& caps,const Scene& scene,int w,int h,const QualityEstimate* current) {
    auto resolved=ResolveQuality(p,caps,w,h);if (!resolved) {return Result<QualityEstimate>::Failure(resolved.Error());}
    try {
        QualityEstimate e;e.Quality=std::move(resolved).Value();e.Cost=Cost(scene,e.Quality,e.AssetSignature,e.SkyReflectionWidth);
        const auto waterDepth=[](const QualityCapabilities& device) {
            return device.Backend==GraphicsBackend::D3D11 || device.Backend==GraphicsBackend::Metal;
        };
        if (scene.GetWaterSurface() && e.Quality.Effective->Lighting!=LightingMode::Unlit) {
            e.WaterRenderTargetBytes=detail::WaterTargetBytes(*e.Quality.Effective,e.Quality.RenderWidth,e.Quality.RenderHeight,waterDepth(caps));
            e.Cost.RenderTargetBytes=Add(e.Cost.RenderTargetBytes,e.WaterRenderTargetBytes);
            e.Cost.TotalBytes=Add(e.Cost.TotalBytes,e.WaterRenderTargetBytes);
        }
        const auto layout=e.Quality.Effective->Lighting==LightingMode::Advanced&&e.Quality.Effective->Shadow!=ShadowMode::Off ? detail::ShadowLayout(scene):detail::LocalShadowLayout{};
        e.LocalShadowFaces=layout.Faces;e.LocalShadowResolution=layout.Faces ? layout.Resolution:0;
        if(layout.Faces&&!caps.LocalShadowMapping){return Result<QualityEstimate>::Failure({ErrorCode::UnsupportedFeature,"Local shadow mapping is unavailable.","Disable Point/Spot shadows or use a compatible native device.",{}});}
        if(!scene.RectLights.empty()&&e.Quality.Effective->Pbr&&!caps.RectAreaLighting){return Result<QualityEstimate>::Failure({ErrorCode::UnsupportedFeature,"Rectangle lighting lookup sampling is unavailable.","Disable PBR or use a device with filterable RGBA16F textures.",{}});}
        if(layout.Width()>caps.MaxRenderSize||layout.Height()>caps.MaxRenderSize||e.Cost.RenderTargetBytes>caps.RenderTargetBudgetBytes){return Result<QualityEstimate>::Failure({ErrorCode::InsufficientResource,"Scene render targets exceed the device extent or attachment budget.","Reduce render resolution, shadow atlas size or sky reflections.",{}});}
        if (current && current->Quality.Effective) {
            const auto& old=*current->Quality.Effective;const auto& next=*e.Quality.Effective;
            const auto& cost = current->Cost;
            const bool suspended = current->Quality.RenderWidth == 0 && current->Quality.RenderHeight == 0;
            if(current->LocalShadowFaces<0||current->LocalShadowFaces>24||(current->LocalShadowFaces&&(current->LocalShadowResolution!=128&&current->LocalShadowResolution!=256&&current->LocalShadowResolution!=512&&current->LocalShadowResolution!=1024))||(!current->LocalShadowFaces&&current->LocalShadowResolution)){throw std::invalid_argument("Invalid current local shadow layout.");}
            const int columns=std::min(6,current->LocalShadowFaces),rows=columns ? (current->LocalShadowFaces+columns-1)/columns:0;
            const auto oldLocal=std::uint64_t(columns)*rows*current->LocalShadowResolution*current->LocalShadowResolution*8;
            if (current->SkyReflectionWidth && current->SkyReflectionWidth != detail::SkyReflectionWidth(old)) {
                throw std::invalid_argument("Invalid current sky reflection layout.");
            }
            const bool oldSkyHdr=detail::SkyReflectionHdr(old,current->Quality.Capabilities);
            const bool newSkyHdr=detail::SkyReflectionHdr(next,caps);
            const auto oldSky=detail::SkyReflectionBytes(current->SkyReflectionWidth,oldSkyHdr);
            const auto newSky=detail::SkyReflectionBytes(e.SkyReflectionWidth,newSkyHdr);
            const auto oldWater=current->WaterRenderTargetBytes;
            if (oldWater && (suspended || oldWater!=detail::WaterTargetBytes(old,current->Quality.RenderWidth,
                current->Quality.RenderHeight,waterDepth(current->Quality.Capabilities)))) {
                throw std::invalid_argument("Invalid current water attachment layout.");
            }
            const auto oldTargets = suspended ? 0 : RenderTargetBytes(old,current->Quality.RenderWidth,current->Quality.RenderHeight)+oldLocal+oldSky+oldWater;
            if (cost.RenderTargetBytes != oldTargets || cost.TotalBytes != Add(cost.RenderTargetBytes,Add(cost.TextureBytes,cost.BufferBytes))) {
                throw std::invalid_argument("Current resource cost does not match its extent/settings or total.");
            }
            const auto shadowBytes=[](const RenderSettings& s) {return s.Shadow != ShadowMode::Off ? std::uint64_t(s.ShadowResolution)*s.ShadowResolution*8:0;};
            if (!suspended && old.Shadow != ShadowMode::Off && next.Shadow != ShadowMode::Off && old.ShadowResolution == next.ShadowResolution) {e.ReusedBytes=shadowBytes(next);}
            if(!suspended&&current->LocalShadowFaces==e.LocalShadowFaces&&current->LocalShadowResolution==e.LocalShadowResolution){e.ReusedBytes=Add(e.ReusedBytes,oldLocal);}
            if (!suspended && oldSkyHdr == newSkyHdr && current->SkyReflectionWidth == e.SkyReflectionWidth &&
                old.MsaaSamples == next.MsaaSamples && old.PostProcessing == next.PostProcessing) {
                e.ReusedBytes=Add(e.ReusedBytes,oldSky);
            }
            const bool samePostTarget=(old.PostProcessing || old.Fxaa || old.Ssao)==(next.PostProcessing || next.Fxaa || next.Ssao);
            if (!suspended && old.MsaaSamples == next.MsaaSamples && old.PostProcessing == next.PostProcessing && samePostTarget && current->Quality.RenderWidth == e.Quality.RenderWidth && current->Quality.RenderHeight == e.Quality.RenderHeight) {
                e.ReusedBytes=Add(e.ReusedBytes,std::min(e.Cost.RenderTargetBytes-shadowBytes(next)-layout.Bytes()-newSky-e.WaterRenderTargetBytes,
                    current->Cost.RenderTargetBytes-shadowBytes(old)-oldLocal-oldSky-oldWater));
                if (old.Textures==next.Textures && oldWater==e.WaterRenderTargetBytes) {e.ReusedBytes=Add(e.ReusedBytes,oldWater);}
            }
            if (current->AssetSignature == e.AssetSignature && old.MsaaSamples == next.MsaaSamples && old.MaxTextureSize == next.MaxTextureSize && old.Textures == next.Textures && old.Anisotropy == next.Anisotropy && old.PostProcessing == next.PostProcessing && old.Lod == next.Lod && old.Compression == next.Compression && old.Pbr == next.Pbr && (old.Shadow != ShadowMode::Off) == (next.Shadow != ShadowMode::Off) && (old.Lighting == LightingMode::Advanced) == (next.Lighting == LightingMode::Advanced)) {e.ReusedBytes=Add(e.ReusedBytes,std::min(e.Cost.TextureBytes,current->Cost.TextureBytes));e.ReusedBytes=Add(e.ReusedBytes,std::min(e.Cost.BufferBytes,current->Cost.BufferBytes));}
        }
        e.AdditionalBytes=e.Cost.TotalBytes-e.ReusedBytes;e.TemporaryPeakBytes=Add(current ? current->Cost.TotalBytes:0,e.AdditionalBytes);
        return Result<QualityEstimate>::Success(std::move(e));
    } catch (const std::bad_alloc& e) {return Result<QualityEstimate>::Failure({ErrorCode::InsufficientResource,e.what(),"Reduce the scene size.",{}});}
    catch (const std::exception& e) {return Result<QualityEstimate>::Failure({ErrorCode::InvalidData,e.what(),"Check scene references, image sizes and the current resource-cost snapshot.",{}});}
}
QualityRecommendation RecommendQuality(const QualityCapabilities& caps,const SystemSample& system,const Scene& scene,int w,int h,const QualityEstimate* current,const FrameStatistics* frames) {
    QualityRecommendation result;
    const bool budget=system.GpuMemoryBudget.Value && system.GpuMemoryUsage.Value &&
        (system.GpuMemoryBudget.Status == MetricStatus::Measured || system.GpuMemoryBudget.Status == MetricStatus::Estimated) && system.GpuMemoryUsage.Status == MetricStatus::Measured;
    const auto headroom=budget && *system.GpuMemoryBudget.Value > *system.GpuMemoryUsage.Value ? *system.GpuMemoryBudget.Value-*system.GpuMemoryUsage.Value:0;
    const bool lowRam=system.AvailableSystemMemory.Value && (system.AvailableSystemMemory.Status == MetricStatus::Measured || system.AvailableSystemMemory.Status == MetricStatus::Estimated) && *system.AvailableSystemMemory.Value < 512ull*1024*1024;
    const auto recent=[&](std::optional<double> time) {return frames && time && std::isfinite(*time) && *time >= 0 && std::isfinite(frames->CapturedAtSeconds) && frames->CapturedAtSeconds >= *time && frames->CapturedAtSeconds-*time <= 2;};
    const auto measured=[](const Metric<double>& m) {return m.Status == MetricStatus::Measured && m.Value && std::isfinite(*m.Value) && *m.Value >= 0;};
    const bool cpuEvidence=frames && !frames->DebugRendering && frames->SampleCount >= 30 && recent(frames->LastCpuSampleAtSeconds) && measured(frames->P95CpuMs);
    const bool gpuEvidence=frames && !frames->DebugRendering && frames->GpuSampleCount >= 30 && recent(frames->LastGpuSampleAtSeconds) && measured(frames->P95GpuMs);
    const double target=current && current->Quality.Effective && current->Quality.Effective->TargetFps > 0 ? 1000.0/current->Quality.Effective->TargetFps:0;
    const bool cpuPressure=target > 0 && cpuEvidence && *frames->P95CpuMs.Value > target;
    const bool gpuPressure=target > 0 && gpuEvidence && *frames->P95GpuMs.Value > target;
    std::optional<QualityPreset> observedPreset;
    for (const auto preset:{QualityPreset::Low,QualityPreset::Medium,QualityPreset::High}) {
        ProfileAssessment a;a.Preset=preset;
        auto estimate=EstimateQualityResources(MakeQualityProfile(preset),caps,scene,w,h,current);
        if (!estimate) {a.Reason=estimate.Error().Message;}
        else {
            a.Estimate=std::move(estimate).Value();a.Suitability=ProfileSuitability::Supported;
            const bool memoryRisk=budget && a.Estimate->AdditionalBytes > headroom/2;
            const bool frameRisk=(cpuPressure || gpuPressure) && preset >= current->Quality.Requested.Base;
            if (memoryRisk || frameRisk || (lowRam && preset != QualityPreset::Low)) {a.Suitability=ProfileSuitability::PerformanceRisk;a.Reason=memoryRisk ? "Transient allocations consume more than half the reported memory headroom.":frameRisk ? (cpuPressure ? "Measured CPU P95 exceeds the current target interval; test the lower preset.":"Measured GPU P95 exceeds the current target interval; test the lower preset."):"Available system RAM is below 512 MiB.";}
            else {a.Reason="Capabilities supported. Runtime performance testing is still required.";}
            if (a.Suitability == ProfileSuitability::Supported && target > 0 && cpuEvidence && gpuEvidence && !cpuPressure && !gpuPressure &&
                *current->Quality.Effective == *a.Estimate->Quality.Effective && current->Quality.Applied &&
                current->Quality.RenderWidth == a.Estimate->Quality.RenderWidth && current->Quality.RenderHeight == a.Estimate->Quality.RenderHeight && current->AssetSignature == a.Estimate->AssetSignature) {
                a.PerformanceValidated=true;observedPreset=preset;
                a.Reason="Recent CPU/GPU scene P95 fits this exact effective preset's target. GUI/presentation and future workloads still need validation.";
            }
            if (a.Suitability == ProfileSuitability::Supported && (budget || preset != QualityPreset::High)) {result.Preset=preset;}
        }
        result.Profiles.push_back(std::move(a));
    }
    if (observedPreset) {result.Preset=observedPreset;result.PerformanceValidated=true;}
    result.Reason=result.PerformanceValidated ? "Retain the preset observed within the CPU/GPU scene target in the recent window; this is not an end-to-end FPS guarantee.":result.Preset ? (budget ? "Initial capability and memory-headroom policy; runtime validation required.":"Memory budget unavailable: conservative supported Medium/Low; runtime testing required."):"No preset fits the supported capabilities and current memory/frame policy. Review the profile assessments.";
    if (cpuPressure) {result.Reason+=" Current CPU submission pressure was observed; lower quality may help but needs testing.";}
    if (gpuPressure) {result.Reason+=" Recent GPU P95 exceeded the current target; this observation is not a benchmark of other presets.";}
    return result;
}
} // namespace lv
