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

void ReconstructPrevDepth(FfxInt32x2 iPxPos, FfxFloat32 fDepth, FfxFloat32x2 fMotionVector)
{
    const FfxFloat32 fNearestDepthInMeters = ffxMin(GetViewSpaceDepthInMeters(fDepth), FSR3UPSCALER_FP16_MAX);
    const FfxFloat32 fReconstructedDeptMvThreshold = ReconstructedDepthMvPxThreshold(fNearestDepthInMeters);

    // Discard small mvs
    fMotionVector *= FfxFloat32(Get4KVelocity(fMotionVector) > fReconstructedDeptMvThreshold);

#if XC2FSR_UNIFORM_CONST
    // xc2fsr: 1 / RenderSize and RenderSize as per-frame constants; GetBilinearSamplingData inlined with the float size (same values)
    const FfxFloat32x2 fUv = (iPxPos + FfxFloat32(0.5)) * cbNvnDims.fU4.xy;
    const FfxFloat32x2 fReprojectedUv = fUv + fMotionVector;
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
    const FfxFloat32x2 fUv = (iPxPos + FfxFloat32(0.5)) / RenderSize();
    const FfxFloat32x2 fReprojectedUv = fUv + fMotionVector;
    const BilinearSamplingData bilinearInfo = GetBilinearSamplingData(fReprojectedUv, RenderSize());
#endif

    // Project current depth into previous frame locations.
    // Push to all pixels having some contribution if reprojection is using bilinear logic.
    FFX_UNROLL
    for (FfxInt32 iSampleIndex = 0; iSampleIndex < 4; iSampleIndex++) {
        
        const FfxInt32x2 iOffset = bilinearInfo.iOffsets[iSampleIndex];
        const FfxFloat32 fWeight = bilinearInfo.fWeights[iSampleIndex];

        if (fWeight > fReconstructedDepthBilinearWeightThreshold) {

            const FfxInt32x2 iStorePos = bilinearInfo.iBasePos + iOffset;
            if (IsOnScreen(iStorePos, RenderSize())) {
                StoreReconstructedDepth(iStorePos, fDepth);
            }
        }
    }
}

#ifndef XC2FSR_PI_LDS
#define XC2FSR_PI_LDS 0   // xc2fsr: the shared-memory tile was slower on the Switch (0.84 vs 0.73 ms)
#endif
#if XC2FSR_PI_LDS
// xc2fsr: the 8x8 group's 10x10 input depths in shared memory (100 fetches per group instead of 2 gathers + 2 fetches
// per pixel). Texels off the frame are skipped by FindDepthExtents, so their (clamped) values don't matter.
FFX_GROUPSHARED FfxFloat32 g_fXc2fsrDepthTile[100];
FfxInt32x2 g_iXc2fsrDepthOrigin;
void XC2FSR_LoadDepthTile(FfxUInt32x2 uGroupId, FfxUInt32 uLocalIndex)
{
    g_iXc2fsrDepthOrigin = FfxInt32x2(uGroupId) * 8 - FfxInt32x2(1, 1);
    for (FfxUInt32 i = uLocalIndex; i < 100u; i += 64u)
        g_fXc2fsrDepthTile[i] = LoadInputDepth(ClampLoad(g_iXc2fsrDepthOrigin, FfxInt32x2(FfxInt32(i % 10u), FfxInt32(i / 10u)), RenderSize()));
    barrier();
}
FfxFloat32 XC2FSR_TileDepth(FfxInt32x2 iPos)
{
    const FfxInt32x2 t = iPos - g_iXc2fsrDepthOrigin;
    return g_fXc2fsrDepthTile[t.y * 10 + t.x];
}
#endif

