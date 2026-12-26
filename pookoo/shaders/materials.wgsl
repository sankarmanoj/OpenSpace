// Pookoo — forward PBR, terrain, launch-pad concrete and ocean surface shaders.
//#include "noise.wgsl"
//#include "sky_model.wgsl"
//#include "common.wgsl"

@group(0) @binding(7) var surfaceNoiseTex: texture_2d<f32>;
@group(0) @binding(8) var surfaceRepeatSampler: sampler;
@group(0) @binding(9) var terrainMapTex: texture_2d<f32>;

struct VSIn {
  @location(0) position: vec3<f32>,
  @location(1) normal: vec3<f32>,
  @location(2) uv: vec2<f32>,
  @location(3) tangent: vec4<f32>,
};

struct VSOut {
  @builtin(position) clip: vec4<f32>,
  @location(0) worldPos: vec3<f32>,
  @location(1) worldNormal: vec3<f32>,
  @location(2) uv: vec2<f32>,
  @location(3) worldTangent: vec4<f32>,
};

@vertex
fn vs_main(input: VSIn) -> VSOut {
  var o: VSOut;
  let world = O.model * vec4<f32>(input.position, 1.0);
  o.worldPos = world.xyz;
  o.clip = F.viewProj * world;
  o.worldNormal = normalize(O.normalMat * input.normal);
  o.worldTangent = vec4<f32>(
    normalize((O.model * vec4<f32>(input.tangent.xyz, 0.0)).xyz),
    input.tangent.w
  );
  o.uv = input.uv;
  return o;
}

struct Surface {
  color: vec3<f32>,
  normal: vec3<f32>,
  metallic: f32,
  roughness: f32,
  ao: f32,
  clearcoat: f32,
  coatRoughness: f32,
  emissive: vec3<f32>,
  alpha: f32,
};

struct MRT {
  @location(0) color: vec4<f32>,
  @location(1) viewZ: f32,
};

fn shadeSurface(s: Surface, worldPos: vec3<f32>) -> vec3<f32> {
  let N = normalize(s.normal);
  let V = normalize(F.cameraPos.xyz - worldPos);
  let L = normalize(F.sunDir.xyz);
  let NoV = max(dot(N, V), 0.0);

  let visibility = shadowVisibility(worldPos, N);
  var col = directBRDF(
    N, V, L, s.color, s.metallic, s.roughness, s.clearcoat, s.coatRoughness,
    F.sunColor.rgb
  ) * visibility;
  col += directLights(
    N, V, worldPos, s.color, s.metallic, s.roughness, s.clearcoat, s.coatRoughness
  );

  // Specular gets slightly more occlusion than diffuse at grazing angles.
  let specOcc = clamp(pow(NoV + s.ao, exp2(-16.0 * s.roughness - 1.0)) - 1.0 + s.ao, 0.0, 1.0);
  col += shadeIBL(
    N, V, s.color, s.metallic, s.roughness, s.ao, s.clearcoat, s.coatRoughness, specOcc
  );
  col += s.emissive;
  return applyFog(col, worldPos);
}

// ---------------------------------------------------------------------------
// Standard metallic-roughness material with optional texture maps.
// ---------------------------------------------------------------------------

fn buildPbrSurface(input: VSOut) -> Surface {
  // A negative LOD bias keeps far-away lettering readable (uniform per material).
  let baseSample = textureSampleBias(baseColorTex, texSampler, input.uv, -O.extras.w);
  let orm = textureSample(ormTex, texSampler, input.uv);
  let normalSample = textureSample(normalTex, texSampler, input.uv).xyz * 2.0 - 1.0;
  let emissiveSample = textureSample(emissiveTex, texSampler, input.uv).rgb;

  var s: Surface;
  s.color = baseSample.rgb * O.baseColor.rgb;
  s.alpha = baseSample.a * O.baseColor.a;
  s.metallic = clamp(O.material.x * orm.b, 0.0, 1.0);
  s.roughness = clamp(O.material.y * orm.g, 0.025, 1.0);
  s.ao = clamp(orm.r * O.material.z, 0.0, 1.0);
  s.clearcoat = clamp(O.material.w, 0.0, 1.0);
  s.coatRoughness = clamp(O.params.x, 0.025, 1.0);
  s.emissive = emissiveSample * O.emissive.rgb * O.emissive.w;

  let Ngeo = normalize(input.worldNormal);
  let Traw = input.worldTangent.xyz - Ngeo * dot(Ngeo, input.worldTangent.xyz);
  let T = normalize(Traw + vec3<f32>(1e-5, 0.0, 0.0));
  let B = cross(Ngeo, T) * input.worldTangent.w;
  var N = normalize(normalSample.x * T + normalSample.y * B + normalSample.z * Ngeo);

  // Subtle world-space breakup keeps large painted and metal surfaces from looking CG-clean.
  if (O.params.y > 0.0001) {
    N = detailNormal(N, input.worldPos, O.params.y, O.params.z);
    s.roughness = clamp(
      s.roughness + noise3(input.worldPos * O.params.z * 0.41) * O.params.y * 0.085,
      0.03, 1.0
    );
  }
  s.normal = N;
  return s;
}

