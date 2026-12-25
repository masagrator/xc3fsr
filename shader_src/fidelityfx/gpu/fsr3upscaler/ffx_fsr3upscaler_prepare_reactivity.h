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

#ifndef XC2FSR_KO
#define XC2FSR_KO 0   // xc2fsr timing experiments only (knock-outs, wrong output): 0 = normal
#endif

#ifndef XC2FSR_PR_LOCK_FLAT
#define XC2FSR_PR_LOCK_FLAT 0   // tried: same result but 6 more instructions (540 vs 534)
#endif
#ifndef XC2FSR_PR_DISOCC_FLAT
#define XC2FSR_PR_DISOCC_FLAT 0   // tried: bit-exact, 534 instead of 582 instructions but slower on the console (1.905 vs 1.865 ms): the branches skip samples
#endif

#ifndef XC2FSR_PR_GATHER
#define XC2FSR_PR_GATHER 1   // xc2fsr: the 2x2 previous depths and the 3x3 luma with gathers (same values) away from the border
#endif

#ifndef XC2FSR_PR_LDS
#if XC2FSR_PR_NO_LOCKS
#define XC2FSR_PR_LDS 0   // the tile only feeds the thin-feature test
#else
#define XC2FSR_PR_LDS 1
#endif
#endif
#ifndef XC2FSR_PR_LATE_BARRIER
#define XC2FSR_PR_LATE_BARRIER 0   // 1: the tile's barrier right before the thin-feature test, so the other fetches start before it
#endif
#ifndef XC2FSR_PR_LDS_DIRECT
#define XC2FSR_PR_LDS_DIRECT 1
#endif
#if XC2FSR_PR_LDS
// xc2fsr: the 8x8 group's 10x10 current luma in shared memory for the thin-feature 3x3 (100 fetches per group)
FFX_GROUPSHARED FfxFloat32 g_fXc2fsrLumaTile[100];
FfxInt32x2 g_iXc2fsrLumaOrigin;
void XC2FSR_LoadLumaTile(FfxUInt32x2 uGroupId, FfxUInt32 uLocalIndex)
{
    g_iXc2fsrLumaOrigin = FfxInt32x2(uGroupId) * 8 - FfxInt32x2(1, 1);
#if XC2FSR_PR_LDS_DIRECT
    // xc2fsr: the same 100 clamped loads without a division by 10: every thread loads tile (x, y) of the 8x8 corner, then
    // 36 threads the 2 right columns (20) and the 2 bottom rows (16)
    const FfxInt32x2 iLocal = FfxInt32x2(FfxInt32(uLocalIndex & 7u), FfxInt32(uLocalIndex >> 3u));
    g_fXc2fsrLumaTile[iLocal.y * 10 + iLocal.x] = LoadCurrentLuma(ClampLoad(g_iXc2fsrLumaOrigin, iLocal, RenderSize()));
    if (uLocalIndex < 36u) {
        const FfxUInt32 u = uLocalIndex - 20u;
        const FfxInt32x2 iRest = uLocalIndex < 20u ? FfxInt32x2(FfxInt32(8u + (uLocalIndex & 1u)), FfxInt32(uLocalIndex >> 1u))
                                                   : FfxInt32x2(FfxInt32(u & 7u), FfxInt32(8u + (u >> 3u)));
        g_fXc2fsrLumaTile[iRest.y * 10 + iRest.x] = LoadCurrentLuma(ClampLoad(g_iXc2fsrLumaOrigin, iRest, RenderSize()));
    }
#else
    // xc2fsr: 2 fixed steps (100 texels, 64 threads) with the bound tested on each: a loop whose trip count differs
    // between threads makes NVN reserve CRS stack memory
    FFX_UNROLL
    for (FfxUInt32 k = 0u; k < 2u; k++) {
        const FfxUInt32 i = uLocalIndex + k * 64u;
        if (i < 100u)
            g_fXc2fsrLumaTile[i] = LoadCurrentLuma(ClampLoad(g_iXc2fsrLumaOrigin, FfxInt32x2(FfxInt32(i % 10u), FfxInt32(i / 10u)), RenderSize()));
    }
#endif
#if !XC2FSR_PR_LATE_BARRIER
    barrier();
#endif
}
FfxFloat32 XC2FSR_TileLuma(FfxInt32x2 iPos)   // iPos clamped, within one texel of the group
{
    const FfxInt32x2 t = iPos - g_iXc2fsrLumaOrigin;
    return g_fXc2fsrLumaTile[t.y * 10 + t.x];
}
#endif

