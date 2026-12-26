// Pookoo — world-space volumetric cloud layer.
//
// Runs after the opaque scene has been resolved and before transparent decals
// and particles are drawn. It reconstructs the view ray, intersects the vertical
// envelope of the cloud field at sky altitude and ray-marches a 3D noise field
// through it. Because the field lives in world space, the clouds hold their
// position in the sky: the camera moving, or the rocket climbing through the
// deck, produces true parallax and the deck can be flown through rather than
// painted on the sky.
//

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
  pointPos: array<vec4<f32>, 4>,
  pointColor: array<vec4<f32>, 4>,
  shadowParams: vec4<f32>,
  envParams: vec4<f32>,
  cloudOffset: vec4<f32>,     // xy world-space field offset (m), z nominal layer thickness (m), w unused
};

@group(0) @binding(0) var hdrTex: texture_2d<f32>;
@group(0) @binding(1) var viewZTex: texture_2d<f32>;
@group(0) @binding(2) var clampSamp: sampler;
@group(0) @binding(3) var<uniform> F: Frame;
@group(0) @binding(4) var cloudNoise: texture_3d<f32>;
@group(0) @binding(5) var cloudSamp: sampler;

struct VSOut {
  @builtin(position) pos: vec4<f32>,
  @location(0) uv: vec2<f32>,
};

@vertex
fn vs_cloud(@builtin(vertex_index) vi: u32) -> VSOut {
  var corners = array<vec2<f32>, 3>(
    vec2<f32>(-1.0, -1.0),
    vec2<f32>(3.0, -1.0),
    vec2<f32>(-1.0, 3.0)
  );
  let xy = corners[vi];
  var o: VSOut;
  o.pos = vec4<f32>(xy, 0.0, 1.0);
  o.uv = vec2<f32>(xy.x * 0.5 + 0.5, 0.5 - xy.y * 0.5);
  return o;
}

// Low-discrepancy screen-space dither for the ray-march start offsets. Keeping
// it static means cloud edges stay clean instead of boiling frame to frame.
fn interleavedGradientNoise(p: vec2<f32>) -> f32 {
  return fract(52.9829189 * fract(dot(p, vec2<f32>(0.06711056, 0.00583715))));
}

// A single flat slab makes every cumulus base sit on the same horizontal plane.
// The low-frequency weather sample instead sets a local base and depth for each
// bank, within these bounds. The ray-march envelope is the union of every
// possible local layer:
//   bottom = cloudAltitude - 0.5 * swing * cloudThickness
//   top    = cloudAltitude + (0.5 * swing + maxDepth) * cloudThickness
// With the default 1,750 m thickness that gives roughly 1,800-2,800 m bases,
// 3,000-5,100 m tops and a 1.9 * thickness marching envelope.
const CLOUD_BASE_SWING: f32 = 0.60;
const CLOUD_DEPTH_MIN: f32 = 0.70;
const CLOUD_DEPTH_MAX: f32 = 1.30;

struct CloudCfg {
  baseY: f32,
  thickness: f32,
  coverage: f32,
  density: f32,
  speed: f32,
  scale: f32,
  detail: f32,
  bias: f32,
  wind: vec2<f32>,
  sunDir: vec3<f32>,
  sunTint: vec3<f32>,
  ambient: vec3<f32>,
  phase: f32,
  sigma: f32,
};

fn cloudConfig(rd: vec3<f32>) -> CloudCfg {
  var c: CloudCfg;
  let sunDir = normalize(F.sunDir.xyz);
  let sunHeight = clamp(sunDir.y, 0.0, 1.0);
  let sunLum = dot(F.sunColor.rgb, vec3<f32>(0.2126, 0.7152, 0.0722));
  c.baseY = F.cloudA.z;
  c.thickness = max(F.cloudOffset.z, 100.0);
  c.coverage = clamp(F.cloudA.x, 0.0, 1.0);
  c.density = clamp(F.cloudA.y, 0.0, 1.0);
  c.speed = F.cloudA.w;
  c.scale = max(F.cloudB.x, 0.05);
  c.detail = clamp(F.cloudB.y, 0.0, 1.0);
  c.bias = F.cloudB.w;
  c.wind = vec2<f32>(F.cameraPos.w * c.speed, F.cameraPos.w * c.speed * 0.31);
  c.sunDir = sunDir;
  // Direct sunlight warms the lit side; the shade colour is the cool sky fill.
  c.sunTint = F.cloudC.rgb * (sunLum * (0.15 + 0.05 * sunHeight));
  c.ambient = F.cloudD.rgb * 0.74;
  // Forward-scattering lobe: edges toward the sun pick up a silver lining.
  let cosT = clamp(dot(rd, sunDir), -1.0, 1.0);
  let g = 0.55;
  let hg = (1.0 - g * g) / pow(max(1.0 + g * g - 2.0 * g * cosT, 1e-4), 1.5);
  c.phase = mix(1.0, hg * 0.32, 0.5);
  c.sigma = 0.0024 * c.density;
  return c;
}

