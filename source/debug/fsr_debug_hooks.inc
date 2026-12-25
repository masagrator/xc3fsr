// Reference 50.1
    HOOK_DEFINE_TRAMPOLINE(HeapAllocate) {
        static void* Callback(const int* handle, size_t size, size_t align, bool flag, const char* name, int extra) {
            void* p = Orig(handle, size, align, flag, name, extra);
            if (p || !cfg.log) return p;
            static std::atomic<int> logged{0};
            if (logged.fetch_add(1) >= 32) return p;
            const int id = handle ? *handle : -1;
            const char* pool = "?";
            for (const game::GlibPool& g : game::kGlibPools) {
                const int* h = *reinterpret_cast<const int* const*>(game::Main() + g.got);
                if (h && *h == id) { pool = g.name; break; }
            }
            XLOG("heap allocation failed: heap %d (%s) size 0x%lx (%lu KB) align 0x%lx name %s\n", id, pool, (unsigned long)size,
                 (unsigned long)(size >> 10), (unsigned long)align, name ? name : "-");
            return p;
        }
    };

    // Reference 50.2
    namespace {
        std::atomic<int> cHeapFails{0};
        std::atomic<bool> cHeapLogging{false};   // Reference 50.3
        void CHeapFailed(const char* what, size_t size, size_t align) {
            if (!cfg.log || cHeapFails.fetch_add(1) >= 32 || cHeapLogging.exchange(true)) return;
            XLOG("C heap: %s of 0x%lx bytes (%lu KB, align 0x%lx) failed\n", what, (unsigned long)size, (unsigned long)(size >> 10), (unsigned long)align);
            cHeapLogging = false;
        }
    }
    HOOK_DEFINE_TRAMPOLINE(CMalloc) {
        static void* Callback(size_t size) { void* p = Orig(size); if (!p && size) CHeapFailed("malloc", size, 0); return p; }
    };
    HOOK_DEFINE_TRAMPOLINE(CCalloc) {
        static void* Callback(size_t n, size_t size) { void* p = Orig(n, size); if (!p && n * size != 0) CHeapFailed("calloc", n * size, 0); return p; }
    };
    HOOK_DEFINE_TRAMPOLINE(CRealloc) {
        static void* Callback(void* old, size_t size) { void* p = Orig(old, size); if (!p && size) CHeapFailed("realloc", size, 0); return p; }
    };
    HOOK_DEFINE_TRAMPOLINE(CAlignedAlloc) {
        static void* Callback(size_t align, size_t size) { void* p = Orig(align, size); if (!p && size) CHeapFailed("aligned_alloc", size, align); return p; }
    };

    // Reference 50.4
    void LogGlibPools(const char* why) {
        if (!cfg.log || !game::Ported(game::MemManager_GetMemoryInfo)) return;
        using GetInfo = bool (*)(const int*, void*);
        const GetInfo getInfo = reinterpret_cast<GetInfo>(game::Main() + game::MemManager_GetMemoryInfo);
        XLOG("GLIB pools (%s): getMemoryInfo raw u64[0..7]\n", why);
        for (const game::GlibPool& g : game::kGlibPools) {
            const int* h = *reinterpret_cast<const int* const*>(game::Main() + g.got);
            alignas(16) uint64_t info[32] = {};
            const bool ok = h && getInfo(h, info);
            XLOG("  %s heap %d %s: %lx %lx %lx %lx %lx %lx %lx %lx\n", g.name, h ? *h : -1, ok ? "ok" : "failed",
                 (unsigned long)info[0], (unsigned long)info[1], (unsigned long)info[2], (unsigned long)info[3],
                 (unsigned long)info[4], (unsigned long)info[5], (unsigned long)info[6], (unsigned long)info[7]);
        }
    }

    void DebugUniformOfs(const char* name, uint32_t block, int ofs) {
        if (g_uniLog) XLOG("  %s: block %u offset %d\n", name ? name : "?", block, ofs);
        if (g_sharpLogNow) XLOG("  sharpening uniform %s: block %u offset %d\n", name ? name : "?", block, ofs);
        else if (UniAllOn()) XLOG("  name %s: block %u offset %d\n", name ? name : "?", block, ofs);
    }
    // Reference 50.5
#define XC2_VEC4_SETTER(Name, tag) \
    HOOK_DEFINE_TRAMPOLINE(Name) { \
        static void Callback(void* self, uint32_t ofs, const float* v) { \
            if (UniAllOn() && v) { const int32_t* iv = reinterpret_cast<const int32_t*>(v); \
                XLOG("  " tag " @%u = %.6g %.6g %.6g %.6g (int %d %d %d %d)\n", ofs, v[0], v[1], v[2], v[3], iv[0], iv[1], iv[2], iv[3]); } \
            Orig(self, ofs, v); \
        } \
    };
    XC2_VEC4_SETTER(SetVec4B, "vec4b")
    XC2_VEC4_SETTER(SetVec4C, "vec4c")
    XC2_VEC4_SETTER(SetVec4D, "vec4d")
