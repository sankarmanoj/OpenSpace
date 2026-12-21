// Pookoo — final in-engine UI overlay (2D HUD texture composited over the frame).

struct VOut {
  @builtin(position) pos: vec4<f32>,
  @location(0) uv: vec2<f32>,
};

@vertex
fn vs_overlay(@builtin(vertex_index) vi: u32) -> VOut {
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

@group(0) @binding(0) var uiTex: texture_2d<f32>;
@group(0) @binding(1) var samp: sampler;

@fragment
fn fs_overlay(input: VOut) -> @location(0) vec4<f32> {
  // The HUD is authored directly in display-referred sRGB, exactly like the
  // already-composited scene behind it. The pipeline blends it with straight
  // alpha, so no colour-space conversion belongs here.
  return textureSample(uiTex, samp, input.uv);
}
