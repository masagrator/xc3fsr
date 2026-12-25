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

#ifndef FFX_OPTICALFLOW_SCALE_OPTICAL_FLOW_ADVANCED_V5_H
#define FFX_OPTICALFLOW_SCALE_OPTICAL_FLOW_ADVANCED_V5_H

#define WG_WIDTH FFX_OPTICALFLOW_THREAD_GROUP_WIDTH
#define WG_HEIGHT FFX_OPTICALFLOW_THREAD_GROUP_HEIGHT
#define WG_DEPTH FFX_OPTICALFLOW_THREAD_GROUP_DEPTH
#if WG_DEPTH != 4
#error "xc2fsr: ScaleOpticalFlowAdvanced's first row loop is written for WG_DEPTH 4 (one row per thread)"
#endif
FFX_GROUPSHARED FfxInt32x2 nearestVectors[4][WG_HEIGHT][WG_WIDTH];
FFX_GROUPSHARED FfxUInt32 localRegion[4][WG_HEIGHT][WG_WIDTH];
FFX_GROUPSHARED FfxUInt32 sads[4][WG_HEIGHT][WG_WIDTH];

void ScaleOpticalFlowAdvanced(FfxInt32x3 iGlobalId, FfxInt32x3 iLocalId)
{
    if (IsSceneChanged())
    {
        StoreOpticalFlowNextLevel(iGlobalId.xy, FfxInt32x2(0, 0));

        return;
    }

    // xc2fsr: thread ids are never negative: % 2 and / 2 as & 1 and >> 1 (the same values; glslc's signed division by a
    // constant is a float sequence)
    int xOffset = (iLocalId.z & 1) - 1 + (iGlobalId.x & 1);
    int yOffset = (iLocalId.z >> 1) - 1 + (iGlobalId.y & 1);

    FfxInt32x2 srcOFPos = FfxInt32x2(
        (iGlobalId.x >> 1) + xOffset,
        (iGlobalId.y >> 1) + yOffset
    );

    FfxInt32x2 nearestVector = LoadOpticalFlow(srcOFPos);
    nearestVectors[iLocalId.z][iLocalId.y][iLocalId.x] = nearestVector * 2;

    // xc2fsr: loops without a thread-dependent trip count (they made NVN reserve CRS stack memory). WG_DEPTH is 4, so the
    // row loop starting at iLocalId.z (0..3) ran exactly once: that iteration; the other two unrolled, the best SAD a select.
    const int maxY = 4;
    {
        const int n = iLocalId.z;
        {
            FfxInt32x2 lumaPos = FfxInt32x2((iGlobalId.x) * 4, iGlobalId.y * maxY + n);
            FfxUInt32 firstPixel = LoadFirstImagePackedLuma(lumaPos);
            localRegion[n][iLocalId.y][iLocalId.x] = firstPixel;
        }
    }
    FFX_GROUP_MEMORY_BARRIER;

    uint sad = 0;
    FFX_UNROLL
    for (int n = 0; n < maxY; n++)
    {
        {
            FfxInt32x2 lumaPos = FfxInt32x2((iGlobalId.x) * 4, (iGlobalId.y * maxY + n)) + nearestVector;
            FfxUInt32 secondPixel = LoadSecondImagePackedLuma(lumaPos);
            sad += Sad(localRegion[n][iLocalId.y][iLocalId.x], secondPixel);
        }
    }
    sads[iLocalId.z][iLocalId.y][iLocalId.x] = sad;

    FFX_GROUP_MEMORY_BARRIER;

    {
        if (iLocalId.z == 0)
        {
            uint bestSad = 0xffffffff;
            uint bestId = 0;

            FFX_UNROLL
            for (int n = 0; n < 4; n++)
            {
                const uint s = sads[n][iLocalId.y][iLocalId.x];
                const bool bBetter = s < bestSad;
                bestSad = bBetter ? s : bestSad;
                bestId = bBetter ? uint(n) : bestId;
            }

            FfxInt32x2 outputVector = nearestVectors[bestId][iLocalId.y][iLocalId.x];

            StoreOpticalFlowNextLevel(iGlobalId.xy, outputVector);
        }
    }
}

#endif // FFX_OPTICALFLOW_SCALE_OPTICAL_FLOW_ADVANCED_V5_H
