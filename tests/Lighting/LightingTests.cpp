#include "TestHarness.h"
#include <minvex/EditorDocument.h>
#include <minvex/SceneIO.h>
#include <minvex/Telemetry.h>
#include "renderer/LightMath.h"
#include <json.hpp>
#include <limits>
using namespace test;
int main() {try {
    lv::Scene scene;scene.ValidateLighting();Check(scene.Ambient.Intensity==0&&scene.LocalShadowResolution==512,"new lighting preserves legacy default appearance");
    lv::AmbientLight ambient{{.2f,.4f,1},.7f};ambient.Validate();
    Rejects([]{lv::AmbientLight{{-1,0,0},1}.Validate();},"negative ambient color is rejected");
    Rejects([]{lv::AmbientLight{{1,1,1},std::numeric_limits<float>::infinity()}.Validate();},"nonfinite ambient is rejected");
    lv::PointLight point;point.Shadow.Enabled=true;point.Validate();
    Rejects([&]{auto l=point;l.Shadow.NearPlane=l.Range;l.Validate();},"point near plane must precede range");
    Rejects([&]{auto l=point;l.Shadow.Filter=static_cast<lv::LocalShadowFilter>(9);l.Validate();},"unknown local filter is rejected");
    lv::SpotLight spot;spot.Shadow.Enabled=true;spot.Direction={.2f,-1,.1f};spot.Validate();
    lv::RectLight rect;rect.Position={0,3,0};rect.Validate();const auto axes=lv::detail::RectAxes(rect);
    Check(Near(std::hypot(axes[0].X,axes[0].Y,axes[0].Z),1)&&Near(std::hypot(axes[1].X,axes[1].Y,axes[1].Z),1),"rectangle axes are normalized");
    Rejects([&]{auto l=rect;l.Up=l.Direction;l.Validate();},"collinear rectangle axes are rejected");
    Rejects([&]{auto l=rect;l.Width=0;l.Validate();},"zero area rectangle is rejected");
    bool scaledAxesFinite=true;for(float scale:{1e-38f,3e38f}){auto l=rect;l.Up={0,scale,scale};l.Direction={0,-1,1};l.Validate();for(auto axis:lv::detail::RectAxes(l)){scaledAxesFinite&=std::isfinite(axis.X)&&std::isfinite(axis.Y)&&std::isfinite(axis.Z)&&Near(std::hypot(axis.X,axis.Y,axis.Z),1);}}Check(scaledAxesFinite,"rectangle axes remain finite for very small and large valid up vectors");
    scene.PointLights.assign(5,point);Rejects([&]{scene.ValidateLighting();},"shadowed local light budget is enforced");scene.PointLights.clear();scene.RectLights.assign(5,rect);Rejects([&]{scene.ValidateLighting();},"rectangle light budget is enforced");scene.RectLights.clear();scene.PointLights.assign(8,{});scene.RectLights.push_back(rect);Rejects([&]{scene.ValidateLighting();},"combined local budget includes rectangle lights");
    scene.PointLights={point};scene.SpotLights={spot};scene.RectLights={rect};scene.Ambient=ambient;scene.LocalShadowResolution=256;scene.ValidateLighting();
    const auto layout=lv::detail::ShadowLayout(scene);Check(layout.Faces==7&&layout.Columns==6&&layout.Rows==2&&layout.Bytes()==6ull*2*256*256*8,"shared atlas layout and attachment bytes include point six faces and spot one");
    lv::QualityCapabilities caps;caps.GraphicsAvailable=caps.ShadowMapping=caps.LocalShadowMapping=caps.PbrLighting=true;caps.MaxTextureSize=8192;auto quality=lv::MakeQualityProfile(lv::QualityPreset::Low);quality.Overrides.Lighting=lv::LightingMode::Advanced;quality.Overrides.Shadow=lv::ShadowMode::Basic;auto estimate=lv::EstimateQualityResources(quality,caps,scene,128,128);
    Check(estimate && estimate.Value().LocalShadowFaces==7 && estimate.Value().Cost.RenderTargetBytes==lv::RenderTargetBytes(*estimate.Value().Quality.Effective,128,128)+layout.Bytes() && estimate.Value().Cost.TextureBytes==0,"diffuse rectangles use no lookup textures");
    quality.Overrides.Pbr=true;
    Check(!lv::EstimateQualityResources(quality,caps,scene,128,128),"rectangle PBR requires filterable LTC lookup textures");
    caps.RectAreaLighting=true;estimate=lv::EstimateQualityResources(quality,caps,scene,128,128);
    Check(estimate && estimate.Value().Cost.TextureBytes==65536,"PBR estimates include the shared LTC tables");
    if(estimate){auto repeat=lv::EstimateQualityResources(quality,caps,scene,128,128,&estimate.Value());Check(repeat&&repeat.Value().AdditionalBytes==0,"unchanged lighting allocation estimates reuse existing resources");}
    caps.LocalShadowMapping=false;auto unsupported=lv::EstimateQualityResources(quality,caps,scene,128,128);Check(!unsupported&&unsupported.Error().Code==lv::ErrorCode::UnsupportedFeature,"local shadow capability is required independently of Sun shadow capability");caps.LocalShadowMapping=true;
    caps.RenderTargetBudgetBytes=4*1024*1024;auto overBudget=lv::EstimateQualityResources(quality,caps,scene,128,128);Check(!overBudget&&overBudget.Error().Code==lv::ErrorCode::InsufficientResource,"local shadow atlas is included in the configured attachment budget");
    bool finite=true;for(unsigned face=0;face<6;++face){const auto matrix=lv::detail::PointShadowMatrix(point,face);for(float value:matrix.Elements){finite&=std::isfinite(value);}}Check(finite,"all cube shadow projection matrices are finite");
    (void)lv::detail::SpotShadowMatrix(spot);
    auto distant=point;distant.Position={1e8f,1e8f,1e8f};bool stable=true;for(unsigned f=0;f<6;++f){for(float v:lv::detail::PointShadowMatrix(distant,f).Elements){stable&=std::isfinite(v);}}auto distantSpot=spot;distantSpot.Position=distant.Position;for(float v:lv::detail::SpotShadowMatrix(distantSpot).Elements){stable&=std::isfinite(v);}Check(stable,"distant light orientation avoids position-plus-unit-vector cancellation");
    lv::EditorDocument doc;Check(doc.SetAmbientLight(ambient)&&doc.Undo()&&doc.GetScene().Ambient.Intensity==0&&doc.Redo(),"ambient edit supports Undo/Redo");
    Check(doc.SetLocalLights({point},{spot},{rect})&&doc.SetLocalLights({point},{spot})&&doc.GetScene().RectLights.size()==1,"legacy local setter preserves rectangle lights");
    Check(doc.SetLocalShadowResolution(256)&&doc.Undo()&&doc.GetScene().LocalShadowResolution==512&&doc.Redo(),"local shadow resolution participates in history");
    Check(!doc.SetLocalShadowResolution(777)&&doc.GetScene().LocalShadowResolution==256,"invalid shadow resolution is atomic");
    const auto path=TemporaryDirectory();const auto file=path.File("Lighting.mvxscene.json");Check(bool(doc.Save(file)),"Scene v13 saves complete lighting");lv::EditorDocument restored;Check(bool(restored.Open(file)),"Scene v13 restores complete lighting");
    const auto& world=restored.GetScene();Check(world.Ambient.Color.Z==1&&world.Ambient.Intensity==ambient.Intensity&&world.RectLights.size()==1&&world.RectLights[0].Width==2&&world.PointLights[0].Shadow.Enabled&&world.SpotLights[0].Shadow.Enabled&&world.LocalShadowResolution==256,"lighting values and local shadow parameters round trip");
    auto json=nlohmann::json::parse(Read(file));Check(json["version"]==13,"writer version is 13");json["version"]=12;Write(file,json.dump());lv::AssetRegistry registry;auto legacy=lv::LoadScene(file,registry);Check(legacy&&legacy.Value().World.Ambient.Intensity==0&&legacy.Value().World.RectLights.empty()&&!legacy.Value().World.PointLights[0].Shadow.Enabled,"v12 retains original lighting defaults without reading future fields");
    json["version"]=13;json["pointLights"][0]["shadow"]["filter"]="typo";Write(file,json.dump());Check(!lv::LoadScene(file,registry),"unknown stored shadow filtering is rejected");
    Check(doc.SetEnvironmentLighting({.RotationRadians=1,.Intensity=.75f,.Studio=true}) &&
        doc.Undo() && !doc.GetScene().GetEnvironmentLighting().Enabled() && doc.Redo() &&
        doc.GetScene().GetEnvironmentLighting().Enabled(),"studio edit supports Undo/Redo");
    Check(bool(doc.Save(file)) && nlohmann::json::parse(Read(file))["version"]==23 && bool(restored.Open(file)),
        "Studio scenes save and reopen as v23");
    const auto& lighting=restored.GetScene().GetEnvironmentLighting();
    Check(lighting.Studio && lighting.RotationRadians==1 && lighting.Intensity==.75f,"studio settings round trip");
    Check(!restored.SetEnvironmentLighting({.Intensity=17,.Studio=true}) &&
        restored.GetScene().GetEnvironmentLighting().Intensity==.75f,"invalid environment edits retain previous values");
    const auto oldSun = doc.GetScene().Sun.Direction;
    Check(doc.SetAtmospherePreset(lv::AtmospherePreset::GoldenHour) && doc.Undo() &&
          !doc.GetScene().GetAtmosphereSky() && Near(doc.GetScene().Sun.Direction.Y,oldSun.Y) &&
          doc.Redo() && doc.GetScene().GetAtmosphereSky(),
          "atmosphere and lighting preset changes are undone and redone together");
    auto sky = *doc.GetScene().GetAtmosphereSky();
    sky.MoonVisible = false;
    sky.MoonDirection = {-.5f,.6f,.1f};
    sky.Clouds.WindMetersPerSecond = {-3,17};
    sky.Clouds.TimeSeconds = 420;
    sky.Clouds.Mode = lv::CloudRenderMode::Skybox;
    sky.Clouds.ShadowStrength = .59f;
    sky.ReflectionIntensity = 1.4f;
    Check(bool(doc.SetAtmosphereSky(sky)),"valid dynamic sky settings apply");
    auto invalidSky = sky;
    invalidSky.Clouds.ThicknessMeters = 0;
    Check(!doc.SetAtmosphereSky(invalidSky),"the editor rejects out-of-range cloud dimensions");
    const auto savedSky=doc.Save(file);
    if (!savedSky) { throw std::runtime_error(savedSky.Error().Message); }
    const auto reopenedSky=restored.Open(file);
    if (!reopenedSky) { throw std::runtime_error(reopenedSky.Error().Message); }
    const auto& loadedSky = restored.GetScene().GetAtmosphereSky();
    Check(nlohmann::json::parse(Read(file))["version"]==28 &&
          loadedSky && !loadedSky->MoonVisible && Near(loadedSky->MoonDirection.X,sky.MoonDirection.X) &&
          Near(loadedSky->Clouds.ThicknessMeters,sky.Clouds.ThicknessMeters) &&
          loadedSky->Clouds.WindMetersPerSecond == sky.Clouds.WindMetersPerSecond &&
          Near(loadedSky->Clouds.TimeSeconds,sky.Clouds.TimeSeconds) &&
          loadedSky->Clouds.Mode == lv::CloudRenderMode::Skybox &&
          Near(loadedSky->Clouds.ShadowStrength,sky.Clouds.ShadowStrength) &&
          Near(loadedSky->ReflectionIntensity,sky.ReflectionIntensity) &&
          Near(restored.GetScene().Sun.Direction.Y,doc.GetScene().Sun.Direction.Y) &&
          Near(restored.GetScene().Ambient.Intensity,doc.GetScene().Ambient.Intensity),
          "Scene v28 restores skybox clouds, motion, reflections and direct lighting");
    const auto advancedSky=restored.UpdateAnimations(2);
    Check(advancedSky && Near(restored.GetScene().GetAtmosphereSky()->Clouds.TimeSeconds,422) && !restored.IsDirty(),
          "preview animation advances clouds without editing the document");
    auto v27=nlohmann::json::parse(Read(file));
    v27["version"]=27;
    v27["atmosphere"].erase("reflectionIntensity");
    for (const auto* key : {"mode","animate","shadowStrength"}) { v27["atmosphere"]["clouds"].erase(key); }
    Write(file,v27.dump());
    const auto legacySky=lv::LoadScene(file,registry);
    if (!legacySky) { throw std::runtime_error(legacySky.Error().Message); }
    const auto& oldSky=legacySky.Value().World.GetAtmosphereSky().value();
    Check(oldSky.ReflectionIntensity == 0 && oldSky.Clouds.ShadowStrength == 0 && !oldSky.Clouds.Animate &&
          oldSky.Clouds.Mode == lv::CloudRenderMode::Volumetric,"v27 retains its authored static cloud appearance");
    lv::EditorDocument lake;
    lv::WaterSurface water;
    water.Center={3,1,-2};
    water.HalfSizeMeters={8,14};
    water.ClarityMeters=2.4f;
    Check(lake.SetWaterSurface(water) && lake.Undo() && !lake.GetScene().GetWaterSurface() && lake.Redo(),
          "water plane creation supports Undo and Redo");
    const auto lakeFile=path.File("lake.mvxscene.json");
    if (const auto saved=lake.Save(lakeFile);!saved) {throw std::runtime_error(saved.Error().Message);}
    const auto waterScene=lv::LoadScene(lakeFile,registry);
    Check(waterScene && nlohmann::json::parse(Read(lakeFile))["version"]==29 &&
        waterScene.Value().World.GetWaterSurface() && !waterScene.Value().World.GetAtmosphereSky() &&
        Near(waterScene.Value().World.GetWaterSurface()->ClarityMeters,water.ClarityMeters),
        "v29 can store an editable water plane in a Scene without atmosphere");
    const std::array<lv::Vec3,2> radiance{{{3,1,0},{1,2,1}}};
    auto environment=lv::MakeEnvironmentMap(2,1,radiance);
    Rejects([&]{(void)lv::MakeEnvironmentMap(1,2,radiance);},"invalid HDR panorama dimensions are rejected");
    Rejects([&]{scene.SetEnvironmentLighting({.Map=environment,.Studio=true});},"two environment sources are rejected");
    const auto hdr=path.File("tiny.hdr");
    auto contents=std::string("#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 1 +X 2\n");
    contents.append("\xC0\x40\x40\x82\x40\x40\xC0\x82",8);
    Write(hdr,contents);
    Check(bool(lv::LoadEnvironmentMap(hdr)),"Radiance HDR panoramas load through the public asset API");
}catch(const std::exception& e){Check(false,e.what());}return Finish();}
