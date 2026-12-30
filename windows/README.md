# Graft for Windows

Native C++20 / C++/WinRT / WinUI 3 desktop app. The Windows UI is built from native controls, not HTML or C#. The unpackaged executable uses Microsoft's Windows App Runtime bootstrap API and can be launched directly.

## Install

[Download Graft for Windows x64](https://github.com/itsasheruwu/graft/releases/latest/download/Graft-Setup-x64.exe). Run `Graft-Setup-x64.exe` to install for your Windows account. Setup includes both Microsoft runtimes and installs them if needed. Launch Graft from Start and uninstall through Settings → Apps → Installed apps.

For a [portable copy](https://github.com/itsasheruwu/graft/releases/latest/download/Graft-Windows-x64.zip), extract the entire ZIP before opening `Graft.exe`. The executables are unsigned. The updater verifies a signed update manifest.

Use Windows 11 x64 with the [Windows App Runtime 1.8 x64](https://learn.microsoft.com/windows/apps/windows-app-sdk/downloads) and [Visual C++ x64 Redistributable](https://aka.ms/vs/17/release/vc_redist.x64.exe). Visual Studio is only needed to build from source.

## Installer build

After packaging a signed update, run `.\build-installer.ps1` in PowerShell 7 with Inno Setup 6 installed. Pass `-Compiler` to override the ISCC path. The script checks the update signature and Microsoft runtime signatures before building `dist\Graft-Setup-x64.exe`.

## Build and run

Prerequisites:

- Windows 11 x64 (Windows 10 version 1809 or later is the API baseline).
- Visual Studio 2026 with the **Desktop development with C++** workload, x64 MSVC tools, and Windows SDK **10.0.26100.0**.
- CMake 3.24+ and PowerShell 7.
- [Windows App Runtime 1.8 x64](https://learn.microsoft.com/windows/apps/windows-app-sdk/downloads).
- [Microsoft Visual C++ v14 x64 Redistributable](https://learn.microsoft.com/cpp/windows/latest-supported-vc-redist) for machines without the development toolchain.

From this folder in PowerShell:

```powershell
.\build.ps1 -Configuration Debug -Verify
```

`-Verify` builds, opens Graft, checks its top-level window, and leaves it running. Use `-Run` to build and launch without the verification check. Close the existing app before a rebuild, or explicitly pass `-StopRunning`.

```powershell
.\build.ps1 -Configuration Debug -StopRunning -Verify -Test
.\build.ps1 -Configuration Release
```

Outputs are `build\Debug\Graft.exe` or `build\Release\Graft.exe`. Keep the adjacent `Microsoft.WindowsAppRuntime.Bootstrap.dll` alongside the executable. This is a framework-dependent unpackaged build: the Windows App Runtime must be installed separately. Developer Mode, app registration, and a signing certificate are not required.

Keep `GraftNativeHost.exe` and the `resources` folder beside Graft as well. Create a portable Release ZIP with:

```powershell
.\build.ps1 -Configuration Release -Test
.\package.ps1
```

Extract `dist\Graft-Windows-x64.zip` to a permanent folder and launch `Graft.exe`. See [Windows updates](docs/UPDATES.md) for signature verification and the automatic install policy. The executables do not carry Authenticode signatures.

The script selects the installed MSVC x64 environment and NMake, avoiding a dependency on a specific Visual Studio CMake generator. It uses the global NuGet cache when possible and downloads missing pinned Microsoft packages from the official NuGet feed into `.packages`. No machine settings are changed.

## Background operation

`Graft.exe --background` runs its tray and services without activating a window. Startup errors are logged to debug output in this mode. Opening Graft normally or choosing Open from its tray is an explicit user action that opens the window.

`GraftIntegrationCli.exe --status` reports configured state and a timestamped saved service-health snapshot. Mutation commands require an explicit `--approved` flag after any required action-time approval. Spotify setup and automatic repair default to `--no-restart`; changes load after a later Spotify restart. The helper never starts GUI/runtime services itself or exposes credentials.

## Native architecture

- `src/main.cpp`: official runtime bootstrap, WinUI application lifecycle and top-level window.
- `src/AppWindow.h/.cpp`: native UI, exposed through `BuildGraftWindow(Window const&)`.
- `src/State.h/.cpp`: persistent shared state and browser/app JSON protocol.
- `src/NativeHost.h/.cpp`: Chrome native messaging bridge.
- `src/Services.h/.cpp`: Keep Awake, startup and Explorer controls, watcher services, local activity, and the optional Spotify receiver/bridge setup.
- `tools/IntegrationCli.cpp`: one-shot approved bridge setup/status without GUI or Spotify restart.
- `src/native_host_main.cpp`: dedicated `GraftNativeHost.exe` console entry point with binary stdin/stdout.
- `tests/StateTests.cpp`: state/protocol tests, run through `-Test` / CTest.
- `tests/ServiceLogicTests.cpp`: Roblox transitions, Spotify freshness, bounded HTTP framing and token checks.
- `tests/LidLogicTests.cpp`: physical transition and hinge-threshold logic.
- `tests/CodexIntegrationTests.cpp`: account binding, quota guards, confirmation, idempotency and uncertain reset outcomes using fake transports.
- `tests/SpotifyBridgeTests.mjs`: real bridge JavaScript validation and timeout tests under Node.
- `tests/ServicesTests.cpp`: isolated history/activity, input validation, snapshots and rejected unapproved actions; no live system changes.

The native host intentionally does not load WinUI or the Windows App Runtime. Native messaging registration is opt-in and is not performed by a normal build or first launch.

C++/WinRT projections are generated by the Windows SDK `cppwinrt.exe` into the ignored build directory. WebView2 metadata is a transitive WinUI SDK projection requirement; the app does not use WebView2 to render its interface.

## Features and verification

The package includes Graft for Chrome 1.0.4. Extract the full Windows ZIP to a permanent folder. In **Connection**, select **Set up bridge** and confirm. In Chrome or Edge, open `chrome://extensions` or `edge://extensions`, enable Developer mode, select **Load unpacked** and choose the **Extension** folder beside Graft.exe. Return to **Connection** to verify **Extension connected**. Reload existing tabs to apply the tweaks. The bundled copy has a stable ID. Use **Manual setup** only for a separate extension build with a different ID.

- **Windows Tweaks** includes Caffeinate, window and startup preferences, Explorer settings, signed Windows updates, Spotify maintenance, taskbar AI usage meters, banked Codex resets and lid previews.
- Native audio mixing is excluded. Sound Booster runs in the browser extension.
- **Activity** includes local troubleshooting and retries. Roblox logs and listening history support search, filters and summary counts.
- Closing the window keeps services running in the tray by default. Turn off **Keep running in the tray** for exit on close. Choose **Quit Graft** to stop the app and release power requests.

While Graft is running, use `Graft.exe --caffeinate start 60`, `extend 30`, `status` or `end`. The `--stay-awake` alias also works. Start and extend accept 1–240 minutes per command. In PowerShell, pipe a command to `Out-String` to wait for this GUI executable and read its response.

Automatic Codex redemption, AI meters and Spicetify updates start off. [Codex reset behavior](docs/CODEX_RESETS.md) describes the account approval, expiry checks and retry ledger. [Feature parity](docs/FEATURE_PARITY.md) lists platform differences and verification boundaries.

## Pinned build dependencies

- Windows App SDK WinUI 1.8.260224000
- Windows App SDK Foundation 1.8.260222000
- Windows App SDK InteractiveExperiences 1.8.260125001
- Windows App SDK Runtime 1.8.260317003
- Microsoft.Web.WebView2 1.0.3179.45 (metadata only)

Microsoft references: [unpackaged runtime initialization](https://learn.microsoft.com/windows/apps/windows-app-sdk/deploy-unpackaged-apps), [C++/WinRT](https://learn.microsoft.com/windows/uwp/cpp-and-winrt-apis/intro-to-using-cpp-with-winrt), and [WinUI 3](https://learn.microsoft.com/windows/apps/winui/winui3/).
