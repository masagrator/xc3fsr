// Reference 71.1
#include "lib.hpp"
#include "xc3.hpp"
#include "fsr.hpp"
#include "game.hpp"
#include "log.hpp"
#include "nvnhook.hpp"
#include "debug.hpp"
#include <algorithm>

namespace xc3 {
    namespace {
        constexpr uintptr_t SettingsHolder = 0x1BA4CB0;   // Reference 71.2
        constexpr size_t Set_ColReduction = 27078;
        constexpr uintptr_t SettingsLoad = 0xED1FDC;      // Reference 71.3
        constexpr uintptr_t TmaaModeInitSite = 0xF554BC;  // Reference 71.4
        constexpr uintptr_t TmaaModeFrameSite = 0xF55FF0; // Reference 71.5
        constexpr uintptr_t RtSlotPlanCall = 0xF66178;    // Reference 71.6
        constexpr uintptr_t RtHeapSizeSite = 0xE999B0;    // Reference 71.7
        constexpr uintptr_t GfxHeapSizeSite = 0x111A8;    // Reference 71.8
        // Reference 71.9
        uint32_t RtHeapExtraMB = 32, GfxHeapExtraMB = 32;
        int g_planW = 1280, g_planH = 720;
        bool FsrMode() { const fsr::Config& c = fsr::Settings(); return c.mode != fsr::MODE_TMAA && c.mode != fsr::MODE_TMAA_SHARP; }
        void DecidePlan() {
            static bool done = false;
            if (done) return;
            done = true;
            const fsr::Config& c = fsr::Settings();
            const int h = FsrMode() ? std::max(std::clamp(fsr::FsrDocked(std::max(c.dynresDockedMax, c.dynresCutDockedMax)), 360, 1080), std::clamp(std::max(c.dynresHandheldMax, c.dynresCutHandheldMax), 360, 720)) : 1080;
            if (h > 720) { g_planW = 1920; g_planH = 1088; RtHeapExtraMB = GfxHeapExtraMB = 256 + 32; }
            XLOG("render-target plan: base %dx%d (largest render height %d), heaps +%u MB\n", g_planW, g_planH, h, RtHeapExtraMB);
        }
        constexpr uintptr_t PostParm_MainSize = 0xF55B80;
        constexpr size_t PP_ColReduction = 0x2096, PP_TmaaReq = 0x22BC, PP_TmaaCur = 0x22C0;

        uintptr_t Main() { return exl::util::modules::GetTargetStart(); }
        bool CbOff() { return !fsr::CheckerboardBoot(); }   // Reference 71.10

        void ColReductionOff() {
            uint8_t* dm = *reinterpret_cast<uint8_t**>(Main() + SettingsHolder);
            if (!dm) return;
            uint8_t* set = *reinterpret_cast<uint8_t**>(dm + 112);
            if (set && set[Set_ColReduction]) { set[Set_ColReduction] = 0; XLOG("checkerboard off: settings ColReduction -> 0\n"); }
            for (int i = 0; i < 2; i++) {
                uint8_t* p = *reinterpret_cast<uint8_t**>(dm + 0x1A0 + 8 * i);
                if (!p) continue;
                if (p[PP_ColReduction]) { p[PP_ColReduction] = 0; XLOG("checkerboard off: postparm %d ColReduction -> 0\n", i); }
                int* req = reinterpret_cast<int*>(p + PP_TmaaReq); int* cur = reinterpret_cast<int*>(p + PP_TmaaCur);
                if (*req == 3 || *cur == 3) { *req = 0; *cur = 0; XLOG("checkerboard off: postparm %d TMAA mode 3 -> 0\n", i); }
            }
        }

