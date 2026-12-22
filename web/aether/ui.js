/* Aether Drift — browser shell, HUD, transport and interaction.
 * All rendering and simulation live in C++ compiled to WebAssembly; this file
 * only bootstraps the module, sizes the canvas and drives the interface. */

(() => {
  'use strict';

  // Must mirror the act boundaries in src/world.hpp.
  const ACTS = [
    {
      start: 0, end: 7, roman: 'I', short: 'Drift', title: 'Drift',
      place: 'Aurelia Halo', sector: 'Aurelia Halo',
      subtitle: 'An ocean of ice, a sleeping colossus, and the first breath of speed.'
    },
    {
      start: 7, end: 22, roman: 'II', short: 'Rings', title: 'Ring Runner',
      place: 'Ring Current', sector: 'Ring Current',
      subtitle: 'Skim the shattered aurora of a world that never sleeps.'
    },
    {
      start: 22, end: 28, roman: 'III', short: 'Gate', title: 'The Aegis',
      place: 'Stargate Aegis-7', sector: 'Aegis Gate',
      subtitle: 'It was here before us. It opens anyway.'
    },
    {
      start: 28, end: 36, roman: 'IV', short: 'Warp', title: 'Hyperspace',
      place: 'Transit Conduit', sector: 'Warp Conduit',
      subtitle: 'Let the stars stretch into rain.'
    },
    {
      start: 36, end: 62, roman: 'V', short: 'Nyx', title: 'Nyx-9',
      place: 'Nerid Sea', sector: 'Nyx-9 · Nerid Sea',
      subtitle: 'A bioluminescent sea, twin suns, and a speedboat duel at full throttle.'
    },
    {
      start: 62, end: 72, roman: 'VI', short: 'Return', title: 'The Return',
      place: 'Return Current', sector: 'Return Current',
      subtitle: 'The loop closes, and the stars remember you.'
    },
  ];

  const SPEEDS = [0.5, 1.0, 1.5, 2.0];
  const $ = (id) => document.getElementById(id);

  const canvas = $('gpu');
  const body = document.body;
  const loader = $('loader');
  const loaderStatus = $('loaderStatus');
  const errorScreen = $('errorScreen');
  const errorMessage = $('errorMessage');
  const actCard = $('actCard');
  const actNumeral = $('actNumeral');
  const actPlace = $('actPlace');
  const actTitle = $('actTitle');
  const actSubtitle = $('actSubtitle');
  const progressEl = $('progress');
  const progressFill = $('progressFill');
  const markersEl = $('actMarkers');
  const playBtn = $('playBtn');
  const speedBtn = $('speedBtn');
  const restartBtn = $('restartBtn');
  const soundBtn = $('soundBtn');
  const fullscreenBtn = $('fullscreenBtn');
  const retryBtn = $('retryBtn');
  const timeNow = $('timeNow');
  const timeTotal = $('timeTotal');
  const statusText = $('statusText');
  const hint = $('hint');
  const toastEl = $('toast');
  const telVelocity = $('telVelocity');
  const telAltitude = $('telAltitude');
  const telSector = $('telSector');
  const telFps = $('telFps');

  const PAUSE_ICON = '<svg viewBox="0 0 16 16" aria-hidden="true"><rect x="3" y="2" width="3.2" height="12" rx="1" fill="currentColor"/><rect x="9.8" y="2" width="3.2" height="12" rx="1" fill="currentColor"/></svg>';
  const PLAY_ICON = '<svg viewBox="0 0 16 16" aria-hidden="true"><path d="M4 2.4v11.2a.6.6 0 0 0 .93.5l8.4-5.6a.6.6 0 0 0 0-1L4.93 1.9A.6.6 0 0 0 4 2.4Z" fill="currentColor"/></svg>';

  const LOADING_PHRASES = [
    'Awakening the stars',
    'Consulting the WebGPU adapter',
    'Compiling stellar shaders',
    'Shaping an ocean of ice',
    'Threading the stargate',
    'Seeding the bioluminescent sea',
  ];

  let mod = null;
  let cppReady = false;
  let booted = false;
  let failed = false;
  let loopLength = 72;
  let speedIdx = 1;
  let speedValue = 1.0;
  let lastActSeen = -1;
  let lastPausedSeen = null;
  let cardTimer = 0;
  let hintTimer = 0;
  let toastTimer = 0;
  let idleTimer = 0;
  let loaderTimer = 0;
  let resizeQueued = false;
  let lastHudUpdate = 0;
  let hoveringInteractive = false;
  let markers = [];
  let drag = { active: false, id: -1, x: 0, y: 0 };
  let audio = null;

  // -------------------------------------------------------------------------
  // Canvas sizing
  // -------------------------------------------------------------------------

  function targetSize() {
    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    let w = Math.max(2, Math.round((window.innerWidth || 1280) * dpr));
    let h = Math.max(2, Math.round((window.innerHeight || 720) * dpr));
    // Keep the 4x MSAA HDR pipeline comfortable on very dense displays.
    // Retina-class screens render around 2.4 MP and are upscaled by the browser;
    // standard desktop displays stay at their native resolution.
    const capW = 2560, capH = 1600, capPixels = 2400000;
    const s = Math.min(1, capW / w, capH / h, Math.sqrt(capPixels / (w * h)));
    w = Math.max(2, Math.round(w * s));
    h = Math.max(2, Math.round(h * s));
    return { w, h };
  }

  function doResize() {
    const { w, h } = targetSize();
    if (canvas.width !== w || canvas.height !== h) {
      canvas.width = w;
      canvas.height = h;
    }
    if (mod && mod._aether_resize) mod._aether_resize(w, h);
  }

  function scheduleResize() {
    if (resizeQueued) return;
    resizeQueued = true;
    requestAnimationFrame(() => {
      resizeQueued = false;
      doResize();
    });
  }

  window.addEventListener('resize', scheduleResize);
  window.addEventListener('orientationchange', scheduleResize);
  document.addEventListener('fullscreenchange', scheduleResize);
  if (window.visualViewport) window.visualViewport.addEventListener('resize', scheduleResize);

  // -------------------------------------------------------------------------
  // Small utility functions
  // -------------------------------------------------------------------------

  function formatTime(seconds) {
    const s = Math.max(0, Math.floor(seconds + 0.0001));
    return String(Math.floor(s / 60)).padStart(2, '0') + ':' + String(s % 60).padStart(2, '0');
  }

  function clamp(v, lo, hi) { return Math.max(lo, Math.min(hi, v)); }

  function setProgressVisual(p) {
    if (progressFill) progressFill.style.width = (p * 100).toFixed(2) + '%';
    if (progressEl) progressEl.setAttribute('aria-valuenow', String(Math.round(p * 100)));
  }

  function toast(message) {
    if (!toastEl) return;
    toastEl.textContent = message;
    toastEl.classList.add('show');
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => toastEl.classList.remove('show'), 2100);
  }

  function actForTime(t) {
    for (let i = ACTS.length - 1; i >= 0; i--) {
      if (t >= ACTS[i].start) return i;
    }
    return 0;
  }

  function syncAct(t) {
    const act = actForTime(t);
    if (act !== lastActSeen) showActCard(act);
  }

  function showActCard(index) {
    const a = ACTS[index];
    if (!a) return;
    lastActSeen = index;
    actNumeral.textContent = 'Act ' + a.roman;
    actPlace.textContent = a.place;
    actTitle.textContent = a.title;
    actSubtitle.textContent = a.subtitle;
    actCard.classList.remove('show');
    void actCard.offsetWidth;
    actCard.classList.add('show');
    clearTimeout(cardTimer);
    cardTimer = setTimeout(() => actCard.classList.remove('show'), 5200);
    markers.forEach((m, i) => m.classList.toggle('active', i === index));
  }

  // -------------------------------------------------------------------------
  // Loader / error states
  // -------------------------------------------------------------------------

  function startLoaderPhrases() {
    clearInterval(loaderTimer);
    let i = 0;
    loaderStatus.textContent = LOADING_PHRASES[0];
    loaderTimer = setInterval(() => {
      i = (i + 1) % LOADING_PHRASES.length;
      loaderStatus.textContent = LOADING_PHRASES[i];
    }, 1450);
  }

  function stopLoaderPhrases() {
    clearInterval(loaderTimer);
    loaderTimer = 0;
  }

  function hideError() {
    errorScreen.classList.add('hidden');
    body.classList.remove('error');
  }

  function showError(message) {
    failed = true;
    stopLoaderPhrases();
    document.body.classList.remove('ready');
    document.body.classList.add('error');
    errorMessage.textContent = message || 'The flight computer encountered an unexpected problem.';
    errorScreen.classList.remove('hidden');
    loader.classList.add('done');
    canvas.style.visibility = 'hidden';
    clearTimeout(cardTimer);
    clearTimeout(hintTimer);
    clearTimeout(idleTimer);
  }

  function missingWebGPUMessage() {
    const localHint = (location.protocol === 'file:')
      ? ' This page was opened directly from disk, which usually disables WebGPU. Run ./serve.sh in the project folder and open http://localhost:8081 instead.'
      : ' Try a recent Chrome, Edge, Safari or Firefox with hardware acceleration enabled.';
    return 'This browser does not expose the WebGPU API.' + localHint;
  }

  // -------------------------------------------------------------------------
  // Activating the experience once both the module and GPU are ready
  // -------------------------------------------------------------------------

  function activate() {
    booted = true;
    failed = false;
    body.classList.remove('error');
    errorScreen.classList.add('hidden');
    canvas.style.visibility = '';
    loopLength = mod._aether_get_loop_length ? mod._aether_get_loop_length() : 72;
    if (!(loopLength > 1)) loopLength = 72;
    timeTotal.textContent = formatTime(loopLength);

    const params = new URLSearchParams(window.location.search);
    const tParam = parseFloat(params.get('t'));
    if (Number.isFinite(tParam)) {
      mod._aether_seek(clamp(tParam, 0, loopLength - 0.01));
    }
    const speedParam = parseFloat(params.get('speed'));
    if (Number.isFinite(speedParam)) {
      setSpeed(speedParam, true);
    } else {
      mod._aether_set_speed(speedValue);
    }
    const pausedParam = params.get('paused');
    if (pausedParam === '1' || pausedParam === 'true' || params.get('autoplay') === '0') {
      mod._aether_set_paused(1);
    }
    if (params.get('hud') === '0') {
      body.classList.add('ui-hidden');
    }

    doResize();
    mod._aether_resize(canvas.width, canvas.height);

    lastActSeen = -1;
    lastPausedSeen = null;
    syncHudState(true);
    syncAct(mod._aether_get_time());
    setPausedUi(!!mod._aether_is_paused());

    stopLoaderPhrases();
    loader.classList.add('done');
    loader.setAttribute('aria-hidden', 'true');
    body.classList.add('ready');
    hint.classList.remove('fade');
    clearTimeout(hintTimer);
    hintTimer = setTimeout(() => hint.classList.add('fade'), 13000);
    armIdleCursor();
  }

  function maybeActivate() {
    if (!booted && cppReady && mod) activate();
  }

  window.__aetherOnReady = () => {
    cppReady = true;
    maybeActivate();
  };

  window.__aetherOnError = (message) => {
    if (failed) return;
    showError(message || 'The WebGPU flight computer could not start.');
  };

  // -------------------------------------------------------------------------
  // C++ exports -> UI controls
  // -------------------------------------------------------------------------

  function setPausedUi(paused) {
    body.classList.toggle('paused', paused);
    playBtn.innerHTML = paused ? PLAY_ICON : PAUSE_ICON;
    playBtn.setAttribute('aria-label', paused ? 'Resume fly-through' : 'Pause fly-through');
    playBtn.title = paused ? 'Resume (Space)' : 'Pause (Space)';
    statusText.textContent = paused ? 'Paused' : 'Autopilot';
    if (paused) body.classList.remove('cursor-idle');
    else armIdleCursor();
  }

  function togglePause() {
    if (!mod) return;
    mod._aether_toggle_pause();
    setPausedUi(!!mod._aether_is_paused());
  }

  function restartFlight() {
    if (!mod) return;
    mod._aether_restart();
    lastActSeen = -1;
    syncHudState(true);
    syncAct(0);
    setPausedUi(false);
    toast('Loop restarted');
  }

  function speedLabel(v) {
    return (Math.round(v * 10) / 10).toFixed(1) + '×';
  }

  function setSpeed(value, fromQuery) {
    if (!mod) return;
    const v = clamp(value, 0.25, 4.0);
    speedValue = v;
    let nearest = 0;
    for (let i = 1; i < SPEEDS.length; i++) {
      if (Math.abs(SPEEDS[i] - v) < Math.abs(SPEEDS[nearest] - v)) nearest = i;
    }
    speedIdx = nearest;
    mod._aether_set_speed(v);
    speedBtn.textContent = speedLabel(v);
    if (!fromQuery) toast('Tempo ' + speedLabel(v));
  }

  function cycleSpeed() {
    if (!mod) return;
    speedIdx = (speedIdx + 1) % SPEEDS.length;
    setSpeed(SPEEDS[speedIdx]);
  }

  function seekSeconds(seconds) {
    if (!mod) return;
    let t = seconds % loopLength;
    if (t < 0) t += loopLength;
    t = clamp(t, 0, loopLength - 0.0001);
    mod._aether_seek(t);
    syncHudState(true);
    syncAct(t);
  }

  function toggleHud() {
    const hidden = body.classList.toggle('ui-hidden');
    if (hidden) toast('Interface hidden · press H to restore');
    else toast('Interface restored');
  }

  function toggleFullscreen() {
    if (!document.fullscreenEnabled) {
      toast('Fullscreen is not available');
      return;
    }
    if (!document.fullscreenElement) {
      document.documentElement.requestFullscreen().catch(() => toast('Fullscreen was blocked'));
    } else {
      document.exitFullscreen().catch(() => {});
    }
  }

  function toggleSound() {
    if (window.AetherAudio) {
      if (!audio) audio = window.AetherAudio({ getAct: () => (mod ? mod._aether_get_act() : 0) });
      audio.toggle().then((on) => {
        soundBtn.classList.toggle('active', on);
        soundBtn.setAttribute('aria-pressed', on ? 'true' : 'false');
        soundBtn.setAttribute('aria-label', on ? 'Mute ambient sound' : 'Enable ambient sound');
        toast(on ? 'Ambient sound on' : 'Ambient sound off');
      }).catch(() => toast('Audio could not start'));
    }
  }

  // -------------------------------------------------------------------------
  // Passive progress rail + act markers (labels only; the flight is continuous)
  // -------------------------------------------------------------------------

  function buildMarkers() {
    ACTS.forEach((a, i) => {
      const b = document.createElement('span');
      b.className = 'marker' + (i === 0 ? ' first' : '');
      b.style.left = ((a.start / loopLength) * 100).toFixed(4) + '%';
      b.title = a.title + ' · ' + a.place;
      const label = document.createElement('span');
      label.textContent = a.short;
      const tick = document.createElement('i');
      b.appendChild(label);
      b.appendChild(tick);
      markersEl.appendChild(b);
      markers.push(b);
    });
  }

  // -------------------------------------------------------------------------
  // HUD state
  // -------------------------------------------------------------------------

  function updateTelemetry(t, act, phase) {
    let velocity = 0;
    let altitude = '—';
    switch (act) {
      case 0:
        velocity = 0.21 + 0.025 * Math.sin(t * 0.8);
        altitude = Math.round(1860 - t * 38) + ' km';
        break;
      case 1:
        velocity = 0.54 + 0.03 * Math.sin(t * 1.1);
        altitude = Math.round(214 - Math.abs(Math.sin(t * 0.82)) * 62) + ' km';
        break;
      case 2:
        velocity = 0.64 + phase * 0.26;
        altitude = Math.round(118 - phase * 34) + ' km';
        break;
      case 3:
        velocity = 1.6 + phase * 2.2;
        altitude = 'Folded';
        break;
      case 4:
        velocity = 0.44 + 0.05 * Math.sin(t * 1.1);
        altitude = Math.round(34 + Math.sin(t * 0.7) * 11) + ' m';
        break;
      default:
        velocity = 2.1 + phase * 2.4;
        altitude = 'Folded';
    }
    telVelocity.textContent = velocity.toFixed(2) + ' c';
    telAltitude.textContent = altitude;
    telSector.textContent = ACTS[act].sector;
    const fps = mod._aether_get_fps();
    telFps.textContent = (fps > 0 ? Math.round(fps) : '—') + ' fps';
  }

  function syncHudState() {
    if (!mod) return;
    const t = mod._aether_get_time();
    const p = clamp(t / loopLength, 0, 1);
    setProgressVisual(p);
    timeNow.textContent = formatTime(t);
    const paused = !!mod._aether_is_paused();
    if (paused !== lastPausedSeen) {
      lastPausedSeen = paused;
      setPausedUi(paused);
    }
    const act = mod._aether_get_act();
    updateTelemetry(t, act, clamp((t - ACTS[act].start) / (ACTS[act].end - ACTS[act].start), 0, 1));
  }

  function tick(now) {
    if (booted && mod && !failed) {
      const t = mod._aether_get_time();
      const p = clamp(t / loopLength, 0, 1);
      setProgressVisual(p);
      timeNow.textContent = formatTime(t);
      syncAct(t);
      const paused = !!mod._aether_is_paused();
      if (paused !== lastPausedSeen) {
        lastPausedSeen = paused;
        setPausedUi(paused);
      }
      if (now - lastHudUpdate > 90) {
        lastHudUpdate = now;
        syncHudState(false);
      }
    }
    requestAnimationFrame(tick);
  }

  // -------------------------------------------------------------------------
  // Keyboard + pointer interaction
  // -------------------------------------------------------------------------

  window.addEventListener('keydown', (e) => {
    if (!booted || !mod) return;
    if (e.metaKey || e.ctrlKey || e.altKey) return;
    const tag = (e.target && e.target.tagName) || '';
    if (e.code === 'Space') {
      if (tag === 'BUTTON' || tag === 'A') return; // native activation
      e.preventDefault();
      togglePause();
      return;
    }
    if (tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'SELECT') return;
    if (e.code === 'KeyR') { e.preventDefault(); restartFlight(); }
    else if (e.code === 'KeyH') { e.preventDefault(); toggleHud(); }
    else if (e.code === 'KeyF') { e.preventDefault(); toggleFullscreen(); }
    else if (e.code === 'KeyM') { e.preventDefault(); toggleSound(); }
  });

  function onCanvasPointerDown(e) {
    if (!mod) return;
    if (e.pointerType === 'mouse' && e.button !== 0) return;
    drag.active = true;
    drag.id = e.pointerId;
    drag.x = e.clientX;
    drag.y = e.clientY;
    body.classList.add('dragging');
    body.classList.remove('cursor-idle');
    clearTimeout(idleTimer);
    try { canvas.setPointerCapture(e.pointerId); } catch (_) {}
    mod._aether_look(0, 0, 1);
    e.preventDefault();
  }

  function onCanvasPointerMove(e) {
    if (!drag.active || e.pointerId !== drag.id || !mod) return;
    const dx = e.clientX - drag.x;
    const dy = e.clientY - drag.y;
    drag.x = e.clientX;
    drag.y = e.clientY;
    mod._aether_look(dx * 0.0024, -dy * 0.0021, 1);
  }

  function endCanvasDrag(e) {
    if (!drag.active) return;
    if (e && e.pointerId !== undefined && e.pointerId !== drag.id) return;
    drag.active = false;
    drag.id = -1;
    body.classList.remove('dragging');
    try { canvas.releasePointerCapture(e ? e.pointerId : drag.id); } catch (_) {}
    if (mod) mod._aether_look(0, 0, 0);
    armIdleCursor();
  }

  canvas.addEventListener('pointerdown', onCanvasPointerDown);
  canvas.addEventListener('pointermove', onCanvasPointerMove);
  canvas.addEventListener('pointerup', endCanvasDrag);
  canvas.addEventListener('pointercancel', endCanvasDrag);
  canvas.addEventListener('lostpointercapture', () => {
    if (drag.active) {
      drag.active = false;
      drag.id = -1;
      body.classList.remove('dragging');
      if (mod) mod._aether_look(0, 0, 0);
      armIdleCursor();
    }
  });
  canvas.addEventListener('contextmenu', (e) => e.preventDefault());
  window.addEventListener('pointerup', (e) => { if (drag.active) endCanvasDrag(e); });

  // Cursor auto-hide while hovering the canvas during playback.
  function armIdleCursor() {
    clearTimeout(idleTimer);
    if (hoveringInteractive) return;
    if (!booted || !mod) return;
    if (mod._aether_is_paused()) { body.classList.remove('cursor-idle'); return; }
    idleTimer = setTimeout(() => {
      if (!drag.active && booted && mod && !mod._aether_is_paused() && !hoveringInteractive) {
        body.classList.add('cursor-idle');
      }
    }, 2800);
  }

  window.addEventListener('pointermove', (e) => {
    const t = e.target;
    const interactive = !!(t && t.closest && t.closest('button, a, input, .error-card'));
    if (interactive) {
      hoveringInteractive = true;
      body.classList.remove('cursor-idle');
      clearTimeout(idleTimer);
    } else if (t === canvas) {
      hoveringInteractive = false;
      if (!drag.active) {
        body.classList.remove('cursor-idle');
        armIdleCursor();
      }
    }
  }, { passive: true });

  // Clicking empty HUD areas should not trigger stray actions.
  document.addEventListener('visibilitychange', () => {
    if (!document.hidden) armIdleCursor();
  });

  // -------------------------------------------------------------------------
  // Button wiring
  // -------------------------------------------------------------------------

  function bindClick(el, fn) {
    if (!el) return;
    el.addEventListener('click', (e) => {
      fn(e);
      el.blur();
    });
  }

  bindClick(playBtn, togglePause);
  bindClick(speedBtn, cycleSpeed);
  bindClick(restartBtn, restartFlight);
  bindClick(soundBtn, toggleSound);
  bindClick(fullscreenBtn, toggleFullscreen);
  bindClick(retryBtn, () => location.reload());

  if (!document.fullscreenEnabled) fullscreenBtn.style.display = 'none';
  if (!window.AetherAudio) soundBtn.style.display = 'none';

  // -------------------------------------------------------------------------
  // Boot
  // -------------------------------------------------------------------------

  async function boot() {
    startLoaderPhrases();
    doResize();
    hideError();
    if (typeof createSpaceModule !== 'function') {
      showError('The flight software (space.js) did not load. Run ./build.sh and serve the web folder again.');
      return;
    }
    if (!navigator.gpu) {
      showError(missingWebGPUMessage());
      return;
    }
    try {
      mod = await createSpaceModule({
        locateFile: (path) => new URL(path, document.baseURI).href,
      });
      window.__aether = {
        get module() { return mod; },
        seek: seekSeconds,
        togglePause,
      };
      doResize();
      if (mod._aether_resize) mod._aether_resize(canvas.width, canvas.height);
      maybeActivate();
    } catch (err) {
      console.error(err);
      showError('The flight computer could not start: ' + (err && err.message ? err.message : String(err)));
    }
  }

  buildMarkers();
  requestAnimationFrame(tick);
  boot();
})();