// ---------------------------------------------------------------------------
// Coastal terrain: scrub, sand, rock, wet shoreline and dune micro-relief.
// ---------------------------------------------------------------------------

fn buildTerrainSurface(input: VSOut) -> Surface {
  let p = input.worldPos.xz;
  let h = input.worldPos.y;
  let N0 = normalize(input.worldNormal);
  let slope = clamp(N0.y, 0.0, 1.0);
  let siteR = length(p - vec2<f32>(0.0, 20.0));

  let macroN = fbm2(p * 0.0062 + vec2<f32>(2.3, -1.1), 5);
  let field = fbm2(p * 0.024 + vec2<f32>(-4.0, 2.0), 4);
  let fineN = noise2(p * 1.25 + vec2<f32>(5.0, -2.0));
  // Tileable detail: R = fine grain, G = field breakup, B = scrub patches.
  let nT = textureSample(surfaceNoiseTex, surfaceRepeatSampler, p * 0.017).rgb;
  let nU = textureSample(surfaceNoiseTex, surfaceRepeatSampler, p * 0.063 + vec2<f32>(0.31, 0.72)).rgb;
  // Tileable turf albedo baked per scene: fine blade mottling at two scales.
  let turfA = textureSample(baseColorTex, surfaceRepeatSampler, p * 0.235).rgb;
  let turfB = textureSample(baseColorTex, surfaceRepeatSampler, p * 0.071 + vec2<f32>(0.31, 0.17)).rgb;
  let turf = mix(turfA, turfB, 0.30) * 1.70;
  // 1–3 m clumping survives at the range of the wide cameras, where individual
  // blade marks blur away. It keeps the plain from reading as smooth plastic.
  let clumpA = textureSample(surfaceNoiseTex, surfaceRepeatSampler, p * 0.33).r;
  let clumpB = textureSample(surfaceNoiseTex, surfaceRepeatSampler, p * 0.79 + vec2<f32>(0.43, 0.27)).g;
  let clump = clamp(clumpA * 0.62 + clumpB * 0.38, 0.0, 1.0);

  let moisture = clamp(0.58 + macroN * 0.72 + field * 0.42 + (nT.g - 0.5) * 0.30, 0.0, 1.0);
  let lush = smoothstep(0.38, 0.74, moisture);
  let dry = 1.0 - smoothstep(0.20, 0.58, moisture + field * 0.13);

  // Coastal grass, straw, soil, sand and cool rock in linear light.
  let lushCol = vec3<f32>(0.048, 0.094, 0.024);
  let oliveCol = vec3<f32>(0.090, 0.118, 0.038);
  let dryCol = vec3<f32>(0.160, 0.140, 0.060);
  let strawCol = vec3<f32>(0.220, 0.180, 0.088);
  let soilCol = vec3<f32>(0.070, 0.051, 0.026);
  let sandCol = vec3<f32>(0.360, 0.270, 0.160);
  let wetSand = vec3<f32>(0.110, 0.085, 0.052);
  let rockCol = vec3<f32>(0.105, 0.098, 0.090);

  var targetGrass = mix(oliveCol, lushCol, lush);
  targetGrass = mix(targetGrass, dryCol, dry * 0.50);
  targetGrass = mix(targetGrass, strawCol, smoothstep(0.62, 0.97, nU.g) * 0.16);
  targetGrass *= 0.84 + 0.32 * nT.g;
  // Use the baked turf albedo for fine blade colour and keep the procedural
  // palette in charge of the large-scale field/season variation.
  var grass = mix(targetGrass * 1.05, turf, 0.80);
  grass *= 1.0 + (nU.r - 0.5) * 0.20 + fineN * 0.06;
  grass *= 0.70 + 0.58 * clump;
  grass = mix(grass, grass * vec3<f32>(1.14, 1.05, 0.76), smoothstep(0.56, 0.88, clumpB) * 0.32);

  let bare = smoothstep(0.54, 0.92, dry * 0.50 + field * 0.35 + (nT.r - 0.5) * 0.55 + 0.20);
  var col = mix(grass, soilCol * (0.75 + 0.5 * nU.g), bare * 0.58);

  let scrub = smoothstep(0.56, 0.86, nT.b * 0.55 + nU.g * 0.35 + field * 0.18 + macroN * 0.15);
  col = mix(col, col * vec3<f32>(0.56, 0.64, 0.54), scrub * 0.60);

  // Slopes and high ground turn rocky.
  let rockSlope = 1.0 - smoothstep(0.72, 0.94, slope);
  let highRock = smoothstep(46.0, 108.0, h) * smoothstep(0.32, 0.72, field * 0.5 + nT.r * 0.55 + 0.25);
  let rockMask = clamp(rockSlope * 0.82 + highRock, 0.0, 1.0);
  col = mix(col, rockCol * (0.78 + 0.5 * nU.g), rockMask);

  // Sandy beach and wet shoreline, kept away from the built-up site.
  let coast = smoothstep(300.0, 470.0, siteR);
  let beach = coast * (1.0 - smoothstep(-2.4, 0.55, h + (nT.r - 0.5) * 1.8));
  col = mix(col, sandCol * (0.82 + 0.30 * nU.g), beach * 0.92);
  let wet = coast * (1.0 - smoothstep(-6.15, -4.1, h));
  col = mix(col, wetSand * (0.82 + 0.3 * nU.g), wet * 0.78);

  let rockiness = clamp(rockMask + beach * 0.15, 0.0, 1.0);
  var N = detailNormal(N0, input.worldPos, mix(0.44, 0.62, rockiness), 0.26);
  // Wind ripples on the beach.
  let rippleDir = vec2<f32>(0.86, 0.51);
  let ripplePhase = dot(p, rippleDir) * 0.86 + nU.r * 5.0 + macroN * 2.0;
  let ripple = cos(ripplePhase) * 0.016 * beach * (1.0 - lush * 0.75);
  N = normalize(N + vec3<f32>(-rippleDir.x * ripple, 0.0, -rippleDir.y * ripple));

  var s: Surface;
  s.color = col;
  s.normal = N;
  s.metallic = 0.0;
  s.roughness = clamp(mix(0.94, 0.88, lush) - wet * 0.30 - beach * 0.04 + (nU.r - 0.5) * 0.08, 0.40, 1.0);
  s.ao = 1.0 - bare * 0.1;
  s.clearcoat = wet * 0.18;
  s.coatRoughness = 0.16;
  s.emissive = vec3<f32>(0.0);
  s.alpha = 1.0;
  return s;
}

