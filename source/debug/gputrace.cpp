// Reference 52.1
#include "gputrace.hpp"
#include <atomic>
#include <cstring>
#include "lib.hpp"
#include "log.hpp"
#include "game.hpp"
#include "nvnhook.hpp"
#include "boot.hpp"
#include "fsr.hpp"
#include "menu.hpp"
#include "census.hpp"
#include "nnlibc.hpp"
#include "hid.hpp"
#include "nx/kernel/svc.h"
#include "nn/os/os_thread_api.hpp"

namespace gputrace {
    using nvnhook::nvn;
    namespace {
        constexpr uint32_t SLOTS = 32768;                // Reference 52.2
        constexpr int CMDS = 64;
        const char* const kKindNames[K_COUNT] = {"arrays", "elements", "elements_bv", "arrays_inst", "elements_inst",
                                                 "arrays_ind", "elements_ind", "dispatch", "dispatch_ind", "fsr_pass"};
        struct Rec { NVNcommandBuffer* cmd; const NVNprogram* program; uint32_t seq, site, a, b, present, state; uint8_t kind; };
        // Reference 52.3
        struct State { uint32_t seq; int colorW, colorH, colorFormat, colorCount, depthW, depthH, depthFormat; int vp[4], sc[4]; };
        constexpr uint32_t STATES = 32768;   // Reference 52.4
        State* states = nullptr;                         // Reference 52.5
        std::atomic<uint32_t> stateSeq{1};
        // Reference 52.6
        struct CmdState { std::atomic<NVNcommandBuffer*> cmd; State cur; uint32_t snap; bool dirty; };
        CmdState cmdStates[64];
        CmdState* StateOf(NVNcommandBuffer* cmd) {
            for (CmdState& c : cmdStates) if (c.cmd.load(std::memory_order_relaxed) == cmd) return &c;
            for (CmdState& c : cmdStates) {
                NVNcommandBuffer* expected = nullptr;
                if (c.cmd.compare_exchange_strong(expected, cmd) || expected == cmd) { c.dirty = true; return &c; }
            }
            return nullptr;
        }
        constexpr size_t REPORT_BYTES = SLOTS * 16;
        Rec* recs = nullptr;                             // Reference 52.7
        uint8_t* reportStorage = nullptr;
        NVNmemoryPool pool;
        volatile uint64_t* reports = nullptr;           // Reference 52.8
        NVNbufferAddress reportGpu = 0;
        std::atomic<uint32_t> seq{1};
        bool on = false;
        // Reference 52.9
        std::atomic<bool> frozen{false};
        // Reference 52.10
        std::atomic<uint32_t> keepFrom{0};

        std::atomic<NVNcommandBuffer*> progCmd[CMDS];
        std::atomic<const NVNprogram*> progVal[CMDS];

        const NVNprogram* ProgramOf(NVNcommandBuffer* cmd) {
            for (int i = 0; i < CMDS; i++) if (progCmd[i].load(std::memory_order_relaxed) == cmd) return progVal[i].load(std::memory_order_relaxed);
            return nullptr;
        }

        alignas(16) uint8_t threadStorage[0x1C0];   // Reference 52.11
        nn::os::ThreadType* Thread() { return reinterpret_cast<nn::os::ThreadType*>(threadStorage); }
        alignas(0x1000) uint8_t threadStack[0x4000];

        bool Done(uint32_t i) { return reports[i * 2] != 0 || reports[i * 2 + 1] != 0; }

        void LogRec(const char* what, const Rec& r) {
            const State* st = states && r.state ? &states[r.state % STATES] : nullptr;
            if (st && st->seq != r.state) st = nullptr;   // Reference 52.12
            char extra[160] = "";
            if (st) nnlibc::Snprintf(extra, sizeof(extra), " | color %dx%d f%d (%d) depth %dx%d f%d vp %d,%d %dx%d sc %d,%d %dx%d",
                                     st->colorW, st->colorH, st->colorFormat, st->colorCount, st->depthW, st->depthH, st->depthFormat,
                                     st->vp[0], st->vp[1], st->vp[2], st->vp[3], st->sc[0], st->sc[1], st->sc[2], st->sc[3]);
            XLOG("    %s #%u %s %u x %u | main + %06x | program %p%s\n", what, r.seq, r.kind < K_COUNT ? kKindNames[r.kind] : "?", r.a, r.b, r.site, r.program, extra);
        }

