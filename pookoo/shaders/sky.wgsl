// Pookoo — procedural sky background drawn as a full-screen triangle.
//#include "noise.wgsl"
//#include "sky_model.wgsl"
//#include "common.wgsl"

struct SkyVSOut {
  @builtin(position) pos: vec4<f32>,
  @location(0) uv: vec2<f32>,
};

@vertex
fn vs_sky(@builtin(vertex_index) vi: u32) -> SkyVSOut {
  var corners = array<vec2<f32>, 3>(
    vec2<f32>(-1.0, -1.0),
    vec2<f32>(3.0, -1.0),
    vec2<f32>(-1.0, 3.0)
  );
  let xy = corners[vi];
  var o: SkyVSOut;
  o.pos = vec4<f32>(xy, 1.0, 1.0);
  o.uv = vec2<f32>(xy.x * 0.5 + 0.5, 0.5 - xy.y * 0.5);
  return o;
}

struct SkyFSOut {
  @location(0) color: vec4<f32>,
  @location(1) viewZ: f32,
};

@fragment
fn fs_sky(input: SkyVSOut) -> SkyFSOut {
  let ndc = vec2<f32>(input.uv.x * 2.0 - 1.0, 1.0 - input.uv.y * 2.0);
  // Build the world ray from the projection and the view rotation only. The
  // old inverse-view-projection path subtracts a far-plane point from the
  // camera position every frame; at orbital altitudes that translation can
  // perturb the direction and makes the procedural star field shimmer while
  // the camera tracks an altitude-changing craft. A rotation-only ray is
  // exactly translation-invariant, so the stars stay fixed as the engine
  // burns and the camera follows the pod's altitude.
  let cameraDir = vec3<f32>(ndc.x / F.proj[0][0], ndc.y / F.proj[1][1], -1.0);
  let dir = normalize(vec3<f32>(
    dot(F.view[0].xyz, cameraDir),
    dot(F.view[1].xyz, cameraDir),
    dot(F.view[2].xyz, cameraDir)
  ));
  let cfg = skyConfig(F.cameraPos.xyz);
  // Volumetric clouds are composited by the renderer's cloud pass after the
  // opaque scene; the background carries only the clear atmosphere.
  let col = skyRadianceClear(dir, cfg);
  var out: SkyFSOut;
  // A little blue-noise-like dithering removes banding in the subtle gradients.
  let dither = (hash12(input.pos.xy) - 0.5) / 255.0;
  out.color = vec4<f32>(max(col + dither, vec3<f32>(0.0)), 1.0);
  out.viewZ = 60000.0;
  return out;
}
