// Object shaders. Preceded by common.wgsl at build time.

struct Obj {
  model: mat4x4<f32>,
  colorA: vec4<f32>,
  colorB: vec4<f32>,
  params: vec4<f32>,
  params2: vec4<f32>,
};

@group(1) @binding(0) var<uniform> O: Obj;

struct VIn {
  @location(0) pos: vec3<f32>,
  @location(1) nrm: vec3<f32>,
  @location(2) uv: vec2<f32>,
  @location(3) col: vec4<f32>,
};

struct VInst {
  @location(0) pos: vec3<f32>,
  @location(1) nrm: vec3<f32>,
  @location(2) uv: vec2<f32>,
  @location(3) col: vec4<f32>,
  @location(4) m0: vec4<f32>,
  @location(5) m1: vec4<f32>,
  @location(6) m2: vec4<f32>,
  @location(7) m3: vec4<f32>,
  @location(8) icolor: vec4<f32>,
  @location(9) iparams: vec4<f32>,
};

struct VOut {
  @builtin(position) clip: vec4<f32>,
  @location(0) wpos: vec3<f32>,
  @location(1) nrm: vec3<f32>,
  @location(2) uv: vec2<f32>,
  @location(3) col: vec4<f32>,
  @location(4) lpos: vec3<f32>,
};

fn modelMat(inst: VInst) -> mat4x4<f32> {
  return mat4x4<f32>(inst.m0, inst.m1, inst.m2, inst.m3);
}

@vertex
fn vs_pnc(v: VIn) -> VOut {
  var o: VOut;
  let world = O.model * vec4<f32>(v.pos, 1.0);
  o.clip = F.viewProj * world;
  o.wpos = world.xyz;
  o.nrm = normalize((O.model * vec4<f32>(v.nrm, 0.0)).xyz);
  o.uv = v.uv;
  o.col = v.col;
  o.lpos = v.pos;
  return o;
}

@vertex
fn vs_instanced(v: VInst) -> VOut {
  var o: VOut;
  let M = modelMat(v);
  let world = M * vec4<f32>(v.pos, 1.0);
  o.clip = F.viewProj * world;
  o.wpos = world.xyz;
  o.nrm = normalize((M * vec4<f32>(v.nrm, 0.0)).xyz);
  o.uv = v.uv;
  o.col = v.icolor;
  o.lpos = v.pos;
  return o;
}

// ---------------------------------------------------------------------------
// Shared procedural helpers
// ---------------------------------------------------------------------------

fn ringDensity(u: f32, seed: f32) -> f32 {
  let n1 = fbm2(vec2<f32>(u * 24.0 + seed * 13.0, seed * 3.0), 4);
  let n2 = fbm2(vec2<f32>(u * 88.0 - seed * 5.0, seed * 7.0), 3);
  let n3 = noise2(vec2<f32>(u * 330.0 + seed * 11.0, 4.0));
  var d = 0.48 * n1 + 0.34 * n2 + 0.18 * n3;
  d = smoothstep(0.30, 0.72, d);
  let g1 = (u - 0.342) / 0.020;
  let g2 = (u - 0.615) / 0.012;
  let g3 = (u - 0.795) / 0.007;
  let gap1 = 1.0 - 0.95 * exp(-(g1 * g1));
  let gap2 = 1.0 - 0.86 * exp(-(g2 * g2));
  let gap3 = 1.0 - 0.72 * exp(-(g3 * g3));
  let edge = smoothstep(0.0, 0.045, u) * (1.0 - smoothstep(0.945, 1.0, u));
  return clamp(d * gap1 * gap2 * gap3 * edge, 0.0, 1.0);
}

fn rotateAround(p: vec3<f32>, axis: vec3<f32>, angle: f32) -> vec3<f32> {
  let c = cos(angle);
  let s = sin(angle);
  return p * c + cross(axis, p) * s + axis * dot(axis, p) * (1.0 - c);
}

// ---------------------------------------------------------------------------
// Gas giant / ice giant
// ---------------------------------------------------------------------------