#undef XC2_VEC4_SETTER
    HOOK_DEFINE_TRAMPOLINE(SetMat44) {   // Reference 50.6
        static void Callback(void* self, uint32_t ofs, const float* v) {
            if (UniAllOn() && v) for (int i = 0; i < 16; i += 4) XLOG("  mat44 @%u row %d = %.6g %.6g %.6g %.6g\n", ofs, i / 4, v[i], v[i + 1], v[i + 2], v[i + 3]);
            Orig(self, ofs, v);
        }
    };
    HOOK_DEFINE_TRAMPOLINE(SetF32Array) {   // Reference 50.7
        static void Callback(void* self, uint32_t ofs, const float* v, int count) {
            if (UniAllOn() && v) for (int i = 0; i < count && i < 16; i += 4)
                XLOG("  floats @%u[%d..] = %.6g %.6g %.6g %.6g\n", ofs, i, v[i], i + 1 < count ? v[i + 1] : 0.0f, i + 2 < count ? v[i + 2] : 0.0f, i + 3 < count ? v[i + 3] : 0.0f);
            Orig(self, ofs, v, count);
        }
    };

    // Reference 50.8
    void RequestSharpLog() { g_sharpLog.store(2); g_uniAllState.store(1); }
    bool UniAllOn() { return g_uniAllState.load(std::memory_order_relaxed) == 2; }
    // Reference 50.9
    HOOK_DEFINE_TRAMPOLINE(CaptureRender) {
        static void Callback(uint8_t* self) {
            static uint32_t last = 0xFFFFFFFF; static int logged = 0;
            const uint32_t flags = self ? *reinterpret_cast<const uint32_t*>(self + 992) : 0;
            if (flags != last && logged < 200) { logged++; XLOG("capture render (frame %u): flags 0x%x -> \n", s->frames, flags); }
            last = flags;
            Orig(self);
        }
    };
    // Reference 50.10
    HOOK_DEFINE_INLINE(PtlBlurCenter) {
        static void Callback(exl::hook::InlineFloatCtx* ctx) {
            if (!g_1080p || (cfg.debug1080p & 32)) return;
            static int logged = 0; static float lastX = -1, lastY = -1, lastS = -1;
            if (logged < 300 && (ctx->S[11] != lastX || ctx->S[9] != lastY || ctx->S[10] != lastS)) {   // Reference 50.11
                logged++; lastX = ctx->S[11]; lastY = ctx->S[9]; lastS = ctx->S[10];
                XLOG("ptl blur (event %.0f): centre %.1f %.1f -> x1.5, s10 %.3f\n", EventFrame(), ctx->S[11], ctx->S[9], ctx->S[10]);
            }
            ctx->S[11] = ctx->S[11] * 1.5f; ctx->S[9] = ctx->S[9] * 1.5f;
        }
    };

    HOOK_DEFINE_INLINE(CaptureMake) {
        static void Callback(exl::hook::InlineFloatCtx* ctx) {
            static int logged = 0;
            if (logged++ < 50) XLOG("capture buffer made (frame %u): %.0f x %.0f\n", s->frames, ctx->S[0], ctx->S[1]);
        }
    };

    // Reference 50.12
    HOOK_DEFINE_INLINE(LayerFilterParams) {
        static void Callback(exl::hook::InlineFloatCtx* ctx) {
            static float last[5] = {}; static int logged = 0;
            const uint8_t* m = reinterpret_cast<const uint8_t*>(ctx->X[23]);
            const float cur[5] = {ctx->S[0], ctx->S[1], ctx->S[2], ctx->S[4], ctx->S[5]};
            if (logged < 200 && memcmp(cur, last, sizeof(cur)) != 0 && m) {
                logged++; memcpy(last, cur, sizeof(cur));
                const float* f = reinterpret_cast<const float*>(m);
                XLOG("layer filter (frame %u): scale %.4f rect %.2f %.2f %.2f %.2f | screen %.1f x %.1f | target %p vp %.2f %.2f %.2f %.2f\n",
                     s->frames, cur[0], cur[1], cur[2], cur[3], cur[4], f[1328 / 4], f[1332 / 4], *reinterpret_cast<void* const*>(m + 864),
                     f[1292 / 4], f[1296 / 4], f[1300 / 4], f[1304 / 4]);
            }
        }
    };

    // Reference 50.13
    template<int ID> struct LayerSiteBase {
        static inline uint32_t lastFrame = 0;
        static void Hit(uintptr_t site) {
            const uint32_t f = s->frames;
            if (lastFrame == 0 || f > lastFrame + 30) XLOG("layer site %lx active from frame %u\n", (unsigned long)site, f);
            lastFrame = f;
        }
    };
#define XC2_LAYER_SITE(N, OFS) HOOK_DEFINE_INLINE(LayerSite##N) { static void Callback(exl::hook::InlineCtx*) { LayerSiteBase<N>::Hit(OFS); } };
    XC2_LAYER_SITE(0, 0x82E78C) XC2_LAYER_SITE(1, 0x82F284) XC2_LAYER_SITE(2, 0x82F498) XC2_LAYER_SITE(3, 0x82F664)
    XC2_LAYER_SITE(4, 0x832DFC) XC2_LAYER_SITE(5, 0x836604) XC2_LAYER_SITE(6, 0x83666C) XC2_LAYER_SITE(7, 0x8395EC)
    XC2_LAYER_SITE(8, 0x833F30)
