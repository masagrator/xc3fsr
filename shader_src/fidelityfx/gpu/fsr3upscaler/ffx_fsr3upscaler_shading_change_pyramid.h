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

#ifndef XC2FSR_SCP_FAST
#define XC2FSR_SCP_FAST 1   // xc2fsr: gathered luma crosses + division-free matching (same result as FFX's code path)
#endif

FFX_GROUPSHARED FfxUInt32 spdCounter;

void SpdIncreaseAtomicCounter(FfxUInt32 slice)
{
    SPD_IncreaseAtomicCounter(spdCounter);
}

FfxUInt32 SpdGetAtomicCounter()
{
    return spdCounter;
}

void SpdResetAtomicCounter(FfxUInt32 slice)
{
    SPD_ResetAtomicCounter();
}

#ifndef SPD_PACKED_ONLY
FFX_GROUPSHARED FfxFloat32 spdIntermediateR[16][16];
FFX_GROUPSHARED FfxFloat32 spdIntermediateG[16][16];
FFX_GROUPSHARED FfxFloat32 spdIntermediateB[16][16];
FFX_GROUPSHARED FfxFloat32 spdIntermediateA[16][16];

FFX_STATIC const FfxInt32 DIFFERENCE        = 0;
FFX_STATIC const FfxInt32 SIGN_SUM          = 1;
FFX_STATIC const FfxInt32 MIP0_INDICATOR    = 2;

FfxFloat32x2 Sort2(FfxFloat32x2 v)
{
    return FfxFloat32x2(ffxMin(v.x, v.y), ffxMax(v.x, v.y));
}

// NVN port: five members instead of FfxFloat32 fSamples[5]: a struct holding an array went through local memory
// whenever a SampleSet was passed or returned (2 KB scratch per warp)
struct SampleSet
{
    FfxFloat32 s0, s1, s2, s3, s4;
};

