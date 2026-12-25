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

#ifndef FFX_FRAMEINTERPOLATION_RECONSTRUCT_PREVIOUS_DEPTH_H
#define FFX_FRAMEINTERPOLATION_RECONSTRUCT_PREVIOUS_DEPTH_H

#ifndef XC2FSR_LDS_BARRIER
#if XC2FSR_FG_LDS_BARRIER
// xc2fsr: these barriers only order shared memory: barrier() (BAR.SYNC; compute barrier() orders shared memory) instead of
// groupMemoryBarrier() + barrier() (MEMBAR.GL: every warp also waits for its own outstanding image writes / atomics)
#define XC2FSR_LDS_BARRIER barrier()
#else
#define XC2FSR_LDS_BARRIER FFX_GROUP_MEMORY_BARRIER
#endif
#endif

void ReconstructPrevDepth(FfxInt32x2 iPxPos, FfxUInt32 depthTarget, FfxFloat32 fDepth, FfxFloat32x2 fMotionVector, FfxInt32x2 iPxDepthSize)
{
    const FfxFloat32x2 fUv = (iPxPos + FfxFloat32(0.5)) / iPxDepthSize;

    // Project current depth into previous frame locations.
    // Push to all pixels having some contribution if reprojection is using bilinear logic.
    BilinearSamplingData bilinearInfo = GetBilinearSamplingData(fUv + fMotionVector, RenderSize());
    FFX_UNROLL   // xc2fsr: fixed trip count; unrolled, the arrays it indexes (BilinearSamplingData...) stay in registers instead of NVN local memory
    for (FfxInt32 iSampleIndex = 0; iSampleIndex < 4; iSampleIndex++)
    {
        const FfxInt32x2 iOffset = bilinearInfo.iOffsets[iSampleIndex];
        const FfxInt32x2 iSamplePos = bilinearInfo.iBasePos + iOffset;
        const FfxFloat32 fSampleWeight = bilinearInfo.fWeights[iSampleIndex];

        if (fSampleWeight > fReconstructedDepthBilinearWeightThreshold)
        {
            if (IsOnScreen(iSamplePos, RenderSize()))
            {
                if (depthTarget != 0) {
                    UpdateReconstructedDepthInterpolatedFrame(iSamplePos, fDepth);
                }
            }
        }
    }
}

// xc2fsr: LDS-collected atomics (p190): exact but SLOWER on the console (title 904x512 docked: 0.515 -> 0.840 ms; glslc
// wraps every shared atomic in its warp-uniform-address test, and the scatter targets differ per lane) -> off (p197)
#ifndef XC2FSR_RPD_LDS
#define XC2FSR_RPD_LDS 0
#endif

#if XC2FSR_RPD_LDS
// xc2fsr: the workgroup's 4 x 64 depth scatters combined in LDS first. Neighbouring pixels move alike, so their bilinear
// targets mostly fall into one 16 x 16 tile at the group's smallest target corner: atomicMin there, then one global atomicMin
// per touched texel. Targets outside the tile go to the image directly. The image ends with the minimum of the same values
// (min is order independent): the same result as AMD's 4 global atomics per pixel.
#if FFX_FRAMEINTERPOLATION_OPTION_INVERTED_DEPTH
#error "xc2fsr: XC2FSR_RPD_LDS is written for atomicMin (depth not inverted)"
#endif
#define RPD_TILE 16
FFX_GROUPSHARED FfxUInt32 sRpdTile[RPD_TILE * RPD_TILE];
FFX_GROUPSHARED FfxInt32 sRpdMinX;
FFX_GROUPSHARED FfxInt32 sRpdMinY;
#endif

