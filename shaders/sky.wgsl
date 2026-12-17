// Shared frame uniforms + full-screen sky and hyperspace tunnel shaders.

struct Frame {
  viewProj: mat4x4<f32>,
  camPosTime: vec4<f32>,     // xyz camera position, w time
  camRightTan: vec4<f32>,    // xyz camera right, w tan(fov/2)
  camUpAspect: vec4<f32>,    // xyz camera up, w aspect
  camFwd: vec4<f32>,         // xyz camera forward, w unused
  sunDirInt: vec4<f32>,      // xyz sun direction, w sun intensity
  sunColorMode: vec4<f32>,   // rgb sun color, w sky mode (0 deep space, 1 ocean world)
  ambient: vec4<f32>,        // rgb ambient, w unused
  flashFade: vec4<f32>,      // x flash, y fade, z unused, w warp type
  warp: vec4<f32>,           // x phase 0..1, y active, z elapsed, w unused
};

@group(0) @binding(0) var<uniform> F: Frame;

const TAU: f32 = 6.283185307179586;

struct VOut {
  @builtin(position) pos: vec4<f32>,
  @location(0) ndc: vec2<f32>,
};

@vertex
fn vs_full(@builtin(vertex_index) vi: u32) -> VOut {
  var corners = array<vec2<f32>, 3>(
    vec2<f32>(-1.0, -1.0),
    vec2<f32>(3.0, -1.0),
    vec2<f32>(-1.0, 3.0)
  );
  let xy = corners[vi];
  var o: VOut;
  o.pos = vec4<f32>(xy, 0.0, 1.0);
  o.ndc = xy;
  return o;
}

// ---------------------------------------------------------------------------
// Noise toolbox
// ---------------------------------------------------------------------------