// ---------------------------------------------------------------------------
// Launch complex concrete, asphalt, safety paint and scorch marks.
// ---------------------------------------------------------------------------

fn buildPadSurface(input: VSOut) -> Surface {
  let p = input.worldPos.xz;
  let N0 = normalize(input.worldNormal);

  let big = fbm2(p * 0.42 + vec2<f32>(9.1, 2.3), 5);
  let mid = fbm2(p * 1.55 + vec2<f32>(17.0, -3.0), 4);
  let fine = noise2(p * 7.0);
  let grain = noise2(p * 23.0);

  var col = O.baseColor.rgb * (0.86 + 0.18 * big + 0.075 * mid + 0.035 * fine);

  // Subtle slab-to-slab tonal variation.
  let seamSpacing = max(O.extras.x, 0.5);
  let slabHash = hash12(floor(p / seamSpacing) + vec2<f32>(11.0, 7.0));
  col *= 0.93 + 0.14 * slabHash;

  // Embedded aggregate speckle.
  col *= 0.96 + 0.08 * grain;

  // Damp streaks and old oil stains.
  let stain = smoothstep(0.18, 0.62, fbm2(p * 0.64 + vec2<f32>(51.0, 17.0), 4));
  col *= 1.0 - 0.22 * stain * (0.65 + 0.35 * mid);

  // Expansion joints.
  let spacing = max(O.extras.x, 0.5);
  let gp = p / spacing;
  let dx = min(fract(gp.x), 1.0 - fract(gp.x)) * spacing;
  let dz = min(fract(gp.y), 1.0 - fract(gp.y)) * spacing;
  let joint = 1.0 - smoothstep(0.0, 0.045, min(dx, dz));
  col *= 1.0 - 0.62 * joint;

  // Scorched circle below the launch mount, fading out over the apron.
  let r = length(p);
  let scorch = clamp(exp(-max(r - 4.0, 0.0) / 7.5), 0.0, 1.0);
  col *= 1.0 - 0.52 * scorch;
  col = mix(col, vec3<f32>(0.022, 0.021, 0.019), scorch * 0.4);

  // Painted markings are only enabled on the pad deck (UV.v = radial fraction).
  if (O.extras.y > 0.5) {
    let v = clamp(input.uv.y, 0.0, 1.0);
    let ang = atan2(input.worldPos.z, input.worldPos.x);
    let yellow = vec3<f32>(0.52, 0.27, 0.018);
    let white = vec3<f32>(0.48, 0.46, 0.405);

    // Alternating hazard band around the flame opening.
    let band = smoothstep(0.105, 0.112, v) * (1.0 - smoothstep(0.16, 0.167, v));
    let stripeW = abs(fract((ang * 13.0 / 6.2831853) + (v * 24.0)) - 0.5);
    let yellowStripe = band * smoothstep(0.43, 0.5, stripeW);
    let blackStripe = band * (1.0 - smoothstep(0.43, 0.5, stripeW));
    col = mix(col, yellow, yellowStripe * 0.86);
    col = mix(col, vec3<f32>(0.016, 0.016, 0.016), blackStripe * 0.7);

    // Worn white circulation rings.
    let ring1 = 1.0 - smoothstep(0.0, 0.005, abs(v - 0.34));
    let ring2 = 1.0 - smoothstep(0.0, 0.005, abs(v - 0.9));
    let ring3 = 1.0 - smoothstep(0.0, 0.0035, abs(v - 0.86));
    col = mix(col, white, clamp(ring1 + ring2 + ring3, 0.0, 1.0) * 0.65);

    // Yellow corner arcs near the inner deck.
    let arc = (1.0 - smoothstep(0.0, 0.01, abs(v - 0.22))) *
              smoothstep(0.55, 0.62, abs(fract(ang * 4.0 / 6.2831853 + 0.125) - 0.5) * 2.0);
    col = mix(col, yellow, arc * 0.72);
  }

  let N = detailNormal(N0, input.worldPos, 0.42, 0.22);
  var s: Surface;
  s.color = col;
  s.normal = N;
  s.metallic = 0.0;
  s.roughness = clamp(O.material.y + 0.07 * (big - 0.4) - 0.16 * stain - 0.14 * scorch + 0.03 * fine, 0.5, 1.0);
  s.ao = 1.0 - 0.22 * joint;
  s.clearcoat = 0.0;
  s.coatRoughness = 0.2;
  s.emissive = vec3<f32>(0.0);
  s.alpha = 1.0;
  return s;
}

