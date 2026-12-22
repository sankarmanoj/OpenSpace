// Pookoo — procedural dawn sky shared by the background and IBL bakes.
// An art-directed Rayleigh/sunset gradient with layered procedural clouds.
// Values are linear HDR; exposure and filmic tone mapping happen in composite.

const SKY_PI = 3.14159265359;
const PLANET_RADIUS = 6360.0;

struct SkyConfig {
  sunDir: vec3<f32>,
  sunColor: vec3<f32>,
  cloudA: vec4<f32>,   // coverage, density, altitude (m), speed
  cloudB: vec4<f32>,   // scale, detail, cirrus, bias
  cloudC: vec4<f32>,   // warm cloud tint rgb, horizon haze
  cloudD: vec4<f32>,   // shade colour rgb, star intensity
  atmos: vec4<f32>,    // mie scale, rayleigh scale, mie g, sky intensity
  sunDisc: vec4<f32>,  // angular radius, disk scale, disk intensity, unused
  eye: vec3<f32>,
  time: f32,
  diskScale: f32,
};

fn raySphere(ro: vec3<f32>, rd: vec3<f32>, radius: f32) -> vec2<f32> {
  let b = dot(ro, rd);
  let c = dot(ro, ro) - radius * radius;
  let d = b * b - c;
  if (d < 0.0) { return vec2<f32>(-1.0, -1.0); }
  let s = sqrt(d);
  return vec2<f32>(-b - s, -b + s);
}

fn skyGradient(rdIn: vec3<f32>, cfg: SkyConfig) -> vec3<f32> {
  let rd = normalize(rdIn);
  let sunDir = normalize(cfg.sunDir);
  let h = clamp(rd.y, 0.0, 1.0);
  let dirFlat = rd.xz / max(length(rd.xz), 1e-4);
  let sunFlat = sunDir.xz / max(length(sunDir.xz), 1e-4);
  let azCos = dot(dirFlat, sunFlat);
  let toward = clamp(azCos * 0.5 + 0.5, 0.0, 1.0);

  // Linear HDR palette calibrated for a low golden sun.
  let zenithCol = vec3<f32>(0.006, 0.018, 0.064);
  let upperCol = vec3<f32>(0.022, 0.060, 0.170);
  let midCool = vec3<f32>(0.080, 0.150, 0.290);
  let midWarm = vec3<f32>(0.22, 0.16, 0.21);
  let horizonCool = vec3<f32>(0.20, 0.19, 0.26);
  let horizonWarm = vec3<f32>(1.55, 0.58, 0.175);

  var horizon = mix(horizonCool, horizonWarm, pow(toward, 3.2));
  var mid = mix(midCool, midWarm, pow(toward, 2.0) * 0.8);

  // Above the local cloud deck the horizon stops being a broad sunset band:
  // the air column is thinner, the warm scattering is narrower, and the lower
  // sky turns into the blue limb the planet is seen against.
  let highAlt = smoothstep(3500.0, 14000.0, max(cfg.eye.y, 0.0));
  let horizonHigh = mix(
    vec3<f32>(0.070, 0.150, 0.340),
    vec3<f32>(0.70, 0.36, 0.18),
    pow(toward, 4.0)
  );
  let midHigh = mix(
    vec3<f32>(0.040, 0.095, 0.210),
    vec3<f32>(0.095, 0.085, 0.145),
    pow(toward, 2.0) * 0.8
  );
  horizon = mix(horizon, horizonHigh, highAlt);
  mid = mix(mid, midHigh, highAlt);

  let tLow = smoothstep(0.0, mix(0.10, 0.045, highAlt), h);
  let tMid = smoothstep(0.045, 0.36, h);
  let tHigh = smoothstep(0.33, 0.95, h);
  var col = mix(horizon, mid, tLow);
  col = mix(col, upperCol, tMid * 0.9);
  col = mix(col, zenithCol, tHigh * 0.92);

  // Warm glow around the sun and a bright thin band hugging the horizon.
  let cosSun = clamp(dot(rd, sunDir), 0.0, 1.0);
  let glowWide = pow(cosSun, 9.0);
  let glowCore = pow(cosSun, 140.0);
  col += vec3<f32>(1.0, 0.44, 0.155) * glowWide * (0.2 + 0.8 * (1.0 - h)) * 0.5 * (0.55 + 0.45 * toward);
  col += vec3<f32>(1.0, 0.68, 0.34) * glowCore * 0.75;
  col += vec3<f32>(0.70, 0.25, 0.07) * pow(cosSun, 28.0) * exp(-h * 15.0) * 0.6;

  // A cooler, slightly violet dust band on the far side of the sky.
  col += vec3<f32>(0.026, 0.018, 0.045) * (1.0 - toward) * exp(-h * 5.0);

  // Below the horizon, settle into horizon haze at ground level. Once the
  // camera is high, directions between horizontal and the planet limb are
  // still visible sky, so they get the blue air glow rather than low haze.
  if (rd.y < 0.0) {
    let below = mix(vec3<f32>(0.032, 0.034, 0.048), horizonWarm * 0.34, pow(toward, 3.0));
    let belowHigh = mix(
      vec3<f32>(0.060, 0.150, 0.345),
      vec3<f32>(0.34, 0.49, 0.74),
      pow(toward, 2.6)
    );
    col = mix(col, mix(below, belowHigh, highAlt), smoothstep(0.0, -0.06, rd.y));
  }
  return col * cfg.atmos.w;
}

