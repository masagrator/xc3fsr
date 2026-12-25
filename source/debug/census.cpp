// Reference 40.1
#include "census.hpp"
#include <span>
#include <algorithm>
#include "shaderdump.hpp"
#include "fg.hpp"
#include "gputrace.hpp"
#include "fsr.hpp"
#include "nvnhook.hpp"
#include "nnlibc.hpp"
#include <cstring>
#include <atomic>
#include "lib.hpp"
#include "log.hpp"
#include "game.hpp"
#include "nx/kernel/svc.h"

namespace census {
    namespace {
        constexpr uintptr_t MAIN_TEXT_SIZE = game::MainTextSize;   // Reference 40.2
        constexpr int DEPTH = 5, SLOTS = 512, TOP = 48;
        const char* const kKindNames[D_COUNT] = {"arrays", "elements", "elements_bv", "arrays_inst", "elements_inst", "arrays_ind", "elements_ind"};

        struct Site { uint32_t ret[DEPTH]; uint8_t kind; uint32_t draws; uint64_t instances, count; };
        Site sites[SLOTS];
        int used = 0;
        uint32_t dropped = 0;
        std::atomic<uint32_t> busy{0};   // Reference 40.3
        std::atomic_flag lock = ATOMIC_FLAG_INIT;
        bool enabled = false, walk = true, write = true;
        int period = 120, frames = 0;
        uintptr_t mainStart = 0;


        // Reference 40.4
        constexpr int BLOCKS = 128;
        std::atomic<uintptr_t> blockStart[BLOCKS], blockEnd[BLOCKS];
        std::atomic<int> blockCount{0};

        uintptr_t StackEnd(uintptr_t sp) {
            const int n = blockCount.load(std::memory_order_acquire);
            for (int i = 0; i < n && i < BLOCKS; i++) {
                const uintptr_t start = blockStart[i].load(std::memory_order_acquire);
                if (start && sp >= start && sp < blockEnd[i].load(std::memory_order_relaxed)) return blockEnd[i].load(std::memory_order_relaxed);
            }
            MemoryInfo info{}; u32 page = 0;
            if (R_FAILED(svcQueryMemory(&info, &page, sp)) || !(info.perm & Perm_R)) return 0;
            const int i = blockCount.fetch_add(1, std::memory_order_acq_rel);
            if (i < BLOCKS) {
                blockEnd[i].store(info.addr + info.size, std::memory_order_relaxed);
                blockStart[i].store(info.addr, std::memory_order_release);
            }
            return info.addr + info.size;
        }

        // Reference 40.5
        __attribute__((noinline, optimize("no-omit-frame-pointer"))) void Walk(uint32_t out[DEPTH]) {
            const uintptr_t* fp = reinterpret_cast<const uintptr_t*>(__builtin_frame_address(0));
            const uintptr_t top = StackEnd(reinterpret_cast<uintptr_t>(fp));
            int n = 0;
            for (int i = 0; i < 16 && fp && n < DEPTH; i++) {
                if (reinterpret_cast<uintptr_t>(fp) + 16 > top) break;   // Reference 40.6
                const uintptr_t ret = fp[1];
                if (ret >= mainStart && ret < mainStart + MAIN_TEXT_SIZE) out[n++] = (uint32_t)(ret - mainStart);
                const uintptr_t* next = reinterpret_cast<const uintptr_t*>(fp[0]);
                // Reference 40.7
                if (next <= fp || (reinterpret_cast<uintptr_t>(next) & 15)) break;
                fp = next;
            }
            for (; n < DEPTH; n++) out[n] = 0;
        }

