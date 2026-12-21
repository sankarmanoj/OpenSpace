#!/usr/bin/env node
// End-to-end checks for the in-engine Long Ascent HUD over CDP. All clicks go
// through the game canvas: the test asks the HUD for its painted button
// rectangles, then dispatches real mouse events at their centres.
//
// Usage: node tools/hud_e2e.mjs [url] [--shots dir]

import { spawn } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import os from 'node:os';

const CHROME = process.env.CHROME || '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
const args = process.argv.slice(2);
const urlArg = args.find((a) => !a.startsWith('--')) || 'http://127.0.0.1:8080/';
const shotsIdx = args.indexOf('--shots');
const shotsDir = shotsIdx >= 0 ? path.resolve(args[shotsIdx + 1] || 'test/hud') : null;
const width = 1440, height = 900;
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

const port = 9800 + Math.floor(Math.random() * 100);
const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'long-ascent-hud-'));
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
    if (!page) await sleep(150);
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
  const waitFor = async (expr, timeout = 10000) => {
    const end = Date.now() + timeout;
    while (Date.now() < end) {
      if (await evaluate(expr)) return true;
      await sleep(80);
    }
    return false;
  };
  const findHud = async (action, param = -1) => evaluate(
    `(() => { const b = window.__pookoo.hudButtons().find((x) => x.action === ${JSON.stringify(action)} && (${param} < 0 || x.param === ${param})); return b ? { x: b.x + b.w / 2, y: b.y + b.h / 2, w: b.w, h: b.h } : null; })()`
  );
  const waitHud = async (action, param = -1, timeout = 6000) => {
    const end = Date.now() + timeout;
    let b = null;
    while (Date.now() < end) {
      b = await findHud(action, param);
      if (b && b.w > 0 && b.h > 0) return b;
      await sleep(50);
    }
    const all = await evaluate('window.__pookoo.hudButtons().map((b) => b.action)');
    throw new Error(`HUD button unavailable: ${action} ${param} (have ${JSON.stringify(Array.from(new Set(all)))}, errors ${JSON.stringify(pageErrors.slice(0, 3))})`);
  };
  const clickHud = async (action, param = -1) => {
    const b = await waitHud(action, param);
    await send('Input.dispatchMouseEvent', { type: 'mousePressed', x: b.x, y: b.y, button: 'left', buttons: 1, clickCount: 1 });
    await send('Input.dispatchMouseEvent', { type: 'mouseReleased', x: b.x, y: b.y, button: 'left', buttons: 0, clickCount: 1 });
    await sleep(150);
  };
  const key = async (keyName, code, vk) => {
    await send('Input.dispatchKeyEvent', { type: 'keyDown', key: keyName, code, windowsVirtualKeyCode: vk, nativeVirtualKeyCode: vk });
    await send('Input.dispatchKeyEvent', { type: 'keyUp', key: keyName, code, windowsVirtualKeyCode: vk, nativeVirtualKeyCode: vk });
  };
  const shot = async (name) => {
    if (!shotsDir) return;
    fs.mkdirSync(shotsDir, { recursive: true });
    const r = await send('Page.captureScreenshot', { format: 'png', fromSurface: true });
    fs.writeFileSync(path.join(shotsDir, name + '.png'), Buffer.from(r.data, 'base64'));
  };

  await send('Page.enable');
  await send('Runtime.enable');
  await send('Log.enable');
  await send('Emulation.setDeviceMetricsOverride', { width, height, deviceScaleFactor: 1, mobile: false, screenWidth: width, screenHeight: height });
  await send('Page.navigate', { url: urlArg });

  const ready = await waitFor('!!(window.__pookoo && window.__pookoo.ready)', 45000);
  check('page becomes ready', ready);
  if (!ready) {
    console.error('Boot error:', await evaluate('window.__pookoo && window.__pookoo.error ? String(window.__pookoo.error) : ""'));
  } else {
    await sleep(900);
    const actions = await evaluate('window.__pookoo.hudButtons().map((b) => b.action)');
    check('HUD paints its explore controls', ['scene-meridian', 'scene-orbit', 'auto', 'quality', 'pause', 'launch', 'camera-preset'].every((a) => actions.includes(a)), actions.join(', '));
    await shot('01_explore');

    // --- Scene switch via the engine HUD ------------------------------------
    await clickHud('scene-orbit');
    check('Orbit key switches the scene', await waitFor('window.__pookoo.getInfo().scene === "orbit"', 12000));
    await waitFor('window.__pookoo.hudButtons().some((b) => b.action === "orbit-pilot")', 5000);
    check('Pilot RP-01 key appears on the engine plate', !!(await findHud('orbit-pilot')));
    await clickHud('scene-meridian');
    check('Meridian key returns to the pad', await waitFor('window.__pookoo.getInfo().scene === "meridian"', 12000));

    // --- Camera key, auto drift, quality and pause -------------------------
    await waitFor('window.__pookoo.getCamera().preset === "hero"', 3000);
    await clickHud('camera-preset', 1);
    check('engine camera key selects Launch', await waitFor('window.__pookoo.getCamera().preset === "launch"', 6000));
    await sleep(1900);
    await clickHud('auto');
    check('engine drift key toggles auto camera off', await evaluate('window.__pookoo.getUiState().autoCamera') === false);
    await clickHud('auto');
    check('engine drift key toggles it back on', await evaluate('window.__pookoo.getUiState().autoCamera') === true);

    const q0 = await evaluate('window.__pookoo.getUiState().quality');
    const next = { high: 'balanced', balanced: 'performance', performance: 'cinematic', cinematic: 'high' }[q0];
    await clickHud('quality');
    check('engine graphics key cycles quality', await waitFor(`window.__pookoo.getUiState().quality === ${JSON.stringify(next)}`, 8000), `${q0} → ${next}`);
    await evaluate('window.__pookoo.setQuality("high")');
    await sleep(900);

    await clickHud('pause');
    check('engine pause key holds time', await evaluate('window.__pookoo.getUiState().paused') === true);
    await clickHud('pause');
    check('engine pause key resumes time', await evaluate('window.__pookoo.getUiState().paused') === false);

    // --- Hide / restore -----------------------------------------------------
    await clickHud('hide');
    check('engine hide key removes the HUD', await evaluate('window.__pookoo.getUiState().hudHidden') === true);
    check('an engine restore key remains', await waitFor('window.__pookoo.hudButtons().some((b) => b.action === "restore")', 4000));
    await shot('02_hud_hidden');
    await clickHud('restore');
    check('engine restore key brings the HUD back', await evaluate('window.__pookoo.getUiState().hudHidden') === false);
    check('all explore controls return after restore', await waitFor('window.__pookoo.hudButtons().some((b) => b.action === "quality")', 5000));
    await sleep(300);

    // Keyboard hide is equivalent and must restore through the same engine key.
    await key('h', 'KeyH', 72);
    check('H hides the engine HUD', await evaluate('window.__pookoo.getUiState().hudHidden') === true);
    await waitFor('window.__pookoo.hudButtons().some((b) => b.action === "restore")', 4000);
    await clickHud('restore');
    check('H-hidden HUD returns through the engine restore key', await evaluate('window.__pookoo.getUiState().hudHidden') === false);
    await sleep(500);
    await shot('03_after_keyboard_restore');
    check('explore controls return after keyboard hide', await waitFor('window.__pookoo.hudButtons().some((b) => b.action === "quality")', 5000));

    // --- Launch / flight HUD -----------------------------------------------
    await clickHud('launch');
    check('engine launch key enters flight mode', await evaluate('window.__pookoo.getUiState().flightMode') === true);
    await waitFor('window.__pookoo.hudButtons().some((b) => b.action === "stage")', 4000);
    check('flight console exposes a stage key', !!(await findHud('stage')));
    check('flight HUD exposes the abort key', !!(await findHud('abort')));
    await key(' ', 'Space', 32);
    check('Space ignites the first stage', await waitFor('window.__pookoo.flight.launched === true', 3000));
    await clickHud('stage');
    check('engine stage key jettisons the boosters', await waitFor('window.__pookoo.flight.parts.boosters.attached === false', 3000));
    await clickHud('abort');
    check('engine abort key returns to the pad', await evaluate('window.__pookoo.getUiState().flightMode') === false);
    check('explore launch key returns after abort', await waitFor('window.__pookoo.hudButtons().some((b) => b.action === "launch")', 5000));

    // --- Orbit control via engine HUD --------------------------------------
    await clickHud('scene-orbit');
    await waitFor('window.__pookoo.getInfo().scene === "orbit"', 12000);
    await waitFor('window.__pookoo.hudButtons().some((b) => b.action === "orbit-pilot")', 5000);
    await clickHud('orbit-pilot');
    check('engine pilot key enters orbit control', await evaluate('window.__pookoo.getUiState().orbitControlMode') === true);
    await waitFor('window.__pookoo.hudButtons().some((b) => b.action === "orbit-map")', 4000);
    check('orbit console exposes engine burn and exit keys', !!(await findHud('orbit-burn')) && !!(await findHud('orbit-exit')));
    await clickHud('orbit-map');
    check('engine orbit-map key opens the map', await waitFor('window.__pookoo.orbit.mapView === true', 4000));
    await clickHud('orbit-map');
    check('engine orbit-map key restores the pod view', await waitFor('window.__pookoo.orbit.mapView === false', 4000));
    await clickHud('orbit-burn');
    check('engine engine key ignites RP-01', await waitFor('window.__pookoo.orbit.engineOn === true', 4000));
    await clickHud('orbit-burn');
    check('engine engine key cuts RP-01', await waitFor('window.__pookoo.orbit.engineOn === false', 4000));
    await clickHud('orbit-exit');
    check('engine exit key leaves orbit control', await evaluate('window.__pookoo.getUiState().orbitControlMode') === false);
    await shot('03_orbit_explore');

    // --- Full ascent result through the engine dialog ----------------------
    await clickHud('scene-meridian');
    await waitFor('window.__pookoo.getInfo().scene === "meridian"', 12000);
    await waitFor('window.__pookoo.hudButtons().some((b) => b.action === "launch")', 5000);
    await clickHud('launch');
    await waitFor('window.__pookoo.getUiState().flightMode === true', 3000);
    const ascent = await evaluate(`(() => {
      const p = window.__pookoo; const f = p.flight;
      p.engine.setPaused(true);
      const dt = 1 / 60; let t = p.scene.time; let boosters = false, core = false;
      f.stage();
      for (let i = 0; i < 60 * 220 && !f.spaceReached && !f.crashed; i++) {
        if (!boosters && f.missionTime >= 70) { f.stage(); boosters = true; }
        if (!core && f.missionTime >= 120) { f.stage(); core = true; }
        t += dt; p.scene.time = t; f.update(dt, t);
      }
      return { space: f.spaceReached, crashed: f.crashed };
    })()`);
    check('fast-forwarded ascent reaches space', ascent.space === true && ascent.crashed === false, JSON.stringify(ascent));
    check('engine result dialog opens', await waitFor('window.__pookoo.getUiState().resultOpen === true', 4000));
    await waitFor('window.__pookoo.hudButtons().some((b) => b.action === "continue-flight")', 3000);
    check('engine result offers continue and pad keys', !!(await findHud('continue-flight')) && !!(await findHud('return-to-pad')));
    await shot('04_result');
    await clickHud('continue-flight');
    check('engine continue key dismisses the result', await evaluate('window.__pookoo.getUiState().resultOpen') === false);
    await clickHud('abort');
    check('engine abort after result returns to Meridian', await waitFor('window.__pookoo.getUiState().flightMode === false', 3000));

    // --- HiDPI texture resolution -------------------------------------------
    // The HUD must be painted at the canvas backing-store resolution. At DPR 2
    // the old 1.5x/2.4MP cap produced an upscaled bitmap and visibly soft text.
    await send('Emulation.setDeviceMetricsOverride', { width, height, deviceScaleFactor: 2, mobile: false, screenWidth: width, screenHeight: height });
    // CDP changes the emulated DPR without a window resize on its own; a real
    // display change delivers one, so trigger the same path here.
    await evaluate('window.dispatchEvent(new Event("resize"))');
    const hidpiMatched = await waitFor(`(() => {
      const p = window.__pookoo; const info = p.getInfo(); const ui = p.getUiState();
      return info.size.outputWidth === ${width * 2} && info.size.outputHeight === ${height * 2} &&
        ui.hudTextureWidth === info.size.outputWidth && ui.hudTextureHeight === info.size.outputHeight;
    })()`, 6000);
    const hidpiState = await evaluate(`(() => {
      const p = window.__pookoo; const info = p.getInfo(); const ui = p.getUiState();
      return { output: [info.size.outputWidth, info.size.outputHeight], hud: [ui.hudTextureWidth, ui.hudTextureHeight], pixelScale: ui.hudPixelScale };
    })()`);
    check('HUD bitmap is painted at the device-pixel resolution', hidpiMatched, JSON.stringify(hidpiState));
    await send('Emulation.setDeviceMetricsOverride', { width, height, deviceScaleFactor: 1, mobile: false, screenWidth: width, screenHeight: height });
    await evaluate('window.dispatchEvent(new Event("resize"))');
    await waitFor('window.__pookoo.getUiState().hudTextureWidth === window.__pookoo.getInfo().size.outputWidth', 6000);

    check('no console errors during HUD interaction', pageErrors.length === 0, pageErrors.slice(0, 3).join(' | '));
    await sleep(1200);
    console.log('   · engine fps: ' + (await evaluate('window.__pookoo.getInfo().fps')).toFixed(1));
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