// ---------------------------------------------------------------------------
// Sunrise sea: layered analytic ripples reflecting the filter-baked sky.
// ---------------------------------------------------------------------------

fn waterTexR(uv: vec2<f32>) -> f32 {
  return textureSample(surfaceNoiseTex, surfaceRepeatSampler, uv).r;
}

fn waterTexG(uv: vec2<f32>) -> f32 {
  return textureSample(surfaceNoiseTex, surfaceRepeatSampler, uv).g;
}

fn waveFade(k: f32, footprint: f32) -> f32 {
  // A wave train needs more than a couple of samples per wavelength. Fade a
  // component out rather than let it alias into per-frame sparkle.
  return 1.0 - smoothstep(0.35, 1.1, k * footprint);
}

fn waterNormal(p: vec2<f32>, t: f32, footprint: f32) -> vec3<f32> {
  var g = vec2<f32>(0.0);
  // Long swell trains; wavelengths run from roughly 150 m to 9 m. Each train
  // is filtered against the current pixel footprint so the far sea stays
  // calm and the near sea keeps its shape.
  let d0 = normalize(vec2<f32>(0.35, 0.94));
  g += d0 * (0.010 * waveFade(0.043, footprint)) * cos(dot(p, d0) * 0.043 + t * 0.36);
  let d1 = normalize(vec2<f32>(-0.52, 0.85));
  g += d1 * (0.014 * waveFade(0.081, footprint)) * cos(dot(p, d1) * 0.081 + t * 0.57 + 1.4);
  let d2 = normalize(vec2<f32>(0.80, 0.60));
  g += d2 * (0.017 * waveFade(0.157, footprint)) * cos(dot(p, d2) * 0.157 + t * 0.83 + 2.3);
  let d3 = normalize(vec2<f32>(-0.22, 0.975));
  g += d3 * (0.020 * waveFade(0.305, footprint)) * cos(dot(p, d3) * 0.305 + t * 1.0 + 0.4);
  let d4 = normalize(vec2<f32>(0.63, -0.78));
  g += d4 * (0.012 * waveFade(0.61, footprint)) * cos(dot(p, d4) * 0.61 + t * 1.25 + 5.1);
  let d5 = normalize(vec2<f32>(0.95, 0.32));
  g += d5 * (0.004 * waveFade(1.28, footprint)) * cos(dot(p, d5) * 1.28 + t * 1.7 + 1.1);
  // Two scales of tileable wave texture break up the analytic symmetry and
  // carry the fine wind ripples that catch the low sun. The texture filtering
  // takes care of mip selection; the footprint fade stops the fixed finite
  // difference from adding sub-pixel normals in the distance.
  let e = 0.85;
  let texFade = 1.0 - smoothstep(0.35, 1.5, footprint);
  let pA = p * 0.040 + vec2<f32>(t * 0.009, -t * 0.006);
  let pB = p * 0.085 + vec2<f32>(-t * 0.016, t * 0.011) + vec2<f32>(0.17, 0.43);
  let a0 = waterTexR(pA);
  let ax = waterTexR(pA + vec2<f32>(e * 0.040, 0.0));
  let az = waterTexR(pA + vec2<f32>(0.0, e * 0.040));
  let b0 = waterTexG(pB);
  let bx = waterTexG(pB + vec2<f32>(e * 0.085, 0.0));
  let bz = waterTexG(pB + vec2<f32>(0.0, e * 0.085));
  g += vec2<f32>(ax - a0, az - a0) / e * (0.85 * texFade);
  g += vec2<f32>(bx - b0, bz - b0) / e * (0.16 * texFade);
  return normalize(vec3<f32>(-g.x, 1.0, -g.y));
}