@fragment
fn fs_planet(input: VOut, @builtin(front_facing) front: bool) -> @location(0) vec4<f32> {
  let t = F.camPosTime.w;
  var N = normalize(input.nrm);
  if (!front) { N = -N; }
  let L = normalize(F.sunDirInt.xyz);
  let V = normalize(F.camPosTime.xyz - input.wpos);
  let p0 = normalize(input.lpos);
  let seed = O.colorA.x;
  let flowSpeed = O.colorA.y;
  let stormStrength = O.colorA.z;
  let ice = clamp(O.colorA.w, 0.0, 1.0);
  let flow = t * flowSpeed;
  let ndl = dot(N, L);
  let ndv = max(dot(N, V), 0.0);

  // Two giant storms twist the cloud belts around themselves.
  let s1 = normalize(vec3<f32>(0.62, -0.26, 0.74));
  let s2 = normalize(vec3<f32>(-0.74, 0.23, 0.45));
  let d1 = acos(clamp(dot(p0, s1), -1.0, 1.0));
  let d2 = acos(clamp(dot(p0, s2), -1.0, 1.0));
  let twist1 = 2.4 * stormStrength * exp(-d1 * d1 / 0.050);
  let twist2 = -1.9 * stormStrength * exp(-d2 * d2 / 0.026);
  var p = rotateAround(p0, s1, twist1);
  p = rotateAround(p, s2, twist2);

  // Belts and zones, warped by turbulence.
  let warp1 = fbm3(p * 2.2 + vec3<f32>(seed * 1.3, seed * 0.7, flow * 0.03), 4) - 0.5;
  let warp2 = fbm3(p * 4.7 + vec3<f32>(seed * 0.3 + flow * 0.05, seed, 3.0), 3) - 0.5;
  let lon = atan2(p.z, p.x);
  let bandCoord = p.y * 8.2 + warp1 * 3.6 + 0.55 * sin(lon * 2.0 + p.y * 5.0 + flow * 0.12);
  let bands = 0.5 + 0.5 * sin(bandCoord * 1.9 + warp2 * 1.3 + flow * 0.18);
  let bands2 = 0.5 + 0.5 * sin(bandCoord * 4.1 + 1.7 + warp2 * 2.4 - flow * 0.10);
  let fine = fbm3(vec3<f32>(p.x * 7.0 + flow * 0.12, p.y * 13.0 - flow * 0.16, p.z * 7.0), 4);

  let cDeep = mix(vec3<f32>(0.018, 0.036, 0.175), vec3<f32>(0.022, 0.045, 0.14), ice);
  let cBlue = mix(vec3<f32>(0.055, 0.165, 0.520), vec3<f32>(0.18, 0.36, 0.74), ice);
  let cTeal = mix(vec3<f32>(0.045, 0.400, 0.500), vec3<f32>(0.31, 0.72, 0.88), ice);
  let cCream = mix(vec3<f32>(0.95, 0.82, 0.62), vec3<f32>(0.90, 0.94, 1.0), ice);
  let cAmber = mix(vec3<f32>(0.90, 0.40, 0.155), vec3<f32>(0.48, 0.56, 0.86), ice);
  let cPink = mix(vec3<f32>(0.80, 0.24, 0.45), vec3<f32>(0.62, 0.52, 0.92), ice);
  let cStorm = mix(vec3<f32>(0.90, 0.19, 0.28), vec3<f32>(0.26, 0.13, 0.50), ice);

  var col = mix(cDeep, cBlue, smoothstep(0.20, 0.80, bands));
  col = mix(col, cTeal, smoothstep(0.34, 0.82, bands2) * 0.62);
  col = mix(col, cCream, smoothstep(0.68, 0.92, fine + 0.28 * bands) * 0.58);
  col = mix(col, cAmber, smoothstep(0.78, 0.98, bands) * 0.40);
  col = mix(col, cPink, smoothstep(0.70, 0.95, 1.0 - bands2) * 0.23);

  // Storm eyes with spiral collars.
  let collarArg = (d1 - 0.20) / 0.055;
  let collar1 = exp(-(collarArg * collarArg));
  let eye1 = exp(-pow(d1 / 0.105, 2.0));
  let eye2 = exp(-pow(d2 / 0.075, 2.0));
  col = mix(col, cCream, collar1 * 0.38 * stormStrength);
  col = mix(col, cStorm, eye1 * 0.78 * stormStrength);
  col = mix(col, cStorm * 0.85, eye2 * 0.68 * stormStrength);

  // Polar hoods.
  let polar = smoothstep(0.55, 0.92, abs(p.y));
  col = mix(col, mix(vec3<f32>(0.035, 0.085, 0.24), vec3<f32>(0.06, 0.13, 0.3), ice), polar * 0.72);
  col *= O.colorB.rgb * O.colorB.w;

  // Ring shadow (only for the tilted ring plane of planet A, which is horizontal).
  var shadow = 1.0;
  if (O.params.z > 0.001 && O.params.y > 0.0) {
    let C = O.model[3].xyz;
    if (abs(L.y) > 1e-4) {
      let tw = (C.y - input.wpos.y) / L.y;
      if (tw > 0.0) {
        let hit = input.wpos + L * tw;
        let rr = length(hit.xz - C.xz);
        let u = (rr - O.params.x) / (O.params.y - O.params.x);
        if (u > 0.0 && u < 1.0) {
          let dens = ringDensity(u, seed);
          shadow = 1.0 - clamp(dens * 1.9, 0.0, 0.90) * O.params.z;
        }
      }
    }
  }

  // Lighting: soft terminator + warm scatter.
  let sunColor = F.sunColorMode.rgb;
  let sunInt = F.sunDirInt.w;
  let diff = clamp(ndl * 0.92 + 0.11, 0.0, 1.0) * shadow;
  let terminator = smoothstep(-0.25, 0.35, ndl) * (1.0 - smoothstep(0.1, 0.75, ndl));
  var lit = col * (F.ambient.rgb * 1.6 + sunColor * sunInt * diff);
  lit += col * vec3<f32>(1.0, 0.42, 0.22) * terminator * sunInt * 0.26 * shadow;

  // Atmospheric limb glow.
  let atmo = O.params.w * pow(1.0 - ndv, 3.2) * (0.25 + 0.75 * clamp(ndl * 1.4 + 0.45, 0.0, 1.0));
  let atmoCol = mix(vec3<f32>(0.28, 0.58, 1.0), vec3<f32>(0.62, 0.32, 1.0), 0.45);
  let atmoIce = vec3<f32>(0.55, 0.8, 1.0);
  lit += mix(atmoCol, atmoIce, ice) * atmo * (0.65 + 0.4 * sunColor);
  lit += sunColor * pow(ndv, 6.0) * 0.03 * sunInt;

  return vec4<f32>(lit, 1.0);
}

// ---------------------------------------------------------------------------
// Planetary rings
// ---------------------------------------------------------------------------

