#!/usr/bin/env node
// Drives a headless Chrome over the DevTools protocol to screenshot a running
// Aether Drift build at chosen timeline positions.
//
// Example:
//   node tools/cdp_shots.mjs --url http://127.0.0.1:8765/ --times 2,8,15 --out test/shots --raw

import { spawn } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import os from 'node:os';

const CHROME = process.env.CHROME || '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';

function parseArgs(argv) {
  const out = {};
  for (let i = 2; i < argv.length; i++) {
    const a = argv[i];
    if (!a.startsWith('--')) continue;
    const key = a.slice(2);
    const next = argv[i + 1];
    if (next === undefined || next.startsWith('--')) out[key] = true;
    else { out[key] = next; i++; }
  }
  return out;
}

const args = parseArgs(process.argv);
const url = args.url || 'http://127.0.0.1:8765/';
const width = parseInt(args.width || '1440', 10);
const height = parseInt(args.height || '900', 10);
const dpr = parseFloat(args.dpr || '1');
const outDir = path.resolve(args.out || 'test/shots');
const prefix = args.prefix || 'shot';
const times = String(args.times || '2,8,15,25,30,40,48,52,59,61,64,67,70')
  .split(',').map((s) => parseFloat(s)).filter((n) => Number.isFinite(n));
const raw = !!args.raw;
const settleMs = parseInt(args.settle || '450', 10);
const keepOpen = !!args.keep;
const perf = args.perf ? parseInt(String(args.perf), 10) : 0;
const perfStart = args['perf-start'] ? parseFloat(String(args['perf-start'])) : 0.2;

fs.mkdirSync(outDir, { recursive: true });
const port = 9300 + Math.floor(Math.random() * 500);
const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'aether-chrome-'));
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

const chromeArgs = [
  '--headless=new',
  `--remote-debugging-port=${port}`,
  `--user-data-dir=${profile}`,
  `--window-size=${width},${height}`,
  '--no-first-run',
  '--no-default-browser-check',
  '--no-sandbox',
  '--disable-gpu-sandbox',
  '--enable-unsafe-webgpu',
  '--enable-features=Vulkan,WebGPU',
  '--use-angle=metal',
  '--ignore-gpu-blocklist',
  '--hide-scrollbars',
  '--mute-audio',
  '--autoplay-policy=no-user-gesture-required',
  '--disable-background-timer-throttling',
  '--disable-backgrounding-occluded-windows',
  '--disable-renderer-backgrounding',
  'about:blank',
];

const chrome = spawn(CHROME, chromeArgs, { stdio: ['ignore', 'ignore', 'pipe'] });
let chromeErr = '';
chrome.stderr.on('data', (d) => {
  chromeErr += d.toString();
  if (chromeErr.length > 20000) chromeErr = chromeErr.slice(-20000);
});

const logs = [];
let ws = null;
let seq = 0;
const pending = new Map();
let loadResolve = null;
let loaded = false;

function logLine(text) {
  const line = String(text);
  logs.push(line);
  if (args.verbose || /error|warn|exception|webgpu|wgsl|world|aether/i.test(line)) {
    console.log('  [page] ' + line);
  }
}

function send(method, params = {}) {
  const id = ++seq;
  return new Promise((resolve, reject) => {
    pending.set(id, { resolve, reject });
    ws.send(JSON.stringify({ id, method, params }));
  });
}

async function evaluate(expression, awaitPromise = true) {
  const r = await send('Runtime.evaluate', { expression, returnByValue: true, awaitPromise });
  if (r.exceptionDetails) {
    const d = r.exceptionDetails;
    throw new Error('evaluate failed: ' + (d.exception?.description || d.text || 'unknown'));
  }
  return r.result?.value;
}

async function waitForDevtools() {
  const deadline = Date.now() + 20000;
  while (Date.now() < deadline) {
    try {
      const r = await fetch(`http://127.0.0.1:${port}/json/list`);
      const list = await r.json();
      const page = list.find((t) => t.type === 'page');
      if (page) return page;
    } catch (_) {}
    await sleep(200);
  }
  throw new Error('Chrome DevTools endpoint never appeared');
}

function handleEvent(msg) {
  if (msg.method === 'Runtime.consoleAPICalled') {
    const p = msg.params;
    const text = (p.args || []).map((a) => {
      if (a.type === 'string') return a.value;
      if (a.value !== undefined) return String(a.value);
      return a.description || a.type;
    }).join(' ');
    logLine(`${p.type}: ${text}`);
  } else if (msg.method === 'Runtime.exceptionThrown') {
    const d = msg.params.exceptionDetails;
    logLine('exception: ' + (d.exception?.description || d.text || JSON.stringify(d)));
  } else if (msg.method === 'Log.entryAdded') {
    const e = msg.params.entry;
    logLine(`log/${e.level}: ${e.text}`);
  } else if (msg.method === 'Page.loadEventFired') {
    loaded = true;
    if (loadResolve) loadResolve();
  }
}

async function screenshot(name) {
  const r = await send('Page.captureScreenshot', { format: 'png', fromSurface: true });
  const file = path.join(outDir, name + '.png');
  fs.writeFileSync(file, Buffer.from(r.data, 'base64'));
  console.log('  saved ' + file);
}

