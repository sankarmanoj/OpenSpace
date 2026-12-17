// Final cinematic composite: bloom, lens flare, ACES tonemap, grade and grain.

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

struct Post {
  params: vec4<f32>, // x exposure, y bloom strength, z saturation, w vignette
  screen: vec4<f32>, // x width, y height, z time, w grain
  sun: vec4<f32>,    // x screen u, y screen v, z visibility, w aspect
  flash: vec4<f32>,  // x flash, y fade to black, z chromatic aberration, w unused
};

@group(0) @binding(0) var hdrTex: texture_2d<f32>;
@group(0) @binding(1) var bloomTex: texture_2d<f32>;
@group(0) @binding(2) var samp: sampler;
@group(0) @binding(3) var<uniform> POST: Post;

fn hash12(p: vec2<f32>) -> f32 {
  var p3 = fract(vec3<f32>(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
}

fn acesFilm(x: vec3<f32>) -> vec3<f32> {
  return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), vec3<f32>(0.0), vec3<f32>(1.0));
}

@fragment
fn fs_composite(input: VOut) -> @location(0) vec4<f32> {
  let uv = input.uv;
  let dir = uv - vec2<f32>(0.5, 0.5);
  let ca = POST.flash.z * dot(dir, dir);

  // Chromatic aberration grows toward the edges of the lens.
  let cr = textureSample(hdrTex, samp, uv - dir * ca).r;
  let cg = textureSample(hdrTex, samp, uv).g;
  let cb = textureSample(hdrTex, samp, uv + dir * ca).b;
  var hdr = vec3<f32>(cr, cg, cb);

  let bloom = textureSample(bloomTex, samp, uv).rgb;
  hdr += bloom * POST.params.y;

  // Analytic anamorphic sun flare.
  let sunVis = POST.sun.z;
  if (sunVis > 0.001) {
    let asp = POST.sun.w;
    let sunUV = POST.sun.xy;
    let ds = (uv - sunUV) * vec2<f32>(asp, 1.0);
    let dist = length(ds);
    let streak = exp(-abs(ds.y) * 190.0) * exp(-abs(ds.x) * 1.15) * (1.0 - smoothstep(0.55, 1.0, abs(ds.x)));
    let halo = exp(-dist * 7.5) * 0.028;
    let axis = vec2<f32>(0.5, 0.5) - sunUV;
    let gp1 = (uv - (sunUV + axis * 0.82)) * vec2<f32>(asp, 1.0);
    let gp2 = (uv - (sunUV + axis * 1.55)) * vec2<f32>(asp, 1.0);
    let gp3 = (uv - (sunUV + axis * 2.35)) * vec2<f32>(asp, 1.0);
    let ghost1 = exp(-dot(gp1, gp1) * 1300.0) * 0.075;
    let ghost2 = exp(-dot(gp2, gp2) * 500.0) * 0.045;
    let ghost3 = exp(-dot(gp3, gp3) * 2600.0) * 0.06;
    let ringArg = length(gp2) - 0.065;
    let ring1 = exp(-(ringArg * ringArg) * 4200.0) * 0.017;
    let flareCol = vec3<f32>(1.0, 0.66, 0.36);
    let flareCool = vec3<f32>(0.35, 0.62, 1.0);
    hdr += (flareCol * (streak * 0.55 + halo + ghost1 + ghost3) + flareCool * (ghost2 + ring1)) * sunVis;
  }

  hdr *= POST.params.x;
  var col = acesFilm(hdr);

  // White-hot flash for transitions.
  col = mix(col, vec3<f32>(1.0, 0.965, 0.91), clamp(POST.flash.x, 0.0, 1.0));

  // Grade: gentle saturation and contrast.
  let luma = dot(col, vec3<f32>(0.2126, 0.7152, 0.0722));
  col = mix(vec3<f32>(luma), col, POST.params.z);
  col = clamp(col, vec3<f32>(0.0), vec3<f32>(1.0));
  col = mix(col, col * col * (3.0 - 2.0 * col), 0.26);

  // Vignette.
  let vd = length(dir * vec2<f32>(1.0, 1.08));
  let vig = 1.0 - POST.params.w * smoothstep(0.32, 0.84, vd);
  col *= vig;

  // Fine grain doubles as dithering against gradient banding.
  let grain = hash12(uv * POST.screen.xy + vec2<f32>(POST.screen.z * 57.0, POST.screen.z * 23.0));
  col += vec3<f32>((grain - 0.5) * POST.screen.w);

  // Fade to black, then encode for the sRGB canvas.
  col *= 1.0 - clamp(POST.flash.y, 0.0, 1.0);
  col = pow(max(col, vec3<f32>(0.0)), vec3<f32>(1.0 / 2.2));
  return vec4<f32>(col, 1.0);
}
