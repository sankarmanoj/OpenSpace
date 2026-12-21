#!/usr/bin/env node
// End-to-end interactions for the Rocket Pod in Orbit scene over the Chrome
// DevTools Protocol. Verifies the scene switch, orbit camera framings, keyboard
// and pointer camera controls, the deep link, switching back to Meridian and
// that the page stays free of console errors.
//
// Usage: node tools/orbit_e2e.mjs [url]

import { spawn } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import os from 'node:os';

const CHROME = process.env.CHROME || '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
const args = process.argv.slice(2);
const urlArg = args.find((a) => !a.startsWith('--')) || 'http://127.0.0.1:8080/';
const width = 1440, height = 900;
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

const port = 9800 + Math.floor(Math.random() * 100);
const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'orbit-e2e-'));
const chrome = spawn(CHROME, [
  '--headless=new', `--remote-debugging-port=${port}`, `--user-data-dir=${profile}`,
  `--window-size=${width},${height}`, '--no-first-run', '--no-default-browser-check',
  '--no-sandbox', '--disable-gpu-sandbox', '--enable-unsafe-webgpu',
  '--enable-features=Vulkan,WebGPU', '--use-angle=metal', '--ignore-gpu-blocklist',
  '--hide-scrollbars', '--mute-audio', '--disable-background-timer-throttling',
  '--disable-backgrounding-occluded-windows', '--disable-renderer-backgrounding', 'about:blank',
], { stdio: ['ignore', 'ignore', 'pipe'] });
let chromeErr = '';
chrome.stderr.on('data', (d) => { chromeErr += d.toString(); if (chromeErr.length > 6000) chromeErr = chromeErr.slice(-6000); });

const results = [];
let failures = 0;
function check(name, condition, detail = '') {
  results.push({ name, pass: !!condition, detail });
  if (!condition) failures++;
  console.log(`${condition ? '  ✓' : '  ✗'} ${name}${detail ? ' — ' + detail : ''}`);
}