@fragment
fn fs_ring(input: VOut) -> @location(0) vec4<f32> {
  let t = F.camPosTime.w;
  let seed = O.colorA.x;
  let u = clamp(input.uv.x, 0.0, 1.0);
  let density = ringDensity(u, seed);
  if (density < 0.004) { discard; }

  let L = normalize(F.sunDirInt.xyz);
  let V = normalize(F.camPosTime.xyz - input.wpos);
  let ringN = normalize(O.model[1].xyz);
  let sunFacing = abs(dot(ringN, L));

  let bands = fbm2(vec2<f32>(u * 38.0 + seed * 9.0, seed), 3);
  let bands2 = fbm2(vec2<f32>(u * 14.0 + 3.0, 5.0 + seed), 3);
  let cIce = vec3<f32>(0.78, 0.84, 0.96);
  let cWarm = vec3<f32>(0.92, 0.64, 0.40);
  let cBlue = vec3<f32>(0.26, 0.48, 0.80);
  let cViolet = vec3<f32>(0.55, 0.30, 0.82);
  var base = mix(cBlue, cWarm, smoothstep(0.28, 0.72, bands));
  base = mix(base, cIce, smoothstep(0.5, 0.86, bands2) * 0.55);
  base = mix(base, cViolet, smoothstep(0.62, 0.95, 1.0 - bands) * 0.35);
  base *= O.colorB.rgb * O.colorB.w;

  // Ice glints; higher frequency near gaps.
  let sparkleSeed = floor(u * 1400.0);
  let sparkle = pow(noise2(vec2<f32>(sparkleSeed, 3.0 + floor(t * 3.0) * 0.02)), 16.0);
  let glint = sparkle * (0.4 + 0.6 * noise2(vec2<f32>(u * 20.0, t * 0.1)));

  // Planet shadow across the rings.
  var shadow = 1.0;
  if (O.params.x > 0.0) {
    let C = O.model[3].xyz;
    let oc = input.wpos - C;
    let b = dot(oc, L);
    let c = dot(oc, oc) - O.params.x * O.params.x;
    let h = b * b - c;
    if (h > 0.0) {
      let th = sqrt(h);
      let tNear = -b - th;
      if (tNear > 0.0) {
        let pNear = input.wpos + L * tNear;
        let pen = clamp(length(pNear - C) / O.params.x, 0.0, 1.0);
        shadow = 1.0 - O.params.y * (0.9 - 0.25 * pen);
      }
    }
  }
  shadow = max(shadow, 0.08);

  let sunColor = F.sunColorMode.rgb;
  let sunInt = F.sunDirInt.w;
  let light = F.ambient.rgb * 1.3 + sunColor * sunInt * (0.30 + 0.70 * sunFacing) * shadow * 0.92;
  var col = base * light;
  let forwardScatter = pow(clamp(dot(-V, L) * 0.5 + 0.5, 0.0, 1.0), 6.0);
  col += base * sunColor * O.colorA.w * forwardScatter * shadow * 0.65;
  col += vec3<f32>(1.0, 0.93, 0.86) * glint * 1.4 * shadow;

  let alpha = clamp(density * O.colorA.y, 0.0, 1.0);
  return vec4<f32>(col, alpha);
}

// ---------------------------------------------------------------------------
// Asteroids
// ---------------------------------------------------------------------------

@fragment
fn fs_rock(input: VOut, @builtin(front_facing) front: bool) -> @location(0) vec4<f32> {
  let t = F.camPosTime.w;
  var N = normalize(input.nrm);
  if (!front) { N = -N; }
  let L = normalize(F.sunDirInt.xyz);
  let V = normalize(F.camPosTime.xyz - input.wpos);
  let seed = input.col.w;
  let hue = input.col.rgb;
  let p = input.lpos * 3.0 + vec3<f32>(seed * 2.1, seed * 1.3, seed * 0.7);

  let macroNoise = fbm3(p, 4);
  let detail = fbm3(p * 4.2 + vec3<f32>(2.0, 5.0, 1.0), 3);
  let ridgeN = 1.0 - abs(fbm3(p * 2.1 + vec3<f32>(0.0, seed, 4.0), 3) * 2.0 - 1.0);
  let veinMask = smoothstep(0.82, 0.965, ridgeN) * smoothstep(0.42, 0.72, fbm3(p * 1.1 + vec3<f32>(9.0, 3.0, 0.0), 3));

  var albedo = mix(vec3<f32>(0.014, 0.017, 0.026), vec3<f32>(0.085, 0.083, 0.095), smoothstep(0.34, 0.76, macroNoise));
  albedo = mix(albedo, vec3<f32>(0.17, 0.145, 0.135), smoothstep(0.55, 0.82, detail) * 0.35);
  albedo = mix(albedo, albedo * vec3<f32>(0.65, 0.75, 1.0), smoothstep(0.5, 0.85, macroNoise) * 0.20);

  let ndl = dot(N, L);
  let wrap = clamp(ndl * 0.9 + 0.1, 0.0, 1.0);
  let sunColor = F.sunColorMode.rgb;
  let sunInt = F.sunDirInt.w;
  var col = albedo * (F.ambient.rgb * 1.0 + sunColor * sunInt * wrap * (0.45 + 0.40 * smoothstep(0.2, 0.7, macroNoise)));

  let ndv = max(dot(N, V), 0.0);
  let fres = pow(1.0 - ndv, 3.0);
  col += (F.ambient.rgb * 0.8 + sunColor * 0.16 * wrap) * fres * 0.55;
  let H = normalize(L + V);
  col += sunColor * sunInt * pow(max(dot(N, H), 0.0), 70.0) * 0.20 * smoothstep(0.42, 0.82, detail);

  let pulse = 0.62 + 0.38 * sin(t * 1.25 + seed * 11.0 + input.lpos.y * 6.0);
  col += hue * veinMask * (0.85 * pulse + 0.15);
  col += hue * pow(1.0 - ndv, 5.0) * 0.22;
  return vec4<f32>(col, 1.0);
}

// ---------------------------------------------------------------------------
// Crystals
// ---------------------------------------------------------------------------

@fragment
fn fs_crystal(input: VOut, @builtin(front_facing) front: bool) -> @location(0) vec4<f32> {
  let t = F.camPosTime.w;
  var N = normalize(input.nrm);
  if (!front) { N = -N; }
  let L = normalize(F.sunDirInt.xyz);
  let V = normalize(F.camPosTime.xyz - input.wpos);
  let hue = input.col.rgb;
  let seed = input.col.w;
  let ndv = max(dot(N, V), 0.0);
  let ndl = max(dot(N, L), 0.0);

  let axis = clamp((input.lpos.y + 1.3) / 3.0, 0.0, 1.0);
  let bands = 0.5 + 0.5 * sin(input.lpos.y * 10.0 + seed * 9.0 + t * 0.7);
  let inner = fbm3(input.lpos * 4.0 + vec3<f32>(seed * 5.0, seed * 2.0, seed), 3);
  let rim = pow(1.0 - ndv, 2.0);
  let pulse = 0.72 + 0.28 * sin(t * 1.05 + seed * 17.0 + axis * 3.5);
  let tip = smoothstep(0.42, 1.0, axis);

  var col = hue * (0.28 + 0.30 * bands + 0.42 * inner);
  let sunColor = F.sunColorMode.rgb;
  let sunInt = F.sunDirInt.w;
  let wrap = clamp(dot(N, L) * 0.65 + 0.3, 0.0, 1.0);
  col += (hue * 0.45 + vec3<f32>(0.08)) * sunColor * wrap * sunInt * 0.58;
  col += (hue * 0.88 + vec3<f32>(0.18)) * rim * 1.0;
  col += hue * tip * 0.40;
  let H = normalize(L + V);
  let facetSpec = pow(max(dot(N, H), 0.0), 16.0) * 0.16 + pow(max(dot(N, H), 0.0), 60.0) * 0.42;
  col += (vec3<f32>(0.65) + hue * 0.55) * sunColor * facetSpec * sunInt;
  col *= pulse * O.params.x;
  return vec4<f32>(col, 1.0);
}