// Density of the cloud medium at a world-space point, 0 in clear air, plus the
// sample's height within its local cloud layer. `dist` is the camera distance
// of the sample and drives a cheap level of detail: close clouds get the crisp
// erosive octaves, distant ones keep the broad body.
fn cloudMedium(p: vec3<f32>, c: CloudCfg, dist: f32) -> vec2<f32> {
  if (c.coverage <= 0.0001) { return vec2<f32>(0.0); }

  // At the default cloud scale one tile of the 3D texture spans about 6 km of
  // cloud, so the largest puffs are well over a kilometre across and each tile
  // contains four base cells.
  let baseFreq = 0.00010 * c.scale;
  let fieldOffset = F.cloudOffset.xy * baseFreq;
  var q = vec3<f32>(p.x, p.y * 1.3, p.z) * baseFreq + vec3<f32>(c.wind.x, 0.0, c.wind.y);
  q += vec3<f32>(fieldOffset.x, 0.0, fieldOffset.y);

  // A slow weather map opens clear lanes and thicker banks across the deck.
  let wq = vec3<f32>(p.x, 0.37, p.z) * baseFreq * 0.28 +
           vec3<f32>(c.wind.x * 0.35, 0.0, c.wind.y * 0.35) +
           vec3<f32>(3.1, 0.0, 1.7) + vec3<f32>(fieldOffset.x, 0.0, fieldOffset.y) * 0.28;
  let weatherSample = textureSampleLevel(cloudNoise, cloudSamp, wq, 0.0);
  let weather = weatherSample.r;

  // Skip the billow fetch where the weather map is already clear.
  if (weather + c.bias < 0.30) { return vec2<f32>(0.0); }

  // The weather fetch also carries a second, finer fBm field. It gently raises
  // and lowers the condensation level across the bank, while the weather field
  // itself controls how vertically developed each part of it is. A cloud that
  // sits lower therefore does not share its base with a wispy neighbour, and
  // cloud tops climb and fall independently as well.
  let layer = smoothstep(0.20, 0.80, weatherSample.a);
  let localBase = c.baseY + (layer - 0.5) * c.thickness * CLOUD_BASE_SWING;
  let localThickness = c.thickness * mix(CLOUD_DEPTH_MIN, CLOUD_DEPTH_MAX,
                                         smoothstep(0.32, 0.72, weather));
  let h = (p.y - localBase) / localThickness;
  if (h < 0.0 || h > 1.0) { return vec2<f32>(0.0); }

  let n = textureSampleLevel(cloudNoise, cloudSamp, q, 0.0);
  let shape = n.r * 0.90 + n.g * 0.10 + (weather - 0.5) * 0.70 + c.bias;
  let threshold = mix(0.76, 0.40, c.coverage) + 0.15 * smoothstep(0.25, 0.95, h);
  var d = smoothstep(threshold, threshold + 0.08, shape);

  // Flat dark base, billowing top: the density window narrows with height and
  // the erosion below breaks the top into cumulus turrets.
  d *= smoothstep(0.0, 0.04, h) * (1.0 - smoothstep(0.87, 1.0, h));
  if (d < 0.002) { return vec2<f32>(0.0); }

  // Billow detail that comes for free with the main 3D fetch. This keeps the
  // broad masses textured at every distance before the sharper LOD octaves.
  let bodyDetail = mix(n.b, n.a, 0.35);
  d = smoothstep(0.0, 0.55, d - (1.0 - bodyDetail) * 0.24 * c.detail);

  // A second, finer fetch of the billow channel tears the soft mass into
  // crisp cauliflower edges and wisps rather than one smeared blur. Skip it
  // once the sample is far enough that its octaves are smaller than a pixel.
  if (dist < 6500.0) {
    let fineQ = q * 3.7 + vec3<f32>(0.13, 0.57, 0.91);
    let fineSample = textureSampleLevel(cloudNoise, cloudSamp, fineQ, 0.0);
    let fine = mix(fineSample.b, fineSample.a, 0.35);
    d = smoothstep(0.0, 0.50, d - (1.0 - fine) * 0.55 * c.detail);
  }
  // A third, very fine scale gives close clouds a broken, curly edge instead
  // of a smooth airbrushed silhouette.
  if (dist < 3000.0) {
    let finerQ = q * 8.6 + vec3<f32>(0.71, 0.23, 0.47);
    let finer = textureSampleLevel(cloudNoise, cloudSamp, finerQ, 0.0);
    let edge = mix(finer.b, finer.a, 0.30);
    d = smoothstep(0.0, 0.48, d - (1.0 - edge) * 0.28 * c.detail);
  }
  return vec2<f32>(d, h);
}