async function main() {
  let page = null;
  for (let i = 0; i < 100 && !page; i++) {
    try {
      const list = await (await fetch(`http://127.0.0.1:${port}/json/list`)).json();
      page = list.find((t) => t.type === 'page');
    } catch (_) {}
    if (!page) await sleep(200);
  }
  if (!page) throw new Error('Chrome DevTools never appeared: ' + chromeErr.slice(-1000));

  const ws = new WebSocket(page.webSocketDebuggerUrl);
  await new Promise((resolve, reject) => { ws.onopen = resolve; ws.onerror = () => reject(new Error('ws error')); });
  let seq = 0;
  const pending = new Map();
  const pageErrors = [];
  ws.onmessage = (ev) => {
    const msg = JSON.parse(typeof ev.data === 'string' ? ev.data : ev.data.toString());
    if (msg.id) {
      const p = pending.get(msg.id); pending.delete(msg.id);
      if (msg.error) p.reject(new Error(msg.error.message)); else p.resolve(msg.result || {});
    } else if (msg.method === 'Runtime.exceptionThrown') {
      pageErrors.push(msg.params.exceptionDetails.exception?.description || msg.params.exceptionDetails.text || 'exception');
    } else if (msg.method === 'Runtime.consoleAPICalled' && msg.params.type === 'error') {
      pageErrors.push((msg.params.args || []).map((a) => a.value || a.description).join(' '));
    } else if (msg.method === 'Log.entryAdded' && msg.params.entry.level === 'error') {
      pageErrors.push(msg.params.entry.text);
    }
  };
  const send = (method, params = {}) => new Promise((resolve, reject) => {
    const id = ++seq; pending.set(id, { resolve, reject }); ws.send(JSON.stringify({ id, method, params }));
  });
  const evaluate = async (expression) => {
    const r = await send('Runtime.evaluate', { expression, returnByValue: true, awaitPromise: true });
    if (r.exceptionDetails) throw new Error(r.exceptionDetails.exception?.description || r.exceptionDetails.text);
    return r.result?.value;
  };
  const waitFor = async (expr, timeout = 15000) => {
    const end = Date.now() + timeout;
    while (Date.now() < end) {
      if (await evaluate(expr)) return true;
      await sleep(150);
    }
    return false;
  };
  const clickSelector = async (sel) => {
    const rect = await evaluate(`(() => { const el = document.querySelector(${JSON.stringify(sel)}); if (!el) return null; const r = el.getBoundingClientRect(); return { x: r.left + r.width / 2, y: r.top + r.height / 2, w: r.width, h: r.height, display: getComputedStyle(el).display }; })()`);
    if (!rect || rect.w === 0 || rect.display === 'none') throw new Error('Not clickable: ' + sel);
    await send('Input.dispatchMouseEvent', { type: 'mousePressed', x: rect.x, y: rect.y, button: 'left', buttons: 1, clickCount: 1 });
    await send('Input.dispatchMouseEvent', { type: 'mouseReleased', x: rect.x, y: rect.y, button: 'left', buttons: 0, clickCount: 1 });
  };
  const key = async (keyName, code, vk) => {
    await send('Input.dispatchKeyEvent', { type: 'keyDown', key: keyName, code, windowsVirtualKeyCode: vk, nativeVirtualKeyCode: vk });
    await send('Input.dispatchKeyEvent', { type: 'keyUp', key: keyName, code, windowsVirtualKeyCode: vk, nativeVirtualKeyCode: vk });
  };
  // Orbit-control keys are dispatched as DOM KeyboardEvents. Raw CDP key
  // events can suspend requestAnimationFrame in headless Chrome here, which
  // would freeze the orbit simulation between keydown and keyup.
  const domKey = async (keyName, code) => {
    await evaluate(`window.dispatchEvent(new KeyboardEvent('keydown', { key: ${JSON.stringify(keyName)}, code: ${JSON.stringify(code)}, bubbles: true, cancelable: true }))`);
    await evaluate(`window.dispatchEvent(new KeyboardEvent('keyup', { key: ${JSON.stringify(keyName)}, code: ${JSON.stringify(code)}, bubbles: true, cancelable: true }))`);
  };
  const sceneState = () => evaluate(`(() => {
    const p = window.__pookoo; const title = document.getElementById('sceneTitle');
    const activeScene = document.querySelector('.scene-option.is-on');
    const orbitTabs = document.getElementById('orbitTabs');
    const cameraTabs = document.getElementById('cameraTabs');
    return {
      scene: p.getInfo().scene,
      preset: p.getCamera().preset,
      camera: p.getCamera(),
      activeScene: activeScene ? activeScene.dataset.scene : null,
      title: title ? title.textContent : null,
      brand: document.getElementById('brandSub').textContent,
      documentTitle: document.title,
      pageTitle: document.title,
      launchVisible: getComputedStyle(document.getElementById('launchBtn')).display !== 'none',
      pilotVisible: getComputedStyle(document.getElementById('orbitBtn')).display !== 'none',
      orbitTabsVisible: getComputedStyle(orbitTabs).display !== 'none',
      cameraTabsVisible: getComputedStyle(cameraTabs).display !== 'none',
      orbitTabs: [...orbitTabs.querySelectorAll('.orbit-tab')].filter((b) => getComputedStyle(b).display !== 'none').map((b) => b.dataset.preset),
      activeOrbitTab: document.querySelector('.orbit-tab.active')?.dataset.preset || null,
      activeCamTab: document.querySelector('.cam-tab.active')?.dataset.preset || null,
      presets: p.presets.map((x) => x.id),
      hudHidden: document.body.classList.contains('hud-hidden'),
      paused: document.body.classList.contains('is-paused'),
      sceneClass: document.body.classList.contains('scene-orbit'),
    };
  })()`);

  await send('Page.enable');
  await send('Runtime.enable');
  await send('Log.enable');
  await send('Emulation.setDeviceMetricsOverride', { width, height, deviceScaleFactor: 1, mobile: false, screenWidth: width, screenHeight: height });
  await send('Page.navigate', { url: urlArg });

  let ready = await waitFor('!!(window.__pookoo && window.__pookoo.ready)', 45000);
  check('Meridian boots', ready);
  if (!ready) {
    console.error('Boot error:', await evaluate('document.getElementById("errorMessage")?.textContent'));
  } else {
    await waitFor('document.getElementById("loader").classList.contains("hidden")', 6000);
    const meridian = await sceneState();
    check('starts in the Meridian scene', meridian.scene === 'meridian' && meridian.activeScene === 'meridian', meridian.scene);
    check('Meridian camera tabs are shown', meridian.cameraTabsVisible && !meridian.orbitTabsVisible);
    check('Meridian launch entry is available', meridian.launchVisible);

    // --- Real click on the scene switch ------------------------------------
    await clickSelector('#sceneSwitch [data-scene="orbit"]');
    await waitFor('window.__pookoo.getInfo().scene === "orbit"', 12000);
    await sleep(900);
    const orbit = await sceneState();
    check('Orbit switch enters the orbit scene', orbit.scene === 'orbit', orbit.scene);
    check('orbit scene is selected in the top bar', orbit.activeScene === 'orbit');
    check('orbit hero camera is active', orbit.preset === 'orbit', orbit.preset);
    check('scene card follows the orbit preset', orbit.title === 'Rocket Pod in Orbit', orbit.title);
    check('brand and document title follow the scene', orbit.brand === 'Rocket Pod · Earth Orbit' && /Rocket Pod in Orbit/.test(orbit.documentTitle), orbit.documentTitle);
    check('Meridian launch entry retires in orbit', !orbit.launchVisible);
    check('orbit exposes the Pilot RP-01 entry', orbit.pilotVisible);
    check('orbit camera tabs replace Meridian tabs', orbit.orbitTabsVisible && !orbit.cameraTabsVisible);
    check('six orbit presets exist in order', orbit.orbitTabs.join(',') === 'orbit,limb,pod,planet,terminator,map', orbit.orbitTabs.join(','));
    check('orbit hook presets mirror the scene', orbit.presets.join(',') === 'orbit,limb,pod,planet,terminator,map', orbit.presets.join(','));
    check('orbit body class is applied', orbit.sceneClass);
    check('orbit hero camera sits above Earth', Math.abs(orbit.camera.position[1] - 40008.65) < 2.0, orbit.camera.position.map((v) => +v.toFixed(1)).join(','));
    check('renderer reports no console errors after switching', pageErrors.length === 0, pageErrors.slice(0, 2).join(' | '));

    // --- Orbit camera presets via real click and keyboard -------------------
    await clickSelector('#orbitTabs [data-preset="limb"]');
    await waitFor('window.__pookoo.getCamera().preset === "limb"', 6000);
    await sleep(1900);
    const limb = await sceneState();
    check('Limb tab moves the orbit camera', limb.preset === 'limb' && Math.abs(limb.camera.position[0] - 9) < 2 && Math.abs(limb.camera.position[2] - 9.5) < 2, limb.camera.position.map((v) => +v.toFixed(1)).join(','));
    check('orbit scene card follows the Limb preset', limb.title === 'The Blue Limb', limb.title);
    check('active orbit tab updates', limb.activeOrbitTab === 'limb');
    check('orbit tab blur leaves the keyboard shortcuts active', await evaluate('document.activeElement === document.body || document.activeElement === null'));

    // Use a synthetic DOM key event here: headless Chrome can suspend rAF in
    // this environment after a raw CDP key event, which would freeze the
    // camera transition and the later pointer tests. The app's window keydown
    // handler receives the synthetic event exactly like a real key press.
    await evaluate(`window.dispatchEvent(new KeyboardEvent('keydown', { key: '3', code: 'Digit3', bubbles: true, cancelable: true }))`);
    await waitFor('window.__pookoo.getCamera().preset === "pod"', 6000);
    await sleep(1900);
    const pod = await sceneState();
    check('number key 3 selects the Pod framing', pod.preset === 'pod' && pod.title === 'Rocket Pod RP-01', pod.preset + ' / ' + pod.title);
    check('keyboard repoints the active orbit tab', pod.activeOrbitTab === 'pod');

    // --- Pointer orbit and wheel zoom around the pod ------------------------
    const beforeDrag = await evaluate('window.__pookoo.getCamera().position');
    await send('Input.dispatchMouseEvent', { type: 'mousePressed', x: 800, y: 430, button: 'left', buttons: 1, clickCount: 1 });
    for (let i = 1; i <= 5; i++) {
      await send('Input.dispatchMouseEvent', { type: 'mouseMoved', x: 800 + i * 22, y: 430 + i * 5, button: 'left', buttons: 1 });
      await sleep(30);
    }
    await send('Input.dispatchMouseEvent', { type: 'mouseReleased', x: 910, y: 455, button: 'left', buttons: 0, clickCount: 1 });
    await sleep(300);
    const afterDrag = await evaluate('window.__pookoo.getCamera().position');
    const dragDist = Math.hypot(afterDrag[0] - beforeDrag[0], afterDrag[1] - beforeDrag[1], afterDrag[2] - beforeDrag[2]);
    check('pointer drag orbits the pod camera', dragDist > 0.5, dragDist.toFixed(2) + ' m');

    const beforeWheel = await evaluate('window.__pookoo.getCamera().position');
    await send('Input.dispatchMouseEvent', { type: 'mouseWheel', x: 800, y: 430, deltaX: 0, deltaY: 420 });
    await sleep(300);
    const afterWheel = await evaluate('window.__pookoo.getCamera().position');
    const wheelDist = Math.hypot(afterWheel[0] - beforeWheel[0], afterWheel[1] - beforeWheel[1], afterWheel[2] - beforeWheel[2]);
    check('wheel zoom moves the orbit camera', wheelDist > 0.5, wheelDist.toFixed(2) + ' m');

    await send('Input.dispatchMouseEvent', { type: 'mousePressed', x: 800, y: 430, button: 'left', buttons: 1, clickCount: 1 });
    await send('Input.dispatchMouseEvent', { type: 'mouseReleased', x: 800, y: 430, button: 'left', buttons: 0, clickCount: 1 });
    await sleep(60);
    await send('Input.dispatchMouseEvent', { type: 'mousePressed', x: 800, y: 430, button: 'left', buttons: 1, clickCount: 2 });
    await send('Input.dispatchMouseEvent', { type: 'mouseReleased', x: 800, y: 430, button: 'left', buttons: 0, clickCount: 2 });
    await sleep(500);
    const reset = await sceneState();
    const podPreset = await evaluate('window.__pookoo.presets.find((p) => p.id === "pod").position');
    const recentred = Math.hypot(reset.camera.position[0] - podPreset[0], reset.camera.position[1] - podPreset[1], reset.camera.position[2] - podPreset[2]);
    check('double-click recentres the orbit camera on the pod framing', reset.preset === 'pod' && recentred < 0.2, recentred.toFixed(3) + ' m from the Pod preset');

    // --- Manual orbit control ----------------------------------------------
    await clickSelector('#orbitBtn');
    const entered = await waitFor('!!(window.__pookoo.orbit && window.__pookoo.orbit.active) && document.body.classList.contains("orbit-control-mode")', 6000);
    check('Pilot RP-01 enters manual orbit control', entered);
    await sleep(800);
    const control = await evaluate(`(() => {
      const p = window.__pookoo;
      const hud = document.getElementById('orbitHud');
      const hs = getComputedStyle(hud);
      const cam = p.getCamera();
      return {
        hudVisible: hs.visibility === 'visible' && parseFloat(hs.opacity) > 0.9,
        hudAria: hud.getAttribute('aria-hidden'),
        sceneCard: getComputedStyle(document.getElementById('sceneCard')).display,
        dock: getComputedStyle(document.querySelector('.dock')).display,
        sceneSwitch: getComputedStyle(document.getElementById('sceneSwitch')).display,
        brand: getComputedStyle(document.querySelector('.brand')).display,
        cameraDistance: Math.hypot(cam.position[0] - cam.target[0], cam.position[1] - cam.target[1], cam.position[2] - cam.target[2]),
        status: document.getElementById('statusText').textContent,
        state: JSON.parse(JSON.stringify(p.orbit)),
      };
    })()`);
    check('orbit HUD replaces the scene card, dock and scene switch', control.hudVisible && control.hudAria === 'false' && control.sceneCard === 'none' && control.dock === 'none' && control.sceneSwitch === 'none');
    check('orbit control hides the top-bar brand', control.brand === 'none');
    check('orbit control starts in a full-fuel 40 km prograde hold', control.state.active && Math.abs(control.state.altitude - 40000) < 40 && control.state.sasOn && control.state.sasMode === 1 && !control.state.engineOn && control.state.throttle === 1 && control.state.propellant > 429.9 && control.state.timeWarp === 1, 'alt ' + control.state.altitude.toFixed(0) + ' m');
    check('control camera pulls back to keep both solar wings clear', control.cameraDistance > 25.0, control.cameraDistance.toFixed(2) + ' m');
    check('status pill reports piloting', control.status === 'Piloting', control.status);

    const aligned = await waitFor('window.__pookoo.orbit.nose[0] > 0.995', 6000);
    const alignState = await evaluate('window.__pookoo.orbit');
    check('SAS aligns RP-01 with prograde', aligned, 'nose.x ' + alignState.nose[0].toFixed(3));

    const preBurn = await evaluate('window.__pookoo.orbit');
    await clickSelector('#orbitBurnBtn');
    await sleep(1300);
    const burning = await evaluate('window.__pookoo.orbit');
    const burnHud = await evaluate(`({ action: document.getElementById('orbitEngineAction').textContent, phase: document.getElementById('orbitPhase').textContent, label: document.getElementById('orbitBurnLabel').textContent })`);
    check('main-engine HUD button ignites RP-01', burning.engineOn && burning.engineThrust > 0.5, 'thrust ' + burning.engineThrust.toFixed(2) + ' m/s2');
    check('the burn raises apoapsis and spends propellant', burning.apoapsis > preBurn.apoapsis + 200 && burning.propellant < preBurn.propellant - 1, 'apo ' + preBurn.apoapsis.toFixed(0) + ' -> ' + burning.apoapsis.toFixed(0) + ' m');
    check('orbit HUD shows the burn state', burnHud.action === 'ENGINE BURN' && burnHud.phase === 'BURN' && burnHud.label === 'CUT', burnHud.action + ' / ' + burnHud.phase);
    await domKey('.', 'Period');
    await sleep(200);
    check('time warp refuses to start while the engine burns', await evaluate('window.__pookoo.orbit.timeWarp === 1'));

    await clickSelector('#orbitBurnBtn');
    await sleep(450);
    const cutA = await evaluate('window.__pookoo.orbit');
    await sleep(450);
    const cutB = await evaluate('window.__pookoo.orbit');
    check('engine cutoff ends thrust and propellant flow', !cutA.engineOn && cutA.engineThrust === 0 && Math.abs(cutB.propellant - cutA.propellant) < 0.05);

    await domKey('r', 'KeyR');
    await sleep(150);
    check('R arms the RCS', await evaluate('window.__pookoo.orbit.rcsOn === true'));
    const rcsBefore = await evaluate('window.__pookoo.orbit');
    await evaluate(`window.dispatchEvent(new KeyboardEvent('keydown', { key: 'ArrowUp', code: 'ArrowUp', bubbles: true, cancelable: true }))`);
    await sleep(650);
    await evaluate(`window.dispatchEvent(new KeyboardEvent('keyup', { key: 'ArrowUp', code: 'ArrowUp', bubbles: true, cancelable: true }))`);
    await sleep(250);
    const rcsAfter = await evaluate('window.__pookoo.orbit');
    const rcsShift = Math.abs(rcsAfter.apoapsis - rcsBefore.apoapsis) + Math.abs(rcsAfter.periapsis - rcsBefore.periapsis);
    check('RCS translation nudges the orbit', rcsShift > 5, rcsShift.toFixed(1) + ' m');

    await domKey('t', 'KeyT');
    await sleep(200);
    check('T disarms SAS', await evaluate('window.__pookoo.orbit.sasOn === false'));
    const swipe = await evaluate(`(async () => {
      const down = () => window.dispatchEvent(new KeyboardEvent('keydown', { key: 'w', code: 'KeyW', bubbles: true, cancelable: true }));
      const up = () => window.dispatchEvent(new KeyboardEvent('keyup', { key: 'w', code: 'KeyW', bubbles: true, cancelable: true }));
      const before = window.__pookoo.orbit.q;
      down();
      await new Promise((r) => setTimeout(r, 900));
      up();
      await new Promise((r) => setTimeout(r, 250));
      const after = window.__pookoo.orbit.q;
      const dot = Math.abs(before[0] * after[0] + before[1] * after[1] + before[2] * after[2] + before[3] * after[3]);
      return { dot };
    })()`);
    check('manual attitude keys pitch the pod with SAS off', swipe.dot < 0.999, 'q dot ' + swipe.dot.toFixed(5));
    await domKey('f', 'KeyF');
    await sleep(250);
    const sasCycle = await evaluate('window.__pookoo.orbit');
    check('F cycles SAS mode and re-arms SAS', sasCycle.sasOn && sasCycle.sasMode === 2, 'mode ' + sasCycle.sasMode + ' ' + sasCycle.sasModeLabel);

    await domKey('.', 'Period');
    await sleep(300);
    const warp = await evaluate('window.__pookoo.orbit');
    check('Period steps time warp to x5', warp.timeWarp === 5, 'x' + warp.timeWarp);
    const warpStart = warp.missionTime;
    await sleep(700);
    const warpAfter = await evaluate('window.__pookoo.orbit');
    check('time warp accelerates orbital time', warpAfter.missionTime - warpStart > 1.5, (warpAfter.missionTime - warpStart).toFixed(2) + ' s');
    await domKey(',', 'Comma');
    await sleep(200);
    check('Comma steps time warp back down', await evaluate('window.__pookoo.orbit.timeWarp === 1'));

    await domKey('Backspace', 'Backspace');
    await sleep(350);
    const resetOrbit = await evaluate('window.__pookoo.orbit');
    check('Backspace resets to a circular 40 km orbit with full propellant', Math.abs(resetOrbit.altitude - 40000) < 30 && resetOrbit.propellant > 429.9 && resetOrbit.timeWarp === 1 && !resetOrbit.engineOn && resetOrbit.sasOn && resetOrbit.sasMode === 1, 'alt ' + resetOrbit.altitude.toFixed(0) + ' m');

    // --- Full-orbit map from the pilot view --------------------------------
    await clickSelector('#orbitMapBtn');
    const mapEntered = await waitFor('window.__pookoo.orbit.mapView === true', 4000);
    await sleep(500);
    const pilotMap = await evaluate(`(() => {
      const p = window.__pookoo;
      const cam = p.getCamera();
      const b = document.getElementById('orbitMapBtn');
      return {
        buttonOn: b.classList.contains('is-on'),
        pressed: b.getAttribute('aria-pressed'),
        target: cam.target,
        dist: Math.hypot(cam.position[0] - cam.target[0], cam.position[1] - cam.target[1], cam.position[2] - cam.target[2]),
        active: p.orbit.active,
      };
    })()`);
    check('Orbit map button opens the full-orbit map while piloting', mapEntered && pilotMap.buttonOn && pilotMap.pressed === 'true' && pilotMap.active, 'map=' + mapEntered + ' pressed=' + pilotMap.pressed);
    check('pilot map view frames the whole orbit around Earth', Math.abs(pilotMap.target[1] + 600000) < 10 && pilotMap.dist > 1500000, 'targetY ' + pilotMap.target[1].toFixed(0) + ', dist ' + pilotMap.dist.toFixed(0));
    await clickSelector('#orbitMapBtn');
    const mapClosed = await waitFor('window.__pookoo.orbit.mapView === false', 4000);
    await sleep(450);
    const pilotAfterMap = await evaluate('({active: window.__pookoo.orbit.active, targetY: window.__pookoo.getCamera().target[1]})');
    check('Orbit map button restores the pilot camera', mapClosed && pilotAfterMap.active && Math.abs(pilotAfterMap.targetY - 40000) < 120, 'targetY ' + pilotAfterMap.targetY.toFixed(0));

    await clickSelector('#orbitExitBtn');
    const exited = await waitFor('!window.__pookoo.orbit.active && !document.body.classList.contains("orbit-control-mode")', 5000);
    check('Exit orbit control returns to the camera view', exited);
    await sleep(800);
    const afterControl = await evaluate(`(() => {
      const p = window.__pookoo;
      const cam = p.getCamera();
      const hud = document.getElementById('orbitHud');
      const orbitTabs = document.getElementById('orbitTabs');
      return {
        hudHidden: getComputedStyle(hud).visibility === 'hidden' && hud.getAttribute('aria-hidden') === 'true',
        sceneCard: getComputedStyle(document.getElementById('sceneCard')).display,
        dock: getComputedStyle(document.querySelector('.dock')).display,
        sceneSwitch: getComputedStyle(document.getElementById('sceneSwitch')).display,
        orbitTabsVisible: getComputedStyle(orbitTabs).display !== 'none',
        pilotVisible: getComputedStyle(document.getElementById('orbitBtn')).display !== 'none',
        status: document.getElementById('statusText').textContent,
        title: document.getElementById('sceneTitle').textContent,
        preset: cam.preset,
        camera: cam,
      };
    })()`);
    check('orbit HUD retires and the scene card, dock and scene switch return', afterControl.hudHidden && afterControl.sceneCard !== 'none' && afterControl.dock !== 'none' && afterControl.sceneSwitch !== 'none');
    check('orbit camera tabs and the Pilot entry return', afterControl.orbitTabsVisible && afterControl.pilotVisible);
    check('status pill returns to live', afterControl.status === 'Live', afterControl.status);
    check('camera returns to the Pod framing after control', afterControl.preset === 'pod' && afterControl.title === 'Rocket Pod RP-01', afterControl.preset + ' / ' + afterControl.title);
    const podAgain = await evaluate('window.__pookoo.presets.find((p) => p.id === "pod").position');
    const restored = Math.hypot(afterControl.camera.position[0] - podAgain[0], afterControl.camera.position[1] - podAgain[1], afterControl.camera.position[2] - podAgain[2]);
    check('camera position matches the restored Pod preset', restored < 0.3, restored.toFixed(3) + ' m');
    check('renderer reports no console errors after orbit control', pageErrors.length === 0, pageErrors.slice(0, 2).join(' | '));

    // --- Full-orbit map from the orbit camera tabs ---------------------------
    await clickSelector('#orbitTabs [data-preset="map"]');
    await waitFor('window.__pookoo.getCamera().preset === "map"', 6000);
    await sleep(1900);
    const mapView = await evaluate(`(() => {
      const p = window.__pookoo;
      const cam = p.getCamera();
      return {
        preset: cam.preset,
        title: document.getElementById('sceneTitle').textContent,
        target: cam.target,
        dist: Math.hypot(cam.position[0] - cam.target[0], cam.position[1] - cam.target[1], cam.position[2] - cam.target[2]),
        hookMap: p.orbit.mapView,
        activeTab: document.querySelector('.orbit-tab.active')?.dataset.preset || null,
      };
    })()`);
    check('Map camera frames the complete orbit', mapView.preset === 'map' && mapView.title === 'The Complete Orbit' && Math.abs(mapView.target[1] + 600000) < 10 && mapView.dist > 1500000, mapView.preset + ' / targetY ' + mapView.target[1].toFixed(0) + ' / dist ' + mapView.dist.toFixed(0));
    check('map camera tab and hook expose the orbit-map state', mapView.hookMap && mapView.activeTab === 'map', 'map=' + mapView.hookMap + ' tab=' + mapView.activeTab);

    // --- Back to Meridian ---------------------------------------------------
    await clickSelector('#sceneSwitch [data-scene="meridian"]');
    await waitFor('window.__pookoo.getInfo().scene === "meridian"', 12000);
    await sleep(1200);
    const back = await sceneState();
    check('scene switch returns to Meridian', back.scene === 'meridian' && back.activeScene === 'meridian', back.scene);
    check('Meridian hero camera is restored', back.preset === 'hero' && back.title === 'Long Ascent 07', back.preset + ' / ' + back.title);
    check('Meridian launch entry and camera tabs return', back.launchVisible && back.cameraTabsVisible && !back.orbitTabsVisible);
    check('Meridian hook presets are restored', back.presets.join(',') === 'hero,launch,tower,complex,coast', back.presets.join(','));
    check('Meridian planet proxy is hidden at the pad', await evaluate('window.__pookoo.scene.userData.planet.root.visible === false'));

    // --- Deep link straight into the orbit scene ----------------------------
    const deepUrl = new URL(urlArg);
    deepUrl.search = '?scene=orbit&preset=limb&auto=0&paused=1&hud=0';
    await send('Page.navigate', { url: deepUrl.toString() });
    ready = await waitFor('!!(window.__pookoo && window.__pookoo.ready)', 45000);
    check('orbit deep link boots directly', ready);
    if (ready) {
      await waitFor('document.getElementById("loader").classList.contains("hidden")', 6000);
      await sleep(600);
      const deep = await sceneState();
      check('deep link opens the orbit scene', deep.scene === 'orbit' && deep.activeScene === 'orbit', deep.scene);
      check('deep link selects the Limb preset', deep.preset === 'limb' && deep.title === 'The Blue Limb', deep.preset + ' / ' + deep.title);
      check('deep link starts with the interface hidden', deep.hudHidden);
      check('deep link starts with time held', deep.paused);
      check('deep link still exposes the orbit camera tabs', deep.orbitTabsVisible && deep.activeOrbitTab === 'limb');
    }
    check('page stays free of console errors', pageErrors.length === 0, pageErrors.slice(0, 3).join(' | '));
  }

  const passed = results.filter((r) => r.pass).length;
  console.log(`\n${passed}/${results.length} checks passed`);
  if (pageErrors.length) { console.log('Page errors:'); for (const e of pageErrors.slice(0, 6)) console.log('  - ' + e); }
  ws.close();
  try { chrome.kill('SIGKILL'); } catch (_) {}
  try { fs.rmSync(profile, { recursive: true, force: true }); } catch (_) {}
  process.exitCode = failures || pageErrors.length ? 1 : 0;
}

main().catch((e) => {
  console.error(e.stack || e.message || e);
  try { chrome.kill('SIGKILL'); } catch (_) {}
  process.exit(1);
});