// ---------------------------------------------------------------------------
// Stargate / portal ring
// ---------------------------------------------------------------------------

@fragment
fn fs_gate(input: VOut, @builtin(front_facing) front: bool) -> @location(0) vec4<f32> {
  let t = F.camPosTime.w;
  let seed = O.params.w;
  let intensity = O.params.y;
  let radius = length(input.lpos.xy);
  let kind = input.col.a;
  var col = vec3<f32>(0.0);

  if (kind > 0.5) {
    // Emissive rails, beads and accent rings.
    var ecol = O.colorA.rgb;
    if (radius < 92.0) { ecol = O.colorB.rgb; }
    let wave = 0.55 + 0.45 * sin(input.uv.x * TAU * 10.0 - t * 2.4 + input.uv.y * TAU * 2.0 + seed * 3.0);
    let flick = 0.72 + 0.28 * sin(input.uv.x * TAU * 36.0 + t * 6.0 + seed * 7.0);
    let band = smoothstep(0.55, 0.95, wave * flick);
    let chase = pow(0.5 + 0.5 * sin(input.uv.x * TAU * 4.0 - t * 1.6 + seed), 2.5);
    col = ecol * (0.75 + 1.25 * band + 0.65 * chase) * intensity;
  } else {
    var N = normalize(input.nrm);
    if (!front) { N = -N; }
    let L = normalize(F.sunDirInt.xyz);
    let V = normalize(F.camPosTime.xyz - input.wpos);
    let sunColor = F.sunColorMode.rgb;
    let sunInt = F.sunDirInt.w;
    let n1 = fbm3(input.lpos * 0.09 + vec3<f32>(seed, 2.0, 5.0), 3);
    let H = normalize(L + V);
    let ndl = max(dot(N, L), 0.0);
    let ndv = max(dot(N, V), 0.0);
    let fres = pow(1.0 - ndv, 4.0);

    var base = mix(vec3<f32>(0.014, 0.022, 0.046), vec3<f32>(0.050, 0.070, 0.125), n1);
    // Panel seams on the torus surface.
    let u = fract(input.uv.x * 24.0);
    let v = fract(input.uv.y * 8.0);
    let seam = max(1.0 - smoothstep(0.0, 0.07, min(u, 1.0 - u)), 1.0 - smoothstep(0.0, 0.10, min(v, 1.0 - v)));
    base *= 1.0 - 0.45 * seam * step(0.01, input.uv.y + input.uv.x);

    col = base * (F.ambient.rgb * 1.3 + sunColor * sunInt * (0.22 + 0.68 * ndl) * 0.65);
    col += sunColor * sunInt * pow(max(dot(N, H), 0.0), 85.0) * (0.45 + fres) * 0.55;
    col += mix(O.colorA.rgb, O.colorB.rgb, 0.4) * fres * 0.35 * intensity;

    // Inlaid light strips.
    let lightStrip = smoothstep(0.78, 0.96, 0.5 + 0.5 * sin(input.uv.x * TAU * 8.0 + seed) * sin(input.uv.y * TAU + 1.0));
    col += mix(O.colorA.rgb, O.colorB.rgb, 0.3) * lightStrip * 0.7 * intensity;
  }
  return vec4<f32>(col, 1.0);
}

// ---------------------------------------------------------------------------
// Gate energy membrane (additive quad)
// ---------------------------------------------------------------------------

@fragment
fn fs_energy(input: VOut) -> @location(0) vec4<f32> {
  let t = F.camPosTime.w;
  let p = input.lpos.xy;
  let r = length(p);
  if (r > 1.0) { discard; }
  let a = atan2(p.y, p.x);
  let seed = O.params.w;
  let fade = O.params.x;
  let swirl = a + (1.0 - r) * 2.0 + t * 0.42;
  let arms = sin(swirl * 4.0 + 7.0 * r - t * 1.7 + seed);
  let arms2 = sin(swirl * 3.0 - 11.0 * r + t * 1.1 + seed * 2.0);
  let n = fbm2(vec2<f32>(swirl * 1.5, r * 4.0 - t * 0.9) + seed, 4);
  let n2 = fbm2(vec2<f32>(swirl * 3.0 + 5.0, r * 8.0 - t * 1.6), 3);

  let spiral = pow(clamp(0.5 + 0.5 * arms * (0.55 + 0.45 * n2), 0.0, 1.0), 2.0) * (0.35 + 0.65 * n);
  let spiral2 = pow(clamp(0.5 + 0.5 * arms2, 0.0, 1.0), 3.0) * 0.55;
  let core = exp(-r * r * 5.5);
  let rA = (r - 0.80) / 0.05;
  let rB = (r - 0.94) / 0.028;
  let rimA = exp(-(rA * rA));
  let rimB = exp(-(rB * rB));
  let edge = 1.0 - smoothstep(0.90, 1.0, r);
  let fil = pow(clamp(n2 * 1.45 - 0.28, 0.0, 1.0), 3.0);

  var col = mix(O.colorB.rgb, O.colorA.rgb, n) * (spiral * 1.05 + spiral2 * 0.40);
  col += O.colorA.rgb * core * (0.75 + 0.85 * core);
  col += mix(O.colorB.rgb, vec3<f32>(1.0), 0.35) * (rimA * 0.50 + rimB * 0.70);
  col += O.colorA.rgb * fil * 0.80 * edge;
  col *= edge * fade * 0.90;
  return vec4<f32>(col, 1.0);
}