async function main() {
  const page = await waitForDevtools();
  ws = new WebSocket(page.webSocketDebuggerUrl);
  await new Promise((resolve, reject) => {
    ws.addEventListener('open', resolve, { once: true });
    ws.addEventListener('error', (e) => reject(new Error('websocket error')), { once: true });
  });
  ws.addEventListener('message', (ev) => {
    let msg;
    try { msg = JSON.parse(typeof ev.data === 'string' ? ev.data : ev.data.toString()); } catch (_) { return; }
    if (msg.id) {
      const p = pending.get(msg.id);
      if (!p) return;
      pending.delete(msg.id);
      if (msg.error) p.reject(new Error(msg.error.message || JSON.stringify(msg.error)));
      else p.resolve(msg.result || {});
    } else {
      handleEvent(msg);
    }
  });
  await send('Page.enable');
  await send('Runtime.enable');
  await send('Log.enable');
  await send('Emulation.setDeviceMetricsOverride', {
    width, height, deviceScaleFactor: dpr, mobile: false,
    screenWidth: width, screenHeight: height,
  });
  loaded = false;
  await send('Page.navigate', { url });
  if (!loaded) {
    await Promise.race([new Promise((res) => { loadResolve = res; }), sleep(12000)]);
  }

  // Wait for the C++ side to signal readiness (or an error).
  let state = null;
  const deadline = Date.now() + 45000;
  while (Date.now() < deadline) {
    try {
      state = await evaluate(`(() => ({
        ready: document.body.classList.contains('ready'),
        errorShown: !document.getElementById('errorScreen').classList.contains('hidden'),
        error: document.getElementById('errorMessage').textContent,
        hasModule: !!(window.__aether && window.__aether.module),
        fps: (window.__aether && window.__aether.module) ? window.__aether.module._aether_get_fps() : 0
      }))()`);
    } catch (e) {
      state = { ready: false, errorShown: false, error: String(e) };
    }
    if (state.errorShown) {
      console.error('PAGE ERROR: ' + state.error);
      break;
    }
    if (state.ready) break;
    await sleep(250);
  }
  if (!state || (!state.ready && !state.errorShown)) {
    console.error('Timed out waiting for the app. Last state: ' + JSON.stringify(state));
    if (args.verbose) console.error(chromeErr.slice(-4000));
    process.exitCode = 2;
    return;
  }
  if (!state.ready) {
    await screenshot(prefix + '_error');
    process.exitCode = 3;
    return;
  }

  console.log('App ready. FPS so far: ' + (state.fps || 0).toFixed(1));
  await sleep(2000);
  if (!raw) {
    await screenshot(prefix + '_hud');
  } else {
    await evaluate(`(() => {
      const st = document.createElement('style');
      st.id = 'hide-ui-for-raw-shots';
      st.textContent = '.hud,.hint,.toast,.atmosphere{display:none!important}';
      document.head.appendChild(st);
      return true;
    })()`);
    await sleep(150);
  }

  // Pause and seek for deterministic frames.
  await evaluate(`(() => {
    document.getElementById('playBtn').blur();
    const m = window.__aether.module;
    m._aether_set_paused(1);
    return true;
  })()`);
  for (const t of times) {
    await evaluate(`(() => {
      const m = window.__aether.module;
      m._aether_seek(${Number(t)});
      return true;
    })()`);
    await sleep(settleMs);
    const fps = await evaluate(`window.__aether.module._aether_get_fps()`);
    const file = `${prefix}_${String(t).replace('.', '_')}s`;
    console.log(`t=${t}s (fps ${Number(fps).toFixed(1)})`);
    await screenshot(file);
  }

  if (perf) {
    await evaluate(`(() => { const m = window.__aether.module; m._aether_seek(${perfStart}); m._aether_set_paused(0); return true; })()`);
    const samples = [];
    const start = Date.now();
    while (Date.now() - start < perf * 1000) {
      await sleep(500);
      samples.push(await evaluate(`(() => ({ fps: window.__aether.module._aether_get_fps(), t: window.__aether.module._aether_get_time() }))()`));
    }
    console.log('Perf samples: ' + JSON.stringify(samples));
  }

  if (args.roll) {
    const rollStart = parseFloat(args['roll-start'] || '0');
    const rollEvery = parseInt(args['roll-every'] || '500', 10);
    const rollCount = parseInt(args['roll-count'] || '8', 10);
    await evaluate(`(() => { const m = window.__aether.module; m._aether_seek(${rollStart}); m._aether_set_paused(0); return true; })()`);
    for (let i = 0; i < rollCount; i++) {
      await sleep(rollEvery);
      const info = await evaluate(`(() => { const m = window.__aether.module; return { t: m._aether_get_time(), act: m._aether_get_act(), paused: m._aether_is_paused() }; })()`);
      console.log(`roll ${i}: t=${info.t.toFixed(2)}s act=${info.act} paused=${info.paused}`);
      await screenshot(`${prefix}_roll_${String(i).padStart(2, '0')}`);
    }
  }

  console.log('--- page log summary (' + logs.length + ' entries) ---');
  const interesting = logs.filter((l) => /error|warn|exception|webgpu|wgsl|world|aether|ERROR/i.test(l));
  for (const l of interesting) console.log('  ' + l);
  if (interesting.length === 0) console.log('  (no warnings or errors)');

  if (keepOpen) {
    console.log('Browser left open on port ' + port + ' (Ctrl+C to exit).');
    await new Promise(() => {});
  }
}

try {
  await main();
} catch (err) {
  console.error('HARNESS ERROR: ' + (err && err.stack ? err.stack : err));
  if (chromeErr) console.error(chromeErr.slice(-3000));
  process.exitCode = 1;
} finally {
  try { if (ws) ws.close(); } catch (_) {}
  try { chrome.kill('SIGTERM'); } catch (_) {}
  await sleep(500);
  try { chrome.kill('SIGKILL'); } catch (_) {}
  try { fs.rmSync(profile, { recursive: true, force: true }); } catch (_) {}
}
