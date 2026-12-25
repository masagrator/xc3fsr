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

#ifndef FFX_FRAMEINTERPOLATION_GAME_MOTION_VECTOR_FIELD_H
#define FFX_FRAMEINTERPOLATION_GAME_MOTION_VECTOR_FIELD_H

FfxUInt32 getPriorityFactorFromViewSpaceDepth(FfxFloat32 fViewSpaceDepthInMeters)
{
    fViewSpaceDepthInMeters = ffxPow(fViewSpaceDepthInMeters, 0.33f);

    FfxUInt32 uPriorityFactor = FfxUInt32(FfxFloat32(1 - (fViewSpaceDepthInMeters * (1.0f / (1.0f + fViewSpaceDepthInMeters)))) * PRIORITY_HIGH_MAX);

    return ffxMax(1, uPriorityFactor);
}

FFX_GROUPSHARED FfxUInt32 sXc2fsrSecondarySteps;   // xc2fsr: the workgroup's secondary vector loop count
#ifndef XC2FSR_GMV_SHARED_BARRIER
#define XC2FSR_GMV_SHARED_BARRIER 2   // console: 2 (barrier()) with the gather below 2.17 -> 1.82 ms; 0 = groupMemoryBarrier (MEMBAR.GL)
#endif
#if XC2FSR_GMV_SHARED_BARRIER == 2 || (XC2FSR_FG_LDS_BARRIER && !XC2FSR_GMV_SHARED_BARRIER)
#define XC2FSR_GMV_BARRIER barrier()   // compute barrier(): execution + shared memory (Workgroup) ordering
#elif XC2FSR_GMV_SHARED_BARRIER
// xc2fsr: the loop count only needs shared memory ordered: groupMemoryBarrier() (MEMBAR.CTA) also made every warp wait
// until its 8 image atomics had completed. AMD's pass has no barrier here at all (no ordering between the primary and
// secondary vectors of different threads), so the field gets the same writes.
#define XC2FSR_GMV_BARRIER memoryBarrierShared(); barrier()
#else
#define XC2FSR_GMV_BARRIER FFX_GROUP_MEMORY_BARRIER
#endif

#ifndef XC2FSR_FG_KO
#define XC2FSR_FG_KO 0   // xc2fsr timing experiments only (knock-outs, wrong output): 0 = normal
#endif
#if XC2FSR_FG_KO == 3
#define XC2FSR_KO_GMV_PRIMARY && RenderSize().x < 0   // never true: keeps the bindings
#elif XC2FSR_FG_KO == 5
#define XC2FSR_KO_GMV_PRIMARY && uLowPriorityFactor == 0x7FFFFFFFu   // never true, but keeps the backbuffer samples
#else
#define XC2FSR_KO_GMV_PRIMARY
#endif
#ifndef XC2FSR_GMV_LDS_PRIMARY
#define XC2FSR_GMV_LDS_PRIMARY 0
#endif
#if XC2FSR_GMV_LDS_PRIMARY
// xc2fsr: the primary vectors' atomic max first into a 12x12 shared-memory tile around the 8x8 group (origin group - 2),
// then one global atomic max per written tile texel (instead of 4 per pixel and field); targets outside the tile go to the
// field directly. Max is order free: the same field values. The tile is flushed before the secondary vectors start, so
// within the group the primaries still come first (as with AMD's code).
#ifndef XC2FSR_GMV_TILE
#define XC2FSR_GMV_TILE 12
#endif
#define XC2FSR_GMV_TILE_STEPS ((XC2FSR_GMV_TILE * XC2FSR_GMV_TILE + 63) / 64)
FFX_GROUPSHARED FfxUInt32 sXc2fsrTileX[XC2FSR_GMV_TILE * XC2FSR_GMV_TILE];
FFX_GROUPSHARED FfxUInt32 sXc2fsrTileY[XC2FSR_GMV_TILE * XC2FSR_GMV_TILE];
void XC2FSR_ClearPrimaryTile()
{
    FFX_UNROLL   // fixed steps with a bound test (a per-thread trip count makes NVN reserve CRS stack memory)
    for (FfxUInt32 k = 0u; k < XC2FSR_GMV_TILE_STEPS; k++) {
        const FfxUInt32 i = gl_LocalInvocationIndex + k * 64u;
        if (i < XC2FSR_GMV_TILE * XC2FSR_GMV_TILE) { sXc2fsrTileX[i] = 0u; sXc2fsrTileY[i] = 0u; }
    }
    XC2FSR_GMV_BARRIER;
}
void XC2FSR_PrimaryUpdate(FfxInt32x2 iTileOrigin, FfxInt32x2 iSamplePos, FfxUInt32x2 packedVector)
{
    const FfxInt32x2 t = iSamplePos - iTileOrigin;
    if (all(greaterThanEqual(t, FfxInt32x2(0, 0))) && all(lessThan(t, FfxInt32x2(XC2FSR_GMV_TILE, XC2FSR_GMV_TILE)))) {
        atomicMax(sXc2fsrTileX[t.y * XC2FSR_GMV_TILE + t.x], packedVector.x);
        atomicMax(sXc2fsrTileY[t.y * XC2FSR_GMV_TILE + t.x], packedVector.y);
    } else {
        UpdateGameMotionVectorField(iSamplePos, packedVector);
    }
}
void XC2FSR_FlushPrimaryTile(FfxInt32x2 iTileOrigin)   // after a barrier
{
    FFX_UNROLL
    for (FfxUInt32 k = 0u; k < XC2FSR_GMV_TILE_STEPS; k++) {
        const FfxUInt32 i = gl_LocalInvocationIndex + k * 64u;
        const FfxUInt32x2 v = i < XC2FSR_GMV_TILE * XC2FSR_GMV_TILE ? FfxUInt32x2(sXc2fsrTileX[i], sXc2fsrTileY[i]) : FfxUInt32x2(0u, 0u);
        if ((v.x | v.y) != 0u)
            UpdateGameMotionVectorField(iTileOrigin + FfxInt32x2(FfxInt32(i % XC2FSR_GMV_TILE), FfxInt32(i / XC2FSR_GMV_TILE)), v);
    }
}
#endif

