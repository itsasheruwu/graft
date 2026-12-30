#include "LidEffects.h"
#include "LidLogic.h"
#include <commctrl.h>
#include <powrprof.h>
#include <winrt/Windows.Devices.Sensors.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.UI.ViewManagement.h>
#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <algorithm>
#include <chrono>
#include <cstring>

#pragma comment(lib, "powrprof.lib")
#pragma comment(lib, "comctl32.lib")

namespace graft {
using namespace winrt;
using namespace Microsoft::UI;
using namespace Microsoft::UI::Xaml;
using namespace Windows::Devices::Sensors;
using namespace Windows::Foundation::Numerics;

namespace {
constexpr UINT_PTR SubclassId = 0x474C4944;
// Microsoft documents this GUID as an open/closed DWORD, not an angle.
constexpr GUID LidSwitchGuid{0xBA3E0F4D, 0xB817, 0x4094, {0xA2,0xD1,0xD5,0x63,0x79,0xE6,0xA0,0xF3}};
std::wstring failure() {
    try { throw; }
    catch (hresult_error const& error) { return std::wstring(error.message()); }
    catch (...) { return L"Windows could not start the lid effect."; }
}
bool animationsEnabled() {
    try { return Windows::UI::ViewManagement::UISettings().AnimationsEnabled(); }
    catch (...) { return false; }
}
bool knownStyle(std::wstring const& style) {
    return style == L"fold" || style == L"crease" || style == L"fade" || style == L"aperture" || style == L"shutter";
}
}

struct LidEffects::Impl : std::enable_shared_from_this<Impl> {
    HWND window{};
    FrameworkElement content{nullptr};
    Dispatching::DispatcherQueue queue{nullptr};
    Composition::Visual visual{nullptr};
    HingeAngleSensor sensor{nullptr};
    event_token sensorToken{};
    HPOWERNOTIFY powerNotification{};
    LidAnimationOptions options;
    LidEffectsStatus health;
    lid::Transitions lidState, angleState;
    bool disposed = false;
    uint64_t animationGeneration = 0;

    Impl(HWND handle, FrameworkElement const& element) : window(handle), content(element), queue(element.DispatcherQueue()) {
        SYSTEM_POWER_CAPABILITIES capabilities{};
        health.capabilityKnown = GetPwrCapabilities(&capabilities) != FALSE;
        health.lidPresent = health.capabilityKnown && capabilities.LidPresent;
        health.reducedMotion = !animationsEnabled();
        try { visual = Hosting::ElementCompositionPreview::GetElementVisual(content); }
        catch (...) { health.lastError = failure(); }
        if (!SetWindowSubclass(window, windowProcedure, SubclassId, reinterpret_cast<DWORD_PTR>(this)))
            health.lastError = L"Windows did not attach the lid notification listener.";
    }
    ~Impl() { stop(); }

    static LRESULT CALLBACK windowProcedure(HWND handle, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR data) {
        auto self = reinterpret_cast<Impl*>(data);
        if (!self->disposed && message == WM_POWERBROADCAST && wParam == PBT_POWERSETTINGCHANGE && lParam) {
            auto change = reinterpret_cast<POWERBROADCAST_SETTING const*>(lParam);
            if (IsEqualGUID(change->PowerSetting, LidSwitchGuid) && change->DataLength == sizeof(DWORD)) {
                DWORD value{}; std::memcpy(&value, change->Data, sizeof(value));
                if (value <= 1) self->receiveLid(value == 1);
            }
        }
        if (!self->disposed && message == WM_POWERBROADCAST &&
            (wParam == PBT_APMRESUMEAUTOMATIC || wParam == PBT_APMRESUMESUSPEND)) self->resetVisual();
        return DefSubclassProc(handle, message, wParam, lParam);
    }

    static fire_and_forget probeSensor(std::shared_ptr<Impl> self) {
        auto ui = apartment_context();
        HingeAngleSensor candidate{nullptr};
        std::wstring error;
        co_await resume_background();
        try { candidate = co_await HingeAngleSensor::GetDefaultAsync(); }
        catch (...) { error = failure(); }
        try { co_await ui; } catch (...) { co_return; }
        if (self->disposed) co_return;
        self->sensor = candidate;
        self->health.sensorProbeComplete = true;
        self->health.angleSensorPresent = static_cast<bool>(candidate);
        // Absence is a normal platform capability result. Errors remain visible.
        if (!error.empty()) self->health.lastError = L"Hinge sensor probe: " + error;
        self->updateMonitoring();
    }

