// =====================================================================================================================
// NOT PART OF FSR. xc2fsr (Xenoblade Chronicles 2 port), skip_tmaa_draw: with the game's TMAA draw skipped, its two
// other outputs are written here instead, from data prepare_inputs already has (the depth it read, the dilated motion
// vector it computed), so they cost no extra pass. Included by ffx_fsr3upscaler_prepare_inputs_pass.glsl only when
// built with XC2FSR_PI_TMAA_AUX=1 (the module's prepare_inputs_tmaa); FSR's own outputs are unchanged.
//
// 1. depth output (pixel object 13, RGBA8; the game's sharpening reads it as gTDep). Encoding measured on the console
//    (tmaa probe): rgb = 24-bit integer of view depth * 2048 (r = low byte), a = 0; cleared depth (sky) = (239, 151, 255, 0).
// 2. bloom output (bloom[parity]): TMAA's filter of the game's bloom input (gTCurBloom, pixel object 6). Measured with the
//    bloom probe on the game's own TMAA at a torch (2 x 16 frames x 3x3 texels, fitted with R11G11B10 rounding):
//      last' = clamp(last, min, max) of the input's 5-texel cross (the texel and its 4 direct neighbours)
//      out   = last' + (in - last') * w,  w = 0.07 rising, 0.10 falling
//    (the game's gBlmParm.z 0.035 / gParam[0].x 0.05 x 2; a 3x3 box or a variance clip fit clearly worse), toward the input
//    itself, not the input x the bloom scale. Last frame's output is reprojected with the dilated motion vector.
//    Rise / fall weights and gain: skip_bloom_* in config.ini.
// =====================================================================================================================

// XC2FSR_PI_TMAA_BLOOM 0 (prepare_inputs_tmaa_depth): the depth output only; the bloom comes from tmaa_bloom_raw (the game's
// own TMAA shader), which overwrites this one's bloom anyway
#ifndef XC2FSR_PI_TMAA_BLOOM
#define XC2FSR_PI_TMAA_BLOOM 1
#endif

// XC2 engine values (measured with the tmaa probe on the console, 3.0.1)
#define XC2_DEPTH_OUT_SCALE   2048.0                          // pixel object 13: view depth (world units) * this, as a 24-bit integer
#define XC2_DEPTH_OUT_MAX     16777214.0                      // largest 24-bit value written (2^24 - 2)
#define XC2_DEPTH_OUT_SKY     vec4(239.0, 151.0, 255.0, 0.0)  // pixel object 13 bytes where the depth buffer is cleared (sky)
#define XC2_DEPTH_CLEARED     1.0                             // the game's depth clear value (D24, not inverted)

// bindings: textures / images after prepare_inputs' own (the module binds them by name)
layout (set = 0, binding = 22) uniform writeonly image2D rw_xc2_depth_out;   // pixel object 13
#if XC2FSR_PI_TMAA_BLOOM
layout (set = 0, binding = 20) uniform sampler2D r_xc2_bloom_in;     // the game's bloom input (pixel object 6)
layout (set = 0, binding = 21) uniform sampler2D r_xc2_bloom_prev;   // last frame's bloom output (bloom[parity ^ 1])
layout (set = 0, binding = 23) uniform writeonly image2D rw_xc2_bloom_out;   // bloom[parity]
#endif
// values in cbNvnDims (the module's own UBO): fXc2Tmaa0 = near, far, bloom rise weight, bloom fall weight;
// fXc2Tmaa1 = render size (float), 1 / bloom texture size; fXc2Tmaa2.x = bloom gain

#ifndef XC2FSR_PI_REUSE_DEPTH
#define XC2FSR_PI_REUSE_DEPTH 0   // 1 = the centre depth prepare_inputs already gathered (same value) instead of another fetch: lossless, no console gain (1.80 vs 1.79 ms)
#endif
void XC2FSR_TmaaAux(FfxInt32x2 p, FfxFloat32x2 fDilatedMotionVector, FfxFloat32 fCentreDepth)
{
    // 1. depth output
#if XC2FSR_PI_REUSE_DEPTH
    const FfxFloat32 d = fCentreDepth;
#else
    const FfxFloat32 d = LoadInputDepth(p);
#endif
    FfxFloat32x4 o;
    if (d >= XC2_DEPTH_CLEARED) {
        o = XC2_DEPTH_OUT_SKY / 255.0;
    } else {
        const FfxFloat32 n = cbNvnDims.fXc2Tmaa0.x, f = cbNvnDims.fXc2Tmaa0.y;
        const FfxFloat32 z = n * f / (f - d * (f - n));
        const FfxUInt32 e = FfxUInt32(min(z * XC2_DEPTH_OUT_SCALE + 0.5, XC2_DEPTH_OUT_MAX));   // + 0.5: round to nearest
        o = FfxFloat32x4(FfxFloat32(e & 255u), FfxFloat32((e >> 8) & 255u), FfxFloat32(e >> 16), 0.0) / 255.0;
    }
    imageStore(rw_xc2_depth_out, p, o);

#if XC2FSR_PI_TMAA_BLOOM
    // 2. bloom output
    const FfxFloat32 gain = cbNvnDims.fXc2Tmaa2.x;
    const FfxInt32x2 hi = FfxInt32x2(cbNvnDims.fXc2Tmaa1.xy) - 1;
    const FfxFloat32x3 c0 = texelFetch(r_xc2_bloom_in, p, 0).rgb;
    const FfxFloat32x3 n0 = texelFetch(r_xc2_bloom_in, clamp(p + FfxInt32x2(-1, 0), FfxInt32x2(0, 0), hi), 0).rgb;
    const FfxFloat32x3 n1 = texelFetch(r_xc2_bloom_in, clamp(p + FfxInt32x2(1, 0), FfxInt32x2(0, 0), hi), 0).rgb;
    const FfxFloat32x3 n2 = texelFetch(r_xc2_bloom_in, clamp(p + FfxInt32x2(0, -1), FfxInt32x2(0, 0), hi), 0).rgb;
    const FfxFloat32x3 n3 = texelFetch(r_xc2_bloom_in, clamp(p + FfxInt32x2(0, 1), FfxInt32x2(0, 0), hi), 0).rgb;
    const FfxFloat32x3 mn = min(c0, min(min(n0, n1), min(n2, n3))) * gain;   // gain >= 0
    const FfxFloat32x3 mx = max(c0, max(max(n0, n1), max(n2, n3))) * gain;
    const FfxFloat32x3 cur = c0 * gain;
    const FfxFloat32x2 uv = (FfxFloat32x2(p) + 0.5) / cbNvnDims.fXc2Tmaa1.xy;
    const FfxFloat32x2 prevUv = uv + fDilatedMotionVector;
    FfxFloat32x3 outc = cur;
    if (all(greaterThanEqual(prevUv, FfxFloat32x2(0.0, 0.0))) && all(lessThanEqual(prevUv, FfxFloat32x2(1.0, 1.0)))) {
        FfxFloat32x3 hist = textureLod(r_xc2_bloom_prev, prevUv * cbNvnDims.fXc2Tmaa1.xy * cbNvnDims.fXc2Tmaa1.zw, 0.0).rgb;
        hist = clamp(hist, mn, mx);
        const FfxFloat32x3 w = mix(FfxFloat32x3(cbNvnDims.fXc2Tmaa0.w), FfxFloat32x3(cbNvnDims.fXc2Tmaa0.z), greaterThan(cur, hist));
        outc = hist + (cur - hist) * w;
    }
    imageStore(rw_xc2_bloom_out, p, FfxFloat32x4(outc, 1.0));
#endif
}
