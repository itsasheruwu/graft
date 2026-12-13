# Graft website

The standalone static marketing site published at https://itsasheruwu.github.io/graft/.

Preview from the repository root:

```sh
npm run preview -- --outDir website --host 127.0.0.1 --port 4178 --strictPort
```

Open http://127.0.0.1:4178/#demo. This server supports the byte ranges needed for video seeking. No extension installation is needed to view the site. The marketing page is plain HTML/CSS/JS; its authentic UI snapshot is built separately. The playground recreates the signed-out YouTube watch page for Big Buck Bunny; the embedded popup runs the real Graft UI with isolated demo data. The toolbar button opens the real popup over the watch page. The player uses the complete locally hosted film with playback, seeking, speed, and real Sound Booster gain. Search, sign-in, and recommendations open YouTube in a separate tab. Likes, subscriptions, and saves in the preview are temporary. Changes stay in the playground.

`pages.yml` publishes only this directory when website changes reach `main`. Extension builds remain independent. Use relative asset URLs to support the `/graft/` project path. Keep the toolkit and installation copy aligned with what is actually available in the public repository; the GitHub release ships Chrome and Apple Silicon Mac ZIPs.

The Geist font is self-hosted; its license is in `assets/FONT-LICENSE.txt`. The Graft mark and social image reuse the repository's brand assets. The hero uses locally hosted, AI-generated day and night illustrations in WebP format. The feature icons are local PNGs. The watch page also self-hosts Roboto (license in `assets/watch/Roboto-LICENSE.txt`). The site makes no third-party font, analytics, or API requests.

Before publishing, check desktop and mobile layouts, keyboard operation, the actual popup controls, reset, expandable toolkit/FAQ rows, copy commands (including clipboard-denied fallback), internal anchors, local assets, and reduced-motion behavior.

## Authentic UI preview

The preview now runs the actual popup, options, and edited-list entry points from `src/`, inside an iframe that isolates the extension CSS from the marketing page. It uses the real `GraftBrand`, Radix accordions, switches, nested settings, status badges, and the 300px popup shell. There is no separately maintained copy of that UI.

Rebuild the checked-in preview snapshot from the current working tree:

```sh
node tools/build-site-preview.mjs
npx tsc -p tools/site-preview/tsconfig.json
```

The generated `website/preview/` files are committed so GitHub Pages can still deploy only static assets. `source-snapshot.json` records hashes of the source used, including any local UI changes not yet published as extension source. Rebuild and commit the snapshot when the real UI changes. The adapter has a separate TypeScript check. Check the application with `npx tsc --noEmit -p tsconfig.app.json`; the root solution config does not typecheck application files on its own.

`tools/site-preview/preview-adapter.ts` substitutes in-memory browser APIs. No real Chrome storage, accounts, notifications, or native host are accessed. The iframe's CSP blocks network APIs. Theme, gain, domain blocklists, persisted hiding, and the real edited-list removal UI are connected to the watch page. Options and popup share the same ephemeral state. Refresh or Reset discards it. Integration-only actions explain that the installed extension is needed.

The player shows [Big Buck Bunny](https://peach.blender.org/), © Blender Foundation, under [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/). The local MP4 is transcoded from the [W3C-hosted film](https://media.w3.org/2010/05/bunny/movie.mp4). The YouTube wordmark, channel avatar, poster, and linked recommendation thumbnails identify the videos and channel depicted in the preview.
