# Windows lid response effects

The Windows implementation is a new in-window equivalent of the Mac feature. It animates only Graft's content with Fold, Crease, Fade, Aperture or Shutter transformations. It does not capture the desktop, draw over other apps, install drivers, change lid/sleep policies, or prevent Windows from sleeping.

## Hardware modes

- **Hinge-angle thresholds:** if Windows exposes a compatible `Windows.Devices.Sensors.HingeAngleSensor`, the effect triggers when readings cross the chosen start angle. A two-degree hysteresis band suppresses jitter. This API represents a hinge sensor in supported dual-screen hardware; it is not a universal laptop angle sensor.
- **Lid switch events:** if Windows reports a lid switch, Graft can register for `GUID_LIDSWITCH_STATE_CHANGE`. Windows reports open/closed only. The first notification seeds the current state; subsequent real transitions can trigger effects. A closing notification may coincide with the display powering down, so a closing effect may not be visible before sleep.
- **Preview only:** if neither source is present, preview still works and the UI reports that live lid triggering is unavailable on that PC. Preview is not evidence of physical sensor delivery.

Monitoring is disabled by default. Registration and sensor subscriptions exist only while the feature is enabled in the running process, and are released on disable/stop. Preview never enables monitoring. Windows animation-effects preference is respected: when animations are disabled, motion is skipped. Every animation returns Graft to its normal appearance, including closing pulses, so missing resume notifications cannot leave the window folded or hidden.

This does not reproduce the Mac's continuous full-desktop deformation. The Mac implementation uses its own sensor pipeline, desktop still capture and Metal renderer. Those implementations and their dependencies have not been copied into this Windows module.

## Verification

`tests/LidLogicTests.cpp` tests initial sample suppression, duplicate suppression, real direction transitions, invalid angle bounds, and threshold hysteresis. The module also exposes separate physical transition counts, preview count and completed animation count for live verification. A preview must not be reported as a real lid event. A physical open/close or hinge-angle test requires matching hardware and the user to operate its lid; no simulated event is used as proof of hardware behavior.

The initial CIM device inventory was unavailable in the sandbox. App-side read-only capability checks use the documented Windows APIs below and report the actual result rather than inferring hardware from the machine name.

## Microsoft references

- [Registering for power events](https://learn.microsoft.com/windows/win32/power/registering-for-power-events)
- [Power setting GUIDs, including lid switch state](https://learn.microsoft.com/windows/win32/power/power-setting-guids)
- [RegisterPowerSettingNotification](https://learn.microsoft.com/windows/win32/api/winuser/nf-winuser-registerpowersettingnotification)
- [GetPwrCapabilities](https://learn.microsoft.com/windows/win32/api/powerbase/nf-powerbase-getpwrcapabilities)
- [SYSTEM_POWER_CAPABILITIES.LidPresent](https://learn.microsoft.com/windows/win32/api/winnt/ns-winnt-system_power_capabilities)
- [HingeAngleSensor](https://learn.microsoft.com/uwp/api/windows.devices.sensors.hingeanglesensor)
- [UISettings.AnimationsEnabled](https://learn.microsoft.com/uwp/api/windows.ui.viewmanagement.uisettings.animationsenabled)
- [WinUI composition animation](https://learn.microsoft.com/windows/apps/develop/composition/composition-animation)
