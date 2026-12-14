#include <minvex/Audio.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
#include <numbers>
#include <stdexcept>

namespace lv {
namespace {
void Validate(std::span<const float> samples,unsigned rate) {
    if (samples.empty() || samples.size()>16*1024*1024 || rate<8000 || rate>192000)
        throw std::invalid_argument("Invalid mono buffer or sample rate.");
    for (float x:samples) if (!(std::abs(x)<=1)) throw std::invalid_argument("Invalid PCM sample.");
}
}
Spectrum AnalyzeSpectrum(std::span<const float> mono,unsigned rate) {
    const auto n=mono.size();
    if (n<2 || n>65536 || !std::has_single_bit(n))
        throw std::invalid_argument("FFT length must be a power of two from 2 to 65536.");
    Validate(mono,rate);
    std::vector<std::complex<double>> bins(mono.begin(),mono.end());
    for (std::size_t i=1,j=0;i<n;++i) {
        auto bit=n>>1;
        for (;j&bit;bit>>=1) j^=bit;
        j|=bit;
        if (i<j) std::swap(bins[i],bins[j]);
    }
    for (std::size_t span=2;span<=n;span*=2) {
        const auto omega=std::polar(1.,-2*std::numbers::pi/double(span));
        for (std::size_t start=0;start<n;start+=span) {
            std::complex<double> phase=1;
            for (std::size_t i=start;i<start+span/2;++i) {
                const auto a=bins[i],b=phase*bins[i+span/2];
                bins[i]=a+b;
                bins[i+span/2]=a-b;
                phase*=omega;
            }
        }
    }
    Spectrum result{double(rate)/double(n),{}};
    for (std::size_t k=0;k<=n/2;++k)
        result.Amplitude.push_back(std::abs(bins[k])*(k==0 || k==n/2 ? 1. : 2.)/double(n));
    return result;
}
AudioVoice::AudioVoice(std::vector<float> mono,unsigned rate,bool loop)
    : mono_(std::move(mono)),rate_(rate),loop_(loop) { Validate(mono_,rate); }
void AudioVoice::Place(Vec3 source,Vec3 listener,Vec3 right,float gain) {
    const double x=double(source.X)-listener.X,y=double(source.Y)-listener.Y,z=double(source.Z)-listener.Z;
    const auto d=std::hypot(x,y,z),r=std::hypot(double(right.X),double(right.Y),double(right.Z));
    if (!std::isfinite(d) || !std::isfinite(r) || !r || !(gain>=0 && gain<=1))
        throw std::invalid_argument("Invalid listener, source or gain.");
    const auto pan=d>0 ? std::clamp((x*right.X+y*right.Y+z*right.Z)/(d*r),-1.,1.) : 0.;
    const auto level=gain/std::max(1.,d);
    left_=float(level*std::sqrt(.5*(1-pan)));
    right_=float(level*std::sqrt(.5*(1+pan)));
}
void AudioVoice::Seek(std::size_t frame) {
    if (frame>=mono_.size()) throw std::invalid_argument("Seek past end of voice.");
    cursor_=frame;
}
void AudioVoice::Render(std::span<float> stereo) {
    if (stereo.size()%2) throw std::invalid_argument("Expected L/R pairs.");
    std::ranges::fill(stereo,0.f);
    if (paused_) return;
    for (std::size_t i=0;i<stereo.size() && cursor_<mono_.size();i+=2) {
        float s=mono_[cursor_++];
        stereo[i]=s*left_;
        stereo[i+1]=s*right_;
        if (loop_ && cursor_==mono_.size()) cursor_=0;
    }
}
} // namespace lv
