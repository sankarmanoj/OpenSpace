// Pookoo — directional shadow-map depth pass.

struct ShadowFrame {
  lightViewProj: mat4x4<f32>,
};

struct ShadowObject {
  model: mat4x4<f32>,
};

@group(0) @binding(0) var<uniform> S: ShadowFrame;
@group(1) @binding(0) var<uniform> O: ShadowObject;

@vertex
fn vs_shadow(@location(0) position: vec3<f32>) -> @builtin(position) vec4<f32> {
  return S.lightViewProj * O.model * vec4<f32>(position, 1.0);
}