        HOOK_DEFINE_TRAMPOLINE(SettingsLoadHook) {
            static void Callback(uint8_t** holder) {
                Orig(holder);
                uint8_t* set = holder ? *holder : nullptr;
                if (set && CbOff()) { set[Set_ColReduction] = 0; XLOG("checkerboard off: ColReduction -> 0 at settings load\n"); }
            }
        };
        HOOK_DEFINE_INLINE(TmaaModeInit) {
            static void Callback(exl::hook::InlineCtx* ctx) { if (CbOff() && (ctx->X[8] & 0xFFFFFFFF) == 3) ctx->X[8] = 0; }
        };
        HOOK_DEFINE_INLINE(TmaaModeFrame) {
            static void Callback(exl::hook::InlineCtx* ctx) { if (CbOff()) ctx->X[0] = 0; }
        };
        HOOK_DEFINE_INLINE(RtSlotPlan) {
            static void Callback(exl::hook::InlineCtx* ctx) {
                if (!CbOff()) return;
                DecidePlan();
                XLOG("render-target slot plan base %lux%lu -> %dx%d (checkerboard off)\n", (unsigned long)ctx->X[1], (unsigned long)ctx->X[2], g_planW, g_planH);
                ctx->X[1] = g_planW; ctx->X[2] = g_planH;
            }
        };
        HOOK_DEFINE_INLINE(RtHeapSize) {
            static void Callback(exl::hook::InlineCtx* ctx) {
                if (!CbOff()) return;
                DecidePlan();
                const uint64_t size = (ctx->X[10] >> 32) + ((uint64_t)RtHeapExtraMB << 20);
                ctx->X[10] = (ctx->X[10] & 0xFFFFFFFFull) | (size << 32);
                XLOG("render-target heap -> %lu MB\n", (unsigned long)(size >> 20));
            }
        };
        HOOK_DEFINE_INLINE(GfxHeapSize) {
            static void Callback(exl::hook::InlineCtx* ctx) {
                if (!CbOff()) return;
                DecidePlan();
                ctx->X[8] = (ctx->X[8] & 0xFFFFFFFFull) + ((uint64_t)GfxHeapExtraMB << 20);
                XLOG("graphics heap C -> %lu MB\n", (unsigned long)(ctx->X[8] >> 20));
            }
        };

        // Reference 71.11
        void WantedSize(int baseW, int baseH, int* w, int* h) {
            const fsr::Config& cfg = fsr::Settings();
            int hh = baseH;
            if (FsrMode()) {
                void* dm = game::DrManInstance();
                const bool docked = dm ? game::Field<int>(dm, game::DrMan_Docked) != 0 : baseH >= 1080;
                hh = fsr::DrHeight() > 0 ? fsr::DrHeight() : std::clamp(docked ? fsr::FsrDocked(cfg.dynresDockedMax) : cfg.dynresHandheldMax, 360, 1080);
            }
            hh = std::min({hh, baseH, g_planH});
            int ww = (int)((int64_t)baseW * hh / baseH);
            ww = std::min((ww + 7) & ~7, std::min(baseW, g_planW)); hh = std::min((hh + 7) & ~7, std::min(baseH, g_planH));
            *w = ww; *h = hh;
        }
        // Reference 71.12
        HOOK_DEFINE_TRAMPOLINE(MainSize) {
            static void Callback(uint8_t* pp, int* mainW, int* mainH, int* renderW, int* renderH) {
                const int baseW = *mainW, baseH = *mainH;
                Orig(pp, mainW, mainH, renderW, renderH);
                if (!CbOff() || baseH <= 0) return;
                int w, h; WantedSize(baseW, baseH, &w, &h);
                if (w == *mainW && h == *mainH) return;
                XDBG(static int lw = 0, lh = 0, lb = 0; if (w != lw || h != lh || baseH != lb) { lw = w; lh = h; lb = baseH;
                     XLOG("render size: base %dx%d, main %dx%d -> %dx%d\n", baseW, baseH, *mainW, *mainH, w, h); })
                *mainW = w; *mainH = h; *renderW = w; *renderH = h;   // Reference 71.13
            }
        };
        // Reference 71.14
        HOOK_DEFINE_TRAMPOLINE(CalcReduction) {
            static uint64_t Callback(void* pp, void* dr, uint64_t one, uint32_t baseW, uint32_t baseH, uint64_t force) {
                uint64_t r = Orig(pp, dr, one, baseW, baseH, force);
                if (!CbOff() || (r & 1)) return r;
                const game::ViewSizes* v = game::Sizes(game::DrManInstance());
                if (!v || v->mainW <= 0) return r;
                int w, h; WantedSize((int)baseW, (int)baseH, &w, &h);
                if (w == v->mainW && h == v->mainH) return r;
                // Reference 71.15
                uint8_t* p = static_cast<uint8_t*>(pp);
                *reinterpret_cast<int*>(p + 8416) = 1;
                *reinterpret_cast<int16_t*>(p + 8420) = 2;
                return r | 1;
            }
        };
    }

