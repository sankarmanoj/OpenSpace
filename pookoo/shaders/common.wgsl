// Pookoo — frame/object uniforms, bindings and the shared physically based
// shading toolkit. Include after noise.wgsl.

const PI = 3.14159265359;
const SHADOW_FAR = 1.0e6;

struct Frame {
  viewProj: mat4x4<f32>,
  invViewProj: mat4x4<f32>,
  view: mat4x4<f32>,
  proj: mat4x4<f32>,
  shadowViewProj: mat4x4<f32>,
  cameraPos: vec4<f32>,       // xyz camera, w time
  sunDir: vec4<f32>,          // xyz toward sun, w sky intensity
  sunColor: vec4<f32>,        // direct sun radiance, w unused
  fogParams: vec4<f32>,       // density, height falloff, base height, max opacity
  fogColor: vec4<f32>,        // rgb in-scatter colour, w sun scatter
  resolution: vec4<f32>,      // width, height, 1/width, 1/height
  cloudA: vec4<f32>,          // coverage, density, altitude, speed
  cloudB: vec4<f32>,          // scale, detail, cirrus, bias
  cloudC: vec4<f32>,          // sun tint rgb, horizon haze
  cloudD: vec4<f32>,          // shade rgb, stars
  atmos: vec4<f32>,           // mie scale, rayleigh scale, mie g, sky intensity
  sunDisc: vec4<f32>,         // angular radius, disk scale, disk intensity, unused
  pointPos: array<vec4<f32>, 4>,   // xyz position, w radius
  pointColor: array<vec4<f32>, 4>, // rgb radiance, w unused
  shadowParams: vec4<f32>,    // texel size, depth bias, normal bias, strength
  envParams: vec4<f32>,       // env max mip, spec resolution, diffuse resolution, unused
  cloudOffset: vec4<f32>,
  misc: vec4<f32>,
  terrainMap: vec4<f32>,       // origin x,z, inverse size x,z
  terrainRange: vec4<f32>,     // min height, max height, water level, unused
};

struct Object {
  model: mat4x4<f32>,
  normalMat: mat3x3<f32>,
  baseColor: vec4<f32>,   // rgb factor, a opacity factor
  emissive: vec4<f32>,    // rgb factor, w intensity
  material: vec4<f32>,    // metallic, roughness, ao, clearcoat
  params: vec4<f32>,      // clearcoat roughness, detail strength, detail scale, alpha test
  extras: vec4<f32>,      // custom shader parameters
};

@group(0) @binding(0) var<uniform> F: Frame;
@group(0) @binding(1) var envMap: texture_cube<f32>;
@group(0) @binding(2) var envSampler: sampler;
@group(0) @binding(3) var irradianceMap: texture_cube<f32>;
@group(0) @binding(4) var shadowMap: texture_depth_2d;
@group(0) @binding(5) var shadowSampler: sampler_comparison;

@group(1) @binding(0) var<uniform> O: Object;
@group(1) @binding(1) var texSampler: sampler;
@group(1) @binding(2) var baseColorTex: texture_2d<f32>;
@group(1) @binding(3) var normalTex: texture_2d<f32>;
@group(1) @binding(4) var ormTex: texture_2d<f32>;
@group(1) @binding(5) var emissiveTex: texture_2d<f32>;

// ---------------------------------------------------------------------------
// Tiny helpers
// ---------------------------------------------------------------------------

fn saturate3(v: vec3<f32>) -> vec3<f32> {
  return clamp(v, vec3<f32>(0.0), vec3<f32>(1.0));
}

fn luminance(c: vec3<f32>) -> f32 {
  return dot(c, vec3<f32>(0.2126, 0.7152, 0.0722));
}

fn skyConfig(eye: vec3<f32>) -> SkyConfig {
  var c: SkyConfig;
  c.sunDir = normalize(F.sunDir.xyz);
  c.sunColor = F.sunColor.rgb;
  c.cloudA = F.cloudA;
  c.cloudB = F.cloudB;
  c.cloudC = F.cloudC;
  c.cloudD = F.cloudD;
  c.atmos = F.atmos;
  c.sunDisc = F.sunDisc;
  c.eye = eye;
  c.time = F.cameraPos.w;
  c.diskScale = 1.0;
  return c;
}

fn viewDistance(worldPos: vec3<f32>) -> f32 {
  return length(worldPos - F.cameraPos.xyz);
}

// ---------------------------------------------------------------------------
// BRDF
// ---------------------------------------------------------------------------

fn D_GGX(NoH: f32, roughness: f32) -> f32 {
  let a = roughness * roughness;
  let a2 = a * a;
  let d = NoH * NoH * (a2 - 1.0) + 1.0;
  return a2 / max(PI * d * d, 1e-7);
}

fn V_SmithGGXCorrelated(NoV: f32, NoL: f32, roughness: f32) -> f32 {
  let a = roughness * roughness;
  let a2 = a * a;
  let gv = NoL * sqrt(NoV * NoV * (1.0 - a2) + a2);
  let gl = NoV * sqrt(NoL * NoL * (1.0 - a2) + a2);
  return 0.5 / max(gv + gl, 1e-5);
}