#if XC2FSR_PI_FARTHEST_MIP1
// xc2fsr: farthest depth mip 1 made here instead of storing the full-size farthest depth for xc2_farthest_mip1. Same values:
// each texel rounded to fp16 as the R16F store would, then that pass's sum ((0,0) + (0,1) + (1,0) + (1,1)) * 0.25 with its
// edge clamp (a neighbour past the render size is the texel itself). The 2x2 quads lie inside the 8x8 group.
FFX_GROUPSHARED FfxFloat32 g_fXc2fsrFarthest[64];
void XC2FSR_StoreFarthestMip1(FfxInt32x2 iPxPos, FfxFloat32 fFarthest)
{
    const FfxUInt32 i = gl_LocalInvocationIndex;
    g_fXc2fsrFarthest[i] = unpackHalf2x16(packHalf2x16(FfxFloat32x2(fFarthest, 0.0f))).x;
    barrier();
    if ((i & 9u) == 0u) {
        const FfxUInt32 dx = iPxPos.x + 1 < RenderSize().x ? 1u : 0u;
        const FfxUInt32 dy = iPxPos.y + 1 < RenderSize().y ? 8u : 0u;
        const FfxFloat32 v0 = g_fXc2fsrFarthest[i];
        const FfxFloat32 v1 = g_fXc2fsrFarthest[i + dy];
        const FfxFloat32 v2 = g_fXc2fsrFarthest[i + dx];
        const FfxFloat32 v3 = g_fXc2fsrFarthest[i + dx + dy];
        StoreFarthestDepthMip1(iPxPos >> 1, (v0 + v1 + v2 + v3) * 0.25f);
    }
}
#endif

struct DepthExtents
{
    FfxFloat32 fNearest;
    FfxInt32x2 fNearestCoord;
    FfxFloat32 fFarthest;
    FfxFloat32 fCentre;   // xc2fsr: the centre texel's depth (for the TMAA depth output, same value as LoadInputDepth)
};

