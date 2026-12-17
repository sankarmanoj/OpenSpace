#!/usr/bin/env node
// Generic Pookoo browser probe: loads a URL in headless Chrome, waits for
// window.__pookoo.ready, prints page diagnostics, optionally evaluates JS and
// saves a screenshot. Node 22+ (built-in WebSocket).
//
// Usage:
//   node tools/cdp_pookoo.mjs --url http://127.0.0.1:8080/ --out test/hero.png --wait 3000
//   node tools/cdp_pookoo.mjs --url ... --eval "pookoo.setCamera('tower')" --wait 1500

import { spawn } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import os from 'node:os';

const CHROME = process.env.CHROME || '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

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
const url = args.url || 'http://127.0.0.1:8080/';
const width = parseInt(args.width || '1440', 10);
const height = parseInt(args.height || '900', 10);
const dpr = parseFloat(args.dpr || '1');
const wait = parseInt(args.wait || '1800', 10);
const out = args.out ? path.resolve(String(args.out)) : null;
const screenshot = args.screenshot !== 'false' && args.screenshot !== false;
const verbose = !!args.verbose;
const timeout = parseInt(args.timeout || '60000', 10);
const chromePath = args.chrome || CHROME;

const port = 9600 + Math.floor(Math.random() * 300);
const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'pookoo-chrome-'));
const logs = [];
let pageErrors = 0;

const chromeArgs = [
  '--headless=new',
  `--remote-debugging-port=${port}`,
  `--user-data-dir=${profile}`,
  `--window-size=${width},${height}`,
  '--no-first-run', '--no-default-browser-check', '--no-sandbox', '--disable-gpu-sandbox',
  '--enable-unsafe-webgpu', '--enable-features=Vulkan,WebGPU', '--use-angle=metal',
  '--ignore-gpu-blocklist', '--hide-scrollbars', '--mute-audio',
  '--autoplay-policy=no-user-gesture-required',
  '--disable-background-timer-throttling', '--disable-backgrounding-occluded-windows',
  '--disable-renderer-backgrounding',
  'about:blank',
];
const chrome = spawn(chromePath, chromeArgs, { stdio: ['ignore', 'ignore', 'pipe'] });
let chromeErr = '';
chrome.stderr.on('data', (d) => {
  chromeErr += d.toString();
  if (chromeErr.length > 12000) chromeErr = chromeErr.slice(-12000);
});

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

function logLine(text) {
  const line = String(text);
  if (logs.length < 200) logs.push(line);
  if (logs.length <= 70 && (verbose || /error|exception|wgsl|pookoo|warn/i.test(line))) console.log('  [page] ' + line);
}

function close() {
  try { chrome.kill('SIGKILL'); } catch (_) {}
  try { fs.rmSync(profile, { recursive: true, force: true }); } catch (_) {}
}

