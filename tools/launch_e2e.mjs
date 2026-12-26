#!/usr/bin/env node
// End-to-end checks for the manual launch mode over the Chrome DevTools
// Protocol: launch control, KSP-style keys, throttle, SAS, staging and reset.
//
// Usage: node tools/launch_e2e.mjs [url] [--shots dir]

import { spawn } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import os from 'node:os';

const CHROME = process.env.CHROME || '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
const args = process.argv.slice(2);
const urlArg = args.find((a) => !a.startsWith('--')) || 'http://127.0.0.1:8080/';
const shotsIdx = args.indexOf('--shots');
const shotsDir = shotsIdx >= 0 ? path.resolve(args[shotsIdx + 1] || 'test/launch') : null;
const width = 1440, height = 900;
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

const port = 9800 + Math.floor(Math.random() * 100);
const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'long-ascent-launch-'));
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
      if (!/favicon\.ico/.test(msg.params.entry.text)) pageErrors.push(msg.params.entry.text);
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
      await sleep(60);
    }
    const all = await evaluate('window.__pookoo.hudButtons().map((b) => b.action)');
    throw new Error('HUD button unavailable: ' + action + ' ' + param + ' (have ' + JSON.stringify(Array.from(new Set(all))) + ')');
  };
  const clickHud = async (action, param = -1) => {
    const b = await waitHud(action, param);
    await send('Input.dispatchMouseEvent', { type: 'mousePressed', x: b.x, y: b.y, button: 'left', buttons: 1, clickCount: 1 });
    await send('Input.dispatchMouseEvent', { type: 'mouseReleased', x: b.x, y: b.y, button: 'left', buttons: 0, clickCount: 1 });
    await sleep(140);
  };
  const dragScene = async (x0, y0, x1, y1) => {
    await send('Input.dispatchMouseEvent', { type: 'mousePressed', x: x0, y: y0, button: 'left', buttons: 1, clickCount: 1 });
    for (let i = 1; i <= 8; i++) {
      await send('Input.dispatchMouseEvent', { type: 'mouseMoved', x: x0 + (x1 - x0) * i / 8, y: y0 + (y1 - y0) * i / 8, button: 'left', buttons: 1 });
      await sleep(20);
    }
    await send('Input.dispatchMouseEvent', { type: 'mouseReleased', x: x1, y: y1, button: 'left', buttons: 0, clickCount: 1 });
    await sleep(250);
  };
  const keyDown = (keyName, code, vk, modifiers = 0) => send('Input.dispatchKeyEvent', {
    type: 'keyDown', key: keyName, code, windowsVirtualKeyCode: vk, nativeVirtualKeyCode: vk, modifiers,
  });
  const keyUp = (keyName, code, vk, modifiers = 0) => send('Input.dispatchKeyEvent', {
    type: 'keyUp', key: keyName, code, windowsVirtualKeyCode: vk, nativeVirtualKeyCode: vk, modifiers,
  });
  const key = async (keyName, code, vk) => { await keyDown(keyName, code, vk); await keyUp(keyName, code, vk); };
  const shot = async (name) => {
    if (!shotsDir) return;
    fs.mkdirSync(shotsDir, { recursive: true });
    const r = await send('Page.captureScreenshot', { format: 'png', fromSurface: true });
    fs.writeFileSync(path.join(shotsDir, name + '.png'), Buffer.from(r.data, 'base64'));
  };
  const state = () => evaluate('window.__pookoo.getFlightState()');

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
    const pad = await evaluate('({ ui: window.__pookoo.getUiState(), buttons: window.__pookoo.hudButtons().map((b) => b.action) })');
    check('launch button is visible on the pad', pad.buttons.includes('launch') && pad.ui.flightMode === false);

    // --- Enter launch control -------------------------------------------------
    await clickHud('launch');
    check('launch button enters flight mode', await waitFor('window.__pookoo.getUiState().flightMode === true', 3000));
    await waitFor('window.__pookoo.hudButtons().some((b) => b.action === "stage")', 3000);
    check('flight HUD exposes the launch controls', !!(await findHud('stage')) && !!(await findHud('abort')));
    const padState = await evaluate('window.__pookoo.getFlightState()');
    check('staging stack reports ideal delta-v', padState.deltaVTotal > 0, String(padState.deltaVTotal));
    check('g-force readout is active on the pad', padState.gForce >= 0.9, String(padState.gForce));
    check('rocket waits for the first stage', await evaluate('window.__pookoo.flight.launched === false && window.__pookoo.flight.armed === true'));
    check('pre-ignition stage prompt is shown', padState.stage.number === 1 && padState.stage.total === 3, JSON.stringify(padState.stage));
    check('launch control does not ignite by itself', await evaluate('window.__pookoo.flight.launched === false'));

    // --- Full 360-degree flight camera orbit ----------------------------------
    const cameraAzimuth = () => evaluate(`(() => {
      const c = window.__pookoo.getCamera();
      return Math.atan2(c.position[0] - c.target[0], c.position[2] - c.target[2]);
    })()`);
    const wrapAngle = (v) => Math.atan2(Math.sin(v), Math.cos(v));
    const cameraStart = await cameraAzimuth();
    await dragScene(800, 400, 300, 400);
    const cameraAfterOne = await cameraAzimuth();
    await dragScene(800, 400, 300, 400);
    const cameraAfterTwo = await cameraAzimuth();
    const firstOrbit = wrapAngle(cameraAfterOne - cameraStart);
    const secondOrbit = wrapAngle(cameraAfterTwo - cameraAfterOne);
    check('pointer drag orbits the flight camera', Math.abs(firstOrbit) > 0.9, firstOrbit.toFixed(2) + ' rad');
    check('the camera keeps orbiting past the old 66-degree limit', Math.abs(secondOrbit) > 0.8, secondOrbit.toFixed(2) + ' rad');
    await send('Input.dispatchMouseEvent', { type: 'mousePressed', x: 800, y: 400, button: 'left', buttons: 1, clickCount: 2 });
    await send('Input.dispatchMouseEvent', { type: 'mouseReleased', x: 800, y: 400, button: 'left', buttons: 0, clickCount: 2 });
    await sleep(200);

    // --- Space ignites stage one ---------------------------------------------
    await key(' ', 'Space', 32);
    await sleep(500);
    check('Space ignites the first stage', await evaluate('window.__pookoo.flight.launched === true'));
    const lifted = await waitFor('window.__pookoo.flight.altitude > 0.5', 2500);
    check('vehicle leaves the pad', lifted);
    await sleep(700);
    check('flight HUD reports powered ascent', await evaluate('window.__pookoo.getFlightState().phase') === 'POWERED ASCENT');
    check('stage card advances to booster separation', await evaluate('window.__pookoo.getFlightState().stage.number') === 2);
    await shot('01_liftoff');

    // --- Attitude: roll/yaw/pitch keys feed the physics ------------------------
    const q0 = await evaluate('window.__pookoo.flight.q');
    await keyDown('d', 'KeyD', 68);
    await sleep(650);
    await keyUp('d', 'KeyD', 68);
    const q1 = await evaluate('window.__pookoo.flight.q');
    const dot = Math.abs(q0[0] * q1[0] + q0[1] * q1[1] + q0[2] * q1[2] + q0[3] * q1[3]);
    check('D yaws the vehicle', dot < 0.9999, `quat dot ${dot.toFixed(5)}`);
    check('yaw updates the heading readout', await evaluate('window.__pookoo.getFlightState().attitude.headingDeg !== null'));
    await shot('02_attitude');

    // --- SAS, throttle and RCS toggles ----------------------------------------
    await key('t', 'KeyT', 84);
    await sleep(150);
    check('T engages SAS', await evaluate('window.__pookoo.flight.sasOn === true'));
    await key('f', 'KeyF', 70);
    await sleep(150);
    check('F cycles SAS to prograde', await evaluate('window.__pookoo.flight.sasMode === 1'));
    await key('r', 'KeyR', 82);
    await sleep(100);
    check('R toggles RCS', await evaluate('window.__pookoo.flight.rcsOn === true'));
    await key('x', 'KeyX', 88);
    await sleep(100);
    check('X cuts the throttle', await evaluate('window.__pookoo.flight.throttle') === 0);
    await key('z', 'KeyZ', 90);
    await sleep(100);
    check('Z sets full throttle', await evaluate('window.__pookoo.flight.throttle') === 1);

    // Shift/Ctrl hold the throttle up/down like KSP.
    await key('x', 'KeyX', 88);
    await keyDown('Shift', 'ShiftLeft', 16, 8);
    await sleep(450);
    await keyUp('Shift', 'ShiftLeft', 16, 0);
    const throttleUp = await evaluate('window.__pookoo.flight.throttle');
    check('holding Shift raises the throttle', throttleUp > 0.15, throttleUp.toFixed(2));
    await keyDown('Control', 'ControlLeft', 17, 2);
    await sleep(250);
    await keyUp('Control', 'ControlLeft', 17, 0);
    const throttleDown = await evaluate('window.__pookoo.flight.throttle');
    check('holding Ctrl lowers the throttle', throttleDown < throttleUp, throttleDown.toFixed(2));
    await key('z', 'KeyZ', 90);
    await sleep(100);

    // --- Staging --------------------------------------------------------------
    await clickHud('stage');
    await sleep(450);
    const afterBoosters = await evaluate(`({ attached: window.__pookoo.flight.parts.boosters.attached, core: window.__pookoo.flight.parts.core.attached, stage: window.__pookoo.flight.stageIndex })`);
    check('stage button jettisons the boosters', afterBoosters.attached === false, JSON.stringify(afterBoosters));
    check('core stays attached after booster separation', afterBoosters.core === true);
    const boosterStack = await evaluate('window.__pookoo.getFlightState().stageDv[0]');
    check('staging stack marks jettisoned boosters as spent', boosterStack.attached === false && boosterStack.deltaV === 0, JSON.stringify(boosterStack));
    check('stage card shows core separation', await evaluate('window.__pookoo.getFlightState().stage.number') === 3);
    await shot('03_boosters');

    await key(' ', 'Space', 32);
    await sleep(500);
    const afterCore = await evaluate(`({ core: window.__pookoo.flight.parts.core.attached, upper: window.__pookoo.flight.parts.upper.attached, upperActive: window.__pookoo.flight.parts.upper.active, stage: window.__pookoo.flight.stageIndex })`);
    check('Space separates the core stage', afterCore.core === false, JSON.stringify(afterCore));
    check('upper stage ignites', afterCore.upper === true && afterCore.upperActive === true);
    check('stage card shows the final stage', await evaluate('window.__pookoo.getFlightState().stage.nextId === null'));
    await shot('04_upper');

    // --- Flight performance and reset -----------------------------------------
    // Let the frame loop settle after the staging burst and input traffic.
    await sleep(1500);
    const fps = await evaluate('window.__pookoo.getInfo().fps');
    check('flight loop remains interactive', fps > 40, `${fps.toFixed(1)} fps`);
    await key('Backspace', 'Backspace', 8);
    await waitFor('window.__pookoo.getUiState().flightMode === false', 3000);
    await sleep(500);
    const reset = await evaluate(`({
      mode: window.__pookoo.getUiState().flightMode,
      launched: window.__pookoo.flight.launched,
      armed: window.__pookoo.flight.armed,
      stage: window.__pookoo.flight.stageIndex,
      boosters: window.__pookoo.flight.parts.boosters.attached,
      core: window.__pookoo.flight.parts.core.attached,
      upper: window.__pookoo.flight.parts.upper.attached,
      rootY: window.__pookoo.flight.root.position[1],
      star: window.__pookoo.scene.sky.starIntensity,
      launchVisible: window.__pookoo.hudButtons().some((b) => b.action === 'launch'),
      stageButtonVisible: window.__pookoo.hudButtons().some((b) => b.action === 'stage')
    })`);
    check('Backspace returns to the pad', reset.mode === false && reset.launched === false && reset.armed === false, JSON.stringify(reset));
    check('stages are reattached after reset', reset.boosters && reset.core && reset.upper && reset.stage === 0);
    check('rocket is back on its mount', Math.abs(reset.rootY - 15) < 0.01, String(reset.rootY));
    check('sky is restored after reset', reset.star === 0, String(reset.star));
    check('launch button returns after reset', reset.launchVisible === true);
    check('flight HUD hides after reset', reset.stageButtonVisible === false);
    await shot('05_reset');

    // --- Full ascent to 100 km (physics fast-forwarded while still running the
    // same flight controller, event handlers and result dialog) --------------
    const ascent = await evaluate(`(() => {
      const p = window.__pookoo;
      p.startFlight();
      const f = p.flight;
      p.engine.setPaused(true);
      const dt = 1 / 60;
      let t = p.scene.time;
      let boosters = false, core = false;
      f.stage(); // ignition
      for (let i = 0; i < 60 * 220 && !f.spaceReached && !f.crashed; i++) {
        if (!boosters && f.missionTime >= 70) { f.stage(); boosters = true; }
        if (!core && f.missionTime >= 120) { f.stage(); core = true; }
        t += dt;
        p.scene.time = t;
        f.update(dt, t);
      }
      return {
        mission: f.missionTime, alt: f.altitude, speed: Math.hypot(...f.vel),
        space: f.spaceReached, crashed: f.crashed, stage: f.stageIndex,
        maxQ: f.maxQPeak, flags: f.flags,
      };
    })()`);
    check('full ascent reaches 100 km', ascent.space === true && !ascent.crashed, JSON.stringify(ascent));
    const highView = await evaluate(`(() => {
      const p = window.__pookoo;
      return {
        flightPlanet: p.flight.planetView,
        environment: p.scene.userData.environmentRoot.visible,
        planetRoot: p.scene.userData.planet.root.visible,
        satelliteMaps: p.scene.userData.planet.root.satelliteMaps,
        far: p.scene.camera.far,
      };
    })()`);
    check('high altitude hands off to the scaled-space planet', highView.flightPlanet === true && highView.environment === false && highView.planetRoot === true && highView.far > 1000000, JSON.stringify(highView));
    check('high-altitude hand-off uses the same real Earth maps as orbit', highView.satelliteMaps === true, JSON.stringify(highView));
    const resultShown = await waitFor('window.__pookoo.getUiState().resultOpen === true', 3000);
    check('mission result dialog appears', resultShown);
    check('mission result reports success', await evaluate('window.__pookoo.getUiState().resultSuccess') === true);
    check('success holds the flight for review', await evaluate('window.__pookoo.getUiState().paused') === true);
    check('engine result exposes continue and pad keys', await waitFor('window.__pookoo.hudButtons().some((b) => b.action === "continue-flight")', 3000));
    await sleep(900);
    await shot('06_space');
    await clickHud('continue-flight');
    await sleep(500);
    check('Continue flight dismisses the dialog and resumes time', await evaluate('window.__pookoo.getUiState().resultOpen === false && window.__pookoo.getUiState().paused === false'));

    // --- Time warp ------------------------------------------------------------
    await key('.', 'Period', 190);
    await sleep(120);
    check('time warp refuses to start while the engine burns',
          await evaluate('window.__pookoo.flight.timeWarp === 1'));
    await key('x', 'KeyX', 88);
    await sleep(100);
    await key('.', 'Period', 190);
    await sleep(150);
    const warp = await evaluate('window.__pookoo.getFlightState()');
    check('Period steps launch time warp to x5', warp.timeWarp === 5,
          'x' + warp.timeWarp);
    const warpStart = warp.missionTime;
    await sleep(700);
    const warpAfter = await evaluate('window.__pookoo.getFlightState()');
    check('time warp accelerates flight time', warpAfter.missionTime - warpStart > 1.5,
          (warpAfter.missionTime - warpStart).toFixed(2) + ' s');
    await key('.', 'Period', 190);
    await sleep(100);
    check('Period advances time warp to x20',
          await evaluate('window.__pookoo.flight.timeWarp === 20'));
    await key(',', 'Comma', 188);
    await sleep(100);
    check('Comma steps time warp back down',
          await evaluate('window.__pookoo.flight.timeWarp === 5'));
    await key(',', 'Comma', 188);
    await sleep(100);
    check('Comma returns the flight to real time',
          await evaluate('window.__pookoo.flight.timeWarp === 1'));
    await key('.', 'Period', 190);
    await sleep(100);
    await key('z', 'KeyZ', 90);
    await sleep(120);
    check('opening the throttle drops time warp to x1',
          await evaluate('window.__pookoo.flight.timeWarp === 1'));

    await clickHud('abort');
    await waitFor('window.__pookoo.getUiState().flightMode === false', 3000);
    await sleep(400);
    check('Abort from orbit returns to the pad', await evaluate('window.__pookoo.getUiState().flightMode === false && window.__pookoo.flight.launched === false'));
    const restoredView = await evaluate(`(() => {
      const p = window.__pookoo;
      return {
        environment: p.scene.userData.environmentRoot.visible,
        planetRoot: p.scene.userData.planet.root.visible,
        far: p.scene.camera.far,
      };
    })()`);
    check('return to pad restores the local complex and camera range', restoredView.environment === true && restoredView.planetRoot === false && restoredView.far === 45000, JSON.stringify(restoredView));

    // --- Zero-throttle ignition falls back onto the mount and fails ----------
    await clickHud('launch');
    await waitFor('window.__pookoo.getUiState().flightMode === true', 3000);
    await key('x', 'KeyX', 88);
    await key(' ', 'Space', 32);
    const crashed = await waitFor('window.__pookoo.flight.crashed === true', 5000);
    check('a zero-throttle ignition falls and is lost', crashed);
    const crashShown = await waitFor('window.__pookoo.getUiState().resultOpen === true', 2500);
    check('failure result dialog appears', crashShown);
    check('failure result identifies the lost vehicle', await evaluate('window.__pookoo.getUiState().resultSuccess') === false);
    check('failure result has no continue option', await evaluate('window.__pookoo.getUiState().resultOpen && !window.__pookoo.hudButtons().some((b) => b.action === "continue-flight")'));
    await clickHud('return-to-pad');
    await waitFor('window.__pookoo.getUiState().flightMode === false', 3000);
    await sleep(300);
    check('Return to pad recovers the launch complex', await evaluate('window.__pookoo.getUiState().flightMode === false && window.__pookoo.flight.launched === false'));

    check('no console errors during flight', pageErrors.length === 0, pageErrors.slice(0, 3).join(' | '));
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
  process.exitCode = 1;
});
