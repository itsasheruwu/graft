(() => {
  const page = document.querySelector("#watch-page");
  const get = (id) => document.getElementById(id);
  const video = get("watch-video");
  const player = get("watch-player");
  const seek = get("watch-seek");
  const clock = get("watch-clock");
  const status = get("demo-status");
  const initialDuration = Number(seek.max);
  const search = page.querySelector(".watch-search");
  const searchField = search.elements.search_query;
  function collapseSearch() {
    page.classList.remove("searching");
    search.querySelector("button[type=submit], button:not([type])").focus();
  }
  search.querySelector("button:not([type])").addEventListener("click", (event) => {
    if (getComputedStyle(searchField).display === "none") {
      event.preventDefault();
      page.classList.add("searching");
      searchField.focus();
    }
  });
  get("watch-search-back").addEventListener("click", collapseSearch);
  search.addEventListener("keydown", (event) => {
    if (event.key === "Escape" && page.classList.contains("searching")) collapseSearch();
  });
  const label = (button, text) => {
    button.setAttribute("aria-label", text);
    button.title = text;
  };
  const pressed = (button) => button.getAttribute("aria-pressed") === "true";
  const setPressed = (button, value) => button.setAttribute("aria-pressed", String(value));

  function formatTime(value) {
    const seconds = Math.max(0, Math.floor(value));
    return Math.floor(seconds / 60) + ":" + String(seconds % 60).padStart(2, "0");
  }
  function updateTime() {
    const duration = Number.isFinite(video.duration) && video.duration > 0 ? video.duration : initialDuration;
    const current = video.currentTime;
    seek.max = duration;
    seek.value = current;
    seek.style.setProperty("--played", (100 * current / duration) + "%");
    clock.textContent = formatTime(current) + " / " + formatTime(duration);
    seek.setAttribute("aria-valuetext", formatTime(current) + " of " + formatTime(duration));
  }
  function updateTransport() {
    const playing = !video.paused && !video.ended;
    get("watch-center-play").hidden = playing;
    const play = get("watch-play");
    play.querySelector("use").setAttribute("href", playing ? "#wi-pause" : "#wi-play");
    label(play, playing ? "Pause" : "Play");
    const mute = get("watch-mute");
    mute.querySelector("use").setAttribute("href", video.muted ? "#wi-mute" : "#wi-volume");
    label(mute, video.muted ? "Unmute" : "Mute");
  }
  async function togglePlayback() {
    if (!video.paused) {
      video.pause();
      return;
    }
    try {
      await video.play();
    } catch (error) {
      if (error.name !== "AbortError") status.textContent = "The video could not play. Press Play to retry.";
    }
  }
  for (const element of [video, get("watch-play"), get("watch-center-play")]) {
    element.addEventListener("click", togglePlayback);
  }
  for (const event of ["play", "pause", "ended", "volumechange"]) video.addEventListener(event, updateTransport);
  for (const event of ["loadedmetadata", "timeupdate", "seeked"]) video.addEventListener(event, updateTime);
  let pendingSeek = null;
  seek.addEventListener("input", () => {
    if (video.readyState >= 1) video.currentTime = Number(seek.value);
    else {
      const firstSeek = pendingSeek === null;
      pendingSeek = Number(seek.value);
      if (firstSeek) video.load();
    }
  });
  video.addEventListener("loadedmetadata", () => {
    if (pendingSeek !== null) {
      video.currentTime = pendingSeek;
      pendingSeek = null;
    }
  });
  get("watch-mute").addEventListener("click", () => { video.muted = !video.muted; });
  let idleTimer;
  function showControls() {
    clearTimeout(idleTimer);
    player.classList.remove("controls-idle");
    if (!video.paused) idleTimer = setTimeout(() => player.classList.add("controls-idle"), 2500);
  }
  for (const event of ["pointermove", "pointerdown", "focusin"]) player.addEventListener(event, showControls);
  for (const event of ["play", "pause", "ended"]) video.addEventListener(event, showControls);
  player.addEventListener("keydown", (event) => {
    if (event.target !== player || event.altKey || event.ctrlKey || event.metaKey) return;
    switch (event.key.toLowerCase()) {
      case " ": case "k": togglePlayback(); break;
      case "m": video.muted = !video.muted; break;
      case "f": get("watch-fullscreen").click(); break;
      case "arrowright": case "arrowleft":
        if (Number.isFinite(video.duration)) video.currentTime = Math.max(0, Math.min(video.duration, video.currentTime + (event.key === "ArrowRight" ? 5 : -5)));
        break;
      default: return;
    }
    event.preventDefault();
    showControls();
  });
  const speed = get("watch-speed");
  speed.addEventListener("change", () => { video.playbackRate = Number(speed.value); });

  const theater = get("watch-theater");
  theater.addEventListener("click", () => setPressed(theater, page.classList.toggle("theater")));
  const full = get("watch-fullscreen");
  if (!player.requestFullscreen && !video.webkitEnterFullscreen) full.hidden = true;
  full.addEventListener("click", async () => {
    try {
      if (document.fullscreenElement) await document.exitFullscreen();
      else if (player.requestFullscreen) await player.requestFullscreen();
      else video.webkitEnterFullscreen();
    } catch { status.textContent = "Full screen is unavailable. Use Theater mode for a larger player."; }
  });
  document.addEventListener("fullscreenchange", () => label(full, document.fullscreenElement ? "Exit full screen" : "Full screen"));

  const menus = [...page.querySelectorAll("button[aria-controls]")];
  function closeMenus() {
    for (const trigger of menus) {
      get(trigger.getAttribute("aria-controls")).hidden = true;
      trigger.setAttribute("aria-expanded", "false");
    }
  }
  for (const trigger of menus) {
    const panel = get(trigger.getAttribute("aria-controls"));
    trigger.addEventListener("click", () => {
      const opening = panel.hidden;
      closeMenus();
      panel.hidden = !opening;
      trigger.setAttribute("aria-expanded", String(opening));
      if (opening) panel.querySelector("a, input, select, button")?.focus({preventScroll: true});
    });
  }
  document.addEventListener("pointerdown", (event) => {
    if (!menus.some(trigger => trigger.contains(event.target) || get(trigger.getAttribute("aria-controls")).contains(event.target))) closeMenus();
  });
  page.addEventListener("keydown", (event) => {
    const trigger = menus.find(button => button.getAttribute("aria-expanded") === "true");
    if (event.key === "Escape" && trigger) {
      closeMenus();
      trigger.focus();
      event.preventDefault();
    }
  });
  const like = get("watch-like");
  const dislike = get("watch-dislike");
  for (const button of [like, dislike]) {
    button.addEventListener("click", () => {
      setPressed(button, !pressed(button));
      setPressed(button === like ? dislike : like, false);
    });
  }
  const subscribe = get("watch-subscribe");
  subscribe.addEventListener("click", () => {
    setPressed(subscribe, !pressed(subscribe));
    subscribe.textContent = pressed(subscribe) ? "Subscribed" : "Subscribe";
  });
  const save = get("watch-save");
  save.addEventListener("click", () => {
    setPressed(save, !pressed(save));
    label(save, pressed(save) ? "Remove from Watch later" : "Save to Watch later");
  });
  get("watch-copy").addEventListener("click", async () => {
    const field = get("watch-share-url");
    try {
      await navigator.clipboard.writeText(field.value);
      status.textContent = "Video link copied.";
      closeMenus();
      get("watch-share").focus();
    } catch {
      field.focus();
      field.select();
      status.textContent = "Video link selected. Press Command+C or Ctrl+C to copy.";
    }
  });
  const description = get("watch-description-toggle");
  function expandDescription(expanded) {
    description.setAttribute("aria-expanded", String(expanded));
    description.textContent = expanded ? "less" : "more";
    get("watch-credits").hidden = !expanded;
  }
  description.addEventListener("click", () => expandDescription(get("watch-credits").hidden));
  page.addEventListener("watch-reset", () => {
    pendingSeek = null;
    video.pause();
    video.load();
    video.muted = false;
    video.playbackRate = 1;
    speed.value = "1";
    for (const button of [like, dislike, subscribe, save, theater]) setPressed(button, false);
    subscribe.textContent = "Subscribe";
    label(save, "Save to Watch later");
    page.classList.remove("theater", "searching");
    search.reset();
    showControls();
    expandDescription(false);
    closeMenus();
    updateTransport();
    updateTime();
  });
})();