        void Add(int kind, int count, int instances) {
            uint32_t ret[DEPTH] = {};
            if (walk) Walk(ret);
            uint32_t h = (uint32_t)kind * 2654435761u;
            for (int i = 0; i < DEPTH; i++) h = (h ^ ret[i]) * 16777619u;
            // Reference 40.8
            if (lock.test_and_set(std::memory_order_acquire)) { busy.fetch_add(1, std::memory_order_relaxed); return; }
            for (int probe = 0; probe < SLOTS; probe++) {
                Site& s = sites[(h + probe) % SLOTS];
                if (s.draws == 0) {
                    if (used >= SLOTS * 3 / 4) { dropped++; break; }
                    memcpy(s.ret, ret, sizeof(ret)); s.kind = (uint8_t)kind; used++;
                }
                if (s.kind == kind && !memcmp(s.ret, ret, sizeof(ret))) {
                    s.draws++; s.instances += (uint64_t)(instances > 0 ? instances : 1); s.count += (uint64_t)(count > 0 ? count : 0);
                    break;
                }
            }
            lock.clear(std::memory_order_release);
        }

#define XC2_SITE reinterpret_cast<uintptr_t>(__builtin_return_address(0))
        uint32_t skipSites[8] = {};
        int skipCount = 0;
        std::atomic<uint32_t> skipNow{0};   // Reference 40.9
        std::atomic<uint32_t> dumpSite{0};
        inline void DumpAt(NVNcommandBuffer* c, uintptr_t site) {
            uint32_t d = dumpSite.load(std::memory_order_relaxed);
            if (!d || site - mainStart != d || !dumpSite.compare_exchange_strong(d, 0u)) return;
            char prefix[32]; nnlibc::Snprintf(prefix, sizeof(prefix), "site_%06x", d);
            shaderdump::DumpProgram(gputrace::CurrentProgram(c), prefix);
        }
#ifdef XC3FSR_HDR_WATCH
        // Reference 40.10
        uint32_t texIdLo[65536];
        uint32_t watchLo[2] = {}; int watchPar = 0; std::atomic<int> watchFrames{0};
        int pendingWhich = -1; uint32_t pendingBindSite = 0;
        inline void WatchBind(uintptr_t site, NVNshaderStage stage, int index, NVNtextureHandle h) {
            if (watchFrames.load(std::memory_order_relaxed) <= 0) return;
            const uint32_t id = (uint32_t)(h & 0xFFFFF);
            if (id >= 65536 || !texIdLo[id]) return;
            const uint32_t lo = texIdLo[id];
            if (lo != watchLo[0] && lo != watchLo[1]) return;
            if (site < mainStart || site - mainStart >= game::MainTextSize) return;   // Reference 40.11
            const int w = lo == watchLo[0] ? 0 : 1;
            pendingWhich = w | ((int)stage << 4) | (index << 8); pendingBindSite = (uint32_t)(site - mainStart);
            XLOG("hdr watch: bind hdr[%d] (%s) at main + %06x stage %d slot %d\n", w, w == watchPar ? "parity" : "parity ^ 1",
                 (unsigned)(site - mainStart), (int)stage, index);
        }
        inline void WatchDraw(uintptr_t site, int kind) {
            if (pendingWhich < 0) return;
            const int w = pendingWhich & 1;
            XLOG("hdr watch: draw main + %06x (kind %d) reads hdr[%d] = %s (stage %d slot %d, bound at main + %06x)\n", (unsigned)(site - mainStart), kind,
                 w, w == watchPar ? "hdr[parity] (this frame's TMAA out / FSR copy)" : "hdr[parity ^ 1] (last frame's)", (pendingWhich >> 4) & 15, pendingWhich >> 8, pendingBindSite);
            pendingWhich = -1;
        }
#else
        inline void WatchBind(uintptr_t, NVNshaderStage, int, NVNtextureHandle) {}
        inline void WatchDraw(uintptr_t, int) {}
#endif
        inline void LogDraw(uintptr_t site, int n) { WatchDraw(site, n); if (fsr::UniAllOn()) XLOG("  draw main + %06x (%d)\n", (unsigned)(site - mainStart), n); }
        bool skipAll = false;   // Reference 40.12
        inline bool Skip(uintptr_t site) {
            if (skipAll) return std::ranges::contains(std::span(skipSites, (size_t)skipCount), (uint32_t)(site - mainStart));
            const uint32_t s = skipNow.load(std::memory_order_relaxed);
            return s && site - mainStart == s;
        }
        // Reference 40.13
        PFNNVNCOMMANDBUFFERDISPATCHCOMPUTEPROC realDispatch;
        PFNNVNCOMMANDBUFFERDISPATCHCOMPUTEINDIRECTPROC realDispatchInd;
        PFNNVNCOMMANDBUFFERBINDPROGRAMPROC realBindProgram;
        void Dispatch(NVNcommandBuffer* c, int x, int y, int z) { WatchDraw(XC2_SITE, -1); realDispatch(c, x, y, z); gputrace::After(c, gputrace::K_DISPATCH, (uint32_t)x, (uint32_t)(y * z), XC2_SITE); }
        void DispatchInd(NVNcommandBuffer* c, NVNbufferAddress a) { realDispatchInd(c, a); gputrace::After(c, gputrace::K_DISPATCH_IND, 0, 0, XC2_SITE); }
        void BindProgram(NVNcommandBuffer* c, const NVNprogram* p, int stages) { realBindProgram(c, p, stages); if (gputrace::On()) gputrace::BindProgram(c, p); shaderdump::OnBindProgram(p); }
        // Reference 40.14
        constexpr int TEXIDS = 65536;
        uint32_t texIdSize[TEXIDS];   // Reference 40.15
        uint8_t texIdFormat[TEXIDS];
        PFNNVNTEXTUREPOOLREGISTERTEXTUREPROC realRegisterTexture;
        PFNNVNCOMMANDBUFFERBINDTEXTUREPROC realBindTexture;
        PFNNVNCOMMANDBUFFERBINDTEXTURESPROC realBindTextures;
        void RegisterTexture(const NVNtexturePool* pool, int id, const NVNtexture* t, const NVNtextureView* v) {
            realRegisterTexture(pool, id, t, v);
#ifdef XC3FSR_HDR_WATCH
            if (id >= 0 && id < 65536) texIdLo[id] = (uint32_t)(uintptr_t)t;
#endif
            if (t && id >= 0 && id < TEXIDS && nvnhook::ProcsReady()) {
                texIdSize[id] = (uint32_t)nvnhook::nvn.TextureGetWidth(t) | ((uint32_t)nvnhook::nvn.TextureGetHeight(t) << 16);
                texIdFormat[id] = (uint8_t)nvnhook::nvn.TextureGetFormat(t);
            }
        }
        void LogTex(NVNshaderStage stage, int index, NVNtextureHandle h) {
            const uint32_t id = (uint32_t)(h & 0xFFFFF);
            const uint32_t sz = id < TEXIDS ? texIdSize[id] : 0;
            XLOG("  tex stage %d slot %d id %u: %ux%u f%u\n", (int)stage, index, id, sz & 0xFFFF, sz >> 16, id < TEXIDS ? texIdFormat[id] : 0);
        }
        void BindTexture(NVNcommandBuffer* c, NVNshaderStage stage, int index, NVNtextureHandle h) {
            realBindTexture(c, stage, index, h);
            WatchBind(XC2_SITE, stage, index, h);
            if (fsr::UniAllOn()) LogTex(stage, index, h);
        }
        void BindTextures(NVNcommandBuffer* c, NVNshaderStage stage, int first, int count, const NVNtextureHandle* h) {
            realBindTextures(c, stage, first, count, h);
            if (h) for (int i = 0; i < count; i++) WatchBind(XC2_SITE, stage, first + i, h[i]);
            if (fsr::UniAllOn() && h) for (int i = 0; i < count && i < 16; i++) LogTex(stage, first + i, h[i]);
        }
        PFNNVNCOMMANDBUFFERSETVIEWPORTPROC realViewport;
        PFNNVNCOMMANDBUFFERSETVIEWPORTSPROC realViewports;
        PFNNVNCOMMANDBUFFERSETSCISSORPROC realScissor;
        PFNNVNCOMMANDBUFFERSETSCISSORSPROC realScissors;
        void Viewport(NVNcommandBuffer* c, int x, int y, int w, int h) { realViewport(c, x, y, w, h); gputrace::OnViewport(c, x, y, w, h); fsr::ProbeViewport(x, y, w, h); }
        void Viewports(NVNcommandBuffer* c, int first, int count, const float* r) {
            realViewports(c, first, count, r);
            if (first == 0 && count > 0 && r) { gputrace::OnViewport(c, (int)r[0], (int)r[1], (int)r[2], (int)r[3]); fsr::ProbeViewport((int)r[0], (int)r[1], (int)r[2], (int)r[3]); }
        }
        void Scissor(NVNcommandBuffer* c, int x, int y, int w, int h) { realScissor(c, x, y, w, h); gputrace::OnScissor(c, x, y, w, h); }
        void Scissors(NVNcommandBuffer* c, int first, int count, const int* r) {
            realScissors(c, first, count, r);
            if (first == 0 && count > 0 && r) gputrace::OnScissor(c, r[0], r[1], r[2], r[3]);
        }
#undef XC2_SITE
    }