// ---------------------------------------------------------------------------
// Nyx-9 ocean: six Gerstner swells, analytic normals, ripples, foam and wake
// ---------------------------------------------------------------------------

// Mirrors kOceanWaves in src/ocean.hpp: (dir.x, dir.z, wavenumber, amplitude)
const WAVE_AK: array<vec4<f32>, 6> = array<vec4<f32>, 6>(
  vec4<f32>( 0.280000,  0.960000, 0.040277, 2.600),
  vec4<f32>(-0.502620,  0.864507, 0.058178, 1.900),
  vec4<f32>( 0.721988,  0.691905, 0.084908, 1.250),
  vec4<f32>(-0.860129,  0.510077, 0.125664, 0.780),
  vec4<f32>( 0.940376,  0.340136, 0.202683, 0.440),
  vec4<f32>(-0.160018,  0.987114, 0.322215, 0.220)
);
// (angular frequency, phase, steepness, unused)
const WAVE_BK: array<vec4<f32>, 6> = array<vec4<f32>, 6>(
  vec4<f32>(0.72287, 0.0, 0.82, 0.0),
  vec4<f32>(0.86878, 1.3, 0.74, 0.0),
  vec4<f32>(1.04956, 2.4, 0.66, 0.0),
  vec4<f32>(1.27684, 4.1, 0.58, 0.0),
  vec4<f32>(1.62159, 5.3, 0.48, 0.0),
  vec4<f32>(2.04458, 2.0, 0.36, 0.0)
);

struct WaveSample {
  h: f32,
  gx: f32,
  gz: f32,
  fold: f32,
  dx: f32,
  dz: f32,
};

fn waveSample(p: vec2<f32>, t: f32) -> WaveSample {
  var s: WaveSample;
  s.h = 0.0; s.gx = 0.0; s.gz = 0.0; s.fold = 0.0; s.dx = 0.0; s.dz = 0.0;
  for (var i = 0; i < 6; i++) {
    let w = WAVE_AK[i];
    let m = WAVE_BK[i];
    let dir = w.xy;
    let k = w.z;
    let amp = w.w;
    let theta = k * dot(p, dir) - m.x * t + m.y;
    let sn = sin(theta);
    let cs = cos(theta);
    s.h += amp * sn;
    s.gx += amp * dir.x * k * cs;
    s.gz += amp * dir.y * k * cs;
    s.fold += m.z * cs;
    let q = m.z / (k * 6.0);
    s.dx += dir.x * q * cs;
    s.dz += dir.y * q * cs;
  }
  s.fold = s.fold / 3.64;
  return s;
}

// Small wind ripples: analytic slope field with evolving warped phases.
fn rippleGrad(p: vec2<f32>, t: f32) -> vec2<f32> {
  let warp = noise2(p * 0.16 + vec2<f32>(t * 0.07, -t * 0.055)) - 0.5;
  var g = vec2<f32>(0.0);
  let d1 = vec2<f32>(0.62, 0.785);
  let d2 = vec2<f32>(-0.85, 0.527);
  let d3 = vec2<f32>(0.95, 0.312);
  let d4 = vec2<f32>(-0.32, 0.947);
  g += d1 * cos(dot(p, d1) * 0.62 - t * 2.20 + warp * 2.4) * 0.050;
  g += d2 * cos(dot(p, d2) * 1.04 - t * 2.75 + warp * 3.1) * 0.034;
  g += d3 * cos(dot(p, d3) * 1.55 - t * 3.30 + warp * 3.8) * 0.021;
  g += d4 * cos(dot(p, d4) * 0.83 - t * 2.45 - warp * 2.8) * 0.028;
  return g;
}

@vertex
fn vs_ocean(v: VIn) -> VOut {
  let t = F.camPosTime.w;
  let baseWorld = O.model * vec4<f32>(v.pos, 1.0);
  let ws = waveSample(baseWorld.xz, t);
  let worldPos = vec3<f32>(baseWorld.x + ws.dx, baseWorld.y + ws.h, baseWorld.z + ws.dz);
  var o: VOut;
  o.clip = F.viewProj * vec4<f32>(worldPos, 1.0);
  o.wpos = worldPos;
  o.nrm = vec3<f32>(0.0, 1.0, 0.0);
  o.uv = v.uv;
  o.col = v.col;
  // x: undisplaced ocean coordinate x, y: undisplaced height, z: coordinate z.
  o.lpos = vec3<f32>(baseWorld.x, ws.h, baseWorld.z);
  return o;
}

fn skyReflectionOcean(dir: vec3<f32>, sunDir: vec3<f32>, azToSun: f32, t: f32) -> vec3<f32> {
  let y = max(dir.y, 0.0);
  var c = mix(vec3<f32>(0.070, 0.045, 0.16), vec3<f32>(0.25, 0.075, 0.20), smoothstep(0.0, 0.14, y));
  c = mix(c, vec3<f32>(0.035, 0.028, 0.13), smoothstep(0.08, 0.34, y));
  c = mix(c, vec3<f32>(0.003, 0.006, 0.026), smoothstep(0.34, 0.90, y));
  let sunward = pow(azToSun, 3.0);
  c += vec3<f32>(1.05, 0.36, 0.08) * sunward * exp(-y * 13.0) * 1.15;

  // Cloud banks reflected from the dusk sky.
  let cuv = dir.xz / (y + 0.20);
  let c1 = fbm2(cuv * 1.1 + vec2<f32>(4.0 + t * 0.003, 0.0), 4);
  let c2 = fbm2(cuv * 2.7 + vec2<f32>(1.7, 9.0 - t * 0.006), 3);
  let cm = smoothstep(0.52, 0.78, c1 * 0.74 + c2 * 0.26) * smoothstep(0.02, 0.08, y) * (1.0 - smoothstep(0.18, 0.50, y));
  let lit = clamp(azToSun * 1.7 + 0.08, 0.0, 1.0);
  let ccol = mix(vec3<f32>(0.035, 0.040, 0.12), vec3<f32>(0.72, 0.24, 0.09), lit)
           + vec3<f32>(0.85, 0.40, 0.18) * exp(-y * 9.0) * lit * 0.25;
  c = mix(c, ccol, cm * 0.68);

  // Faint aurora curtains high above.
  let az = atan2(dir.x, -dir.z);
  let center = 0.39 + 0.075 * sin(az * 2.0 + 0.6) + 0.045 * sin(az * 5.0);
  let bandArg = (y - center) / 0.075;
  let band = exp(-(bandArg * bandArg));
  c += vec3<f32>(0.05, 0.80, 0.52) * band * 0.22;

  // Sun halo (the crisp specular road is added inside fs_ocean).
  let sd = max(dot(dir, sunDir), 0.0);
  c += vec3<f32>(1.0, 0.48, 0.20) * (pow(sd, 900.0) * 2.4 + pow(sd, 80.0) * 0.42 + pow(sd, 12.0) * 0.07);
  return c;
}