fn F_Schlick(VoH: f32, f0: vec3<f32>) -> vec3<f32> {
  let f = pow(clamp(1.0 - VoH, 0.0, 1.0), 5.0);
  return f0 + (vec3<f32>(1.0) - f0) * f;
}

fn F_SchlickScalar(VoH: f32, f0: f32) -> f32 {
  return f0 + (1.0 - f0) * pow(clamp(1.0 - VoH, 0.0, 1.0), 5.0);
}

fn F_SchlickRoughness(NoV: f32, f0: vec3<f32>, roughness: f32) -> vec3<f32> {
  let f = pow(clamp(1.0 - NoV, 0.0, 1.0), 5.0);
  return f0 + (max(vec3<f32>(1.0 - roughness), f0) - f0) * f;
}

// Karis' analytic split-sum approximation of the environment BRDF.
fn envBRDFApprox(f0: vec3<f32>, roughness: f32, NoV: f32) -> vec3<f32> {
  let c0 = vec4<f32>(-1.0, -0.0275, -0.572, 0.022);
  let c1 = vec4<f32>(1.0, 0.0425, 1.04, -0.04);
  let r = roughness * c0 + c1;
  let a004 = min(r.x * r.x, exp2(-9.28 * NoV)) * r.x + r.y;
  let ab = vec2<f32>(-1.04, 1.04) * a004 + r.zw;
  return f0 * ab.x + vec3<f32>(ab.y);
}

fn disneyDiffuse(NoV: f32, NoL: f32, VoH: f32, roughness: f32) -> f32 {
  let fd90 = 0.5 + 2.0 * roughness * VoH * VoH;
  let lightScatter = 1.0 + (fd90 - 1.0) * pow(1.0 - NoL, 5.0);
  let viewScatter = 1.0 + (fd90 - 1.0) * pow(1.0 - NoV, 5.0);
  return lightScatter * viewScatter;
}

/** Direct illumination from one light. N, V, L must be unit vectors. */
fn directBRDF(
  N: vec3<f32>, V: vec3<f32>, L: vec3<f32>,
  baseColor: vec3<f32>, metallic: f32, roughness: f32,
  clearcoat: f32, coatRoughness: f32,
  radiance: vec3<f32>
) -> vec3<f32> {
  let NoL = max(dot(N, L), 0.0);
  if (NoL <= 0.0) { return vec3<f32>(0.0); }
  let NoV = max(dot(N, V), 1e-4);
  let H = normalize(V + L);
  let NoH = max(dot(N, H), 0.0);
  let VoH = max(dot(V, H), 0.0);
  let f0 = mix(vec3<f32>(0.04), baseColor, metallic);
  let fresnel = F_Schlick(VoH, f0);
  let D = D_GGX(NoH, roughness);
  let Vis = V_SmithGGXCorrelated(NoV, NoL, roughness);
  let spec = D * Vis * fresnel;
  let diff = baseColor * (1.0 - metallic) * (1.0 / PI) *
             disneyDiffuse(NoV, NoL, VoH, roughness);
  var result = (diff + spec) * NoL;

  if (clearcoat > 0.001) {
    let cr = max(coatRoughness, 0.025);
    let Fc = F_SchlickScalar(VoH, 0.04);
    let Dc = D_GGX(NoH, cr);
    let Vc = V_SmithGGXCorrelated(NoV, NoL, cr);
    let coatSpec = vec3<f32>(Dc * Vc * Fc * clearcoat);
    result = result * (1.0 - clearcoat * Fc) + coatSpec * NoL;
  }
  return result * radiance;
}

/** Image-based lighting: prefiltered radiance + a diffuse irradiance cube. */
fn shadeIBL(
  N: vec3<f32>, V: vec3<f32>,
  baseColor: vec3<f32>, metallic: f32, roughness: f32, ao: f32,
  clearcoat: f32, coatRoughness: f32, specOcclusion: f32
) -> vec3<f32> {
  let NoV = clamp(dot(N, V), 1e-4, 1.0);
  let R = reflect(-V, N);
  let f0 = mix(vec3<f32>(0.04), baseColor, metallic);
  let fresnel = F_SchlickRoughness(NoV, f0, roughness);
  let maxMip = F.envParams.x;
  let pre = textureSampleLevel(envMap, envSampler, R, roughness * maxMip).rgb;
  let specBRDF = envBRDFApprox(f0, roughness, NoV);
  let spec = pre * specBRDF * specOcclusion;
  let irr = textureSampleLevel(irradianceMap, envSampler, N, 0.0).rgb;
  let diffuse = irr * baseColor * (1.0 - metallic) * ao;
  var result = diffuse + spec * mix(1.0, ao, 0.85);

  if (clearcoat > 0.001) {
    let coatR = clamp(coatRoughness, 0.025, 1.0);
    let preC = textureSampleLevel(envMap, envSampler, R, coatR * maxMip).rgb;
    let Fcoat = F_SchlickScalar(NoV, 0.04);
    // Coat reflections attenuate by the amount of coat Fresnel.
    result = result * (1.0 - clearcoat * Fcoat) +
             preC * clearcoat * Fcoat * ao * 0.85;
  }
  return result;
}

