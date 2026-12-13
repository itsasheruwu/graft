const watchPage = document.querySelector("#watch-page");
const popup = document.querySelector("#graft-ui-preview");
const flyout = document.querySelector("#popup-flyout");
const pin = document.querySelector("#graft-pin");
const sound = document.querySelector("#watch-video");
let audioContext;
let amplifier;
let soundGain = 1;
const detail = document.querySelector("#graft-detail-preview");
const watchTab = document.querySelector("#watch-tab");
const detailTab = document.querySelector("#detail-tab");
const detailTabGroup = document.querySelector("#detail-tab-group");
const address = document.querySelector("#tab-address");
const hideElement = document.querySelector("#hide-demo-element");
const status = document.querySelector("#demo-status");
const demoDomain = "www.youtube.com";
let demoState = { sync: {}, local: {}, session: {} };
const media = matchMedia("(prefers-color-scheme: dark)");

function post(frame, message) {
  frame.contentWindow?.postMessage(message, location.origin);
}
function blocked(key) {
  const domains = demoState.sync[key];
  return (
    Array.isArray(domains) &&
    domains.some(
      (domain) => demoDomain === domain || demoDomain.endsWith("." + domain),
    )
  );
}
function renderScene() {
  const settings = demoState.sync;
  const syncDark =
    settings.themeSyncerEnabled !== false &&
    settings.themeSyncerYoutubeEnabled !== false &&
    media.matches &&
    !blocked("themeSyncerBlockedDomains");
  const forceDark =
    settings.forceDarkModeEnabled && !blocked("forceDarkModeBlockedDomains");
  watchPage.classList.toggle("is-dark", Boolean(syncDark || forceDark));
  const hidden =
    demoState.local.elementSelectorRemovedElementsByDomain?.[demoDomain]
      ?.length > 0;
  watchPage.classList.toggle("is-focused", Boolean(hidden));
  watchPage.classList.toggle(
    "selector-active",
    Boolean(settings.elementSelectorEnabled),
  );
  hideElement.hidden = !settings.elementSelectorEnabled || hidden;
  const gain =
    settings.soundBoosterEnabled && !blocked("soundBoosterBlockedDomains")
      ? Number(settings.soundBoosterGain ?? 1.5)
      : 1;
  soundGain = gain;
  if (amplifier) amplifier.gain.setTargetAtTime(gain, audioContext.currentTime, 0.025);
  document.querySelector("#watch-mute").setAttribute("aria-description", `Sound gain: ${Math.round(gain * 100)}%`);
}
function applyPatch(area, patch, source) {
  for (const [key, value] of Object.entries(patch)) {
    if (value === undefined) delete demoState[area][key];
    else demoState[area][key] = value;
  }
  for (const frame of [popup, detail]) {
    if (frame.contentWindow !== source)
      post(frame, { type: "graft-preview:patch", area, patch });
  }
  renderScene();
}
window.addEventListener("message", (event) => {
  if (
    event.origin !== location.origin ||
    ![popup.contentWindow, detail.contentWindow].includes(event.source)
  )
    return;
  const message = event.data;
  if (message?.type === "graft-preview:ready") {
    event.source.postMessage(
      { type: "graft-preview:init", state: demoState },
      location.origin,
    );
  } else if (
    message?.type === "graft-preview:change" &&
    ["sync", "local", "session"].includes(message.area) &&
    message.patch &&
    typeof message.patch === "object"
  ) {
    applyPatch(message.area, message.patch, event.source);
    status.textContent = "";
  } else if (message?.type === "graft-preview:navigate") {
    const view = message.view === "edited-list" ? "edited-list" : "options";
    detail.title = detailTab.textContent = view === "edited-list" ? "Graft edited list" : "Graft settings";
    detail.src = `preview/index.html?view=${view}`;
    detailTabGroup.hidden = false;
    selectDetail(true);
    detailTab.focus({ preventScroll: true });
  } else if (message?.type === "graft-preview:notice") {
    status.textContent = String(
      message.message || "This action requires the installed extension.",
    );
  }
});
function setPopupOpen(open, focusPin = false) {
  flyout.hidden = !open;
  pin.setAttribute("aria-expanded", String(open));
  pin.setAttribute("aria-label", open ? "Close Graft toolbar popup" : "Open Graft toolbar popup");
  if (open) popup.focus();
  else if (focusPin) pin.focus({ preventScroll: true });
}

pin.addEventListener("click", (event) => {
  flyout.toggleAttribute("data-pointer-open", flyout.hidden && event.detail > 0);
  setPopupOpen(flyout.hidden, true);
});
document.addEventListener("pointerdown", (event) => {
  if (!flyout.hidden && !flyout.contains(event.target) && !pin.contains(event.target)) {
    setPopupOpen(false);
  }
});
function dismissOnEscape(event) {
  if (event.key === "Escape" && !event.defaultPrevented && !flyout.hidden) {
    setPopupOpen(false, true);
  }
}
document.addEventListener("keydown", dismissOnEscape);