fn buildWaterSurface(input: VSOut) -> Surface {
  let p = input.worldPos.xz;
  let t = F.cameraPos.w;
  // World-space size of one pixel on the sea. Fading normals and blurring the
  // reflection according to this footprint is what keeps the water from
  // sparkling and crawling when the flight camera moves at speed.
  let footprint = clamp(max(fwidth(p.x), fwidth(p.y)), 0.0001, 40.0);
  let sceneDist = length(F.cameraPos.xyz - input.worldPos);
  let farFade = smoothstep(140.0, 2200.0, sceneDist);
  var N = waterNormal(p, t, footprint);
  // Calm the distant sea so grazing reflections stay clean near the horizon.
  let calm = mix(1.0, 0.12, smoothstep(120.0, 1200.0, sceneDist));
  N = normalize(vec3<f32>(N.x * calm, N.y, N.z * calm));
  let V = normalize(F.cameraPos.xyz - input.worldPos);
  let L = normalize(F.sunDir.xyz);
  let NoV = clamp(dot(N, V), 0.0, 1.0);
  let NoL = clamp(dot(N, L), 0.0, 1.0);

  let R = reflect(-V, N);
  let maxMip = F.envParams.x;
  // Sharpen the near reflection, then let it widen with distance where the
  // wave normals are no longer individually resolvable.
  var envRefl = textureSampleLevel(envMap, envSampler, R, (0.085 + 0.62 * farFade) * maxMip).rgb;
  envRefl *= 0.62;

  // Depth below the waterline, read from the shoreline height field.
  let mapUV = (p - F.terrainMap.xy) * F.terrainMap.zw;
  let insideX = step(0.0, mapUV.x) * step(mapUV.x, 1.0);
  let insideY = step(0.0, mapUV.y) * step(mapUV.y, 1.0);
  let inside = insideX * insideY;
  let terrainSample = textureSample(
    terrainMapTex, envSampler, clamp(mapUV, vec2<f32>(0.0), vec2<f32>(1.0))
  ).r;
  let terrainH = mix(F.terrainRange.x, F.terrainRange.y, terrainSample);
  let depth = select(40.0, max(F.terrainRange.z - terrainH, 0.0), inside > 0.5);

  let irr = textureSampleLevel(irradianceMap, envSampler, N, 0.005).rgb;
  let irrLum = luminance(irr);
  let shallow = vec3<f32>(0.040, 0.150, 0.138);
  let deep = O.baseColor.rgb * 1.25;
  let waterCol = mix(shallow, deep, smoothstep(0.30, 6.5, depth));
  var body = waterCol * (0.32 + 1.20 * irrLum);
  body += vec3<f32>(0.001, 0.008, 0.012) * (0.35 + irrLum);
  let fresnel = 0.02 + 0.98 * pow(1.0 - NoV, 5.0);
  var col = mix(body, envRefl, fresnel);

  // Sun glitter. A controlled two-lobe sparkle reads more cleanly than the raw
  // GGX peak here and avoids blowing the whole reflection path to white.
  let H = normalize(V + L);
  let NoH = max(dot(N, H), 0.0);
  // Split the highlight into a sharp near lobe and a broad far lobe. The
  // sharp lobe loses energy with distance so the sun path stays a coherent
  // ribbon instead of a field of point-sampled fireflies.
  let glintBlur = smoothstep(120.0, 1400.0, sceneDist);
  let glintSharp = mix(520.0, 120.0, glintBlur);
  let glintCore = pow(NoH, glintSharp) * mix(0.55, 0.18, glintBlur);
  let glintWide = pow(NoH, 42.0) * mix(0.08, 0.034, glintBlur);
  col += F.sunColor.rgb * (glintCore + glintWide) * 0.25;

  // Lacy shoreline foam and a little wave-crest breakup.
  let foamA = textureSample(
    surfaceNoiseTex, surfaceRepeatSampler, p * 0.105 + vec2<f32>(t * 0.012, -t * 0.008)
  ).r;
  let foamB = textureSample(
    surfaceNoiseTex, surfaceRepeatSampler, p * 0.41 + vec2<f32>(-t * 0.021, t * 0.016)
  ).g;
  let shore = 1.0 - smoothstep(0.04, 0.9, depth);
  let foamField = foamA * 0.58 + foamB * 0.42;
  let foamDetail = 1.0 - smoothstep(900.0, 3600.0, sceneDist);
  let foam = shore * smoothstep(0.5, 0.78, foamField + shore * 0.12) * foamDetail;
  let foamCol = vec3<f32>(0.42, 0.45, 0.44) * (0.34 + 0.52 * irrLum) + F.sunColor.rgb * 0.009;
  col = mix(col, foamCol, clamp(foam * 0.74, 0.0, 1.0));

  // A hint of wave-crest glow when looking toward the sun.
  col += F.cloudC.rgb * 0.012 * pow(max(dot(-V, L), 0.0), 3.0) * (1.0 - foam * 0.7);

  var s: Surface;
  s.color = col;
  s.normal = N;
  s.metallic = 0.0;
  s.roughness = 0.2;
  s.ao = 1.0;
  s.clearcoat = 0.0;
  s.coatRoughness = 0.1;
  s.emissive = vec3<f32>(0.0);
  s.alpha = 1.0;
  return s;
}