FfxFloat32 ComputeDisocclusions(FfxFloat32x2 fUv, FfxFloat32x2 fMotionVector, FfxFloat32 fCurrentDepthViewSpace)
{
    const FfxFloat32 fNearestDepthInMeters = ffxMin(fCurrentDepthViewSpace * ViewSpaceToMetersFactor(), FSR3UPSCALER_FP16_MAX);
    const FfxFloat32 fReconstructedDeptMvThreshold = ReconstructedDepthMvPxThreshold(fNearestDepthInMeters);

    fMotionVector *= FfxFloat32(Get4KVelocity(fMotionVector) > fReconstructedDeptMvThreshold);

    const FfxFloat32x2 fReprojectedUv       = fUv + fMotionVector;
#if XC2FSR_UNIFORM_CONST
    // xc2fsr: GetBilinearSamplingData with RenderSize as a per-frame float (same values)
    BilinearSamplingData bilinearInfo;
    {
        const FfxFloat32x2 fPxSample = fReprojectedUv * cbNvnDims.fU1.xy - FfxFloat32x2(0.5f, 0.5f);
        const FfxFloat32x2 fPxFrac = ffxFract(fPxSample);
        bilinearInfo.iBasePos = FfxInt32x2(floor(fPxSample));
        bilinearInfo.iOffsets[0] = FfxInt32x2(0, 0);
        bilinearInfo.iOffsets[1] = FfxInt32x2(1, 0);
        bilinearInfo.iOffsets[2] = FfxInt32x2(0, 1);
        bilinearInfo.iOffsets[3] = FfxInt32x2(1, 1);
        bilinearInfo.fWeights[0] = (1 - fPxFrac.x) * (1 - fPxFrac.y);
        bilinearInfo.fWeights[1] = (fPxFrac.x) * (1 - fPxFrac.y);
        bilinearInfo.fWeights[2] = (1 - fPxFrac.x) * (fPxFrac.y);
        bilinearInfo.fWeights[3] = (fPxFrac.x) * (fPxFrac.y);
    }
#else
    const BilinearSamplingData bilinearInfo = GetBilinearSamplingData(fReprojectedUv, RenderSize());
#endif

    FfxFloat32 fDisocclusion            = 0.0f;
    FfxFloat32 fWeightSum               = 0.0f;
    FfxBoolean bPotentialDisocclusion   = true;

#if XC2FSR_PR_GATHER
    // the 4 texels at iBasePos + (0,0) (1,0) (0,1) (1,1), when none of them is clamped
    const FfxBoolean bGather = all(greaterThanEqual(bilinearInfo.iBasePos, FfxInt32x2(0, 0))) && all(lessThanEqual(bilinearInfo.iBasePos, RenderSize() - FfxInt32x2(2, 2)));
    FfxFloat32 fPrevDepth[4];
    if (bGather) {
#if XC2FSR_UNIFORM_CONST
        const FfxUInt32x4 g = textureGather(r_reconstructed_previous_nearest_depth, FfxFloat32x2(bilinearInfo.iBasePos + FfxInt32x2(1, 1)) * cbNvnDims.fU1.zw, 0);
#else
        const FfxUInt32x4 g = textureGather(r_reconstructed_previous_nearest_depth, FfxFloat32x2(bilinearInfo.iBasePos + FfxInt32x2(1, 1)) / FfxFloat32x2(MaxRenderSize()), 0);
#endif
        fPrevDepth[0] = uintBitsToFloat(g.w); fPrevDepth[1] = uintBitsToFloat(g.z); fPrevDepth[2] = uintBitsToFloat(g.x); fPrevDepth[3] = uintBitsToFloat(g.y);
    } else {
        FFX_UNROLL
        for (FfxInt32 i = 0; i < 4; i++) fPrevDepth[i] = LoadReconstructedPrevDepth(ClampLoad(bilinearInfo.iBasePos, bilinearInfo.iOffsets[i], FfxInt32x2(RenderSize())));
    }
#endif

#if XC2FSR_PR_DISOCC_FLAT
    // xc2fsr: the same sums without nested branches: every sample's terms are computed, and a sample only adds when it
    // is used (on screen, weight above the threshold) and no earlier used sample ended the potential disocclusion.
    // Same operations in the same order on the samples that count, so the same result.
    const FfxFloat32 fHalfViewportWidthFlat = length(FfxFloat32x2(RenderSize()) * 0.5f);
    FFX_UNROLL
    for (FfxInt32 iSampleIndex = 0; iSampleIndex < 4; iSampleIndex++) {
        const FfxInt32x2 iSamplePos = ClampLoad(bilinearInfo.iBasePos, bilinearInfo.iOffsets[iSampleIndex], FfxInt32x2(RenderSize()));
        const FfxFloat32 fWeight = bilinearInfo.fWeights[iSampleIndex];
        const FfxBoolean bUsed = IsOnScreen(iSamplePos, RenderSize()) && (fWeight > fReconstructedDepthBilinearWeightThreshold);
        const FfxFloat32 fPrevNearestDepthViewSpace = GetViewSpaceDepth(fPrevDepth[iSampleIndex]);
        const FfxFloat32 fDepthDifference = fCurrentDepthViewSpace - fPrevNearestDepthViewSpace;
        bPotentialDisocclusion = bPotentialDisocclusion && (!bUsed || (fDepthDifference > FSR3UPSCALER_FP32_MIN));
        const FfxFloat32 fDepthThreshold = ffxMax(fCurrentDepthViewSpace, fPrevNearestDepthViewSpace);
        const FfxFloat32 Ksep = 1.37e-05f;
        const FfxFloat32 fRequiredDepthSeparation = Ksep * fHalfViewportWidthFlat * fDepthThreshold;
        const FfxBoolean bAdd = bUsed && bPotentialDisocclusion;
        fDisocclusion += bAdd ? ffxSaturate(FfxFloat32(fRequiredDepthSeparation / fDepthDifference)) * fWeight : 0.0f;
        fWeightSum += bAdd ? fWeight : 0.0f;
    }
#else
    // xc2fsr: no early exit in the loop condition (same result: once false it stays false), so the loop unrolls and
    // bilinearInfo's arrays stay in registers instead of local memory
    FFX_UNROLL
    for (FfxInt32 iSampleIndex = 0; iSampleIndex < 4; iSampleIndex++)
    if (bPotentialDisocclusion)
    {

        const FfxInt32x2 iOffset    = bilinearInfo.iOffsets[iSampleIndex];
        const FfxInt32x2 iSamplePos = ClampLoad(bilinearInfo.iBasePos, iOffset, FfxInt32x2(RenderSize()));

        if (IsOnScreen(iSamplePos, RenderSize())) {
            const FfxFloat32 fWeight = bilinearInfo.fWeights[iSampleIndex];
            if (fWeight > fReconstructedDepthBilinearWeightThreshold) {

#if XC2FSR_PR_GATHER
                const FfxFloat32 fPrevNearestDepthViewSpace = GetViewSpaceDepth(fPrevDepth[iSampleIndex]);
#else
                const FfxFloat32 fPrevNearestDepthViewSpace = GetViewSpaceDepth(LoadReconstructedPrevDepth(iSamplePos));
#endif
                const FfxFloat32 fDepthDifference           = fCurrentDepthViewSpace - fPrevNearestDepthViewSpace;
                
                bPotentialDisocclusion = bPotentialDisocclusion && (fDepthDifference > FSR3UPSCALER_FP32_MIN);

                if (bPotentialDisocclusion) {
                    const FfxFloat32 fHalfViewportWidth = length(FfxFloat32x2(RenderSize()) * 0.5f);
                    const FfxFloat32 fDepthThreshold    = ffxMax(fCurrentDepthViewSpace, fPrevNearestDepthViewSpace);

                    const FfxFloat32 Ksep = 1.37e-05f;
                    const FfxFloat32 fRequiredDepthSeparation = Ksep * fHalfViewportWidth * fDepthThreshold;

                    fDisocclusion += ffxSaturate(FfxFloat32(fRequiredDepthSeparation / fDepthDifference)) * fWeight;
                    fWeightSum += fWeight;
                }
            }
        }
    }

#endif
    fDisocclusion = (bPotentialDisocclusion && fWeightSum > 0) ? ffxSaturate(1.0f - fDisocclusion / fWeightSum) : 0.0f;

    return fDisocclusion;
}