    void configure(LidAnimationOptions value) {
        if (disposed) return;
        if (!knownStyle(value.style)) value.style = L"fold";
        if (!std::isfinite(value.startAngle)) value.startAngle = 90.;
        value.startAngle = std::clamp(value.startAngle, 20., 120.);
        bool changedThreshold = options.startAngle != value.startAngle;
        options = value;
        health.enabled = options.enabled;
        if (changedThreshold) angleState.reset();
        updateMonitoring();
        if (!options.enabled) resetVisual();
    }

    void updateMonitoring() {
        if (disposed) return;
        if (options.enabled && health.lidPresent && !powerNotification) {
            powerNotification = RegisterPowerSettingNotification(window, &LidSwitchGuid, DEVICE_NOTIFY_WINDOW_HANDLE);
            if (!powerNotification) health.lastError = L"Windows could not register for lid switch notifications.";
        } else if (!options.enabled && powerNotification) {
            UnregisterPowerSettingNotification(powerNotification); powerNotification = nullptr; lidState.reset();
        }
        health.notificationsRegistered = powerNotification != nullptr;
        if (options.enabled && sensor && !sensorToken.value) {
            auto weak = weak_from_this();
            try {
                sensor.ReportThresholdInDegrees(std::max(1., sensor.MinReportThresholdInDegrees()));
                sensorToken = sensor.ReadingChanged([weak](auto const&, HingeAngleSensorReadingChangedEventArgs const& args) {
                    double angle = args.Reading().AngleInDegrees();
                    if (auto self = weak.lock()) self->queue.TryEnqueue([weak, angle] {
                        if (auto alive = weak.lock(); alive && !alive->disposed && alive->options.enabled) alive->receiveAngle(angle);
                    });
                });
            } catch (...) { health.lastError = L"Hinge sensor readings: " + failure(); }
        } else if ((!options.enabled || !sensor) && sensorToken.value) {
            try { sensor.ReadingChanged(sensorToken); } catch (...) {}
            sensorToken = {}; angleState.reset();
        }
    }

    void receiveLid(bool open) {
        if (!options.enabled) return;
        bool initial = !lidState.current().has_value();
        auto direction = lidState.observe(open);
        health.lidOpen = open;
        if (direction == lid::Direction::None) { if (initial) health.lastEvent = open ? L"Initial lid state: open" : L"Initial lid state: closed"; return; }
        ++health.lidTransitions;
        health.lastEvent = open ? L"Windows reported a lid opening" : L"Windows reported a lid closing";
        if (!sensorToken.value) play(direction, false);
    }

    void receiveAngle(double angle) {
        if (!std::isfinite(angle) || angle < 0 || angle > 360) return;
        health.angle = angle;
        auto direction = angleState.observeAngle(angle, options.startAngle);
        if (direction == lid::Direction::None) return;
        ++health.angleTransitions;
        health.lastEvent = direction == lid::Direction::Opening ? L"Hinge angle crossed the opening threshold" : L"Hinge angle crossed the closing threshold";
        play(direction, false);
    }

    void resetVisual() {
        ++animationGeneration;
        if (!visual) return;
        visual.StopAnimation(L"Scale"); visual.StopAnimation(L"Opacity"); visual.StopAnimation(L"RotationAngleInDegrees");
        visual.Scale({1, 1, 1}); visual.Opacity(1); visual.RotationAngleInDegrees(0);
        health.animationInProgress = false;
    }

    void play(lid::Direction direction, bool preview) noexcept {
        try { playCore(direction, preview); }
        catch (...) {
            health.lastError = failure();
            try { resetVisual(); } catch (...) {}
        }
    }

