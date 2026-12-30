#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef GetCurrentTime
#undef GetCurrentTime
#endif
#include <winrt/Microsoft.UI.Xaml.h>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace graft {
struct LidAnimationOptions {
    bool enabled = false;
    bool animateOpening = true;
    bool animateClosing = true;
    std::wstring style = L"fold"; // fold, crease, fade, aperture, shutter
    double startAngle = 90.;
};

struct LidEffectsStatus {
    bool capabilityKnown = false;
    bool lidPresent = false;
    bool sensorProbeComplete = false;
    bool angleSensorPresent = false;
    bool notificationsRegistered = false;
    bool enabled = false;
    bool reducedMotion = false;
    bool animationInProgress = false;
    std::optional<bool> lidOpen;
    std::optional<double> angle;
    uint64_t lidTransitions = 0;
    uint64_t angleTransitions = 0;
    uint64_t previewCount = 0;
    uint64_t animationCount = 0;
    uint64_t completedAnimations = 0;
    std::wstring mode;
    std::wstring detail;
    std::wstring lastEvent;
    std::wstring lastError;
};

// UI-thread object. No desktop capture, driver installation or power-policy
// changes. Monitoring is process-scoped and is released on disable/stop.
// Only the supplied Graft element animates; preview never enables monitoring.
class LidEffects {
public:
    LidEffects(HWND window, winrt::Microsoft::UI::Xaml::FrameworkElement const& content);
    ~LidEffects();
    LidEffects(LidEffects const&) = delete;
    LidEffects& operator=(LidEffects const&) = delete;
    void configure(LidAnimationOptions const& options);
    LidEffectsStatus status() const;
    void preview();
    void stop();
private:
    struct Impl;
    std::shared_ptr<Impl> p;
};
}
