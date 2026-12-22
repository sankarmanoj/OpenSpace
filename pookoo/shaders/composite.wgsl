// Pookoo — final cinematic composite: bloom, ACES, grade, grain, sRGB.

struct Post {
  params: vec4<f32>, // exposure, bloom intensity, saturation, contrast
  lens: vec4<f32>,   // vignette, grain, chromatic aberration, unused
  sun: vec4<f32>,    // sun uv x,y, aspect, time
  screen: vec4<f32>, // width, height, unused, unused
};

@group(0) @binding(0) var hdrTex: texture_2d<f32>;
@group(0) @binding(1) var samp: sampler;
@group(0) @binding(3) var bloom0: texture_2d<f32>;
@group(0) @binding(4) var bloom1: texture_2d<f32>;
@group(0) @binding(5) var bloom2: texture_2d<f32>;
@group(0) @binding(6) var bloom3: texture_2d<f32>;
@group(0) @binding(7) var bloom4: texture_2d<f32>;
@group(0) @binding(8) var bloom5: texture_2d<f32>;
@group(0) @binding(9) var<uniform> POST: Post;

struct VSOut {
  @builtin(position) pos: vec4<f32>,
  @location(0) uv: vec2<f32>,
};

@vertex
fn vs_composite(@builtin(vertex_index) vi: u32) -> VSOut {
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

fn hash12(p: vec2<f32>) -> f32 {
  var p3 = fract(vec3<f32>(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
}

fn acesFilmic(x: vec3<f32>) -> vec3<f32> {
  let a = 2.51;
  let b = 0.03;
  let c = 2.43;
  let d = 0.59;
  let e = 0.14;
  return clamp((x * (a * x + b)) / (x * (c * x + d) + e), vec3<f32>(0.0), vec3<f32>(1.0));
}

fn linearToSrgb(c: vec3<f32>) -> vec3<f32> {
  let lo = c * 12.92;
  let hi = 1.055 * pow(max(c, vec3<f32>(0.0)), vec3<f32>(1.0 / 2.4)) - 0.055;
  return select(hi, lo, c <= vec3<f32>(0.0031308));
}

fn sampleBloom(uv: vec2<f32>) -> vec3<f32> {
  var b = textureSample(bloom0, samp, uv).rgb * 1.0;
  b += textureSample(bloom1, samp, uv).rgb * 0.82;
  b += textureSample(bloom2, samp, uv).rgb * 0.66;
  b += textureSample(bloom3, samp, uv).rgb * 0.52;
  b += textureSample(bloom4, samp, uv).rgb * 0.40;
  b += textureSample(bloom5, samp, uv).rgb * 0.30;
  return b / 3.0;
}

@fragment
fn fs_composite(input: VSOut) -> @location(0) vec4<f32> {
  let uv = input.uv;
  let dir = uv - vec2<f32>(0.5, 0.5);
  let r2 = dot(dir, dir);

  // Chromatic aberration grows quadratically toward the lens edge.
  let ca = POST.lens.z * r2;
  let cr = textureSampleLevel(hdrTex, samp, uv - dir * ca, 0.0).r;
  let cg = textureSampleLevel(hdrTex, samp, uv, 0.0).g;
  let cb = textureSampleLevel(hdrTex, samp, uv + dir * ca, 0.0).b;
  var hdr = vec3<f32>(cr, cg, cb);

  // Bloom.
  hdr += sampleBloom(uv) * POST.params.y;

  hdr *= POST.params.x;
  var col = acesFilmic(hdr);

  // Gentle filmic grade: saturation, an S-curve, warm highlights and cool shadows.
  let luma = dot(col, vec3<f32>(0.2126, 0.7152, 0.0722));
  col = mix(vec3<f32>(luma), col, POST.params.z);
  col = clamp(col, vec3<f32>(0.0), vec3<f32>(1.0));
  col = mix(col, col * col * (3.0 - 2.0 * col), POST.params.w);
  let hi = smoothstep(0.50, 0.98, luma);
  let lo = 1.0 - smoothstep(0.02, 0.42, luma);
  col += vec3<f32>(0.014, 0.006, -0.008) * hi;
  col += vec3<f32>(-0.006, 0.0, 0.012) * lo;
  col = clamp(col, vec3<f32>(0.0), vec3<f32>(1.0));

  // Vignette.
  let vd = length(dir * vec2<f32>(1.0, 1.06));
  let vig = 1.0 - POST.lens.x * smoothstep(0.26, 0.82, vd);
  col *= vig;

  // Encode and add display-space grain / dither.
  col = linearToSrgb(col);
  let grain = hash12(uv * POST.screen.xy + vec2<f32>(POST.sun.w * 43.0, POST.sun.w * 17.0)) - 0.5;
  col += vec3<f32>(grain * POST.lens.y * 0.62);
  col += vec3<f32>((hash12(uv * POST.screen.xy + 13.17) - 0.5) / 255.0);
  return vec4<f32>(clamp(col, vec3<f32>(0.0), vec3<f32>(1.0)), 1.0);
}
