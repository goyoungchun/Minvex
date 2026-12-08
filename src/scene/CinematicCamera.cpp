#include <minvex/Scene.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace lv {
namespace {
bool InRange(float value, float low, float high) {
    return std::isfinite(value) && value >= low && value <= high;
}
}

void CinematicCameraSettings::Validate() const {
    if (FocusMode != DepthOfFieldMode::Off && FocusMode != DepthOfFieldMode::Manual && FocusMode != DepthOfFieldMode::Auto) {
        throw std::invalid_argument("Unknown depth-of-field mode.");
    }
    if (!InRange(Aperture, .7f, 64) || !InRange(ShutterSeconds, 1.f / 32000, 60) || !InRange(ISO, 1, 204800) ||
        !InRange(FocusDistance, .001f, 1e6f) || !InRange(ExposureCompensation, -10, 10) ||
        !InRange(MaxBlurPixels, 0, 16) || !InRange(Vignette, 0, 1) || !InRange(LensFlare, 0, 1) ||
        !InRange(FlareThreshold, 0, 64) || (LetterboxAspect != 0 && !InRange(LetterboxAspect, 1, 4))) {
        throw std::invalid_argument("Cinematic camera settings exceed the supported ranges.");
    }
}

float CinematicCameraSettings::EV100() const {
    Validate();
    return std::log2(Aperture * Aperture * 100.0f / (ShutterSeconds * ISO));
}

void CameraEffects::PlayShake(const CameraShake& shake) {
    if (!InRange(shake.Duration, 0, 60) || !InRange(shake.Translation, 0, 100) ||
        !InRange(shake.RotationRadians, 0, .5f) || !InRange(shake.Frequency, .1f, 120)) {
        throw std::invalid_argument("Camera shake settings exceed the supported ranges.");
    }
    shake_ = shake;
    shakeElapsed_ = 0;
    shaking_ = shake.Duration > 0 && (shake.Translation > 0 || shake.RotationRadians > 0);
}

void CameraEffects::StopShake() noexcept { shaking_ = false; }

void CameraEffects::SetFadeOpacity(float opacity) {
    if (!InRange(opacity, 0, 1)) {
        throw std::invalid_argument("Camera fade opacity must be in [0, 1].");
    }
    StartFade(opacity, 0);
}

void CameraEffects::FadeIn(float seconds) { StartFade(0, seconds); }
void CameraEffects::FadeOut(float seconds) { StartFade(1, seconds); }

void CameraEffects::StartFade(float target, float seconds) {
    if (!std::isfinite(seconds) || seconds < 0) {
        throw std::invalid_argument("Camera fade duration must be finite and nonnegative.");
    }
    fadeStart_ = fadeOpacity_;
    fadeTarget_ = target;
    fadeDuration_ = seconds;
    fadeElapsed_ = 0;
    if (seconds == 0) { fadeOpacity_ = target; }
}

void CameraEffects::Advance(double seconds) {
    if (!std::isfinite(seconds) || seconds < 0) {
        throw std::invalid_argument("Camera effects delta must be finite and nonnegative.");
    }
    if (shaking_) {
        shakeElapsed_ += seconds;
        if (shakeElapsed_ >= shake_.Duration) { StopShake(); }
    }
    if (fadeElapsed_ < fadeDuration_) {
        fadeElapsed_ = std::min(fadeElapsed_ + seconds, double(fadeDuration_));
        fadeOpacity_ = std::lerp(fadeStart_, fadeTarget_, float(fadeElapsed_ / fadeDuration_));
    }
}

Camera Camera::RenderPose() const {
    auto camera = *this;
    camera.Effects.StopShake();
    if (!Effects.shaking_ || Effects.shakeElapsed_ == 0) { return camera; }
    const auto& shake = Effects.shake_;
    const double elapsed = Effects.shakeElapsed_;
    const float progress = float(elapsed / shake.Duration);
    const float envelope = std::min(progress * 10, 1.f) * (1 - progress) * (1 - progress);
    const auto wave = [&](std::uint32_t axis, double rate) {
        const std::uint32_t phase = (shake.Seed + axis) * 2654435761u;
        return envelope * float(std::sin(2 * std::numbers::pi * (elapsed * shake.Frequency * rate + double(phase) / 4294967296.0)));
    };
    const auto basis = Mat4::LookAt(Position, Target, Up).Elements;
    const auto toWorld = [&](Vec3 p) {
        return Vec3{basis[0]*p.X + basis[1]*p.Y + basis[2]*p.Z,
                    basis[4]*p.X + basis[5]*p.Y + basis[6]*p.Z,
                    basis[8]*p.X + basis[9]*p.Y + basis[10]*p.Z};
    };
    const auto offset = toWorld({shake.Translation*wave(1, 1), shake.Translation*wave(2, 1.31), shake.Translation*wave(3, .73)});
    const auto rotation = Mat4::RotationY(shake.RotationRadians*wave(4, 1.13)) *
                          Mat4::RotationX(shake.RotationRadians*wave(5, .91));
    const double distance = std::hypot(double(Target.X)-Position.X, double(Target.Y)-Position.Y, double(Target.Z)-Position.Z);
    const auto direction = toWorld(rotation.TransformPoint({0, 0, -1}));
    camera.Position = {Position.X+offset.X, Position.Y+offset.Y, Position.Z+offset.Z};
    camera.Target = {float(camera.Position.X+distance*direction.X), float(camera.Position.Y+distance*direction.Y),
                     float(camera.Position.Z+distance*direction.Z)};
    camera.Up = toWorld(rotation.TransformPoint({0, 1, 0}));
    return camera;
}

} // namespace lv
