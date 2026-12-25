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

#define GROUP_SIZE  8
#define FSR_RCAS_DENOISE 1

#include "ffx_core.h"

#if FFX_HALF && defined(__XBOX_SCARLETT) && defined(__XBATG_EXTRA_16_BIT_OPTIMISATION) && (__XBATG_EXTRA_16_BIT_OPTIMISATION == 1)
    #define FSR_RCAS_PREFER_PAIRED_VERSION 1
#else
    #define FSR_RCAS_PREFER_PAIRED_VERSION 0
#endif

void WriteUpscaledOutput(FFX_MIN16_U2 iPxHrPos, FfxFloat32x3 fUpscaledColor)
{
    StoreUpscaledOutput(FFX_MIN16_I2(iPxHrPos), fUpscaledColor);
}

#if FSR_RCAS_PREFER_PAIRED_VERSION
    #define FSR_RCAS_HX2 1
    FfxFloat16x4 FsrRcasLoadHx2(FfxInt16x2 p)
    {
        return FfxFloat16x4(LoadRCAS_Input(p));
    }
    void FsrRcasInputHx2(inout FfxFloat16x2 r, inout FfxFloat16x2 g, inout FfxFloat16x2 b)
    {
        FfxFloat32 e = Exposure();
        r = FfxFloat16x2(r * e);
        g = FfxFloat16x2(g * e);
        b = FfxFloat16x2(b * e);
    }

	#include "fsr1/ffx_fsr1.h"
	
	void CurrFilterPaired(FFX_MIN16_U2 pos)
    {
        FfxFloat16x2 cr;
        FfxFloat16x2 cg;
        FfxFloat16x2 cb;
        FsrRcasHx2(cr, cg, cb, pos, RCASConfig());
		FfxFloat32 InvExposure = 1.0f / Exposure();
		cr = FfxFloat16x2(cr * InvExposure);
        cg = FfxFloat16x2(cg * InvExposure);
        cb = FfxFloat16x2(cb * InvExposure);
		WriteUpscaledOutput(pos, FfxFloat16x3(cr.x, cg.x, cb.x)); //TODO: fix type
        pos.x += 8;
        WriteUpscaledOutput(pos, FfxFloat16x3(cr.y, cg.y, cb.y)); //TODO: fix type
    }	
#else
    #define FSR_RCAS_F 1
#ifndef XC2FSR_RCAS_LDS
#define XC2FSR_RCAS_LDS 0   // xc2fsr: the shared-memory tile was slower on the Switch (0.82 vs 0.60 ms)
#endif
#if XC2FSR_RCAS_LDS
    // xc2fsr: the 16x16 tile's 18x18 input texels in shared memory (324 fetches per group instead of 1280).
    // Same unclamped texel fetches as FsrRcasLoadF, so the edges read exactly what they did.
    FFX_GROUPSHARED FfxFloat32 g_fXc2fsrRcasR[324], g_fXc2fsrRcasG[324], g_fXc2fsrRcasB[324];
    FfxInt32x2 g_iXc2fsrRcasOrigin;
    void XC2FSR_LoadRcasTile(FfxUInt32x2 uGroupId, FfxUInt32 uLocalIndex)
    {
        g_iXc2fsrRcasOrigin = FfxInt32x2(uGroupId) * 16 - FfxInt32x2(1, 1);
        for (FfxUInt32 i = uLocalIndex; i < 324u; i += 64u) {
            const FfxFloat32x4 c = LoadRCAS_Input(g_iXc2fsrRcasOrigin + FfxInt32x2(FfxInt32(i % 18u), FfxInt32(i / 18u)));
            g_fXc2fsrRcasR[i] = c.r; g_fXc2fsrRcasG[i] = c.g; g_fXc2fsrRcasB[i] = c.b;
        }
        barrier();
    }
#endif
    FfxFloat32x4 FsrRcasLoadF(FfxInt32x2 p)
    {
#if XC2FSR_RCAS_LDS
        const FfxInt32x2 t = p - g_iXc2fsrRcasOrigin;
        const FfxInt32 i = t.y * 18 + t.x;
        FfxFloat32x4 fColor = FfxFloat32x4(g_fXc2fsrRcasR[i], g_fXc2fsrRcasG[i], g_fXc2fsrRcasB[i], 0.0f);
#else
        FfxFloat32x4 fColor = LoadRCAS_Input(p);
#endif

        fColor.rgb *= Exposure();
#if XC2FSR_RCAS_PERCEPTUAL
        fColor.rgb = sqrt(ffxMax(fColor.rgb, FfxFloat32x3(0.0f, 0.0f, 0.0f)) / (1.0f + ffxMax(fColor.rgb, FfxFloat32x3(0.0f, 0.0f, 0.0f))));
#endif

        return fColor;
    }
    void FsrRcasInputF(inout FfxFloat32 r, inout FfxFloat32 g, inout FfxFloat32 b) {}

    #include "fsr1/ffx_fsr1.h"