FfxFloat32 ComputeMotionDivergence(FfxFloat32x2 fUv, FfxFloat32x2 fMotionVector, FfxFloat32 fCurrentDepthSample)
{
#if XC2FSR_UNIFORM_CONST
    const FfxInt32x2 iPxReprojectedPos = FfxInt32x2((fUv + fMotionVector) * cbNvnDims.fU1.xy);
#else
    const FfxInt32x2 iPxReprojectedPos = FfxInt32x2((fUv + fMotionVector) * RenderSize());
#endif
    const FfxFloat32 fReprojectedDepth = LoadDilatedDepth(iPxReprojectedPos);
    const FfxFloat32x2 fReprojectedMotionVector = LoadDilatedMotionVector(iPxReprojectedPos);

    const FfxFloat32 fReprojectedVelocity = Get4KVelocity(fReprojectedMotionVector);
    const FfxFloat32 f4KVelocity = Get4KVelocity(fMotionVector);

    const FfxFloat32 fMaxLen = max(length(fMotionVector), length(fReprojectedMotionVector));

    const FfxFloat32 fNucleusDepthInMeters = GetViewSpaceDepthInMeters(fReprojectedDepth);
    const FfxFloat32 fCurrentDepthInMeters = GetViewSpaceDepthInMeters(fCurrentDepthSample);

    const FfxFloat32 fDistanceFactor = MinDividedByMax(fNucleusDepthInMeters, fCurrentDepthInMeters);
    const FfxFloat32 fVelocityFactor = ffxSaturate(f4KVelocity / 10.0f);
    const FfxFloat32 fMotionVectorFieldConfidence = (1.0f - ffxSaturate(fReprojectedVelocity / f4KVelocity)) * fDistanceFactor * fVelocityFactor;

    return fMotionVectorFieldConfidence;
}

