#!/usr/bin/env node
// End-to-end checks for the orbit map being available outside the orbit scene.
// Verifies the HUD key and M shortcut at the Meridian pad, before ignition,
// during staging and after reset, and that the map is a camera view rather
// than a mode switch that interrupts the launch simulation.
//
// Usage: node tools/stage_map_e2e.mjs [url]

import { spawn } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import os from 'node:os';

const CHROME = process.env.CHROME || '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
const url = process.argv.slice(2).find((a) => !a.startsWith('--')) || 'http://127.0.0.1:8081/';
const width = 1440, height = 900;
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const port = 9850 + Math.floor(Math.random() * 80);
const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'stage-map-e2e-'));
const chrome = spawn(CHROME, [
  '--headless=new', `--remote-debugging-port=${port}`, `--user-data-dir=${profile}`,
  `--window-size=${width},${height}`, '--no-first-run', '--no-default-browser-check',
  '--no-sandbox', '--disable-gpu-sandbox', '--enable-unsafe-webgpu',
  '--enable-features=Vulkan,WebGPU', '--use-angle=metal', '--ignore-gpu-blocklist',
  '--hide-scrollbars', '--mute-audio', '--disable-background-timer-throttling',
  '--disable-backgrounding-occluded-windows', '--disable-renderer-backgrounding', 'about:blank',
], { stdio: ['ignore', 'ignore', 'pipe'] });
let chromeErr = '';
chrome.stderr.on('data', (d) => { chromeErr += d.toString(); if (chromeErr.length > 4000) chromeErr = chromeErr.slice(-4000); });

let failures = 0;
function check(name, condition, detail = '') {
  console.log(`${condition ? '  ✓' : '  ✗'} ${name}${detail ? ' — ' + detail : ''}`);
  if (!condition) failures++;
}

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
    const p = pending.get(msg.id);
    pending.delete(msg.id);
    if (msg.error) p.reject(new Error(msg.error.message)); else p.resolve(msg.result || {});
  } else if (msg.method === 'Runtime.exceptionThrown') {
    pageErrors.push(msg.params.exceptionDetails.exception?.description || msg.params.exceptionDetails.text || 'exception');
  } else if (msg.method === 'Runtime.consoleAPICalled' && msg.params.type === 'error') {
    pageErrors.push((msg.params.args || []).map((a) => a.value || a.description).join(' '));
  }
};
const send = (method, params = {}) => new Promise((resolve, reject) => {
  const id = ++seq;
  pending.set(id, { resolve, reject });
  ws.send(JSON.stringify({ id, method, params }));
});
const evaluate = async (expression) => {
  const r = await send('Runtime.evaluate', { expression, returnByValue: true, awaitPromise: true });
  if (r.exceptionDetails) throw new Error(r.exceptionDetails.exception?.description || r.exceptionDetails.text);
  return r.result?.value;
};
const waitFor = async (expression, timeout = 12000) => {
  const end = Date.now() + timeout;
  while (Date.now() < end) {
    if (await evaluate(expression)) return true;
    await sleep(100);
  }
  return false;
};
const key = async (keyName, code, vk) => {
  await send('Input.dispatchKeyEvent', { type: 'keyDown', key: keyName, code, windowsVirtualKeyCode: vk, nativeVirtualKeyCode: vk });
  await send('Input.dispatchKeyEvent', { type: 'keyUp', key: keyName, code, windowsVirtualKeyCode: vk, nativeVirtualKeyCode: vk });
};
const findHud = async (action, param = -1) => evaluate(`(() => {
  const b = window.__pookoo.hudButtons().find((x) => x.action === ${JSON.stringify(action)} && (${param} < 0 || x.param === ${param}));
  return b ? { x: b.x + b.w / 2, y: b.y + b.h / 2, w: b.w, h: b.h } : null;
})()`);
const clickHud = async (action, param = -1) => {
  const b = await findHud(action, param);
  if (!b) throw new Error('HUD button unavailable: ' + action);
  await send('Input.dispatchMouseEvent', { type: 'mousePressed', x: b.x, y: b.y, button: 'left', buttons: 1, clickCount: 1 });
  await send('Input.dispatchMouseEvent', { type: 'mouseReleased', x: b.x, y: b.y, button: 'left', buttons: 0, clickCount: 1 });
  await sleep(180);
};
const state = () => evaluate(`(() => {
  const p = window.__pookoo;
  const ui = p.getUiState();
  const cam = p.getCamera();
  const btns = p.hudButtons();
  const preset = p.presets.find((x) => x.id === cam.preset);
  return {
    ui, preset: cam.preset, title: preset ? preset.title : null,
    presets: p.presets.map((x) => x.id), camera: cam,
    envVisible: p.scene.userData.environmentRoot.visible,
    planetVisible: p.scene.userData.planet.root.visible,
    far: p.scene.camera.far,
    mapButtons: btns.filter((b) => b.action === 'orbit-map').length,
    flightMap: p.flight.mapView, orbitMap: p.orbit ? p.orbit.mapView : null,
    alt: p.flight.altitude, launched: p.flight.launched, stage: p.flight.stageIndex,
    boosters: p.flight.parts.boosters.attached, core: p.flight.parts.core.attached,
  };
})()`);

await send('Page.enable');
await send('Runtime.enable');
await send('Log.enable');
await send('Emulation.setDeviceMetricsOverride', { width, height, deviceScaleFactor: 1, mobile: false, screenWidth: width, screenHeight: height });
await send('Page.navigate', { url });

