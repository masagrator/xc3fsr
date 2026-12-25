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

#ifndef FFX_OPTICALFLOW_COMPUTE_OPTICAL_FLOW_V5_H
#define FFX_OPTICALFLOW_COMPUTE_OPTICAL_FLOW_V5_H

#ifndef XC2FSR_LDS_BARRIER
#if XC2FSR_FG_LDS_BARRIER
// xc2fsr: these barriers only order shared memory: barrier() (BAR.SYNC; compute barrier() orders shared memory) instead of
// groupMemoryBarrier() + barrier() (MEMBAR.GL: every warp also waits for its own outstanding image writes / atomics)
#define XC2FSR_LDS_BARRIER barrier()
#else
#define XC2FSR_LDS_BARRIER FFX_GROUP_MEMORY_BARRIER
#endif
#endif

#define CompareSize (4 * 2)
#define BlockSizeY 8
#define BlockSizeX 8
#define ThreadCount (4 * 16)
#define SearchRadiusX (8)
#define SearchRadiusY (8)
#define BlockCount 2

#define SearchBufferSizeX ((CompareSize + SearchRadiusX*2)/4)
#define SearchBufferSizeY  (CompareSize + SearchRadiusY*2)

// xc2fsr: the search rows and the block's pixels are kept one pixel per 32-bit word (4 pixels per uvec4) instead of four
// packed in one word. The SAD then needs no byte extraction: 128-bit LDS loads and one vabsdiff (accumulating) per pixel
// pair (glslc turns acc += abs(int(a) - int(b)) into it). The same integer sums as AMD's packed QSad: the same result.
FFX_GROUPSHARED FfxUInt32x4 pixels[CompareSize][CompareSize / 4];
FFX_GROUPSHARED FfxUInt32x4 searchBuffer[SearchBufferSizeY * SearchBufferSizeX];

// xc2fsr: reductions over the 64 threads in two LDS steps (8 x 8; NVN's glslc has no subgroup arithmetic). min / sum of the
// same values as AMD's wave reduction: the same result.
FFX_GROUPSHARED FfxUInt32 sReduce[ThreadCount];
FFX_GROUPSHARED FfxUInt32 sPartial[8];
FFX_GROUPSHARED FfxUInt32 sBlockSad[4];

FfxUInt32x4 UnpackLuma4(FfxUInt32 p)
{
    return FfxUInt32x4(p & 0xffu, (p >> 8) & 0xffu, (p >> 16) & 0xffu, p >> 24);
}

// min over the workgroup of every thread's value
FfxUInt32 MinOverGroup(FfxUInt32 value, FfxInt32 iLocalIndex)
{
    sReduce[iLocalIndex] = value;
    XC2FSR_LDS_BARRIER;
    if (iLocalIndex < 8)
    {
        FfxUInt32 m = sReduce[iLocalIndex * 8];
        FFX_UNROLL
        for (FfxInt32 i = 1; i < 8; i++)
            m = ffxMin(m, sReduce[iLocalIndex * 8 + i]);
        sPartial[iLocalIndex] = m;
    }
    XC2FSR_LDS_BARRIER;
    FfxUInt32 total = sPartial[0];
    FFX_UNROLL
    for (FfxInt32 i = 1; i < 8; i++)
        total = ffxMin(total, sPartial[i]);
    return total;
}

// the threads of block b (iLaneToBlockId: bit 1 and bit 5 of the thread index) summed for the 4 blocks at once: AMD's
// BlockSad64 per block
void BlockSads(FfxUInt32 value, FfxInt32 iLocalIndex)
{
    sReduce[iLocalIndex] = value;
    XC2FSR_LDS_BARRIER;
    if (iLocalIndex < 4)
    {
        // block b's threads: bit 1 = b & 1, bit 5 = b >> 1; the other bits (0, 2, 3, 4) all 16 combinations
        const FfxInt32 fixedBits = ((iLocalIndex & 1) << 1) | ((iLocalIndex >> 1) << 5);
        FfxUInt32 sum = 0u;
        FFX_UNROLL
        for (FfxInt32 i = 0; i < 16; i++)
        {
            const FfxInt32 t = fixedBits | (i & 1) | ((i >> 1) << 2);
            sum += sReduce[t];
        }
        sBlockSad[iLocalIndex] = sum;
    }
    XC2FSR_LDS_BARRIER;
}

