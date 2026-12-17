// Pookoo — roughness-prefiltered specular radiance and diffuse irradiance cubemaps.
//#include "noise.wgsl"

struct FilterParams {
  face: f32,
  roughness: f32,
  width: f32,
  height: f32,
};

@group(0) @binding(0) var srcCube: texture_cube<f32>;
@group(0) @binding(1) var srcSampler: sampler;
@group(0) @binding(2) var<uniform> P: FilterParams;

struct VSOut {
  @builtin(position) pos: vec4<f32>,
  @location(0) uv: vec2<f32>,
};

@vertex
fn vs_filter(@builtin(vertex_index) vi: u32) -> VSOut {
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

fn filterDirection(face: i32, uv: vec2<f32>) -> vec3<f32> {
  let s = uv.x * 2.0 - 1.0;
  let t = uv.y * 2.0 - 1.0;
  var dir = vec3<f32>(0.0);
  switch (face) {
    case 0: { dir = vec3<f32>(1.0, -t, -s); }
    case 1: { dir = vec3<f32>(-1.0, -t, s); }
    case 2: { dir = vec3<f32>(s, 1.0, t); }
    case 3: { dir = vec3<f32>(s, -1.0, -t); }
    case 4: { dir = vec3<f32>(s, -t, 1.0); }
    default: { dir = vec3<f32>(-s, -t, -1.0); }
  }
  return normalize(dir);
}

fn radicalInverse(bitsIn: u32) -> f32 {
  var bits = bitsIn;
  bits = (bits << 16u) | (bits >> 16u);
  bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xAAAAAAAAu) >> 1u);
  bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xCCCCCCCCu) >> 2u);
  bits = ((bits & 0x0F0F0F0Fu) << 4u) | ((bits & 0xF0F0F0F0u) >> 4u);
  bits = ((bits & 0x00FF00FFu) << 8u) | ((bits & 0xFF00FF00u) >> 8u);
  return f32(bits) * 2.3283064365386963e-10;
}

fn hammersley(i: u32, n: u32) -> vec2<f32> {
  return vec2<f32>(f32(i) / f32(n), radicalInverse(i));
}

fn tangentFrame(n: vec3<f32>) -> mat3x3<f32> {
  let up = select(vec3<f32>(0.0, 1.0, 0.0), vec3<f32>(1.0, 0.0, 0.0), abs(n.y) > 0.999);
  let t = normalize(cross(up, n));
  let b = cross(n, t);
  return mat3x3<f32>(t, b, n);
}

fn importanceSampleGGX(xi: vec2<f32>, roughness: f32, frame: mat3x3<f32>) -> vec3<f32> {
  let a = roughness * roughness;
  let phi = 6.28318530718 * xi.x;
  let cosTheta = sqrt((1.0 - xi.y) / (1.0 + (a * a - 1.0) * xi.y));
  let sinTheta = sqrt(max(1.0 - cosTheta * cosTheta, 0.0));
  let local = vec3<f32>(cos(phi) * sinTheta, sin(phi) * sinTheta, cosTheta);
  return normalize(frame * local);
}

@fragment
fn fs_prefilter(input: VSOut) -> @location(0) vec4<f32> {
  let face = i32(P.face);
  let N = filterDirection(face, input.uv);
  let roughness = max(P.roughness, 0.0);
  if (roughness < 0.002) {
    return vec4<f32>(textureSampleLevel(srcCube, srcSampler, N, 0.0).rgb, 1.0);
  }
  let frame = tangentFrame(N);
  const SAMPLES: u32 = 20u;
  var sum = vec3<f32>(0.0);
  var weight = 0.0;
  for (var i = 0u; i < SAMPLES; i++) {
    let H = importanceSampleGGX(hammersley(i, SAMPLES), roughness, frame);
    let L = 2.0 * dot(N, H) * H - N;
    let NoL = max(dot(N, L), 0.0);
    if (NoL > 0.0) {
      sum += textureSampleLevel(srcCube, srcSampler, L, 0.0).rgb * NoL;
      weight += NoL;
    }
  }
  return vec4<f32>(sum / max(weight, 1e-4), 1.0);
}

@fragment
fn fs_irradiance(input: VSOut) -> @location(0) vec4<f32> {
  let face = i32(P.face);
  let N = filterDirection(face, input.uv);
  let frame = tangentFrame(N);
  const SAMPLES: u32 = 48u;
  var sum = vec3<f32>(0.0);
  for (var i = 0u; i < SAMPLES; i++) {
    let xi = hammersley(i, SAMPLES);
    let r = sqrt(xi.x);
    let phi = 6.28318530718 * xi.y;
    let local = vec3<f32>(r * cos(phi), r * sin(phi), sqrt(max(1.0 - xi.x, 0.0)));
    let L = normalize(vec3<f32>(
      frame[0] * local.x + frame[1] * local.y + frame[2] * local.z
    ));
    sum += textureSampleLevel(srcCube, srcSampler, L, 0.0).rgb;
  }
  return vec4<f32>(sum / f32(SAMPLES), 1.0);
}