const ready = await waitFor('!!(window.__pookoo && window.__pookoo.ready)', 45000);
check('Meridian boots', ready);
if (!ready) {
  console.error('Boot error:', await evaluate('window.__pookoo && window.__pookoo.error ? String(window.__pookoo.error) : ""'));
  ws.close(); chrome.kill('SIGKILL');
  process.exit(1);
}
await sleep(800);

let s = await state();
check('Meridian exposes the orbit-map key before launch', s.mapButtons > 0 && s.ui.mapView === false, 'keys ' + s.mapButtons);
check('the five Meridian camera tabs are unchanged while the map is closed',
  s.presets.join(',') === 'hero,launch,tower,complex,coast', s.presets.join(','));

await clickHud('orbit-map');
check('the HUD map key opens the map from the launch complex',
  await waitFor('window.__pookoo.getUiState().mapView === true', 3000));
s = await state();
check('the pre-launch map frames the planet and exposes a map camera preset',
  s.preset === 'map' && s.title === 'The Complete Orbit' && s.presets.includes('map'),
  s.preset + ' / ' + s.title);
check('the map switches to the planet framing and wide depth range',
  Math.abs(s.camera.target[1] + 600000) < 10 && s.far > 4000000 && !s.envVisible && s.planetVisible,
  JSON.stringify({ targetY: s.camera.target[1], far: s.far, env: s.envVisible, planet: s.planetVisible }));
check('map state is exposed through the UI and scene facades',
  s.ui.orbitMapMode && s.ui.mapView && s.orbitMap && s.flightMap, JSON.stringify({ ui: s.ui.mapView, flight: s.flightMap, orbit: s.orbitMap }));

await key('m', 'KeyM', 77);
check('M closes the map and restores the launch-complex view',
  await waitFor('window.__pookoo.getUiState().mapView === false', 3000));
s = await state();
check('closing restores the hero camera, environment and original tabs',
  s.preset === 'hero' && s.envVisible && !s.planetVisible && s.far === 45000 && s.presets.length === 5,
  JSON.stringify({ preset: s.preset, far: s.far, env: s.envVisible, tabs: s.presets.length }));

await clickHud('launch');
await waitFor('window.__pookoo.getUiState().flightMode === true', 3000);
await sleep(300);
s = await state();
check('the flight HUD keeps an orbit-map key before ignition', s.mapButtons > 0 && !s.launched);
await key('m', 'KeyM', 77);
check('M opens the projected-ascent map before ignition',
  await waitFor('window.__pookoo.getUiState().mapView === true', 3000));
await key(' ', 'Space', 32);
check('Space still ignites stage 1 while the map is open',
  await waitFor('window.__pookoo.flight.launched === true && window.__pookoo.flight.altitude > 1', 3000));
s = await state();
check('the vehicle is moving and its stage data is live on the map',
  s.launched && s.alt > 1 && s.ui.mapView === true && s.stage >= 1,
  JSON.stringify({ alt: s.alt, stage: s.stage }));

await key('m', 'KeyM', 77);
check('closing the in-flight map restores the tracking camera without resetting the flight',
  await waitFor('window.__pookoo.getUiState().mapView === false', 3000));
s = await state();
check('flight stays launched with a camera back on the vehicle',
  s.launched && s.preset !== 'map' && s.mapButtons > 0,
  JSON.stringify({ preset: s.preset, alt: s.alt }));

await key(' ', 'Space', 32);
await sleep(250);
s = await state();
check('booster separation advances to stage 2 in the normal HUD',
  s.boosters === false && s.stage === 2);
await clickHud('orbit-map');
check('the HUD map key works at stage 2', await waitFor('window.__pookoo.getUiState().mapView === true', 3000));
s = await state();
check('the map at stage 2 shows the projected framing',
  s.preset === 'map' && s.stage === 2 && s.far > 4000000 && !s.envVisible && s.planetVisible);
await key(' ', 'Space', 32);
await sleep(200);
s = await state();
check('core separation and upper-stage ignition work with the map open',
  s.core === false && s.stage === 3);

await key('Backspace', 'Backspace', 8);
await sleep(400);
s = await state();
check('resetting from the map returns to the pad with the map closed',
  s.ui.flightMode === false && !s.ui.mapView && s.preset === 'hero' && s.envVisible && s.mapButtons > 0,
  JSON.stringify({ scene: s.preset, map: s.ui.mapView, env: s.envVisible }));

await key('m', 'KeyM', 77);
await waitFor('window.__pookoo.getUiState().mapView === true', 3000);
await clickHud('scene-orbit');
await sleep(900);
s = await state();
check('switching from a Meridian map to the orbit scene closes it cleanly',
  s.ui.scene === 'orbit' && !s.ui.mapView && s.preset === 'orbit' && s.planetVisible && !s.envVisible,
  JSON.stringify({ scene: s.ui.scene, map: s.ui.mapView, preset: s.preset }));
check('no console errors during the stage-map checks', pageErrors.length === 0, pageErrors.slice(0, 2).join(' | '));

console.log(failures ? `\n${failures} FAILURE(S)` : '\nALL PASS');
ws.close();
chrome.kill('SIGKILL');
try { fs.rmSync(profile, { recursive: true, force: true }); } catch (_) {}
process.exit(failures ? 1 : 0);
