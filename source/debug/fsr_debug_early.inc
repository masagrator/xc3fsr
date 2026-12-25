        game::TMAA* g_lastTmaaDbg = nullptr;   // Reference 48.22
// Reference 48.1
        void LogMemory(const char* when) {
            u64 total = 0, used = 0;
            svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
            svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
            const auto* heap = reinterpret_cast<const nn::mem::StandardAllocator*>(game::Main() + game::Main_CHeapAllocator);
            const size_t cfree = game::Ported(game::Main_CHeapAllocator) ? heap->GetTotalFreeSize() : 0, cbig = game::Ported(game::Main_CHeapAllocator) ? heap->GetAllocatableSize() : 0;
            XLOG("memory (%s): total %lu MB, used %lu MB, free %lu MB; xc3fsr arena %lu MB; C heap free %lu KB, largest block %lu KB\n", when,
                 (unsigned long)(total >> 20), (unsigned long)(used >> 20), (unsigned long)((total - used) >> 20), (unsigned long)(ARENA_BYTES >> 20),
                 (unsigned long)(cfree >> 10), (unsigned long)(cbig >> 10));
            if (!game::Ported(game::MemManager_MaxAllocSize)) return;   // Reference 48.23
            // Reference 48.20
            using SizeFn = size_t (*)(const uint32_t*);
            const auto maxAlloc = reinterpret_cast<SizeFn>(game::Main() + game::MemManager_MaxAllocSize);
            const auto totalSize = reinterpret_cast<SizeFn>(game::Main() + game::MemManager_TotalSize);
            const uint32_t* h = reinterpret_cast<const uint32_t*>(game::Main() + game::MlMem_Handles);
            static size_t minFree[3] = {~(size_t)0, ~(size_t)0, ~(size_t)0};
            static const char* const names[3] = {"product", "debug", "graphic"};
            for (int i = 0; i < 3; i++) {
                if (!h[i]) continue;
                const size_t f = maxAlloc(&h[i]), t = totalSize(&h[i]);
                if (f < minFree[i]) minFree[i] = f;
                XLOG("  game heap %s: %lu KB, largest free %lu KB (lowest seen %lu KB)\n", names[i], (unsigned long)(t >> 10), (unsigned long)(f >> 10), (unsigned long)(minFree[i] >> 10));
            }
            // Reference 48.21
            const uint32_t* pxl = *reinterpret_cast<const uint32_t* const*>(game::Main() + game::Grlib_PxlHandle_Got);
            if (pxl && *pxl) {
                static size_t minPxl = ~(size_t)0;
                const size_t f = maxAlloc(pxl), t = totalSize(pxl);
                if (f < minPxl) minPxl = f;
                XLOG("  GLIBPXL (render targets): %lu KB, largest free %lu KB (lowest seen %lu KB)\n", (unsigned long)(t >> 10), (unsigned long)(f >> 10), (unsigned long)(minPxl >> 10));
            }
        }

        // Reference 48.2
        void ProbeReserve(const char* when) {
            size_t got = 0;
            for (size_t mb = 100; mb >= 2 && !got; mb -= 2) {
                uintptr_t a = 0;
                if (R_SUCCEEDED(nn::os::AllocateMemoryBlock(&a, mb << 20)) && a) { nn::os::FreeMemoryBlock(a, mb << 20); got = mb; }
            }
            XLOG("memory heap outside the C heap (%s): largest free block %lu MB of the 100 MB nninitStartup leaves\n", when, (unsigned long)got);
        }

        // Reference 48.3
        constinit Diagnostics g_diag{};
        bool g_uniLog = false;   // Reference 48.4
        std::atomic<int> g_sharpLog{0};   // Reference 48.5
        bool g_sharpLogNow = false;
        // Reference 48.6
        bool g_uniFullPending = false;   // Reference 48.7
        bool g_uniPostOnly = false;    // Reference 48.8
        std::atomic<int> g_uniAllState{0};   // Reference 48.9
        // Reference 48.10
        bool ParseDebugKey(const char* key, const char* value, float f) {
            if (!strcmp(key, "log")) cfg.log = atoi(value);
                else if (!strcmp(key, "handheld_crop")) cfg.handheldCrop = atoi(value);
                else if (!strcmp(key, "skip_tmaa_draw")) cfg.skipTmaaDraw = atoi(value);
                else if (!strcmp(key, "fg_pipeline")) cfg.fgPipeline = atoi(value) >= 2 ? 2 : 1;
                else if (!strcmp(key, "fg_reserve_memory")) cfg.fgReserveMemory = atoi(value) != 0;
                else if (!strcmp(key, "fg_cutscene_fps")) { const int v = atoi(value); cfg.fgCutsceneFps = v == 15 || v == 20 || v == 30 ? v : 0; }
                else if (!strcmp(key, "cutscene_serial_render")) cfg.cutsceneSerialRender = std::clamp(atoi(value), 0, 2);
                else if (!strcmp(key, "fg_hudless_draw")) cfg.fgHudlessDraw = atoi(value);
                else if (!strcmp(key, "fg_resolution")) cfg.fgResolution = atoi(value);
                else if (!strcmp(key, "skip_bloom_weight")) cfg.skipBloomWeight = f;
                else if (!strcmp(key, "skip_bloom_gain")) cfg.skipBloomGain = f;
                else if (!strcmp(key, "skip_bloom_fall")) cfg.skipBloomFall = f;
                else if (!strcmp(key, "mv_debug_gain")) cfg.mvDebugGain = f;
                else if (!strcmp(key, "jitter_scale_x")) cfg.jitterScaleX = f;
                else if (!strcmp(key, "jitter_scale_y")) cfg.jitterScaleY = f;
                else if (!strcmp(key, "mv_scale_x")) cfg.mvScaleX = f;
                else if (!strcmp(key, "mv_scale_y")) cfg.mvScaleY = f;
                else if (!strcmp(key, "probe")) cfg.probe = (int)f;
                else if (!strcmp(key, "profile")) cfg.profile = (int)f;
                else if (!strcmp(key, "probe_x")) cfg.probeX = (int)f;
                else if (!strcmp(key, "probe_y")) cfg.probeY = (int)f;
                else if (!strcmp(key, "bloom_probe")) cfg.bloomProbe = atoi(value);
                else if (!strcmp(key, "draw_census")) cfg.drawCensus = atoi(value);
                else if (!strcmp(key, "census_frames")) cfg.censusFrames = atoi(value);
                else if (!strcmp(key, "census_write")) cfg.censusWrite = atoi(value);
                else if (!strcmp(key, "gpu_trace")) cfg.gpuTrace = atoi(value);
                else if (!strcmp(key, "dump_tmaa_shader")) cfg.dumpTmaaShader = atoi(value);
                else if (!strcmp(key, "debug_1080p")) cfg.debug1080p = atoi(value);
                else if (!strcmp(key, "debug_cut_log_frame")) {   // Reference 48.11
                    int k = 0; for (const char* p = value; *p && k < 8;) { cfg.cutLogFrame[k++] = atoi(p); while (*p && *p != ',') p++; if (*p == ',') p++; }
                }
                else if (!strcmp(key, "debug_probe_frame")) {   // Reference 48.12
                    int k = 0;
                    for (const char* p = value; *p && k < 64;) {
                        char* e; const int a = (int)strtol(p, &e, 10); int b = a, st = 1; p = e;
                        if (*p == '-') { b = (int)strtol(p + 1, &e, 10); p = e; }
                        if (*p == '/') { st = (int)strtol(p + 1, &e, 10); p = e; if (st < 1) st = 1; }
                        for (int v = a; v <= b && k < 64; v += st) cfg.probeFrame[k++] = v;
                        while (*p && *p != ',') p++;
                        if (*p == ',') p++;
                    }
                }
                else if (!strcmp(key, "debug_skip_active")) cfg.skipActive = atoi(value);
                else if (!strcmp(key, "debug_hdr_watch")) cfg.hdrWatch = atoi(value);
                else if (!strcmp(key, "debug_frame_probe")) cfg.frameProbe = atoi(value);
                else if (!strcmp(key, "debug_dump_site")) cfg.dumpSite = (uint32_t)strtoul(value, nullptr, 16);
                else if (!strcmp(key, "debug_skip_sites")) {
                    cfg.skipSiteCount = 0;
                    for (const char* p = value; *p && cfg.skipSiteCount < 8;) {
                        char* end = nullptr;
                        const unsigned long v = strtoul(p, &end, 16);
                        if (end == p) break;
                        if (v) cfg.skipSites[cfg.skipSiteCount++] = (uint32_t)v;
                        p = end;
                        while (*p == ',' || *p == ' ') p++;
                    }
                }
                else if (!strcmp(key, "fog_distance")) cfg.fogDistance = atoi(value) != 0;
                else if (!strcmp(key, "fog_volume")) cfg.fogVolume = atoi(value) != 0;
                else if (!strcmp(key, "clouds")) cfg.clouds = atoi(value) != 0;
                else if (!strcmp(key, "effects")) cfg.effects = atoi(value) != 0;
                else if (!strcmp(key, "dr_toggle")) cfg.drToggle = atoi(value);
                else if (!strcmp(key, "fg_debug")) cfg.fgDebug = atoi(value);
                else if (!strcmp(key, "fg_max_jobs")) cfg.fgMaxJobs = atoi(value);
                else if (!strcmp(key, "fg_strips")) cfg.fgStrips = atoi(value);
                else if (!strcmp(key, "fg_skip_job")) cfg.fgSkipJob = atoi(value);
                else if (!strcmp(key, "fg_p2_test")) cfg.fgP2Test = atoi(value);
                else if (!strcmp(key, "fg_finish")) cfg.fgFinish = atoi(value);
                else if (!strcmp(key, "nvn_debug")) cfg.nvnDebug = atoi(value);
                else if (!strcmp(key, "fg_ramp_from")) cfg.fgRampFrom = atoi(value);
                else if (!strcmp(key, "log_frames")) cfg.logFrames = atoi(value);
                else if (!strcmp(key, "log_every")) cfg.logEvery = atoi(value);
                else { XLOG("config: unknown key '%s'\n", key); return false; }
            return true;
        }
        std::atomic<uint32_t> g_sharpCount{0};   // Reference 48.13
        // Reference 48.14
        void DebugSharpCount() {
            static uint32_t missRun = 0, presents = 0;
            presents++;
            const uint32_t n = g_sharpCount.exchange(0);
            if (n != 1) { if (missRun < 3 || missRun % 30 == 0) XLOG("present %u: %u sharpening passes (frame %u)\n", presents, n, s ? s->frames : 0); missRun++; }
            else if (missRun) { XLOG("present %u: sharpening normal again after %u\n", presents, missRun); missRun = 0; }
        }
        // Reference 48.15
        bool g_inSharp = false;
        bool g_inBlur = false, g_blurSet = false; float g_blurZ = 0;   // Reference 48.16
        float g_sharpVals[8][4] = {}, g_sharpLast[8][4] = {};
        uint32_t g_sharpSet = 0;
        void DebugVec4(uint32_t ofs, const float* v) {
            if (g_inBlur && v && ofs == 0 && !g_blurSet) { g_blurZ = v[2]; g_blurSet = true; }
            if (g_inSharp && v && ofs < 128 && (ofs & 15) == 0) { memcpy(g_sharpVals[ofs / 16], v, 16); g_sharpSet |= 1u << (ofs / 16); }
            if (g_uniLog && v) XLOG("  vec4 @%u = %.6g %.6g %.6g %.6g\n", ofs, v[0], v[1], v[2], v[3]);
            if (g_sharpLogNow && v) XLOG("  sharpening vec4 @%u = %.6g %.6g %.6g %.6g\n", ofs, v[0], v[1], v[2], v[3]);
            else if (UniAllOn() && v) XLOG("  vec4 @%u = %.6g %.6g %.6g %.6g\n", ofs, v[0], v[1], v[2], v[3]);
        }
        void DebugVec4Array(uint32_t ofs, const float* v, int count) {
            if (UniAllOn() && v) for (int i = 0; i < count && i < 4; i++) XLOG("  vec4 @%u[%d] = %.6g %.6g %.6g %.6g\n", ofs, i, v[i * 4], v[i * 4 + 1], v[i * 4 + 2], v[i * 4 + 3]);
            if (g_uniLog && v) for (int i = 0; i < count && i < 8; i++) XLOG("  vec4 @%u[%d] = %.6g %.6g %.6g %.6g\n", ofs, i, v[i * 4], v[i * 4 + 1], v[i * 4 + 2], v[i * 4 + 3]);
        }
        // Reference 48.17
        void DebugTmaaRenderBegin() {
            const int st = g_uniAllState.load();
            if (st == 2 && !g_uniPostOnly) { g_uniAllState.store(0); XLOG("ALL UNIFORMS end (frame %u)\n", s->frames); }
            else if (st == 1) { g_uniAllState.store(2); XLOG("ALL UNIFORMS from TMAA render (frame %u):\n", s->frames); }
            if (g_uniLog) XLOG("tmaa uniforms (frame %u):\n", s->frames + 1);
        }