// A sparse, quiet star field that the flight controller brings up with altitude.
fn starField(rdIn: vec3<f32>, intensity: f32) -> vec3<f32> {
  if (intensity <= 0.001) { return vec3<f32>(0.0); }
  var sum = vec3<f32>(0.0);
  for (var layer = 0; layer < 2; layer++) {
    let scale = select(40.0, 90.0, layer == 1);
    let p = rdIn * scale;
    let cell = floor(p);
    let f = fract(p) - 0.5 - (hash33(cell + vec3<f32>(f32(layer) * 11.7)) - 0.5) * 0.55;
    let present = step(select(0.70, 0.84, layer == 1), hash13(cell + vec3<f32>(3.1, 7.7, 1.3)));
    let size = select(0.075, 0.047, layer == 1);
    let d = length(f);
    let star = smoothstep(size, 0.0, d) * present;
    let bright = 0.35 + 0.65 * hash13(cell + vec3<f32>(7.1, 2.3, 5.9));
    let tint = mix(vec3<f32>(0.72, 0.82, 1.0), vec3<f32>(1.0, 0.86, 0.68), hash13(cell + vec3<f32>(19.3, 4.1, 8.2)));
    sum += tint * star * bright * select(1.0, 0.62, layer == 1);
  }
  return sum * intensity;
}