    bool BeforeDraw(NVNcommandBuffer* c, uintptr_t site, DrawKind kind, int count, int instances, bool direct) {
        if (direct) {
            if (Skip(site)) return false;
            DumpAt(c, site);
            LogDraw(site, count);
        } else WatchDraw(site, kind == D_ARRAYS_IND ? -2 : -3);
        if (enabled) Add(kind, count, instances);
        return true;
    }
    void AfterDraw(NVNcommandBuffer* c, uintptr_t site, DrawKind kind, int count, int instances) {
        static constexpr gputrace::Kind kTrace[D_COUNT] = {gputrace::K_ARRAYS, gputrace::K_ELEMENTS, gputrace::K_ELEMENTS_BV,
            gputrace::K_ARRAYS_INST, gputrace::K_ELEMENTS_INST, gputrace::K_ARRAYS_IND, gputrace::K_ELEMENTS_IND};
        gputrace::After(c, kTrace[kind], (uint32_t)count, (uint32_t)instances, site);
        fsr::ProbeAfterDraw(c, site, kTrace[kind]);
    }

    void SetSkipSites(const uint32_t* sites, int count) {
        if (!mainStart) mainStart = game::Main();
        skipCount = count < 8 ? count : 8;
        for (int i = 0; i < skipCount; i++) skipSites[i] = sites[i];
    }
    void SkipAllSites() { skipAll = true; XLOG("debug skip sites: all %d\n", skipCount); }
    void SetDumpSite(uint32_t site) { if (!mainStart) mainStart = game::Main(); dumpSite.store(site); }
    void StepSkipSite() {
        if (!skipCount) return;
        static int at = 0;   // Reference 40.16
        at = (at + 1) % (skipCount + 1);
        skipNow.store(at ? skipSites[at - 1] : 0, std::memory_order_relaxed);
        XLOG("debug skip site: %s%06x (%d of %d)\n", at ? "main + " : "none ", at ? skipSites[at - 1] : 0, at, skipCount);
    }