// ---------------------------------------------------------------------------
// Shadows
// ---------------------------------------------------------------------------

fn shadowVisibility(worldPos: vec3<f32>, N: vec3<f32>) -> f32 {
  let pos = worldPos + N * F.shadowParams.z;
  let clip = F.shadowViewProj * vec4<f32>(pos, 1.0);
  if (clip.w <= 0.0) { return 1.0; }
  let ndc = clip.xyz / clip.w;
  let uv = vec2<f32>(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
  if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0 || ndc.z <= 0.0 || ndc.z >= 1.0) {
    return 1.0;
  }
  let depth = ndc.z - F.shadowParams.y;
  let texel = F.shadowParams.x;
  // Rotate a small Vogel disk per pixel; the comparison sampler filters each tap.
  let rot = hash12(uv * F.resolution.xy) * 6.28318530718;
  var sum = 0.0;
  let radius = 2.2;
  for (var i = 0; i < 9; i++) {
    let fi = f32(i);
    let r = sqrt((fi + 0.5) / 9.0) * radius;
    let a = fi * 2.39996323 + rot;
    let offs = vec2<f32>(cos(a), sin(a)) * r * texel;
    sum += textureSampleCompareLevel(shadowMap, shadowSampler, uv + offs, depth);
  }
  let pcf = sum / 9.0;
  return mix(1.0, pcf, clamp(F.shadowParams.w, 0.0, 1.0));
}

fn pointLightAttenuation(worldPos: vec3<f32>, lightPos: vec3<f32>, radius: f32) -> f32 {
  let d = lightPos - worldPos;
  let dist2 = dot(d, d);
  let dist = sqrt(max(dist2, 1e-4));
  let win = clamp(1.0 - pow(dist / max(radius, 1e-3), 4.0), 0.0, 1.0);
  return win * win / (dist2 + 0.35);
}

/** All local lights; only four are supported, enough for launch-pad floodlights. */
fn directLights(
  N: vec3<f32>, V: vec3<f32>, worldPos: vec3<f32>,
  baseColor: vec3<f32>, metallic: f32, roughness: f32,
  clearcoat: f32, coatRoughness: f32
) -> vec3<f32> {
  var sum = vec3<f32>(0.0);
  for (var i = 0; i < 4; i++) {
    let pos = F.pointPos[i].xyz;
    let radius = F.pointPos[i].w;
    let tint = F.pointColor[i].rgb;
    if (radius > 0.0 && luminance(tint) > 1e-5) {
      let toLight = pos - worldPos;
      let dist = length(toLight);
      let L = toLight / max(dist, 1e-4);
      let atten = pointLightAttenuation(worldPos, pos, radius);
      if (atten > 1e-5) {
        sum += directBRDF(N, V, L, baseColor, metallic, roughness, clearcoat, coatRoughness, tint) * atten;
      }
    }
  }
  return sum;
}

// ---------------------------------------------------------------------------
// Atmosphere-aware height fog
// ---------------------------------------------------------------------------

fn applyFog(colorIn: vec3<f32>, worldPos: vec3<f32>) -> vec3<f32> {
  let cam = F.cameraPos.xyz;
  let delta = worldPos - cam;
  let dist = length(delta);
  let dy = delta.y;
  let density = F.fogParams.x;
  let falloff = F.fogParams.y;
  let base = F.fogParams.z;
  let camHeight = max(cam.y - base, 0.0);
  var tau = 0.0;
  if (abs(dy) < 0.05) {
    tau = density * exp(-falloff * camHeight) * dist;
  } else {
    tau = density * exp(-falloff * camHeight) *
          (1.0 - exp(-falloff * dy)) / (falloff * dy) * dist;
  }
  tau = clamp(tau, 0.0, 18.0);
  let amount = (1.0 - exp(-tau)) * F.fogParams.w;
  let viewDir = delta / max(dist, 1e-4);
  let towardSun = max(dot(viewDir, F.sunDir.xyz), 0.0);
  let glow = pow(towardSun, 6.0) * F.fogColor.w + pow(towardSun, 48.0) * F.fogColor.w * 1.4;
  let sunTint = F.cloudC.rgb;
  let fogCol = F.fogColor.rgb + sunTint * glow * 0.55;
  return mix(colorIn, fogCol, amount);
}

/** Small-scale surface breakup used by painted and bare-metal materials. */
fn detailNormal(N: vec3<f32>, worldPos: vec3<f32>, strength: f32, scale: f32) -> vec3<f32> {
  if (strength <= 0.0001) { return N; }
  let p = worldPos * scale;
  let e = 0.07;
  let n0 = noise3(p);
  let g = vec3<f32>(
    noise3(p + vec3<f32>(e, 0.0, 0.0)) - n0,
    noise3(p + vec3<f32>(0.0, e, 0.0)) - n0,
    noise3(p + vec3<f32>(0.0, 0.0, e)) - n0
  ) / e;
  let tangent = g - N * dot(g, N);
  return normalize(N - tangent * (strength * 0.085));
}
