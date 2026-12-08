#pragma once

#include <minvex/Math.h>
#include <cstdint>

namespace lv {

enum class DepthOfFieldMode { Off, Manual, Auto };

struct CinematicCameraSettings {
    DepthOfFieldMode FocusMode = DepthOfFieldMode::Off;
    float FocusDistance = 5.0f;      // Meters along the view axis; fallback for Auto.
    float Aperture = 4.0f;           // F-number.
    float ShutterSeconds = 1.0f / 64;
    float ISO = 100.0f;
    bool ApplyManualExposure = true;
    float ExposureCompensation = 0; // Stops, in Manual mode.
    float MaxBlurPixels = 8.0f;      // Radius at 720p.
    float Vignette = 0;              // 0..1.
    float LetterboxAspect = 0;       // Width / height, 0 disables.
    float LensFlare = 0;             // 0..1.
    float FlareThreshold = 0.85f;    // Scene-linear brightness before exposure.

    void Validate() const;          // Throws std::invalid_argument.
    float EV100() const;
    bool operator==(const CinematicCameraSettings&) const = default;
};

struct CameraShake {
    float Duration = 0.35f;                 // Seconds.
    float Translation = 0.04f;              // Per-axis peak in world units.
    float RotationRadians = 0.025f;         // Per-axis peak.
    float Frequency = 14.0f;                 // Hz.
    std::uint32_t Seed = 0;
};

class CameraEffects {
public:
    // A new shake replaces the previous one. Fade transitions start at the
    // current opacity; a zero duration immediately sets the requested opacity.
    void PlayShake(const CameraShake& shake = {});
    void StopShake() noexcept;
    void SetFadeOpacity(float opacity);
    void FadeIn(float seconds);
    void FadeOut(float seconds);
    void Advance(double seconds);
    float FadeOpacity() const noexcept { return fadeOpacity_; }

private:
    friend struct Camera;
    CameraShake shake_{};
    double shakeElapsed_ = 0;
    bool shaking_ = false;
    float fadeOpacity_ = 0, fadeStart_ = 0, fadeTarget_ = 0, fadeDuration_ = 0;
    double fadeElapsed_ = 0;
    void StartFade(float target, float seconds);
};

} // namespace lv
