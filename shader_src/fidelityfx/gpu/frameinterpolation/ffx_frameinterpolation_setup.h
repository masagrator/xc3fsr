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

#ifndef FFX_FRAMEINTERPOLATION_SETUP_H
#define FFX_FRAMEINTERPOLATION_SETUP_H

void setupFrameinterpolationResources(FfxInt32x2 iPxPos)
{
    // Update reset counters
    // xc2fsr: the SPD counter is reset by pixel (0, 0) only (AMD: every pixel stores the same 0 to one address, a few hundred
    // thousand serialised stores per frame); the same value results
    if (all(FFX_EQUAL(iPxPos, FfxInt32x2(0, 0))))
    {
        StoreCounter(COUNTER_SPD, 0);
        if(Reset() || HasSceneChanged()) {
            StoreCounter(COUNTER_FRAME_INDEX_SINCE_LAST_RESET, 0);
        } else {
            FfxUInt32 counter = RWLoadCounter(COUNTER_FRAME_INDEX_SINCE_LAST_RESET);
            StoreCounter(COUNTER_FRAME_INDEX_SINCE_LAST_RESET, counter + 1);
        }
    }

    // Reset resources
    StoreGameMotionVectorFieldX(iPxPos, 0);
    StoreGameMotionVectorFieldY(iPxPos, 0);

    StoreOpticalflowMotionVectorFieldX(iPxPos, 0);
    StoreOpticalflowMotionVectorFieldY(iPxPos, 0);

#ifndef XC2FSR_SETUP_KEEP_MASK_CLEAR
#define XC2FSR_SETUP_KEEP_MASK_CLEAR 0
#endif
#if XC2FSR_SETUP_KEEP_MASK_CLEAR
    StoreDisocclusionMask(iPxPos, FfxFloat32x2(0.0, 0.0));
#endif
    // xc2fsr: the disocclusion mask isn't cleared: the disocclusion pass (the same dispatch grid) writes every one of these
    // pixels before anything reads them; on a reset frame it doesn't run, but then the frame index is 0 and the
    // interpolation pass copies the back buffer without reading the mask (only the debug view would show the old mask)
}

#endif // FFX_FRAMEINTERPOLATION_SETUP_H