// Density-only accessor for the short sun-direction extinction march.
fn cloudDensity(p: vec3<f32>, c: CloudCfg, dist: f32) -> f32 {
  return cloudMedium(p, c, dist).x;
}

// Beer-Lambert transmittance toward the sun, with a generous dual-lobe
// multiple-scattering lift so thick cloud cores still glow.
fn cloudSunTransmittance(p: vec3<f32>, c: CloudCfg, dist: f32) -> f32 {
  var od = 0.0;
  var q = p;
  var stepLen = 70.0;
  for (var i = 0; i < 4; i++) {
    q += c.sunDir * stepLen;
    od += cloudDensity(q, c, dist + stepLen) * c.sigma * stepLen;
    stepLen *= 1.7;
  }
  let beer = exp(-od);
  let multi = exp(-od * 0.22);
  return mix(beer, multi, 0.30);
}

fn cloudIntegrate(ro: vec3<f32>, rd: vec3<f32>, maxDist: f32, c: CloudCfg, jitter: f32) -> vec4<f32> {
  // Intersect the full envelope that contains every possible local layer;
  // cloudMedium() rejects samples outside the local base/top at each step.
  let baseY = c.baseY - 0.5 * CLOUD_BASE_SWING * c.thickness;
  let topY = c.baseY + (0.5 * CLOUD_BASE_SWING + CLOUD_DEPTH_MAX) * c.thickness;
  var tA = 0.0;
  var tB = 0.0;
  if (abs(rd.y) < 1e-5) {
    if (ro.y < baseY || ro.y > topY) { return vec4<f32>(0.0); }
    tA = 0.0;
    tB = maxDist;
  } else {
    let ia = (baseY - ro.y) / rd.y;
    let ib = (topY - ro.y) / rd.y;
    tA = min(ia, ib);
    tB = max(ia, ib);
  }
  let tNear = max(tA, 0.0);
  let tFar = min(tB, maxDist);
  if (tFar <= tNear) { return vec4<f32>(0.0); }

  // 64 steps at this minimum comfortably cross the expanded 1.9 * thickness
  // envelope even for a camera close to the local cloud layer.
  let dtMin = c.thickness * 0.030;
  // Never let a distant grazing ray take steps larger than the slab can
  // resolve; near the horizon that was what produced striped, undersampled
  // cloud bands. Close samples still use the smaller distance-scaled step.
  let dtMax = c.thickness * 0.14;
  var t = tNear;
  let firstStep = clamp(t * 0.025, dtMin, dtMax);
  t += firstStep * jitter;
  var trans = 1.0;
  var col = vec3<f32>(0.0);

  for (var i = 0; i < 64; i++) {
    if (t > tFar) { break; }
    let dt = clamp(t * 0.025, dtMin, dtMax);
    let p = ro + rd * t;
    let medium = cloudMedium(p, c, t);
    let d = medium.x;
    if (d > 0.02) {
      let h = clamp(medium.y, 0.0, 1.0);
      let sunT = cloudSunTransmittance(p, c, t);
      let ambient = c.ambient * mix(0.55, 1.0, smoothstep(0.05, 0.75, h));
      // Powder darkening keeps the interiors of dense puffs from blowing out.
      let powder = 1.0 - 0.45 * exp(-d * 5.0);
      let scatter = ambient + c.sunTint * sunT * c.phase * powder;
      let stepT = exp(-d * c.sigma * dt);
      col += trans * (1.0 - stepT) * scatter;
      trans *= stepT;
      if (trans < 0.02) { break; }
    }
    t += dt;
  }
  return vec4<f32>(col, 1.0 - trans);
}

@fragment
fn fs_cloud(input: VSOut) -> @location(0) vec4<f32> {
  let base = textureSampleLevel(hdrTex, clampSamp, input.uv, 0.0).rgb;
  if (F.cloudA.x <= 0.001 || F.cloudOffset.z <= 0.0) {
    return vec4<f32>(base, 1.0);
  }
  let ndc = vec2<f32>(input.uv.x * 2.0 - 1.0, 1.0 - input.uv.y * 2.0);
  let farPoint = F.invViewProj * vec4<f32>(ndc, 1.0, 1.0);
  let rd = normalize(farPoint.xyz / farPoint.w - F.cameraPos.xyz);
  let sceneDist = textureSampleLevel(viewZTex, clampSamp, input.uv, 0.0).r;
  let c = cloudConfig(rd);
  let jitter = interleavedGradientNoise(input.pos.xy);
  let cloud = cloudIntegrate(F.cameraPos.xyz, rd, max(sceneDist, 0.0), c, jitter);
  let col = base * (1.0 - cloud.a) + cloud.rgb;
  return vec4<f32>(max(col, vec3<f32>(0.0)), 1.0);
}