#ifndef XC2FSR_NO_INPUT_MASKS
#define XC2FSR_NO_INPUT_MASKS 1   // xc2fsr passes no reactive / transparency mask: FSR's defaults are 0 everywhere
#endif

FfxFloat32 DilateReactiveMasks(FfxInt32x2 iPxPos, FfxFloat32x2 fUv)
{
#if XC2FSR_NO_INPUT_MASKS
    return 0.0f;   // the max of 9 zero texels
#endif
    FfxFloat32 fDilatedReactiveMasks = 0.0f;
    
    FFX_UNROLL
    for (FfxInt32 y = -1; y <=1; y++)
    {
        FFX_UNROLL
        for (FfxInt32 x = -1; x <= 1; x++)
        {
            const FfxInt32x2 sampleCoord = ClampLoad(iPxPos, FfxInt32x2(x, y), FfxInt32x2(RenderSize()));
            fDilatedReactiveMasks = ffxMax(fDilatedReactiveMasks, LoadReactiveMask(sampleCoord));
        }
    }

    return fDilatedReactiveMasks;
}

FfxFloat32 DilateTransparencyAndCompositionMasks(FfxInt32x2 iPxPos, FfxFloat32x2 fUv)
{
#if XC2FSR_NO_INPUT_MASKS
    return 0.0f;
#endif
    const FfxFloat32x2 fUvTransparencyAndCompositionMask = ClampUv(fUv, RenderSize(), GetTransparencyAndCompositionMaskResourceDimensions());
    return SampleTransparencyAndCompositionMask(fUvTransparencyAndCompositionMask);
}

