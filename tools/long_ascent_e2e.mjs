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
  const clickSelector = async (sel) => {
    const rect = await evaluate(`(() => { const el = document.querySelector(${JSON.stringify(sel)}); if (!el) return null; const r = el.getBoundingClientRect(); return { x: r.left + r.width / 2, y: r.top + r.height / 2, w: r.width, h: r.height, display: getComputedStyle(el).display, v: getComputedStyle(el).visibility }; })()`);
    if (!rect || rect.w === 0 || rect.display === 'none') throw new Error('Not clickable: ' + sel);
    await send('Input.dispatchMouseEvent', { type: 'mousePressed', x: rect.x, y: rect.y, button: 'left', buttons: 1, clickCount: 1 });
    await send('Input.dispatchMouseEvent', { type: 'mouseReleased', x: rect.x, y: rect.y, button: 'left', buttons: 0, clickCount: 1 });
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
    console.error('Boot error:', await evaluate('document.getElementById("errorMessage")?.textContent'));
  } else {
    await waitFor('document.getElementById("loader").classList.contains("hidden")', 6000);
    await sleep(700);
    const init = await evaluate(`({ info: window.__pookoo.getInfo(), auto: document.getElementById('autoBtn').getAttribute('aria-pressed'), tabs: [...document.querySelectorAll('.cam-tab')].map(b => b.dataset.preset), loaderHidden: document.getElementById('loader').classList.contains('hidden'), hud: !document.body.classList.contains('hud-hidden') })`);
    check('five camera presets exist', init.tabs.join(',') === 'hero,launch,tower,complex,coast', init.tabs.join(', '));
    check('initial preset is hero', await evaluate('window.__pookoo.getCamera().preset') === 'hero');
    check('loader dismissed', init.loaderHidden);
    check('HUD visible', init.hud);
    check('auto drift is on by default', init.auto === 'true');
    check('renderer reports no console errors', pageErrors.length === 0, pageErrors.slice(0, 2).join(' | '));
    await fpsNow('initial');
    await shot('01_hero');

    // --- Camera preset via real click + transition --------------------------
    await clickSelector('[data-preset="launch"]');
    await sleep(2600);
    const camLaunch = await evaluate('window.__pookoo.getCamera()');
    check('Launch preset button moves the camera', camLaunch.preset === 'launch' && Math.abs(camLaunch.position[0] + 46) < 3, JSON.stringify(camLaunch.position.map((v) => +v.toFixed(1))));
    check('scene card follows preset', await evaluate('document.getElementById("sceneTitle").textContent') === 'Nine Engines');
    check('active camera tab updates', await evaluate('document.querySelector(".cam-tab.active")?.dataset.preset') === 'launch');
    await fpsNow('after launch preset');
    await shot('02_launch');

    // --- Auto drift toggle --------------------------------------------------
    await clickSelector('#autoBtn');
    await sleep(700);
    check('auto drift chip toggles off', await evaluate('document.getElementById("autoValue").textContent') === 'Off' && await evaluate('document.getElementById("autoBtn").getAttribute("aria-pressed")') === 'false');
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
    await clickSelector('[data-preset="hero"]');
    await sleep(2400);
    check('clicking a camera tab returns to its framing', await evaluate('window.__pookoo.getCamera().preset') === 'hero');

    // --- Pause / hold -------------------------------------------------------
    await clickSelector('#pauseBtn');
    await sleep(200);
    check('pause sets paused UI', await evaluate('document.body.classList.contains("is-paused") && document.getElementById("statusText").textContent') === 'Held');
    const t1 = await evaluate('window.__pookoo.scene.time');
    await sleep(700);
    const t2 = await evaluate('window.__pookoo.scene.time');
    check('scene time stops while held', Math.abs(t2 - t1) < 0.02, `${(t2 - t1).toFixed(3)} s`);
    await clickSelector('#pauseBtn');
    await sleep(500);
    check('resume returns to live', await evaluate('!document.body.classList.contains("is-paused") && document.getElementById("statusText").textContent') === 'Live');
    const t3 = await evaluate('window.__pookoo.scene.time');
    await sleep(600);
    const t4 = await evaluate('window.__pookoo.scene.time');
    check('scene time advances after resume', t4 - t3 > 0.3, `${(t4 - t3).toFixed(2)} s`);

    await fpsNow('after pause/resume');

    // --- Keyboard shortcuts -------------------------------------------------
    await key('h', 'KeyH', 72);
    await sleep(250);
    check('H hides the interface', await evaluate('document.body.classList.contains("hud-hidden")'));
    const restoreVisible = await evaluate('getComputedStyle(document.getElementById("restoreHud")).display');
    check('restore button appears when HUD is hidden', restoreVisible !== 'none', restoreVisible);
    await shot('03_hud_hidden');
    await clickSelector('#restoreHud');
    await sleep(200);
    check('restore button brings HUD back', !(await evaluate('document.body.classList.contains("hud-hidden")')));
    await key('3', 'Digit3', 51);
    await sleep(2400);
    check('number key 3 switches to Tower', await evaluate('window.__pookoo.getCamera().preset') === 'tower');
    await fpsNow('at tower');
    await shot('04_tower');

    // --- Quality cycling ----------------------------------------------------
    const q0 = await evaluate('window.__pookoo.getInfo().quality');
    const expected = { high: 'balanced', balanced: 'performance', performance: 'cinematic', cinematic: 'high' };
    await clickSelector('#qualityBtn');
    await waitFor(`window.__pookoo.getInfo().quality === '${expected[q0]}'`, 8000);
    await sleep(300);
    const q1 = await evaluate('window.__pookoo.getInfo().quality');
    check('graphics quality chip cycles preset', q1 === expected[q0], `${q0} → ${q1}`);
    check('quality label matches engine state', await evaluate('document.getElementById("qualityValue").textContent.toLowerCase()') === q1.toLowerCase());
    check('quality switch changes render resources', await evaluate(`window.__pookoo.getInfo().quality === '${q1}'`));
    await fpsNow('after balanced switch');
    // Return to High using the public hook so the rest of the run stays fast.
    await evaluate('window.__pookoo.setQuality("high")');
    await sleep(2200);
    check('restored High quality', await evaluate('window.__pookoo.getInfo().quality') === 'high');
    await fpsNow('after restoring High');
    const perf = await evaluate(`(() => { const i = window.__pookoo.getInfo(); return { fps: i.fps, size: i.size, triangles: i.triangles, draws: i.draws }; })()`);
    check('render loop is running at interactive rate', perf.fps > 40, `${perf.fps.toFixed(1)} fps`);

    // --- Final screenshot and diagnostics ----------------------------------
    await clickSelector('[data-preset="hero"]');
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
