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

#ifndef FFX_FSR3UPSCALER_OPTION_REPROJECT_USE_LANCZOS_TYPE
#define FFX_FSR3UPSCALER_OPTION_REPROJECT_USE_LANCZOS_TYPE 0 // Reference
#endif

FfxFloat32x4 WrapHistory(FfxInt32x2 iPxSample)
{
    return LoadHistory(iPxSample);
}

DeclareCustomFetchBicubicSamples(FetchHistorySamples, WrapHistory)
DeclareCustomTextureSample(HistorySample, FFX_FSR3UPSCALER_GET_LANCZOS_SAMPLER1D(FFX_FSR3UPSCALER_OPTION_REPROJECT_USE_LANCZOS_TYPE), FetchHistorySamples)

#if FFX_HALF
FFX_MIN16_F4 WrapHistory16(FfxInt32x2 iPxSample)
{
    return FFX_MIN16_F4(LoadHistory(iPxSample));
}

DeclareCustomFetchBicubicSamplesMin16(FetchHistorySamples16, WrapHistory16)
DeclareCustomTextureSampleMin16(HistorySample16, FFX_FSR3UPSCALER_GET_LANCZOS_SAMPLER1D(FFX_FSR3UPSCALER_OPTION_REPROJECT_USE_LANCZOS_TYPE), FetchHistorySamples16)
#endif

#ifndef XC2FSR_HISTORY_CATMULL_ROM
#define XC2FSR_HISTORY_CATMULL_ROM 1
#endif

#if XC2FSR_HISTORY_CATMULL_ROM
// xc2fsr: history reprojection with a 5-tap Catmull-Rom (bilinear fetches, corner taps dropped) instead of the 16-tap
// Lanczos: about a fifth of accumulate's ALU went into the Lanczos. iTextureSize: the size the history was written at,
// the taps stay inside it (the texture itself is MaxUpscaleSize).
FfxFloat32x4 HistorySampleCatmullRom(FfxFloat32x2 fUv, FfxInt32x2 iTextureSize)
{
#if XC2FSR_UNIFORM_CONST
    const FfxFloat32x2 fSize     = cbNvnDims.fU4.zw;   // PreviousFrameUpscaleSize (the only caller's iTextureSize)
    const FfxFloat32x2 fInvRes   = cbNvnDims.fU5.xy;
#else
    const FfxFloat32x2 fSize     = FfxFloat32x2(iTextureSize);
    const FfxFloat32x2 fInvRes   = 1.0f / FfxFloat32x2(MaxUpscaleSize());
#endif
    const FfxFloat32x2 fPos      = fUv * fSize;
    const FfxFloat32x2 fPos1     = floor(fPos - 0.5f) + 0.5f;
    const FfxFloat32x2 f         = fPos - fPos1;

    const FfxFloat32x2 w0  = f * (-0.5f + f * (1.0f - 0.5f * f));
    const FfxFloat32x2 w1  = 1.0f + f * f * (-2.5f + 1.5f * f);
    const FfxFloat32x2 w2  = f * (0.5f + f * (2.0f - 1.5f * f));
    const FfxFloat32x2 w3  = f * f * (-0.5f + 0.5f * f);
    const FfxFloat32x2 w12 = w1 + w2;

    const FfxFloat32x2 fLo = FfxFloat32x2(0.5f, 0.5f), fHi = fSize - 0.5f;
    const FfxFloat32x2 p0  = clamp(fPos1 - 1.0f, fLo, fHi) * fInvRes;
    const FfxFloat32x2 p12 = clamp(fPos1 + w2 / w12, fLo, fHi) * fInvRes;
    const FfxFloat32x2 p3  = clamp(fPos1 + 2.0f, fLo, fHi) * fInvRes;

    const FfxFloat32 wT = w12.x * w0.y, wL = w0.x * w12.y, wC = w12.x * w12.y, wR = w3.x * w12.y, wB = w12.x * w3.y;
    FfxFloat32x4 c = SampleHistory(FfxFloat32x2(p12.x, p0.y)) * wT
                   + SampleHistory(FfxFloat32x2(p0.x, p12.y)) * wL
                   + SampleHistory(p12) * wC
                   + SampleHistory(FfxFloat32x2(p3.x, p12.y)) * wR
                   + SampleHistory(FfxFloat32x2(p12.x, p3.y)) * wB;
    c *= 1.0f / (wT + wL + wC + wR + wB);
    return ffxMax(c, FfxFloat32x4(0.0f, 0.0f, 0.0f, 0.0f));   // negative lobes
}
#endif

FfxFloat32x2 GetMotionVector(FfxInt32x2 iPxHrPos, FfxFloat32x2 fHrUv)
{
#if FFX_FSR3UPSCALER_OPTION_LOW_RESOLUTION_MOTION_VECTORS
#if XC2FSR_UNIFORM_CONST
    const FfxFloat32x2 fDilatedMotionVector = LoadDilatedMotionVector(FfxInt32x2(fHrUv * cbNvnDims.fU1.xy));
#else
    const FfxFloat32x2 fDilatedMotionVector = LoadDilatedMotionVector(FfxInt32x2(fHrUv * RenderSize()));   // xc2fsr: no int16 (FFX_HALF builds)
#endif
#else
    const FfxFloat32x2 fDilatedMotionVector = LoadInputMotionVector(iPxHrPos);
#endif

    return fDilatedMotionVector;
}

void ComputeReprojectedUVs(FFX_PARAMETER_INOUT AccumulationPassCommonParams params)
{
    params.fReprojectedHrUv = params.fHrUv + params.fMotionVector;

    params.bIsExistingSample = IsUvInside(params.fReprojectedHrUv);
}

void ReprojectHistoryColor(const AccumulationPassCommonParams params, FFX_PARAMETER_INOUT AccumulationPassData data)

{
#if FFX_HALF && FFX_FSR3UPSCALER_OPTION_REPROJECT_SAMPLERS_USE_DATA_HALF
    const FfxFloat32x4 fReprojectedHistory = FfxFloat32x4(HistorySample16(params.fReprojectedHrUv, PreviousFrameUpscaleSize()));
#else
#if XC2FSR_HISTORY_BILINEAR
    // xc2fsr option: one bilinear history fetch (softer history, 4 fetches less per pixel)
#if XC2FSR_UNIFORM_CONST && XC2FSR_HISTORY_CLAMP_CONST
    // xc2fsr: sizes as per-frame constants (PreviousFrameUpscaleSize, 1 / MaxUpscaleSize) like the other clamps
    const FfxFloat32x4 fReprojectedHistory = SampleHistory(ClampUvF(params.fReprojectedHrUv, cbNvnDims.fU4.zw, cbNvnDims.fU5.xy));
#else
    const FfxFloat32x4 fReprojectedHistory = SampleHistory(ClampUv(params.fReprojectedHrUv, PreviousFrameUpscaleSize(), MaxUpscaleSize()));
#endif
#elif XC2FSR_HISTORY_CATMULL_ROM
    const FfxFloat32x4 fReprojectedHistory = HistorySampleCatmullRom(params.fReprojectedHrUv, PreviousFrameUpscaleSize());
#else
    const FfxFloat32x4 fReprojectedHistory = HistorySample(params.fReprojectedHrUv, PreviousFrameUpscaleSize());
#endif
#endif

    data.fHistoryColor = fReprojectedHistory.rgb;
    data.fHistoryColor *= DeltaPreExposure();
    data.fHistoryColor *= Exposure();

    data.fHistoryColor = RGBToYCoCg(data.fHistoryColor);

    data.fLock = fReprojectedHistory.w;
}