        void Dump(const char* why, uint32_t presents) {
            const uint32_t hi = seq.load();
            const uint32_t lo = hi > SLOTS ? hi - SLOTS + 1 : 1;
            struct Cmd { NVNcommandBuffer* cmd; uint32_t done, pending, lastDone, firstPending; };
            static Cmd cmds[CMDS];
            int n = 0;
            uint32_t totalPending = 0;
            for (uint32_t q = lo; q < hi; q++) {
                const uint32_t i = q % SLOTS;
                const Rec& r = recs[i];
                if (r.seq != q) continue;
                int c = 0;
                while (c < n && cmds[c].cmd != r.cmd) c++;
                if (c == n) { if (n == CMDS) continue; cmds[n++] = {r.cmd, 0, 0, 0, 0}; }
                if (Done(i)) { cmds[c].done++; cmds[c].lastDone = q; }
                else { cmds[c].pending++; totalPending++; if (!cmds[c].firstPending) cmds[c].firstPending = q; }
            }
            XLOG("GPU TRACE (%s): present %u; work #%u..#%u, %u not finished by the GPU%s\n", why, presents, lo, hi - 1, totalPending,
                 totalPending ? "" : " (GPU idle: the stall is on the CPU side)");
            for (int c = 0; c < n; c++) {
                const Cmd& k = cmds[c];
                if (!k.pending) continue;
                XLOG("  command buffer %p: %u finished, %u not\n", k.cmd, k.done, k.pending);
                int shown = 0;
                // Reference 52.13
                uint32_t found[4]; int fc = 0;
                for (uint32_t q = k.lastDone; k.lastDone && q >= lo && q && fc < 4; q--) {
                    const uint32_t i = q % SLOTS;
                    if (recs[i].seq == q && recs[i].cmd == k.cmd && Done(i)) found[fc++] = q;
                }
                for (int j = fc - 1; j >= 0; j--) LogRec("done   ", recs[found[j] % SLOTS]);
                // Reference 52.14
                for (uint32_t q = k.firstPending; q && q < hi && shown < 8; q++) {
                    const uint32_t i = q % SLOTS;
                    if (recs[i].seq != q || recs[i].cmd != k.cmd || Done(i)) continue;
                    LogRec(shown == 0 ? "STUCK  " : "pending", recs[i]);
                    shown++;
                }
            }
            XLOG("GPU TRACE end\n");
            fsr::LogGlibPools("at the dump");
        }

        // Reference 52.15
        void DumpFrame(uint32_t presents) {
            const uint32_t want = presents >= 2 ? presents - 2 : 0;
            const uint32_t hi = seq.load();
            const uint32_t lo = hi > SLOTS ? hi - SLOTS + 1 : 1;
            XLOG("FRAME DUMP: work recorded during present %u (runs of equal work: count x)\n", want);
            const Rec* run = nullptr; uint32_t runCount = 0, lines = 0, total = 0;
            auto same = [](const Rec& x, const Rec& y) {
                if (x.cmd != y.cmd || x.kind != y.kind || x.site != y.site || x.program != y.program) return false;
                if (x.state == y.state) return true;
                const State* a = states && x.state ? &states[x.state % STATES] : nullptr;
                const State* b = states && y.state ? &states[y.state % STATES] : nullptr;
                if (!a || !b) return false;
                return a->colorW == b->colorW && a->colorH == b->colorH && a->colorFormat == b->colorFormat && a->depthW == b->depthW &&
                       a->depthH == b->depthH && !memcmp(a->vp, b->vp, sizeof(a->vp)) && !memcmp(a->sc, b->sc, sizeof(a->sc));
            };
            auto flush = [&]() {
                if (!run) return;
                char what[24]; nnlibc::Snprintf(what, sizeof(what), "%4u x cmd %03x", runCount, (unsigned)(((uintptr_t)run->cmd >> 4) & 0xfff));
                LogRec(what, *run); lines++;
            };
            for (uint32_t q = lo; q < hi && lines < 1500; q++) {
                const Rec& r = recs[q % SLOTS];
                if (r.seq != q || r.present != want) continue;
                total++;
                if (run && same(*run, r)) { runCount++; continue; }
                flush(); run = &r; runCount = 1;
            }
            flush();
            XLOG("FRAME DUMP end: %u draws / dispatches, %u lines\n", total, lines);
        }

        // Reference 52.16
        uint32_t NewestDone(uint32_t hi) {
            const uint32_t lo = hi > SLOTS ? hi - SLOTS + 1 : 1;
            for (uint32_t q = hi - 1; q >= lo && q; q--) {
                const uint32_t i = q % SLOTS;
                if (recs[i].seq == q && Done(i)) return q;
            }
            return 0;
        }