FfxFloat32 ComputeThinFeatureConfidence(FfxInt32x2 iPxPos)
{
    /*
     1 2 3
     4 0 5
     6 7 8
    */

    const FfxInt32      iNucleusIndex   = 0;
    const FfxInt32      iSampleCount    = 9;
    const FfxInt32x2    iSampleOffsets[iSampleCount] = {
        FfxInt32x2(+0, +0),
        FfxInt32x2(-1, -1),
        FfxInt32x2(+0, -1),
        FfxInt32x2(+1, -1),
        FfxInt32x2(-1, +0),
        FfxInt32x2(+1, +0),
        FfxInt32x2(-1, +1),
        FfxInt32x2(+0, +1),
        FfxInt32x2(+1, +1),
    };

    FfxFloat32 fSamples[iSampleCount];

    FfxFloat32 fLumaMin = FSR3UPSCALER_FP32_MAX;
    FfxFloat32 fLumaMax = FSR3UPSCALER_FP32_MIN;

#if XC2FSR_PR_LDS && XC2FSR_PR_LDS_DIRECT
    // xc2fsr: the tile was loaded with clamped positions, so tile[pos + offset] already holds the clamped neighbour: no
    // per-sample clamp / index math (same values)
    const FfxInt32x2 iTile = iPxPos - g_iXc2fsrLumaOrigin;
    const FfxInt32 iCentre = iTile.y * 10 + iTile.x;
    FFX_UNROLL
    for (FfxInt32 iSampleIndex = 0; iSampleIndex < iSampleCount; ++iSampleIndex) {
        fSamples[iSampleIndex] = g_fXc2fsrLumaTile[iCentre + iSampleOffsets[iSampleIndex].y * 10 + iSampleOffsets[iSampleIndex].x] * Exposure();
        fLumaMin = ffxMin(fLumaMin, fSamples[iSampleIndex]);
        fLumaMax = ffxMax(fLumaMax, fSamples[iSampleIndex]);
    }
#elif XC2FSR_PR_LDS
    FFX_UNROLL
    for (FfxInt32 iSampleIndex = 0; iSampleIndex < iSampleCount; ++iSampleIndex) {
        fSamples[iSampleIndex] = XC2FSR_TileLuma(ClampLoad(iPxPos, iSampleOffsets[iSampleIndex], FfxInt32x2(RenderSize()))) * Exposure();
        fLumaMin = ffxMin(fLumaMin, fSamples[iSampleIndex]);
        fLumaMax = ffxMax(fLumaMax, fSamples[iSampleIndex]);
    }
#elif XC2FSR_PR_GATHER
    if (all(greaterThanEqual(iPxPos, FfxInt32x2(1, 1))) && all(lessThanEqual(iPxPos, RenderSize() - FfxInt32x2(2, 2)))) {
        // gathers around the corners: a (x, y), b (x+1, y+1), c (x+1, y), d (x, y+1); components x = (i0, j1), y = (i1, j1), z = (i1, j0), w = (i0, j0)
        const FfxFloat32x2 fInv = 1.0f / FfxFloat32x2(MaxRenderSize());
        const FfxFloat32x4 a = textureGather(r_current_luma, FfxFloat32x2(iPxPos) * fInv, 0);
        const FfxFloat32x4 b = textureGather(r_current_luma, FfxFloat32x2(iPxPos + FfxInt32x2(1, 1)) * fInv, 0);
        const FfxFloat32x4 c = textureGather(r_current_luma, FfxFloat32x2(iPxPos + FfxInt32x2(1, 0)) * fInv, 0);
        const FfxFloat32x4 d = textureGather(r_current_luma, FfxFloat32x2(iPxPos + FfxInt32x2(0, 1)) * fInv, 0);
        fSamples[0] = a.y; fSamples[1] = a.w; fSamples[2] = a.z; fSamples[3] = c.z;
        fSamples[4] = a.x; fSamples[5] = b.z; fSamples[6] = d.x; fSamples[7] = b.x; fSamples[8] = b.y;
    } else {
        FFX_UNROLL
        for (FfxInt32 iSampleIndex = 0; iSampleIndex < iSampleCount; ++iSampleIndex)
            fSamples[iSampleIndex] = LoadCurrentLuma(ClampLoad(iPxPos, iSampleOffsets[iSampleIndex], FfxInt32x2(RenderSize())));
    }
    FFX_UNROLL
    for (FfxInt32 iSampleIndex = 0; iSampleIndex < iSampleCount; ++iSampleIndex) {
        fSamples[iSampleIndex] *= Exposure();
        fLumaMin = ffxMin(fLumaMin, fSamples[iSampleIndex]);
        fLumaMax = ffxMax(fLumaMax, fSamples[iSampleIndex]);
    }
#else
    FFX_UNROLL
    for (FfxInt32 iSampleIndex = 0; iSampleIndex < iSampleCount; ++iSampleIndex) {
        const FfxInt32x2 iPxSamplePos = ClampLoad(iPxPos, iSampleOffsets[iSampleIndex], FfxInt32x2(RenderSize()));
        fSamples[iSampleIndex]        = LoadCurrentLuma(iPxSamplePos) * Exposure();

        fLumaMin = ffxMin(fLumaMin, fSamples[iSampleIndex]);
        fLumaMax = ffxMax(fLumaMax, fSamples[iSampleIndex]);
    }
#endif

#if XC2FSR_PR_LOCK_FLAT
    // xc2fsr: the same tests without the bit mask: sample k is "similar" when its scaled difference is under the threshold,
    // the dissimilar ones give the min / max, and a corner rejects when its 3 neighbours (and the nucleus) are similar
    const FfxFloat32 fThreshold = 0.9f;
    const FfxFloat32 fInvLumaRange = 1.0f / (fLumaMax - fLumaMin);
    FfxBoolean bSim[9];
    FfxFloat32 fDissimilarLumaMin = FSR3UPSCALER_FP32_MAX;
    FfxFloat32 fDissimilarLumaMax = 0;
    FFX_UNROLL
    for (FfxInt32 iSampleIndex = 1; iSampleIndex < iSampleCount; ++iSampleIndex) {
        bSim[iSampleIndex] = abs(fSamples[iSampleIndex] - fSamples[iNucleusIndex]) * fInvLumaRange < fThreshold;
        fDissimilarLumaMin = ffxMin(fDissimilarLumaMin, bSim[iSampleIndex] ? FSR3UPSCALER_FP32_MAX : fSamples[iSampleIndex]);
        fDissimilarLumaMax = ffxMax(fDissimilarLumaMax, bSim[iSampleIndex] ? 0.0f : fSamples[iSampleIndex]);
    }
    const FfxBoolean bIsRidge = fSamples[iNucleusIndex] > fDissimilarLumaMax || fSamples[iNucleusIndex] < fDissimilarLumaMin;
    const FfxBoolean bRejected = (bSim[1] && bSim[2] && bSim[4]) || (bSim[2] && bSim[3] && bSim[5])
                              || (bSim[4] && bSim[6] && bSim[7]) || (bSim[5] && bSim[7] && bSim[8]);
    return (bIsRidge && !bRejected) ? 1.0f - fLumaMin / fLumaMax : 0.0f;
#else
    const FfxFloat32 fThreshold = 0.9f;
    FfxFloat32       fDissimilarLumaMin = FSR3UPSCALER_FP32_MAX;
    FfxFloat32       fDissimilarLumaMax = 0;

#define SETBIT(x) (1U << x)

    FfxUInt32 uPatternMask = SETBIT(iNucleusIndex); // Flag nucleus as similar

    const FfxUInt32 uNumRejectionMasks                  = 4;
    const FfxUInt32 uRejectionMasks[uNumRejectionMasks] = {
        SETBIT(1) | SETBIT(2) | SETBIT(4) | SETBIT(iNucleusIndex), // Upper left
        SETBIT(2) | SETBIT(3) | SETBIT(5) | SETBIT(iNucleusIndex), // Upper right
        SETBIT(4) | SETBIT(6) | SETBIT(7) | SETBIT(iNucleusIndex), // Lower left
        SETBIT(5) | SETBIT(7) | SETBIT(8) | SETBIT(iNucleusIndex)  // Lower right
    };

    FfxInt32 iBitIndex = 1;
    const FfxFloat32 fInvLumaRange = 1.0f / (fLumaMax - fLumaMin);   // xc2fsr: one reciprocal instead of 8 divisions
    FFX_UNROLL
    for (FfxInt32 iSampleIndex = 1; iSampleIndex < iSampleCount; ++iSampleIndex, ++iBitIndex) {

        const FfxFloat32 fDifference = abs(fSamples[iSampleIndex] - fSamples[iNucleusIndex]) * fInvLumaRange;

        if (fDifference < fThreshold)
        {
            uPatternMask |= SETBIT(iBitIndex);
        }
        else
        {
            fDissimilarLumaMin = ffxMin(fDissimilarLumaMin, fSamples[iSampleIndex]);
            fDissimilarLumaMax = ffxMax(fDissimilarLumaMax, fSamples[iSampleIndex]);
        }
    }

    const FfxBoolean bIsRidge = fSamples[iNucleusIndex] > fDissimilarLumaMax || fSamples[iNucleusIndex] < fDissimilarLumaMin;

    if (FFX_FALSE == bIsRidge)
    {
        return 0.0f;
    }

    // xc2fsr: no loop with a return inside: constant indices, uRejectionMasks stays constant (no local memory)
    const FfxBoolean bRejected = ((uPatternMask & uRejectionMasks[0]) == uRejectionMasks[0])
                              || ((uPatternMask & uRejectionMasks[1]) == uRejectionMasks[1])
                              || ((uPatternMask & uRejectionMasks[2]) == uRejectionMasks[2])
                              || ((uPatternMask & uRejectionMasks[3]) == uRejectionMasks[3]);
    if (bRejected)
    {
        return 0.0f;
    }

    return 1.0f - fLumaMin / fLumaMax;
#endif
}

