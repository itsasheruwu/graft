# Graft for Windows feature comparison

Compared against [Graft 1.0.3, commit 6a38773e](https://github.com/itsasheruwu/graft/tree/6a38773e00d867f1f383347e916bc91873d57039). The native Swift catalog defines ten browser tweaks. The earlier AI Rewriter was retired upstream. Music Scene moved to Bliss Studio.

| Area | Windows behavior |
| --- | --- |
| Window and tray | Native WinUI navigation, system/light/dark appearance, search, connection indicator, topmost mode and startup registration. Close hides the window by default. The tray offers Open, Quit, Activity, Caffeinate, automatic resets, usage meters and browser toggles. |
| Web Extension | Force Dark Mode, Theme Syncer, Asset Finder, Sound Booster, Element Selector, Scroll to Top, Roblox Player Watcher, Wikipedia Enhancements, X Quiet Feed and YouTube Auto Translation. Browser edits refresh the current page. Settings remain local and queued with revision and acknowledgement tokens. |
| Caffeinate | Windows power requests, 30 minutes, 1/2/4 hours, custom 1–240 minutes, until stopped or until an app quits. Optional display request, live countdown, Add 30 min, and start/extend/status/end through --caffeinate or --stay-awake. Explicit sleep and lid policy remain Windows-controlled. |
| Updates | [Signed Windows updates](UPDATES.md) via GitHub. Check on demand, install and restart, or update on quit. |
| Explorer | Show hidden files and hide desktop icons with confirmation. |
| Discord Rich Presence | Optional Windows integration for Codex and Claude Code. A single Discord application can show either agent’s name and icon. The preview supports local samples and live session detection. |
| AI usage | Click-through meters on visible ChatGPT/Codex, Claude and Cursor taskbar buttons with reset countdowns on hover. Codex uses its local App Server. Claude and Cursor require a configured codexbar.exe on PATH. Open or pin each app. Windows must expose the button through UI Automation. |
| Codex resets | Manual redemption with confirmation and a separately approved per-account automatic mode for the last five minutes of an eligible credit. See [reset safeguards](CODEX_RESETS.md). |
| Watchers | Roblox public presence, exact experience when available, spam suppression, browser fallback and local logs. Spotify requires an existing desktop installation and Spicetify. Opt-in bridge repair and optional daily Spicetify upgrade checks while Spotify runs. Changes apply without restarting Spotify. |
| History and activity | Player and friend filters, search, summary counts, session end times and confirmed history clearing. Local activity keeps 200 entries, coalesces repeated events, and provides search, problem filtering and retries. |

## Platform differences and setup

- Native audio mixing, processing, routing, profiles and audio automation are intentionally excluded. The extension still provides Sound Booster.
- DMG installation, the macOS transparency indicator, Apple Silicon Insomnia power overrides and Apple notification entitlements are platform specific. Windows controls notification priority. Five lid effects animate Graft's window with a preview and optional Windows sensor triggers. They do not deform the desktop.
- The Windows ZIP includes Graft for Chrome and Edge. Extract it to a permanent folder. Select **Connection → Set up bridge** and confirm, then turn on Developer mode in your browser’s extension manager. Select **Load unpacked** and choose the **Extension** folder beside Graft.exe. Reload any existing tabs. **Extension connected** means the browser has sent settings to the Windows host. Changes made offline wait for the next connection.
- Keep the unpacked folder in place. After updating Graft, reload its extension in the browser. If you move the folder, repair the bridge and load the extension from its new location. **Manual setup** accepts a separate build’s 32-character ID and replaces the previous registration.

## Verification boundary

Release CTest covers state, native messaging, services, history, lid logic, Codex fake transports, taskbar matching, update validation and Spotify bridge JavaScript. The 1.0.3 browser build passed 54 tests in ten files. The running Caffeinate service rejected an invalid duration and duplicate start, extended an active timer and stopped via the alias.

These checks do not verify sleep/wake behavior, physical lid sensing, live credit consumption, CodexBar accounts, Spicetify updates, browser connection, real watcher events, sign-in startup or Explorer mutations.

## Discord Rich Presence on Windows

1. In **Windows Tweaks → Discord Rich Presence**, choose **Codex** or **Claude Code** to preview an example. **Next activity** cycles through tasks. **Live** reads recent session activity locally. Samples never go to Discord.
2. The built-in public Application ID works for both agents. Advanced Discord settings let you override it with a public Application ID from the [Discord Developer Portal](https://discord.com/developers/applications). Clear the field and save to restore the default. Changing IDs disables sharing until you turn it back on.
3. Open Discord desktop and allow activity sharing. Turn on **Share AI agent activity**. If both are active, the most recent agent wins by default. Choose a preferred agent to give it priority.
4. The local connection sends an activity name and an external image URL for the selected agent, as in [CustomRP](https://docs.customrp.xyz/setting-up). The public images come from a pinned Lobe Icons release on jsDelivr. Discord controls how the activity appears on different surfaces.

Release builds can supply a shared public ID via the CMake cache variable GRAFT_DISCORD_APPLICATION_ID. Use an application you control.

While sharing or using Live, the Windows app checks recent local Codex and Claude Code session logs about every three seconds. It reads up to the last 256 KiB of each recent log, including any text in that block, to identify event types. It sends the agent name, icon URL, a fixed activity label and optionally elapsed time through [Discord's local RPC interface](https://docs.discord.com/developers/topics/rpc). Session content, paths and tool arguments are never sent. The timer starts when work is detected. A completion event or 90 seconds without a log update clears the activity. Disabled logging, very large events, or long silent tasks can leave activity undetected.