    void playCore(lid::Direction direction, bool preview) {
        if (disposed || !visual) return;
        if (!preview && ((direction == lid::Direction::Opening && !options.animateOpening) || (direction == lid::Direction::Closing && !options.animateClosing))) return;
        resetVisual();
        if (preview) ++health.previewCount;
        ++health.animationCount;
        health.reducedMotion = !animationsEnabled();
        if (health.reducedMotion) { health.lastEvent = L"Animation skipped because Windows animation effects are disabled"; ++health.completedAnimations; return; }
        visual.CenterPoint({static_cast<float>(content.ActualWidth()/2), static_cast<float>(content.ActualHeight()/2), 0});
        visual.RotationAxis({1, 0, 0});
        auto compositor = visual.Compositor();
        auto batch = compositor.CreateScopedBatch(Composition::CompositionBatchTypes::Animation);
        float3 folded{1, .18f, 1};
        float rotation = -55.f;
        float opacity = .55f;
        if (options.style == L"crease") { folded = {1, .4f, 1}; rotation = 35.f; }
        else if (options.style == L"fade") { folded = {1, 1, 1}; rotation = 0; opacity = .15f; }
        else if (options.style == L"aperture") { folded = {.35f, .35f, 1}; rotation = 0; }
        else if (options.style == L"shutter") { folded = {.12f, 1, 1}; rotation = 0; }
        auto duration = std::chrono::milliseconds(preview ? 900 : 360);
        auto scale = compositor.CreateVector3KeyFrameAnimation(); scale.Duration(duration);
        auto alpha = compositor.CreateScalarKeyFrameAnimation(); alpha.Duration(duration);
        auto turn = compositor.CreateScalarKeyFrameAnimation(); turn.Duration(duration);
        // Closing is a short pulse. Always return to a usable window even if a
        // device sleeps before sending an opening event or uses an external display.
        if (preview || direction == lid::Direction::Closing) {
            scale.InsertKeyFrame(0, {1,1,1}); scale.InsertKeyFrame(.45f, folded);
            alpha.InsertKeyFrame(0, 1); alpha.InsertKeyFrame(.45f, opacity);
            turn.InsertKeyFrame(0, 0); turn.InsertKeyFrame(.45f, rotation);
        } else {
            scale.InsertKeyFrame(0, folded); alpha.InsertKeyFrame(0, opacity); turn.InsertKeyFrame(0, rotation);
        }
        scale.InsertKeyFrame(1, {1,1,1}); alpha.InsertKeyFrame(1,1); turn.InsertKeyFrame(1,0);
        auto generation = animationGeneration;
        auto weak = weak_from_this();
        batch.Completed([weak, generation](auto const&, auto const&) {
            if (auto self = weak.lock()) self->queue.TryEnqueue([weak, generation] {
                if (auto alive = weak.lock(); alive && !alive->disposed && alive->animationGeneration == generation) {
                    alive->health.animationInProgress = false;
                    ++alive->health.completedAnimations;
                }
            });
        });
        health.animationInProgress = true;
        visual.StartAnimation(L"Scale", scale); visual.StartAnimation(L"Opacity", alpha); visual.StartAnimation(L"RotationAngleInDegrees", turn);
        batch.End();
        if (preview) health.lastEvent = L"Preview played; this does not verify a physical lid event";
    }

    LidEffectsStatus status() const {
        auto result = health;
        result.reducedMotion = !animationsEnabled();
        if (!result.sensorProbeComplete) { result.mode = L"Checking hardware"; result.detail = L"Checking Windows lid and hinge sensor support."; }
        else if (sensorToken.value) { result.mode = L"Hinge-angle thresholds"; result.detail = L"Graft animates when the real hinge angle crosses the selected threshold. Only Graft content animates."; }
        else if (powerNotification) { result.mode = L"Lid switch events"; result.detail = L"Windows reports open or closed, without continuous angle data. Closing can coincide with Windows turning off the display."; }
        else if (result.lidPresent || result.angleSensorPresent) { result.mode = L"Off"; result.detail = L"Supported hardware detected. Enable to listen while Graft runs."; }
        else { result.mode = L"Preview only"; result.detail = result.capabilityKnown ? L"Windows reports no lid switch or compatible hinge-angle sensor on this PC. Preview remains available." : L"Windows lid capability could not be determined; no compatible hinge-angle sensor was found. Preview remains available."; }
        return result;
    }

    void stop() {
        if (disposed) return;
        try { resetVisual(); } catch (...) {}
        disposed = true;
        if (sensorToken.value) { try { sensor.ReadingChanged(sensorToken); } catch (...) {} sensorToken = {}; }
        if (powerNotification) { UnregisterPowerSettingNotification(powerNotification); powerNotification = nullptr; }
        RemoveWindowSubclass(window, windowProcedure, SubclassId);
        health.notificationsRegistered = false;
    }
};

LidEffects::LidEffects(HWND window, FrameworkElement const& content) : p(std::make_shared<Impl>(window, content)) { Impl::probeSensor(p); }
LidEffects::~LidEffects() { stop(); }
void LidEffects::configure(LidAnimationOptions const& options) { p->configure(options); }
LidEffectsStatus LidEffects::status() const { return p->status(); }
void LidEffects::preview() { p->play(lid::Direction::Closing, true); }
void LidEffects::stop() { if (p) p->stop(); }
}
