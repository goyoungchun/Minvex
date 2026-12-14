#pragma once
#include <minvex/Math.h>
#include <memory>
#include <span>
#include <vector>

namespace lv {
struct Spectrum {
    double BinHz;
    std::vector<double> Amplitude; // Single sided including DC and Nyquist
};
Spectrum AnalyzeSpectrum(std::span<const float> mono,unsigned rate);
class AudioVoice {
public:
    AudioVoice(std::vector<float> mono,unsigned rate,bool loop=false);
    // Equal-power panning and inverse distance attenuation beyond one metre.
    void Place(Vec3 source,Vec3 listener={},Vec3 right={1,0,0},float gain=1);
    void Pause(bool paused) noexcept { paused_=paused; }
    void Seek(std::size_t frame);
    std::size_t Cursor() const noexcept { return cursor_; }
    unsigned SampleRate() const noexcept { return rate_; }
    void Render(std::span<float> stereo); // Overwrites interleaved L,R frames.
private:
    std::vector<float> mono_;
    unsigned rate_;
    bool loop_,paused_=false;
    std::size_t cursor_=0;
    float left_=.70710678f,right_=.70710678f;
};

// One native device at a time. Open and close on the same owner thread.
class AudioDevice {
public:
    AudioDevice();
    ~AudioDevice();
    AudioDevice(const AudioDevice&)=delete;
    AudioDevice& operator=(const AudioDevice&)=delete;
    bool Open(AudioVoice voice); // False if busy, rate unavailable, or CPU-only SDK.
    void Close() noexcept;
    bool IsOpen() const noexcept;
    void Pause(bool paused);
    void Place(Vec3 source,Vec3 listener={},Vec3 right={1,0,0},float gain=1);
    std::size_t Cursor() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    Impl& Active() const;
};
} // namespace lv
