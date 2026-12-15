#include "../../examples/QuickStart/LabScene.h"
#include <chrono>
#include <fstream>
#include <iostream>

namespace {
using namespace lab;
#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

// Damage one GLB field at a time without changing binary offsets. A rejected
// pack must not leave holes where the lightweight street meshes should be.
void RejectPack(const std::string& original,std::string_view field,std::string replacement) {
    auto data=original;
    const auto at=data.find(field);
    CHECK(at!=std::string::npos && replacement.size()<=field.size());
    replacement.resize(field.size(),' ');
    data.replace(at,field.size(),replacement);
    struct Fixture {
        std::filesystem::path path;
        ~Fixture() {
            std::error_code error;
            std::filesystem::remove(path,error);
        }
    } file{"stop-invalid-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".glb"};
    CHECK(std::ofstream(file.path,std::ios::binary).write(data.data(),std::streamsize(data.size())));
    Scene scene;
    Junction fallback(scene,StopLook::D,file.path);
    if (fallback.look!=StopLook::A || fallback.lookError.empty())
        throw std::runtime_error("Expected GLB rejection after changing "+std::string(field));
    CHECK(fallback.surfaces==NoObject && scene.FindObjectByUserKey("street.surfaces")==NoObject);
    CHECK(scene.GetObject(fallback.district).Model);
    CHECK(scene.MainCamera.Cinematic.FocusMode==DepthOfFieldMode::Off);
    fallback.Step(scene);
    CHECK(fallback.tick==1);
}

void Compare(StopLook requested) {
    Scene reference,scene;
    Junction base(reference,StopLook::A,"absent-stop.glb"),city(scene,requested);
    CHECK(base.lookError.empty() && base.surfaces==NoObject);
    if (!city.lookError.empty()) throw std::runtime_error(city.lookError);
    CHECK(city.look==requested && city.surfaces!=NoObject);
    const auto pack=scene.GetObject(city.surfaces).Model;
    CHECK(pack && pack->Images.size()==9 && pack->Textures.size()==9);
    const auto counts=[](Scene& s) {
        std::size_t indices=0;
        for (const auto id:s.ObjectIds()) {
            if (const auto& model=s.GetObject(id).Model) indices+=InspectModel(*model).Indices;
        }
        return indices;
    };
    if (requested==StopLook::B) CHECK(counts(reference)==counts(scene));
    else CHECK(counts(scene)>counts(reference));
    base.SetView(reference,Junction::View::Curb);
    city.SetView(scene,Junction::View::Curb);
    CHECK(scene.GetAtmosphereSky()->Exposure==(requested==StopLook::D?1.14f:1.f));
    const auto compareState=[&] {
        CHECK(reference.MainCamera.Cinematic==scene.MainCamera.Cinematic);
        CHECK(reference.MainCamera.ViewProjection(16.f/9).Elements==scene.MainCamera.ViewProjection(16.f/9).Elements);
        CHECK(base.tick==city.tick && base.aboard==city.aboard && base.riding==city.riding && base.arrived==city.arrived);
        CHECK(base.signals.main==city.signals.main);
        if (requested>=StopLook::C) for (std::size_t i=0;i<city.walkers.size();++i) {
            const auto& pose=city.gait[i];
            const auto sole=[&](int leg) { return scene.GetObject(pose.shoes[leg]).LocalTransform.Position.Y; };
            const bool seated=city.riding[i/2];
            CHECK(std::min(sole(0),sole(1))==(seated?.053f:0.f));
            CHECK(std::max(sole(0),sole(1))<=.081f);
            if (seated) CHECK(scene.GetObject(pose.torso).LocalTransform.Position.Y==-.205f);
        }
        for (auto id:reference.ObjectIds()) {
            const auto& key=reference.GetObject(id).UserKey;
            if (key.empty()) continue;
            const auto match=scene.FindObjectByUserKey(key);
            CHECK(match!=NoObject);
            CHECK(reference.GetWorldTransform(id).Elements==scene.GetWorldTransform(match).Elements);
        }
    };
    compareState();
    for (unsigned step=0;step<Transit::EndTick;++step) {
        base.Step(reference);
        city.Step(scene);
        compareState();
    }
    CHECK(city.tick==510 && city.arrived==8 && city.transit.Conflicts==0 && base.transit.Conflicts==0);
    base.Reset(reference);
    city.Reset(scene);
    compareState();
    CHECK(city.tick==0 && city.arrived==0 && city.aboard==0);
}
}

int main() try {
    std::ifstream input(lab::DefaultStopPack(),std::ios::binary);
    CHECK(input);
    const std::string source{std::istreambuf_iterator<char>(input),{}};
    RejectPack(source,"\"normalTexture\"","\"unusedMap\"");
    RejectPack(source,"\"TEXCOORD_0\":","\"TEXCOORD_1\":");
    RejectPack(source,"street.surfaces","street.unknown");
    RejectPack(source,"\"scene\":0,\"scenes\":[{\"nodes\":[0]}]","\"extensionsRequired\":[\"BAD\"]");
    for (const auto look:{lab::StopLook::B,lab::StopLook::C,lab::StopLook::D}) Compare(look);
    return 0;
} catch (const std::exception& error) {
    std::cerr<<error.what()<<'\n';
    return 1;
}