let popupObserver;
function connectPopup() {
  const doc = popup.contentDocument;
  const root = doc?.getElementById("root");
  if (!root) return;
  doc.addEventListener("keydown", dismissOnEscape);
  popupObserver?.disconnect();
  popupObserver = new ResizeObserver(() => {
    const height = root.offsetHeight;
    if (height > 0) flyout.style.setProperty("--popup-content-height", height + "px");
  });
  popupObserver.observe(root);
}
popup.addEventListener("load", connectPopup);
connectPopup();

media.addEventListener("change", renderScene);
renderScene();
hideElement.addEventListener("click", () => {
  applyPatch("local", {
    elementSelectorRemovedElementsByDomain: {
      [demoDomain]: [
        {
          primarySelector: "#clutter",
          selectorPath: "#clutter",
          tagName: "aside",
          id: "clutter",
          classes: ["watch-promotion"],
          textSnippet: "Pocket Field Press",
          removedAt: new Date().toISOString(),
          sourceUrl: "https://www.youtube.com/watch?v=YE7VzlLtp-4",
        },
      ],
    },
  });
  status.textContent =
    "Sponsor hidden. Restore it from the edited list.";
});
document.querySelector("#reset-demo").addEventListener("click", () => {
  demoState = { sync: {}, local: {}, session: {} };
  setPopupOpen(false);
  watchPage.dispatchEvent(new Event("watch-reset"));
  closeDetail();
  popup.src = "preview/index.html";
  renderScene();
  status.textContent =
    "Playground reset.";
});
function selectDetail(active) {
  setPopupOpen(false);
  detail.hidden = !active;
  watchPage.hidden = active;
  pin.disabled = active;
  watchTab.setAttribute("aria-pressed", String(!active));
  detailTab.setAttribute("aria-pressed", String(active));
  address.textContent = active ? detail.title : demoDomain;
  if (!active) {
    const path = document.createElement("span");
    path.className = "location-path";
    path.textContent = "/watch?v=YE7VzlLtp-4";
    address.append(path);
  }
}
function closeDetail() {
  selectDetail(false);
  detailTabGroup.hidden = true;
  detail.removeAttribute("src");
}
watchTab.addEventListener("click", () => selectDetail(false));
detailTab.addEventListener("click", () => selectDetail(true));
document.querySelector("#close-detail").addEventListener("click", () => {
  closeDetail();
  watchTab.focus({ preventScroll: true });
});

// Connect once so Sound Booster changes the actual video soundtrack.
sound.addEventListener("play", async () => {
  try {
    if (!audioContext) {
      audioContext = new AudioContext();
      amplifier = audioContext.createGain();
      amplifier.gain.value = soundGain;
      audioContext.createMediaElementSource(sound).connect(amplifier);
      amplifier.connect(audioContext.destination);
    }
    await audioContext.resume();
  } catch {
    status.textContent = "Audio amplification is unavailable in this browser.";
  }
});

document.querySelector("#copy-code").addEventListener("click", async () => {
  const text = document.querySelector("#install-code").textContent;
  const status = document.querySelector("#copy-status");
  try {
    await navigator.clipboard.writeText(text);
    status.textContent = "Commands copied.";
    document.querySelector("#copy-code").textContent = "Copied ✓";
  } catch {
    const selection = window.getSelection();
    const range = document.createRange();
    range.selectNodeContents(document.querySelector("#install-code"));
    selection.removeAllRanges();
    selection.addRange(range);
    status.textContent =
      "Commands selected. Press Command+C or Ctrl+C to copy.";
  }
});

const gardenSwitch = document.querySelector(".garden-switch");
const gardenScene = document.querySelector(".garden-scene");

gardenSwitch.addEventListener("click", () => {
  const night = gardenSwitch.getAttribute("aria-pressed") !== "true";
  document.body.classList.toggle("night", night);
  gardenSwitch.setAttribute("aria-pressed", String(night));
  gardenScene.src = night ? "assets/moonlight.webp" : "assets/meadow.webp";
});

const navToggle = document.querySelector(".nav-toggle");
const siteNav = document.querySelector("#site-nav");

function setMenuOpen(open) {
  navToggle.setAttribute("aria-expanded", String(open));
  siteNav.classList.toggle("is-open", open);
}

navToggle.addEventListener("click", () => {
  const open = !siteNav.classList.contains("is-open");
  setMenuOpen(open);
  if (open) siteNav.querySelector("a").focus();
});
document.addEventListener("click", (event) => {
  if (!navToggle.contains(event.target)) setMenuOpen(false);
});
document.addEventListener("keydown", (event) => {
  if (event.key === "Escape" && siteNav.classList.contains("is-open")) {
    setMenuOpen(false);
    navToggle.focus();
  }
});
document.querySelector(".header").addEventListener("focusout", (event) => {
  if (event.relatedTarget && !event.currentTarget.contains(event.relatedTarget)) setMenuOpen(false);
});

function openLinkedTweak() {
  const target = document.getElementById(location.hash.slice(1));
  if (target instanceof HTMLDetailsElement) target.open = true;
}
window.addEventListener("hashchange", openLinkedTweak);
document.querySelectorAll(".sample-card").forEach((card) => {
  card.addEventListener("click", () => {
    document.getElementById(card.hash.slice(1)).open = true;
  });
});
openLinkedTweak();
