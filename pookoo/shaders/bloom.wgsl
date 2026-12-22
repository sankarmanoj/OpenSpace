// Pookoo — HDR bloom threshold, downsample chain and composite upsample sum.

struct BloomParams {
  texel: vec4<f32>,    // xy = 1/source size, z = threshold, w = knee
  sun: vec4<f32>,      // xy = sun uv, z = aspect, w = sun radius in UV (0 = off)
};

@group(0) @binding(0) var srcTex: texture_2d<f32>;
@group(0) @binding(1) var srcSamp: sampler;
@group(0) @binding(2) var<uniform> P: BloomParams;

struct VSOut {
  @builtin(position) pos: vec4<f32>,
  @location(0) uv: vec2<f32>,
};

@vertex
fn vs_bloom(@builtin(vertex_index) vi: u32) -> VSOut {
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

@fragment
fn fs_prefilter(input: VSOut) -> @location(0) vec4<f32> {
  let t = P.texel.xy;
  let uv = input.uv;
  let a = textureSample(srcTex, srcSamp, uv + t * vec2<f32>(-0.5, -0.5)).rgb;
  let b = textureSample(srcTex, srcSamp, uv + t * vec2<f32>(0.5, -0.5)).rgb;
  let c = textureSample(srcTex, srcSamp, uv + t * vec2<f32>(-0.5, 0.5)).rgb;
  let d = textureSample(srcTex, srcSamp, uv + t * vec2<f32>(0.5, 0.5)).rgb;
  // Karis weighting suppresses single-pixel fireflies.
  let wa = 1.0 / (1.0 + dot(a, vec3<f32>(0.2126, 0.7152, 0.0722)));
  let wb = 1.0 / (1.0 + dot(b, vec3<f32>(0.2126, 0.7152, 0.0722)));
  let wc = 1.0 / (1.0 + dot(c, vec3<f32>(0.2126, 0.7152, 0.0722)));
  let wd = 1.0 / (1.0 + dot(d, vec3<f32>(0.2126, 0.7152, 0.0722)));
  let col = (a * wa + b * wb + c * wc + d * wd) / (wa + wb + wc + wd);

  let lum = dot(col, vec3<f32>(0.2126, 0.7152, 0.0722));
  let threshold = P.texel.z;
  let knee = P.texel.w;
  let soft = clamp(lum - threshold + knee, 0.0, 2.0 * knee);
  let contribution = max(soft * soft / (4.0 * knee + 1e-4), lum - threshold) / max(lum, 1e-4);
  let c2 = col * max(contribution, 0.0);
  // The visible sun is a crisp disc, not a light source for bloom. Masking it
  // out here keeps the sun perfectly round instead of smearing it into a halo;
  // every other bright part of the scene still blooms normally.
  var sunMask = 1.0;
  if (P.sun.w > 0.0) {
    let sd = length((uv - P.sun.xy) * vec2<f32>(P.sun.z, 1.0));
    // Full zero covers the antialiased disc (the sky shader draws it out to
    // 1.06x the angular radius); the fade clears the 2x2 prefilter footprint
    // so no bright edge sample can leak back into the bloom chain.
    sunMask = smoothstep(P.sun.w * 1.10, P.sun.w * 1.20 + P.texel.y * 2.0, sd);
  }
  return vec4<f32>(min(c2 * sunMask, vec3<f32>(80.0)), 1.0);
}

@fragment
fn fs_downsample(input: VSOut) -> @location(0) vec4<f32> {
  let t = P.texel.xy;
  let uv = input.uv;
  let a = textureSample(srcTex, srcSamp, uv + t * vec2<f32>(-2.0, -2.0)).rgb;
  let b = textureSample(srcTex, srcSamp, uv + t * vec2<f32>(0.0, -2.0)).rgb;
  let c = textureSample(srcTex, srcSamp, uv + t * vec2<f32>(2.0, -2.0)).rgb;
  let d = textureSample(srcTex, srcSamp, uv + t * vec2<f32>(-2.0, 0.0)).rgb;
  let e = textureSample(srcTex, srcSamp, uv).rgb;
  let f = textureSample(srcTex, srcSamp, uv + t * vec2<f32>(2.0, 0.0)).rgb;
  let g = textureSample(srcTex, srcSamp, uv + t * vec2<f32>(-2.0, 2.0)).rgb;
  let h = textureSample(srcTex, srcSamp, uv + t * vec2<f32>(0.0, 2.0)).rgb;
  let i = textureSample(srcTex, srcSamp, uv + t * vec2<f32>(2.0, 2.0)).rgb;
  let j = textureSample(srcTex, srcSamp, uv + t * vec2<f32>(-1.0, -1.0)).rgb;
  let k = textureSample(srcTex, srcSamp, uv + t * vec2<f32>(1.0, -1.0)).rgb;
  let l = textureSample(srcTex, srcSamp, uv + t * vec2<f32>(-1.0, 1.0)).rgb;
  let m = textureSample(srcTex, srcSamp, uv + t * vec2<f32>(1.0, 1.0)).rgb;
  let col = e * 0.125 + (a + c + g + i) * 0.03125 + (b + d + f + h) * 0.0625 +
            (j + k + l + m) * 0.125;
  return vec4<f32>(col, 1.0);
}