void LoadSearchBuffer(FfxInt32 iLocalIndex, FfxInt32x2 iPxPosShifted)
{
    FfxInt32 baseX = (iPxPosShifted.x - SearchRadiusX);
    FfxInt32 baseY = (iPxPosShifted.y - SearchRadiusY);

    // xc2fsr: the same entries with a loop count every thread shares (144 entries over 64 threads: 3 steps, each with the
    // loop's test). A loop whose exit differs between threads makes NVN reserve CRS stack memory (scratch); a constant one
    // with a branch inside doesn't.
    for (FfxInt32 iStep = 0; iStep < (SearchBufferSizeX * SearchBufferSizeY + ThreadCount - 1) / ThreadCount; iStep++)
    {
        const FfxInt32 id = iLocalIndex + iStep * ThreadCount;
        if (id < SearchBufferSizeX * SearchBufferSizeY)
        {
            FfxInt32 idx = id % SearchBufferSizeX;
            FfxInt32 idy = id / SearchBufferSizeX;
            FfxInt32 x = baseX + idx * 4;
            FfxInt32 y = baseY + idy;
            searchBuffer[id] = UnpackLuma4(LoadSecondImagePackedLuma(FfxInt32x2(x, y)));
        }
    }
    XC2FSR_LDS_BARRIER;
}

// sad.x .. .w: the block's 8x8 pixels against the search window at x offsets 4 * iSearchId.x + 0..3, y offset iSearchId.y
FfxUInt32x4 CalculateQSads2(FfxInt32x2 iSearchId)
{
    FfxUInt32x4 sad = ffxBroadcast4(0u);
    for (FfxInt32 dy = 0; dy < CompareSize; dy++)
    {
        const FfxInt32 row = (iSearchId.y + dy) * SearchBufferSizeX + iSearchId.x;
        const FfxUInt32x4 s0 = searchBuffer[row], s1 = searchBuffer[row + 1], s2 = searchBuffer[row + 2];
        const FfxUInt32x4 p0 = pixels[dy][0], p1 = pixels[dy][1];
        const FfxUInt32 a[12] = FfxUInt32[12](s0.x, s0.y, s0.z, s0.w, s1.x, s1.y, s1.z, s1.w, s2.x, s2.y, s2.z, s2.w);
        const FfxUInt32 b[8] = FfxUInt32[8](p0.x, p0.y, p0.z, p0.w, p1.x, p1.y, p1.z, p1.w);
        FFX_UNROLL
        for (FfxInt32 k = 0; k < 8; k++)
        {
            sad.x += FfxUInt32(abs(FfxInt32(a[k + 0]) - FfxInt32(b[k])));
            sad.y += FfxUInt32(abs(FfxInt32(a[k + 1]) - FfxInt32(b[k])));
            sad.z += FfxUInt32(abs(FfxInt32(a[k + 2]) - FfxInt32(b[k])));
            sad.w += FfxUInt32(abs(FfxInt32(a[k + 3]) - FfxInt32(b[k])));
        }
    }
    return sad;
}

FfxUInt32x2 abs_2(FfxInt32x2 val)
{
    FfxInt32x2 tmp = val;
    FfxInt32x2 mask = tmp >> 31;
    FfxUInt32x2 res = (tmp + mask) ^ mask;
    return res;
}

FfxUInt32 EncodeSearchCoord(FfxInt32x2 coord)
{
#if FFX_OPTICALFLOW_FIX_TOP_LEFT_BIAS == 1
    FfxUInt32x2 absCoord = FfxUInt32x2(abs_2(coord - 8));
    return FfxUInt32(absCoord.y << 12) | FfxUInt32(absCoord.x << 8) | FfxUInt32(coord.y << 4) | FfxUInt32(coord.x);
#else //FFX_OPTICALFLOW_FIX_TOP_LEFT_BIAS == 1
    return FfxUInt32(coord.y << 8) | FfxUInt32(coord.x);
#endif //FFX_OPTICALFLOW_FIX_TOP_LEFT_BIAS == 1
}