FfxFloat32 UpdateAccumulation(FfxInt32x2 iPxPos, FfxFloat32x2 fUv, FfxFloat32x2 fMotionVector, FfxFloat32 fDisocclusion, FfxFloat32 fShadingChange)
{
    const FfxFloat32x2 fReprojectedUv = fUv + fMotionVector;
    FfxFloat32 fAccumulation = 0.0f;

    if (IsUvInside(fReprojectedUv)) {
#if XC2FSR_UNIFORM_CONST
        const FfxFloat32x2 fReprojectedUv_HW = ClampUvF(fReprojectedUv, cbNvnDims.fU3.xy, cbNvnDims.fU1.zw);
#else
        const FfxFloat32x2 fReprojectedUv_HW = ClampUv(fReprojectedUv, PreviousFrameRenderSize(), MaxRenderSize());
#endif
        fAccumulation                        = ffxSaturate(SampleAccumulation(fReprojectedUv_HW));
    }
    const FfxFloat32 fAccumulationAddedPerFrame= AccumulationAddedPerFrame(); //default is 0.333

    // Assume at frame N+0 fShadingChange is 1.0, and all subsequent frames fShadingChange is 0.0 and fDisocclusion is 0.0. Then,
    // frame N+0 fAccumulation will be 0.000
    // frame N+2 fAccumulation will be 0.000 + 0.333 * 1 == 0.333
    // frame N+3 fAccumulation will be 0.000 + 0.333 * 2 == 0.666
    // frame N+4 fAccumulation will be 0.000 + 0.333 * 3 == 0.999
    fAccumulation = ffxLerp(fAccumulation, 0.0f, fShadingChange);

    const FfxFloat32 fMinDisocclusionAccumulation = MinDisocclusionAccumulation(); //default is -0.333
    // Assume at frame N+0 fDisocclusion is 1.0, and all subsequent frames fShadingChange is 0.0 and fDisocclusion is 0.0. Then,
    // frame N+0 fAccumulation will be -0.333f (but normalized to store in unorm)
    // frame N+1 fAccumulation will be -0.333f + 0.333 * 1 == 0.000
    // frame N+2 fAccumulation will be -0.333f + 0.333 * 2 == 0.333
    // frame N+3 fAccumulation will be -0.333f + 0.333 * 3 == 0.666
    // frame N+4 fAccumulation will be -0.333f + 0.333 * 4 == 0.999
    fAccumulation = ffxLerp(fAccumulation, ffxMin(fMinDisocclusionAccumulation, fAccumulation), fDisocclusion);
    
    fAccumulation *= FfxFloat32(round(fAccumulation * 100.0f) > 1.0f);

    // Update for next frame, normalize to store in unorm
    const FfxFloat32 fAccumulatedFramesToStore = ffxSaturate(fAccumulation + fAccumulationAddedPerFrame);
    StoreAccumulation(iPxPos, fAccumulatedFramesToStore);

    return fAccumulation;
}

