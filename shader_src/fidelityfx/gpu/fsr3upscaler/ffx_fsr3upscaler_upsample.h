// This file is part of the FidelityFX SDK.
//
// Copyright (C) 2024 Advanced Micro Devices, Inc.
// 
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files(the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and /or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions :
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.

void Deringing(RectificationBox clippingBox, FFX_PARAMETER_INOUT FfxFloat32x3 fColor)
{
    fColor = clamp(fColor, clippingBox.aabbMin, clippingBox.aabbMax);
}

#if XC2FSR_ACC_LDS_COLOR
// xc2fsr (native resolution only): the 8x8 group's 3x3 input color neighbourhoods come from one 10x10 tile in shared
// memory (100 fetches per group instead of 576). Tile texel i = input color at clamp(group origin - 1 + i).
FFX_GROUPSHARED FfxFloat32 g_fXc2fsrTileR[100], g_fXc2fsrTileG[100], g_fXc2fsrTileB[100];
FfxInt32x2 g_iXc2fsrTileOrigin;

void XC2FSR_LoadColorTile(FfxUInt32x2 uGroupId, FfxUInt32 uLocalIndex)
{
    g_iXc2fsrTileOrigin = FfxInt32x2(uGroupId) * 8 - FfxInt32x2(1, 1);
    for (FfxUInt32 i = uLocalIndex; i < 100u; i += 64u) {
        const FfxInt32x2 p = ClampLoad(g_iXc2fsrTileOrigin, FfxInt32x2(FfxInt32(i % 10u), FfxInt32(i / 10u)), RenderSize());
        const FfxFloat32x3 c = LoadInputColor(p);
        g_fXc2fsrTileR[i] = c.r; g_fXc2fsrTileG[i] = c.g; g_fXc2fsrTileB[i] = c.b;
    }
    barrier();
}

FfxFloat32x3 XC2FSR_TileColor(FfxInt32x2 iPos)   // iPos: an already clamped position within one texel of the group
{
    const FfxInt32x2 t = iPos - g_iXc2fsrTileOrigin;
    const FfxInt32 i = t.y * 10 + t.x;
    return FfxFloat32x3(g_fXc2fsrTileR[i], g_fXc2fsrTileG[i], g_fXc2fsrTileB[i]);
}
#endif

#ifndef FFX_FSR3UPSCALER_OPTION_UPSAMPLE_USE_LANCZOS_TYPE
#define FFX_FSR3UPSCALER_OPTION_UPSAMPLE_USE_LANCZOS_TYPE 2 // Approximate
#endif

FfxFloat32 GetUpsampleLanczosWeight(FfxFloat32x2 fSrcSampleOffset, FfxFloat32 fKernelWeight)
{
    FfxFloat32x2 fSrcSampleOffsetBiased = fSrcSampleOffset * fKernelWeight.xx;
#if FFX_FSR3UPSCALER_OPTION_UPSAMPLE_USE_LANCZOS_TYPE == 0 // LANCZOS_TYPE_REFERENCE
    FfxFloat32 fSampleWeight = Lanczos2(length(fSrcSampleOffsetBiased));
#elif FFX_FSR3UPSCALER_OPTION_UPSAMPLE_USE_LANCZOS_TYPE == 1 // LANCZOS_TYPE_LUT
    FfxFloat32 fSampleWeight = Lanczos2_UseLUT(length(fSrcSampleOffsetBiased));
#elif FFX_FSR3UPSCALER_OPTION_UPSAMPLE_USE_LANCZOS_TYPE == 2 // LANCZOS_TYPE_APPROXIMATE
    FfxFloat32 fSampleWeight = Lanczos2ApproxSq(dot(fSrcSampleOffsetBiased, fSrcSampleOffsetBiased));
#else
#error "Invalid Lanczos type"
#endif
    return fSampleWeight;
}

#if FFX_HALF
FFX_MIN16_F GetUpsampleLanczosWeight(FFX_MIN16_F2 fSrcSampleOffset, FFX_MIN16_F fKernelWeight)
{
    FFX_MIN16_F2 fSrcSampleOffsetBiased = fSrcSampleOffset * fKernelWeight.xx;
#if FFX_FSR3UPSCALER_OPTION_UPSAMPLE_USE_LANCZOS_TYPE == 0 // LANCZOS_TYPE_REFERENCE
    FFX_MIN16_F fSampleWeight = Lanczos2(length(fSrcSampleOffsetBiased));
#elif FFX_FSR3UPSCALER_OPTION_UPSAMPLE_USE_LANCZOS_TYPE == 1 // LANCZOS_TYPE_LUT
    FFX_MIN16_F fSampleWeight = Lanczos2_UseLUT(length(fSrcSampleOffsetBiased));
#elif FFX_FSR3UPSCALER_OPTION_UPSAMPLE_USE_LANCZOS_TYPE == 2 // LANCZOS_TYPE_APPROXIMATE
    FFX_MIN16_F fSampleWeight = Lanczos2ApproxSq(dot(fSrcSampleOffsetBiased, fSrcSampleOffsetBiased));

    // To Test: Save reciproqual sqrt compute
    // FfxFloat32 fSampleWeight = Lanczos2Sq_UseLUT(dot(fSrcSampleOffsetBiased, fSrcSampleOffsetBiased));
#else
#error "Invalid Lanczos type"
#endif
    return fSampleWeight;
}
#endif

FfxFloat32 ComputeMaxKernelWeight(const AccumulationPassCommonParams params, FFX_PARAMETER_INOUT AccumulationPassData data) {

    const FfxFloat32 fKernelSizeBias = 1.0f + (1.0f / FfxFloat32x2(DownscaleFactor()) - 1.0f).x;

    return ffxMin(FfxFloat32(1.99f), fKernelSizeBias);
}

FfxFloat32x3 LoadPreparedColor(FfxInt32x2 iSamplePos)
{
    const FfxFloat32x3 fRgb             = ffxMax(FfxFloat32x3(0, 0, 0), LoadInputColor(iSamplePos)) * Exposure();
    const FfxFloat32x3 fPreparedYCoCg   = RGBToYCoCg(fRgb);

    return fPreparedYCoCg;
}

#if FFX_HALF && (FFX_FSR3UPSCALER_OPTION_UPSAMPLE_USE_LANCZOS_TYPE == 2) && ((defined(__XBOX_SCARLETT) && defined(__XBATG_EXTRA_16_BIT_OPTIMISATION) && (__XBATG_EXTRA_16_BIT_OPTIMISATION == 1)) || defined(XC2FSR_PAIRED_16BIT))
#define FFX_FSR3UPSCALER_USE_XBOX_PAIRED_16BIT_MATH_OPTIMIZATIONS 1
#if defined(XC2FSR_PAIRED_16BIT) && defined(FFX_GLSL)
// xc2fsr: AMD's paired 16-bit upsample (Xbox) on Maxwell's packed FP16; GLSL versions of its three Xbox intrinsics
#define __XB_Med3_I32(x, lo, hi) clamp((x), (lo), (hi))
#define __XB_AsUInt(v) packFloat2x16(FfxFloat16x2(v))
#define __XB_AsHalf(u) unpackFloat2x16(FfxUInt32(u))
#endif
#else
#define FFX_FSR3UPSCALER_USE_XBOX_PAIRED_16BIT_MATH_OPTIMIZATIONS 0
#endif

#if defined(XC2FSR_PAIRED_FP32) // xc2fsr test: paired code with 32-bit floats
#undef FFX_MIN16_F
#undef FFX_MIN16_F2
#undef FFX_MIN16_F3
#undef FFX_MIN16_F4
#define FFX_MIN16_F  float
#define FFX_MIN16_F2 vec2
#define FFX_MIN16_F3 vec3
#define FFX_MIN16_F4 vec4
float ffxMin3Half(float x, float y, float z) { return min(x, min(y, z)); }
float ffxMax3Half(float x, float y, float z) { return max(x, max(y, z)); }
vec2 PairedLanczos2ApproxSq(vec2 x2)
{
    x2 = min(x2, vec2(4.0, 4.0));
    vec2 b = 0.25 * x2 - vec2(1.0, 1.0);
    return (b * b) * (b * x2 - b);
}
#endif
#if FFX_FSR3UPSCALER_USE_XBOX_PAIRED_16BIT_MATH_OPTIMIZATIONS

void LoadPreparedColorPairedRgb(FFX_PARAMETER_OUT FFX_MIN16_F2 r,
                                FFX_PARAMETER_OUT FFX_MIN16_F2 g,
                                FFX_PARAMETER_OUT FFX_MIN16_F2 b,
                                FfxInt32x2 iSamplePos0,
                                FfxInt32x2 iSamplePos1)
{
#if XC2FSR_ACC_LDS_COLOR
    const FFX_MIN16_F3 sample0 = FFX_MIN16_F3(XC2FSR_TileColor(iSamplePos0));
    const FFX_MIN16_F3 sample1 = FFX_MIN16_F3(XC2FSR_TileColor(iSamplePos1));
#else
    const FFX_MIN16_F3 sample0 = FFX_MIN16_F3(LoadInputColor(iSamplePos0));
    const FFX_MIN16_F3 sample1 = FFX_MIN16_F3(LoadInputColor(iSamplePos1));
#endif

#if XC2FSR_INPUT_UNSIGNED
    // xc2fsr: XC2's color is R11G11B10F (no sign bit), the clamp to 0 can't change it
    r = FFX_MIN16_F2(sample0.r, sample1.r);
    g = FFX_MIN16_F2(sample0.g, sample1.g);
    b = FFX_MIN16_F2(sample0.b, sample1.b);
#else
    r = ffxMax(FFX_MIN16_F2(0, 0), FFX_MIN16_F2(sample0.r, sample1.r));
    g = ffxMax(FFX_MIN16_F2(0, 0), FFX_MIN16_F2(sample0.g, sample1.g));
    b = ffxMax(FFX_MIN16_F2(0, 0), FFX_MIN16_F2(sample0.b, sample1.b));
#endif

    r = FFX_MIN16_F2(FfxFloat32x2(r) * Exposure());
    g = FFX_MIN16_F2(FfxFloat32x2(g) * Exposure());
    b = FFX_MIN16_F2(FfxFloat32x2(b) * Exposure());
}

void TonemapPaired(FFX_PARAMETER_INOUT FFX_MIN16_F2 r, FFX_PARAMETER_INOUT FFX_MIN16_F2 g, FFX_PARAMETER_INOUT FFX_MIN16_F2 b)
{
    FFX_MIN16_F2 denomF16 = ffxMax(ffxMax(ffxMax(FFX_MIN16_F2(0.0, 0.0), r), g), b) + FFX_MIN16_F2(1.0, 1.0);   // xc2fsr: GLSL needs a vector 0

    // NOTE: expect 2 x v_cvt_f32_f16
    FfxFloat32x2 denomF32 = FfxFloat32x2(denomF16);
    // NOTE: expect 2 x v_rcp_f32
    FfxFloat32x2 normF32 = FfxFloat32x2(1.0, 1.0) / denomF32;
    // NOTE: expect 2 x v_cvt_f16_f32
    FFX_MIN16_F2 normF16 = FFX_MIN16_F2(normF32);

    r *= normF16;
    g *= normF16;
    b *= normF16;
}

void RGBToYCoCgPaired(FFX_PARAMETER_INOUT FFX_MIN16_F2 r, FFX_PARAMETER_INOUT FFX_MIN16_F2 g, FFX_PARAMETER_INOUT FFX_MIN16_F2 b)
{
    /**
     *  NOTE: given the following conversion
     *
     *      fYCoCg = FfxFloat32x3(
     *          0.25f * fRgb.r + 0.5f * fRgb.g + 0.25f * fRgb.b,
     *           0.5f * fRgb.r - 0.5f * fRgb.b,
     *         -0.25f * fRgb.r + 0.5f * fRgb.g - 0.25f * fRgb.b);
     *
     *  it's possible to notice that we can compute:
     *      RplusBdiv4 = 0.25 * (R + B)
     *
     *  so everything else is computed in 3 instructions
     *      Y  = G * 0.5 + RplusBdiv4
     *      Co = 2 * RplusBdiv4 - G
     *      Cg = G * 0.5 - RplusBdiv4
     */

    // NOTE: expect v_pk_add_f32 + v_pk_mul_f32
    FFX_MIN16_F2 RplusBdiv4 = (r + b) * FFX_MIN16_F(0.25);
    FFX_MIN16_F2 G = g;
    FFX_MIN16_F2 B = b;

    // NOTE: expect 3x v_pk_fma_f32
    r = G * FFX_MIN16_F(0.5) + RplusBdiv4;
    g = RplusBdiv4 * FFX_MIN16_F(2.0) - B;
    b = G * FFX_MIN16_F(0.5) - RplusBdiv4;
}

FFX_MIN16_F2 Compute3x3SamplesMinMaxPaired(FFX_PARAMETER_IN FFX_MIN16_F2 sampleCenter,
                                           FFX_PARAMETER_IN FFX_MIN16_F2 sample0,
                                           FFX_PARAMETER_IN FFX_MIN16_F2 sample1,
                                           FFX_PARAMETER_IN FFX_MIN16_F2 sample2,
                                           FFX_PARAMETER_IN FFX_MIN16_F2 sample3)
{
    FFX_MIN16_F2 twoMinValues = ffxMin(ffxMin(sample0, sample1), ffxMin(sample2, sample3));
    FFX_MIN16_F2 twoMaxValues = ffxMax(ffxMax(sample0, sample1), ffxMax(sample2, sample3));

    return FFX_MIN16_F2(
        ffxMin3Half(twoMinValues.x, twoMinValues.y, sampleCenter.x),
        ffxMax3Half(twoMaxValues.x, twoMaxValues.y, sampleCenter.x)
    );
}


FFX_MIN16_F2 Bool2ToFloat16x2(bool x, bool y)
{
    return FFX_MIN16_F2(x ? FFX_MIN16_F(1.0) : FFX_MIN16_F(0.0), y ? FFX_MIN16_F(1.0) : FFX_MIN16_F(0.0));   // xc2fsr
}

// xc2fsr: GLSL has no member functions, so AMD's methods are free functions taking the box (same math)
struct PairedRectificationBoxAndAccumulatedColorAndWeight
{
    FFX_MIN16_F2 boxCenterR;
    FFX_MIN16_F2 boxCenterG;
    FFX_MIN16_F2 boxCenterB;

    FFX_MIN16_F2 boxVecR;
    FFX_MIN16_F2 boxVecG;
    FFX_MIN16_F2 boxVecB;

    FFX_MIN16_F2 fBoxCenterWeight;

    FFX_MIN16_F2 fColorR;
    FFX_MIN16_F2 fColorG;
    FFX_MIN16_F2 fColorB;
    FFX_MIN16_F2 fWeight;

    FFX_MIN16_F fKernelBiasSq;
    FFX_MIN16_F fRectificationCurveBias;
};

void PairedBoxSetKernelBiasAndRectificationCurveBias(FFX_PARAMETER_INOUT PairedRectificationBoxAndAccumulatedColorAndWeight pb, FfxFloat32 kernelBias, FfxFloat32 rectificationCurveBias)
{
    pb.fKernelBiasSq = FFX_MIN16_F(kernelBias * kernelBias);
    pb.fRectificationCurveBias = FFX_MIN16_F(rectificationCurveBias);
}

void PairedBoxInitUpscaledColor(FFX_PARAMETER_INOUT PairedRectificationBoxAndAccumulatedColorAndWeight pb, FFX_MIN16_F fSrcSampleOffsetSq, FFX_MIN16_F fOnScreenWeight, FFX_MIN16_F2 sampleR, FFX_MIN16_F2 sampleG, FFX_MIN16_F2 sampleB)
{
    const FFX_MIN16_F2 LanczosUpsampleWeight = FFX_MIN16_F2(PairedLanczos2ApproxSq(FFX_MIN16_F2(fSrcSampleOffsetSq * pb.fKernelBiasSq)).x, FFX_MIN16_F(0.0));
    const FFX_MIN16_F2 fSampleWeight = fOnScreenWeight * LanczosUpsampleWeight;

    pb.fColorR = sampleR * fSampleWeight;
    pb.fColorG = sampleG * fSampleWeight;
    pb.fColorB = sampleB * fSampleWeight;
    pb.fWeight = fSampleWeight;
}

void PairedBoxInitBox(FFX_PARAMETER_INOUT PairedRectificationBoxAndAccumulatedColorAndWeight pb, FFX_MIN16_F fSrcSampleOffsetSq, FFX_MIN16_F fOnScreenWeight, FFX_MIN16_F2 sampleR, FFX_MIN16_F2 sampleG, FFX_MIN16_F2 sampleB)
{
    const FFX_MIN16_F2 fBoxSampleWeight = FFX_MIN16_F2(exp(pb.fRectificationCurveBias * fSrcSampleOffsetSq) * fOnScreenWeight, FFX_MIN16_F(0.0));

    FFX_MIN16_F2 weightedSampleR = sampleR * fBoxSampleWeight;
    FFX_MIN16_F2 weightedSampleG = sampleG * fBoxSampleWeight;
    FFX_MIN16_F2 weightedSampleB = sampleB * fBoxSampleWeight;

    pb.boxCenterR = weightedSampleR;
    pb.boxCenterG = weightedSampleG;
    pb.boxCenterB = weightedSampleB;

    pb.boxVecR = sampleR * weightedSampleR;
    pb.boxVecG = sampleG * weightedSampleG;
    pb.boxVecB = sampleB * weightedSampleB;

    pb.fBoxCenterWeight = fBoxSampleWeight;
}

#if XC2FSR_ACC_NATIVE_CONST
// PairedBoxInitBox / PairedBoxAddBoxSample with exp(fRectificationCurveBias * offset^2) given
void PairedBoxInitBoxW(FFX_PARAMETER_INOUT PairedRectificationBoxAndAccumulatedColorAndWeight pb, FFX_MIN16_F fBoxExp, FFX_MIN16_F fOnScreenWeight, FFX_MIN16_F2 sampleR, FFX_MIN16_F2 sampleG, FFX_MIN16_F2 sampleB)
{
    const FFX_MIN16_F2 fBoxSampleWeight = FFX_MIN16_F2(fBoxExp * fOnScreenWeight, FFX_MIN16_F(0.0));
    pb.boxCenterR = sampleR * fBoxSampleWeight;
    pb.boxCenterG = sampleG * fBoxSampleWeight;
    pb.boxCenterB = sampleB * fBoxSampleWeight;
    pb.boxVecR = sampleR * pb.boxCenterR;
    pb.boxVecG = sampleG * pb.boxCenterG;
    pb.boxVecB = sampleB * pb.boxCenterB;
    pb.fBoxCenterWeight = fBoxSampleWeight;
}

void PairedBoxAddBoxSampleW(FFX_PARAMETER_INOUT PairedRectificationBoxAndAccumulatedColorAndWeight pb, FFX_MIN16_F2 fBoxExp, FFX_MIN16_F2 fOnScreenWeight, FFX_MIN16_F2 sampleR, FFX_MIN16_F2 sampleG, FFX_MIN16_F2 sampleB)
{
    const FFX_MIN16_F2 fBoxSampleWeight = fBoxExp * fOnScreenWeight;
    FFX_MIN16_F2 weightedSampleR = sampleR * fBoxSampleWeight;
    FFX_MIN16_F2 weightedSampleG = sampleG * fBoxSampleWeight;
    FFX_MIN16_F2 weightedSampleB = sampleB * fBoxSampleWeight;
    pb.boxCenterR += weightedSampleR;
    pb.boxCenterG += weightedSampleG;
    pb.boxCenterB += weightedSampleB;
    pb.boxVecR += sampleR * weightedSampleR;
    pb.boxVecG += sampleG * weightedSampleG;
    pb.boxVecB += sampleB * weightedSampleB;
    pb.fBoxCenterWeight += fBoxSampleWeight;
}

// PairedBoxInitUpscaledColor / PairedBoxAddUpscaledColorSample with the Lanczos weight given (native resolution:
// fKernelBias = lerp(1, 1, t) = 1, so the weight only depends on the per-frame offsets)
void PairedBoxInitUpscaledColorW(FFX_PARAMETER_INOUT PairedRectificationBoxAndAccumulatedColorAndWeight pb, FFX_MIN16_F fLanczosW, FFX_MIN16_F fOnScreenWeight, FFX_MIN16_F2 sampleR, FFX_MIN16_F2 sampleG, FFX_MIN16_F2 sampleB)
{
    const FFX_MIN16_F2 fSampleWeight = FFX_MIN16_F2(fOnScreenWeight * fLanczosW, FFX_MIN16_F(0.0));
    pb.fColorR = sampleR * fSampleWeight;
    pb.fColorG = sampleG * fSampleWeight;
    pb.fColorB = sampleB * fSampleWeight;
    pb.fWeight = fSampleWeight;
}

void PairedBoxAddUpscaledColorSampleW(FFX_PARAMETER_INOUT PairedRectificationBoxAndAccumulatedColorAndWeight pb, FFX_MIN16_F2 fLanczosW, FFX_MIN16_F2 fOnScreenWeight, FFX_MIN16_F2 sampleR, FFX_MIN16_F2 sampleG, FFX_MIN16_F2 sampleB)
{
    const FFX_MIN16_F2 fSampleWeight = fOnScreenWeight * fLanczosW;
    pb.fColorR += sampleR * fSampleWeight;
    pb.fColorG += sampleG * fSampleWeight;
    pb.fColorB += sampleB * fSampleWeight;
    pb.fWeight += fSampleWeight;
}
#endif

void PairedBoxAddUpscaledColorSample(FFX_PARAMETER_INOUT PairedRectificationBoxAndAccumulatedColorAndWeight pb, FFX_MIN16_F2 fSrcSampleOffsetSq, FFX_MIN16_F2 fOnScreenWeight, FFX_MIN16_F2 sampleR, FFX_MIN16_F2 sampleG, FFX_MIN16_F2 sampleB)
{
    const FFX_MIN16_F2 LanczosUpsampleWeight = PairedLanczos2ApproxSq(fSrcSampleOffsetSq * pb.fKernelBiasSq);
    const FFX_MIN16_F2 fSampleWeight = fOnScreenWeight * LanczosUpsampleWeight;

    pb.fColorR += sampleR * fSampleWeight;
    pb.fColorG += sampleG * fSampleWeight;
    pb.fColorB += sampleB * fSampleWeight;
    pb.fWeight += fSampleWeight;
}

void PairedBoxAddBoxSample(FFX_PARAMETER_INOUT PairedRectificationBoxAndAccumulatedColorAndWeight pb, FFX_MIN16_F2 fSrcSampleOffsetSq, FFX_MIN16_F2 fOnScreenWeight, FFX_MIN16_F2 sampleR, FFX_MIN16_F2 sampleG, FFX_MIN16_F2 sampleB)
{
    const FFX_MIN16_F2 fBoxSampleWeight = exp(pb.fRectificationCurveBias * fSrcSampleOffsetSq) * fOnScreenWeight;

    FFX_MIN16_F2 weightedSampleR = sampleR * fBoxSampleWeight;
    FFX_MIN16_F2 weightedSampleG = sampleG * fBoxSampleWeight;
    FFX_MIN16_F2 weightedSampleB = sampleB * fBoxSampleWeight;

    pb.boxCenterR += weightedSampleR;
    pb.boxCenterG += weightedSampleG;
    pb.boxCenterB += weightedSampleB;

    pb.boxVecR += sampleR * weightedSampleR;
    pb.boxVecG += sampleG * weightedSampleG;
    pb.boxVecB += sampleB * weightedSampleB;

    pb.fBoxCenterWeight += fBoxSampleWeight;
}

void PairedBoxFinalizeUpscaledColor(const PairedRectificationBoxAndAccumulatedColorAndWeight pb, FFX_PARAMETER_OUT FfxFloat32x4 upscaledColorAndWeight)
{
    upscaledColorAndWeight.r = pb.fColorR.x + pb.fColorR.y;
    upscaledColorAndWeight.g = pb.fColorG.x + pb.fColorG.y;
    upscaledColorAndWeight.b = pb.fColorB.x + pb.fColorB.y;

    upscaledColorAndWeight.a = pb.fWeight.x + pb.fWeight.y;
}

void PairedBoxFinalizeBox(const PairedRectificationBoxAndAccumulatedColorAndWeight pb,
                          FFX_PARAMETER_OUT FfxFloat32x2 boxCenterAndVecR,
                          FFX_PARAMETER_OUT FfxFloat32x2 boxCenterAndVecG,
                          FFX_PARAMETER_OUT FfxFloat32x2 boxCenterAndVecB,
                          FFX_PARAMETER_OUT FfxFloat32   boxCenterWeight)
{
    boxCenterAndVecR = FfxFloat32x2(pb.boxCenterR.x + pb.boxCenterR.y, pb.boxVecR.x + pb.boxVecR.y);
    boxCenterAndVecG = FfxFloat32x2(pb.boxCenterG.x + pb.boxCenterG.y, pb.boxVecG.x + pb.boxVecG.y);
    boxCenterAndVecB = FfxFloat32x2(pb.boxCenterB.x + pb.boxCenterB.y, pb.boxVecB.x + pb.boxVecB.y);

    boxCenterWeight = pb.fBoxCenterWeight.x + pb.fBoxCenterWeight.y;
}
#endif // #if FFX_FSR3UPSCALER_USE_XBOX_PAIRED_16BIT_MATH_OPTIMIZATIONS

void ComputeUpsampledColorAndWeight(const AccumulationPassCommonParams params, FFX_PARAMETER_INOUT AccumulationPassData data)
{
    // We compute a sliced lanczos filter with 2 lobes (other slices are accumulated temporaly)
    const FfxFloat32x2 fDstOutputPos        = FfxFloat32x2(params.iPxHrPos) + FFX_BROADCAST_FLOAT32X2(0.5f);
    const FfxFloat32x2 fSrcOutputPos        = fDstOutputPos * DownscaleFactor();
    const FfxInt32x2   iSrcInputPos         = FfxInt32x2(floor(fSrcOutputPos));
    const FfxFloat32x2 fSrcUnjitteredPos    = (FfxFloat32x2(iSrcInputPos) + FfxFloat32x2(0.5f, 0.5f)) - Jitter(); // This is the un-jittered position of the sample at offset 0,0
    const FfxFloat32x2 fBaseSampleOffset    = FfxFloat32x2(fSrcUnjitteredPos - fSrcOutputPos);

    FfxInt32x2 offsetTL;
    offsetTL.x = (fSrcUnjitteredPos.x > fSrcOutputPos.x) ? FfxInt32(-2) : FfxInt32(-1);
    offsetTL.y = (fSrcUnjitteredPos.y > fSrcOutputPos.y) ? FfxInt32(-2) : FfxInt32(-1);

    //Load samples
    // If fSrcUnjitteredPos.y > fSrcOutputPos.y, indicates offsetTL.y = -2, sample offset Y will be [-2, 1], clipbox will be rows [1, 3].
    // Flip row# for sampling offset in this case, so first 0~2 rows in the sampled array can always be used for computing the clipbox.
    // This reduces branch or cmove on sampled colors, but moving this overhead to sample position / weight calculation time which apply to less values.
    const FfxBoolean bFlipRow = fSrcUnjitteredPos.y > fSrcOutputPos.y;
    const FfxBoolean bFlipCol = fSrcUnjitteredPos.x > fSrcOutputPos.x;
    const FfxFloat32x2 fOffsetTL = FfxFloat32x2(offsetTL);

    const FfxBoolean bIsInitialSample = (params.fAccumulation == 0.0f);

#if FFX_FSR3UPSCALER_USE_XBOX_PAIRED_16BIT_MATH_OPTIMIZATIONS
    // Unroll the loop to load samples on Scarlett to help the shader compiler
    // xc2fsr: plain selects instead of the Xbox bit-cast trick (no OpBitcast of half constants reaches glslc: SPIRV-Tools
    // v2025.1 folded it wrongly, and the console's fp16 accumulate broke with it)
    const FFX_MIN16_F2 fSampleOffsetX02 = bFlipCol ? FFX_MIN16_F2( 1, -1) : FFX_MIN16_F2(-1, 1);
    const FFX_MIN16_F2 fSampleOffsetY02 = bFlipRow ? FFX_MIN16_F2( 1, -1) : FFX_MIN16_F2(-1, 1);

#define FfxTexCoordI FfxInt32
#define FfxTexCoordI2 FfxInt32x2   // xc2fsr: GLSL has no typedef

    const FfxTexCoordI2 iSrcSamplePosX01 = FfxTexCoordI2(iSrcInputPos.xx) + (bFlipCol ? FfxTexCoordI2( 1,  0) : FfxTexCoordI2(-1, 0));
    const FfxTexCoordI2 iSrcSamplePosX23 = FfxTexCoordI2(iSrcInputPos.xx) + (bFlipCol ? FfxTexCoordI2(-1, -2) : FfxTexCoordI2( 1, 2));

    const FfxTexCoordI2 iSrcSamplePosY01 = FfxTexCoordI2(iSrcInputPos.yy) + (bFlipRow ? FfxTexCoordI2( 1,  0) : FfxTexCoordI2(-1, 0));
    const FfxTexCoordI2 iSrcSamplePosY23 = FfxTexCoordI2(iSrcInputPos.yy) + (bFlipRow ? FfxTexCoordI2(-1, -2) : FfxTexCoordI2( 1, 2));

    const FfxTexCoordI2 renderSizeLastTexelCoord = FfxTexCoordI2(RenderSize()) - FfxTexCoordI2(1, 1);

    const FfxTexCoordI2 iSrcSamplePosX01Clamped = FfxTexCoordI2(
        __XB_Med3_I32(iSrcSamplePosX01.x, 0, renderSizeLastTexelCoord.x),
        __XB_Med3_I32(iSrcSamplePosX01.y, 0, renderSizeLastTexelCoord.x)
    );

    const FfxTexCoordI2 iSrcSamplePosX23Clamped = FfxTexCoordI2(
        __XB_Med3_I32(iSrcSamplePosX23.x, 0, renderSizeLastTexelCoord.x),
        __XB_Med3_I32(iSrcSamplePosX23.y, 0, renderSizeLastTexelCoord.x)
    );

    const FfxTexCoordI2 iSrcSamplePosY01Clamped = FfxTexCoordI2(
        __XB_Med3_I32(iSrcSamplePosY01.x, 0, renderSizeLastTexelCoord.y),
        __XB_Med3_I32(iSrcSamplePosY01.y, 0, renderSizeLastTexelCoord.y)
    );

    const FfxTexCoordI2 iSrcSamplePosY23Clamped = FfxTexCoordI2(
        __XB_Med3_I32(iSrcSamplePosY23.x, 0, renderSizeLastTexelCoord.y),
        __XB_Med3_I32(iSrcSamplePosY23.y, 0, renderSizeLastTexelCoord.y)
    );

#if !XC2FSR_ACC_NATIVE_FUSED   // fused: loaded in the second paired block below
    FFX_MIN16_F2 TopCornerR, BotCornerR, HorzR, VertR, CenterR;
    FFX_MIN16_F2 TopCornerG, BotCornerG, HorzG, VertG, CenterG;
    FFX_MIN16_F2 TopCornerB, BotCornerB, HorzB, VertB, CenterB;

    LoadPreparedColorPairedRgb(TopCornerR, TopCornerG, TopCornerB,
        FfxTexCoordI2(iSrcSamplePosX01Clamped.x, iSrcSamplePosY01Clamped.x),
        FfxTexCoordI2(iSrcSamplePosX23Clamped.x, iSrcSamplePosY01Clamped.x)
    );

    LoadPreparedColorPairedRgb(BotCornerR, BotCornerG, BotCornerB,
        FfxTexCoordI2(iSrcSamplePosX01Clamped.x, iSrcSamplePosY23Clamped.x),
        FfxTexCoordI2(iSrcSamplePosX23Clamped.x, iSrcSamplePosY23Clamped.x)
    );

    LoadPreparedColorPairedRgb(HorzR, HorzG, HorzB,
        FfxTexCoordI2(iSrcSamplePosX01Clamped.x, iSrcSamplePosY01Clamped.y),
        FfxTexCoordI2(iSrcSamplePosX23Clamped.x, iSrcSamplePosY01Clamped.y)
    );

    LoadPreparedColorPairedRgb(VertR, VertG, VertB,
        FfxTexCoordI2(iSrcSamplePosX01Clamped.y, iSrcSamplePosY01Clamped.x),
        FfxTexCoordI2(iSrcSamplePosX01Clamped.y, iSrcSamplePosY23Clamped.x)
    );

    // NOTE: duplicated data
    LoadPreparedColorPairedRgb(CenterR, CenterG, CenterB,
        FfxTexCoordI2(iSrcSamplePosX01Clamped.y, iSrcSamplePosY01Clamped.y),
        FfxTexCoordI2(iSrcSamplePosX01Clamped.y, iSrcSamplePosY01Clamped.y)
    );

    #if FFX_FSR3UPSCALER_OPTION_HDR_COLOR_INPUT
    if (bIsInitialSample)
    {
        TonemapPaired(TopCornerR, TopCornerG, TopCornerB);
        TonemapPaired(BotCornerR, BotCornerG, BotCornerB);
        TonemapPaired(HorzR, HorzG, HorzB);
        TonemapPaired(VertR, VertG, VertB);
        TonemapPaired(CenterR, CenterG, CenterB);
    }
    #endif

    RGBToYCoCgPaired(TopCornerR, TopCornerG, TopCornerB);
    RGBToYCoCgPaired(BotCornerR, BotCornerG, BotCornerB);
    RGBToYCoCgPaired(HorzR, HorzG, HorzB);
    RGBToYCoCgPaired(VertR, VertG, VertB);
    RGBToYCoCgPaired(CenterR, CenterG, CenterB);
#endif

#else
    FfxFloat32x3 fSamples[9];
    FfxInt32 iSampleIndex = 0;

    FFX_UNROLL
    for (FfxInt32 row = 0; row < 3; row++) {
        FFX_UNROLL
        for (FfxInt32 col = 0; col < 3; col++) {
            const FfxInt32x2 iSampleColRow = FfxInt32x2(bFlipCol ? (3 - col) : col, bFlipRow ? (3 - row) : row);
            const FfxInt32x2 iSrcSamplePos = FfxInt32x2(iSrcInputPos) + offsetTL + iSampleColRow;
            const FfxInt32x2 iSampleCoord = ClampLoad(iSrcSamplePos, FfxInt32x2(0, 0), FfxInt32x2(RenderSize()));

            fSamples[iSampleIndex] = LoadPreparedColor(iSampleCoord);

            ++iSampleIndex;
        }
    }

#if FFX_FSR3UPSCALER_OPTION_HDR_COLOR_INPUT
    if (bIsInitialSample)
    {
        FFX_UNROLL
        for (iSampleIndex = 0; iSampleIndex < 9; ++iSampleIndex)
        {
            //YCoCg -> RGB -> Tonemap -> YCoCg (Use RGB tonemapper to avoid color desaturation)
            fSamples[iSampleIndex] = RGBToYCoCg(Tonemap(YCoCgToRGB(fSamples[iSampleIndex])));
        }
    }
#endif

#endif // #if FFX_FSR3UPSCALER_USE_XBOX_PAIRED_16BIT_MATH_OPTIMIZATIONS

    // Identify how much of each upsampled color to be used for this frame
    const FfxFloat32 fKernelBiasMax          = ComputeMaxKernelWeight(params, data);
    const FfxFloat32 fKernelBiasMin          = ffxMax(1.0f, ((1.0f + fKernelBiasMax) * 0.3f));

    const FfxFloat32 fKernelBiasWeight =
        ffxMin(1.0f - params.fDisocclusion * 0.5f,
        ffxMin(1.0f - params.fShadingChange,
        ffxSaturate(data.fHistoryWeight * 5.0f)
        ));

    const FfxFloat32 fKernelBias             = ffxLerp(fKernelBiasMin, fKernelBiasMax, fKernelBiasWeight);
    
#if FFX_FSR3UPSCALER_USE_XBOX_PAIRED_16BIT_MATH_OPTIMIZATIONS
    // Unroll the loop to load samples on Scarlett to help the shader compiler
#if XC2FSR_ACC_NATIVE_FUSED
    // xc2fsr (native resolution with XC2FSR_ACC_NATIVE_CONST, _NATIVE_LANCZOS and _EDGE_CLAMP): the same 9 samples, weights
    // and sums as the paired code below, in one pass: each sample goes into the rectification box, the Lanczos sum and
    // the min / max as soon as it's loaded, so 9 samples x 3 channels never have to be live at once (fewer registers).
    // Same math; only the order of the additions differs.
    // NOT SHIPPED: 48 instead of 56 registers, but slower on the console (accumulate 2.29 -> 2.44 ms, p68): the loads are no
    // longer issued together, so their latency is not hidden.
    // XC2FSR_ACC_FUSED_PRELOAD (loads first) with --spill-control no_spill: 2.30-2.31 ms; the shipped shader with no_spill:
    // 2.32 ms (p71). Neither beats the shipped 2.29 ms.
    const FfxFloat32 fXc2Exposure = Exposure();
    FfxFloat32x3 fXc2BoxCenter = FfxFloat32x3(0, 0, 0), fXc2BoxVec = FfxFloat32x3(0, 0, 0), fXc2Color = FfxFloat32x3(0, 0, 0);
    FfxFloat32x3 fXc2Min = FfxFloat32x3(0, 0, 0), fXc2Max = FfxFloat32x3(0, 0, 0);
    FfxFloat32 fXc2BoxWeight = 0.0f, fXc2LanczosWeight = 0.0f;
#if XC2FSR_INPUT_UNSIGNED
#define XC2_FUSED_RGB(pos) (LoadInputColor(pos) * fXc2Exposure)   // R11G11B10F: no negative values to clamp
#else
#define XC2_FUSED_RGB(pos) (ffxMax(FfxFloat32x3(0, 0, 0), LoadInputColor(pos)) * fXc2Exposure)
#endif
#if XC2FSR_ACC_FUSED_PRELOAD
    // variant: the 9 loads issued together first (as the paired code does), then the single pass
    const FfxFloat32x3 fXc2S0 = XC2_FUSED_RGB(FfxInt32x2(iSrcSamplePosX01Clamped.y, iSrcSamplePosY01Clamped.y));
    const FfxFloat32x3 fXc2S1 = XC2_FUSED_RGB(FfxInt32x2(iSrcSamplePosX01Clamped.x, iSrcSamplePosY01Clamped.x));
    const FfxFloat32x3 fXc2S2 = XC2_FUSED_RGB(FfxInt32x2(iSrcSamplePosX23Clamped.x, iSrcSamplePosY01Clamped.x));
    const FfxFloat32x3 fXc2S3 = XC2_FUSED_RGB(FfxInt32x2(iSrcSamplePosX01Clamped.x, iSrcSamplePosY23Clamped.x));
    const FfxFloat32x3 fXc2S4 = XC2_FUSED_RGB(FfxInt32x2(iSrcSamplePosX23Clamped.x, iSrcSamplePosY23Clamped.x));
    const FfxFloat32x3 fXc2S5 = XC2_FUSED_RGB(FfxInt32x2(iSrcSamplePosX01Clamped.x, iSrcSamplePosY01Clamped.y));
    const FfxFloat32x3 fXc2S6 = XC2_FUSED_RGB(FfxInt32x2(iSrcSamplePosX23Clamped.x, iSrcSamplePosY01Clamped.y));
    const FfxFloat32x3 fXc2S7 = XC2_FUSED_RGB(FfxInt32x2(iSrcSamplePosX01Clamped.y, iSrcSamplePosY01Clamped.x));
    const FfxFloat32x3 fXc2S8 = XC2_FUSED_RGB(FfxInt32x2(iSrcSamplePosX01Clamped.y, iSrcSamplePosY23Clamped.x));
#define XC2_FUSED_SRC(k, px, py) fXc2S##k
#else
#define XC2_FUSED_SRC(k, px, py) XC2_FUSED_RGB(FfxInt32x2(px, py))
#endif
#define XC2_FUSED_SAMPLE(first, k, px, py, lw, bw) \
    { \
        FfxFloat32x3 c = XC2_FUSED_SRC(k, px, py); \
        if (bIsInitialSample) c *= 1.0f / (ffxMax(ffxMax(ffxMax(0.0f, c.r), c.g), c.b) + 1.0f);   /* TonemapPaired */ \
        c = RGBToYCoCg(c); \
        const FfxFloat32x3 wc = c * (bw); \
        fXc2BoxCenter += wc; fXc2BoxVec += c * wc; fXc2BoxWeight += (bw); \
        fXc2Color += c * (lw); fXc2LanczosWeight += (lw); \
        fXc2Min = (first) ? c : ffxMin(fXc2Min, c); fXc2Max = (first) ? c : ffxMax(fXc2Max, c); \
    }
    XC2_FUSED_SAMPLE(true, 0, iSrcSamplePosX01Clamped.y, iSrcSamplePosY01Clamped.y, cbNvnDims.fNativeLanczosW[0].x, cbNvnDims.fNativeBoxW[0].x)   // centre
    XC2_FUSED_SAMPLE(false, 1, iSrcSamplePosX01Clamped.x, iSrcSamplePosY01Clamped.x, cbNvnDims.fNativeLanczosW[0].y, cbNvnDims.fNativeBoxW[0].y)   // top corners
    XC2_FUSED_SAMPLE(false, 2, iSrcSamplePosX23Clamped.x, iSrcSamplePosY01Clamped.x, cbNvnDims.fNativeLanczosW[0].z, cbNvnDims.fNativeBoxW[0].z)
    XC2_FUSED_SAMPLE(false, 3, iSrcSamplePosX01Clamped.x, iSrcSamplePosY23Clamped.x, cbNvnDims.fNativeLanczosW[0].w, cbNvnDims.fNativeBoxW[0].w)   // bottom corners
    XC2_FUSED_SAMPLE(false, 4, iSrcSamplePosX23Clamped.x, iSrcSamplePosY23Clamped.x, cbNvnDims.fNativeLanczosW[1].x, cbNvnDims.fNativeBoxW[1].x)
    XC2_FUSED_SAMPLE(false, 5, iSrcSamplePosX01Clamped.x, iSrcSamplePosY01Clamped.y, cbNvnDims.fNativeLanczosW[1].y, cbNvnDims.fNativeBoxW[1].y)   // horizontal
    XC2_FUSED_SAMPLE(false, 6, iSrcSamplePosX23Clamped.x, iSrcSamplePosY01Clamped.y, cbNvnDims.fNativeLanczosW[1].z, cbNvnDims.fNativeBoxW[1].z)
    XC2_FUSED_SAMPLE(false, 7, iSrcSamplePosX01Clamped.y, iSrcSamplePosY01Clamped.x, cbNvnDims.fNativeLanczosW[1].w, cbNvnDims.fNativeBoxW[1].w)   // vertical
    XC2_FUSED_SAMPLE(false, 8, iSrcSamplePosX01Clamped.y, iSrcSamplePosY23Clamped.x, cbNvnDims.fNativeLanczosW[2].x, cbNvnDims.fNativeBoxW[2].x)
#undef XC2_FUSED_SAMPLE
#undef XC2_FUSED_SRC
#undef XC2_FUSED_RGB
    if (!bIsInitialSample) {
        data.fUpsampledColor  = fXc2Color;
        data.fUpsampledWeight = fXc2LanczosWeight;
    }
    data.clippingBox.boxCenter        = fXc2BoxCenter;
    data.clippingBox.boxVec           = fXc2BoxVec;
    data.clippingBox.aabbMin          = fXc2Min;
    data.clippingBox.aabbMax          = fXc2Max;
    data.clippingBox.fBoxCenterWeight = fXc2BoxWeight;
#else
#if XC2FSR_ACC_EDGE_CLAMP
    // xc2fsr option: samples off the frame (outermost pixel row / column only) use the clamped edge texel at full weight,
    // instead of being dropped, so every pixel's sample weights are the same
    const bool coordX0OnScreen = true, coordX1OnScreen = true, coordX2OnScreen = true;
    const bool coordY0OnScreen = true, coordY1OnScreen = true, coordY2OnScreen = true;
#else
    const bool coordX0OnScreen = iSrcSamplePosX01.x == iSrcSamplePosX01Clamped.x;
    const bool coordX1OnScreen = iSrcSamplePosX01.y == iSrcSamplePosX01Clamped.y;
    const bool coordX2OnScreen = iSrcSamplePosX23.x == iSrcSamplePosX23Clamped.x;

    const bool coordY0OnScreen = iSrcSamplePosY01.x == iSrcSamplePosY01Clamped.x;
    const bool coordY1OnScreen = iSrcSamplePosY01.y == iSrcSamplePosY01Clamped.y;
    const bool coordY2OnScreen = iSrcSamplePosY23.x == iSrcSamplePosY23Clamped.x;
#endif

    const FFX_MIN16_F2 fBaseSampleOffsetHalf = FFX_MIN16_F2(fBaseSampleOffset);

    const FFX_MIN16_F2 fSrcSampleOffsetX_02 = fBaseSampleOffsetHalf.xx + fSampleOffsetX02;
    const FFX_MIN16_F2 fSrcSampleOffsetY_02 = fBaseSampleOffsetHalf.yy + fSampleOffsetY02;

    const FFX_MIN16_F2 fSrcSampleOffsetXSq_02 = fSrcSampleOffsetX_02 * fSrcSampleOffsetX_02;
    const FFX_MIN16_F2 fSrcSampleOffsetYSq_02 = fSrcSampleOffsetY_02 * fSrcSampleOffsetY_02;
    const FFX_MIN16_F2 fSrcSampleOffsetXYSq_11 = fBaseSampleOffsetHalf * fBaseSampleOffsetHalf;

#if XC2FSR_ACC_NATIVE_CONST
    // xc2fsr: render size == upscale size, so every pixel has the same sample offsets (-jitter): their squares and the
    // box weights exp(-2.3 * offset^2) come from the host (cbNvnDims), no per-pixel exp
#define XC2_OFF_C    FFX_MIN16_F(cbNvnDims.fNativeOffSq[0].x)
#define XC2_OFF_TOP  FFX_MIN16_F2(cbNvnDims.fNativeOffSq[0].yz)
#define XC2_OFF_BOT  FFX_MIN16_F2(cbNvnDims.fNativeOffSq[0].w, cbNvnDims.fNativeOffSq[1].x)
#define XC2_OFF_HORZ FFX_MIN16_F2(cbNvnDims.fNativeOffSq[1].yz)
#define XC2_OFF_VERT FFX_MIN16_F2(cbNvnDims.fNativeOffSq[1].w, cbNvnDims.fNativeOffSq[2].x)
#define XC2_BOXW_C    FFX_MIN16_F(cbNvnDims.fNativeBoxW[0].x)
#define XC2_BOXW_TOP  FFX_MIN16_F2(cbNvnDims.fNativeBoxW[0].yz)
#define XC2_BOXW_BOT  FFX_MIN16_F2(cbNvnDims.fNativeBoxW[0].w, cbNvnDims.fNativeBoxW[1].x)
#define XC2_BOXW_HORZ FFX_MIN16_F2(cbNvnDims.fNativeBoxW[1].yz)
#define XC2_BOXW_VERT FFX_MIN16_F2(cbNvnDims.fNativeBoxW[1].w, cbNvnDims.fNativeBoxW[2].x)
#define XC2_BOX_INIT(pb, off, w, onScreen, r, g, b) PairedBoxInitBoxW(pb, w, onScreen, r, g, b)
#if XC2FSR_ACC_NATIVE_LANCZOS
#define XC2_LW_C    FFX_MIN16_F(cbNvnDims.fNativeLanczosW[0].x)
#define XC2_LW_TOP  FFX_MIN16_F2(cbNvnDims.fNativeLanczosW[0].yz)
#define XC2_LW_BOT  FFX_MIN16_F2(cbNvnDims.fNativeLanczosW[0].w, cbNvnDims.fNativeLanczosW[1].x)
#define XC2_LW_HORZ FFX_MIN16_F2(cbNvnDims.fNativeLanczosW[1].yz)
#define XC2_LW_VERT FFX_MIN16_F2(cbNvnDims.fNativeLanczosW[1].w, cbNvnDims.fNativeLanczosW[2].x)
#define XC2_UPS_INIT(pb, off, lw, onScreen, r, g, b) PairedBoxInitUpscaledColorW(pb, lw, onScreen, r, g, b)
#define XC2_UPS_ADD(pb, off, lw, onScreen, r, g, b) PairedBoxAddUpscaledColorSampleW(pb, lw, onScreen, r, g, b)
#endif
#define XC2_BOX_ADD(pb, off, w, onScreen, r, g, b) PairedBoxAddBoxSampleW(pb, w, onScreen, r, g, b)
#else
#define XC2_OFF_C    (fSrcSampleOffsetXYSq_11.x + fSrcSampleOffsetXYSq_11.y)
#define XC2_OFF_TOP  (fSrcSampleOffsetXSq_02 + fSrcSampleOffsetYSq_02.xx)
#define XC2_OFF_BOT  (fSrcSampleOffsetXSq_02 + fSrcSampleOffsetYSq_02.yy)
#define XC2_OFF_HORZ (fSrcSampleOffsetXSq_02 + fSrcSampleOffsetXYSq_11.yy)
#define XC2_OFF_VERT (fSrcSampleOffsetXYSq_11.xx + fSrcSampleOffsetYSq_02)
#define XC2_BOX_INIT(pb, off, w, onScreen, r, g, b) PairedBoxInitBox(pb, off, onScreen, r, g, b)
#define XC2_BOX_ADD(pb, off, w, onScreen, r, g, b) PairedBoxAddBoxSample(pb, off, onScreen, r, g, b)
#endif
#if !XC2FSR_ACC_NATIVE_LANCZOS
#define XC2_UPS_INIT(pb, off, lw, onScreen, r, g, b) PairedBoxInitUpscaledColor(pb, off, onScreen, r, g, b)
#define XC2_UPS_ADD(pb, off, lw, onScreen, r, g, b) PairedBoxAddUpscaledColorSample(pb, off, onScreen, r, g, b)
#endif
    const FfxFloat32 fRectificationCurveBias = -2.3f;
    PairedRectificationBoxAndAccumulatedColorAndWeight pairedBox;
    PairedBoxSetKernelBiasAndRectificationCurveBias(pairedBox, fKernelBias, fRectificationCurveBias);

    // init by o o o
    //         o x o
    //         o o o
    XC2_BOX_INIT(pairedBox, XC2_OFF_C, XC2_BOXW_C,
        Bool2ToFloat16x2(coordX1OnScreen && coordY1OnScreen, false).x,
        CenterR, CenterG, CenterB
    );

    // add remaining two samples from 1st row x o x
    //                                        o * o
    //                                        o o o
    XC2_BOX_ADD(pairedBox, XC2_OFF_TOP, XC2_BOXW_TOP,
        Bool2ToFloat16x2(coordX0OnScreen && coordY0OnScreen, coordX2OnScreen && coordY0OnScreen),
        TopCornerR, TopCornerG, TopCornerB
    );

    // add two samples from 2nd row * o *
    //                              o * o
    //                              x o x
    XC2_BOX_ADD(pairedBox, XC2_OFF_BOT, XC2_BOXW_BOT,
        Bool2ToFloat16x2(coordX0OnScreen && coordY2OnScreen, coordX2OnScreen && coordY2OnScreen),
        BotCornerR, BotCornerG, BotCornerB
    );

    // add two samples from 3rd row * o *
    //                              x * x
    //                              * o *
    XC2_BOX_ADD(pairedBox, XC2_OFF_HORZ, XC2_BOXW_HORZ,
        Bool2ToFloat16x2(coordX0OnScreen && coordY1OnScreen, coordX2OnScreen && coordY1OnScreen),
        HorzR, HorzG, HorzB
    );

    // add remaining samples * x *
    //                       * * *
    //                       * x *
    XC2_BOX_ADD(pairedBox, XC2_OFF_VERT, XC2_BOXW_VERT,
        Bool2ToFloat16x2(coordX1OnScreen && coordY0OnScreen, coordX1OnScreen && coordY2OnScreen),
        VertR, VertG, VertB
    );

    FfxFloat32x2 boxCenterAndVecR, boxCenterAndVecG, boxCenterAndVecB;
    FfxFloat32 boxCenterWeight;
    PairedBoxFinalizeBox(pairedBox, boxCenterAndVecR, boxCenterAndVecG, boxCenterAndVecB, boxCenterWeight);

    if (!bIsInitialSample)
    {
        XC2_UPS_INIT(pairedBox, XC2_OFF_C, XC2_LW_C,
            Bool2ToFloat16x2(coordX1OnScreen && coordY1OnScreen, false).x,
            CenterR, CenterG, CenterB
        );

        // add remaining two samples from 1st row x o x
        //                                        o * o
        //                                        o o o
        XC2_UPS_ADD(pairedBox, XC2_OFF_TOP, XC2_LW_TOP,
            Bool2ToFloat16x2(coordX0OnScreen && coordY0OnScreen, coordX2OnScreen && coordY0OnScreen),
            TopCornerR, TopCornerG, TopCornerB
        );

        // add two samples from 2nd row * o *
        //                              o * o
        //                              x o x
        XC2_UPS_ADD(pairedBox, XC2_OFF_BOT, XC2_LW_BOT,
            Bool2ToFloat16x2(coordX0OnScreen && coordY2OnScreen, coordX2OnScreen && coordY2OnScreen),
            BotCornerR, BotCornerG, BotCornerB
        );

        // add two samples from 3rd row * o *
        //                              x * x
        //                              * o *
        XC2_UPS_ADD(pairedBox, XC2_OFF_HORZ, XC2_LW_HORZ,
            Bool2ToFloat16x2(coordX0OnScreen && coordY1OnScreen, coordX2OnScreen && coordY1OnScreen),
            HorzR, HorzG, HorzB
        );

        // add remaining samples * x *
        //                       * * *
        //                       * x *
        XC2_UPS_ADD(pairedBox, XC2_OFF_VERT, XC2_LW_VERT,
            Bool2ToFloat16x2(coordX1OnScreen && coordY0OnScreen, coordX1OnScreen && coordY2OnScreen),
            VertR, VertG, VertB
        );

        FfxFloat32x4 upscaledColorAndWeight = FfxFloat32x4(0.0, 0.0, 0.0, 0.0);
        PairedBoxFinalizeUpscaledColor(pairedBox, upscaledColorAndWeight);

        data.fUpsampledColor    = FfxFloat32x3(upscaledColorAndWeight.rgb);
        data.fUpsampledWeight   = FfxFloat32(upscaledColorAndWeight.w);
    }

    FFX_MIN16_F2 aabbMinMaxR = Compute3x3SamplesMinMaxPaired(CenterR, TopCornerR, BotCornerR, HorzR, VertR);
    FFX_MIN16_F2 aabbMinMaxG = Compute3x3SamplesMinMaxPaired(CenterG, TopCornerG, BotCornerG, HorzG, VertG);
    FFX_MIN16_F2 aabbMinMaxB = Compute3x3SamplesMinMaxPaired(CenterB, TopCornerB, BotCornerB, HorzB, VertB);

    data.clippingBox.boxCenter          = FfxFloat32x3(boxCenterAndVecR.x, boxCenterAndVecG.x, boxCenterAndVecB.x);
    data.clippingBox.boxVec             = FfxFloat32x3(boxCenterAndVecR.y, boxCenterAndVecG.y, boxCenterAndVecB.y);
    data.clippingBox.aabbMin            = FfxFloat32x3(aabbMinMaxR.x, aabbMinMaxG.x, aabbMinMaxB.x);
    data.clippingBox.aabbMax            = FfxFloat32x3(aabbMinMaxR.y, aabbMinMaxG.y, aabbMinMaxB.y);
    data.clippingBox.fBoxCenterWeight   = FfxFloat32(boxCenterWeight);
#endif // XC2FSR_ACC_NATIVE_FUSED
#else

    iSampleIndex = 0;

    FFX_UNROLL
    for (FfxInt32 row = 0; row < 3; row++)
    {
        FFX_UNROLL
        for (FfxInt32 col = 0; col < 3; col++)
        {
            const FfxInt32x2   sampleColRow     = FfxInt32x2(bFlipCol ? (3 - col) : col, bFlipRow ? (3 - row) : row);
            const FfxFloat32x2 fOffset          = fOffsetTL + FfxFloat32x2(sampleColRow);
            const FfxFloat32x2 fSrcSampleOffset = fBaseSampleOffset + fOffset;

            const FfxInt32x2 iSrcSamplePos   = FfxInt32x2(iSrcInputPos) + FfxInt32x2(offsetTL) + sampleColRow;
            const FfxFloat32 fOnScreenFactor = FfxFloat32(IsOnScreen(FfxInt32x2(iSrcSamplePos), FfxInt32x2(RenderSize())));

            if (!bIsInitialSample)
            {
                const FfxFloat32 fSampleWeight = fOnScreenFactor * FfxFloat32(GetUpsampleLanczosWeight(fSrcSampleOffset, fKernelBias));

                data.fUpsampledColor += fSamples[iSampleIndex] * fSampleWeight;
                data.fUpsampledWeight += fSampleWeight;
            }

            // Update rectification box
            {
                const FfxFloat32 fRectificationCurveBias = -2.3f;
                const FfxFloat32 fSrcSampleOffsetSq = dot(fSrcSampleOffset, fSrcSampleOffset);
                const FfxFloat32 fBoxSampleWeight   = exp(fRectificationCurveBias * fSrcSampleOffsetSq) * fOnScreenFactor;

                const FfxBoolean bInitialSample = (row == 0) && (col == 0);
                RectificationBoxAddSample(bInitialSample, data.clippingBox, fSamples[iSampleIndex], fBoxSampleWeight);
            }
            ++iSampleIndex;
        }
    }
	
#endif // #if FFX_FSR3UPSCALER_USE_XBOX_PAIRED_16BIT_MATH_OPTIMIZATIONS

    RectificationBoxComputeVarianceBoxData(data.clippingBox);

    data.fUpsampledWeight *= FfxFloat32(data.fUpsampledWeight > FSR3UPSCALER_EPSILON);

    if (data.fUpsampledWeight > FSR3UPSCALER_EPSILON) {
        // Normalize for deringing (we need to compare colors)
#if XC2FSR_RCP_MUL
        data.fUpsampledColor = data.fUpsampledColor * (1.0f / data.fUpsampledWeight);
#else
        data.fUpsampledColor = data.fUpsampledColor / data.fUpsampledWeight;
#endif
        data.fUpsampledWeight *= fAverageLanczosWeightPerFrame;

        Deringing(data.clippingBox, data.fUpsampledColor);
    }

    // Initial samples using tonemapped upsampling
    if (bIsInitialSample) {
#if FFX_FSR3UPSCALER_OPTION_HDR_COLOR_INPUT
        data.fUpsampledColor  = RGBToYCoCg(InverseTonemap(YCoCgToRGB(data.clippingBox.boxCenter)));
#else
        data.fUpsampledColor  = data.clippingBox.boxCenter;
#endif
        data.fUpsampledWeight = 1.0f;
        data.fHistoryWeight   = 0.0f;
    }
}

#if defined(XC2FSR_PAIRED_FP32)
#undef FFX_MIN16_F
#undef FFX_MIN16_F2
#undef FFX_MIN16_F3
#undef FFX_MIN16_F4
#define FFX_MIN16_F  float16_t
#define FFX_MIN16_F2 f16vec2
#define FFX_MIN16_F3 f16vec3
#define FFX_MIN16_F4 f16vec4
#endif