FfxInt32x2 DecodeSearchCoord(FfxUInt32 bits)
{
#if FFX_OPTICALFLOW_FIX_TOP_LEFT_BIAS == 1
    FfxInt32 dx = FfxInt32(bits & 0xfu) - SearchRadiusX;
    FfxInt32 dy = FfxInt32((bits >> 4) & 0xfu) - SearchRadiusY;

    return FfxInt32x2(dx, dy);
#else
    FfxInt32 dx = FfxInt32(bits & 0xffu) - SearchRadiusX;
    FfxInt32 dy = FfxInt32((bits >> 8) & 0xffu) - SearchRadiusY;

    return FfxInt32x2(dx, dy);
#endif
}

// xc2fsr: AMD's PrepareSadMap + SadMapMinReduction256 read back only each thread's own 4 entries before the reduction: the
// minimum of the 4 taken directly (no SAD map in LDS)
FfxUInt32 ThreadMinSad(FfxInt32x2 iSearchId, FfxUInt32x4 qsad)
{
    const FfxUInt32 e0 = (qsad.x << 16) | EncodeSearchCoord(FfxInt32x2(iSearchId.x * 4 + 0, iSearchId.y));
    const FfxUInt32 e1 = (qsad.y << 16) | EncodeSearchCoord(FfxInt32x2(iSearchId.x * 4 + 1, iSearchId.y));
    const FfxUInt32 e2 = (qsad.z << 16) | EncodeSearchCoord(FfxInt32x2(iSearchId.x * 4 + 2, iSearchId.y));
    const FfxUInt32 e3 = (qsad.w << 16) | EncodeSearchCoord(FfxInt32x2(iSearchId.x * 4 + 3, iSearchId.y));
    return ffxMin(ffxMin(e0, e1), ffxMin(e2, e3));
}


uint ABfe(uint src, uint off, uint bits) { uint mask = (1u << bits) - 1u; return (src >> off) & mask; }
uint ABfi(uint src, uint ins, uint mask) { return (ins & mask) | (src & (~mask)); }
uint ABfiM(uint src, uint ins, uint bits) { uint mask = (1u << bits) - 1u; return (ins & mask) | (src & (~mask)); }
void MapThreads(in FfxInt32x2 iGroupId, in FfxInt32 iLocalIndex,
                out FfxInt32x2 iSearchId, out FfxInt32x2 iPxPos, out FfxInt32 iLaneToBlockId)
{
    iSearchId = FfxInt32x2(ABfe(iLocalIndex, 0u, 2u), ABfe(iLocalIndex, 2u, 4u));
    iLaneToBlockId = FfxInt32(ABfe(iLocalIndex, 1u, 1u) | (ABfe(iLocalIndex, 5u, 1u) << 1u));
    iPxPos = (iGroupId << 4u) + iSearchId * FfxInt32x2(4, 1);
}

#ifndef XC2FSR_OF_BLOCKS_PER_ROUND
#define XC2FSR_OF_BLOCKS_PER_ROUND 4
#endif

#if XC2FSR_OF_BLOCKS_PER_ROUND > 1
// xc2fsr: the 4 blocks of the workgroup searched XP at a time instead of one after the other: ThreadCount / XP threads per
// block, each with 4 x offsets (one quad, as before) x XP y offsets. A loaded search row (3 LDS.128) then serves XP y offsets
// (rows 0 .. 8 + XP - 2 once each instead of 8 rows per y offset): the LDS reads that bounded the search drop ~3x for XP 4.
// The same integer SADs, the same unique keys (SAD << 16 | coordinate), the minimum over the same 256 candidates per
// block: the same vectors.
#define XP XC2FSR_OF_BLOCKS_PER_ROUND
#define XT (ThreadCount / XP)
#ifndef XC2FSR_OF_PACKED_SEARCH
#define XC2FSR_OF_PACKED_SEARCH 1   // search windows 4 pixels per word in LDS (4x less LDS, unpacked per row in registers)
#endif
FFX_GROUPSHARED FfxUInt32x4 xPixels[4][CompareSize][2];
#if XC2FSR_OF_PACKED_SEARCH
FFX_GROUPSHARED FfxUInt32 xSearch[XP][SearchBufferSizeY * SearchBufferSizeX];
#else
FFX_GROUPSHARED FfxUInt32x4 xSearch[XP][SearchBufferSizeY * SearchBufferSizeX];
#endif

FfxInt32x2 SelectVector(FfxInt32 b, FfxInt32x2 v0, FfxInt32x2 v1, FfxInt32x2 v2, FfxInt32x2 v3)
{
    return b == 0 ? v0 : (b == 1 ? v1 : (b == 2 ? v2 : v3));
}

