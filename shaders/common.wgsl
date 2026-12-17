// Shared uniforms and noise helpers, prepended to all scene shaders by tools/embed_shaders.py.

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

fn hash33(p: vec3<f32>) -> vec3<f32> {
  var p3 = fract(p * vec3<f32>(0.1031, 0.1030, 0.0973));
  p3 += dot(p3, p3.yxz + 33.33);
  return fract((p3.xxy + p3.yxx) * p3.zyx);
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