#undef XC2_LAYER_SITE

    // Reference 50.14
    HOOK_DEFINE_INLINE(FogSkipTest) {
        static void Callback(exl::hook::InlineCtx* ctx) { if (!cfg.fogDistance) ctx->W[11] = 1; }
    };
    HOOK_DEFINE_INLINE(VolumeOnTest) {
        static void Callback(exl::hook::InlineCtx* ctx) { if (!cfg.fogVolume) ctx->W[8] &= ~1u; }
    };
    HOOK_DEFINE_TRAMPOLINE(CloudRender) {
        static void Callback(void* self, const void* info) { if (cfg.clouds) Orig(self, info); }
    };
    HOOK_DEFINE_TRAMPOLINE(ParticleDraw) {
        static void Callback(void* self, const void* info, int pass, bool flag) { if (cfg.effects) Orig(self, info, pass, flag); }
    };

    void DebugBlurEnd() {
        g_inBlur = false;
            // Reference 50.15
            static float lastZ = 0; static int cuts = 0;
            if (g_blurSet) {
                if (g_blurZ > 0 && lastZ == 0 && cfg.gpuTrace && cfg.log && cuts < 6 && s->frames > 60) {
                    cuts++;
                    XLOG("camera cut? motion blur on (%.4f) at frame %u, present %u: dumps requested\n", g_blurZ, s->frames, nvnhook::PresentCount());
                    gputrace::RequestDumps(nvnhook::PresentCount(), 3);
                    if (cuts <= 3) g_uniAllState.store(1);
                }
                lastZ = g_blurZ;
            }
    }
    HOOK_DEFINE_TRAMPOLINE(TmaaRenderSharpness) {
        static void Callback(void* self, uint32_t type) {
            GameStamp(game::CurrentCommandBuffer(), GT_SHARP_BEGIN);
            g_sharpLogNow = g_sharpLog.load() > 0;
            if (g_sharpLogNow) {
                g_sharpLog.fetch_sub(1);
                XLOG("sharpening pass (frame %u): type %u, color copy out %d\n", s->frames, type, (int)g_drawSkippedNow);
            }
            g_sharpCount.fetch_add(1);
            g_inSharp = true; g_sharpSet = 0;
            Orig(self, type);
            g_inSharp = false;
            ProbeFrameEnd();
            if (g_uniFullPending) {   // Reference 50.16
                g_uniFullPending = false; g_uniPostOnly = true; g_uniAllState.store(2);
                XLOG("ALL UNIFORMS from the end of frame %u (whole next frame):\n", s->frames);
            } else if (g_uniPostOnly && g_uniAllState.load() == 2) { g_uniAllState.store(0); g_uniPostOnly = false; XLOG("ALL UNIFORMS end after the sharpening pass (frame %u)\n", s->frames); }
            if (g_sharpSet && memcmp(g_sharpVals, g_sharpLast, sizeof(g_sharpVals)) != 0) {
                static int logged = 0;
                if (logged++ < 20) {
                    XLOG("sharp uniforms (frame %u, type %u):", s->frames, type);
                    for (int i = 0; i < 8; i++) if (g_sharpSet & (1u << i)) XLOG(" @%d %.6g %.6g %.6g %.6g |", i * 16, g_sharpVals[i][0], g_sharpVals[i][1], g_sharpVals[i][2], g_sharpVals[i][3]);
                    XLOG("\n");
                }
                memcpy(g_sharpLast, g_sharpVals, sizeof(g_sharpVals));
            }
            g_sharpLogNow = false;
            GameStamp(game::CurrentCommandBuffer(), GT_SHARP_END);
        }
    };

    // Reference 50.43
    struct LayerOverride { uint32_t magic, mask; float value[32]; int32_t linkLog, meshLog; };
    volatile LayerOverride g_layerOverride = {0x4C59524Fu, 0, {}, 0, 0};
    // Reference 50.45
    void MeshWinLog(int type, exl::hook::InlineCtx* ctx) {
        if (g_layerOverride.meshLog <= 0) return;
        static uint32_t frame = 0, seen = 0, next = 0;
        const uint32_t now = nvnhook::PresentCount();
        if (now != frame) { frame = now; seen = 0; }
        if (seen++ != next) return;
        next++;
        g_layerOverride.meshLog = g_layerOverride.meshLog - 1;
        if (g_layerOverride.meshLog <= 0) next = 0;
        const uint8_t* o = reinterpret_cast<const uint8_t*>(ctx->X[21]);
        const float* u = reinterpret_cast<const float*>(ctx->X[8]);
        static char line[1600];
        int n = nnlibc::Snprintf(line, sizeof(line), "win%d %p size %u %u |", type, o, *reinterpret_cast<const uint16_t*>(o + 424), *reinterpret_cast<const uint16_t*>(o + 426));
        for (int i = 0; i < 80 && n > 0 && n < (int)sizeof(line) - 16; i++) n += nnlibc::Snprintf(line + n, sizeof(line) - n, " %.4g", u[i]);
        XLOG("%s\n", line);
    }
    HOOK_DEFINE_INLINE(MeshWinHeightEnd) { static void Callback(exl::hook::InlineCtx* ctx) { MeshWinLog(0, ctx); } };
    HOOK_DEFINE_INLINE(MeshWinGaXEnd) { static void Callback(exl::hook::InlineCtx* ctx) { MeshWinLog(1, ctx); } };
    HOOK_DEFINE_INLINE(MeshWinGaYEnd) { static void Callback(exl::hook::InlineCtx* ctx) { MeshWinLog(2, ctx); } };
    // Reference 50.44
    HOOK_DEFINE_INLINE(LayerEndLinkChild) {
        static void Callback(exl::hook::InlineCtx* ctx) {
            if (g_layerOverride.linkLog <= 0) return;
            static uint32_t frame = 0, seen = 0, next = 0;   // Reference 50.46
            const uint32_t now = nvnhook::PresentCount();
            if (now != frame) { frame = now; seen = 0; }
            if (seen++ != next) return;
            next++;
            g_layerOverride.linkLog = g_layerOverride.linkLog - 1;
            if (g_layerOverride.linkLog <= 0) next = 0;
            const uint8_t* child = reinterpret_cast<const uint8_t*>(ctx->X[0]);
            const uint8_t* grp = reinterpret_cast<const uint8_t*>(ctx->X[22]);
            const float* m = *reinterpret_cast<float* const*>(ctx->X[21] + 64);
            const int16_t* r = reinterpret_cast<const int16_t*>(grp + 420);
            XLOG("link: grp %p rect %d %d %d %d | child %p size %u %u | m %.5f %.5f %.5f | %.5f %.5f %.5f\n", grp, r[0], r[1], r[2], r[3], child,
                 *reinterpret_cast<const uint16_t*>(child + 424), *reinterpret_cast<const uint16_t*>(child + 426), m[0], m[1], m[2], m[3], m[4], m[5]);
        }
    };
    HOOK_DEFINE_TRAMPOLINE(LayerBeginShader) {
        static void Callback(uint8_t* shd, const void* info) {
            Orig(shd, info);
            const uint32_t mask = g_layerOverride.mask;
            for (int i = 0; i < 32; i++) if (mask & (1u << i)) *reinterpret_cast<float*>(shd + 1440 + i * 4) = g_layerOverride.value[i];
        }
    };

    void InstallDebugHooks() {
        LayerBeginShader::InstallAtOffset(game::LayerShd_BeginShader);
        LayerEndLinkChild::InstallAtOffset(game::LayerGrp_EndLinkChildCall);
        MeshWinHeightEnd::InstallAtOffset(game::LayerMesh_WinHeightEnd);
        MeshWinGaXEnd::InstallAtOffset(game::LayerMesh_WinGaXEnd);
        MeshWinGaYEnd::InstallAtOffset(game::LayerMesh_WinGaYEnd);
        XLOG("layer override at %p (main %p): mask @+4, floats @+8 for LayerShdManager +1440 + 4 i, link log count @+136, mesh log count @+140\n", (void*)&g_layerOverride, (void*)game::Main());
        TmaaRenderSharpness::InstallAtOffset(game::TMAA_RenderSharpness);
        if (game::Ported(game::FogMan_CalcTbl_SkipTest)) FogSkipTest::InstallAtOffset(game::FogMan_CalcTbl_SkipTest);
        if (game::Ported(game::PostMan_Render_VolumeTest)) VolumeOnTest::InstallAtOffset(game::PostMan_Render_VolumeTest);
        if (game::Ported(game::CloudObjMan_AlphaRender)) CloudRender::InstallAtOffset(game::CloudObjMan_AlphaRender);
        if (game::Ported(game::ParticleManager_Draw)) ParticleDraw::InstallAtOffset(game::ParticleManager_Draw);
        if (game::Ported(game::Heap_Allocate)) HeapAllocate::InstallAtOffset(game::Heap_Allocate);
        CMalloc::InstallAtOffset(game::Main_Malloc);
        CCalloc::InstallAtOffset(game::Main_Calloc);
        CRealloc::InstallAtOffset(game::Main_Realloc);
        CAlignedAlloc::InstallAtOffset(game::Main_AlignedAlloc);
    }
    Diagnostics& Diag() { return g_diag; }
    // Reference 50.19
    void TmaaProbeRecord(game::TMAA* self) {
        if (!game::HasTmaaBloom) return;
        NVNcommandBuffer* cmd = game::CurrentCommandBuffer();
        void* pm = game::PixlMan(self);
        const int par = game::At<int>(game::TmaaParity) & 1;
        const NVNtexture* tex[TP_TEXTURES] = {game::DepthTexture(pm), game::TextureOf(game::GetPixlObj(pm, game::PIXL_DEPTH_OUT)),
                                              game::TextureOf(game::GetPixlObj(pm, game::PIXL_VEL_LEN)),
                                              game::TextureOf(game::GetPixlObj(pm, game::PIXL_BLOOM)),
                                              game::TextureOf(self->bloom[par ^ 1]), game::TextureOf(self->bloom[par]),
                                              game::TextureOf(game::GetPixlObj(pm, game::PIXL_HDR))};
        const game::ViewSizes* v = game::Sizes(self->drMan);
        if (!cmd || !tex[0] || !tex[1] || !v || v->mainW <= 0 || v->mainH <= 0) return;
        uint8_t* cpu = s->dataCpu + s->tpOffset;
        memset(cpu, 0, TP_BYTES);
        nvn.CommandBufferBarrier(cmd, NVN_BARRIER_ORDER_PRIMITIVES_BIT | NVN_BARRIER_ORDER_FRAGMENTS_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT);
        for (int i = 0; i < TP_POINTS; i++) {
            const int x = v->mainW * (2 * (i % 4) + 1) / 8, y = v->mainH * (2 * (i / 4) + 1) / 8;
            for (int t = 0; t < TP_TEXTURES; t++) {
                if (!tex[t]) continue;
                NVNcopyRegion r{x, y, 0, 1, 1, 1};
                nvn.CommandBufferCopyTextureToBuffer(cmd, tex[t], nullptr, &r, s->dataGpu + s->tpOffset + ((size_t)i * TP_TEXTURES + t) * 16, 0);
            }
        }
        nvn.CommandBufferBarrier(cmd, NVN_BARRIER_ORDER_PRIMITIVES_BIT | NVN_BARRIER_ORDER_FRAGMENTS_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT);
        s->tpPendingFrame = s->frames; s->tpW = v->mainW; s->tpH = v->mainH;
        const void* view = game::View(self);
        s->tpNear = view ? game::Field<float>(view, game::View_Near) : 0.0f; s->tpFar = view ? game::Field<float>(view, game::View_Far) : 0.0f;
        XLOG("tmaa probe: depth %p format 0x%x, out13 %p format 0x%x, out17 %p format 0x%x\n", tex[0], nvn.TextureGetFormat(tex[0]),
             tex[1], nvn.TextureGetFormat(tex[1]), tex[2], tex[2] ? nvn.TextureGetFormat(tex[2]) : 0);
    }

    // Reference 50.20
    float SmallFloat(uint32_t bits, int mantissaBits) {
        const uint32_t e = bits >> mantissaBits, m = bits & ((1u << mantissaBits) - 1);
        if (e == 0) return ldexpf((float)m, -14 - mantissaBits);
        return ldexpf(1.0f + (float)m / (float)(1u << mantissaBits), (int)e - 15);
    }
    void R11G11B10(const uint8_t* p, float out[3]) {
        uint32_t v; memcpy(&v, p, 4);
        out[0] = SmallFloat(v & 0x7FF, 6); out[1] = SmallFloat((v >> 11) & 0x7FF, 6); out[2] = SmallFloat(v >> 22, 5);
    }

    void TmaaProbeLog() {
        if (!s->tpPendingFrame || s->frames < s->tpPendingFrame + 4) return;
        const uint8_t* cpu = s->dataCpu + s->tpOffset;
        XLOG("tmaa probe (frame %u, %dx%d, near %.4f far %.1f): x y | depth float (hex) | out13 bytes r g b a | out17 hex\n",
             s->tpPendingFrame, s->tpW, s->tpH, s->tpNear, s->tpFar);
        for (int i = 0; i < TP_POINTS; i++) {
            const uint8_t* d = cpu + (size_t)i * TP_TEXTURES * 16;
            float depth; memcpy(&depth, d, 4);
            uint32_t dbits, v17; memcpy(&dbits, d, 4); memcpy(&v17, d + 32, 4);
            XLOG("  %4d %4d | %.7f (%08x) | %3u %3u %3u %3u | %08x\n", s->tpW * (2 * (i % 4) + 1) / 8, s->tpH * (2 * (i / 4) + 1) / 8,
                 depth, dbits, d[16], d[17], d[18], d[19], v17);
        }
        XLOG("tmaa probe bloom (frame %u): x y | bloom in (6) | bloom history (last frame's out) | bloom out | color in (5)\n", s->tpPendingFrame);
        for (int i = 0; i < TP_POINTS; i++) {
            const uint8_t* d = cpu + (size_t)i * TP_TEXTURES * 16;
            float in[3], hist[3], out[3], col[3];
            R11G11B10(d + 48, in); R11G11B10(d + 64, hist); R11G11B10(d + 80, out); R11G11B10(d + 96, col);
            XLOG("  %4d %4d | %.5f %.5f %.5f | %.5f %.5f %.5f | %.5f %.5f %.5f | %.4f %.4f %.4f\n", s->tpW * (2 * (i % 4) + 1) / 8, s->tpH * (2 * (i / 4) + 1) / 8,
                 in[0], in[1], in[2], hist[0], hist[1], hist[2], out[0], out[1], out[2], col[0], col[1], col[2]);
        }
        s->tpPendingFrame = 0;
    }

    // Reference 50.21
    void BloomProbeRecord(game::TMAA* self) {
        if (!game::HasTmaaBloom) { s->bpCount = 0; return; }
        NVNcommandBuffer* cmd = game::CurrentCommandBuffer();
        const int par = game::At<int>(game::TmaaParity) & 1;
        const NVNtexture* in = game::TextureOf(game::GetPixlObj(game::PixlMan(self), game::PIXL_BLOOM));
        const NVNtexture* hist = game::TextureOf(self->bloom[par ^ 1]);
        const NVNtexture* out = game::TextureOf(self->bloom[par]);
        const game::ViewSizes* v = game::Sizes(self->drMan);
        if (!cmd || !in || !hist || !out || !v || v->mainW <= 0 || v->mainH <= 0) { s->bpCount = 0; return; }
        if (s->bpCount == 0) {
            s->bpFirst = s->frames;
            s->bpX = cfg.probeX >= 0 ? cfg.probeX * v->mainW / 1280 : v->mainW / 2;
            s->bpY = cfg.probeY >= 0 ? cfg.probeY * v->mainH / 720 : v->mainH / 2;
        }
        const int f = s->bpCount;
        nvn.CommandBufferBarrier(cmd, NVN_BARRIER_ORDER_PRIMITIVES_BIT | NVN_BARRIER_ORDER_FRAGMENTS_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT);
        int t = 0;
        auto copy = [&](const NVNtexture* tex, int dx, int dy) {
            int x = s->bpX + dx, y = s->bpY + dy;
            x = x < 0 ? 0 : (x >= v->mainW ? v->mainW - 1 : x); y = y < 0 ? 0 : (y >= v->mainH ? v->mainH - 1 : y);
            NVNcopyRegion r{x, y, 0, 1, 1, 1};
            nvn.CommandBufferCopyTextureToBuffer(cmd, tex, nullptr, &r, s->dataGpu + s->bpOffset + ((size_t)f * BP_TEXELS + t++) * 16, 0);
        };
        for (int dy = -2; dy <= 2; dy++) for (int dx = -2; dx <= 2; dx++) copy(in, dx, dy);
        for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) copy(hist, dx, dy);
        for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) copy(out, dx, dy);
        void* pm = game::PixlMan(self);
        const NVNtexture* colIn = game::TextureOf(game::GetPixlObj(pm, game::PIXL_HDR));
        const NVNtexture* colHist = game::TextureOf(self->hdr[par ^ 1]);
        const NVNtexture* colOut = game::TextureOf(self->hdr[par]);
        const NVNtexture* vel = game::TextureOf(game::GetPixlObj(pm, game::PIXL_VELOCITY));
        for (const NVNtexture* c : {colIn, colHist, colOut})
            for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) { if (c) copy(c, dx, dy); else t++; }
        if (vel) copy(vel, 0, 0); else t++;
        const NVNtexture* depth = game::DepthTexture(pm);
        for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) { if (depth) copy(depth, dx, dy); else t++; }
        const NVNtexture* out13 = game::TextureOf(game::GetPixlObj(pm, game::PIXL_DEPTH_OUT));
        const NVNtexture* out17 = game::TextureOf(game::GetPixlObj(pm, game::PIXL_VEL_LEN));
        if (out13) copy(out13, 0, 0); else t++;
        if (out17) copy(out17, 0, 0); else t++;
        nvn.CommandBufferBarrier(cmd, NVN_BARRIER_ORDER_PRIMITIVES_BIT | NVN_BARRIER_ORDER_FRAGMENTS_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT);
        s->bpExposure[f] = g_tmaaBlmScale;
        s->bpSkipped[f] = g_drawSkippedNow;
        if (++s->bpCount == BP_FRAMES) { s->bpLogAt = s->frames + 4; s->bpCount = 0; }
    }

    void BloomProbeLog() {
        if (!s->bpLogAt || s->frames < s->bpLogAt) return;
        s->bpLogAt = 0;
        const uint8_t* base = s->dataCpu + s->bpOffset;
        XLOG("bloom probe at render (%d, %d) = screenshot (%d, %d), frames %u..%u. Per frame: bloom in 5x5 (rgb, row by row), "
             "last frame's out 3x3, out 3x3; TMAA's color in / history / out 3x3, velocity texel bytes, depth 3x3, depth out (13) bytes, pixel object 17; gBlmParm.x\n", s->bpX, s->bpY, cfg.probeX, cfg.probeY, s->bpFirst, s->bpFirst + BP_FRAMES - 1);
        for (int f = 0; f < BP_FRAMES; f++) {
            const uint8_t* d = base + (size_t)f * BP_TEXELS * 16;
            XLOG(" frame +%d (gBlmParm.x %.4f) %s\n", f, s->bpExposure[f], s->bpSkipped[f] ? "TMAA draw skipped: xc3fsr's bloom" : "TMAA's bloom");
            static const char* const kPart[6] = {"in  ", "hist", "out ", "cin ", "chis", "cout"};
            for (int part = 0; part < 6; part++) {
                const int n = part == 0 ? 5 : 3, first = part == 0 ? 0 : BP_IN + (part - 1) * 9;
                for (int row = 0; row < n; row++) {
                    char line[400]; int len = nnlibc::Snprintf(line, sizeof(line), "  %s", kPart[part]);
                    for (int col = 0; col < n; col++) {
                        float c[3]; R11G11B10(d + (size_t)(first + row * n + col) * 16, c);
                        len += nnlibc::Snprintf(line + len, sizeof(line) - len, " %.5f,%.5f,%.5f", c[0], c[1], c[2]);
                    }
                    XLOG("%s\n", line);
                }
            }
            const uint8_t* vb = d + (size_t)(BP_IN + BP_HIST + BP_OUT + BP_COLOR) * 16;
            XLOG("  vel  %u %u %u %u\n", vb[0], vb[1], vb[2], vb[3]);
            const uint8_t* db = vb + 16;
            char line[400]; int len = nnlibc::Snprintf(line, sizeof(line), "  dep ");
            for (int k = 0; k < BP_DEPTH; k++) { float z; memcpy(&z, db + k * 16, 4); len += nnlibc::Snprintf(line + len, sizeof(line) - len, " %.7f", z); }
            XLOG("%s\n", line);
            const uint8_t* tb = db + BP_DEPTH * 16;
            uint32_t v17; memcpy(&v17, tb + 16, 4);
            XLOG("  out13 %u %u %u %u  out17 %08x\n", tb[0], tb[1], tb[2], tb[3], v17);
        }
    }

    // Reference 50.22
    namespace probe {
        // Reference 50.23
        constexpr int P_SLOTS = 1500;
        constexpr size_t P_BYTES = 160 * 48000, P_ROW_MAX = 1920 * 16, P_STRIDE = P_ROW_MAX;   // Reference 50.24
        struct Meta { uint32_t site, w, h, fmt; int32_t vp[4]; uint64_t tex; uint32_t rowY, colX, bpp, kind; uint32_t ofs, pad; };
        std::atomic<size_t> used{0};
        Meta meta[P_SLOTS];
        int count = 0;
        int state = 0;          // Reference 50.25
        uint32_t mark = 0, eventFrame = 0;
        NVNmemoryPool pool; uint8_t* cpu = nullptr; NVNbufferAddress gpu = 0; bool ready = false, failed = false;
        struct CmdTarget { NVNcommandBuffer* cmd; const NVNtexture* color0; };
        CmdTarget targets[8] = {};
        std::atomic<int> next{0};
        const NVNtexture* TargetOf(NVNcommandBuffer* c) { for (auto& t : targets) if (t.cmd == c) return t.color0; return nullptr; }
        int32_t vp[4] = {};
        int Bpp(int f) {
            static const struct { int lo, hi, bpp; } t[] = {{0x1, 0x4, 1}, {0x5, 0x9, 2}, {0xA, 0xC, 4}, {0xD, 0x10, 2}, {0x11, 0x15, 4},
                {0x16, 0x18, 8}, {0x25, 0x28, 4}, {0x29, 0x2D, 8}, {0x2E, 0x30, 16}, {0x37, 0x38, 4}, {0x3D, 0x40, 4}};
            for (const auto& e : t) if (f >= e.lo && f <= e.hi) return e.bpp;
            return 0;
        }
        bool Ready() {
            if (ready || failed) return ready;
            const size_t bytes = P_BYTES;
            void* mem = GpuMemory(bytes);
            if (!mem || !InitPool(&pool, NVN_MEMORY_POOL_FLAGS_CPU_UNCACHED | NVN_MEMORY_POOL_FLAGS_GPU_CACHED, mem, bytes)) { failed = true; XLOG("row probe: no memory\n"); return false; }
            cpu = (uint8_t*)nvn.MemoryPoolMap(&pool); gpu = nvn.MemoryPoolGetBufferAddress(&pool);
            ready = cpu != nullptr; failed = !ready;
            return ready;
        }
    }
    void ProbeTargets(NVNcommandBuffer* cmd, int count, const NVNtexture* const* colors) {
        if (probe::state != 2) return;
        const NVNtexture* c0 = count > 0 && colors ? colors[0] : nullptr;
        for (auto& t : probe::targets) if (t.cmd == cmd || !t.cmd) { t.cmd = cmd; t.color0 = c0; return; }
    }
    void ProbeViewport(int x, int y, int w, int h) {
        if (probe::state == 2) { probe::vp[0] = x; probe::vp[1] = y; probe::vp[2] = w; probe::vp[3] = h; }
        if (nvnhook::g_rtTrace > 0) {   // Reference 50.47
            static int last[4] = {};
            if (last[0] != x || last[1] != y || last[2] != w || last[3] != h) { XLOG("    viewport %d %d %dx%d\n", x, y, w, h); last[0] = x; last[1] = y; last[2] = w; last[3] = h; }
        }
    }
    // Reference 50.48
    const char* TexLabel(const NVNtexture* t) {
        static char buf[4][16]; static int k = 0;
        if (!t) return "-";
        game::TMAA* self = g_lastTmaaDbg;
        if (self) {
            void* pm = game::PixlMan(self);
            for (int i = 0; i < 20; i++) {
                if (game::TextureOf(game::GetPixlObj(pm, i)) == t) { k = (k + 1) & 3; snprintf(buf[k], 16, "p%d", i); return buf[k]; }
                if (game::TextureOf(game::GetDeactivePixlObj(pm, i)) == t) { k = (k + 1) & 3; snprintf(buf[k], 16, "p%d'", i); return buf[k]; }
            }
            if (game::DepthTexture(pm) == t) return "depth";
            if (game::TextureOf(self->hdr[0]) == t) return "tmaa0";
            if (game::TextureOf(self->hdr[1]) == t) return "tmaa1";
        }
        return "?";
    }
    void ProbeAfterDraw(NVNcommandBuffer* cmd, uintptr_t site, int kind) {
        using namespace probe;
        if (state != 2 || !cmd) return;
        const NVNtexture* color0 = TargetOf(cmd);
        if (!color0) return;
        const int w = nvn.TextureGetWidth(color0), h = nvn.TextureGetHeight(color0), f = nvn.TextureGetFormat(color0), b = Bpp(f);
        if (!b || w < 64 || h < 36 || w > 1920 || h > 1080) return;
        const size_t need = (((size_t)(w + h) * b) + 255) & ~(size_t)255;
        const size_t ofs = used.fetch_add(need);
        if (ofs + need > P_BYTES) return;
        const int slot = next.fetch_add(1);
        if (slot >= P_SLOTS) return;
        Meta& m = meta[slot];
        m.ofs = (uint32_t)ofs; m.pad = 0;
        m.site = (uint32_t)(site - game::Main()); m.w = w; m.h = h; m.fmt = f; memcpy(m.vp, vp, sizeof(vp));
        m.tex = (uint64_t)(uintptr_t)color0; m.rowY = (uint32_t)(h * 5 / 16); m.colX = (uint32_t)(w * 5 / 16); m.bpp = b;
        nvn.CommandBufferBarrier(cmd, NVN_BARRIER_ORDER_FRAGMENTS_BIT);
        NVNcopyRegion row{0, (int)m.rowY, 0, w, 1, 1}, col{(int)m.colX, 0, 0, 1, h, 1};
        nvn.CommandBufferCopyTextureToBuffer(cmd, color0, nullptr, &row, gpu + ofs, 0);
        nvn.CommandBufferCopyTextureToBuffer(cmd, color0, nullptr, &col, gpu + ofs + (size_t)w * b, 0);
        nvn.CommandBufferBarrier(cmd, NVN_BARRIER_ORDER_PRIMITIVES_BIT | NVN_BARRIER_ORDER_FRAGMENTS_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT);
        m.kind = (uint32_t)kind | (uint32_t)((((uintptr_t)cmd >> 4) & 0xFFF) << 8);
    }
    void ProbeFrameEnd() {   // Reference 50.26
        using namespace probe;
        if (state == 1) { if (Ready()) { state = 2; next.store(0); used.store(0); for (auto& t : targets) t = {}; XLOG("row probe: recording (event frame %u)\n", eventFrame); } else state = 0; }
        else if (state == 2) { state = 3; count = next.load() < P_SLOTS ? next.load() : P_SLOTS; mark = nvnhook::PresentCount(); XLOG("row probe: %d draws recorded (%d tried, %lu of %lu bytes)\n", count, next.load(), (unsigned long)used.load(), (unsigned long)P_BYTES); }
    }
    void ProbePoll() {   // Reference 50.27
        using namespace probe;
        if (state != 3 || !nvnhook::FramesDoneSince(mark)) return;
        state = 0;
        char path[96]; nnlibc::Snprintf(path, sizeof(path), XC3FSR_SD_DIR "/dump/rows_%u.bin", eventFrame);
        nn::fs::CreateDirectory(XC3FSR_SD_DIR "/dump");
        const size_t data = used.load() < P_BYTES ? used.load() : P_BYTES;
        const size_t head = 16 + sizeof(Meta) * (size_t)count, bytes = head + data;
        nn::fs::DeleteFile(path);
        nn::fs::FileHandle fh;
        if (R_FAILED(nn::fs::CreateFile(path, (s64)bytes)) || R_FAILED(nn::fs::OpenFile(&fh, path, nn::fs::OpenMode_Write))) { XLOG("row probe: %s not written\n", path); return; }
        uint32_t hdr[4] = {0x32574F52u, (uint32_t)count, (uint32_t)sizeof(Meta), (uint32_t)data};   // Reference 50.28
        nn::fs::WriteFile(fh, 0, hdr, 16, nn::fs::WriteOption::CreateOption(0));
        nn::fs::WriteFile(fh, 16, meta, sizeof(Meta) * (size_t)count, nn::fs::WriteOption::CreateOption(0));
        // Reference 50.29
        static uint8_t slotBuf[P_STRIDE];
        for (size_t at = 0; at < data; at += P_STRIDE) {
            const size_t n = data - at < P_STRIDE ? data - at : P_STRIDE;
            memcpy(slotBuf, cpu + at, n);
            nn::fs::WriteFile(fh, (s64)(head + at), slotBuf, n, nn::fs::WriteOption::CreateOption(at + n >= data ? nn::fs::WriteOptionFlag_Flush : 0));
        }
        nn::fs::CloseFile(fh);
        XLOG("row probe: %s (%d draws)\n", path, count);
    }

    void DebugOnTmaaDrawn() {
        {   // Reference 50.30
            static float prev = -1;
            const float now = EventFrame();
            for (int i = 0; i < 8; i++) {
                const int want = cfg.cutLogFrame[i] < 0 ? -cfg.cutLogFrame[i] : cfg.cutLogFrame[i];   // Reference 50.31
                if (want && prev >= 0 && prev < want && now >= want && now - prev < 60 && g_uniAllState.load() == 0 && !g_uniFullPending) {
                    XLOG("event frame %.0f (wanted %d): uniform log requested (%s)\n", now, want, cfg.cutLogFrame[i] < 0 ? "whole frame" : "post-processing");
                    if (cfg.cutLogFrame[i] < 0) g_uniFullPending = true;   // Reference 50.32
                    else { g_uniPostOnly = true; g_uniAllState.store(1); }
                }
            }
            for (int i = 0; i < 64; i++)   // Reference 50.33
                if (cfg.probeFrame[i] && prev >= 0 && prev < cfg.probeFrame[i] && now >= cfg.probeFrame[i] && now - prev < 60 && probe::state == 0) {
                    probe::state = 1; probe::eventFrame = (uint32_t)now;
                    XLOG("event frame %.0f (wanted %d): row probe armed\n", now, cfg.probeFrame[i]);
                }
            prev = now;
            ProbePoll();
        }
    }
    void DebugTmaaProbes(game::TMAA* self, bool drawSkipped) {
        if (s->deviceReady) {
            TmaaProbeLog();
            BloomProbeLog();
            const bool logFrame = cfg.logEvery > 0 && s->frames % cfg.logEvery == 0;
            if (cfg.bloomProbe) {   // Reference 50.34
                if (!s->bpLogAt && (s->bpCount > 0 || logFrame)) BloomProbeRecord(self);   // Reference 50.35
            } else if (!drawSkipped && logFrame && !s->tpPendingFrame) TmaaProbeRecord(self);
        }
    }
    void DebugTmaaBodyBegin(game::TMAA* self, bool colorCopyOut) {
        {   // Reference 50.36
            static int left = -1;
            if (left <= 0 && cfg.hdrWatch > 0 && s && s->frames % 900 == 450) { left = cfg.hdrWatch; XLOG("hdr watch (frame %u, event %.0f): %d frames (colour copy out %d)\n", s->frames, EventFrame(), left, (int)colorCopyOut); }
            if (left > 0) { left--; XLOG("hdr watch: TMAA frame %u parity %d hdr0 %p hdr1 %p\n", s->frames, game::At<int>(game::TmaaParity) & 1, game::TextureOf(self->hdr[0]), game::TextureOf(self->hdr[1])); census::HdrWatch(game::TextureOf(self->hdr[0]), game::TextureOf(self->hdr[1]), game::At<int>(game::TmaaParity) & 1); if (!left) left = -1; }
            else if (left == -1) { census::HdrWatchOff(); left = 0; XLOG("hdr watch: done\n"); }
        }
        g_diag.tmaaCalls++;
        g_diag.state = "TMAA hook reached";
        // Reference 50.37
        static bool started = false;
        if (!started) {   // Reference 50.38
            started = true;
            LogMemory("first frame");
            if (cfg.gpuTrace && cfg.log) gputrace::Init();
            census::SetEnabled(cfg.drawCensus != 0 && cfg.log != 0, cfg.drawCensus == 1, cfg.censusWrite != 0, cfg.censusFrames);
            census::SetSkipSites(cfg.skipSites, cfg.skipSiteCount);
            for (int k = 0; k < cfg.skipActive && k < cfg.skipSiteCount; k++) census::StepSkipSite();
            if (cfg.skipActive < 0) census::SkipAllSites();   // Reference 50.39
            if (cfg.dumpSite) census::SetDumpSite(cfg.dumpSite);
        }
    }
    uint32_t ConfigFileHash() {   // Reference 50.49
        nn::fs::FileHandle h;
        if (R_FAILED(nn::fs::OpenFile(&h, XC3FSR_SD_DIR "/config.ini", nn::fs::OpenMode_Read))) return 0;
        long size = 0; uint32_t x = 0;
        nn::fs::GetFileSize(&size, h);
        static char buf[CONFIG_MAX_BYTES];
        if (size > 0 && size < (long)CONFIG_MAX_BYTES && R_SUCCEEDED(nn::fs::ReadFile(h, 0, buf, size))) x = ConfigTextHash(buf, size);
        nn::fs::CloseFile(h);
        return x;
    }
    void DebugTmaaFrame() {
        if (s->frames % 180 == 90 && ConfigFileHash() != g_configHash) {   // Reference 50.50
            XLOG("frame %u: config.ini changed, re-read\n", s->frames);
            const float jx = cfg.jitterScaleX, jy = cfg.jitterScaleY;
            const int logOn = cfg.log;
            LoadConfig();
            cfg.log = logOn;
            if (jx != cfg.jitterScaleX || jy != cfg.jitterScaleY) XLOG("frame %u: jitter scale %g %g\n", s->frames, cfg.jitterScaleX, cfg.jitterScaleY);
        }
        if (cfg.logEvery > 0 && s->frames % cfg.logEvery == 0) {   // Reference 50.40
            char when[48]; nnlibc::Snprintf(when, sizeof(when), "frame %u", s->frames);
            LogMemory(when);
            static bool probed = false;
            if (!probed) { probed = true; ProbeReserve(when); }
        }
        census::OnFrame();   // Reference 50.41
                             // Reference 50.42
    }
    const GameTiming& LastGameTiming() { return g_gameTiming; }
    void LogMemoryNow(const char* when) { LogMemory(when); ProbeReserve(when); }