void reconstructPreviousDepth(FfxInt32x2 iPxPos)
{
    const FfxFloat32x2 fUv = (iPxPos + FfxFloat32(0.5f)) / RenderSize();
    const FfxFloat32x2 fDistortionFieldUv = SampleDistortionField(fUv);
    FfxInt32x2 iDistortionPixelOffset = FfxInt32x2(fDistortionFieldUv.xy * RenderSize());

    FfxFloat32x2 fMotionVector = LoadDilatedMotionVector(iPxPos + iDistortionPixelOffset);
    FfxFloat32   fDilatedDepth = LoadDilatedDepth(iPxPos + iDistortionPixelOffset);

#if XC2FSR_RPD_LDS
    // ReconstructPrevDepth(iPxPos, 1, fDilatedDepth, fMotionVector * 0.5f, RenderSize()) with the writes collected
    const FfxFloat32x2 fMotionVectorHalf = fMotionVector * FromCurrentScale();   // xc2fsr: to the generated frame at t (AMD: * 0.5)
    const FfxFloat32x2 fUvPx = (iPxPos + FfxFloat32(0.5)) / RenderSize();
    BilinearSamplingData bilinearInfo = GetBilinearSamplingData(fUvPx + fMotionVectorHalf, RenderSize());
    const FfxUInt32 uDepth = ffxAsUInt32(fDilatedDepth);
    const FfxUInt32 li = gl_LocalInvocationIndex;   // 8 x 8 group: 64 threads, 4 tile entries each

    if (li == 0u)
    {
        sRpdMinX = 0x7fffffff;
        sRpdMinY = 0x7fffffff;
    }
    FFX_UNROLL
    for (FfxUInt32 i = 0u; i < 4u; i++)
        sRpdTile[li + 64u * i] = 0xffffffffu;   // nothing (an atomicMin with it never changes a value)
    XC2FSR_LDS_BARRIER;
    atomicMin(sRpdMinX, bilinearInfo.iBasePos.x);
    atomicMin(sRpdMinY, bilinearInfo.iBasePos.y);
    XC2FSR_LDS_BARRIER;
    const FfxInt32x2 iTileOrigin = FfxInt32x2(sRpdMinX, sRpdMinY);

    FFX_UNROLL
    for (FfxInt32 iSampleIndex = 0; iSampleIndex < 4; iSampleIndex++)
    {
        const FfxInt32x2 iSamplePos = bilinearInfo.iBasePos + bilinearInfo.iOffsets[iSampleIndex];
        const FfxFloat32 fSampleWeight = bilinearInfo.fWeights[iSampleIndex];
        if (fSampleWeight > fReconstructedDepthBilinearWeightThreshold && IsOnScreen(iSamplePos, RenderSize()))
        {
            const FfxInt32x2 t = iSamplePos - iTileOrigin;   // never negative: the origin is the smallest base position
            if (t.x < RPD_TILE && t.y < RPD_TILE)
                atomicMin(sRpdTile[t.y * RPD_TILE + t.x], uDepth);
            else
                UpdateReconstructedDepthInterpolatedFrame(iSamplePos, fDilatedDepth);
        }
    }
    XC2FSR_LDS_BARRIER;

    FFX_UNROLL
    for (FfxUInt32 i = 0u; i < 4u; i++)
    {
        const FfxUInt32 idx = li + 64u * i;
        const FfxUInt32 v = sRpdTile[idx];
#ifndef XC2FSR_RPD_SABOTAGE
#define XC2FSR_RPD_SABOTAGE 0   // test only: 1 = the tile is never written out (fgtest must see the difference)
#endif
        if (v != 0xffffffffu && XC2FSR_RPD_SABOTAGE == 0)   // only on-screen targets were added
            UpdateReconstructedDepthInterpolatedFrame(iTileOrigin + FfxInt32x2(FfxInt32(idx % RPD_TILE), FfxInt32(idx / RPD_TILE)), ffxAsFloat(v));
    }
#else
    ReconstructPrevDepth(iPxPos, 1, fDilatedDepth, fMotionVector * FromCurrentScale(), RenderSize());
#endif
}

#endif // FFX_FRAMEINTERPOLATION_RECONSTRUCT_PREVIOUS_DEPTH_H