// Water and terrain already return fully shaded colour in their Surface.color;
// this helper shades only the standard PBR family.
fn finishOpaque(color: vec3<f32>, normal: vec3<f32>, alpha: f32, worldPos: vec3<f32>) -> vec4<f32> {
  let c = applyFog(color, worldPos);
  return vec4<f32>(c, alpha);
}

// ---------------------------------------------------------------------------
// Fragment entry points
// ---------------------------------------------------------------------------

@fragment
fn fs_pbr(input: VSOut) -> MRT {
  let s = buildPbrSurface(input);
  if (s.alpha < O.params.w) { discard; }
  var o: MRT;
  o.color = vec4<f32>(shadeSurface(s, input.worldPos), 1.0);
  o.viewZ = viewDistance(input.worldPos);
  return o;
}

@fragment
fn fs_foliage(input: VSOut) -> MRT {
  // Cards that sweep right across the lens during a camera move can cover the
  // whole frame and collapse fill-rate. Drop their nearest fragments.
  if (distance(F.cameraPos.xyz, input.worldPos) < 14.0) { discard; }
  // Cutout foliage first: most card fragments are transparent, so the early
  // discard saves three texture fetches and the full PBR normal pipeline.
  let baseSample = textureSampleBias(baseColorTex, texSampler, input.uv, -O.extras.w);
  let a = baseSample.a * O.baseColor.a;
  if (a < max(O.params.w, 0.002)) { discard; }
  var s: Surface;
  s.color = baseSample.rgb * O.baseColor.rgb;
  s.normal = normalize(input.worldNormal);
  s.metallic = 0.0;
  s.roughness = max(O.material.y, 0.55);
  s.ao = 1.0;
  s.clearcoat = 0.0;
  s.coatRoughness = 0.08;
  s.emissive = vec3<f32>(0.0);
  s.alpha = 1.0;
  var o: MRT;
  o.color = vec4<f32>(shadeSurface(s, input.worldPos), 1.0);
  o.viewZ = viewDistance(input.worldPos);
  return o;
}

@fragment
fn fs_pbr_forward(input: VSOut) -> @location(0) vec4<f32> {
  let s = buildPbrSurface(input);
  if (s.alpha < max(O.params.w, 0.003)) { discard; }
  return vec4<f32>(shadeSurface(s, input.worldPos), s.alpha);
}

// Additive, unlit rocket exhaust. Material opacity and emissive intensity drive
// the flame; the geometry is scaled per frame to follow throttle and altitude.
@fragment
fn fs_flame(input: VSOut) -> @location(0) vec4<f32> {
  let t = F.cameraPos.w;
  let v = clamp(input.uv.y, 0.0, 1.0);
  let wob = noise2(vec2<f32>(input.uv.x * 8.0 + t * 1.7, input.uv.y * 5.0 - t * 2.9));
  let flick = 0.72 + 0.28 * sin(t * 41.0 + input.uv.y * 17.0 + input.uv.x * 5.0);
  let core = smoothstep(0.0, 0.12, v) * (1.0 - smoothstep(0.55, 1.0, v));
  let alpha = clamp(O.baseColor.w * core * (0.62 + 0.38 * wob) * flick, 0.0, 1.0);
  var col = O.emissive.rgb * O.emissive.w * (0.78 + 0.45 * wob);
  let hot = smoothstep(0.15, 0.7, v);
  col = mix(col, col * vec3<f32>(1.45, 1.20, 0.92), hot);
  return vec4<f32>(col, alpha);
}

// Vacuum-engine plume. A soft, view-angle-faded exhaust shell with a slow
// turbulent break-up; the hot core adds subtle shock diamonds near the nozzle.
// Unlike fs_flame (used by the atmospheric launch vehicle) this deliberately
// avoids high-frequency flicker, which read as a strobing "sparkle" against
// the orbital star field. Material extras: x shock strength, y tail falloff,
// z turbulence depth, w edge softness.
@fragment
fn fs_plume(input: VSOut) -> @location(0) vec4<f32> {
  let t = F.cameraPos.w;
  let v = clamp(input.uv.y, 0.0, 1.0);
  let V = normalize(F.cameraPos.xyz - input.worldPos);
  let N = normalize(input.worldNormal);
  let facing = abs(dot(N, V));
  let soft = smoothstep(0.0, max(O.extras.w, 0.05), facing);
  let axial = smoothstep(0.0, 0.035, v) * pow(max(1.0 - v, 0.0), max(O.extras.y, 0.25));
  let turbulent = noise2(vec2<f32>(input.uv.x * 5.0 + t * 0.35, v * 3.2 - t * 0.65));
  let breakUp = 1.0 - O.extras.z * (1.0 - (0.65 + 0.35 * turbulent));
  let shockPhase = fract(v * 4.25);
  let shock = pow(max(0.0, cos(shockPhase * 6.2831853)), 8.0) * (1.0 - smoothstep(0.0, 0.55, v));
  let boost = 1.0 + O.extras.x * shock;
  let alpha = clamp(O.baseColor.w * axial * soft * breakUp * boost, 0.0, 1.0);
  let col = O.emissive.rgb * O.emissive.w * (0.80 + 0.20 * turbulent);
  return vec4<f32>(col, alpha);
}

