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

#ifndef FFX_FRAMEINTERPOLATION_COMPUTE_INPAINTING_PYRAMID_H
#define FFX_FRAMEINTERPOLATION_COMPUTE_INPAINTING_PYRAMID_H

//--------------------------------------------------------------------------------------
// Buffer definitions - global atomic counter
//--------------------------------------------------------------------------------------

FFX_GROUPSHARED FfxUInt32 spdCounter;
FFX_GROUPSHARED FfxFloat32 spdIntermediateR[16][16];
FFX_GROUPSHARED FfxFloat32 spdIntermediateG[16][16];
FFX_GROUPSHARED FfxFloat32 spdIntermediateB[16][16];
FFX_GROUPSHARED FfxFloat32 spdIntermediateA[16][16];

FfxFloat32x4 SpdLoadSourceImage(FfxInt32x2 tex, FfxUInt32 slice)
{
    FfxFloat32x4 fColor = LoadFrameInterpolationOutput(tex) * FfxFloat32(DisplaySize().x > 0);

    // reverse sample weights
    fColor.w = ffxSaturate(1.0f - fColor.w);


    // xc2fsr: the same test as IsInRect (common.h, without a || chain: short-circuit evaluation keeps predicates in registers)
    if (!IsInRect(tex, InterpolationRectBase(), InterpolationRectSize()))
    {
        fColor.w = 0.0f; // don't take contributions from outside of the interpolation rect
    }

    return fColor;
}

FfxFloat32x4 SpdLoad(FfxInt32x2 tex, FfxUInt32 slice)
{
#if defined(XC2FSR_SPD_PART) && XC2FSR_SPD_PART == 2
    // xc2fsr: part 2 reads mip 5 (written by part 1, the dispatch before) as a texture: no image load of the pyramid
    // (the console's GPU faulted in part 2, the only pass with 64-bit image loads). Outside mip 5: 0, as the image load
    // (its size from the image: glslc can't compile textureSize of a separate texture, 'C9999 Can't convert to expr').
    const FfxFloat32x4 v = LoadInpaintingPyramid(5, FfxUInt32x2(tex));
    return all(lessThan(tex, imageSize(rw_inpainting_pyramid5))) ? v : FfxFloat32x4(0, 0, 0, 0);   // a select: no early return (glslc)
#else
    return RWLoadInpaintingPyramid(tex, 5);
#endif
}

void SpdStore(FfxInt32x2 pix, FfxFloat32x4 outValue, FfxUInt32 index, FfxUInt32 slice)
{
    StoreInpaintingPyramid(pix, outValue, index);
}

void SpdIncreaseAtomicCounter(FfxUInt32 slice)
{
    AtomicIncreaseCounter(COUNTER_SPD, spdCounter);
}

FfxUInt32 SpdGetAtomicCounter()
{
    return spdCounter;
}
void SpdResetAtomicCounter(FfxUInt32 slice)
{
    StoreCounter(COUNTER_SPD, 0);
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

FfxFloat32x4 SpdReduce4(FfxFloat32x4 v0, FfxFloat32x4 v1, FfxFloat32x4 v2, FfxFloat32x4 v3)
{
    FfxFloat32x4 w = FfxFloat32x4(v0.w, v1.w, v2.w, v3.w);

    FfxFloat32 sum = (w[0] + w[1] + w[2] + w[3]);

    // xc2fsr: AMD's early return (sum == 0 -> 0) as a select, same results: inlined into every reduction of the unrolled
    // SPD, the branches kept NVN's compiler busy for 50+ minutes (the branch-free game vector field pyramid: 1 minute)
    const FfxFloat32x4 fReduced = (v0 * w[0] + v1 * w[1] + v2 * w[2] + v3 * w[3]) / (sum == 0.0f ? 1.0f : sum);
    return sum == 0.0f ? FfxFloat32x4(0.0, 0.0, 0.0, 0.0) : fReduced;
}

#define XC2FSR_SPD_SEQUENTIAL_MIPS_0_1 1   // xc2fsr: mips 0 / 1 a quadrant at a time (registers; ffx_spd.h)
#include "spd/ffx_spd.h"

void computeFrameinterpolationInpaintingPyramid(FfxInt32x3 iGroupId, FfxInt32 iLocalIndex)
{
#if defined(XC2FSR_SPD_PART) && XC2FSR_SPD_PART == 1
    // xc2fsr: NVN binds at most 8 storage images per stage, the pyramid has 12. Part 1: mips 0..5 in every workgroup
    // (SPD returns before its last-workgroup stage when mips <= 6: no atomic counter)
    SpdDownsample(
        FfxUInt32x2(iGroupId.xy),
        FfxUInt32(iLocalIndex),
        6u,   // a constant: SPD's mips > 6 path (atomic counter, images 6..11) folds away (display sizes here give >= 9 mips)
        FfxUInt32(NumWorkGroups()),
        FfxUInt32(iGroupId.z),
        FfxUInt32x2(WorkGroupOffset()));
#elif defined(XC2FSR_SPD_PART) && XC2FSR_SPD_PART == 2
    // Part 2 (one workgroup, after part 1): SPD's last-workgroup stage, mips 6..11 from mip 5 (SpdLoad)
    if (NumMips() <= 6u)
        return;
    FfxUInt32x2 sub_xy = ffxRemapForWaveReduction(FfxUInt32(iLocalIndex) % 64u);
    FfxUInt32 x = sub_xy.x + 8u * ((FfxUInt32(iLocalIndex) >> 6u) % 2u);
    FfxUInt32 y = sub_xy.y + 8u * (FfxUInt32(iLocalIndex) >> 7u);
    SpdDownsampleMips_6_7(x, y, FfxUInt32(NumMips()), FfxUInt32(iGroupId.z));
    SpdDownsampleNextFour(x, y, FfxUInt32x2(0, 0), FfxUInt32(iLocalIndex), 8u, FfxUInt32(NumMips()), FfxUInt32(iGroupId.z));
#else
    SpdDownsample(
        FfxUInt32x2(iGroupId.xy),
        FfxUInt32(iLocalIndex),
        FfxUInt32(NumMips()),
        FfxUInt32(NumWorkGroups()),
        FfxUInt32(iGroupId.z),
        FfxUInt32x2(WorkGroupOffset()));
#endif
}

#endif // FFX_FRAMEINTERPOLATION_COMPUTE_INPAINTING_PYRAMID_H
