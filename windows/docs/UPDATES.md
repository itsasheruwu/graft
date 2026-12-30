# Graft for Windows updates

Extract the entire ZIP to its own writable folder. Keep GraftUpdater.exe beside Graft.exe. The portable release checks GitHub on startup and daily while running. Under **Windows Tweaks → Updates**, turn off **Install updates automatically** to disable automatic checks and installation on quit. Developer builds default to manual checks.

Use **Check for Updates** in the tray or Windows Tweaks to check manually. Graft downloads a newer package and offers **Install and restart**. With automatic updates enabled, **Quit Graft** also installs a verified pending update without reopening the app. Hiding the window leaves Graft running.

Graft verifies an ECDSA P-256 signature on the Windows manifest using a built-in public key. The signed data includes the product, version, ZIP size and SHA-256 digest. The updater rechecks the signature, version and downloaded archive before extracting with Windows tar.exe. It rejects older and duplicate versions. These checks apply to updates. The executables do not carry Authenticode signatures.

The updater replaces packaged files in place. Preferences stay under %LOCALAPPDATA%\Graft. If Windows locks a file, close any running Graft command-line tools and browser bridge processes and retry. If necessary, extract the latest Windows ZIP from [Graft releases](https://github.com/itsasheruwu/graft/releases/latest) into a new folder and register the browser bridge again.

## Preparing a release from source

Use PowerShell 7. Update the CMake project version and Windows application manifest, then run the Release build with -Test. Run .\package.ps1 -Sign from the original Windows signing profile. The non-exportable user key Graft.Windows.Release.1 must match the public key in src/UpdateKey.h. Keep access to that profile for subsequent releases. A replacement key alone cannot update already installed copies.

Run the package tests in tests/Test-UpdatePackage.ps1. Upload Graft-Windows-x64.zip and Graft-Windows-x64.zip.sha256 to the corresponding vMAJOR.MINOR.PATCH release of itsasheruwu/graft. Verify the uploaded ZIP before adding Graft-Windows-x64.update.json. Run GraftUpdater.exe --check against the latest public release.