async function main() {
  const page = await waitForDevtools();
  const ws = new WebSocket(page.webSocketDebuggerUrl);
  await new Promise((resolve, reject) => {
    ws.addEventListener('open', resolve, { once: true });
    ws.addEventListener('error', () => reject(new Error('websocket error')), { once: true });
  });
  let seq = 0;
  const pending = new Map();
  let loadResolve = null;
  let loaded = false;
  ws.addEventListener('message', (ev) => {
    let msg;
    try { msg = JSON.parse(typeof ev.data === 'string' ? ev.data : ev.data.toString()); } catch (_) { return; }
    if (msg.id) {
      const p = pending.get(msg.id);
      if (!p) return;
      pending.delete(msg.id);
      if (msg.error) p.reject(new Error(msg.error.message || JSON.stringify(msg.error)));
      else p.resolve(msg.result || {});
    } else if (msg.method === 'Runtime.consoleAPICalled') {
      const text = (msg.params.args || []).map((a) => a.value !== undefined ? String(a.value) : (a.description || a.type)).join(' ');
      if (msg.params.type === 'error') pageErrors++;
      logLine(`${msg.params.type}: ${text}`);
    } else if (msg.method === 'Runtime.exceptionThrown') {
      pageErrors++;
      const d = msg.params.exceptionDetails;
      logLine('exception: ' + (d.exception?.description || d.text || JSON.stringify(d)));
    } else if (msg.method === 'Log.entryAdded') {
      const e = msg.params.entry;
      if (e.level === 'error') pageErrors++;
      logLine(`log/${e.level}: ${e.text} ${e.url || ''}`);
    } else if (msg.method === 'Page.loadEventFired') {
      loaded = true;
      if (loadResolve) loadResolve();
    }
  });
  const send = (method, params = {}) => new Promise((resolve, reject) => {
    const id = ++seq;
    pending.set(id, { resolve, reject });
    ws.send(JSON.stringify({ id, method, params }));
  });
  const evaluate = async (expression, awaitPromise = true) => {
    const r = await send('Runtime.evaluate', { expression, returnByValue: true, awaitPromise });
    if (r.exceptionDetails) throw new Error('evaluate failed: ' + (r.exceptionDetails.exception?.description || r.exceptionDetails.text));
    return r.result?.value;
  };

  await send('Page.enable');
  await send('Runtime.enable');
  await send('Log.enable');
  await send('Emulation.setDeviceMetricsOverride', {
    width, height, deviceScaleFactor: dpr, mobile: false, screenWidth: width, screenHeight: height,
  });
  await send('Page.navigate', { url });
  if (!loaded) await Promise.race([new Promise((res) => { loadResolve = res; }), sleep(12000)]);

  const deadline = Date.now() + timeout;
  let state = null;
  while (Date.now() < deadline) {
    try {
      state = await evaluate(`(() => {
        const p = window.__pookoo;
        return {
          hook: !!p, ready: !!(p && p.ready), error: p && p.error ? String(p.error) : null,
          hasEngine: !!(p && p.engine),
          errorScreen: document.getElementById('errorScreen') ? !document.getElementById('errorScreen').classList.contains('hidden') : false,
          errorText: document.getElementById('errorMessage') ? document.getElementById('errorMessage').textContent : '',
          loaderHidden: document.getElementById('loader') ? document.getElementById('loader').classList.contains('hidden') : false,
        };
      })()`);
    } catch (e) { state = { hook: false, error: String(e) }; }
    if (state?.error || state?.errorScreen) break;
    if (state?.ready) break;
    await sleep(250);
  }
  console.log('State: ' + JSON.stringify(state));
  if (!state || (!state.ready && !state.error && !state.errorScreen)) {
    console.error('Timed out waiting for Pookoo.');
    if (chromeErr) console.error(chromeErr.slice(-3000));
    close(); process.exitCode = 2; return;
  }
  if (state.error || state.errorScreen) {
    console.error('PAGE ERROR: ' + (state.error || state.errorText));
    if (out) {
      const shot = await send('Page.captureScreenshot', { format: 'png', fromSurface: true });
      fs.mkdirSync(path.dirname(out), { recursive: true });
      fs.writeFileSync(out, Buffer.from(shot.data, 'base64'));
    }
    close(); process.exitCode = 3; return;
  }

  if (args.eval) {
    try {
      const r = await evaluate(String(args.eval));
      console.log('Eval: ' + JSON.stringify(r));
    } catch (e) { console.error('Eval failed: ' + e.message); }
  }
  if (args['eval-file']) {
    const code = fs.readFileSync(String(args['eval-file']), 'utf8');
    try {
      const r = await evaluate(code);
      console.log('EvalFile: ' + JSON.stringify(r));
    } catch (e) { console.error('EvalFile failed: ' + e.message); }
  }
  if (args.hud === '0') {
    await evaluate(`(() => { const el = document.querySelector('.hud'); if (el) el.style.display='none'; return true; })()`);
  }
  await sleep(wait);
  const info = await evaluate(`(() => { const p = window.__pookoo; return p && p.engine ? p.engine.getInfo() : null; })()`);
  console.log('Engine: ' + JSON.stringify(info));
  if (screenshot) {
    const shot = await send('Page.captureScreenshot', { format: 'png', fromSurface: true });
    if (out) {
      fs.mkdirSync(path.dirname(out), { recursive: true });
      fs.writeFileSync(out, Buffer.from(shot.data, 'base64'));
      console.log('Saved ' + out + ' (' + (fs.statSync(out).size / 1024).toFixed(0) + ' KB)');
    } else {
      console.log('Screenshot captured (' + shot.data.length + ' base64 chars); use --out to save.');
    }
  }
  const interesting = logs.filter((l) => /error|exception|warn/i.test(l));
  console.log('Page errors: ' + pageErrors + ', logged lines: ' + logs.length);
  for (const l of interesting.slice(0, 20)) console.log('  ' + l);
  ws.close();
  close();
  process.exitCode = pageErrors ? 4 : 0;
}

main().catch((e) => {
  console.error(e.stack || e.message || e);
  close();
  process.exit(1);
});