@fragment
fn fs_ocean(input: VOut) -> @location(0) vec4<f32> {
  let t = F.camPosTime.w;
  let camPos = F.camPosTime.xyz;
  let base = vec2<f32>(input.lpos.x, input.lpos.z);
  let L = normalize(F.sunDirInt.xyz);
  let V = normalize(camPos - input.wpos);
  let sunColor = F.sunColorMode.rgb;
  let sunInt = F.sunDirInt.w;
  let dist = length(camPos - input.wpos);

  // Surface normal: exact analytic swell gradient plus wind ripples.
  let ws = waveSample(base, t);
  let detailFade = 1.0 - smoothstep(80.0, 900.0, dist);
  let rg = rippleGrad(base, t) * mix(0.25, 1.0, detailFade);
  let gn1 = noise2(base * 2.3 + vec2<f32>(t * 0.45, -t * 0.35)) - 0.5;
  let gn2 = noise2(base * 2.9 + vec2<f32>(17.0 - t * 0.35, 4.0 + t * 0.50)) - 0.5;
  let fineGrad = vec2<f32>(gn1, gn2) * 0.11 * detailFade;
  let N = normalize(vec3<f32>(-ws.gx - rg.x - fineGrad.x, 1.0, -ws.gz - rg.y - fineGrad.y));
  let ndv = max(dot(N, V), 0.001);
  let ndl = max(dot(N, L), 0.0);

  // Dielectric Fresnel and reflected dusk sky.
  let fres = 0.020 + 0.980 * pow(1.0 - ndv, 5.0);
  let R = reflect(-V, N);
  let sunFlat = normalize(vec2<f32>(L.x, L.z));
  let rFlat = normalize(R.xz + vec2<f32>(1e-5, 0.0));
  let azR = clamp(dot(rFlat, sunFlat) * 0.5 + 0.5, 0.0, 1.0);
  let sky = skyReflectionOcean(R, L, azR, t);

  // Water body: deep indigo/teal with lighter crests and a touch of backlit scatter.
  let deep = vec3<f32>(0.002, 0.011, 0.026);
  let mid = vec3<f32>(0.006, 0.062, 0.072);
  let shallow = vec3<f32>(0.018, 0.16, 0.145);
  let heightT = clamp(ws.h * 0.065 + 0.38, 0.0, 1.0);
  var col = mix(deep, mid, heightT);
  col = mix(col, shallow, smoothstep(0.55, 0.95, heightT) * 0.55);
  let sssDir = clamp(dot(V, -L) * 0.5 + 0.5, 0.0, 1.0);
  let sss = pow(sssDir, 3.0) * smoothstep(0.25, 0.80, ws.h * 0.09 + 0.45);
  col *= (F.ambient.rgb * 0.55 + sunColor * sunInt * 0.12);
  col += vec3<f32>(0.015, 0.25, 0.18) * sss * sunColor * sunInt * 0.55;
  col = mix(col, sky, fres * 0.92);

  // Whitecaps where Gerstner crests compress, broken by moving foam noise.
  let crestMask = smoothstep(-0.12, 0.32, ws.fold) * smoothstep(-0.6, 1.3, ws.h);
  let foamN1 = fbm2(base * 0.20 + vec2<f32>(t * 0.06, -t * 0.045) + vec2<f32>(3.0, 9.0), 4);
  let foamN2 = fbm2(base * 0.62 + vec2<f32>(-t * 0.10, t * 0.075) + vec2<f32>(11.0, 2.0), 3);
  let foamField = foamN1 * 0.62 + foamN2 * 0.38;
  let foam = smoothstep(0.30, 0.56, foamField + crestMask * 0.40) * crestMask;
  let foamLit = 0.55 + 0.45 * smoothstep(-0.1, 0.4, dot(N, L));
  let foamCol = vec3<f32>(0.80, 0.86, 0.88) * (0.26 + F.ambient.rgb * 1.5 + sunColor * sunInt * foamLit * 0.92);
  col = mix(col, foamCol, clamp(foam, 0.0, 0.92));

  // Sun glitter: sharp facet glints plus a wider soft sheen, dimmed by foam.
  let H = normalize(L + V);
  let nh = max(dot(N, H), 0.0);
  let sunSpec = pow(nh, 1100.0) * 28.0 + pow(nh, 120.0) * 0.55 + pow(nh, 18.0) * 0.05;
  col += sunColor * sunInt * sunSpec * (0.35 + 0.65 * fres) * (1.0 - foam * 0.8);

  // Faint bioluminescent plankton blooms riding the moving swells.
  let bloomN = fbm2(base * 0.028 + vec2<f32>(-t * 0.014, t * 0.010) + vec2<f32>(3.0, 8.0), 4);
  let bloomN2 = fbm2(base * 0.085 + vec2<f32>(t * 0.035, -t * 0.025) + vec2<f32>(11.0, 2.0), 3);
  let biolum = smoothstep(0.52, 0.70, bloomN) * (0.30 + 0.70 * smoothstep(0.38, 0.70, bloomN2));
  col += vec3<f32>(0.02, 0.58, 0.52) * biolum * 0.17 * (1.0 - foam) * smoothstep(0.0, 0.6, dot(N, V) + 0.3);

  // Portal under-light and concentric wave glints on the water.
  let portalXZ = O.params.xy;
  let local = input.wpos.xz - O.model[3].xz;
  let pd = length(local - portalXZ);
  let pulse = 0.78 + 0.22 * sin(t * 1.5 - pd * 0.035);
  let beam = exp(-pow(pd / 150.0, 2.0));
  let ripple = (0.5 + 0.5 * sin(pd * 0.075 - t * 1.35)) * exp(-pd / 620.0);
  col += O.colorA.rgb * (beam * 0.60 + ripple * 0.20) * pulse * O.params.w * (0.35 + 0.65 * fres);

  // Horizon haze matched to the dusk sky.
  let fog = 1.0 - exp(-dist * 0.00042);
  let viewFlat = normalize(vec2<f32>(input.wpos.x - camPos.x, input.wpos.z - camPos.z) + vec2<f32>(1e-5, 0.0));
  let az = clamp(dot(viewFlat, sunFlat) * 0.5 + 0.5, 0.0, 1.0);
  let fogCol = mix(vec3<f32>(0.045, 0.038, 0.11), vec3<f32>(0.64, 0.22, 0.08), pow(az, 2.6));
  col = mix(col, fogCol, fog * 0.90);

  return vec4<f32>(col, 1.0);
}

