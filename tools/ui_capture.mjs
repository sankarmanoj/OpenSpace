#!/usr/bin/env node
// Screenshot helper for the Long Ascent in-engine HUD.
//
// Examples:
//   node tools/ui_capture.mjs --url http://127.0.0.1:8080/ --state explore --out docs/ui/explore.png
//   node tools/ui_capture.mjs --url http://127.0.0.1:8080/ --state flight --ignite --out docs/ui/flight.png
//   node tools/ui_capture.mjs --url http://127.0.0.1:8080/ --state orbit-control --out docs/ui/orbit-control.png
//
// Options: --width 1440 --height 900 --dpr 1 --wait 1200 --state explore|orbit|orbit-control|flight|space
//          --ignite --flight-time 8 --eval-file script.js

import { spawn } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import os from 'node:os';

const CHROME = process.env.CHROME || '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
const parseArgs = (argv) => {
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
};
const args = parseArgs(process.argv);
const url = args.url || 'http://127.0.0.1:8080/';
const width = parseInt(args.width || '1440', 10);
const height = parseInt(args.height || '900', 10);
const dpr = parseFloat(args.dpr || '1');
const mode = 'game';
const state = args.state || 'explore';
const outPath = path.resolve(args.out || 'test/ui/capture.png');
const extraWait = parseInt(args.wait || '900', 10);
const flightTime = parseFloat(args['flight-time'] || '7');
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

fs.mkdirSync(path.dirname(outPath), { recursive: true });
const port = 9500 + Math.floor(Math.random() * 300);
const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'ui-capture-'));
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

async function main() {
  let page = null;
  for (let i = 0; i < 150 && !page; i++) {
    try {
      const list = await (await fetch(`http://127.0.0.1:${port}/json/list`)).json();
      page = list.find((t) => t.type === 'page');
    } catch (_) {}
    if (!page) await sleep(150);
  }
  if (!page) throw new Error('Chrome DevTools never appeared: ' + chromeErr.slice(-1200));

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
  const waitFor = async (expr, timeout = 45000) => {
    const end = Date.now() + timeout;
    let last;
    while (Date.now() < end) {
      last = await evaluate(expr).catch((e) => ({ __err: String(e) }));
      if (last && !last.__err && last !== false) return last;
      await sleep(180);
    }
    return last;
  };


  await send('Page.enable');
  await send('Runtime.enable');
  await send('Log.enable');
  await send('Emulation.setDeviceMetricsOverride', { width, height, deviceScaleFactor: dpr, mobile: false, screenWidth: width, screenHeight: height });
  await send('Page.navigate', { url });

  const ready = await waitFor('!!(window.__pookoo && window.__pookoo.ready)', 50000);
  if (!ready) {
    const err = await evaluate('window.__pookoo && window.__pookoo.error ? String(window.__pookoo.error) : ""').catch(() => '');
    throw new Error('Game did not become ready. ' + err);
  }
  if (args['click']) {
    const parts = String(args['click']).split(',').map((v) => parseFloat(v));
    if (parts.length >= 2 && parts.every(Number.isFinite)) {
      await send('Input.dispatchMouseEvent', { type: 'mousePressed', x: parts[0], y: parts[1], button: 'left', buttons: 1, clickCount: 1 });
      await send('Input.dispatchMouseEvent', { type: 'mouseReleased', x: parts[0], y: parts[1], button: 'left', buttons: 0, clickCount: 1 });
      await sleep(350);
    }
  }
  if (state === 'orbit' || state === 'orbit-control') {
    await evaluate('window.__pookoo.setScene("orbit")');
    await waitFor('window.__pookoo.sceneId === "orbit"', 15000);
    await sleep(1200);
    if (state === 'orbit-control') {
      await evaluate('window.__pookoo.startOrbit ? window.__pookoo.startOrbit() : null');
      await waitFor('window.__pookoo.orbit && window.__pookoo.orbit.active', 8000);
      await sleep(1600);
    }
  } else if (state === 'flight' || state === 'space') {
    await evaluate('window.__pookoo.startFlight()');
    await sleep(500);
    if (args.ignite) {
      await evaluate('window.__pookoo.flight.stage()');
      const steps = Math.max(1, Math.round(flightTime / 0.05));
      // Deterministic advance: pause the real-time engine, step the flight
      // model, then leave it running so the next frame paints the new state.
      await evaluate(`(() => {
        const f = window.__pookoo.flight;
        window.__pookoo.setPaused(true);
        let t = (f.missionTime || 0);
        for (let i = 0; i < ${steps}; i++) { f.update(0.05, t); t += 0.05; }
        window.__pookoo.setPaused(false);
        return { t, alt: f.altitude, active: f.active };
      })()`);
      await sleep(600);
    }
    await sleep(1200);
  }
  if (args['eval-file']) {
    const script = fs.readFileSync(path.resolve(args['eval-file']), 'utf8');
    await evaluate(script);
    await sleep(900);
  }
  await sleep(extraWait);

  if (args.inspect) {
    try { console.log('inspect:', JSON.stringify(await evaluate(args.inspect), null, 2)); }
    catch (e) { console.log('inspect failed:', String(e)); }
  }
  const errors = await evaluate('typeof window.__uiCaptureErrors !== "undefined" ? window.__uiCaptureErrors : null').catch(() => null);
  let shot;
  if (args['full-page']) {
    const metrics = await send('Page.getLayoutMetrics');
    const content = metrics.cssContentSize || metrics.contentSize;
    shot = await send('Page.captureScreenshot', {
      format: 'png', fromSurface: true, captureBeyondViewport: true,
      clip: { x: 0, y: 0, width: Math.ceil(content.width), height: Math.ceil(content.height), scale: 1 },
    });
  } else {
    shot = await send('Page.captureScreenshot', { format: 'png', fromSurface: true });
  }
  fs.writeFileSync(outPath, Buffer.from(shot.data, 'base64'));
  console.log(`saved ${outPath} (${width}x${height}@${dpr}) mode=${mode}${mode === 'game' ? ' state=' + state : ''}`);
  if (pageErrors.length) console.log('page errors:\n  ' + pageErrors.join('\n  '));
  if (errors) console.log('capture errors:', JSON.stringify(errors));
}

main().then(() => {
  try { chrome.kill('SIGKILL'); } catch (_) {}
}).catch((err) => {
  console.error(err.stack || err.message || err);
  try { chrome.kill('SIGKILL'); } catch (_) {}
  process.exitCode = 1;
});
