#include <minvex/Audio.h>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <stdexcept>
#include <utility>
#ifdef MINVEX_AUDIO_OUTPUT
#define SOKOL_AUDIO_IMPL
#define SOKOL_AUDIO_API_DECL static
#include <sokol_audio.h>
#endif

namespace lv {
#ifdef MINVEX_AUDIO_OUTPUT
namespace { std::atomic_flag inUse; }
#endif
struct AudioDevice::Impl {
    explicit Impl(AudioVoice voice) : Voice(std::move(voice)) {}
    AudioVoice Voice;
    std::mutex Guard;
#ifdef MINVEX_AUDIO_OUTPUT
#ifdef _WIN32
    bool releaseCom=false;
#endif
    static void Output(float* output,int frames,int channels,void* data) {
        auto& state=*static_cast<Impl*>(data);
        std::unique_lock guard(state.Guard,std::try_to_lock);
        std::span buffer(output,std::size_t(frames)*channels);
        if (channels==2 && guard.owns_lock()) state.Voice.Render(buffer);
        else std::ranges::fill(buffer,0.f);
    }
#endif
};

AudioDevice::AudioDevice()=default;
AudioDevice::~AudioDevice() { Close(); }
bool AudioDevice::Open(AudioVoice voice) {
#ifdef MINVEX_AUDIO_OUTPUT
    auto state=std::make_unique<Impl>(std::move(voice));
    if (inUse.test_and_set()) return false;
    impl_=std::move(state);
    saudio_desc desc{};
    desc.sample_rate=int(impl_->Voice.SampleRate());
    desc.num_channels=2;
    desc.buffer_frames=512;
    desc.stream_userdata_cb=Impl::Output;
    desc.user_data=impl_.get();
#ifdef _WIN32
    desc.win32.skip_coinitialize=true;
    impl_->releaseCom=SUCCEEDED(CoInitializeEx(nullptr,COINIT_MULTITHREADED));
#endif
    saudio_setup(&desc);
    if (!saudio_isvalid() || saudio_channels()!=2 || saudio_sample_rate()!=desc.sample_rate) {
        Close();
        return false;
    }
    return true;
#else
    (void)voice;
    return false;
#endif
}
void AudioDevice::Close() noexcept {
#ifdef MINVEX_AUDIO_OUTPUT
    if (!impl_) return;
    saudio_shutdown();
#ifdef _WIN32
    if (impl_->releaseCom) CoUninitialize();
#endif
    impl_.reset();
    inUse.clear();
#endif
}
bool AudioDevice::IsOpen() const noexcept { return bool(impl_); }
AudioDevice::Impl& AudioDevice::Active() const {
    if (!impl_) throw std::logic_error("Audio device is closed.");
    return *impl_;
}
void AudioDevice::Pause(bool paused) {
    auto& device=Active();
    std::lock_guard guard(device.Guard);
    device.Voice.Pause(paused);
}
void AudioDevice::Place(Vec3 source,Vec3 listener,Vec3 right,float gain) {
    auto& device=Active();
    std::lock_guard guard(device.Guard);
    device.Voice.Place(source,listener,right,gain);
}
std::size_t AudioDevice::Cursor() const {
    auto& device=Active();
    std::lock_guard guard(device.Guard);
    return device.Voice.Cursor();
}
} // namespace lv