// ---------------------------------------------------------------------------
// Nyx-9 racing speedboats
// ---------------------------------------------------------------------------

@fragment
fn fs_boat(input: VOut, @builtin(front_facing) front: bool) -> @location(0) vec4<f32> {
  let t = F.camPosTime.w;
  let kind = i32(input.col.x + 0.5);
  var N = normalize(input.nrm);
  if (!front) { N = -N; }
  let L = normalize(F.sunDirInt.xyz);
  let V = normalize(F.camPosTime.xyz - input.wpos);
  let sunColor = F.sunColorMode.rgb;
  let sunInt = F.sunDirInt.w;
  let ndl = max(dot(N, L), 0.0);
  let ndv = max(dot(N, V), 0.0);
  let H = normalize(L + V);
  let nh = max(dot(N, H), 0.0);
  let fres = pow(1.0 - ndv, 5.0);
  let R = reflect(-V, N);
  let lp = input.lpos;

  // Material table: base colour, roughness, specular strength, metallic/reflection weight.
  var base = O.colorA.rgb;
  var rough = 0.22;
  var specK = 1.0;
  var envK = 1.0;
  if (kind == 1) {
    base = O.colorB.rgb;
  } else if (kind == 2) {
    // Teak deck: plank seams and grain.
    let seam = smoothstep(0.44, 0.50, abs(fract(lp.x * 2.7 + 0.13) - 0.5));
    let grain = fbm2(vec2<f32>(lp.x * 18.0, lp.z * 1.8), 3);
    base = mix(vec3<f32>(0.22, 0.115, 0.046), vec3<f32>(0.075, 0.038, 0.016), clamp(seam * 0.85 + grain * 0.35, 0.0, 1.0));
    rough = 0.42; specK = 0.55; envK = 0.55;
  } else if (kind == 3) {
    // Carbon / graphite with a subtle weave.
    let weave = fbm2(vec2<f32>(lp.x * 26.0, lp.z * 26.0), 2);
    base = mix(vec3<f32>(0.012, 0.016, 0.022), vec3<f32>(0.035, 0.042, 0.055), weave);
    rough = 0.28; specK = 0.9; envK = 0.85;
  } else if (kind == 4) {
    // Tinted glass; sky and sun dominate.
    base = vec3<f32>(0.015, 0.035, 0.06);
    rough = 0.06; specK = 2.6; envK = 1.85;
  } else if (kind == 5) {
    base = vec3<f32>(0.55, 0.60, 0.65);
    rough = 0.12; specK = 2.2; envK = 1.7;
  } else if (kind == 6) {
    base = O.colorB.rgb * 4.5;
    rough = 0.2; specK = 0.2; envK = 0.2;
  } else if (kind == 7) {
    base = vec3<f32>(0.016, 0.020, 0.026);
    rough = 0.55; specK = 0.35; envK = 0.35;
  } else if (kind == 8) {
    base = vec3<f32>(0.025, 0.028, 0.036);
    rough = 0.65; specK = 0.25; envK = 0.25;
  } else if (kind == 9) {
    base = vec3<f32>(0.82, 0.84, 0.86);
    rough = 0.18; specK = 1.2; envK = 1.0;
  }

  // Soft studio-like hemisphere fill plus the warm setting sun.
  let skyFill = mix(vec3<f32>(0.055, 0.045, 0.10), vec3<f32>(0.12, 0.15, 0.24), N.y * 0.5 + 0.5);
  var col = base * (F.ambient.rgb * 1.2 + skyFill * 0.9 + sunColor * sunInt * ndl * 0.85);

  if (kind == 6) {
    col = base;
  } else {
    // Clearcoat-like environment reflection.
    let flatN = normalize(R.xz + vec2<f32>(1e-5, 0.0));
    let azR = clamp(dot(flatN, normalize(vec2<f32>(L.x, L.z))) * 0.5 + 0.5, 0.0, 1.0);
    let env = skyReflectionOcean(R, L, azR, t);
    let refl = 0.04 + 0.96 * fres;
    col += env * refl * envK * (0.22 + 0.78 * fres) * 1.2;
    // Sun highlight.
    let p = mix(1200.0, 60.0, clamp(rough, 0.0, 1.0));
    col += sunColor * sunInt * pow(nh, p) * specK * 2.6;
    // A broader soft sheen.
    col += sunColor * sunInt * pow(nh, 12.0) * 0.05 * specK;
  }

  return vec4<f32>(col, 1.0);
}

