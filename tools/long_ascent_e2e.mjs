#!/usr/bin/env node
// End-to-end interactions for Long Ascent: Meridian Launch Complex over the Chrome DevTools
// Protocol. Verifies camera presets, quality switching, pause, HUD hide/show,
// keyboard shortcuts, drag orbit and wheel zoom with real input events.
//
// Usage: node tools/long_ascent_e2e.mjs [url] [--shots dir]

import { spawn } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import os from 'node:os';

const CHROME = process.env.CHROME || '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
const args = process.argv.slice(2);
const urlArg = args.find((a) => !a.startsWith('--')) || 'http://127.0.0.1:8080/';
const shotsIdx = args.indexOf('--shots');
const shotsDir = shotsIdx >= 0 ? path.resolve(args[shotsIdx + 1] || 'test/e2e') : null;
const width = 1440, height = 900;
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

const port = 9800 + Math.floor(Math.random() * 100);
const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'long-ascent-e2e-'));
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
  const findHud = async (action, param = -1) => evaluate(
    `(() => { const b = window.__pookoo.hudButtons().find((x) => x.action === ${JSON.stringify(action)} && (${param} < 0 || x.param === ${param})); return b ? { x: b.x + b.w / 2, y: b.y + b.h / 2, w: b.w, h: b.h } : null; })()`
  );
  const waitHud = async (action, param = -1, timeout = 5000) => {
    const end = Date.now() + timeout;
    let b = null;
    while (Date.now() < end) {
      b = await findHud(action, param);
      if (b && b.w > 0 && b.h > 0) return b;
      await sleep(50);
    }
    const all = await evaluate('window.__pookoo.hudButtons().map((b) => b.action)');
    throw new Error('HUD button not available: ' + action + ' ' + param + ' (have ' + JSON.stringify(Array.from(new Set(all))) + ', state ' + JSON.stringify(await evaluate('window.__pookoo.getUiState()')) + ')');
  };
  const clickHud = async (action, param = -1) => {
    const b = await waitHud(action, param);
    await send('Input.dispatchMouseEvent', { type: 'mousePressed', x: b.x, y: b.y, button: 'left', buttons: 1, clickCount: 1 });
    await send('Input.dispatchMouseEvent', { type: 'mouseReleased', x: b.x, y: b.y, button: 'left', buttons: 0, clickCount: 1 });
    await sleep(120);
  };
  const key = async (keyName, code, vk) => {
    await send('Input.dispatchKeyEvent', { type: 'keyDown', key: keyName, code, windowsVirtualKeyCode: vk, nativeVirtualKeyCode: vk });
    await send('Input.dispatchKeyEvent', { type: 'keyUp', key: keyName, code, windowsVirtualKeyCode: vk, nativeVirtualKeyCode: vk });
  };
  const fpsNow = async (tag) => { const f = await evaluate('window.__pookoo.getInfo().fps'); console.log(`   · fps@${tag}: ${Number(f).toFixed(1)}`); return Number(f); };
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
    await sleep(700);
    const init = await evaluate(`({ info: window.__pookoo.getInfo(), ui: window.__pookoo.getUiState(), tabs: window.__pookoo.presets.map((p) => p.id), buttons: window.__pookoo.hudButtons() })`);
    check('five camera presets exist', init.tabs.join(',') === 'hero,launch,tower,complex,coast', init.tabs.join(', '));
    check('initial preset is hero', await evaluate('window.__pookoo.getCamera().preset') === 'hero');
    check('HUD is visible and interactive', init.buttons.some((b) => b.action === 'launch') && init.ui.hudHidden === false);
    check('auto drift is on by default', init.ui.autoCamera === true);
    check('renderer reports no console errors', pageErrors.length === 0, pageErrors.slice(0, 2).join(' | '));
    await fpsNow('initial');
    await shot('01_hero');

    // --- Camera preset via real click + transition --------------------------
    await clickHud('camera-preset', 1);
    await sleep(2600);
    const camLaunch = await evaluate('window.__pookoo.getCamera()');
    check('Launch preset button moves the camera', camLaunch.preset === 'launch' && Math.abs(camLaunch.position[0] + 46) < 3, JSON.stringify(camLaunch.position.map((v) => +v.toFixed(1))));
    check('preset copy is available to the scene card', await evaluate('window.__pookoo.presets.find((p) => p.id === "launch").title') === 'Nine Engines');
    check('active camera update is reflected in UI state', await evaluate('window.__pookoo.getUiState().preset') === 'launch');
    await fpsNow('after launch preset');
    await shot('02_launch');

    // --- Auto drift toggle --------------------------------------------------
    await clickHud('auto');
    await sleep(700);
    check('auto drift chip toggles off', await evaluate('window.__pookoo.getUiState().autoCamera') === false);
    const beforeIdle = await evaluate('window.__pookoo.getCamera().position');
    await sleep(1000);
    const afterIdle = await evaluate('window.__pookoo.getCamera().position');
    const idleDrift = Math.hypot(afterIdle[0] - beforeIdle[0], afterIdle[1] - beforeIdle[1], afterIdle[2] - beforeIdle[2]);
    check('camera holds still with drift off', idleDrift < 0.06, idleDrift.toFixed(3) + ' m drift');

    // --- Mouse drag orbit ---------------------------------------------------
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
    check('pointer drag orbits the camera', dragDist > 1.0, dragDist.toFixed(1) + ' m');

    // --- Wheel zoom ---------------------------------------------------------
    const beforeWheel = await evaluate('window.__pookoo.getCamera().position');
    await send('Input.dispatchMouseEvent', { type: 'mouseWheel', x: 800, y: 430, deltaX: 0, deltaY: -420 });
    await sleep(400);
    const afterWheel = await evaluate('window.__pookoo.getCamera().position');
    const wheelDist = Math.hypot(afterWheel[0] - beforeWheel[0], afterWheel[1] - beforeWheel[1], afterWheel[2] - beforeWheel[2]);
    check('wheel zooms the camera', wheelDist > 0.5, wheelDist.toFixed(1) + ' m');

    await fpsNow('after drag+wheel');

    // --- Reset view ---------------------------------------------------------
    await clickHud('camera-preset', 0);
    await sleep(2400);
    check('clicking a camera tab returns to its framing', await evaluate('window.__pookoo.getCamera().preset') === 'hero');

    // --- Pause / hold -------------------------------------------------------
    await clickHud('pause');
    await sleep(200);
    check('pause sets paused UI state', await evaluate('window.__pookoo.getUiState().paused') === true);
    const t1 = await evaluate('window.__pookoo.scene.time');
    await sleep(700);
    const t2 = await evaluate('window.__pookoo.scene.time');
    check('scene time stops while held', Math.abs(t2 - t1) < 0.02, `${(t2 - t1).toFixed(3)} s`);
    await clickHud('pause');
    await sleep(500);
    check('resume returns to live', await evaluate('window.__pookoo.getUiState().paused') === false);
    const t3 = await evaluate('window.__pookoo.scene.time');
    await sleep(600);
    const t4 = await evaluate('window.__pookoo.scene.time');
    check('scene time advances after resume', t4 - t3 > 0.3, `${(t4 - t3).toFixed(2)} s`);

    // --- Focus loss keeps the simulation moving ----------------------------
    await evaluate('window.dispatchEvent(new Event("blur"))');
    await sleep(150);
    check('blurring stops rendering without pausing',
      await evaluate('window.__pookoo.getUiState().rendering') === false &&
      await evaluate('window.__pookoo.getUiState().paused') === false);
    const t5 = await evaluate('window.__pookoo.scene.time');
    await sleep(700);
    const t6 = await evaluate('window.__pookoo.scene.time');
    check('scene time advances while the window is unfocused', t6 - t5 > 0.4,
      `${(t6 - t5).toFixed(2)} s`);
    await evaluate('window.dispatchEvent(new Event("focus"))');
    await sleep(150);
    check('focus returns rendering to active',
      await evaluate('window.__pookoo.getUiState().rendering') === true);
    const t7 = await evaluate('window.__pookoo.scene.time');
    await sleep(600);
    const t8 = await evaluate('window.__pookoo.scene.time');
    check('scene time advances again after focus', t8 - t7 > 0.3,
      `${(t8 - t7).toFixed(2)} s`);

    await fpsNow('after pause/resume');

    // --- Keyboard shortcuts -------------------------------------------------
    await key('h', 'KeyH', 72);
    await sleep(250);
    check('H hides the interface', await evaluate('window.__pookoo.getUiState().hudHidden') === true);
    const restoreVisible = await waitFor('window.__pookoo.hudButtons().some((b) => b.action === "restore")', 3000);
    check('restore button appears when HUD is hidden', restoreVisible);
    await shot('03_hud_hidden');
    await clickHud('restore');
    await sleep(200);
    check('restore button brings HUD back', await evaluate('window.__pookoo.getUiState().hudHidden') === false);
    await key('3', 'Digit3', 51);
    await sleep(2400);
    check('number key 3 switches to Tower', await evaluate('window.__pookoo.getCamera().preset') === 'tower');
    await fpsNow('at tower');
    await shot('04_tower');

    // --- Quality cycling ----------------------------------------------------
    const q0 = await evaluate('window.__pookoo.getInfo().quality');
    const expected = { high: 'balanced', balanced: 'performance', performance: 'cinematic', cinematic: 'high' };
    await clickHud('quality');
    await waitFor(`window.__pookoo.getInfo().quality === '${expected[q0]}'`, 8000);
    await sleep(300);
    const q1 = await evaluate('window.__pookoo.getInfo().quality');
    check('graphics quality chip cycles preset', q1 === expected[q0], `${q0} → ${q1}`);
    check('quality switch updates UI state', await evaluate(`window.__pookoo.getUiState().quality === '${q1}'`));
    await fpsNow('after balanced switch');
    // Return to High using the public hook so the rest of the run stays fast.
    await evaluate('window.__pookoo.setQuality("high")');
    await sleep(2200);
    check('restored High quality', await evaluate('window.__pookoo.getInfo().quality') === 'high');
    await fpsNow('after restoring High');
    const perf = await evaluate(`(() => { const i = window.__pookoo.getInfo(); return { fps: i.fps, size: i.size, triangles: i.triangles, draws: i.draws }; })()`);
    check('render loop is running at interactive rate', perf.fps > 40, `${perf.fps.toFixed(1)} fps`);

    // --- Final screenshot and diagnostics ----------------------------------
    await clickHud('camera-preset', 0);
    await sleep(2400);
    await fpsNow('final hero');
    await shot('05_final_hero');
    check('no console errors during interaction', pageErrors.length === 0, pageErrors.slice(0, 3).join(' | '));

    console.log('Info:', JSON.stringify(init.info));
    console.log('Performance:', JSON.stringify(perf));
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