#if XC2FSR_RCAS_ADAPT
#ifndef XC2FSR_RCAS_ADAPT_LO
#define XC2FSR_RCAS_ADAPT_LO 0.0f
#endif
#ifndef XC2FSR_RCAS_ADAPT_ANIS
#define XC2FSR_RCAS_ADAPT_ANIS 2.0f
#endif
#ifndef XC2FSR_RCAS_ADAPT_HI
#define XC2FSR_RCAS_ADAPT_HI 1.0f
#endif
    // 1 = shading change, 2 = 1 - accumulation, 3 = max of both, 4 = 1 - lock (history alpha), 9 = debug view (lock, shading change, accumulation)
    FfxFloat32x3 XC2FSR_RcasAdapt(FFX_MIN16_U2 pos, FfxFloat32x3 fSharp)
    {
        const FfxFloat32x4 fIn = LoadRCAS_Input(FfxInt32x2(pos));
        const FfxFloat32x4 fMasks = SampleDilatedReactiveMasks((FfxFloat32x2(pos) + 0.5f) / FfxFloat32x2(UpscaleSize()));
        const FfxFloat32 fShading = ffxSaturate(fMasks[SHADING_CHANGE]), fAcc = ffxSaturate(fMasks[ACCUMULAION]);
#if XC2FSR_RCAS_ADAPT == 9
        return FfxFloat32x3(fIn.a, fShading, fAcc);
#elif XC2FSR_RCAS_ADAPT >= 5
        const FfxInt32x2 p = FfxInt32x2(pos);
        const FfxFloat32x3 W3 = FfxFloat32x3(0.25f, 0.5f, 0.25f);
        FfxFloat32 Lb = dot(LoadRCAS_Input(p + FfxInt32x2(0, -1)).rgb, W3), Lh = dot(LoadRCAS_Input(p + FfxInt32x2(0, 1)).rgb, W3);
        FfxFloat32 Ld = dot(LoadRCAS_Input(p + FfxInt32x2(-1, 0)).rgb, W3), Lf = dot(LoadRCAS_Input(p + FfxInt32x2(1, 0)).rgb, W3);
        FfxFloat32 Le = dot(fIn.rgb, W3);
        Lb = sqrt(Lb / (1.0f + Lb)); Lh = sqrt(Lh / (1.0f + Lh)); Ld = sqrt(Ld / (1.0f + Ld)); Lf = sqrt(Lf / (1.0f + Lf)); Le = sqrt(Le / (1.0f + Le));
        const FfxFloat32 fRange = ffxMax(ffxMax3(Lb, Lh, Ld), ffxMax(Lf, Le)) - ffxMin(ffxMin3(Lb, Lh, Ld), ffxMin(Lf, Le));
        FfxFloat32 fKeep = 1.0f - ffxSaturate((fRange - XC2FSR_RCAS_ADAPT_LO) / (XC2FSR_RCAS_ADAPT_HI - XC2FSR_RCAS_ADAPT_LO));
#if XC2FSR_RCAS_ADAPT == 6
        const FfxFloat32 fVer = abs(Lb - Le) + abs(Lh - Le), fHor = abs(Ld - Le) + abs(Lf - Le);
        fKeep *= ffxSaturate((fVer - fHor) / (fVer + fHor + 1e-6f) * XC2FSR_RCAS_ADAPT_ANIS);
#endif
        return ffxLerp(fSharp, fIn.rgb, fKeep);
#else
#if XC2FSR_RCAS_ADAPT == 1
        const FfxFloat32 fUnstable = fShading;
#elif XC2FSR_RCAS_ADAPT == 2
        const FfxFloat32 fUnstable = 1.0f - fAcc;
#elif XC2FSR_RCAS_ADAPT == 3
        const FfxFloat32 fUnstable = ffxMax(fShading, 1.0f - fAcc);
#else
        const FfxFloat32 fUnstable = 1.0f - ffxSaturate(fIn.a);
#endif
        const FfxFloat32 fKeep = ffxSaturate((fUnstable - XC2FSR_RCAS_ADAPT_LO) / (XC2FSR_RCAS_ADAPT_HI - XC2FSR_RCAS_ADAPT_LO));
        return ffxLerp(fSharp, fIn.rgb, fKeep);
#endif
    }
#endif

    void CurrFilter(FFX_MIN16_U2 pos)
    {
        FfxFloat32x3 c;
        FsrRcasF(c.r, c.g, c.b, pos, RCASConfig());
#if XC2FSR_RCAS_PERCEPTUAL
        c = ffxSaturate(c) * ffxSaturate(c);
        c = c / ffxMax(1.0f - c, FfxFloat32x3(1e-4f, 1e-4f, 1e-4f));
#endif

        c /= Exposure();
#if XC2FSR_RCAS_ADAPT
        // xc2fsr: adaptive sharpening experiment: less RCAS where FSR's own masks say the content is unstable
        c = XC2FSR_RcasAdapt(pos, c);
#endif

        WriteUpscaledOutput(pos, c);
    }

#endif // #if FSR_RCAS_PREFER_PAIRED_VERSION

void RCAS(FfxUInt32x3 LocalThreadId, FfxUInt32x3 WorkGroupId, FfxUInt32x3 Dtid)
{
    // Do remapping of local xy in workgroup for a more PS-like swizzle pattern.
    FfxUInt32x2 gxy = ffxRemapForQuad(LocalThreadId.x) + FfxUInt32x2(WorkGroupId.x << 4u, WorkGroupId.y << 4u);
#if !FSR_RCAS_PREFER_PAIRED_VERSION && XC2FSR_RCAS_LDS
    XC2FSR_LoadRcasTile(WorkGroupId.xy, LocalThreadId.x);
#endif
#if FSR_RCAS_PREFER_PAIRED_VERSION
    CurrFilterPaired(FFX_MIN16_U2(gxy));
    gxy.y += 8u;
    CurrFilterPaired(FFX_MIN16_U2(gxy));
#else
    CurrFilter(FFX_MIN16_U2(gxy));
    gxy.x += 8u;
    CurrFilter(FFX_MIN16_U2(gxy));
    gxy.y += 8u;
    CurrFilter(FFX_MIN16_U2(gxy));
    gxy.x -= 8u;
    CurrFilter(FFX_MIN16_U2(gxy));
#endif
}