void ComputeOpticalFlowAdvanced(FfxInt32x2 iGlobalId, FfxInt32x2 iLocalId, FfxInt32x2 iGroupId, FfxInt32 iLocalIndex)
{
    FfxInt32x2 iSearchId;
    FfxInt32x2 iPxPos;
    FfxInt32 iLaneToBlockId;
    MapThreads(iGroupId, iLocalIndex, iSearchId, iPxPos, iLaneToBlockId);

    FfxInt32x2 currentOFPos = iPxPos >> 3u;

    if (IsSceneChanged())
    {
        if ((iSearchId.y & 0x7) == 0 && (iSearchId.x & 0x1) == 0)
        {
            StoreOpticalFlow(currentOFPos, FfxInt32x2(0, 0));
        }

        return;
    }

    const FfxBoolean bUsePredictionFromPreviousLevel = (OpticalFlowPyramidLevel() != OpticalFlowPyramidLevelCount() - 1);

    FfxUInt32 packedLuma_4blocks = LoadFirstImagePackedLuma(iPxPos);
    const FfxUInt32x4 luma_4blocks = UnpackLuma4(packedLuma_4blocks);

#if FFX_LOCAL_SEARCH_FALLBACK == 1
    FfxUInt32 prevPackedLuma_4blocks = LoadSecondImagePackedLuma(iPxPos);
    FfxUInt32 sad_4blocks = Sad(packedLuma_4blocks, prevPackedLuma_4blocks);
    BlockSads(sad_4blocks, iLocalIndex);
#endif //FFX_LOCAL_SEARCH_FALLBACK

    // every block's pixels at once (the first barrier below orders them)
    xPixels[iLaneToBlockId][iSearchId.y & 0x7][iSearchId.x & 0x1] = luma_4blocks;

    const FfxInt32x2 ofGroupOffset = iGroupId << 1u;
    const FfxInt32x2 pixelGroupOffset = iGroupId << 4u;

    FfxInt32x2 v0 = FfxInt32x2(0, 0), v1 = FfxInt32x2(0, 0), v2 = FfxInt32x2(0, 0), v3 = FfxInt32x2(0, 0);
    if (bUsePredictionFromPreviousLevel)
    {
        v0 = LoadRwOpticalFlow(ofGroupOffset + FfxInt32x2(0, 0));
        v1 = LoadRwOpticalFlow(ofGroupOffset + FfxInt32x2(1, 0));
        v2 = LoadRwOpticalFlow(ofGroupOffset + FfxInt32x2(0, 1));
        v3 = LoadRwOpticalFlow(ofGroupOffset + FfxInt32x2(1, 1));
    }

    // unsigned: glslc turns a SIGNED / or % by a constant (even a power of two) into an I2F / FMUL / F2I sequence with
    // sign fix-ups (~20 instr; seen in SASS); iLocalIndex is never negative, so this is the same value
    const FfxInt32 bl = FfxInt32(FfxUInt32(iLocalIndex) / FfxUInt32(XT));   // this thread's block within the round
    const FfxInt32 ti = FfxInt32(FfxUInt32(iLocalIndex) % FfxUInt32(XT));
    const FfxInt32 qx = ti & 3;             // x offsets 4 qx .. 4 qx + 3
    const FfxInt32 qy = ti >> 2;            // y offsets XP qy .. XP qy + XP - 1

    FFX_UNROLL
    for (FfxInt32 round = 0; round < 4 / XP; round++)
    {
        // the round's search windows: XP x 144 entries over the 64 threads
        const FfxInt32 N = XP * SearchBufferSizeX * SearchBufferSizeY;
        FFX_UNROLL
        for (FfxInt32 iStep = 0; iStep < (N + ThreadCount - 1) / ThreadCount; iStep++)
        {
            // unsigned: the indices are never negative, and glslc divides unsigned by a constant with a multiply (signed: a
            // float reciprocal sequence with corrections)
            const FfxUInt32 id = FfxUInt32(iLocalIndex + iStep * ThreadCount);
            if (id < FfxUInt32(N))
            {
                const FfxUInt32 b = id / FfxUInt32(SearchBufferSizeX * SearchBufferSizeY);
                const FfxUInt32 e = id % FfxUInt32(SearchBufferSizeX * SearchBufferSizeY);
                const FfxInt32 blk = round * XP + FfxInt32(b);
                const FfxInt32x2 base = pixelGroupOffset + FfxInt32x2(blk & 1, blk >> 1) * 8 + SelectVector(blk, v0, v1, v2, v3)
                                        - FfxInt32x2(SearchRadiusX, SearchRadiusY);
                const FfxInt32x2 at = base + FfxInt32x2(FfxInt32(e % FfxUInt32(SearchBufferSizeX)) * 4, FfxInt32(e / FfxUInt32(SearchBufferSizeX)));
#if XC2FSR_OF_PACKED_SEARCH
                xSearch[b][e] = LoadSecondImagePackedLuma(at);
#else
                xSearch[b][e] = UnpackLuma4(LoadSecondImagePackedLuma(at));
#endif
            }
        }
        XC2FSR_LDS_BARRIER;

        const FfxInt32 blk = round * XP + bl;
        FfxUInt32x4 sad[XP];
        FFX_UNROLL
        for (FfxInt32 j = 0; j < XP; j++)
            sad[j] = ffxBroadcast4(0u);
#ifndef XC2FSR_OF_ROW_UNROLL
#define XC2FSR_OF_ROW_UNROLL 0   // 1: rows unrolled (glslc then hoists every row's loads: 96 registers at XP 4)
#endif
#if XC2FSR_OF_ROW_UNROLL
        FFX_UNROLL
#else
        [[dont_unroll]]
#endif
        for (FfxInt32 r = 0; r < CompareSize + XP - 1; r++)
        {
            const FfxInt32 row = (qy * XP + r) * SearchBufferSizeX + qx;
#if XC2FSR_OF_PACKED_SEARCH
            const FfxUInt32x4 s0 = UnpackLuma4(xSearch[bl][row]), s1 = UnpackLuma4(xSearch[bl][row + 1]), s2 = UnpackLuma4(xSearch[bl][row + 2]);
#else
            const FfxUInt32x4 s0 = xSearch[bl][row], s1 = xSearch[bl][row + 1], s2 = xSearch[bl][row + 2];
#endif
            const FfxUInt32 a[12] = FfxUInt32[12](s0.x, s0.y, s0.z, s0.w, s1.x, s1.y, s1.z, s1.w, s2.x, s2.y, s2.z, s2.w);
            FFX_UNROLL
            for (FfxInt32 j = 0; j < XP; j++)
            {
                const FfxInt32 dy = r - j;   // block row compared with search row qy * XP + r at y offset qy * XP + j
                if (dy >= 0 && dy < CompareSize)
                {
                    const FfxUInt32x4 p0 = xPixels[blk][dy][0], p1 = xPixels[blk][dy][1];
                    const FfxUInt32 b[8] = FfxUInt32[8](p0.x, p0.y, p0.z, p0.w, p1.x, p1.y, p1.z, p1.w);
                    FFX_UNROLL
                    for (FfxInt32 k = 0; k < 8; k++)
                    {
                        sad[j].x += FfxUInt32(abs(FfxInt32(a[k + 0]) - FfxInt32(b[k])));
                        sad[j].y += FfxUInt32(abs(FfxInt32(a[k + 1]) - FfxInt32(b[k])));
                        sad[j].z += FfxUInt32(abs(FfxInt32(a[k + 2]) - FfxInt32(b[k])));
                        sad[j].w += FfxUInt32(abs(FfxInt32(a[k + 3]) - FfxInt32(b[k])));
                    }
                }
            }
        }

        FfxUInt32 m = ThreadMinSad(FfxInt32x2(qx, qy * XP), sad[0]);
        FFX_UNROLL
        for (FfxInt32 j = 1; j < XP; j++)
            m = ffxMin(m, ThreadMinSad(FfxInt32x2(qx, qy * XP + j), sad[j]));

        // minimum over the block's XT threads
        sReduce[iLocalIndex] = m;
        XC2FSR_LDS_BARRIER;
        if (iLocalIndex < XP)
        {
            FfxUInt32 mm = sReduce[iLocalIndex * XT];
            FFX_UNROLL
            for (FfxInt32 i = 1; i < XT; i++)
                mm = ffxMin(mm, sReduce[iLocalIndex * XT + i]);
            sPartial[iLocalIndex] = mm;
        }
        XC2FSR_LDS_BARRIER;

        if (ti == 0)
        {
            const FfxUInt32 minSad = sPartial[bl];
            const FfxInt32x2 currentVector = SelectVector(blk, v0, v1, v2, v3);
            FfxInt32x2 newVector = currentVector + DecodeSearchCoord(minSad);
#if FFX_LOCAL_SEARCH_FALLBACK == 1
            const FfxUInt32 blockSadSum = sBlockSad[blk];
            if (OpticalFlowPyramidLevel() == 0 && blockSadSum <= (minSad >> 16u))
            {
                newVector = FfxInt32x2(0, 0);
            }
#endif //FFX_LOCAL_SEARCH_FALLBACK
            StoreOpticalFlow(ofGroupOffset + FfxInt32x2(blk & 1, blk >> 1), newVector);
        }
    }
}
#else
void ComputeOpticalFlowAdvanced(FfxInt32x2 iGlobalId, FfxInt32x2 iLocalId, FfxInt32x2 iGroupId, FfxInt32 iLocalIndex)
{
    FfxInt32x2 iSearchId;
    FfxInt32x2 iPxPos;
    FfxInt32 iLaneToBlockId;
    MapThreads(iGroupId, iLocalIndex, iSearchId, iPxPos, iLaneToBlockId);

    FfxInt32x2 currentOFPos = iPxPos >> 3u;

    if (IsSceneChanged())
    {
        if ((iSearchId.y & 0x7) == 0 && (iSearchId.x & 0x1) == 0)
        {
            StoreOpticalFlow(currentOFPos, FfxInt32x2(0, 0));
        }

        return;
    }

    const FfxBoolean bUsePredictionFromPreviousLevel = (OpticalFlowPyramidLevel() != OpticalFlowPyramidLevelCount() - 1);

    FfxUInt32 packedLuma_4blocks = LoadFirstImagePackedLuma(iPxPos);
    const FfxUInt32x4 luma_4blocks = UnpackLuma4(packedLuma_4blocks);

#if FFX_LOCAL_SEARCH_FALLBACK == 1
    FfxUInt32 prevPackedLuma_4blocks = LoadSecondImagePackedLuma(iPxPos);
    FfxUInt32 sad_4blocks = Sad(packedLuma_4blocks, prevPackedLuma_4blocks);
    BlockSads(sad_4blocks, iLocalIndex);
#endif //FFX_LOCAL_SEARCH_FALLBACK

    FfxInt32x2 ofGroupOffset = iGroupId << 1u;
    FfxInt32x2 pixelGroupOffset = iGroupId << 4u;

    FfxInt32x2 blockId;
    for (blockId.y = 0; blockId.y < BlockCount; blockId.y++)
    {
        for (blockId.x = 0; blockId.x < BlockCount; blockId.x++)
        {
            FfxInt32x2 currentVector = LoadRwOpticalFlow(ofGroupOffset + blockId);
            if (!bUsePredictionFromPreviousLevel)
            {
                currentVector = FfxInt32x2(0, 0);
            }

            if (iLaneToBlockId == blockId.y * 2 + blockId.x)
            {
                pixels[iSearchId.y & 0x7][iSearchId.x & 0x1] = luma_4blocks;
            }

            LoadSearchBuffer(iLocalIndex, pixelGroupOffset + blockId * 8 + currentVector);

            FfxUInt32x4 qsad = CalculateQSads2(iSearchId);

            FfxUInt32 minSad = MinOverGroup(ThreadMinSad(iSearchId, qsad), iLocalIndex);

            FfxInt32x2 minSadCoord = DecodeSearchCoord(minSad);
            FfxInt32x2 newVector = currentVector + minSadCoord;

#if FFX_LOCAL_SEARCH_FALLBACK == 1
            FfxUInt32 blockSadSum = sBlockSad[blockId.x + blockId.y * 2];
            if (OpticalFlowPyramidLevel() == 0 && blockSadSum <= (minSad >> 16u))
            {
                newVector = FfxInt32x2(0, 0);
            }
#endif //FFX_LOCAL_SEARCH_FALLBACK

            {
                StoreOpticalFlow(ofGroupOffset + blockId, newVector);
            }
        }
    }
}
#endif // XC2FSR_OF_BLOCKS_PER_ROUND

#endif // FFX_OPTICALFLOW_COMPUTE_OPTICAL_FLOW_V5_H