// Turbulent foam ribbon trailing each boat. uv.x = across, uv.y = age (0..1).
@fragment
fn fs_wake(input: VOut) -> @location(0) vec4<f32> {
  let t = F.camPosTime.w;
  let across = clamp(input.uv.x, 0.0, 1.0) * 2.0 - 1.0;
  let age = clamp(input.uv.y, 0.0, 1.0);
  let aa = abs(across);
  // A moving cellular foam texture, stretched along the wake.
  let n1 = fbm2(vec2<f32>(input.uv.x * 4.4 + age * 0.6, age * 26.0 - t * 1.6), 4);
  let n2 = fbm2(vec2<f32>(input.uv.x * 12.0 + 3.0, age * 54.0 - t * 2.3), 3);
  let field = n1 * 0.62 + n2 * 0.38;
  let core = 1.0 - smoothstep(0.05, 0.95, aa);
  let edge = 1.0 - smoothstep(0.35, 1.0, aa);
  let foam = smoothstep(0.42, 0.70, field + core * 0.20) * edge;
  // Fresh churn just behind the transom, dissolving into trails downstream.
  let fresh = (1.0 - smoothstep(0.0, 0.22, age));
  let fade = (1.0 - smoothstep(0.18, 0.86, age)) * smoothstep(0.0, 0.02, age);
  let lit = F.ambient.rgb * 1.4 + F.sunColorMode.rgb * F.sunDirInt.w * 0.85 + vec3<f32>(0.10);
  let foamCol = mix(vec3<f32>(0.48, 0.64, 0.70), vec3<f32>(0.86, 0.92, 0.95), field) * lit;
  let alpha = clamp((foam * 0.62 + fresh * (0.25 + 0.35 * core)) * fade, 0.0, 0.82);
  // Thin aerated streaks across the wake.
  let streakAlpha = alpha * (0.50 + 0.50 * smoothstep(0.25, 0.65, n1))
                  * smoothstep(25.0, 68.0, length(F.camPosTime.xyz - input.wpos));
  return vec4<f32>(foamCol, streakAlpha);
}

// Soft-edged spray and rooster-tail billboards.
@fragment
fn fs_spray(input: VOut) -> @location(0) vec4<f32> {
  let q = input.uv * 2.0 - 1.0;
  let r = length(q);
  if (r > 1.0) { discard; }
  let seed = input.lpos.x + input.lpos.z * 1.7;
  let n = fbm2(vec2<f32>(q.x * 2.6 + seed, q.y * 2.6 - seed * 0.3 + F.camPosTime.w * 0.25), 3);
  let n2 = noise2(vec2<f32>(q.x * 6.0 - seed, q.y * 6.0 + seed));
  let soft = 1.0 - smoothstep(0.55, 1.0, r);
  let body = soft * (0.30 + 0.55 * n + 0.25 * n2);
  let lit = F.ambient.rgb * 1.6 + F.sunColorMode.rgb * F.sunDirInt.w * 0.95 + vec3<f32>(0.08);
  let col = input.col.rgb * lit * (0.65 + 0.6 * n2);
  return vec4<f32>(col, clamp(input.col.a * body, 0.0, 0.85));
}

// ---------------------------------------------------------------------------
// Drifting motes (procedural billboards, no vertex buffers)
// ---------------------------------------------------------------------------

struct POut {
  @builtin(position) clip: vec4<f32>,
  @location(0) uv: vec2<f32>,
  @location(1) tint: vec3<f32>,
  @location(2) intensity: f32,
};

@vertex
fn vs_particle(@builtin(vertex_index) vi: u32, @builtin(instance_index) ii: u32) -> POut {
  let t = F.camPosTime.w;
  let cam = F.camPosTime.xyz;
  let fi = f32(ii);
  let seed = O.colorB.w;
  let box = O.params.y;

  let r1 = hash33(vec3<f32>(fi, seed, 1.7));
  let r2 = hash33(vec3<f32>(fi + 11.0, seed, 4.2));
  let r3 = hash33(vec3<f32>(fi + 23.0, seed, 8.9));

  let baseP = r1 * box;
  let drift = vec3<f32>(
    sin(t * 0.21 * O.params.w + r2.x * TAU),
    cos(t * 0.17 * O.params.w + r2.y * TAU),
    sin(t * 0.19 * O.params.w + r2.z * TAU)
  ) * 7.0;
  let rel = fract((baseP + drift - cam) / box + 0.5) - 0.5;
  let center = cam + rel * box;
  let dist = length(center - cam);

  var sizeClass = pow(r2.y, 5.0);
  let size = (0.055 + 0.26 * sizeClass) * O.params.z * (0.75 + 0.5 * r3.x);
  let farFade = 1.0 - smoothstep(box * 0.40, box * 0.50, dist);
  let nearFade = smoothstep(2.0, 11.0, dist);

  var corners = array<vec2<f32>, 6>(
    vec2<f32>(-1.0, -1.0), vec2<f32>(1.0, -1.0), vec2<f32>(1.0, 1.0),
    vec2<f32>(-1.0, -1.0), vec2<f32>(1.0, 1.0), vec2<f32>(-1.0, 1.0)
  );
  let q = corners[vi];
  let right = F.camRightTan.xyz;
  let up = F.camUpAspect.xyz;
  let world = center + (right * q.x + up * q.y) * size;

  var o: POut;
  o.clip = F.viewProj * vec4<f32>(world, 1.0);
  o.uv = q;
  o.tint = mix(O.colorA.rgb, O.colorB.rgb, step(0.55, r3.y));
  o.intensity = O.colorA.a * (0.45 + 0.55 * step(0.62, r3.z)) * nearFade * farFade;
  return o;
}

@fragment
fn fs_particle(input: POut) -> @location(0) vec4<f32> {
  let d = length(input.uv);
  let soft = pow(max(0.0, 1.0 - d), 2.4);
  let core = exp(-d * d * 14.0);
  let glow = (soft * 0.35 + core) * input.intensity;
  return vec4<f32>(input.tint * glow, 1.0);
}
