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
    check('brand and document title follow the scene', orbit.brand === 'Rocket Pod · Nerid Orbit' && /Rocket Pod in Orbit/.test(orbit.documentTitle), orbit.documentTitle);
    check('Meridian launch entry retires in orbit', !orbit.launchVisible);
    check('orbit camera tabs replace Meridian tabs', orbit.orbitTabsVisible && !orbit.cameraTabsVisible);
    check('five orbit presets exist in order', orbit.orbitTabs.join(',') === 'orbit,limb,pod,planet,terminator', orbit.orbitTabs.join(','));
    check('orbit hook presets mirror the scene', orbit.presets.join(',') === 'orbit,limb,pod,planet,terminator', orbit.presets.join(','));
    check('orbit body class is applied', orbit.sceneClass);
    check('orbit hero camera sits above Nerid', Math.abs(orbit.camera.position[1] - 120008.65) < 2.0, orbit.camera.position.map((v) => +v.toFixed(1)).join(','));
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

    await key('3', 'Digit3', 51);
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