    namespace {
        // Reference 71.16
        constexpr uintptr_t PostTargetsFn = 0xF5A0D8;
        HOOK_DEFINE_TRAMPOLINE(PostTargets) {
            static void Callback(void* a, void* b, float mw, float mh, float rw, float rh) {
                const fsr::Config& cfg = fsr::Settings();
                const bool fsrOn = !game::FsrInFinalPass && CbOff() && cfg.mode != fsr::MODE_TMAA && cfg.mode != fsr::MODE_TMAA_SHARP;
                XLOG("post targets: main %.0fx%.0f render %.0fx%.0f%s\n", (double)mw, (double)mh, (double)rw, (double)rh, fsrOn ? " -> all at main (FSR)" : "");
                if (fsrOn) Orig(a, b, mw, mh, mw, mh); else Orig(a, b, mw, mh, rw, rh);
            }
        };
    }

    void LogEventState(const char* why);
    // Reference 71.17
    namespace {
        constexpr uintptr_t CutsceneByte = 0x1BA2DD8, CutsceneCtor = 0xD15E64, CutsceneDtor = 0xD1608C;
        volatile uint32_t g_cutFrames = 0; volatile bool g_cutPlayer = false;
        HOOK_DEFINE_TRAMPOLINE(CutsceneCtorHook) {
            static void Callback(void* obj, uint8_t* req) {
                Orig(obj, req);
                g_cutPlayer = true; g_cutFrames = 0;
                LogEventState("player created");
                XLOG("cutscene player created (request type %d)\n", req ? *reinterpret_cast<int*>(req + 0x204) : -1);
            }
        };
        HOOK_DEFINE_TRAMPOLINE(CutsceneDtorHook) {
            static void Callback(void* obj) { Orig(obj); g_cutPlayer = false; XLOG("cutscene player destroyed (%u frames)\n", (unsigned)g_cutFrames); }
        };
    }
    // Reference 71.18
    namespace {
        constexpr uintptr_t EtherSite = 0x67360;
        HOOK_DEFINE_INLINE(EtherFix) {
            static void Callback(exl::hook::InlineCtx* ctx) {
                uint8_t* obj = *reinterpret_cast<uint8_t**>(ctx->X[0]);
                if (obj) *reinterpret_cast<float*>(obj + 0x214) = 1.0f / 30.0f;
            }
        };
    }
    // Reference 71.19
    namespace {
        constexpr uintptr_t MainJobWaitYield = 0x1281AC8;
        HOOK_DEFINE_INLINE(MainJobWait) {
            static void Callback(exl::hook::InlineCtx*) { svcSleepThread(50'000); }
        };
    }
    // Reference 71.20
    namespace {
        constexpr uintptr_t EventDispatch = 0x3A47D0;
        HOOK_DEFINE_TRAMPOLINE(EventDispatchHook) {
            static void Callback(void* mgr, uint8_t* req) {
#ifdef XC3FSR_DEBUG
                if (req) {
                    char name[48] = {}; for (int i = 0; i < 47 && req[i] >= 0x20 && req[i] < 0x7F; i++) name[i] = (char)req[i];
                    const uint32_t* d = reinterpret_cast<const uint32_t*>(req + 0x200);
                    XLOG("event request '%s' | +200: %x %x %x %x %x %x %x %x | +240: %x %x %x %x | from 0x%lx\n", name, d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7],
                         d[16], d[17], d[18], d[19], (unsigned long)((uintptr_t)__builtin_return_address(0) - Main()));
                }
#endif
                Orig(mgr, req);
            }
        };
        constexpr uintptr_t EventReport = 0x1B8D838;   // Reference 71.21
    }
    void LogEventState(const char* why) {
        const uint8_t* r = *reinterpret_cast<uint8_t* const*>(Main() + EventReport);
        if (!r) return;
        XLOG("event state (%s): kind %u id %u start %u | +8 %u +9 %u\n", why, *reinterpret_cast<const uint32_t*>(r + 476), *reinterpret_cast<const uint32_t*>(r + 480),
             *reinterpret_cast<const uint32_t*>(r + 484), r[8], r[9]);
    }
    // Reference 71.22
    namespace {
        constexpr uintptr_t EventTypeFn = 0x3FA950;
        void* volatile g_evGame = nullptr;
        HOOK_DEFINE_TRAMPOLINE(EventTypeHook) {
            static uint64_t Callback(void* game, const uint32_t* info) { if (game) g_evGame = game; return Orig(game, info); }
        };
    }
    int CutsceneCategory() {
        if (!CutsceneActive()) return 0;
        const uint8_t* r = *reinterpret_cast<uint8_t* const*>(Main() + EventReport);
        const uint32_t table = r ? *reinterpret_cast<const uint32_t*>(r + 476) : 0, row = r ? *reinterpret_cast<const uint32_t*>(r + 480) : 0;
        if (table < 198 || table > 202 || !row || !g_evGame) return 4;   // Reference 71.23
        struct { uint32_t table; uint16_t row; uint16_t pad; } info{table, (uint16_t)row, 0};
        const int c = (int)(EventTypeHook::Orig(g_evGame, &info.table) & 0xFF);
        static uint32_t lastTable = 0, lastRow = 0;
        if (table != lastTable || row != lastRow) { lastTable = table; lastRow = row; XLOG("event category: table %u row %u -> type %d\n", table, row, c); }
        return c;
    }
    bool CutsceneActive() { return *reinterpret_cast<const uint8_t*>(Main() + CutsceneByte) != 0; }
    float CutsceneFrame() { return CutsceneActive() ? (float)g_cutFrames : -1.0f; }