#ifndef XC2FSR_GMV_GATHER
#define XC2FSR_GMV_GATHER 1
#endif
#if XC2FSR_GMV_GATHER
// xc2fsr: the primary vectors without most of the atomics (the image atomics are this pass's main cost: 8 per pixel). When
// a pixel's bilinear base is its own position + the same offset b0 as the group's first pixel (no motion, or the same
// sub-pixel shift: most groups), its 4 targets are texels of one 9x9 block (group + b0): each block texel takes the max of
// the up to 4 group pixels that target it from shared memory, and one atomic max per texel and field writes it. Other
// pixels write their 4 targets with atomics as AMD's code. Max is order free: the same field values.
FFX_GROUPSHARED FfxUInt32 sXc2fsrPackX[64];
FFX_GROUPSHARED FfxUInt32 sXc2fsrPackY[64];
FFX_GROUPSHARED FfxInt32 sXc2fsrBase0X;
FFX_GROUPSHARED FfxInt32 sXc2fsrBase0Y;
#endif

void computeGameFieldMvs(FfxInt32x2 iPxPos)
{
#if XC2FSR_GMV_LDS_PRIMARY
    const FfxInt32x2 iTileOrigin = (iPxPos & ~7) - FfxInt32x2((XC2FSR_GMV_TILE - 8) / 2, (XC2FSR_GMV_TILE - 8) / 2);   // around the 8x8 group
    XC2FSR_ClearPrimaryTile();
#endif
    const FfxFloat32x2 fUvInScreenSpace            = (FfxFloat32x2(iPxPos) + 0.5f) / RenderSize();

    const FfxFloat32x2 fDistortionFieldUv          = SampleDistortionField(fUvInScreenSpace);
    FfxInt32x2 iDistortionPixelOffset              = FfxInt32x2(fDistortionFieldUv.xy * RenderSize());

    const FfxFloat32x2 fUvInInterpolationRectStart = FfxFloat32x2(InterpolationRectBase()) / DisplaySize();
    const FfxFloat32x2 fUvLetterBoxScale           = FfxFloat32x2(InterpolationRectSize()) / DisplaySize();
    const FfxFloat32x2 fUvInInterpolationRect      = fUvInInterpolationRectStart + fUvInScreenSpace * fUvLetterBoxScale;

    const FfxFloat32 fDepthSample = LoadDilatedDepth(iPxPos + iDistortionPixelOffset);
    const FfxFloat32x2 fGameMotionVector = LoadDilatedMotionVector(iPxPos + iDistortionPixelOffset);
    const FfxFloat32x2 fMotionVectorHalf = fGameMotionVector * 0.5f;   // stored in the field (AMD's half vector)
    // xc2fsr: the pixel's position in the generated frame at time t: + mv (1 - t) (AMD: + mv / 2)
    const FfxFloat32x2 fMotionVectorToGenerated = fGameMotionVector * FromCurrentScale();
    const FfxFloat32x2 fInterpolatedLocationUv = fUvInScreenSpace + fMotionVectorToGenerated;

    const FfxFloat32 fViewSpaceDepth = ConvertFromDeviceDepthToViewSpace(fDepthSample);
    const FfxUInt32 uHighPriorityFactorPrimary = getPriorityFactorFromViewSpaceDepth(fViewSpaceDepth);

    // pixel position in current frame + Game Motion Vector -> pixel position in previous frame
#if XC2FSR_FG_KO == 4
    FfxFloat32x3 prevBackbufferCol = FfxFloat32x3(0.5f, 0.5f, 0.5f), curBackbufferCol = FfxFloat32x3(0.5f, 0.5f, 0.5f);
    if (RenderSize().x < 0) {   // never true: keeps the bindings
        prevBackbufferCol = SamplePreviousBackbuffer(fUvInInterpolationRect).xyz;
        curBackbufferCol = SampleCurrentBackbuffer(fUvInInterpolationRect).xyz;
    }
#else
    FfxFloat32x3 prevBackbufferCol = SamplePreviousBackbuffer(fUvInInterpolationRect+ fGameMotionVector * fUvLetterBoxScale).xyz; //returns color of current frame's pixel in previous frame buffer
    FfxFloat32x3 curBackbufferCol  = SampleCurrentBackbuffer(fUvInInterpolationRect).xyz; // returns color of current frame's pixel in current frame buffer
#endif
    FfxFloat32   prevLuma          = 0.001f + RawRGBToLuminance(prevBackbufferCol);
    FfxFloat32   currLuma          = 0.001f + RawRGBToLuminance(curBackbufferCol);

    FfxUInt32 uLowPriorityFactor = FfxUInt32(ffxRound(ffxPow(MinDividedByMax(prevLuma, currLuma), 1.0f / 1.0f) * PRIORITY_LOW_MAX))
    * FfxUInt32(IsUvInside(fUvInInterpolationRect + fGameMotionVector * fUvLetterBoxScale));

    // Update primary motion vectors
    {
        const FfxUInt32x2 packedVectorPrimary = PackVectorFieldEntries(true, uHighPriorityFactorPrimary, uLowPriorityFactor, fMotionVectorHalf);

        BilinearSamplingData bilinearInfo = GetBilinearSamplingData(fInterpolatedLocationUv, RenderSize());
#if XC2FSR_GMV_GATHER
        const FfxUInt32 uLocal = gl_LocalInvocationIndex;
        const FfxInt32x2 iRel = bilinearInfo.iBasePos - iPxPos;
        if (uLocal == 0u) { sXc2fsrBase0X = iRel.x; sXc2fsrBase0Y = iRel.y; }
        XC2FSR_GMV_BARRIER;
        const FfxInt32x2 iRel0 = FfxInt32x2(sXc2fsrBase0X, sXc2fsrBase0Y);
        const FfxBoolean bGather = all(equal(iRel, iRel0));
        sXc2fsrPackX[uLocal] = bGather ? packedVectorPrimary.x : 0u;
        sXc2fsrPackY[uLocal] = bGather ? packedVectorPrimary.y : 0u;
        XC2FSR_GMV_BARRIER;
        {
            const FfxInt32x2 iGroup = iPxPos & ~7;   // 8x8 groups
            FFX_UNROLL
            for (FfxUInt32 k = 0u; k < 2u; k++) {
                const FfxUInt32 t = uLocal + k * 64u;
                const FfxInt32x2 T = FfxInt32x2(FfxInt32(t % 9u), FfxInt32(t / 9u));
                FfxUInt32x2 m = FfxUInt32x2(0u, 0u);
                FFX_UNROLL
                for (FfxInt32 o = 0; o < 4; o++) {
                    const FfxInt32x2 L = T - FfxInt32x2(o & 1, o >> 1);
                    if (t < 81u && all(greaterThanEqual(L, FfxInt32x2(0, 0))) && all(lessThan(L, FfxInt32x2(8, 8)))) {
                        const FfxUInt32 i = FfxUInt32(L.y * 8 + L.x);
                        m = max(m, FfxUInt32x2(sXc2fsrPackX[i], sXc2fsrPackY[i]));
                    }
                }
                const FfxInt32x2 iTexel = iGroup + iRel0 + T;
                if ((m.x | m.y) != 0u && IsOnScreen(iTexel, RenderSize()) && XC2FSR_FG_KO != 6)
                    UpdateGameMotionVectorField(iTexel, m);
            }
        }
        if (!bGather)
#endif
        FFX_UNROLL   // xc2fsr: fixed trip count; unrolled, the arrays it indexes (BilinearSamplingData...) stay in registers instead of NVN local memory
        for (FfxInt32 iSampleIndex = 0; iSampleIndex < 4; iSampleIndex++)
        {
            const FfxInt32x2 iOffset = bilinearInfo.iOffsets[iSampleIndex];
            const FfxInt32x2 iSamplePos = bilinearInfo.iBasePos + iOffset;

            if (IsOnScreen(iSamplePos, RenderSize()) XC2FSR_KO_GMV_PRIMARY)
            {
#if XC2FSR_GMV_LDS_PRIMARY
                XC2FSR_PrimaryUpdate(iTileOrigin, iSamplePos, packedVectorPrimary);
#else
                UpdateGameMotionVectorField(iSamplePos, packedVectorPrimary);
#endif
            }
        }
    }

    // Update secondary vectors
    // Main purpose of secondary vectors is to improve quality of inpainted vectors
    // xc2fsr: the loop runs the same number of times for the whole workgroup: a loop whose exit differs between threads
    // makes NVN reserve CRS stack memory (scratch), a loop count read from shared memory doesn't. Each thread's count has an
    // upper bound (its distance / step, + 0.1 % and 2 for the float steps), the group takes the largest; inside, every
    // thread does exactly its own steps: the same fMvScale sequence and loop test as AMD's loop, so the same writes.
    const FfxBoolean bWriteSecondaryVectors = length(fMotionVectorHalf * RenderSize()) > FFX_FRAMEINTERPOLATION_EPSILON;
    {
        FfxBoolean bWriteSecondary = bWriteSecondaryVectors;
        FfxUInt32 uNumPrimaryHits = 0;
        const FfxFloat32 fSecondaryStepScale = length(1.0f / RenderSize());
        const FfxFloat32x2 fStepMv = normalize(fGameMotionVector);
        // xc2fsr: secondary vectors from the generated position back to the current one: distance |mv| (1 - t) (AMD |mv| / 2)
        const FfxFloat32 fBreakDist = ffxMin(length(fMotionVectorToGenerated), length(FfxFloat32x2(0.5f, 0.5f)));

        const FfxUInt32 uMaxSteps = bWriteSecondaryVectors ? FfxUInt32(fBreakDist / fSecondaryStepScale * 1.001f) + 2u : 0u;
        if (gl_LocalInvocationIndex == 0u)
            sXc2fsrSecondarySteps = 0u;
        XC2FSR_GMV_BARRIER;
        atomicMax(sXc2fsrSecondarySteps, uMaxSteps);
#if XC2FSR_GMV_LDS_PRIMARY
        XC2FSR_FlushPrimaryTile(iTileOrigin);
#endif
        XC2FSR_GMV_BARRIER;
        const FfxUInt32 uGroupSteps = XC2FSR_FG_KO == 2 ? 0u : sXc2fsrSecondarySteps;

        FfxFloat32 fMvScale = fSecondaryStepScale;
        for (FfxUInt32 uStep = 0u; uStep < uGroupSteps; uStep++)
        {
            bWriteSecondary = bWriteSecondary && (fMvScale <= fBreakDist);
            if (bWriteSecondary)
            {
                const FfxFloat32x2 fSecondaryLocationUv = fInterpolatedLocationUv - fStepMv * fMvScale;
                BilinearSamplingData bilinearInfo = GetBilinearSamplingData(fSecondaryLocationUv, RenderSize());

                // Reverse depth prio for secondary vectors
                FfxUInt32 uHighPriorityFactorSecondary = ffxMax(1, PRIORITY_HIGH_MAX - uHighPriorityFactorPrimary);

                const FfxFloat32x2 fToCenter = normalize(FfxFloat32x2(0.5f, 0.5f) - fSecondaryLocationUv);
                uLowPriorityFactor = FfxUInt32(ffxMax(0.0f, dot(fToCenter, fStepMv)) * PRIORITY_LOW_MAX);
                const FfxUInt32x2 packedVectorSecondary = PackVectorFieldEntries(false, uHighPriorityFactorSecondary, uLowPriorityFactor, fMotionVectorHalf);

                // Only write secondary mvs to single bilinear location
                const FfxInt32x2 iOffset = bilinearInfo.iOffsets[0];
                const FfxInt32x2 iSamplePos = bilinearInfo.iBasePos + iOffset;

                bWriteSecondary = bWriteSecondary && IsOnScreen(iSamplePos, RenderSize());

                if (bWriteSecondary)
                {
                    const FfxUInt32 uExistingVectorFieldEntry = UpdateGameMotionVectorFieldEx(iSamplePos, packedVectorSecondary);

                    uNumPrimaryHits += FfxUInt32(PackedVectorFieldEntryIsPrimary(uExistingVectorFieldEntry));
                    bWriteSecondary = bWriteSecondary && (uNumPrimaryHits <= 3);
                }
            }
            fMvScale += fSecondaryStepScale;
        }
    }
}

#endif // FFX_FRAMEINTERPOLATION_GAME_MOTION_VECTOR_FIELD_H