        // Reference 52.17
        std::atomic<uint32_t> dumpFrom{0}, dumpLeft{0};
        void Watchdog(void*) {
            uint32_t last = 0, lastDone = 0;
            int still = 0, gpuStill = 0, presentDumps = 0, gpuDumps = 0, handDumps = 0, tick = 0;
            bool resumed = true, gpuResumed = true, upWas = false, leftWas = false, downWas = false;
            for (;;) {
                svcSleepThread(20'000'000ll);
                const uint32_t p = nvnhook::PresentCount();
                const uint64_t held = menu::RawHeld();
                const bool up = (held & pad::ZL) && (held & pad::ZR) && (held & pad::Up);
                if (up && !upWas && handDumps < 8) { DumpFrame(p); Dump("by hand: ZL + ZR + Up", p); handDumps++; }
                upWas = up;
                if (const uint32_t from = dumpFrom.load()) {   // Reference 52.18
                    if (p >= from + 2) {
                        DumpFrame(from + 2);
                        const uint32_t left = dumpLeft.load();
                        if (left > 1) { dumpLeft.store(left - 1); dumpFrom.store(from + 1); } else { dumpLeft.store(0); dumpFrom.store(0); }
                    }
                }
                const bool left = (held & pad::ZL) && (held & pad::ZR) && (held & pad::Left);
                if (left && !leftWas) census::StepSkipSite();   // Reference 52.19
                leftWas = left;
                const bool down = (held & pad::ZL) && (held & pad::ZR) && (held & pad::Right);   // Reference 52.20
                if (down && !downWas) fsr::RequestSharpLog();
                downWas = down;
                if (p >= 120) {   // Reference 52.21
                    const uint32_t hi = seq.load();
                    const uint32_t done = NewestDone(hi);
                    if (done) keepFrom.store(done, std::memory_order_relaxed);
                    if (++tick % 5 != 0) {}
                    else if (done != lastDone || done + 1 >= hi) { lastDone = done; gpuStill = 0; gpuResumed = true; frozen.store(false); }
                    else if (gpuResumed && gpuDumps < 3) {
                        ++gpuStill;
                        if (gpuStill == 2) frozen.store(true);   // Reference 52.22
                        if (gpuStill == 5) {
                            XLOG("GPU TRACE: newest finished work #%u\n", lastDone);
                            Dump("GPU finished nothing for 0.5 s", p); gpuDumps++; gpuResumed = false;
                        }
                    }
                }
                if (p != last) { last = p; still = 0; resumed = true; continue; }
                if (p < 120 || !resumed || presentDumps >= 3) continue;
                if (++still == 25) { Dump("presents stopped for 0.5 s", p); presentDumps++; resumed = false; }
            }
        }
    }

    bool On() { return on; }
    const NVNprogram* CurrentProgram(NVNcommandBuffer* cmd) { return ProgramOf(cmd); }

    void Init() {
        if (on || !nvnhook::ProcsReady()) return;
        recs = static_cast<Rec*>(boot::GameHeap(sizeof(Rec) * SLOTS, 16));
        states = static_cast<State*>(boot::GameHeap(sizeof(State) * STATES, 16));
        if (states) memset(states, 0, sizeof(State) * STATES);
        reportStorage = static_cast<uint8_t*>(boot::GameHeap(REPORT_BYTES, 0x1000));
        if (!recs || !reportStorage) { XLOG("gpu trace: no memory\n"); return; }
        memset(recs, 0, sizeof(Rec) * SLOTS);
        NVNmemoryPoolBuilder b;
        nvn.MemoryPoolBuilderSetDefaults(&b);
        nvn.MemoryPoolBuilderSetDevice(&b, nvnhook::Device());
        nvn.MemoryPoolBuilderSetFlags(&b, NVN_MEMORY_POOL_FLAGS_CPU_UNCACHED | NVN_MEMORY_POOL_FLAGS_GPU_CACHED);
        nvn.MemoryPoolBuilderSetStorage(&b, reportStorage, REPORT_BYTES);
        if (!nvn.MemoryPoolInitialize(&pool, &b)) { XLOG("gpu trace: memory pool failed\n"); return; }
        reports = reinterpret_cast<volatile uint64_t*>(nvn.MemoryPoolMap(&pool));
        reportGpu = nvn.MemoryPoolGetBufferAddress(&pool);
        if (!reports || !reportGpu) { XLOG("gpu trace: pool not mapped\n"); return; }
        if (R_FAILED(nn::os::CreateThread(Thread(), Watchdog, nullptr, threadStack, sizeof(threadStack), 16, -2))) { XLOG("gpu trace: no watchdog thread\n"); return; }
        nn::os::StartThread(Thread());
        on = true;
        XLOG("gpu trace on: %u report slots\n", SLOTS);
    }

