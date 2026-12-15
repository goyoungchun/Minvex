#include "CameraScene.h"
#include "VehicleScene.h"
#include "NativeReadback.h"
#include "DisplayCapture.h"
#include <iostream>

// A fixed exposure, one horizontal orbit segment and a return to the initial
// viewpoint. Keep the original 2x reference files for every candidate.
int main(int argc,char** argv) try {
    if (argc!=3) throw std::invalid_argument("Expected output folder and linear, srgb or reference.");
    const std::filesystem::path output(argv[1]);
    const std::string mode(argv[2]);
    if (mode!="linear" && mode!="srgb" && mode!="reference") throw std::invalid_argument("Unknown mode");
    std::filesystem::create_directories(output);
    const int factor=mode=="reference"?2:1;
    const int width=640*factor,height=360*factor;
    capture::NativeReadback target(width,height,false,mode!="linear");
    lv::EmbeddedRenderer renderer;
    renderer.Initialize(target.Context(),{studio::Options().Quality}).Value();
    for (bool car:{false,true}) {
        lv::Scene scene;
        product::CameraScene camera;
        vehicle::Display display;
        if (car) display.Build(scene,false,false);
        else camera.Build(scene);
        auto options=car?vehicle::Options():studio::Options();
        renderer.SetQuality(options.Quality,scene).Value();
        lv::EmbeddedFrameOptions frame;
        frame.ForceRedraw=true;
        frame.ClearColor=options.ClearColor;
        const auto eye=scene.MainCamera.Position,focus=scene.MainCamera.Target;
        const float x=eye.X-focus.X,z=eye.Z-focus.Z;
        std::ofstream out(output/(car?"car.rgba":"camera.rgba"),std::ios::binary);
        out.exceptions(std::ios::failbit|std::ios::badbit);
        for (int i=0;i<120;++i) {
            const float angle=i==119?0.f:.12f*std::sin(2.f*studio::Pi*float(i)/119.f);
            scene.MainCamera.Position={focus.X+x*std::cos(angle)+z*std::sin(angle),eye.Y,
                                       focus.Z+z*std::cos(angle)-x*std::sin(angle)};
            const auto r=renderer.Render(scene,target.Target(),frame).Value();
            if (!r.SceneRendered || r.RenderWidth!=width || r.RenderHeight!=height)
                throw std::runtime_error("Unexpected resolution or cached image.");
            auto pixels=target.Pixels(renderer);
            if (mode=="linear") {
                for (std::size_t j=0;j<pixels.size();j+=4)
                    for (int c=0;c<3;++c) pixels[j+c]=capture::SrgbByte(pixels[j+c]);
            }
            out.write(reinterpret_cast<const char*>(pixels.data()),static_cast<std::streamsize>(pixels.size()));
        }
        out.close();
    }
    renderer.Shutdown().Value();
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