#define CompareSwap(i, j) \
{ \
FfxFloat32 fTmp = ffxMin(fSet.s##i, fSet.s##j);\
fSet.s##j = ffxMax(fSet.s##i, fSet.s##j);\
fSet.s##i = fTmp;\
}

#if SHADING_CHANGE_SET_SIZE == 5
FFX_STATIC const FfxInt32x2 iSampleOffsets[5] = {FfxInt32x2(+0, +0), FfxInt32x2(-1, +0), FfxInt32x2(+1, +0), FfxInt32x2(+0, -1), FfxInt32x2(+0, +1)};

void SortSet(FFX_PARAMETER_INOUT SampleSet fSet)
{
    CompareSwap(0, 3);
    CompareSwap(1, 4);
    CompareSwap(0, 2);
    CompareSwap(1, 3);
    CompareSwap(0, 1);
    CompareSwap(2, 4);
    CompareSwap(1, 2);
    CompareSwap(3, 4);
    CompareSwap(2, 3);
}
#endif

// NVN port: a / b index the sets dynamically, which made glslc keep every inlined SampleSet in local memory
// (259 KB scratch per warp). Select chains keep them in registers.
FfxFloat32 SetSampleAt(SampleSet fSet, FfxInt32 i)
{
    return i == 0 ? fSet.s0 : (i == 1 ? fSet.s1 : (i == 2 ? fSet.s2 : (i == 3 ? fSet.s3 : fSet.s4)));
}

FfxFloat32 ComputeMinimumDifference(FfxInt32x2 iPxPos, SampleSet fSet0, SampleSet fSet1)
{
    FfxFloat32 fMinDiff = FSR3UPSCALER_FP16_MAX - 1;
    SortSet(fSet0);
    SortSet(fSet1);

    const FfxFloat32 fMax = ffxMin(fSet0.s4, fSet1.s4);

    if (fMax > FSR3UPSCALER_FP32_MIN) {

        // xc2fsr: the sets are sorted and a / b only grow, so each set is a queue whose head is the element at a / b:
        // a += 1 shifts set 0 down (the last element stays, like SetSampleAt clamping an index past the end).
        // No indexing at all: glslc kept the indexed sets in local memory.
        FfxFloat32 A0 = fSet0.s0, A1 = fSet0.s1, A2 = fSet0.s2, A3 = fSet0.s3, A4 = fSet0.s4;
        FfxFloat32 B0 = fSet1.s0, B1 = fSet1.s1, B2 = fSet1.s2, B3 = fSet1.s3, B4 = fSet1.s4;

        // xc2fsr: a constant loop count with FFX's exit test on each step instead (a loop whose exit differs between
        // threads makes NVN reserve CRS stack memory): once fMinDiff is FP16_MAX nothing changes the result
        for (FfxInt32 i = 0; i < SHADING_CHANGE_SET_SIZE; i++) {
          if (fMinDiff < FSR3UPSCALER_FP16_MAX) {

            const FfxFloat32 fA = A0, fB = B0;
            FfxFloat32 fDiff = fA - fB;

            if (abs(fDiff) > FSR3UPSCALER_FP16_MIN) {

                fDiff = sign(fDiff) * (1.0f - MinDividedByMax(fA, fB));

                fMinDiff = (abs(fDiff) < abs(fMinDiff)) ? fDiff : fMinDiff;

                // a += (fA < fB)
                if (fA < fB) { A0 = A1; A1 = A2; A2 = A3; A3 = A4; }
                // b += (set0[a] >= fB), with the updated a (as the original)
                if (A0 >= fB) { B0 = B1; B1 = B2; B2 = B3; B3 = B4; }
            }
            else
            {
                fMinDiff = FSR3UPSCALER_FP16_MAX;
            }
          }
        }
    }

    return fMinDiff * FfxFloat32(fMinDiff < (FSR3UPSCALER_FP16_MAX - 1));
}

#if XC2FSR_SCP_FAST
// xc2fsr: ComputeMinimumDifference without a division per step. |fDiff| = 1 - min/max = |a - b| / max, so the smallest
// one is found by cross-multiplying (|d| * den < num * max) and divided once at the end. Same walk, same early exit.
FfxFloat32 XC2FSR_ComputeMinimumDifference(SampleSet fSet0, SampleSet fSet1)
{
    SortSet(fSet0);
    SortSet(fSet1);

    // ratio fNum / fDen starts at 2 (above any 1 - min/max), so the first step always takes it like FFX's FP16_MAX - 1
    FfxFloat32 fNum = 2.0f, fDen = 1.0f, fSign = 0.0f;
    FfxBoolean bValid = ffxMin(fSet0.s4, fSet1.s4) > FSR3UPSCALER_FP32_MIN;

    if (bValid) {
        FfxFloat32 A0 = fSet0.s0, A1 = fSet0.s1, A2 = fSet0.s2, A3 = fSet0.s3, A4 = fSet0.s4;
        FfxFloat32 B0 = fSet1.s0, B1 = fSet1.s1, B2 = fSet1.s2, B3 = fSet1.s3, B4 = fSet1.s4;

        // xc2fsr: no break (a data-dependent loop exit makes NVN reserve CRS stack memory): an invalid step clears bValid,
        // which decides the result, so the steps after it may run on
        FFX_UNROLL
        for (FfxInt32 i = 0; i < SHADING_CHANGE_SET_SIZE; i++) {
            const FfxFloat32 fA = A0, fB = B0;
            const FfxFloat32 fDiff = fA - fB;
            const FfxFloat32 fAbsDiff = abs(fDiff);
            bValid = bValid && (fAbsDiff > FSR3UPSCALER_FP16_MIN);   // FFX: fMinDiff = FP16_MAX, the result is 0
            const FfxFloat32 fMaxAB = ffxMax(fA, fB);
            if (fAbsDiff * fDen < fNum * fMaxAB) {
                fNum = fAbsDiff; fDen = fMaxAB; fSign = sign(fDiff);
            }
            if (fA < fB) { A0 = A1; A1 = A2; A2 = A3; A3 = A4; }
            if (A0 >= fB) { B0 = B1; B1 = B2; B2 = B3; B3 = B4; }
        }
    }

    return bValid ? fSign * (fNum / fDen) : 0.0f;
}

FfxFloat32x2 g_fXc2fsrInvLumaSize;   // 1 / luma texture size (MaxRenderSize), set once per thread

// 5-cross (centre, left, right, up, down) around p: 2 gathers inside the frame, clamped fetches on its border row/column
// textureGather components: x = (i0, j1), y = (i1, j1), z = (i1, j0), w = (i0, j0)
#define XC2FSR_CROSS(NAME, TEX, LOAD) \
SampleSet NAME(FfxInt32x2 p, FfxInt32x2 iSize) \
{ \
    SampleSet s; \
    if (all(greaterThanEqual(p, FfxInt32x2(1, 1))) && all(lessThanEqual(p, iSize - FfxInt32x2(2, 2)))) { \
        const FfxFloat32x2 fInvTex = g_fXc2fsrInvLumaSize; \
        const FfxFloat32x4 g0 = textureGather(TEX, FfxFloat32x2(p) * fInvTex, 0); \
        const FfxFloat32x4 g1 = textureGather(TEX, FfxFloat32x2(p + FfxInt32x2(1, 1)) * fInvTex, 0); \
        s.s0 = g0.y; s.s1 = g0.x; s.s2 = g1.z; s.s3 = g0.z; s.s4 = g1.x; \
    } else { \
        s.s0 = LOAD(ClampLoad(p, FfxInt32x2(+0, +0), iSize)); \
        s.s1 = LOAD(ClampLoad(p, FfxInt32x2(-1, +0), iSize)); \
        s.s2 = LOAD(ClampLoad(p, FfxInt32x2(+1, +0), iSize)); \
        s.s3 = LOAD(ClampLoad(p, FfxInt32x2(+0, -1), iSize)); \
        s.s4 = LOAD(ClampLoad(p, FfxInt32x2(+0, +1), iSize)); \
    } \
    return s; \
}
XC2FSR_CROSS(XC2FSR_CurrentCross, r_current_luma, LoadCurrentLuma)
XC2FSR_CROSS(XC2FSR_PreviousCross, r_previous_luma, LoadPreviousLuma)
#undef XC2FSR_CROSS

FfxFloat32 XC2FSR_PrepareSample(FfxFloat32 fLuma, FfxFloat32 fScale)
{
    return ffxMax(ffxPow(fLuma * fScale, fShadingChangeSamplePow), FSR3UPSCALER_EPSILON);
}

SampleSet XC2FSR_PrepareSet(SampleSet s, FfxFloat32 fScale)
{
    s.s0 = XC2FSR_PrepareSample(s.s0, fScale); s.s1 = XC2FSR_PrepareSample(s.s1, fScale); s.s2 = XC2FSR_PrepareSample(s.s2, fScale);
    s.s3 = XC2FSR_PrepareSample(s.s3, fScale); s.s4 = XC2FSR_PrepareSample(s.s4, fScale);
    return s;
}
#endif

SampleSet GetCurrentLumaBilinearSamples(FfxFloat32x2 fUv)
{
    const FfxFloat32x2 fUvJittered = fUv + Jitter() / RenderSize();
    const FfxInt32x2   iBasePos    = FfxInt32x2(floor(fUvJittered * RenderSize()));

    SampleSet fSet;

    // NVN port: unrolled by hand (constant indices keep the set in registers, see SetSampleAt)
#define XC2FSR_CUR_SAMPLE(k, ox, oy) \
    fSet.s##k = ffxMax(ffxPow(LoadCurrentLuma(ClampLoad(iBasePos, FfxInt32x2(ox, oy), RenderSize())) * Exposure(), fShadingChangeSamplePow), FSR3UPSCALER_EPSILON);
    XC2FSR_CUR_SAMPLE(0, +0, +0)
    XC2FSR_CUR_SAMPLE(1, -1, +0)
    XC2FSR_CUR_SAMPLE(2, +1, +0)
    XC2FSR_CUR_SAMPLE(3, +0, -1)
    XC2FSR_CUR_SAMPLE(4, +0, +1)
#undef XC2FSR_CUR_SAMPLE

    return fSet;
}

struct PreviousLumaBilinearSamplesData
{
    SampleSet fSet;
    FfxBoolean bIsExistingSample;
};

PreviousLumaBilinearSamplesData GetPreviousLumaBilinearSamples(FfxFloat32x2 fUv, FfxFloat32x2 fMotionVector)
{
    PreviousLumaBilinearSamplesData data;

    const FfxFloat32x2 fUvJittered = fUv + PreviousFrameJitter() / PreviousFrameRenderSize();
    const FfxFloat32x2 fReprojectedUv = fUvJittered + fMotionVector;

    data.bIsExistingSample = IsUvInside(fReprojectedUv);

    if (data.bIsExistingSample) {

        const FfxInt32x2 iBasePos = FfxInt32x2(floor(fReprojectedUv * PreviousFrameRenderSize()));

#define XC2FSR_PREV_SAMPLE(k, ox, oy) \
        data.fSet.s##k = ffxMax(ffxPow(LoadPreviousLuma(ClampLoad(iBasePos, FfxInt32x2(ox, oy), PreviousFrameRenderSize())) * DeltaPreExposure() * Exposure(), fShadingChangeSamplePow), FSR3UPSCALER_EPSILON);
        XC2FSR_PREV_SAMPLE(0, +0, +0)
        XC2FSR_PREV_SAMPLE(1, -1, +0)
        XC2FSR_PREV_SAMPLE(2, +1, +0)
        XC2FSR_PREV_SAMPLE(3, +0, -1)
        XC2FSR_PREV_SAMPLE(4, +0, +1)
#undef XC2FSR_PREV_SAMPLE
    }

    return data;
}

FfxFloat32 ComputeDiff(FfxInt32x2 iPxPos, FfxFloat32x2 fUv, FfxFloat32x2 fMotionVector)
{
#if XC2FSR_SCP_FAST
    // GetCurrentLumaBilinearSamples / GetPreviousLumaBilinearSamples with gathers, then the division-free matching
    const FfxFloat32x2 fUvJittered = fUv + Jitter() / RenderSize();
    const FfxInt32x2 iCurrentBase = FfxInt32x2(floor(fUvJittered * RenderSize()));
    const FfxFloat32x2 fReprojectedUv = fUv + PreviousFrameJitter() / PreviousFrameRenderSize() + fMotionVector;
    FfxFloat32 fMinDiff = 0.0f;
    if (IsUvInside(fReprojectedUv)) {
        const FfxInt32x2 iPreviousBase = FfxInt32x2(floor(fReprojectedUv * PreviousFrameRenderSize()));
        const SampleSet fCurrent = XC2FSR_PrepareSet(XC2FSR_CurrentCross(iCurrentBase, RenderSize()), Exposure());
        const SampleSet fPrevious = XC2FSR_PrepareSet(XC2FSR_PreviousCross(iPreviousBase, PreviousFrameRenderSize()), DeltaPreExposure() * Exposure());
        fMinDiff = XC2FSR_ComputeMinimumDifference(fCurrent, fPrevious);
    }
#if defined(XC2FSR_SCP_ZERO_TEST)
    fMinDiff = 0.0f;   // test harness sanity check only
#endif
    return fMinDiff;
#else
    FfxFloat32 fMinDiff = 0.0f;

    const SampleSet fCurrentSamples = GetCurrentLumaBilinearSamples(fUv);
    const PreviousLumaBilinearSamplesData previousData = GetPreviousLumaBilinearSamples(fUv, fMotionVector);

    if (previousData.bIsExistingSample) {
        fMinDiff = ComputeMinimumDifference(iPxPos, fCurrentSamples, previousData.fSet);
    }

    return fMinDiff;
#endif
}

#if XC2FSR_SCP_2X2
// xc2fsr: SpdLoadSourceImage for a 2x2 block at once. The 4 pixels' current luma crosses share 12 loads (20 separately);
// the previous luma, motion vectors and the matching are per pixel as before.
FfxFloat32 XC2FSR_CurrentLuma(FfxInt32x2 iBasePos, FfxInt32x2 iOffset)
{
    return ffxMax(ffxPow(LoadCurrentLuma(ClampLoad(iBasePos, iOffset, RenderSize())) * Exposure(), fShadingChangeSamplePow), FSR3UPSCALER_EPSILON);
}

FfxFloat32 XC2FSR_DiffWithCurrent(FfxInt32x2 iPxSamplePos, SampleSet fCurrentSamples)
{
    const FfxFloat32x2 fDilatedMotionVector = LoadDilatedMotionVector(iPxSamplePos);
    const FfxFloat32x2 fUv = (iPxSamplePos + 0.5f) / RenderSize();
    const PreviousLumaBilinearSamplesData previousData = GetPreviousLumaBilinearSamples(fUv, fDilatedMotionVector);
    FfxFloat32 fMinDiff = 0.0f;
    if (previousData.bIsExistingSample) {
        fMinDiff = ComputeMinimumDifference(iPxSamplePos, fCurrentSamples, previousData.fSet);
    }
    return fMinDiff;
}

FfxFloat32x4 XC2FSR_SourceOutput(FfxFloat32 fScaledAndSignedLumaDiff)
{
    return FfxFloat32x4(fScaledAndSignedLumaDiff, (fScaledAndSignedLumaDiff != 0.0f) ? sign(fScaledAndSignedLumaDiff) : 0.0f, 1.0f, 0.0f);
}

SampleSet XC2FSR_Set(FfxFloat32 c, FfxFloat32 l, FfxFloat32 r, FfxFloat32 u, FfxFloat32 d)
{
    SampleSet s;
    s.s0 = c; s.s1 = l; s.s2 = r; s.s3 = u; s.s4 = d;
    return s;
}

// sum of SpdLoadSourceImage over (0,0) (0,1) (1,0) (1,1) from base, in that order
FfxFloat32x4 XC2FSR_LoadSourceImage2x2(FfxInt32x2 iBase)
{
    const FfxInt32x2 p00 = ClampLoad(iBase, FfxInt32x2(0, 0), RenderSize());
    const FfxInt32x2 o   = ClampLoad(iBase, FfxInt32x2(1, 1), RenderSize()) - p00;   // 0 where the block is clamped at the edge

    // GetCurrentLumaBilinearSamples' base position: the pixel plus the same jitter offset for every pixel
    const FfxFloat32x2 fUv00 = (p00 + 0.5f) / RenderSize();
    const FfxInt32x2 c = FfxInt32x2(floor((fUv00 + Jitter() / RenderSize()) * RenderSize())) - p00;
    const FfxInt32x2 b = p00 + c;

    // gXY = current luma at b + (X - 1, Y - 1)
    const FfxFloat32 g10 = XC2FSR_CurrentLuma(b, FfxInt32x2( 0, -1)), g20 = XC2FSR_CurrentLuma(b, FfxInt32x2( 1, -1));
    const FfxFloat32 g01 = XC2FSR_CurrentLuma(b, FfxInt32x2(-1,  0)), g11 = XC2FSR_CurrentLuma(b, FfxInt32x2( 0,  0));
    const FfxFloat32 g21 = XC2FSR_CurrentLuma(b, FfxInt32x2( 1,  0)), g31 = XC2FSR_CurrentLuma(b, FfxInt32x2( 2,  0));
    const FfxFloat32 g02 = XC2FSR_CurrentLuma(b, FfxInt32x2(-1,  1)), g12 = XC2FSR_CurrentLuma(b, FfxInt32x2( 0,  1));
    const FfxFloat32 g22 = XC2FSR_CurrentLuma(b, FfxInt32x2( 1,  1)), g32 = XC2FSR_CurrentLuma(b, FfxInt32x2( 2,  1));
    const FfxFloat32 g13 = XC2FSR_CurrentLuma(b, FfxInt32x2( 0,  2)), g23 = XC2FSR_CurrentLuma(b, FfxInt32x2( 1,  2));

    // sets in SampleSet order: centre, left, right, up, down
    FfxFloat32 d00 = XC2FSR_DiffWithCurrent(p00,                         XC2FSR_Set(g11, g01, g21, g10, g12));
    FfxFloat32 d01 = XC2FSR_DiffWithCurrent(p00 + FfxInt32x2(0, 1),      XC2FSR_Set(g12, g02, g22, g11, g13));
    FfxFloat32 d10 = XC2FSR_DiffWithCurrent(p00 + FfxInt32x2(1, 0),      XC2FSR_Set(g21, g11, g31, g20, g22));
    FfxFloat32 d11 = XC2FSR_DiffWithCurrent(p00 + FfxInt32x2(1, 1),      XC2FSR_Set(g22, g12, g32, g21, g23));
    // clamped at the edge: the pixel is the same as one already done
    d01 = (o.y == 0) ? d00 : d01;
    d10 = (o.x == 0) ? d00 : d10;
    d11 = (o.x == 0) ? d01 : ((o.y == 0) ? d10 : d11);

    FfxFloat32x4 s = FfxFloat32x4(0, 0, 0, 0);
    s += XC2FSR_SourceOutput(d00);
    s += XC2FSR_SourceOutput(d01);
    s += XC2FSR_SourceOutput(d10);
    s += XC2FSR_SourceOutput(d11);
    return s;
}
#endif

FfxFloat32x4 SpdLoadSourceImage(FfxFloat32x2 iPxPos, FfxUInt32 slice)
{
    const FfxInt32x2   iPxSamplePos = ClampLoad(FfxInt32x2(iPxPos), FfxInt32x2(0, 0), FfxInt32x2(RenderSize()));
    const FfxFloat32x2 fDilatedMotionVector = LoadDilatedMotionVector(iPxSamplePos);
    const FfxFloat32x2 fUv = (iPxSamplePos + 0.5f) / RenderSize();

    const FfxFloat32 fScaledAndSignedLumaDiff = ComputeDiff(iPxSamplePos, fUv, fDilatedMotionVector);

    FfxFloat32x4 fOutput    = FfxFloat32x4(0.0f, 0.0f, 0.0f, 0.0f);
    fOutput[DIFFERENCE]     = fScaledAndSignedLumaDiff;
    fOutput[SIGN_SUM]       = (fScaledAndSignedLumaDiff != 0.0f) ? sign(fScaledAndSignedLumaDiff) : 0.0f;
    fOutput[MIP0_INDICATOR] = 1.0f;

    return fOutput;
}

FfxFloat32x4 SpdLoad(FfxInt32x2 tex, FfxUInt32 slice)
{
    return FfxFloat32x4(RWLoadPyramid(tex, 5), 0, 0);
}

FfxFloat32x4 SpdReduce4(FfxFloat32x4 v0, FfxFloat32x4 v1, FfxFloat32x4 v2, FfxFloat32x4 v3)
{
    return (v0 + v1 + v2 + v3) * 0.25f;
}

void SpdStore(FfxInt32x2 pix, FfxFloat32x4 outValue, FfxUInt32 index, FfxUInt32 slice)
{
    if (index >= iShadingChangeMipStart)
    {
        StorePyramid(pix, outValue.xy, index);
    }
}

FfxFloat32x4 SpdLoadIntermediate(FfxUInt32 x, FfxUInt32 y)
{
    return FfxFloat32x4(
        spdIntermediateR[x][y],
        spdIntermediateG[x][y],
        spdIntermediateB[x][y],
        spdIntermediateA[x][y]);
}
void SpdStoreIntermediate(FfxUInt32 x, FfxUInt32 y, FfxFloat32x4 value)
{
    spdIntermediateR[x][y] = value.x;
    spdIntermediateG[x][y] = value.y;
    spdIntermediateB[x][y] = value.z;
    spdIntermediateA[x][y] = value.w;
}

#endif

// define fetch and store functions Packed
#if FFX_HALF

FFX_GROUPSHARED FfxFloat16x2 spdIntermediateRG[16][16];
FFX_GROUPSHARED FfxFloat16x2 spdIntermediateBA[16][16];

FfxFloat16x4 SpdLoadSourceImageH(FfxFloat32x2 tex, FfxUInt32 slice)
{
    return FfxFloat16x4(0, 0, 0, 0);
}

FfxFloat16x4 SpdLoadH(FfxInt32x2 p, FfxUInt32 slice)
{
    return FfxFloat16x4(0, 0, 0, 0);
}

void SpdStoreH(FfxInt32x2 p, FfxFloat16x4 value, FfxUInt32 mip, FfxUInt32 slice)
{
}

FfxFloat16x4 SpdLoadIntermediateH(FfxUInt32 x, FfxUInt32 y)
{
    return FfxFloat16x4(
        spdIntermediateRG[x][y].x,
        spdIntermediateRG[x][y].y,
        spdIntermediateBA[x][y].x,
        spdIntermediateBA[x][y].y);
}

void SpdStoreIntermediateH(FfxUInt32 x, FfxUInt32 y, FfxFloat16x4 value)
{
    spdIntermediateRG[x][y] = value.xy;
    spdIntermediateBA[x][y] = value.zw;
}

FfxFloat16x4 SpdReduce4H(FfxFloat16x4 v0, FfxFloat16x4 v1, FfxFloat16x4 v2, FfxFloat16x4 v3)
{
    return (v0 + v1 + v2 + v3) * FfxFloat16(0.25);
}
#endif

#include "spd/ffx_spd.h"

#if !FFX_HALF && defined(FFX_SPD_NO_WAVE_OPERATIONS)
// xc2fsr: SPD's mips 0 and 1 (SpdDownsampleMips_0_1_LDS) with the 16 source loads in a loop that is not unrolled.
// Every source load is a full ComputeDiff (10 luma loads, two sort networks, the matching loop); SPD's unrolled
// version inlines it 16 times, which made the fully inlined shader too large for glslc. Same samples, same order
// of the sums (SpdReduce4 = average), same stores.
void XC2FSR_DownsampleMips_0_1(FfxUInt32 x, FfxUInt32 y, FfxUInt32x2 workGroupID, FfxUInt32 localInvocationIndex, FfxUInt32 slice)
{
    FfxFloat32x4 v0 = FfxFloat32x4(0, 0, 0, 0), v1 = v0, v2 = v0, v3 = v0;
#if XC2FSR_SCP_FAST
    g_fXc2fsrInvLumaSize = 1.0f / FfxFloat32x2(MaxRenderSize());
#endif

    [[dont_unroll]]
    for (FfxUInt32 q = 0; q < 4; q++)
    {
        // quadrant q: tex offset (0,0) (32,0) (0,32) (32,32), mip 0 offset (0,0) (16,0) (0,16) (16,16)
        const FfxUInt32x2 qOff = FfxUInt32x2(q & 1, q >> 1);
        const FfxUInt32x2 base = workGroupID.xy * 64 + FfxUInt32x2(x * 2, y * 2) + qOff * 32;
#if XC2FSR_SCP_HALF
        // xc2fsr fast option: one luma difference per 2x2 block (its top-left pixel) instead of the average of four
        FfxFloat32x4 s = SpdLoadSourceImage(FfxInt32x2(base), slice) * 4.0f;
#elif XC2FSR_SCP_2X2
        FfxFloat32x4 s = XC2FSR_LoadSourceImage2x2(FfxInt32x2(base));
#else
        FfxFloat32x4 s = FfxFloat32x4(0, 0, 0, 0);
        [[dont_unroll]]
        for (FfxUInt32 k = 0; k < 4; k++)
        {
            // SpdReduceLoadSourceImage order: (0,0) (0,1) (1,0) (1,1)
            s += SpdLoadSourceImage(FfxInt32x2(base + FfxUInt32x2(k >> 1, k & 1)), slice);
        }
#endif
        s *= 0.25f;
        SpdStore(FfxInt32x2(workGroupID.xy * 32 + FfxUInt32x2(x, y) + qOff * 16), s, 0, slice);
        v0 = (q == 0) ? s : v0;
        v1 = (q == 1) ? s : v1;
        v2 = (q == 2) ? s : v2;
        v3 = (q == 3) ? s : v3;
    }

#define XC2FSR_MIP1(V, I) \
    SpdStoreIntermediate(x, y, V); \
    ffxSpdWorkgroupShuffleBarrier(); \
    if (localInvocationIndex < 64) \
    { \
        V = SpdReduceIntermediate(FfxUInt32x2(x * 2 + 0, y * 2 + 0), FfxUInt32x2(x * 2 + 1, y * 2 + 0), FfxUInt32x2(x * 2 + 0, y * 2 + 1), FfxUInt32x2(x * 2 + 1, y * 2 + 1)); \
        SpdStore(FfxInt32x2(workGroupID.xy * 16) + FfxInt32x2(x + (I % 2) * 8, y + (I / 2) * 8), V, 1, slice); \
    } \
    ffxSpdWorkgroupShuffleBarrier();
    XC2FSR_MIP1(v0, 0)
    XC2FSR_MIP1(v1, 1)
    XC2FSR_MIP1(v2, 2)
    XC2FSR_MIP1(v3, 3)
#undef XC2FSR_MIP1

    if (localInvocationIndex < 64)
    {
        SpdStoreIntermediate(x + 0, y + 0, v0);
        SpdStoreIntermediate(x + 8, y + 0, v1);
        SpdStoreIntermediate(x + 0, y + 8, v2);
        SpdStoreIntermediate(x + 8, y + 8, v3);
    }
}
#endif

void ComputeShadingChangePyramid(FfxUInt32x3 WorkGroupId, FfxUInt32 LocalThreadIndex)
{
#if FFX_HALF
    SpdDownsampleH(
        FfxUInt32x2(WorkGroupId.xy),
        FfxUInt32(LocalThreadIndex),
        FfxUInt32(MipCount()),
        FfxUInt32(NumWorkGroups()),
        FfxUInt32(WorkGroupId.z),
        FfxUInt32x2(WorkGroupOffset()));
#else
    // xc2fsr: the shading change pass reads only mips 0..2 of this pyramid (ffx_fsr3upscaler_shading_change.h
    // s_MipLevelsToUse = 3), so only SPD's mips 0..2: no code for mips 3+ or the single-workgroup tail, which keeps the
    // fully inlined shader small enough for glslc
    const FfxUInt32x2 workGroupID = FfxUInt32x2(WorkGroupId.xy) + FfxUInt32x2(WorkGroupOffset());
    const FfxUInt32x2 sub_xy = ffxRemapForWaveReduction(LocalThreadIndex % 64);
    const FfxUInt32 x = sub_xy.x + 8 * ((LocalThreadIndex >> 6) % 2);
    const FfxUInt32 y = sub_xy.y + 8 * ((LocalThreadIndex >> 7));
    XC2FSR_DownsampleMips_0_1(x, y, workGroupID, LocalThreadIndex, WorkGroupId.z);
    ffxSpdWorkgroupShuffleBarrier();
    SpdDownsampleMip_2(x, y, workGroupID, LocalThreadIndex, 2, WorkGroupId.z);
#endif
}
