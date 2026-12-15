#pragma once
// Private to GraphicsTelemetry. All query reads stay on the graphics owner thread.
#include "platform/FrameProfiling.h"
#include <cmath>

namespace lv::detail {
#if defined(_WIN32)
// Share the scene's disjoint interval and async ring. A workload reset only
// changes the public rolling statistics, not which trace row owns a query.
struct FrameGpuTrace final : FrameProfile::Markers {
    using Timestamp=Microsoft::WRL::ComPtr<ID3D11Query>;
    struct Range {Timestamp Start,End;};
    std::array<Range,FrameProfile::Passes> Ranges;
    ID3D11DeviceContext* Context=nullptr;
    FrameProfile::Row* Row=nullptr;

    void Initialize(ID3D11Device* device,ID3D11DeviceContext* context) {
        D3D11_QUERY_DESC desc{D3D11_QUERY_TIMESTAMP,0};
        for (auto& range:Ranges) {
            if (FAILED(device->CreateQuery(&desc,&range.Start)) ||
                FAILED(device->CreateQuery(&desc,&range.End))) {return;}
        }
        Context=context;
    }
    void Begin() {
        Row=FrameProfile::CurrentRow();
        if (!Row) {return;}
        Row->Missing("pending_at_shutdown");
        Row->PassReason=Context ? "invalid_timestamp" : "pass_query_unavailable";
        if (Context) {FrameProfile::Active->Writer=this;}
    }
    void Mark(std::size_t pass,bool begin) noexcept override {
        const auto& range=Ranges[pass];
        Context->End(begin ? range.Start.Get() : range.End.Get());
    }
    void Discard(const char* reason) {
        if (Row) {Row->Discard(reason);Row=nullptr;}
    }
    bool Collect(UINT64 start,UINT64 end,UINT64 frequency) {
        if (!Row) {return true;}
        if (Context) {
            std::array<double,FrameProfile::Passes> times;
            times.fill(-1);
            for (std::size_t i=0;i<Ranges.size();++i) {
                if (!Row->Executed[i]) {continue;}
                UINT64 a=0,b=0;
                const auto first=Context->GetData(Ranges[i].Start.Get(),&a,sizeof(a),D3D11_ASYNC_GETDATA_DONOTFLUSH);
                const auto last=Context->GetData(Ranges[i].End.Get(),&b,sizeof(b),D3D11_ASYNC_GETDATA_DONOTFLUSH);
                if (first==S_FALSE || last==S_FALSE) {return false;}
                if (FAILED(first) || FAILED(last)) {Row->PassReason="pass_read_failed";continue;}
                if (start<=a && a<=b && b<=end) {times[i]=double(b-a)*1000/double(frequency);}
            }
            Row->PassMs=times;
        }
        Row->Measured(double(end-start)*1000/double(frequency));
        Row=nullptr;
        return true;
    }
};
#elif defined(__APPLE__)
// Sokol exposes its encoder but no portable per-pass counters. Retain only
// the actual submitted command buffer, never a marker command on another queue.
const void* CurrentMetalTraceBuffer() noexcept;
struct MetalFrameTrace {
    struct Sample {
        id<MTLCommandBuffer> Buffer=nil;
        FrameProfile::Row* Row=nullptr;
    };
    std::array<Sample,4> Samples{};
    void Capture() {
        auto* row=FrameProfile::CurrentRow();
        if (!row) {return;}
        row->GpuScope="metal_command_buffer";
        auto buffer=(__bridge id<MTLCommandBuffer>)CurrentMetalTraceBuffer();
        if (!buffer) {row->Missing("no_command_buffer");return;}
        for (auto& sample:Samples) {
            if (sample.Row) {continue;}
            sample.Buffer=buffer;
            sample.Row=row;
            row->Missing("pending_at_shutdown");
            return;
        }
        row->Missing("query_pool_full");
    }
    void Collect() {
        for (auto& sample:Samples) {
            if (!sample.Row) {continue;}
            const auto status=sample.Buffer.status;
            if (status==MTLCommandBufferStatusError) {sample.Row->Discard("command_failed");}
            else if (status==MTLCommandBufferStatusCompleted) {
                const double start=sample.Buffer.GPUStartTime,end=sample.Buffer.GPUEndTime;
                if (start>0 && end>=start && std::isfinite(end)) {sample.Row->Measured((end-start)*1000);}
                else {sample.Row->Missing("timestamps_unavailable");}
            } else {continue;}
            sample.Buffer=nil;
            sample.Row=nullptr;
        }
    }
};
#endif
}