    void OnBeginSetup() {
        if (CbOff()) ColReductionOff();
        if (CutsceneActive()) { g_cutFrames = g_cutFrames + 1; if (g_cutFrames == 60) LogEventState("cutscene frame 60"); }
    }

    namespace {
        // Reference 71.24
#ifdef XC3FSR_DEBUG
        HOOK_DEFINE_TRAMPOLINE(BlurPassRun) {   // Reference 71.25
            static void Callback(void* self) {
                static uint32_t n = 0;
                if ((n++ % 300) == 0) XLOG("motion blur pass ran (%u times)\n", n);
                Orig(self);
            }
        };
#endif
        constexpr uintptr_t MovieOpenFn = 0x3EE54;
        uint8_t* g_moviePlayer = nullptr;
        HOOK_DEFINE_TRAMPOLINE(MovieOpen) {
            static uint64_t Callback(uint8_t* player, void* a2, const char* path, uint64_t flag) {
                const uint64_t ok = Orig(player, a2, path, flag);
                g_moviePlayer = player;
                XLOG("video open: %s (player %p, ok %d)\n", path ? path : "?", player, (int)(ok & 1));
                return ok;
            }
        };
        HOOK_DEFINE_TRAMPOLINE(BeginSetup) {
            static void Callback(void* drMan) {
                OnBeginSetup();
                XDBG(static bool done = false; if (!done && fsr::TmaaFrames() >= 300 && fsr::Settings().log) { done = true; XLOG("frame trace (TMAA frame %u):\n", fsr::TmaaFrames()); nvnhook::g_rtTrace = 500; })
                Orig(drMan);
            }
        };
    }


    // Reference 71.26
    namespace {
        constexpr uintptr_t RtSlotPlanRet = 0xF6617C;       // Reference 71.27
        constexpr uintptr_t PixlAlloc = 0x128C990;          // Reference 71.28
        constexpr uintptr_t PixlCtor = 0xE9A9A8;            // Reference 71.29
        constexpr uintptr_t PixlSetup = 0xE9AF38;           // Reference 71.30
        constexpr uintptr_t PixlFormats = 0x1BA4E80;        // Reference 71.31
        constexpr uintptr_t GrlibCtx = 0x1B71940;           // Reference 71.32
        constexpr size_t ObjTableSpan = 704;                // Reference 71.33
        uint32_t g_planBytes = 0;
        struct Big { void* obj = nullptr; void* orig = nullptr; int w = 0, h = 0; } g_big[2];   // Reference 71.34
        constexpr int kBigIndex[2] = {14, 1};
        bool g_swapped = false;
        int g_swapOfs[2][8]; int g_swapCount[2] = {};
        uint8_t* g_swapTable = nullptr;

