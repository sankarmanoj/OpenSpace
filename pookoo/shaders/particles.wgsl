// Pookoo — instanced, soft, camera-facing steam and vapour billboards.
//#include "noise.wgsl"
//#include "sky_model.wgsl"
//#include "common.wgsl"

@group(0) @binding(6) var sceneDepthTex: texture_2d<f32>;
@group(0) @binding(7) var particleNoiseTex: texture_2d<f32>;
@group(0) @binding(8) var particleRepeatSampler: sampler;

struct ParticleIn {
  @location(4) origin: vec3<f32>,
  @location(5) velocity: vec3<f32>,
  @location(6) timing: vec4<f32>,  // phase (s), lifetime (s), size start, size end
  @location(7) style: vec4<f32>,   // opacity, spin speed, seed, aspect
  @location(8) tint: vec4<f32>,    // rgb tint, turbulence in metres
};

struct ParticleOut {
  @builtin(position) clip: vec4<f32>,
  @location(0) uv: vec2<f32>,
  @location(1) worldPos: vec3<f32>,
  @location(2) info: vec4<f32>,    // fade opacity, seed, normalised age, turbulence
  @location(3) tint: vec4<f32>,
};

@vertex
fn vs_particle(@builtin(vertex_index) vi: u32, inst: ParticleIn) -> ParticleOut {
  var corners = array<vec2<f32>, 6>(
    vec2<f32>(-1.0, -1.0), vec2<f32>(1.0, -1.0), vec2<f32>(-1.0, 1.0),
    vec2<f32>(1.0, -1.0), vec2<f32>(1.0, 1.0), vec2<f32>(-1.0, 1.0)
  );
  let quad = corners[vi];
  let lifetime = max(inst.timing.y, 0.1);
  let u = fract(F.cameraPos.w / lifetime + inst.timing.x);
  let age = u * lifetime;
  let seed = inst.style.z;
  let turbulence = inst.tint.w;

  var center = inst.origin + inst.velocity * age;
  center.x += sin(age * 0.55 + seed * 37.0) * turbulence * (0.55 + age * 0.1);
  center.z += cos(age * 0.47 + seed * 29.0) * turbulence * (0.45 + age * 0.08);
  center.y += sin(age * 0.4 + seed * 11.0) * turbulence * 0.25;

  var size = mix(inst.timing.z, inst.timing.w, smoothstep(0.0, 0.74, u));
  // Limit the angular size of puffs close to the lens; this protects fill rate
  // and stops a single puff from blanketing the whole frame up close.
  let centerDist = length(center - F.cameraPos.xyz);
  size = min(size, max(0.45, centerDist * 0.24));
  let fade = smoothstep(0.0, 0.13, u) * (1.0 - smoothstep(0.5, 1.0, u));

  // Camera basis from the rows of the view rotation (column-major WGSL storage).
  let right = normalize(vec3<f32>(F.view[0][0], F.view[1][0], F.view[2][0]));
  let up = normalize(vec3<f32>(F.view[0][1], F.view[1][1], F.view[2][1]));
  let spin = seed * 6.2831853 + age * inst.style.y + sin(age * 0.63 + seed * 21.0) * 0.24;
  let cs = cos(spin);
  let sn = sin(spin);
  let q = vec2<f32>(quad.x * inst.style.w, quad.y);
  let rotated = vec2<f32>(q.x * cs - q.y * sn, q.x * sn + q.y * cs);
  let world = center + right * (rotated.x * size) + up * (rotated.y * size);

  var o: ParticleOut;
  o.clip = F.viewProj * vec4<f32>(world, 1.0);
  o.uv = quad;
  o.worldPos = world;
  o.info = vec4<f32>(fade * inst.style.x, seed, u, turbulence);
  o.tint = inst.tint;
  return o;
}

@fragment
fn fs_particle(in: ParticleOut) -> @location(0) vec4<f32> {
  let p = in.uv;
  let r = length(p);
  let seed = in.info.y;
  let timeDrift = F.cameraPos.w * 0.05;
  // Three texture lookups replace the analytic fbm; steam can cover a lot of screen
  // during close camera moves, so keeping this fragment cheap matters for fill rate.
  let nMain = textureSample(particleNoiseTex, particleRepeatSampler,
    p * 0.36 + vec2<f32>(seed * 3.71 + timeDrift * 0.08, seed * 5.13 - timeDrift * 0.22)).r;
  let nFine = textureSample(particleNoiseTex, particleRepeatSampler,
    p * 0.72 + vec2<f32>(seed * 7.31 - timeDrift * 0.13, seed * 2.93 + timeDrift * 0.07)).g;
  let radial = 1.0 - smoothstep(0.28, 1.0, r);
  let body = smoothstep(0.26, 0.76, nMain * 0.68 + nFine * 0.32 + radial * 0.14 - (1.0 - radial) * 0.32);
  var alpha = in.info.x * body * radial;

  // Soft particle fade against the resolved opaque depth.
  let screenUV = in.clip.xy / F.resolution.xy;
  let sceneZ = textureSampleLevel(sceneDepthTex, envSampler, screenUV, 0.0).r;
  let camDist = length(in.worldPos - F.cameraPos.xyz);
  alpha *= clamp((sceneZ - camDist) / 2.4, 0.0, 1.0);
  if (alpha < 0.002) { discard; }

  // Texture-based sunlight, matching the cloud palette so the steam sits in the scene.
  let lightSample = textureSample(particleNoiseTex, particleRepeatSampler,
    p * 0.38 + vec2<f32>(seed * 4.19 + 0.31, seed * 6.07 - timeDrift * 0.19 + 0.27)).b;
  let lit = clamp(0.4 + (nMain - lightSample) * 3.4 + p.y * 0.16, 0.0, 1.0);
  let sunHeight = max(normalize(F.sunDir.xyz).y, 0.0);
  // Steam is nearly neutral: warm cream where the sun catches it, blue-grey in shade.
  let warm = vec3<f32>(1.16, 0.95, 0.79) * (0.84 + 1.1 * sunHeight);
  let cool = vec3<f32>(0.29, 0.33, 0.43);
  var col = in.tint.rgb * mix(cool, warm, lit);
  // A little forward glow when the puff is between the camera and the sun.
  let viewDir = normalize(in.worldPos - F.cameraPos.xyz);
  col += warm * pow(max(dot(viewDir, -normalize(F.sunDir.xyz)), 0.0), 5.0) * 0.12;
  col *= 1.05;
  let fog = 1.0 - exp(-camDist * 0.00022);
  col = mix(col, F.fogColor.rgb, fog * 0.8);
  return vec4<f32>(max(col, vec3<f32>(0.0)), clamp(alpha, 0.0, 1.0));
}
