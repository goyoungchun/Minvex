#include "LabData.h"
#include <minvex/Audio.h>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <numbers>
#include <stdexcept>

#if defined(_WIN32)
int wmain(int argc,wchar_t** argv) try {
#else
int main(int argc,char** argv) try {
#endif
    const bool verify=argc==3 && std::filesystem::path(argv[2])=="--check-fixture";
    if (argc!=2 && !verify) throw std::invalid_argument("Usage: minvex_sdk_lab field.json [--check-fixture]");
    auto result=lv::LoadField(argv[1]);
    if (!result) throw std::runtime_error(result.Error().Message);
    const auto& field=result.Value();
    if (verify && field.Quantity!=lv::FieldQuantity::Temperature) throw std::runtime_error("Expected temperature.");
    if (field.Quantity==lv::FieldQuantity::Velocity) {
        std::cout<<lv::FlowVectors(field).size()<<" velocity vectors in m/s\n";
    } else {
        auto step=lv::Diffuse(field,.1,1);
        auto plane=lv::SliceVolume(step.Grid(),lv::VolumeAxis::Z,step.Depth/2,{300,400});
        auto volume=lv::RenderVolume(step.Grid(),lv::VolumeAxis::Z,1,{300,400});
        const auto maximum=*std::ranges::max_element(step.Values);
        std::cout<<"Slice "<<plane.Image.Width<<" x "<<plane.Image.Height<<", projection "
                 <<volume.Image.Rgba.size()<<" bytes, max "<<maximum<<'\n';
        if (verify && (plane.Image.Width!=3 || plane.Image.Height!=3 || volume.Image.Rgba.size()!=36 ||
                       std::abs(maximum-340)>1e-5)) throw std::runtime_error("Thermal fixture mismatch.");
    }
    auto roads=lab::Roads();
    for (int i=0;i<100;++i) roads.Step();
    for (auto& v:roads.Vehicles()) std::cout<<"Trip "<<v.ArrivalTick*.1<<" s\n";
    if (verify) {
        constexpr unsigned arrival[]{58,68,84,94};
        if (roads.Vehicles().size()!=4) throw std::runtime_error("Expected four trips.");
        for (unsigned i=0;i<4;++i) if (roads.Vehicles()[i].ArrivalTick!=arrival[i])
            throw std::runtime_error("Trip arrival mismatch.");
    }
#ifdef MINVEX_LAB_CROWD
    lab::Transit transit;
    while (transit.Tick<transit.EndTick) transit.Step();
    std::cout<<transit.Count(lab::Transit::Stage::Done)<<" arrived, "<<transit.Crossed
             <<" walked across, "<<transit.PeakPassengers<<" rode shuttles\n";
    if (transit.Count(lab::Transit::Stage::Done)!=8 || transit.Conflicts ||
        transit.Crossed!=4 || transit.PeakPassengers!=4) return 1;
#endif
    std::vector<float> wave(1024);
    for (int i=0;i<1024;++i) wave[i]=float(std::sin(2*std::numbers::pi*i/16));
    auto bins=lv::AnalyzeSpectrum(wave,8192);
    auto peak=std::ranges::max_element(bins.Amplitude)-bins.Amplitude.begin();
    std::cout<<"FFT peak "<<double(peak)*bins.BinHz<<" Hz\n";
    if (verify && double(peak)*bins.BinHz!=512.) throw std::runtime_error("Unexpected spectral peak.");
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