FfxFloat32 ComputeShadingChange(FfxFloat32x2 fUv)
{
    // NOTE: Here we re-apply jitter, will be reverted again when sampled in accumulation pass
#if XC2FSR_UNIFORM_CONST
    // xc2fsr: per-frame constants; the shading change texture is FARTHEST_MIP1's size (MaxRenderSize / 2) -> fU2.zw
    const FfxFloat32x2 fShadingChangeUv = ClampUvF(fUv - cbNvnDims.fU0.zw, cbNvnDims.fU2.xy, cbNvnDims.fU2.zw);
#else
    const FfxFloat32x2 fShadingChangeUv = ClampUv(fUv - Jitter() / RenderSize(), ShadingChangeRenderSize(), ShadingChangeMaxRenderSize());
#endif
    const FfxFloat32 fShadingChange = ffxSaturate(SampleShadingChange(fShadingChangeUv));

    return fShadingChange;
}

void PrepareReactivity(FfxInt32x2 iPxPos)
{
#if XC2FSR_UNIFORM_CONST
    const FfxFloat32x2 fUv = (iPxPos + 0.5f) * cbNvnDims.fU4.xy;
#else
    const FfxFloat32x2 fUv = (iPxPos + 0.5f) / RenderSize();
#endif
    const FfxFloat32x2 fMotionVector = LoadDilatedMotionVector(iPxPos);

    // Discard small mvs
    const FfxFloat32 f4KVelocity = Get4KVelocity(fMotionVector);

    const FfxFloat32x2 fDilatedUv = fUv + fMotionVector;
    const FfxFloat32 fDilatedDepth = LoadDilatedDepth(iPxPos);
    const FfxFloat32 fDepthInMeters = GetViewSpaceDepthInMeters(fDilatedDepth);

#if XC2FSR_KO == 1
    const FfxFloat32 fDisocclusion = 0.0f;
#else
    const FfxFloat32 fDisocclusion = ComputeDisocclusions(fUv, fMotionVector, GetViewSpaceDepth(fDilatedDepth));
#endif
    const FfxFloat32 fShadingChange = ffxMax(DilateReactiveMasks(iPxPos, fUv), ComputeShadingChange(fUv));

#if XC2FSR_KO == 2
    const FfxFloat32 fMotionDivergence = 0.0f;
#else
    const FfxFloat32 fMotionDivergence = ComputeMotionDivergence(fUv, fMotionVector, fDilatedDepth);
#endif
    const FfxFloat32 fDilatedTransparencyAndComposition = DilateTransparencyAndCompositionMasks(iPxPos, fUv);
    const FfxFloat32 fFinalReactiveness = ffxMax(fMotionDivergence, fDilatedTransparencyAndComposition);

    const FfxFloat32 fAccumulation = UpdateAccumulation(iPxPos, fUv, fMotionVector, fDisocclusion, fShadingChange);

    FfxFloat32x4 fOutput;
    fOutput[REACTIVE]       = fFinalReactiveness;
    fOutput[DISOCCLUSION]   = fDisocclusion;
    fOutput[SHADING_CHANGE] = fShadingChange;
    fOutput[ACCUMULAION]    = fAccumulation;

    StoreDilatedReactiveMasks(iPxPos, fOutput);

#if !XC2FSR_PR_NO_LOCKS   // xc2fsr option: no thin-feature locks
#if XC2FSR_PR_LDS && XC2FSR_PR_LATE_BARRIER
    barrier();
#endif
#if XC2FSR_KO == 3
    const FfxFloat32 fLockStrength = g_fXc2fsrLumaTile[(iPxPos.y & 7) * 10 + (iPxPos.x & 7)];
#else
    const FfxFloat32 fLockStrength = ComputeThinFeatureConfidence(iPxPos);
#endif
    if (fLockStrength > (1.0f / 100.0f))
    {
        StoreNewLocks(ComputeHrPosFromLrPos(FfxInt32x2(iPxPos)), fLockStrength);
    }
#endif
}