        HOOK_DEFINE_INLINE(RtSlotPlanDone) {
            static void Callback(exl::hook::InlineCtx* ctx) {
                g_planBytes = (uint32_t)(ctx->X[0] & 0xFFFFFFFFu);
                XLOG("render-target slot plan: %u MB\n", g_planBytes >> 20);
            }
        };

        // Reference 71.35
        constexpr uintptr_t SetPostColor = 0xF64BAC;
        HOOK_DEFINE_TRAMPOLINE(PostColor) {
            static void Callback(void* pm, void* obj) {
                if (g_swapped) for (int i = 0; i < 2; i++) if (obj && obj == g_big[i].orig) obj = g_big[i].obj;
                Orig(pm, obj);
            }
        };
        uint8_t* ObjTable(void* pm) { return pm ? *reinterpret_cast<uint8_t**>(static_cast<uint8_t*>(pm) + 5840) : nullptr; }
    }

    // Reference 71.36
    bool PreparePostTargets(void* drMan, int w, int h) {
        if (game::FsrInFinalPass || !drMan || w <= 0 || h <= 0 || !g_planBytes) return false;
        const uint32_t base = *reinterpret_cast<uint32_t*>(*reinterpret_cast<uint8_t**>(Main() + GrlibCtx) + 0x1E10);
        const uint64_t poolBytes = (uint64_t)(0x16200000u + (CbOff() ? (uint64_t)RtHeapExtraMB << 20 : 0));
        for (int i = 0; i < 2; i++) {
            Big& b = g_big[i];
            if (b.obj && b.w == w && b.h == h) continue;
            // Reference 71.37
            const uint32_t slot = (uint32_t)(poolBytes - base - 0x2000000u) + (uint32_t)i * 0x1000000u;
            if ((uint64_t)base + g_planBytes > poolBytes - 0x2000000u) { XLOG("post targets: no room in the render-target pool (base 0x%x plan %u MB)\n", base, g_planBytes >> 20); return false; }
            if (!b.obj) {
                int heap = *reinterpret_cast<int*>(static_cast<uint8_t*>(drMan) + 12);
                b.obj = reinterpret_cast<void* (*)(size_t, int*, void*, void*)>(Main() + PixlAlloc)(952, &heap, nullptr, nullptr);
                if (!b.obj) return false;
                reinterpret_cast<void (*)(void*)>(Main() + PixlCtor)(b.obj);
                *reinterpret_cast<void**>(static_cast<uint8_t*>(b.obj) + 944) = drMan;
            }
            const int fmt = reinterpret_cast<const int*>(Main() + PixlFormats)[kBigIndex[i]];
            reinterpret_cast<void (*)(void*, int, int, int, float, float)>(Main() + PixlSetup)(b.obj, fmt, 1, (int)slot, (float)w, (float)h);
            b.w = w; b.h = h;
            XLOG("post targets: pixl %d at %dx%d (format id %d, slot 0x%x + base 0x%x)\n", kBigIndex[i], w, h, fmt, slot, base);
        }
        return true;
    }
    void* BigPostTarget(int pixlIndex) { for (int i = 0; i < 2; i++) if (kBigIndex[i] == pixlIndex) return g_big[i].obj; return nullptr; }