    void After(NVNcommandBuffer* cmd, Kind kind, uint32_t a, uint32_t b, uintptr_t site) {
        if (!on || !cmd || frozen.load(std::memory_order_relaxed)) return;
        const uint32_t keep = keepFrom.load(std::memory_order_relaxed);
        if (keep && seq.load(std::memory_order_relaxed) - keep >= SLOTS - 64) return;   // Reference 52.23
        const uint32_t q = seq.fetch_add(1, std::memory_order_relaxed);
        const uint32_t i = q % SLOTS;
        const uintptr_t m = game::Main();
        Rec& r = recs[i];
        r.cmd = cmd; r.program = ProgramOf(cmd); r.kind = kind; r.a = a; r.b = b; r.state = 0; r.present = nvnhook::PresentCount();
        if (states && kind != K_DISPATCH && kind != K_DISPATCH_IND && kind != K_FSR) {
            if (CmdState* c = StateOf(cmd)) {
                if (c->dirty) {
                    const uint32_t n = stateSeq.fetch_add(1, std::memory_order_relaxed);
                    c->snap = n ? n : stateSeq.fetch_add(1, std::memory_order_relaxed);
                    State& st = states[c->snap % STATES];
                    st = c->cur; st.seq = c->snap;
                    c->dirty = false;
                }
                r.state = c->snap;
            }
        }
        r.site = (site >= m && site < m + game::MainTextSize) ? (uint32_t)(site - m) : 0;
        reports[i * 2] = 0; reports[i * 2 + 1] = 0;
        r.seq = q;
        nvn.CommandBufferReportCounter(cmd, NVN_COUNTER_TYPE_TIMESTAMP, reportGpu + (NVNbufferAddress)i * 16);
    }

    void OnTargets(NVNcommandBuffer* cmd, int count, const NVNtexture* const* colors, const NVNtexture* depth) {
        if (!on) return;
        CmdState* c = StateOf(cmd);
        if (!c) return;
        const NVNtexture* c0 = count > 0 && colors ? colors[0] : nullptr;
        c->cur.colorCount = count;
        c->cur.colorW = c0 ? nvn.TextureGetWidth(c0) : 0; c->cur.colorH = c0 ? nvn.TextureGetHeight(c0) : 0;
        c->cur.colorFormat = c0 ? nvn.TextureGetFormat(c0) : 0;
        c->cur.depthW = depth ? nvn.TextureGetWidth(depth) : 0; c->cur.depthH = depth ? nvn.TextureGetHeight(depth) : 0;
        c->cur.depthFormat = depth ? nvn.TextureGetFormat(depth) : 0;
        c->dirty = true;
    }
    void OnViewport(NVNcommandBuffer* cmd, int x, int y, int w, int h) {
        if (!on) return;
        if (CmdState* c = StateOf(cmd)) { c->cur.vp[0] = x; c->cur.vp[1] = y; c->cur.vp[2] = w; c->cur.vp[3] = h; c->dirty = true; }
    }
    void OnScissor(NVNcommandBuffer* cmd, int x, int y, int w, int h) {
        if (!on) return;
        if (CmdState* c = StateOf(cmd)) { c->cur.sc[0] = x; c->cur.sc[1] = y; c->cur.sc[2] = w; c->cur.sc[3] = h; c->dirty = true; }
    }

    void BindProgram(NVNcommandBuffer* cmd, const NVNprogram* program) {
        for (int i = 0; i < CMDS; i++) {
            NVNcommandBuffer* c = progCmd[i].load(std::memory_order_relaxed);
            if (c == cmd) { progVal[i].store(program, std::memory_order_relaxed); return; }
            if (!c) {
                NVNcommandBuffer* expected = nullptr;
                if (progCmd[i].compare_exchange_strong(expected, cmd) || expected == cmd) { progVal[i].store(program, std::memory_order_relaxed); return; }
            }
        }
    }
    void RequestDumps(uint32_t present, int count) { if (!dumpFrom.load()) { dumpLeft.store((uint32_t)count); dumpFrom.store(present ? present : 1); } }
}
