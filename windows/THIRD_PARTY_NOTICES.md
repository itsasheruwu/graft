# Third-party and upstream notices

## Graft

Product, settings catalog, visual identity, and the optional Spotify bridge resource are based on [Graft by Ash](https://github.com/itsasheruwu/graft). The reference checkout used during this port is `1c439dd3a67e602c5fa3620b8ed0524e62ce6749`. The handoff identifies upstream `main` as `5363afee20f71957658d6c5e0facf0a29c6236f3`, differing only in an audio test according to that handoff.

Copyright (c) 2026 Ash. The Graft MIT permission and warranty notice is preserved in [LICENSE](LICENSE). Keep that notice with copies or substantial portions of the covered Graft material.

`resources/graft-spotify-bridge.js` comes from the reference's `macos/Resources/graft-spotify-bridge.js`. It runs only as an optional Spicetify extension; the Windows service supplies the local bridge token and port during explicitly approved setup. Graft icons are reused from the upstream Graft assets.

The bundled [Graft Chrome 1.0.4 archive](https://github.com/itsasheruwu/graft/releases/download/v1.0.4/Graft-Chrome.zip) comes from the same upstream project. The build verifies its SHA-256 digest and adds a public manifest key for a consistent unpacked extension ID. Browser scripts and assets are unchanged.

The Windows application core is a new C++ / C++/WinRT / WinUI implementation. This port excludes FineTune audio code and assets, the Bendable lid-animation implementation, and CodexBar-derived reset/credential code. Those upstream implementations are not dependencies of the Windows build.

The reference Mac application is a different combined work: its `macos/FINETUNE-NOTICE.md` identifies GPLv3 FineTune-derived audio and preserves original MIT Graft portions in `macos/GRAFT-MIT-LICENSE`. Its complete license/notice set remains in the reference checkout for inspection. Do not treat the Mac application's combined licensing as a license to remove notices from code later copied into this port; reassess provenance and retain applicable notices if any excluded implementation is introduced.

## Microsoft development and runtime components

Graft uses the following packages pinned by `build.ps1`. Their original Microsoft license terms and third-party notices remain applicable; the Graft MIT license does not replace them.

| Package | Pinned version | Use |
| --- | --- | --- |
| Microsoft.WindowsAppSDK.WinUI | 1.8.260224000 | Native WinUI controls, metadata and development headers. |
| Microsoft.WindowsAppSDK.Foundation | 1.8.260222000 | Runtime bootstrap API; the build copies `Microsoft.WindowsAppRuntime.Bootstrap.dll` beside the executable. |
| Microsoft.WindowsAppSDK.InteractiveExperiences | 1.8.260125001 | Windows App SDK metadata/development dependency. |
| Microsoft.WindowsAppSDK.Runtime | 1.8.260317003 | Runtime version/development dependency; the framework runtime is installed separately. |
| Microsoft.Web.WebView2 | 1.0.3179.45 | Transitive metadata required to generate WinUI C++/WinRT projections; Graft does not render its interface in WebView2. |

The restored Windows App SDK packages include `license.txt`; WinUI and Runtime also include `NOTICE.txt`. The WebView2 package includes `LICENSE.txt` and `NOTICE.txt`. The exact files are available in each restored package directory, normally `%USERPROFILE%\.nuget\packages\<package-id>\<version>\`, or this workspace's `.packages` fallback. Preserve the applicable package license/notice files when preparing a binary distribution containing their components.

Windows SDK/MSVC headers, libraries, C++/WinRT projection tools and the C/C++ runtime are supplied by the installed Microsoft development tools under their accompanying terms. The app uses Windows system APIs. It does not bundle or install Chrome, Edge, Spotify, Spicetify, or Roblox.

## Optional external integration

The Spotify integration requires a separately installed Spotify desktop client and Spicetify. Their own terms apply. Friend-activity support depends on the installed client's interfaces and can be unavailable after client changes. Graft's bridge is not endorsed by Spotify or Spicetify.

No FineTune, Bendable, CodexBar, AutoEQ catalog, Geist font files, or native audio processing library is included in the Windows build as currently scoped.

## Agent icons

Codex and Claude Code icons from [Lobe Icons](https://github.com/lobehub/lobe-icons), @lobehub/icons-static-png 2.13.0. Product names and marks belong to their respective owners.

MIT License

Copyright (c) 2023 LobeHub

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