    // Reference 71.38
    void SwapPostTargets(void* pm, void* orig14, void* orig1) {
        if (g_swapped) return;
        uint8_t* t = ObjTable(pm);
        if (!t || !g_big[0].obj || !g_big[1].obj) return;
        void* orig[2] = {orig14, orig1};
        for (int i = 0; i < 2; i++) {
            g_big[i].orig = orig[i]; g_swapCount[i] = 0;
            for (size_t o = 0; o + 8 <= ObjTableSpan && g_swapCount[i] < 8; o += 8)
                if (*reinterpret_cast<void**>(t + o) == orig[i]) { *reinterpret_cast<void**>(t + o) = g_big[i].obj; g_swapOfs[i][g_swapCount[i]++] = (int)o; }
        }
        g_swapTable = t; g_swapped = true;
        XDBG(static int n = 0; if (n++ < 3) XLOG("post targets swapped: pixl 14 at %d places, pixl 1 at %d places\n", g_swapCount[0], g_swapCount[1]);)
    }
    // Reference 71.39
    void RestorePostTargets() {
        if (!g_swapped) return;
        uint8_t* t = g_swapTable;
        for (int i = 0; i < 2; i++)
            for (size_t o = 0; o + 8 <= ObjTableSpan; o += 8)
                if (*reinterpret_cast<void**>(t + o) == g_big[i].obj) *reinterpret_cast<void**>(t + o) = g_big[i].orig;
        g_swapped = false;
    }
    bool PostTargetsSwapped() { return g_swapped; }

    // Reference 71.40
    namespace {
        constexpr uintptr_t PostChainFn = 0xF64330;         // Reference 71.41
        uint8_t* g_post = nullptr;
        HOOK_DEFINE_TRAMPOLINE(PostChain) {
            static void Callback(uint8_t* post) { g_post = post; Orig(post); }
        };
    }
    bool TmaaDepthNeeded() {
        if (!g_post) return false;
        if (*reinterpret_cast<void* const*>(g_post + 0x60)) return true;
        const uint8_t* dm = *reinterpret_cast<uint8_t* const*>(g_post);
        const uint8_t* pp = dm ? *reinterpret_cast<uint8_t* const*>(dm + 0x1A0 + 8 * *reinterpret_cast<const int*>(dm + 0x4A40)) : nullptr;
        return pp && pp[8343];
    }

    bool CheckerboardOff() { return CbOff(); }

    bool VideoPlaying() {
        const uint8_t* p = g_moviePlayer;
        const bool on = p && *reinterpret_cast<void* const*>(p + 376) != nullptr;
        XDBG({
            static int last = -1; static int lastState = -100;
            const int state = p ? *reinterpret_cast<const int*>(p + 364) : -1;
            if ((int)on != last || state != lastState) {
                XLOG("video: %s (player %p, state %d, +356 %d, +357 %d)\n", on ? "playing" : "none", p, state, p ? (int)(int8_t)p[356] : 0, p ? (int)p[357] : 0);
                last = on; lastState = state;
            }
        })
        return on;
    }

    void Install() {
        SettingsLoadHook::InstallAtOffset(SettingsLoad);
        TmaaModeInit::InstallAtOffset(TmaaModeInitSite);
        TmaaModeFrame::InstallAtOffset(TmaaModeFrameSite);
        RtSlotPlan::InstallAtOffset(RtSlotPlanCall);
        RtHeapSize::InstallAtOffset(RtHeapSizeSite);
        GfxHeapSize::InstallAtOffset(GfxHeapSizeSite);
        MainSize::InstallAtOffset(PostParm_MainSize);
        CalcReduction::InstallAtOffset(0xF556FC);
        BeginSetup::InstallAtOffset(game::DrMan_BeginSetup);
        MovieOpen::InstallAtOffset(MovieOpenFn);
        MainJobWait::InstallAtOffset(MainJobWaitYield);
        XDBG(BlurPassRun::InstallAtOffset(0xF84D84);)
        // Reference 71.42
        RtSlotPlanDone::InstallAtOffset(RtSlotPlanRet);
        PostColor::InstallAtOffset(SetPostColor);
        PostChain::InstallAtOffset(PostChainFn);
        CutsceneCtorHook::InstallAtOffset(CutsceneCtor);
        EtherFix::InstallAtOffset(EtherSite);
        XDBG(EventDispatchHook::InstallAtOffset(EventDispatch);)
        EventTypeHook::InstallAtOffset(EventTypeFn);
        CutsceneDtorHook::InstallAtOffset(CutsceneDtor);
    }
}