fn cloudMass(rdIn: vec3<f32>, cfg: SkyConfig) -> vec4<f32> {
  let rd = normalize(rdIn);
  let altitude = max(cfg.cloudA.z, 250.0) * 0.001; // km
  let eyeY = 0.002;
  let t = (altitude - eyeY) / max(rd.y, 0.001);

  let coverage = clamp(cfg.cloudA.x, 0.0, 1.0);
  let sunDir = normalize(cfg.sunDir);
  let sunFlatRaw = vec2<f32>(sunDir.x, sunDir.z);
  let sunFlat = sunFlatRaw / max(length(sunFlatRaw), 1e-4);
  let wind = vec2<f32>(cfg.time * cfg.cloudA.w, cfg.time * cfg.cloudA.w * 0.31);
  let sunHeight = max(sunDir.y, 0.0);
  let warm = clamp((cfg.cloudC.r - cfg.cloudC.b) * 1.15 + 0.3, 0.0, 1.0);
  let sunTint = cfg.cloudC.rgb * (0.46 + 1.75 * sunHeight) * (0.72 + 0.28 * (1.0 - warm)) * 1.1;
  let shadeCol = cfg.cloudD.rgb * (0.42 + 0.24 * sunHeight);
  let sunNormalized = cfg.sunColor / max(dot(cfg.sunColor, vec3<f32>(0.299, 0.587, 0.114)), 0.05);

  var col = vec3<f32>(0.0);
  var alpha = 0.0;

  // Main altocumulus / stratocumulus deck, with a gentle domain warp.
  if (rd.y > 0.002) {
    let p = rd.xz * t * (0.34 * cfg.cloudB.x) + wind + vec2<f32>(3.1, 1.7);
    let warp = vec2<f32>(
      fbm2(p * 0.52 + vec2<f32>(11.3, 4.1), 3),
      fbm2(p * 0.52 + vec2<f32>(2.7, 17.9), 3)
    ) * 0.26;
    let q = p + warp;
    let n = fbm2(q, 5) * 0.5 + 0.5 + cfg.cloudB.w;
    let lo = mix(0.67, 0.30, coverage);
    var density = smoothstep(lo, lo + 0.17, n);
    let fine = fbm2(q * 3.2 + vec2<f32>(11.7, 4.3), 3) * 0.5 + 0.5;
    density *= smoothstep(0.34, 0.63, fine + (coverage - 0.5) * 0.42);
    density = clamp(density * cfg.cloudA.y, 0.0, 1.0);

    let nSun = fbm2(q + sunFlat * 0.19, 4) * 0.5 + 0.5;
    var lit = clamp(0.48 + (n - nSun) * 5.0, 0.0, 1.0);
    let heightFade = smoothstep(0.002, 0.085, rd.y);
    let sunHalo = pow(max(dot(rd, sunDir), 0.0), 8.0);
    var c = mix(shadeCol, sunTint, lit * (0.45 + 0.55 * smoothstep(lo, lo + 0.3, nSun)));
    // Silver lining on optically thin edges facing the sun.
    c += sunTint * (1.0 - smoothstep(lo, lo + 0.27, n)) * smoothstep(lo, lo + 0.12, n) * 0.35;
    c += sunTint * sunHalo * 0.36 * (0.4 + 0.6 * density);
    c += sunNormalized * cfg.cloudC.rgb * (1.0 - density) * 0.035;
    let a = smoothstep(0.06, 0.72, density) * heightFade;
    col = c;
    alpha = a;
  }

  // Thin, sunlit high cirrus.
  if (cfg.cloudB.z > 0.001 && rd.y > 0.012) {
    let t2 = (8.2 - eyeY) / max(rd.y, 0.001);
    let p2 = rd.xz * t2 * (0.105 * cfg.cloudB.x) + wind * 0.35 + vec2<f32>(41.0, 8.0);
    let q2 = vec2<f32>(p2.x * 0.33, p2.y * 1.3);
    let n2 = fbm2(q2 + vec2<f32>(fbm2(q2 * 0.55, 3) * 0.9, 0.0), 4) * 0.5 + 0.5;
    let a2 = smoothstep(0.45, 0.67, n2) * cfg.cloudB.z * smoothstep(0.012, 0.14, rd.y) * 0.58;
    let lit2 = smoothstep(0.08, 0.52, dot(rd.xz / max(length(rd.xz), 1e-4), sunFlat));
    let c2 = mix(cfg.cloudD.rgb * 0.96, cfg.cloudC.rgb * 1.22, lit2);
    col = mix(col, c2, a2 * (1.0 - alpha * 0.55));
    alpha = 1.0 - (1.0 - alpha) * (1.0 - a2);
  }

  return vec4<f32>(col, alpha);
}

// Gradient, sun disc, airglow and stars — everything except the cloud decks.
fn skyRadianceClear(rdIn: vec3<f32>, cfg: SkyConfig) -> vec3<f32> {
  let rd = normalize(rdIn);
  var col = skyGradient(rd, cfg);

  // Sun disc, shaded as a sphere: white-hot centre falling to a dimmer,
  // warmer limb. The 0.86..1.06 angular mask antialiases the circular edge.
  let cosA = clamp(dot(rd, cfg.sunDir), -1.0, 1.0);
  let ang = acos(cosA);
  let r = cfg.sunDisc.x;
  let disk = 1.0 - smoothstep(r * 0.86, r * 1.06, ang);
  let limb = sqrt(max(1.0 - pow(min(ang / max(r, 1e-5), 1.0), 2.0), 0.0));
  let sphereShade = 0.05 + 0.95 * limb * limb;
  let diskCol = cfg.sunColor * cfg.sunDisc.z * sphereShade;
  col += diskCol * disk * cfg.sunDisc.y * cfg.diskScale;

  // A hint of night-side airglow keeps the palette from collapsing to black.
  col += vec3<f32>(0.002, 0.003, 0.006) * cfg.atmos.w;
  // Stars ride in on the same star-intensity control as the flight sky.
  col += starField(rd, cfg.cloudD.w);
  return max(col, vec3<f32>(0.0));
}

// Full radiance including the painted cloud decks. The renderer's direct sky
// uses skyRadianceClear and draws real volumetric clouds in its cloud pass;
// this version still feeds the environment/IBL bakes.
fn skyRadiance(rdIn: vec3<f32>, cfg: SkyConfig) -> vec3<f32> {
  let rd = normalize(rdIn);
  var col = skyRadianceClear(rd, cfg);
  let clouds = cloudMass(rd, cfg);
  col = mix(col, clouds.rgb, clouds.a);
  return max(col, vec3<f32>(0.0));
}