    void SetEnabled(bool on, bool walkStack, bool writeReport, int f) { enabled = on; walk = walkStack; write = writeReport; period = f > 0 ? f : 120; if (!mainStart) mainStart = game::Main(); }

    void OnFrame() {
        // Reference 40.17
        static char report[TOP * 96 + 256];
        static size_t reportLength = 0, reportSent = 0;
        if (reportSent < reportLength) {
            const char* line = report + reportSent;
            const char* end = static_cast<const char*>(memchr(line, '\n', reportLength - reportSent));
            const size_t len = end ? (size_t)(end - line) + 1 : reportLength - reportSent;
            if (write) xlog::PrintBlock(line, len);   // Reference 40.18
            reportSent += len;
        }
        if (!enabled || ++frames < period) return;
        if (reportSent < reportLength) { frames = period; return; }   // Reference 40.19
        frames = 0;
        if (lock.test_and_set(std::memory_order_acquire)) { frames = period; return; }   // Reference 40.20
        static Site snap[SLOTS];
        memcpy(snap, sites, sizeof(sites));
        memset(sites, 0, sizeof(sites));
        const int sitesUsed = used; const uint32_t lost = dropped;
        used = 0; dropped = 0;
        lock.clear(std::memory_order_release);
        uint32_t total = 0;
        for (const Site& s : snap) total += s.draws;
        const uint32_t skipped = busy.exchange(0, std::memory_order_relaxed);
        size_t n = 0;
        auto add = [&](int w) { if (w > 0) n += ((size_t)w < sizeof(report) - n) ? (size_t)w : sizeof(report) - n - 1; };
        add(nnlibc::Snprintf(report + n, sizeof(report) - n, "draw census (%d frames, %u draws, %u skipped while locked, %d call sites%s): draws/frame instances/frame count/draw kind | return addresses (main + offset, innermost first)\n",
                     period, total, skipped, sitesUsed, lost ? ", table full: some dropped" : ""));
        for (int k = 0; k < TOP; k++) {   // Reference 40.21
            int best = -1;
            for (int i = 0; i < SLOTS; i++) if (snap[i].draws && (best < 0 || snap[i].draws > snap[best].draws)) best = i;
            if (best < 0) break;
            const Site& s = snap[best];
            add(nnlibc::Snprintf(report + n, sizeof(report) - n, "  %7.1f %9.1f %8.1f %-12s | %06x %06x %06x %06x %06x\n", (float)s.draws / period, (float)s.instances / period,
                         s.draws ? (float)s.count / s.draws : 0.0f, kKindNames[s.kind], s.ret[0], s.ret[1], s.ret[2], s.ret[3], s.ret[4]));
            snap[best].draws = 0;
        }
        reportLength = n; reportSent = 0;
    }