DepthExtents FindDepthExtents(FFX_PARAMETER_IN FfxInt32x2 iPxPos)
{
    DepthExtents extents;
    const FfxInt32 iSampleCount = 9;
    const FfxInt32x2 iSampleOffsets[iSampleCount] = {
        FfxInt32x2(+0, +0),
        FfxInt32x2(+1, +0),
        FfxInt32x2(+0, +1),
        FfxInt32x2(+0, -1),
        FfxInt32x2(-1, +0),
        FfxInt32x2(-1, +1),
        FfxInt32x2(+1, +1),
        FfxInt32x2(-1, -1),
        FfxInt32x2(+1, -1),
    };

    // xc2fsr: 2 gathers + 2 fetches instead of 9 fetches, into the same depth[] order (the comparisons below are unchanged).
    // Out of screen texels are skipped below (IsOnScreen), so the gathers' clamped edge texels don't matter.
    FfxFloat32 depth[9];
    FfxInt32 iSampleIndex = 0;
#if XC2FSR_PI_LDS
    FFX_UNROLL
    for (iSampleIndex = 0; iSampleIndex < iSampleCount; ++iSampleIndex) depth[iSampleIndex] = XC2FSR_TileDepth(iPxPos + iSampleOffsets[iSampleIndex]);
#else
    const FfxFloat32x4 gA = GatherInputDepth(iPxPos);                      // (-1,0) (0,0) (0,-1) (-1,-1)
    const FfxFloat32x4 gB = GatherInputDepth(iPxPos + FfxInt32x2(1, 1));    // (0,+1) (+1,+1) (+1,0) (0,0)
    depth[0] = gA.y;                                    // (+0, +0)
    depth[1] = gB.z;                                    // (+1, +0)
    depth[2] = gB.x;                                    // (+0, +1)
    depth[3] = gA.z;                                    // (+0, -1)
    depth[4] = gA.x;                                    // (-1, +0)
    depth[5] = LoadInputDepth(iPxPos + FfxInt32x2(-1, +1));
    depth[6] = gB.y;                                    // (+1, +1)
    depth[7] = gA.w;                                    // (-1, -1)
    depth[8] = LoadInputDepth(iPxPos + FfxInt32x2(+1, -1));
#endif

    // find closest depth
    extents.fCentre         = depth[0];
    extents.fNearestCoord   = iPxPos;
    extents.fNearest        = depth[0];
    extents.fFarthest       = depth[0];
    FFX_UNROLL
    for (iSampleIndex = 1; iSampleIndex < iSampleCount; ++iSampleIndex) {

        const FfxInt32x2 iPos = iPxPos + iSampleOffsets[iSampleIndex];
        if (IsOnScreen(iPos, RenderSize())) {

            FfxFloat32 fNdDepth = depth[iSampleIndex];
#if FFX_FSR3UPSCALER_OPTION_INVERTED_DEPTH
            if (fNdDepth > extents.fNearest) {
                extents.fFarthest       = ffxMin(extents.fFarthest, fNdDepth);
#else
            if (fNdDepth < extents.fNearest) {
                extents.fFarthest       = ffxMax(extents.fFarthest, fNdDepth);
#endif
                extents.fNearestCoord   = iPos;
                extents.fNearest        = fNdDepth;
            }
        }
    }

    return extents;
}

FfxFloat32x2 DilateMotionVector(FfxInt32x2 iPxPos, const DepthExtents depthExtents)
{
#if FFX_FSR3UPSCALER_OPTION_LOW_RESOLUTION_MOTION_VECTORS
    const FfxInt32x2 iSamplePos       = iPxPos;
    const FfxInt32x2 iMotionVectorPos = depthExtents.fNearestCoord;
#else
    const FfxInt32x2 iSamplePos       = ComputeHrPosFromLrPos(iPxPos);
    const FfxInt32x2 iMotionVectorPos = ComputeHrPosFromLrPos(depthExtents.fNearestCoord);
#endif

    const FfxFloat32x2 fDilatedMotionVector = LoadInputMotionVector(iMotionVectorPos);

    return fDilatedMotionVector;
}

FfxFloat32 GetCurrentFrameLuma(FfxInt32x2 iPxPos)
{
    //We assume linear data. if non-linear input (sRGB, ...),
    //then we should convert to linear first and back to sRGB on output.
    const FfxFloat32x3 fRgb = ffxMax(FfxFloat32x3(0, 0, 0), LoadInputColor(iPxPos));
    const FfxFloat32 fLuma  = RGBToLuma(fRgb);

    return fLuma;
}

void PrepareInputs(FfxInt32x2 iPxPos)
{
    const DepthExtents depthExtents = FindDepthExtents(iPxPos);
    const FfxFloat32x2 fDilatedMotionVector = DilateMotionVector(iPxPos, depthExtents);

#if XC2FSR_KO == 1
    if (RenderSize().x < 0)   // never true: keeps the binding
#endif
    ReconstructPrevDepth(iPxPos, depthExtents.fNearest, fDilatedMotionVector);

    StoreDilatedMotionVector(iPxPos, fDilatedMotionVector);
    StoreDilatedDepth(iPxPos, depthExtents.fNearest);

#if XC2FSR_KO == 3
    if (RenderSize().x < 0)   // never true: keeps the bindings
#endif
    {
    const FfxFloat32 fFarthestDepthInMeters = ffxMin(GetViewSpaceDepthInMeters(depthExtents.fFarthest), FSR3UPSCALER_FP16_MAX);
#if XC2FSR_PI_FARTHEST_MIP1
    XC2FSR_StoreFarthestMip1(iPxPos, fFarthestDepthInMeters);
#else
    StoreFarthestDepth(iPxPos, fFarthestDepthInMeters);
#endif

    const FfxFloat32 fLuma = GetCurrentFrameLuma(iPxPos);
    StoreCurrentLuma(iPxPos, fLuma);
    }

#if XC2FSR_PI_TMAA_AUX
    // NOT PART OF FSR: xc2fsr writes Xenoblade 2's TMAA outputs here when its TMAA draw is skipped (gpu/xc2fsr/xc2fsr_tmaa_aux.h)
    XC2FSR_TmaaAux(iPxPos, fDilatedMotionVector, depthExtents.fCentre);
#endif
}