@fragment
fn fs_terrain(input: VSOut) -> MRT {
  let s = buildTerrainSurface(input);
  var o: MRT;
  o.color = vec4<f32>(shadeSurface(s, input.worldPos), 1.0);
  o.viewZ = viewDistance(input.worldPos);
  return o;
}

@fragment
fn fs_pad(input: VSOut) -> MRT {
  let s = buildPadSurface(input);
  var o: MRT;
  o.color = vec4<f32>(shadeSurface(s, input.worldPos), 1.0);
  o.viewZ = viewDistance(input.worldPos);
  return o;
}

@fragment
fn fs_water(input: VSOut) -> MRT {
  let s = buildWaterSurface(input);
  var o: MRT;
  o.color = finishOpaque(s.color, s.normal, 1.0, input.worldPos);
  o.viewZ = viewDistance(input.worldPos);
  return o;
}

// ---------------------------------------------------------------------------
// Scaled-space planet and atmosphere limb.
// The high-altitude proxy is a 600 km sphere placed below the local scene.
// Local relief is hidden once the rocket passes the hand-off altitude, so the
// planet uses a low-resolution procedural albedo with shader-level detail.
// ---------------------------------------------------------------------------

@fragment
fn fs_planet(input: VSOut) -> MRT {
  let N = normalize(input.worldNormal);
  let V = normalize(F.cameraPos.xyz - input.worldPos);
  let L = normalize(F.sunDir.xyz);
  var uv = input.uv;
  // Latitude clamps at the poles; longitude is left free to wrap through the
  // repeat sampler so the seam is invisible.
  uv.y = clamp(uv.y, 0.002, 0.998);

  let rayDown = normalize(input.worldPos - F.cameraPos.xyz);
  let camH = max(F.cameraPos.y, 1.0);
  let planetRadius = max(O.extras.x, 1.0);
  let ratioR = clamp(planetRadius / (planetRadius + camH), 0.0, 1.0);
  let horizon = -sqrt(max(1.0 - ratioR * ratioR, 0.0));
  let belowLimb = max(horizon - rayDown.y, 0.0);
  let NoL = dot(N, L);
  let daylight = clamp(NoL * 0.5 + 0.5, 0.0, 1.0);
  // Map view flags the planet material through the unused clearcoat slot.
  // The far-out orbit map needs the whole visible hemisphere readable from
  // any camera angle, so clouds become thinner and ocean glints soften.
  let mapBlend = select(0.0, 1.0, O.material.w > 0.5);

  var col = vec3<f32>(0.0);
  if (O.extras.y > 0.5) {
    // Real satellite imagery path used by the orbit scene: baseColor is the
    // NASA Blue Marble day map, normalTex carries the cloud map, and ormTex
    // carries the Black Marble night lights. O.extras.z is cloud drift in UV
    // per second and O.extras.w scales the night-side city lights.
    let day = textureSample(baseColorTex, surfaceRepeatSampler, uv).rgb;
    let cloudUv = vec2<f32>(fract(uv.x + F.cameraPos.w * max(O.extras.z, 0.0)), uv.y);
    let cloudRaw = textureSample(normalTex, surfaceRepeatSampler, cloudUv).r;
    let night = textureSample(ormTex, surfaceRepeatSampler, uv).rgb;

    // Blue-dominant pixels are open water; land, snow and ice take the duller
    // rough lobe. This keeps the sun glint on oceans without washing out land.
    let ocean = smoothstep(0.010, 0.080, day.b - max(day.r, day.g) * 0.95);
    let roughness = mix(0.88, mix(0.34, 0.62, mapBlend), ocean);
    let sun = directBRDF(N, V, L, day, 0.0, roughness, 0.0, 0.14, F.sunColor.rgb);
    let skyAmbient = mix(vec3<f32>(0.005, 0.008, 0.016), vec3<f32>(0.085, 0.125, 0.20), daylight);
    var surface = sun + day * skyAmbient;

    // The planet's own blue limb haze, measured from the horizon depression.
    // This is the only airglow in the orbit scene; there is no extra shell.
    let air = vec3<f32>(0.16, 0.35, 0.74) * (0.26 + 0.88 * daylight);
    surface = mix(surface, air, clamp(exp(-belowLimb * 55.0) * 0.54, 0.0, 0.68));
    surface += air * exp(-belowLimb * 135.0) * 0.30;

    // Real cloud map. A slow UV drift makes the weather move independently of
    // the turning surface while the cloud field stays geographically coherent.
    // Dense cloud cores stay opaque; the thin fringes of the satellite map
    // become a light haze so mostly-clear regions still show geography instead
    // of turning into one continuous white sheet.
    let cloudThick = smoothstep(0.20, 0.80, cloudRaw);
    let cloudThin = smoothstep(0.04, 0.42, cloudRaw) * 0.20;
    let cloudCover = clamp(cloudThick * 0.90 + cloudThin, 0.0, 0.95);
    let mapCloudCover = cloudCover * mix(1.0, 0.55, mapBlend);
    let cloudBase = vec3<f32>(0.78, 0.82, 0.88);
    let cloudSun = directBRDF(N, V, L, cloudBase, 0.0, 0.86, 0.0, 0.20, F.sunColor.rgb);
    let cloudCol = cloudSun + cloudBase * vec3<f32>(0.018, 0.026, 0.046);
    col = mix(surface, cloudCol, mapCloudCover);

    // Black Marble city lights appear only once the terminator darkens the
    // surface, and thick cloud hides them.
    let nightSide = 1.0 - smoothstep(-0.20, 0.09, NoL);
    let lightMask = smoothstep(0.025, 0.22, dot(night, vec3<f32>(0.299, 0.587, 0.114)));
    col += night * vec3<f32>(1.0, 0.79, 0.50) *
           (lightMask * nightSide * (1.0 - cloudCover * 0.86) * max(O.extras.w, 0.0) * 1.5);
  } else {
    // Procedural scaled-space globe used by Long Ascent's high-altitude
    // flight hand-off and as the fallback when no satellite maps are loaded.
    let surf = textureSample(baseColorTex, surfaceRepeatSampler, uv);
    let mask = textureSample(emissiveTex, surfaceRepeatSampler, uv);

    // Break up the low-resolution scaled-space map with tiling noise. This is
    // the piece that keeps the surface from reading as a blurred texture when
    // the camera is still low above the planet.
    let detailA = textureSample(surfaceNoiseTex, surfaceRepeatSampler, uv * vec2<f32>(170.0, 85.0)).rgb;
    let detailB = textureSample(surfaceNoiseTex, surfaceRepeatSampler, uv * vec2<f32>(610.0, 305.0)).g;

    // Clouds: the texture carries the large-scale coverage, while the tiling
    // noise breaks every bank into finer wisps. This gives crisp cloud edges
    // at 13 km without a 4K CPU-painted planet map.
    let cloudBase = clamp(mask.g, 0.0, 1.0);
    let cloudDetail = detailA.g * 0.62 + detailB * 0.38;
    // Use the mask as coverage and break its soft edges with high-frequency
    // noise, while keeping the interior of cloud banks nearly opaque.
    let cloudGate = cloudBase + (cloudDetail - 0.5) * 0.34;
    let cloud = smoothstep(0.34, 0.48, cloudGate) * mix(1.0, 0.45, mapBlend);
    let cloudTint = vec3<f32>(0.86, 0.88, 0.90) * (0.90 + 0.16 * detailA.g);

    let base = mix(surf.rgb * (0.86 + 0.24 * detailA.r + 0.08 * detailB), cloudTint, cloud);
    let ocean = clamp(mask.r * (1.0 - cloud * 0.94), 0.0, 1.0);
    let roughness = mix(0.90, mix(0.32, 0.60, mapBlend), ocean);
    col = directBRDF(N, V, L, base, 0.0, roughness, 0.0, 0.12, F.sunColor.rgb);

    // A broad environment-reflection lobe makes the whole globe read as a pale
    // mirror at grazing angles. Use a controlled ambient term instead, keeping
    // the albedo legible and reserving the bright reflection for the sun glint.
    let skyAmbient = mix(vec3<f32>(0.008, 0.012, 0.022), vec3<f32>(0.16, 0.22, 0.34), daylight);
    col += base * skyAmbient;

    // Haze is measured from the planet's limb, not from the surface normal.
    // At 13-14 km the visible cap is entirely near grazing, so a Fresnel term
    // would wash every pixel; measuring the ray's depression below the horizon
    // leaves the land and oceans clear and confines the air glow to the limb.
    let air = vec3<f32>(0.14, 0.31, 0.66) * (0.28 + 0.85 * daylight);
    col = mix(col, air, clamp(exp(-belowLimb * 70.0) * 0.62, 0.0, 0.72));
    col += air * exp(-belowLimb * 160.0) * 0.36;
  }

  // Height fog gives the scaled-space globe the same blue aerial perspective
  // as the local world and lets the hand-off dissolve in haze rather than pop.
  col = applyFog(col, input.worldPos);

  var o: MRT;
  o.color = vec4<f32>(col, 1.0);
  o.viewZ = viewDistance(input.worldPos);
  return o;
}

@fragment
fn fs_atmosphere(input: VSOut) -> @location(0) vec4<f32> {
  let N = normalize(input.worldNormal);
  let V = normalize(F.cameraPos.xyz - input.worldPos);
  let L = normalize(F.sunDir.xyz);
  let NoV = clamp(dot(N, V), 0.0, 1.0);
  let daylight = smoothstep(-0.30, 0.35, dot(N, L));
  let rim = pow(1.0 - NoV, 3.4);
  let halo = pow(1.0 - NoV, 7.0);
  let tint = mix(vec3<f32>(0.18, 0.38, 0.95), vec3<f32>(0.55, 0.76, 1.0), NoV);
  let glow = tint * (0.42 + 0.58 * daylight);
  return vec4<f32>(glow * (rim * 0.66 + halo * 0.24), 1.0);
}