    void HdrWatch(const void* hdr0, const void* hdr1, int parity) {   // Reference 40.22
#ifdef XC3FSR_HDR_WATCH
        watchLo[0] = (uint32_t)(uintptr_t)hdr0; watchLo[1] = (uint32_t)(uintptr_t)hdr1; watchPar = parity; pendingWhich = -1;
        watchFrames.store(1);
#endif
    }
    void HdrWatchOff() {
#ifdef XC3FSR_HDR_WATCH
        watchFrames.store(0);
#endif
    }
    PFNNVNGENERICFUNCPTRPROC Wrap(const char* name, PFNNVNGENERICFUNCPTRPROC real) {
#define XC2_WRAP(str, var, type, fn) if (!strcmp(name, str)) { var = reinterpret_cast<type>(real); return reinterpret_cast<PFNNVNGENERICFUNCPTRPROC>(fn); }
        XC2_WRAP("nvnCommandBufferDispatchCompute", realDispatch, PFNNVNCOMMANDBUFFERDISPATCHCOMPUTEPROC, Dispatch)
        XC2_WRAP("nvnCommandBufferDispatchComputeIndirect", realDispatchInd, PFNNVNCOMMANDBUFFERDISPATCHCOMPUTEINDIRECTPROC, DispatchInd)
        XC2_WRAP("nvnCommandBufferBindProgram", realBindProgram, PFNNVNCOMMANDBUFFERBINDPROGRAMPROC, BindProgram)
        XC2_WRAP("nvnTexturePoolRegisterTexture", realRegisterTexture, PFNNVNTEXTUREPOOLREGISTERTEXTUREPROC, RegisterTexture)
        XC2_WRAP("nvnCommandBufferBindTexture", realBindTexture, PFNNVNCOMMANDBUFFERBINDTEXTUREPROC, BindTexture)
        XC2_WRAP("nvnCommandBufferBindTextures", realBindTextures, PFNNVNCOMMANDBUFFERBINDTEXTURESPROC, BindTextures)
        XC2_WRAP("nvnCommandBufferSetViewport", realViewport, PFNNVNCOMMANDBUFFERSETVIEWPORTPROC, Viewport)
        XC2_WRAP("nvnCommandBufferSetViewports", realViewports, PFNNVNCOMMANDBUFFERSETVIEWPORTSPROC, Viewports)
        XC2_WRAP("nvnCommandBufferSetScissor", realScissor, PFNNVNCOMMANDBUFFERSETSCISSORPROC, Scissor)
        XC2_WRAP("nvnCommandBufferSetScissors", realScissors, PFNNVNCOMMANDBUFFERSETSCISSORSPROC, Scissors)
#undef XC2_WRAP
        return real;
    }
}
