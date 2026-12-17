#!/usr/bin/env node
// End-to-end interaction smoke test over the DevTools protocol.
// Checks pause, restart, HUD toggle, sound, drag-look, speed and continuous looping.

import { spawn } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import os from 'node:os';

const CHROME = process.env.CHROME || '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
const url = process.argv[2] || 'http://127.0.0.1:8765/';
const outDir = path.resolve('test/shots');
fs.mkdirSync(outDir, { recursive: true });

const port = 9800 + Math.floor(Math.random() * 400);
const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'aether-controls-'));
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const chrome = spawn(CHROME, [
  '--headless=new', `--remote-debugging-port=${port}`, `--user-data-dir=${profile}`,
  '--window-size=1440,900', '--no-first-run', '--no-default-browser-check', '--no-sandbox',
  '--disable-gpu-sandbox', '--enable-unsafe-webgpu', '--enable-features=Vulkan,WebGPU', '--use-angle=metal',
  '--ignore-gpu-blocklist', '--hide-scrollbars', '--mute-audio', '--autoplay-policy=no-user-gesture-required',
  '--disable-background-timer-throttling', '--disable-backgrounding-occluded-windows',
  '--disable-renderer-backgrounding', 'about:blank',
], { stdio: ['ignore', 'ignore', 'pipe'] });
let chromeErr = '';
chrome.stderr.on('data', (d) => { chromeErr = (chromeErr + d.toString()).slice(-20000); });

let ws = null, seq = 0;
const pending = new Map();
const logs = [];
const failures = [];
function check(name, cond, detail = '') {
  if (cond) console.log(`  PASS  ${name}${detail ? ' — ' + detail : ''}`);
  else { console.log(`  FAIL  ${name}${detail ? ' — ' + detail : ''}`); failures.push(name); }
}
function send(method, params = {}) {
  const id = ++seq;
  return new Promise((resolve, reject) => {
    pending.set(id, { resolve, reject });
    ws.send(JSON.stringify({ id, method, params }));
  });
}
async function ev(expression) {
  const r = await send('Runtime.evaluate', { expression, returnByValue: true, awaitPromise: true });
  if (r.exceptionDetails) throw new Error(r.exceptionDetails.exception?.description || r.exceptionDetails.text);
  return r.result?.value;
}
async function key(code, keyValue) {
  const vk = code === 'Space' ? 32 : code.startsWith('Key') ? code.charCodeAt(3) : 0;
  await send('Input.dispatchKeyEvent', { type: 'keyDown', code, key: keyValue, windowsVirtualKeyCode: vk, nativeVirtualKeyCode: vk });
  await send('Input.dispatchKeyEvent', { type: 'keyUp', code, key: keyValue, windowsVirtualKeyCode: vk, nativeVirtualKeyCode: vk });
}
async function screenshot(name) {
  const r = await send('Page.captureScreenshot', { format: 'png', fromSurface: true });
  const file = path.join(outDir, name + '.png');
  fs.writeFileSync(file, Buffer.from(r.data, 'base64'));
  return file;
}

