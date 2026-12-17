// Bloom prefilter, downsample and upsample passes.

struct VOut {
  @builtin(position) pos: vec4<f32>,
  @location(0) uv: vec2<f32>,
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
  o.uv = vec2<f32>(xy.x * 0.5 + 0.5, 0.5 - xy.y * 0.5);
  return o;
}

@group(0) @binding(0) var srcTex: texture_2d<f32>;
@group(0) @binding(1) var srcSamp: sampler;

@fragment
fn fs_prefilter(input: VOut) -> @location(0) vec4<f32> {
  let dims = vec2<f32>(textureDimensions(srcTex));
  let texel = 1.0 / dims;
  let uv = input.uv;
  var c = textureSample(srcTex, srcSamp, uv + vec2<f32>(-0.5, -0.5) * texel).rgb;
  c += textureSample(srcTex, srcSamp, uv + vec2<f32>(0.5, -0.5) * texel).rgb;
  c += textureSample(srcTex, srcSamp, uv + vec2<f32>(0.5, 0.5) * texel).rgb;
  c += textureSample(srcTex, srcSamp, uv + vec2<f32>(-0.5, 0.5) * texel).rgb;
  c *= 0.25;

  let lum = dot(c, vec3<f32>(0.2126, 0.7152, 0.0722));
  let threshold = 1.10;
  let knee = 0.48;
  let soft = clamp(lum - threshold + knee, 0.0, 2.0 * knee);
  let contribution = max(soft * soft / (4.0 * knee + 1e-4), lum - threshold) / max(lum, 1e-4);
  c *= max(contribution, 0.0);
  c = min(c, vec3<f32>(40.0));
  return vec4<f32>(c, 1.0);
}

@fragment
fn fs_downsample(input: VOut) -> @location(0) vec4<f32> {
  let texel = 1.0 / vec2<f32>(textureDimensions(srcTex));
  let uv = input.uv;
  var c = textureSample(srcTex, srcSamp, uv + vec2<f32>(-0.5, -0.5) * texel).rgb;
  c += textureSample(srcTex, srcSamp, uv + vec2<f32>(0.5, -0.5) * texel).rgb;
  c += textureSample(srcTex, srcSamp, uv + vec2<f32>(0.5, 0.5) * texel).rgb;
  c += textureSample(srcTex, srcSamp, uv + vec2<f32>(-0.5, 0.5) * texel).rgb;
  return vec4<f32>(c * 0.25, 1.0);
}

@fragment
fn fs_upsample(input: VOut) -> @location(0) vec4<f32> {
  let texel = 1.0 / vec2<f32>(textureDimensions(srcTex));
  let uv = input.uv;
  var c = textureSample(srcTex, srcSamp, uv).rgb * 4.0;
  c += textureSample(srcTex, srcSamp, uv + vec2<f32>(-texel.x, 0.0)).rgb * 2.0;
  c += textureSample(srcTex, srcSamp, uv + vec2<f32>(texel.x, 0.0)).rgb * 2.0;
  c += textureSample(srcTex, srcSamp, uv + vec2<f32>(0.0, -texel.y)).rgb * 2.0;
  c += textureSample(srcTex, srcSamp, uv + vec2<f32>(0.0, texel.y)).rgb * 2.0;
  c += textureSample(srcTex, srcSamp, uv + vec2<f32>(-texel.x, -texel.y)).rgb;
  c += textureSample(srcTex, srcSamp, uv + vec2<f32>(texel.x, -texel.y)).rgb;
  c += textureSample(srcTex, srcSamp, uv + vec2<f32>(-texel.x, texel.y)).rgb;
  c += textureSample(srcTex, srcSamp, uv + vec2<f32>(texel.x, texel.y)).rgb;
  return vec4<f32>(c / 16.0, 1.0);
}
