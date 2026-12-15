#include "GraphicsQuality.h"
#include "CinematicPost.h"
#include <sokol_gfx.h>
#include <bit>
#include <algorithm>
#if defined(__EMSCRIPTEN__)
#include <GLES3/gl3.h>
#endif
#if defined(_WIN32)
#include <d3d11.h>
#undef GetObject
#elif defined(__APPLE__)
#import <Metal/Metal.h>
#endif

namespace lv::detail {
QualityCapabilities QueryQualityCapabilities() {
    QualityCapabilities caps;if (!sg_isvalid()) {return caps;}
    const auto defaults=sg_query_desc().environment.defaults;
    const auto color=sg_query_pixelformat(defaults.color_format),depth=sg_query_pixelformat(defaults.depth_format);
    caps.GraphicsAvailable=color.render && color.sample && color.filter && depth.render;
    caps.PbrLighting=caps.GraphicsAvailable;
    caps.DepthSampling=CanReduceSceneDepth(1);
    caps.MsaaDepthSampling=CanReduceSceneDepth(2);
    caps.MaxRenderSize=std::min(8192,sg_query_limits().max_image_size_2d);caps.MaxTextureSize=sg_query_limits().max_image_size_2d;
    const auto shadow=sg_query_pixelformat(SG_PIXELFORMAT_R32F),shadowDepth=sg_query_pixelformat(SG_PIXELFORMAT_DEPTH),hdr=sg_query_pixelformat(SG_PIXELFORMAT_RGBA16F);
    caps.ShadowMapping=shadow.render && shadow.sample && shadowDepth.render;
    caps.HdrPostProcessing=hdr.render && hdr.sample && hdr.filter;
    caps.RectAreaLighting=hdr.sample&&hdr.filter;caps.LocalShadowMapping=caps.ShadowMapping;
    const auto bc3=sg_query_pixelformat(SG_PIXELFORMAT_BC3_RGBA),sbc3=sg_query_pixelformat(SG_PIXELFORMAT_BC3_SRGBA);caps.Bc3Textures=bc3.sample && bc3.filter && sbc3.sample && sbc3.filter;
#if defined(__EMSCRIPTEN__)
    caps.Backend=GraphicsBackend::WebGL2;caps.ShadowMapping=false;caps.LocalShadowMapping=false;caps.HdrPostProcessing=false;
    caps.Bc3Textures=false;caps.MaxAnisotropy=1;
    GLint renderbufferSize=0;glGetIntegerv(GL_MAX_RENDERBUFFER_SIZE,&renderbufferSize);caps.MaxRenderSize=std::min(caps.MaxRenderSize,renderbufferSize);
#endif
#if defined(_WIN32)
    caps.Backend=GraphicsBackend::D3D11;
    auto* device=static_cast<ID3D11Device*>(const_cast<void*>(sg_d3d11_device()));
    DXGI_FORMAT colorFormat=DXGI_FORMAT_UNKNOWN,depthFormat=DXGI_FORMAT_UNKNOWN;
    switch (defaults.color_format) {
    case SG_PIXELFORMAT_RGBA8:colorFormat=DXGI_FORMAT_R8G8B8A8_UNORM;break;
    case SG_PIXELFORMAT_SRGB8A8:colorFormat=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;break;
    case SG_PIXELFORMAT_BGRA8:colorFormat=DXGI_FORMAT_B8G8R8A8_UNORM;break;
    case SG_PIXELFORMAT_SBGR8A8:colorFormat=DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;break;
    default:break;
    }
    if (defaults.depth_format == SG_PIXELFORMAT_DEPTH) {depthFormat=DXGI_FORMAT_D32_FLOAT;}
    if (defaults.depth_format == SG_PIXELFORMAT_DEPTH_STENCIL) {depthFormat=DXGI_FORMAT_D24_UNORM_S8_UINT;}
    if (color.msaa && depth.msaa && colorFormat != DXGI_FORMAT_UNKNOWN && depthFormat != DXGI_FORMAT_UNKNOWN) {
        for (int count:{2,4,8}) {UINT c=0,d=0;if (SUCCEEDED(device->CheckMultisampleQualityLevels(colorFormat,count,&c)) && SUCCEEDED(device->CheckMultisampleQualityLevels(depthFormat,count,&d)) && c && d) {caps.SampleCounts|=1u<<count;}}
    }
    if (hdr.msaa && depth.msaa && depthFormat != DXGI_FORMAT_UNKNOWN) {for (int count:{2,4,8}) {UINT c=0,d=0;if (SUCCEEDED(device->CheckMultisampleQualityLevels(DXGI_FORMAT_R16G16B16A16_FLOAT,count,&c)) && SUCCEEDED(device->CheckMultisampleQualityLevels(depthFormat,count,&d)) && c && d) {caps.HdrSampleCounts|=1u<<count;}}}
#elif defined(__APPLE__)
    caps.Backend=GraphicsBackend::Metal;id<MTLDevice> device=(__bridge id<MTLDevice>)sg_mtl_device();
    if (color.msaa && depth.msaa) {for (int count:{2,4,8}) {if ([device supportsTextureSampleCount:static_cast<NSUInteger>(count)]) {caps.SampleCounts|=1u<<count;}}}
    if (hdr.msaa && depth.msaa) {for (int count:{2,4,8}) {if ([device supportsTextureSampleCount:static_cast<NSUInteger>(count)]) {caps.HdrSampleCounts|=1u<<count;}}}
#endif
    return caps;
}
std::uint64_t SceneGeometrySignature(const Scene& scene,std::span<const RenderItem> items,
                                     std::uint64_t* surfaces,bool includePbr) {
    std::uint64_t hash=14695981039346656037ull;
    // Hash a whole scalar at a time. This signature is local to the live GPU cache.
    const auto hashInteger=[](std::uint64_t& dst,std::uint64_t value) {
        dst=std::rotl(dst ^ value,27)*0x9e3779b185ebca87ull+0x165667b19e3779f9ull;
    };
    const auto integer=[&](std::uint64_t value){hashInteger(hash,value);};
    const auto scalar=[&](float value){integer(std::bit_cast<std::uint32_t>(value));};
    const auto vector=[&](Vec3 value){scalar(value.X);scalar(value.Y);scalar(value.Z);};
    if (const auto& plane=scene.GetSectionPlane()) { vector(plane->Normal);scalar(plane->Offset); }
    for (const auto& item:items) {
        integer(item.Object);integer(reinterpret_cast<std::uintptr_t>(item.Model.get()));
        integer(item.IsolatedPart ? *item.IsolatedPart+1 : 0);
        if (item.MaterialOverrides && !item.MaterialOverrides->empty()) {
            if (surfaces) {
                hashInteger(*surfaces,item.Object);
                hashInteger(*surfaces,item.MaterialOverrides->size());
            }
            for (std::size_t index=0;index<item.Model->Materials.size();++index) {
                const auto found=item.MaterialOverrides->find(index);
                if (found == item.MaterialOverrides->end()) {continue;}
                const auto& m=found->second;
                const auto& original=item.Model->Materials[index];
                // The immutable model already identifies the default caster.
                // Hash a delta only when this override changes shadow coverage.
                const bool unlit=m.Unlit || m.Shading==ShadingModel::Unlit;
                if (unlit!=(original.Unlit || original.Shading==ShadingModel::Unlit) ||
                    m.AlphaBlend!=original.AlphaBlend || m.DoubleSided!=original.DoubleSided ||
                    m.AlphaCutoff!=original.AlphaCutoff || (m.AlphaCutoff>=0 &&
                    (m.BaseColor[3]!=original.BaseColor[3] || m.BaseColorTexture!=original.BaseColorTexture))) {
                    integer(index);integer(unlit);integer(m.AlphaBlend);integer(m.DoubleSided);scalar(m.AlphaCutoff);
                    if (m.AlphaCutoff>=0) {
                        scalar(m.BaseColor[3]);integer(m.BaseColorTexture.has_value());integer(m.BaseColorTexture.value_or(0));
                    }
                }
                if (!surfaces) continue;
                const auto field=[&](std::uint64_t value){hashInteger(*surfaces,value);};
                const auto channel=[&](float value){field(std::bit_cast<std::uint32_t>(value));};
                field(index);
                for (auto value:m.BaseColor) channel(value);
                channel(m.AlphaCutoff);channel(m.NormalScale);channel(m.MetallicFactor);channel(m.RoughnessFactor);
                field(static_cast<unsigned>(m.Shading));field(m.Unlit);field(m.DoubleSided);field(m.AlphaBlend);
                for (auto texture:{m.BaseColorTexture,m.NormalTexture,m.MetallicRoughnessTexture}) {
                    field(texture.has_value());field(texture.value_or(0));
                }
                if (includePbr && m.Shading == ShadingModel::Pbr && !m.Unlit) {
                    for (auto value:{m.EmissiveFactor.X,m.EmissiveFactor.Y,m.EmissiveFactor.Z,m.EmissiveStrength,m.OcclusionStrength}) {
                        channel(value);
                    }
                    for (auto texture:{m.EmissiveTexture,m.OcclusionTexture}) {
                        field(texture.has_value());field(texture.value_or(0));
                    }
                }
            }
        }
        if (item.Cloth) {
            integer(item.Cloth->Revision);
            continue;
        }
        for (auto value:item.WorldTransform.Elements) {scalar(value);}
        if (item.Pose) { for (const auto& matrix : item.Pose->Global) { for (auto value : matrix.Elements) { scalar(value); } } }
        if (item.Animation) {
            integer(item.Animation->Clip().has_value());integer(item.Animation->Clip().value_or(0));integer(std::bit_cast<std::uint64_t>(item.Animation->Time()));
            integer(item.Animation->Tree().has_value());if (const auto& tree=item.Animation->Tree()) {integer(tree->Tree->Signature());integer(std::bit_cast<std::uint64_t>(tree->Phase));scalar(tree->X);scalar(tree->Y);}
            integer(item.Animation->Additive().has_value());if (const auto& a=item.Animation->Additive()) {integer(a->Clip);scalar(a->Weight);integer(a->JointMask.size());for (auto weight:a->JointMask) {scalar(weight);}if (a->Weight>0 && (a->JointMask.empty() || std::any_of(a->JointMask.begin(),a->JointMask.end(),[](float weight){return weight>0;}))) {integer(std::bit_cast<std::uint64_t>(a->Time));}integer(a->Reference.SkeletonSignature);integer(a->Reference.Joints.size());for (const auto& joint:a->Reference.Joints) {integer(joint.Joint);vector(joint.Local.Position);vector(joint.Local.Scale);const auto& q=joint.Local.Rotation;scalar(q.X);scalar(q.Y);scalar(q.Z);scalar(q.W);}}
            integer(item.Animation->Blend().has_value());
            if (const auto& blend=item.Animation->Blend()) {integer(blend->SourceClip.has_value());integer(blend->SourceClip.value_or(0));for (auto value:{blend->SourceTime,blend->Duration,blend->Elapsed}) {integer(std::bit_cast<std::uint64_t>(value));}integer(blend->SourcePose.Joints.size());for (const auto& joint:blend->SourcePose.Joints) {integer(joint.Joint);vector(joint.Local.Position);vector(joint.Local.Scale);const auto& q=joint.Local.Rotation;scalar(q.X);scalar(q.Y);scalar(q.Z);scalar(q.W);}}
            const auto morphs=[&](const auto& poses) {integer(poses.size());for (const auto& pose:poses) {integer(pose.Node);for (auto weight:pose.Weights) {scalar(weight);}}};morphs(item.Animation->MorphOverrides());if (item.Animation->Blend()) {morphs(item.Animation->Blend()->SourceMorph);}
            integer(item.Animation->Overrides().Joints.size());
            for (const auto& joint:item.Animation->Overrides().Joints) {integer(joint.Joint);vector(joint.Local.Position);vector(joint.Local.Scale);const auto& q=joint.Local.Rotation;scalar(q.X);scalar(q.Y);scalar(q.Z);scalar(q.W);}
        }
    } return hash;
}
std::uint64_t SceneRenderSignature(const Scene& scene, const Camera& c, std::uint64_t geometry) {
    std::uint64_t hash=geometry;
    const auto integer=[&](std::uint64_t value){for(int i=0;i<8;++i){hash^=(value>>(i*8))&255;hash*=1099511628211ull;}};
    const auto scalar=[&](float value){integer(std::bit_cast<std::uint32_t>(value));};
    const auto vector=[&](Vec3 v){scalar(v.X);scalar(v.Y);scalar(v.Z);};
    const auto shadow=[&](const LocalShadowSettings& v){integer(v.Enabled);integer(static_cast<unsigned>(v.Filter));scalar(v.NearPlane);scalar(v.DepthBias);scalar(v.SlopeBias);};
    integer(scene.ParticleRenderSignature());
    const auto& panorama = scene.GetEnvironmentPanorama();
    integer(reinterpret_cast<std::uintptr_t>(panorama.Image.get()));
    scalar(panorama.RotationRadians);
    scalar(panorama.Intensity);
    const auto& sky = scene.GetAtmosphereSky();
    integer(sky.has_value());
    if (sky) {
        integer(sky->SunVisible);integer(sky->MoonVisible);vector(sky->MoonDirection);
        const auto& clouds = sky->Clouds;
        integer(static_cast<unsigned>(clouds.Mode));
        for (float value : {sky->GroundLevelMeters, sky->Haze, sky->Exposure, sky->MoonAngularDiameterDegrees,
             sky->MoonPhase, sky->StarsIntensity, clouds.Coverage, clouds.Density, clouds.BaseHeightMeters,
             clouds.ThicknessMeters, clouds.ScaleMeters, clouds.WindMetersPerSecond[0],
             clouds.WindMetersPerSecond[1], clouds.TimeSeconds, clouds.ShadowStrength, sky->ReflectionIntensity}) {
            scalar(value);
        }
    }
    const auto& environment = scene.GetEnvironmentLighting();
    const auto& water=scene.GetWaterSurface();
    integer(water.has_value());
    if (water) {
        vector(water->Center);vector(water->ShallowColor);vector(water->DeepColor);
        for (const auto value : {water->HalfSizeMeters[0],water->HalfSizeMeters[1],water->ClarityMeters,
                                 water->RippleStrength,water->TimeSeconds}) { scalar(value); }
    }
    integer(reinterpret_cast<std::uintptr_t>(environment.Map.get()));
    integer(environment.Studio);
    scalar(environment.RotationRadians);
    scalar(environment.Intensity);
    vector(c.Position);vector(c.Target);vector(c.Up);scalar(c.VerticalFovRadians);scalar(c.NearPlane);scalar(c.FarPlane);
    integer(static_cast<unsigned>(c.Projection));scalar(c.OrthographicHeight);
    const auto& cinematic = c.Cinematic;
    integer(static_cast<unsigned>(cinematic.FocusMode));
    integer(cinematic.ApplyManualExposure);
    for (float value : {cinematic.FocusDistance, cinematic.Aperture, cinematic.ShutterSeconds, cinematic.ISO,
                        cinematic.ExposureCompensation, cinematic.MaxBlurPixels, cinematic.Vignette,
                        cinematic.LetterboxAspect, cinematic.LensFlare, cinematic.FlareThreshold, c.Effects.FadeOpacity()}) {
        scalar(value);
    }
    const auto& l=scene.Sun;vector(l.Direction);vector(l.Color);scalar(l.Intensity);scalar(l.Ambient);
    integer(scene.PointLights.size());for (const auto& light:scene.PointLights) {vector(light.Position);vector(light.Color);scalar(light.Intensity);scalar(light.Range);}
    integer(scene.SpotLights.size());for (const auto& light:scene.SpotLights) {vector(light.Position);vector(light.Direction);vector(light.Color);scalar(light.Intensity);scalar(light.Range);scalar(light.InnerConeRadians);scalar(light.OuterConeRadians);}
    vector(scene.Ambient.Color);scalar(scene.Ambient.Intensity);integer(scene.LocalShadowResolution);
    for(const auto& v:scene.PointLights){shadow(v.Shadow);}for(const auto& v:scene.SpotLights){shadow(v.Shadow);}
    integer(scene.RectLights.size());for(const auto& v:scene.RectLights){vector(v.Position);vector(v.Direction);vector(v.Up);vector(v.Color);scalar(v.Intensity);scalar(v.Width);scalar(v.Height);scalar(v.Range);integer(v.TwoSided);}
    return hash;
}

bool SceneHasActiveAnimation(const Scene& scene, std::span<const RenderItem> items) {
    for (const auto& item : items) {
        auto driver = item.Object;
        while (scene.GetObject(driver).LeaderPose) { driver = scene.GetObject(driver).LeaderPose; }
        const auto& player = scene.GetObject(driver).Animation;
        if (player.Speed() == 0) { continue; }
        if (player.State() == PlaybackState::Playing) { return true; }
        if (const auto& a = player.Additive(); a && a->State == PlaybackState::Playing && a->Speed != 0 && a->Weight > 0 &&
            (a->JointMask.empty() || std::any_of(a->JointMask.begin(), a->JointMask.end(), [](float weight) { return weight > 0; }))) { return true; }
    }
    return false;
}
}