fn hash12(p: vec2<f32>) -> f32 {
  var p3 = fract(vec3<f32>(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
}

fn hash13(p: vec3<f32>) -> f32 {
  var p3 = fract(p * 0.1031);
  p3 += dot(p3, p3.zyx + 31.32);
  return fract((p3.x + p3.y) * p3.z);
}

fn noise2(p: vec2<f32>) -> f32 {
  let i = floor(p);
  let f = fract(p);
  let u = f * f * (3.0 - 2.0 * f);
  let a = hash12(i);
  let b = hash12(i + vec2<f32>(1.0, 0.0));
  let c = hash12(i + vec2<f32>(0.0, 1.0));
  let d = hash12(i + vec2<f32>(1.0, 1.0));
  return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

fn noise3(p: vec3<f32>) -> f32 {
  let i = floor(p);
  let f = fract(p);
  let u = f * f * (3.0 - 2.0 * f);
  let n000 = hash13(i);
  let n100 = hash13(i + vec3<f32>(1.0, 0.0, 0.0));
  let n010 = hash13(i + vec3<f32>(0.0, 1.0, 0.0));
  let n110 = hash13(i + vec3<f32>(1.0, 1.0, 0.0));
  let n001 = hash13(i + vec3<f32>(0.0, 0.0, 1.0));
  let n101 = hash13(i + vec3<f32>(1.0, 0.0, 1.0));
  let n011 = hash13(i + vec3<f32>(0.0, 1.0, 1.0));
  let n111 = hash13(i + vec3<f32>(1.0, 1.0, 1.0));
  let x00 = mix(n000, n100, u.x);
  let x10 = mix(n010, n110, u.x);
  let x01 = mix(n001, n101, u.x);
  let x11 = mix(n011, n111, u.x);
  return mix(mix(x00, x10, u.y), mix(x01, x11, u.y), u.z);
}

fn fbm2(p0: vec2<f32>, oct: i32) -> f32 {
  var p = p0;
  var amp = 0.5;
  var sum = 0.0;
  var norm = 0.0;
  for (var i = 0; i < oct; i++) {
    sum += noise2(p) * amp;
    norm += amp;
    p = p * 2.03 + vec2<f32>(17.1, 9.2);
    amp *= 0.5;
  }
  return sum / norm;
}

fn fbm3(p0: vec3<f32>, oct: i32) -> f32 {
  var p = p0;
  var amp = 0.5;
  var sum = 0.0;
  var norm = 0.0;
  for (var i = 0; i < oct; i++) {
    sum += noise3(p) * amp;
    norm += amp;
    p = p * 2.02 + vec3<f32>(11.3, 7.1, 5.7);
    amp *= 0.5;
  }
  return sum / norm;
}

// ---------------------------------------------------------------------------
// Star field (cube-face cells; crisp pinpoints that twinkle)
// ---------------------------------------------------------------------------

fn starField(dir: vec3<f32>, t: f32) -> vec3<f32> {
  var col = vec3<f32>(0.0);
  let a = abs(dir);
  var face = 0.0;
  var uv = vec2<f32>(0.0);
  if (a.x >= a.y && a.x >= a.z) {
    uv = dir.yz / a.x;
    face = select(1.0, 0.0, dir.x > 0.0);
  } else if (a.y >= a.z) {
    uv = dir.xz / a.y;
    face = select(3.0, 2.0, dir.y > 0.0);
  } else {
    uv = dir.xy / a.z;
    face = select(5.0, 4.0, dir.z > 0.0);
  }

  for (var layer = 0; layer < 3; layer++) {
    let fl = f32(layer);
    let sc = 38.0 + fl * 55.0;
    let g = (uv * 0.5 + 0.5) * sc;
    let cell = floor(g);
    let f = fract(g);
    let seed = face * 17.0 + fl * 7.0 + 2.0;
    let h1 = hash13(vec3<f32>(cell, seed));
    let h2 = hash13(vec3<f32>(cell.yx + 13.0, seed + 3.0));
    let h3 = hash13(vec3<f32>(cell + 9.0, seed + 5.0));
    let center = vec2<f32>(0.2 + 0.6 * h2, 0.2 + 0.6 * h3);
    let d = length(f - center);
    var rad = 0.060;
    if (layer == 1) { rad = 0.080; }
    if (layer == 2) { rad = 0.105; }
    let bright = 1.0 - smoothstep(rad * 0.12, rad, d);
    var density = 0.45;
    if (layer == 0) { density = 0.70; }
    if (layer == 2) { density = 0.36; }
    let present = step(1.0 - density, h1);
    let power = pow(hash13(vec3<f32>(cell + 31.0, seed + 7.0)), 5.0);
    let mag = 0.25 + power * select(2.2, 6.0, layer == 0);
    let twinkle = 0.72 + 0.28 * sin(t * (0.7 + h1 * 3.5) + h1 * 50.0 + h2 * 20.0);
    let tintMix = hash13(vec3<f32>(cell + 3.0, seed + 11.0));
    let tint = mix(vec3<f32>(0.62, 0.78, 1.0), vec3<f32>(1.0, 0.82, 0.58), tintMix);
    col += tint * bright * present * mag * twinkle * select(1.0, 0.55, layer == 2);
  }
  return col;
}

// ---------------------------------------------------------------------------
// Deep space sky (Aurelia system)
// ---------------------------------------------------------------------------

fn skyDeepSpace(ray: vec3<f32>, t: f32) -> vec3<f32> {
  let sunDir = normalize(F.sunDirInt.xyz);
  let sunColor = F.sunColorMode.rgb;
  let d = normalize(ray);

  // Cool base gradient, slightly brighter toward the galactic band.
  var col = mix(vec3<f32>(0.004, 0.006, 0.020), vec3<f32>(0.010, 0.018, 0.045), smoothstep(-0.6, 0.7, d.y));

  // Galactic dust band.
  let bandAxis = normalize(vec3<f32>(0.35, 0.82, -0.45));
  let bd = dot(d, bandAxis);
  let band = exp(-bd * bd * 11.0);
  let lane = exp(-bd * bd * 95.0);

  // Domain-warped nebula clouds.
  let p = d * 2.1 + vec3<f32>(0.0, t * 0.0035, 1.5);
  let warp = vec3<f32>(
    fbm3(p + vec3<f32>(1.7, 9.2, 3.1), 4),
    fbm3(p * 1.3 + vec3<f32>(8.3, 2.8, 4.7), 4),
    fbm3(p * 1.2 + vec3<f32>(4.1, 6.2, 1.5), 4)
  ) - 0.5;
  let n1 = fbm3(d * 2.4 + warp * 2.8 + vec3<f32>(0.0, 0.0, 5.0), 5);
  let n2 = fbm3(d * 4.4 - warp * 2.4 + vec3<f32>(3.0, 1.0, 8.0), 5);
  let n3 = fbm3(d * 8.0 + warp * 1.7 + vec3<f32>(9.0, 2.0, 1.0), 4);
  let ridged = 1.0 - abs(fbm3(d * 3.3 + warp * 1.8 + vec3<f32>(2.0, 0.0, 7.0), 4) * 2.0 - 1.0);

  let wisps = smoothstep(0.36, 0.80, n1);
  let cloud = smoothstep(0.40, 0.86, n2);
  let filaments = pow(clamp(n3, 0.0, 1.0), 3.0);

  let cTeal = vec3<f32>(0.02, 0.30, 0.40);
  let cBlue = vec3<f32>(0.05, 0.12, 0.52);
  let cViolet = vec3<f32>(0.24, 0.06, 0.52);
  let cMagenta = vec3<f32>(0.72, 0.10, 0.38);
  let cGold = vec3<f32>(0.95, 0.40, 0.14);

  var neb = mix(cBlue, cTeal, smoothstep(0.25, 0.78, n1)) * wisps * 0.34;
  neb += mix(cViolet, cBlue, smoothstep(0.3, 0.75, n2)) * cloud * 0.62;
  neb += mix(cViolet, cMagenta, smoothstep(0.35, 0.8, n3)) * filaments * 0.95;
  neb *= 0.20 + 0.95 * band;
  neb += cGold * pow(wisps, 2.2) * smoothstep(0.25, 0.75, 1.0 - lane) * 0.32;
  neb *= 1.0 - 0.80 * smoothstep(0.60, 0.95, ridged) * (0.35 + 0.65 * band);

  col += neb;
  col += vec3<f32>(0.035, 0.06, 0.10) * pow(band, 2.0) * 0.22;

  col += starField(d, t);

  // A handful of richer hero stars.
  let heroDir = normalize(vec3<f32>(-0.55, 0.42, 0.72));
  let heroD = max(dot(d, heroDir), 0.0);
  col += vec3<f32>(0.7, 0.85, 1.0) * pow(heroD, 3200.0) * 11.0;
  col += vec3<f32>(0.3, 0.45, 1.0) * pow(heroD, 450.0) * 0.45;

  // The sun: a small blazing disc with a multi-scale corona.
  let sd = max(dot(d, sunDir), 0.0);
  let disc = smoothstep(0.99955, 0.99982, sd);
  let corona = pow(sd, 1400.0) * 2.2 + pow(sd, 140.0) * 0.38 + pow(sd, 20.0) * 0.08;
  col += sunColor * (disc * 18.0 + corona * 0.95);
  let halo = exp(-pow(acos(clamp(sd, -1.0, 1.0)) * 2.7, 2.0)) * 0.16;
  col += sunColor * halo;

  return col;
}

// ---------------------------------------------------------------------------
// Ocean world dusk sky (Nyx-9)
// ---------------------------------------------------------------------------

fn skyOceanWorld(ray: vec3<f32>, t: f32) -> vec3<f32> {
  let sunDir = normalize(F.sunDirInt.xyz);
  let d = normalize(ray);
  let y = d.y;
  let horizon = max(y, 0.0);

  let sunFlat = normalize(vec2<f32>(sunDir.x, sunDir.z));
  let rayFlat = normalize(vec2<f32>(d.x, d.z) + vec2<f32>(1e-5, 0.0));
  let az = clamp(dot(rayFlat, sunFlat) * 0.5 + 0.5, 0.0, 1.0);

  // Sunset gradient.
  let cHorizon = vec3<f32>(0.24, 0.075, 0.20);
  let cRose = vec3<f32>(0.15, 0.05, 0.20);
  let cViolet = vec3<f32>(0.032, 0.026, 0.125);
  let cNight = vec3<f32>(0.003, 0.006, 0.025);
  var col = mix(cHorizon, cRose, smoothstep(0.0, 0.14, y));
  col = mix(col, cViolet, smoothstep(0.06, 0.30, y));
  col = mix(col, cNight, smoothstep(0.28, 0.82, y));

  // The warm sunset lives only on the sunward side of the horizon.
  let warm = pow(az, 2.4) * exp(-horizon * 9.0);
  col += vec3<f32>(1.08, 0.38, 0.09) * warm * 0.95;
  col += vec3<f32>(0.55, 0.16, 0.12) * pow(az, 1.8) * exp(-horizon * 3.2) * 0.30;

  // Cold zenith.
  let zenith = smoothstep(0.45, 1.0, y);
  col = mix(col, vec3<f32>(0.002, 0.004, 0.018), zenith * 0.72);

  // Sparse stars only high in the sky.
  let starMask = smoothstep(0.28, 0.72, y);
  col += starField(d, t) * starMask * 0.62;

  // Aurora curtains.
  let azA = atan2(d.x, -d.z);
  let ribbon = fbm2(vec2<f32>(azA * 1.8 + 3.0, t * 0.020), 3);
  let ribbon2 = fbm2(vec2<f32>(azA * 2.6 + 9.0, t * 0.028), 3);
  let center = 0.39 + 0.075 * sin(azA * 2.0 + 0.6) + 0.045 * sin(azA * 5.0 - t * 0.040);
  let center2 = center + 0.13 + 0.04 * sin(azA * 3.0 + 2.0);
  let profileArg = (y - center - 0.10 * (ribbon - 0.5)) / 0.060;
  let profile = exp(-(profileArg * profileArg));
  let profileArg2 = (y - center2 - 0.08 * (ribbon2 - 0.5)) / 0.085;
  let profile2 = exp(-(profileArg2 * profileArg2));
  let rays = smoothstep(0.38, 0.82, fbm2(vec2<f32>(azA * 30.0 + ribbon * 2.0, t * 0.035 + y * 1.8), 3));
  let rays2 = smoothstep(0.45, 0.85, fbm2(vec2<f32>(azA * 22.0 + ribbon2 * 2.0 + 5.0, t * 0.030 + y * 1.4), 3));
  let fadeLow = smoothstep(0.08, 0.25, y);
  let aurora = profile * (0.28 + 0.72 * rays) * fadeLow;
  let aurora2 = profile2 * (0.25 + 0.75 * rays2) * fadeLow;
  let auroraCol = mix(vec3<f32>(0.06, 1.0, 0.48), vec3<f32>(0.16, 0.42, 1.0), smoothstep(0.30, 0.62, y));
  let auroraCol2 = mix(vec3<f32>(0.20, 0.85, 0.75), vec3<f32>(1.0, 0.20, 0.65), smoothstep(0.40, 0.65, y));
  col += auroraCol * aurora * 0.62;
  col += auroraCol2 * aurora2 * 0.24;

  // Cloud bars lit from below by the setting sun.
  if (y > -0.015) {
    let cuv = d.xz / (y + 0.17);
    let c1 = fbm2(cuv * 1.15 + vec2<f32>(t * 0.0035 + 4.0, 0.0), 5);
    let c2 = fbm2(cuv * 2.9 + vec2<f32>(1.7, -t * 0.006 + 9.0), 4);
    let cloud = smoothstep(0.50, 0.76, c1 * 0.74 + c2 * 0.26) * smoothstep(-0.01, 0.06, y) * (1.0 - smoothstep(0.16, 0.48, y));
    let lit = clamp(az * 1.6 + 0.1, 0.0, 1.0);
    var cloudCol = mix(vec3<f32>(0.030, 0.035, 0.11), vec3<f32>(0.80, 0.27, 0.10), lit);
    cloudCol += vec3<f32>(0.90, 0.42, 0.18) * exp(-y * 8.0) * lit * 0.25;
    cloudCol = mix(cloudCol, vec3<f32>(0.13, 0.10, 0.28), smoothstep(0.10, 0.34, y) * 0.60);
    col = mix(col, cloudCol, cloud * 0.82);
  }

  // Binary suns: one large molten disc, one small companion.
  let s1 = max(dot(d, sunDir), 0.0);
  let disc1 = smoothstep(0.99955, 0.99984, s1);
  let halo1 = pow(s1, 900.0) * 1.6 + pow(s1, 90.0) * 0.32 + pow(s1, 15.0) * 0.07;
  let sunCol = vec3<f32>(1.0, 0.58, 0.24);
  col += sunCol * (disc1 * 12.0 + halo1);

  let sun2Dir = normalize(sunDir + vec3<f32>(-0.070, 0.060, 0.0));
  let s2 = max(dot(d, sun2Dir), 0.0);
  let disc2 = smoothstep(0.99982, 0.99994, s2);
  let halo2 = pow(s2, 1700.0) * 0.9 + pow(s2, 220.0) * 0.16;
  col += vec3<f32>(1.0, 0.72, 0.48) * (disc2 * 7.0 + halo2);

  // Warm horizon haze.
  let haze = exp(-abs(y) * 28.0) * (0.25 + 0.75 * pow(az, 4.0));
  col += vec3<f32>(0.9, 0.34, 0.14) * haze * 0.20;

  // Beneath the horizon: dark sea haze for any uncovered pixels.
  if (y < 0.0) {
    col = mix(col, vec3<f32>(0.008, 0.025, 0.045), 1.0 - smoothstep(-0.08, 0.0, y));
  }
  return col;
}

@fragment
fn fs_sky(input: VOut) -> @location(0) vec4<f32> {
  let ndc = input.ndc;
  let aspect = F.camUpAspect.w;
  let th = F.camRightTan.w;
  let ray = normalize(F.camFwd.xyz + F.camRightTan.xyz * (ndc.x * aspect * th) + F.camUpAspect.xyz * (ndc.y * th));
  let t = F.camPosTime.w;
  var col: vec3<f32>;
  if (F.sunColorMode.w < 0.5) {
    col = skyDeepSpace(ray, t);
  } else {
    col = skyOceanWorld(ray, t);
  }
  return vec4<f32>(col, 1.0);
}

// ---------------------------------------------------------------------------
// Hyperspace tunnel
// ---------------------------------------------------------------------------

@fragment
fn fs_warp(input: VOut) -> @location(0) vec4<f32> {
  let ndc = input.ndc;
  let aspect = F.camUpAspect.w;
  let t = F.warp.z;
  let phase = clamp(F.warp.x, 0.0, 1.0);
  let kind = F.flashFade.w;
  let ocean = step(0.5, kind);

  var p = vec2<f32>(ndc.x * aspect, ndc.y);
  let roll = 0.38 * sin(t * 0.55 + kind * 1.7) + t * 0.17 * select(1.0, -0.75, ocean > 0.5);
  let cr = cos(roll);
  let sr = sin(roll);
  p = vec2<f32>(p.x * cr - p.y * sr, p.x * sr + p.y * cr);

  let r = max(length(p), 0.0001);
  let a = atan2(p.y, p.x);
  let flow = 1.0 / (r + 0.11);
  let twist = flow * 0.42 + t * 0.52;
  let ang = a + twist;

  // Palette: warp A is cobalt/cyan/magenta; warp B is ember/gold/teal.
  let deepCol = mix(vec3<f32>(0.008, 0.016, 0.10), vec3<f32>(0.045, 0.012, 0.008), ocean);
  let cyanCol = mix(vec3<f32>(0.06, 0.42, 0.82), vec3<f32>(0.92, 0.36, 0.06), ocean);
  let violetCol = mix(vec3<f32>(0.42, 0.14, 0.88), vec3<f32>(0.04, 0.62, 0.58), ocean);
  let pinkCol = mix(vec3<f32>(0.90, 0.25, 0.62), vec3<f32>(0.88, 0.16, 0.32), ocean);
  let whiteHot = mix(vec3<f32>(0.72, 0.88, 1.0), vec3<f32>(1.0, 0.78, 0.48), ocean);

  // Swirling tunnel walls.
  let w1 = fbm2(vec2<f32>(ang * 1.15 + 7.0, flow * 0.24 - t * 0.85) + vec2<f32>(kind * 11.0, 0.0), 5);
  let w2 = fbm2(vec2<f32>(ang * 2.6 + 3.0, flow * 0.55 - t * 1.55) + vec2<f32>(kind * 5.0, 2.0), 4);
  let w3 = fbm2(vec2<f32>(ang * 5.5, flow * 0.9 - t * 2.2) + vec2<f32>(4.0, 0.0), 3);
  var col = mix(deepCol, cyanCol, smoothstep(0.34, 0.80, w1)) * (0.24 + 1.15 * w2 * w2);
  col += violetCol * pow(clamp(w3, 0.0, 1.0), 2.6) * (0.28 + 0.65 * w1);
  col *= 0.40 + 0.55 * smoothstep(0.15, 1.25, r);

  // Radial star-streak layers, bent into a spiral by the twist.
  for (var k = 0; k < 4; k++) {
    let fk = f32(k);
    let N = 44.0 + fk * 27.0;
    let K = 3.1 + fk * 1.15;
    let V = 2.0 + fk * 0.70;
    let g = vec2<f32>(ang / TAU * N, flow * K - t * V);
    let id = floor(g);
    let f = fract(g);
    let h1 = hash12(id + vec2<f32>(fk * 17.0 + kind * 31.0, 3.0));
    let h2 = hash12(id + vec2<f32>(7.0 + fk * 9.0, 11.0 + kind * 13.0));
    let h3 = hash12(id + vec2<f32>(29.0, fk * 5.0 + 1.0));
    if (h1 > 0.48 && h2 > 0.48) {
      let cx = 0.28 + 0.44 * h2;
      let cy = 0.24 + 0.52 * h3;
      let dx = (f.x - cx) / 0.060;
      let dy = (f.y - cy) / 0.34;
      let bright = exp(-(dx * dx + dy * dy) * 1.25) * (0.35 + 0.65 * h1);
      var sc = mix(cyanCol, whiteHot, smoothstep(0.62, 0.98, h3) * 0.65);
      if (h3 > 0.74) { sc = pinkCol; }
      if (h3 < 0.58) { sc = violetCol; }
      col += sc * bright * (0.85 + 0.75 * smoothstep(0.05, 0.5, r)) * (0.75 + fk * 0.16);
    }
  }

  // Luminous depth core, brightest as the tunnel is about to release us.
  let core = exp(-r * r * 17.0);
  col += mix(cyanCol, whiteHot, 0.45) * core * (0.35 + 1.10 * phase * phase);

  // Subtle tunnel edge falloff.
  col *= 1.0 - 0.42 * smoothstep(0.58, 1.3, r);
  col *= 0.95;

  return vec4<f32>(col, 1.0);
}
