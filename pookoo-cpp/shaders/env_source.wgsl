// Pookoo — renders the procedural sky into a cubemap face for IBL baking.
//#include "noise.wgsl"
//#include "sky_model.wgsl"

struct EnvParams {
  sunDir: vec4<f32>,       // xyz, w sky intensity
  sunColor: vec4<f32>,     // direct sun radiance
  cloudA: vec4<f32>,
  cloudB: vec4<f32>,
  cloudC: vec4<f32>,
  cloudD: vec4<f32>,
  atmos: vec4<f32>,
  sunDisc: vec4<f32>,
  face: vec4<f32>,         // face, eye height, time, disk scale
  resolution: vec4<f32>,
};

@group(0) @binding(0) var<uniform> E: EnvParams;

struct VSOut {
  @builtin(position) pos: vec4<f32>,
  @location(0) uv: vec2<f32>,
};

@vertex
fn vs_env(@builtin(vertex_index) vi: u32) -> VSOut {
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

fn envDirection(face: i32, uv: vec2<f32>) -> vec3<f32> {
  let s = uv.x * 2.0 - 1.0;
  let t = uv.y * 2.0 - 1.0;
  var dir = vec3<f32>(0.0);
  switch (face) {
    case 0: { dir = vec3<f32>(1.0, -t, -s); }   // +X
    case 1: { dir = vec3<f32>(-1.0, -t, s); }   // -X
    case 2: { dir = vec3<f32>(s, 1.0, t); }     // +Y
    case 3: { dir = vec3<f32>(s, -1.0, -t); }   // -Y
    case 4: { dir = vec3<f32>(s, -t, 1.0); }    // +Z
    default: { dir = vec3<f32>(-s, -t, -1.0); } // -Z
  }
  return normalize(dir);
}

@fragment
fn fs_env(input: VSOut) -> @location(0) vec4<f32> {
  let dir = envDirection(i32(E.face.x), input.uv);
  var cfg: SkyConfig;
  cfg.sunDir = normalize(E.sunDir.xyz);
  cfg.sunColor = E.sunColor.rgb;
  cfg.cloudA = E.cloudA;
  cfg.cloudB = E.cloudB;
  cfg.cloudC = E.cloudC;
  cfg.cloudD = E.cloudD;
  cfg.atmos = E.atmos;
  cfg.sunDisc = E.sunDisc;
  cfg.eye = vec3<f32>(0.0, E.face.y, 0.0);
  cfg.time = E.face.z;
  cfg.diskScale = E.face.w;
  let col = skyRadiance(dir, cfg);
  return vec4<f32>(col, 1.0);
}