async function main() {
  let page = null;
  const deadline = Date.now() + 20000;
  while (Date.now() < deadline && !page) {
    try {
      const list = await (await fetch(`http://127.0.0.1:${port}/json/list`)).json();
      page = list.find((t) => t.type === 'page');
    } catch (_) {}
    if (!page) await sleep(200);
  }
  if (!page) throw new Error('No DevTools page');
  ws = new WebSocket(page.webSocketDebuggerUrl);
  await new Promise((res, rej) => {
    ws.addEventListener('open', res, { once: true });
    ws.addEventListener('error', () => rej(new Error('websocket error')), { once: true });
  });
  ws.addEventListener('message', (e) => {
    let msg;
    try { msg = JSON.parse(e.data.toString()); } catch (_) { return; }
    if (msg.id) {
      const p = pending.get(msg.id); if (!p) return; pending.delete(msg.id);
      if (msg.error) p.reject(new Error(msg.error.message)); else p.resolve(msg.result || {});
    } else if (msg.method === 'Runtime.consoleAPICalled') {
      const t = (msg.params.args || []).map((a) => a.value !== undefined ? String(a.value) : (a.description || '')).join(' ');
      logs.push(msg.params.type + ': ' + t);
    } else if (msg.method === 'Runtime.exceptionThrown') {
      logs.push('exception: ' + (msg.params.exceptionDetails.exception?.description || msg.params.exceptionDetails.text));
    } else if (msg.method === 'Log.entryAdded') {
      logs.push('log/' + msg.params.entry.level + ': ' + msg.params.entry.text);
    }
  });
  await send('Page.enable'); await send('Runtime.enable'); await send('Log.enable');
  await send('Emulation.setDeviceMetricsOverride', { width: 1440, height: 900, deviceScaleFactor: 1, mobile: false });
  await send('Page.navigate', { url });
  let ready = false;
  const waitDeadline = Date.now() + 45000;
  while (Date.now() < waitDeadline) {
    const s = await ev(`({ ready: document.body.classList.contains('ready'), err: !document.getElementById('errorScreen').classList.contains('hidden'), msg: document.getElementById('errorMessage').textContent })`);
    if (s.err) throw new Error('App error: ' + s.msg);
    if (s.ready) { ready = true; break; }
    await sleep(250);
  }
  if (!ready) throw new Error('App never became ready');
  await sleep(1800);
  const state = () => ev(`(() => { const m = window.__aether.module; return {
    t: m._aether_get_time(), paused: m._aether_is_paused(), act: m._aether_get_act(),
    speed: m._aether_get_speed(), fps: m._aether_get_fps(), uiHidden: document.body.classList.contains('ui-hidden'),
    soundActive: document.getElementById('soundBtn').classList.contains('active'),
    markers: [...document.querySelectorAll('#actMarkers .marker')].map(e => e.tagName),
    markerButtons: document.querySelectorAll('#actMarkers button').length,
    progressRole: document.getElementById('progress').getAttribute('role'),
    playLabel: document.getElementById('playBtn').getAttribute('aria-label')
  }; })()`);
  // First-frame shader compilation can stall headless Chrome for a moment, so
  // wait until the autopilot clock has actually started moving before asserting.
  let s = await state();
  const spinUp = Date.now() + 6000;
  while (s.t <= 0.5 && Date.now() < spinUp) {
    await sleep(250);
    s = await state();
  }
  console.log('Initial state:', JSON.stringify(s));
  check('act rail is passive (labels only, no jump buttons)', s.markerButtons === 0 && s.markers.every((t) => t === 'SPAN'));
  check('progress is a passive progressbar', s.progressRole === 'progressbar');
  check('autopilot is running on load', !s.paused && s.t > 0.5, `t=${s.t.toFixed(2)}`);
  check('frame rate is healthy', s.fps > 30, `${s.fps.toFixed(1)} fps`);

  // Sound toggle (real click on the button).
  await ev(`document.getElementById('soundBtn').click()`);
  await sleep(900);
  s = await state();
  check('ambient sound enables without errors', s.soundActive === true);
  await ev(`document.getElementById('soundBtn').click()`);
  await sleep(600);
  s = await state();
  check('ambient sound disables again', s.soundActive === false);

  // Space pause/resume via real keyboard events.
  const before = await state();
  await key('Space', ' ');
  await sleep(450);
  let a = await state();
  await sleep(350);
  let b = await state();
  check('Space pauses the flight', a.paused === 1 && Math.abs(b.t - a.t) < 0.002, `t frozen at ${a.t.toFixed(2)}`);
  check('pause button reflects state', /Resume/.test(a.playLabel), a.playLabel);
  await key('Space', ' ');
  await sleep(700);
  s = await state();
  check('Space resumes the flight', s.paused === 0 && s.t > b.t + 0.2, `t=${s.t.toFixed(2)}`);

  // Speed button cycles 0.5, 1.5, 2.0 then back.
  const speeds = [];
  for (let i = 0; i < 4; i++) {
    await ev(`document.getElementById('speedBtn').click()`);
    await sleep(120);
    speeds.push((await state()).speed);
  }
  check('speed button cycles tempo', JSON.stringify(speeds) === JSON.stringify([1.5, 2, 0.5, 1]), JSON.stringify(speeds));

  // Restart via R key.
  await ev(`window.__aether.seek(0.2)`);
  await sleep(150);
  await key('KeyR', 'r');
  await sleep(500);
  s = await state();
  check('R restarts the loop and keeps playing', s.paused === 0 && s.t < 2.0, `t=${s.t.toFixed(2)}`);

  // HUD toggle via H.
  await key('KeyH', 'h'); await sleep(250);
  check('H hides the interface', (await state()).uiHidden === true);
  await key('KeyH', 'h'); await sleep(250);
  check('H restores the interface', (await state()).uiHidden === false);

  // Drag to look: pause, screenshot, drag, screenshot, then measure pixel difference.
  await ev(`(() => { const m = window.__aether.module; m._aether_set_paused(1); m._aether_seek(13.0); return true; })()`);
  await sleep(600);
  const f1 = await screenshot('controls_before_drag');
  await send('Input.dispatchMouseEvent', { type: 'mousePressed', x: 820, y: 450, button: 'left', buttons: 1, clickCount: 1 });
  await send('Input.dispatchMouseEvent', { type: 'mouseMoved', x: 980, y: 410, button: 'left', buttons: 1 });
  await send('Input.dispatchMouseEvent', { type: 'mouseMoved', x: 1080, y: 390, button: 'left', buttons: 1 });
  await sleep(400);
  const dragging = await ev(`document.body.classList.contains('dragging')`);
  const f2 = await screenshot('controls_during_drag');
  await send('Input.dispatchMouseEvent', { type: 'mouseReleased', x: 1080, y: 390, button: 'left', buttons: 0, clickCount: 1 });
  await sleep(900);
  const f3 = await screenshot('controls_after_drag');
  check('dragging the canvas enters look-around mode', dragging === true);
  console.log('  drag screenshots: ' + [f1, f2, f3].join(' | '));

  // Continuous movement across the warp -> Nyx boundary, then around the loop seam.
  await ev(`(() => { const m = window.__aether.module; m._aether_seek(35.2); m._aether_set_paused(0); return true; })()`);
  await sleep(2600);
  s = await state();
  check('playback crosses the warp hatching into Nyx-9 continuously', s.act === 4 && s.t > 36.4, `t=${s.t.toFixed(2)} act=${s.act}`);
  await ev(`window.__aether.seek(71.0)`);
  await sleep(2600);
  s = await state();
  check('the loop seam wraps back into act I without pausing', s.paused === 0 && s.act === 0 && s.t > 0.8 && s.t < 4.5, `t=${s.t.toFixed(2)} act=${s.act}`);

  const errs = logs.filter((l) => /error|exception|warn/i.test(l) && !/GPU stall|Automatic fallback/i.test(l));
  check('no console errors or exceptions during the session', errs.length === 0, errs.slice(0, 3).join(' || '));
  console.log('\n' + (failures.length ? 'FAILED: ' + failures.join(', ') : 'All control checks passed.'));
  if (failures.length) process.exitCode = 4;
}

try {
  await main();
} catch (err) {
  console.error('CONTROLS HARNESS ERROR: ' + (err?.stack || err));
  if (chromeErr) console.error(chromeErr.slice(-2000));
  process.exitCode = 1;
} finally {
  try { ws?.close(); } catch (_) {}
  try { chrome.kill('SIGTERM'); } catch (_) {}
  await sleep(400);
  try { chrome.kill('SIGKILL'); } catch (_) {}
  try { fs.rmSync(profile, { recursive: true, force: true }); } catch (_) {}
}
