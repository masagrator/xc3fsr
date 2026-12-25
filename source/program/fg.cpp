#include "fg.hpp"
#include <iterator>
#include <span>
#include <algorithm>
#include <atomic>
#include <cstring>
#include "lib.hpp"
#include "nn/os/os_thread_api.hpp"
#include "fg_backend.hpp"
#include "fsr.hpp"
#include "nvnhook.hpp"
#include "log.hpp"
#include "game.hpp"
#include "boot.hpp"
#include "fps.hpp"
#include "menu.hpp"
#include "debug.hpp"
#include "FidelityFX/host/ffx_opticalflow.h"
#include "FidelityFX/host/ffx_frameinterpolation.h"
#include "../ffx/src/components/opticalflow/ffx_opticalflow_private.h"
#include "../ffx/src/components/frameinterpolation/ffx_frameinterpolation_private.h"
namespace nn::os { Result AllocateMemoryBlock(uintptr_t* address, size_t size); }

// Reference 7.1
extern "C" void xc3fsr_call_on_stack(void (*fn)(void*), void* arg, void* stackTop);
asm(R"(
    .pushsection .text.xc3fsr_call_on_stack, "ax", %progbits
    .global xc3fsr_call_on_stack
    .hidden xc3fsr_call_on_stack
    .type xc3fsr_call_on_stack, %function
    .balign 4
xc3fsr_call_on_stack:
    stp x29, x30, [sp, #-16]!
    mov x29, sp
    mov x3, sp
    and x2, x2, #~15
    mov sp, x2
    sub sp, sp, #16
    str x3, [sp]
    mov x16, x0
    mov x0, x1
    blr x16
    ldr x3, [sp]
    mov sp, x3
    ldp x29, x30, [sp], #16
    ret
    .size xc3fsr_call_on_stack, . - xc3fsr_call_on_stack
    .popsection
)");

namespace fg {
    namespace { bool Hd() { return fsr::Settings().output1080p != 0 || game::IsXc3; } }   // Reference 7.176

    using nvnhook::nvn;

    namespace {
        // Reference 7.2
        constexpr size_t TEXTURE_BYTES_720 = 44u << 20, TEXTURE_BYTES_1080 = 64u << 20;
        size_t textureBytes = TEXTURE_BYTES_720;   // Reference 7.3
        constexpr size_t DATA_BYTES = 2u << 20;          // Reference 7.4
        constexpr size_t CODE_BYTES = 2u << 20, CONTROL_BYTES = 256u << 10;
        constexpr size_t STACK_BYTES = 256u << 10;
        constexpr int CMD_SLOTS = 3;                     // Reference 7.5
        // Reference 7.6
        constexpr size_t CMD_BYTES[2] = {256u << 10, 64u << 10}, CTRL_BYTES[2] = {32u << 10, 8u << 10};   // Reference 7.7
        constexpr int MAX_WINDOW_TEXTURES = 8;
        constexpr int MAX_CMDS = 16;
        constexpr int TIMESTAMPS = 4;                    // Reference 7.8

        // Reference 7.9
        uint8_t* textureMemory = nullptr;
        uint8_t* dataMemory = nullptr;
        uint8_t* codeMemory = nullptr;
        uint8_t* controlMemory = nullptr;
        uint8_t* stack = nullptr;
        uint8_t* cmdStorage[CMD_SLOTS][2] = {};
        uint8_t* ctrlStorage[CMD_SLOTS][2] = {};
        // Reference 7.10
        uint8_t* ofStorage = nullptr;
        uint8_t* fiStorage = nullptr;
        bool booted = false;
        FfxOpticalflowContext* ofContext = nullptr;
        FfxFrameInterpolationContext* fiContext = nullptr;

        enum class St { Off, Ready, Failed };
        St state = St::Off;
        FfxInterface iface;
        // Reference 7.11
        constexpr int MAX_GEN = 3;
        int genCount = 1;                      // Reference 7.12
        FfxResourceInternal ofVector, ofScd, hudlessRes, realRes, generatedRes[2][MAX_GEN], realFullRes;
        // Reference 7.13
        int pipeline = 1;
        const NVNtexture* hudless = nullptr;   // Reference 7.14
        const NVNtexture* real = nullptr;      // Reference 7.15
        const NVNtexture* genSets[2][MAX_GEN] = {};   // Reference 7.16
        const NVNtexture* const* gens = genSets[0];   // Reference 7.17
        const NVNtexture* generated = nullptr; // Reference 7.18
                                               // Reference 7.19
        uint64_t lastRealTicks = 0;            // Reference 7.20
        // Reference 7.21
        int displayW = 0, displayH = 0, winW = 0, winH = 0, windowFormat = 0;
        const NVNtexture* realFull = nullptr;   // Reference 7.22

        NVNmemoryPool cmdPool[CMD_SLOTS][2];
        NVNcommandBuffer cmdBuf[CMD_SLOTS][2];
        NVNsync cmdSync[CMD_SLOTS], acquireSync;
        bool submitted[CMD_SLOTS] = {};
        int slot = 0;
        uint8_t* stamps = nullptr;
        NVNbufferAddress stampsGpu = 0;
        float lastGpuUs = 0;
#ifdef XC3FSR_DEBUG
#include "debug/fg_debug_state.inc"
#endif

        NVNtexture* windowTextures[MAX_WINDOW_TEXTURES] = {};
        int windowTextureCount = 0;

        // Reference 7.23
        struct CmdTarget { NVNcommandBuffer* cmd; int window; };
        CmdTarget targets[MAX_CMDS] = {};
        volatile int windowDraws = 0;
        volatile int finalDraw = -1;   // Reference 7.161
        volatile int capturedWindow = -1;       // Reference 7.24
        uint32_t droppedNoFsr = 0;              // Reference 7.25
        // Reference 7.26
        uint32_t frames = 0;
        bool active = false, intervalChanged = false;
        int gameInterval = 2;
        uint64_t frameId = 0;
        bool lastGenerated = false;

        bool InitPool(NVNmemoryPool* pool, int flags, void* storage, size_t bytes);

        // Reference 7.27
        constexpr int MAX_OWN_TEXTURES = 4, GAME_TEXTURES = 2;
        int OWN_TEXTURES = 3;   // Reference 7.28
        NVNmemoryPool ownPool;
        NVNtexture ownTex[MAX_OWN_TEXTURES];
        NVNtexture* ownPtrs[MAX_OWN_TEXTURES] = {};
        size_t ownBytes = 0;                       // Reference 7.29
        size_t ownPoolBytes = 0;
        uint8_t* windowMemory = nullptr;           // Reference 7.152
        // Reference 7.162
        uint8_t* uiMemory = nullptr;
        size_t uiBytes = 0;
        bool uiFull = false;
        NVNmemoryPool uiPool, uiCodePool;
        NVNtexture hudCap[2], genFull[2][MAX_GEN];
        int hudCapTex[2] = {-1, -1}, genFullImg[2][MAX_GEN], genTexId[2][MAX_GEN];
        NVNprogram uiProgram;
        int32_t* uiCb = nullptr;
        NVNbufferAddress uiCbGpu = 0;
        struct WinTexId { const NVNtexture* t; int id; } winTexIds[MAX_WINDOW_TEXTURES] = {};
        int prevIndex = -1;          // Reference 7.163
        bool prevValid = false;
        volatile bool capturedFull = false;
        size_t windowBytes = 0;
        int ownW = 0, ownH = 0, ownFormat = 0, ownFlags = 0, ownTarget = 0;
        const NVNwindowBuilder* ownBuilder = nullptr;
        NVNwindow* volatile ownWindow = nullptr;
        NVNtexture* gameTex[GAME_TEXTURES] = {};
        int gameIndex = 0;                         // Reference 7.30

        // Reference 7.31
        constexpr uint64_t TICK_HZ = 19200000;
        constexpr int JOBS = 4;
        // Reference 7.32
        constexpr size_t PACER_STACK_BYTES = 0x20000;
        alignas(0x1000) uint8_t pacerStackStorage[PACER_STACK_BYTES];
        inline uint64_t Ticks() { uint64_t t; asm volatile("mrs %0, cntpct_el0" : "=r"(t)); return t; }
        struct Job {
            int gameIndex;          // Reference 7.33
            int set;                // Reference 7.34
            bool generate;          // Reference 7.35
            int genFrames;          // Reference 7.36
            // Reference 7.37
            uint8_t gap[MAX_GEN + 1];
            NVNsync ready;          // Reference 7.38
            NVNsync done;           // Reference 7.39
            NVNcopyRegion overlay[3];   // Reference 7.40
            int overlayCount;           // Reference 7.41
            NVNcopyRegion visible;      // Reference 7.42
            bool full;                  // Reference 7.164
        };
        Job jobs[JOBS];
        std::atomic<uint64_t> pushed{0}, sent{0};   // Reference 7.43
        // Reference 7.44
        std::atomic<uint32_t> cutLate{0};          // Reference 7.45
        // Reference 7.46
        std::atomic<uint32_t> stReal{0}, stGen{0}, stGenLate{0}, stRealLate{0}, stPlain{0};
        volatile bool cutSlow = false;
        bool cutProbing = false;
        uint32_t cutWindowStart = 0, cutSlowSince = 0, cutProbeStart = 0, cutProbe = 90;
        uint64_t lastUse[GAME_TEXTURES] = {};      // Reference 7.47
        std::atomic<int> paceInterval{2};          // Reference 7.48
        NVNqueue paceQueue;
        NVNsync paceAcquire;
        // Reference 7.49
        NVNsync uReady;
        bool uPending = false;
        std::atomic_flag paceLock = ATOMIC_FLAG_INIT;   // Reference 7.50
        void Lock() { while (paceLock.test_and_set(std::memory_order_acquire)) svcSleepThread(20'000); }
        void Unlock() { paceLock.clear(std::memory_order_release); }
        bool pacerReady = false, pacerFailed = false;
        alignas(16) uint8_t pacerThreadStorage[0x1C0];   // Reference 7.51
        // Reference 7.52
        constexpr int COPY_SLOTS = 4;
        constexpr size_t COPY_CMD_BYTES = 0x1000, COPY_CTRL_BYTES = 0x400;
        alignas(0x1000) uint8_t copyCmdStorage[COPY_SLOTS * COPY_CMD_BYTES];
        alignas(0x100) uint8_t copyCtrlStorage[COPY_SLOTS][COPY_CTRL_BYTES];
        NVNmemoryPool copyPool;
        NVNcommandBuffer copyBuf[COPY_SLOTS];
        NVNsync copySync[COPY_SLOTS];
        bool copySubmitted[COPY_SLOTS] = {};
        int copySlot = 0;
        // Reference 7.53
        struct Vsync {
            alignas(16) uint8_t event[0x80];   // Reference 7.54
            void* display;
            bool (*timedWait)(void*, int64_t);   // Reference 7.55
            void (*clear)(void*);
            bool ok;
        } vsync{};
        uint64_t period = TICK_HZ / 60;            // Reference 7.56
        uint64_t lastLatch = 0;                    // Reference 7.57
        NVNsync* lastImage = nullptr;              // Reference 7.58

        bool VsyncInit() {
            using Open = uint32_t (*)(void**);
            using Get = uint32_t (*)(void*, void*);
            const auto open = reinterpret_cast<Open>(nvnhook::FindSymbol("_ZN2nn2vi18OpenDefaultDisplayEPPNS0_7DisplayE"));
            const auto get = reinterpret_cast<Get>(nvnhook::FindSymbol("_ZN2nn2vi20GetDisplayVsyncEventEPNS_2os15SystemEventTypeEPNS0_7DisplayE"));
            vsync.timedWait = reinterpret_cast<bool (*)(void*, int64_t)>(nvnhook::FindSymbol("_ZN2nn2os20TimedWaitSystemEventEPNS0_15SystemEventTypeENS_8TimeSpanE"));
            vsync.clear = reinterpret_cast<void (*)(void*)>(nvnhook::FindSymbol("_ZN2nn2os16ClearSystemEventEPNS0_15SystemEventTypeE"));
            if (!open || !get || !vsync.timedWait || !vsync.clear) { XLOG("fg pacer: no vsync event functions in the SDK: refresh times estimated\n"); return false; }
            if (const uint32_t r = open(&vsync.display)) { XLOG("fg pacer: OpenDefaultDisplay failed 0x%x: refresh times estimated\n", r); return false; }
            if (const uint32_t r = get(vsync.event, vsync.display)) { XLOG("fg pacer: GetDisplayVsyncEvent failed 0x%x: refresh times estimated\n", r); return false; }
            vsync.ok = true;
            XLOG("fg pacer: vsync event in use\n");
            return true;
        }

        // Reference 7.59
        uint64_t lastVsync = 0;   // Reference 7.60
        bool WaitVsync() {
            if (!vsync.ok) { svcSleepThread((int64_t)(period * 1000000000ull / TICK_HZ)); return false; }
            const uint64_t asked = Ticks();
            vsync.clear(vsync.event);
            const bool got = vsync.timedWait(vsync.event, 50'000'000);
            const uint64_t v = Ticks();
            // Reference 7.61
            if (got && lastVsync && asked - lastVsync < period / 4) {
                const uint64_t d = v - lastVsync;
                static uint64_t slowSum = 0;   // Reference 7.156
                static int slowRun = 0;
                if (d > period * 5 / 4 && d < TICK_HZ / 25) { slowSum += d; if (++slowRun == 8) { period = slowSum / 8; slowRun = 0; slowSum = 0; } }
                else { slowRun = 0; slowSum = 0; }
                if (d > TICK_HZ / 130 && d < period * 3 / 4) period = d;
                else if (d >= period * 3 / 4 && d <= period * 5 / 4) period = (period * 7 + d) / 8;
            }
            lastVsync = got ? v : 0;
            return got;
        }

        // Reference 7.158
        bool monitorOn = false;
        alignas(16) uint8_t monitorThreadStorage[0x1C0];
        constexpr size_t MONITOR_STACK_BYTES = 0x2000;
        alignas(0x1000) uint8_t monitorStack[MONITOR_STACK_BYTES];
        void Monitor(void*) {
            for (;;) {
                for (int i = 0; i < 64; i++) WaitVsync();
                svcSleepThread(2'000'000'000);
            }
        }

        // Reference 7.62
        void WaitShown() {
            if (!lastImage) return;
            [[maybe_unused]] const uint64_t asked = Ticks();
            nvn.SyncWait(lastImage, ~0ull);
            XDBG(pst.readyMs += (double)(Ticks() - asked) / 19200.0;)
            [[maybe_unused]] const bool got = WaitVsync();
            XDBG(if (!got) pst.noVsync++;)
            const uint64_t v = Ticks();
            lastLatch = v;   // Reference 7.63
        }

        // Reference 7.64
        void WaitGap(int gap) {
            if (!lastLatch || gap <= 1) return;
            const uint64_t target = lastLatch + (uint64_t)(gap - 1) * period;
            [[maybe_unused]] const uint64_t start = Ticks();
            while (Ticks() + period / 4 < target) WaitVsync();
            XDBG(pst.waitMs += (double)(Ticks() - start) / 19200.0;)
        }

        // Reference 7.65
        bool SendImage(const NVNtexture* src, int sw, int sh, NVNsync* waitFor, NVNsync* signal, const NVNcopyRegion* into = nullptr,
                       const NVNtexture* overlaySrc = nullptr, const NVNcopyRegion* overlay = nullptr, int overlayCount = 0) {
            NVNwindow* window = ownWindow;
            if (!window) return false;
            copySlot = (copySlot + 1) % COPY_SLOTS;
            if (copySubmitted[copySlot]) nvn.SyncWait(&copySync[copySlot], ~0ull);
            Lock();
            int slotIndex = -1;
            if (nvn.WindowAcquireTexture(window, &paceAcquire, &slotIndex) != NVN_WINDOW_ACQUIRE_TEXTURE_RESULT_SUCCESS || slotIndex < 0 || slotIndex >= OWN_TEXTURES) {
                Unlock();
                XDBG(static int logged = 0; if (logged++ < 4) XLOG("fg pacer: window acquire failed (%d)\n", slotIndex);)
                if (signal) { Lock(); nvn.QueueFenceSync(&paceQueue, signal, NVN_SYNC_CONDITION_ALL_GPU_COMMANDS_COMPLETE, 0); nvn.QueueFlush(&paceQueue); Unlock(); }
                return false;
            }
            nvn.QueueWaitSync(&paceQueue, &paceAcquire);
            if (waitFor) nvn.QueueWaitSync(&paceQueue, waitFor);
            NVNcommandBuffer* cb = &copyBuf[copySlot];
            nvn.CommandBufferAddCommandMemory(cb, &copyPool, (ptrdiff_t)(copySlot * COPY_CMD_BYTES), COPY_CMD_BYTES);
            nvn.CommandBufferAddControlMemory(cb, copyCtrlStorage[copySlot], COPY_CTRL_BYTES);
            nvn.CommandBufferBeginRecording(cb);
            nvn.CommandBufferBarrier(cb, NVN_BARRIER_ORDER_FRAGMENTS_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT);
            const NVNcopyRegion from{0, 0, 0, sw, sh, 1}, to = into ? *into : NVNcopyRegion{0, 0, 0, ownW, ownH, 1};
            const int scaled = (sw == to.width && sh == to.height) ? 0 : (NVN_COPY_FLAGS_ENGINE_2D_BIT | NVN_COPY_FLAGS_LINEAR_FILTER_BIT);
            nvn.CommandBufferCopyTextureToTexture(cb, src, nullptr, &from, ownPtrs[slotIndex], nullptr, &to, scaled);
            if (overlayCount > 0) nvn.CommandBufferBarrier(cb, NVN_BARRIER_ORDER_PRIMITIVES_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT);
            for (int i = 0; i < overlayCount; i++)   // Reference 7.66
                nvn.CommandBufferCopyTextureToTexture(cb, overlaySrc, nullptr, &overlay[i], ownPtrs[slotIndex], nullptr, &overlay[i], 0);
            nvn.CommandBufferBarrier(cb, NVN_BARRIER_ORDER_PRIMITIVES_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT);
            const NVNcommandHandle handle = nvn.CommandBufferEndRecording(cb);
            nvn.QueueSubmitCommands(&paceQueue, 1, &handle);
            nvn.QueueFenceSync(&paceQueue, &copySync[copySlot], NVN_SYNC_CONDITION_ALL_GPU_COMMANDS_COMPLETE, 0);
            copySubmitted[copySlot] = true;
            if (signal) nvn.QueueFenceSync(&paceQueue, signal, NVN_SYNC_CONDITION_ALL_GPU_COMMANDS_COMPLETE, 0);
            nvn.QueuePresentTexture(&paceQueue, window, slotIndex);
            nvn.QueueFlush(&paceQueue);
            Unlock();
            lastImage = &copySync[copySlot];
            return true;
        }

        void Pacer(void*) {
            for (;;) {
                const uint64_t n = sent.load(std::memory_order_acquire);
                if (n == pushed.load(std::memory_order_acquire)) {
                    static uint64_t lastMeasure = 0;   // Reference 7.157
                    static int measured = 0;
                    const uint64_t now = Ticks();
                    if (vsync.ok && lastVsync && now - lastVsync < period / 8 && now - lastMeasure > (measured < 16 ? TICK_HZ / 4 : TICK_HZ * 5)) {
                        lastMeasure = now; measured++; WaitVsync(); continue;
                    }
                    svcSleepThread(200'000);
                    continue;
                }
                Job& j = jobs[n % JOBS];
                if (j.generate) {
                    uint64_t shown = lastLatch;
                    for (int k = 0; k < j.genFrames; k++) {   // Reference 7.67
                        WaitGap(j.gap[k]);
                        const uint64_t before = lastLatch;
                        XDBG(if (DebugSendTest(j, k)) {} else)   // Reference 7.68
                        if (j.full) SendImage(&genFull[j.set][k], j.visible.width, j.visible.height, k == 0 ? &j.ready : nullptr, nullptr, &j.visible, gameTex[j.gameIndex], j.overlay, j.overlayCount);   // Reference 7.165
                        else SendImage(genSets[j.set][k], displayW, displayH, k == 0 ? &j.ready : nullptr, nullptr, &j.visible, gameTex[j.gameIndex], j.overlay, j.overlayCount);
                        nvnhook::ReportShown(&paceQueue, ownWindow);   // Reference 7.69
                        WaitShown();
                        if (before && lastLatch - before > period * j.gap[k] + period / 2) { XDBG(pst.genLate++;) stGenLate.fetch_add(1, std::memory_order_relaxed); }
                        shown = lastLatch;
                    }
                    WaitGap(j.gap[j.genFrames]);
                    SendImage(gameTex[j.gameIndex], ownW, ownH, nullptr, &j.done);   // Reference 7.70
                    sent.store(n + 1, std::memory_order_release);
                    WaitShown();
                    if (lastLatch - shown > period * j.gap[j.genFrames] + period / 2) {
                        XDBG(pst.realLate++;) cutLate.fetch_add(1, std::memory_order_relaxed); stRealLate.fetch_add(1, std::memory_order_relaxed);
                    }
                    XDBG(pst.generated += (uint32_t)j.genFrames;)
                    stReal.fetch_add(1, std::memory_order_relaxed); stGen.fetch_add((uint32_t)j.genFrames, std::memory_order_relaxed);
                } else {   // Reference 7.71
                    stPlain.fetch_add(1, std::memory_order_relaxed);
                    WaitGap(paceInterval.load(std::memory_order_relaxed));
                    SendImage(gameTex[j.gameIndex], ownW, ownH, &j.ready, &j.done);
                    sent.store(n + 1, std::memory_order_release);
                    WaitShown();
                }
                XDBG(DebugPaceStats();)   // Reference 7.72
            }
        }

        bool PacerStart(size_t queueBytes, uint8_t* queueMemory, uint8_t* pacerStack) {
            NVNdevice* device = nvnhook::Device();
            NVNqueueBuilder qb;
            nvn.QueueBuilderSetDevice(&qb, device);
            nvn.QueueBuilderSetDefaults(&qb);
            nvn.QueueBuilderSetQueueMemory(&qb, queueMemory, queueBytes);
            if (!nvn.QueueInitialize(&paceQueue, &qb)) { XLOG("fg pacer: queue failed\n"); return false; }
            if (!nvn.SyncInitialize(&paceAcquire, device) || !nvn.SyncInitialize(&uReady, device)) return false;
            for (Job& j : jobs) if (!nvn.SyncInitialize(&j.ready, device) || !nvn.SyncInitialize(&j.done, device)) return false;
            if (!InitPool(&copyPool, NVN_MEMORY_POOL_FLAGS_CPU_UNCACHED | NVN_MEMORY_POOL_FLAGS_GPU_CACHED, copyCmdStorage, sizeof(copyCmdStorage))) return false;
            for (int i = 0; i < COPY_SLOTS; i++)
                if (!nvn.CommandBufferInitialize(&copyBuf[i], device) || !nvn.SyncInitialize(&copySync[i], device)) return false;
            VsyncInit();
            auto* thread = reinterpret_cast<nn::os::ThreadType*>(pacerThreadStorage);
            if (R_FAILED(nn::os::CreateThread(thread, Pacer, nullptr, pacerStack, PACER_STACK_BYTES, 10, -2))) { XLOG("fg pacer: no thread\n"); return false; }
            nn::os::StartThread(thread);
            XLOG("fg pacer: running (queue memory 0x%lx)\n", (unsigned long)queueBytes);
            return true;
        }

        int WindowIndex(const NVNtexture* t) {
            const std::span shown(windowTextures, (size_t)windowTextureCount);
            const auto it = std::ranges::find(shown, t);
            return it != shown.end() ? (int)(it - shown.begin()) : -1;
        }

        CmdTarget* Target(NVNcommandBuffer* cmd) {
            if (const auto t = std::ranges::find(targets, cmd, &CmdTarget::cmd); t != std::end(targets)) return t;
            if (const auto t = std::ranges::find(targets, nullptr, &CmdTarget::cmd); t != std::end(targets)) { t->cmd = cmd; t->window = -1; return t; }
            return &targets[(uintptr_t)cmd / 8 % MAX_CMDS];
        }

        bool InitPool(NVNmemoryPool* pool, int flags, void* storage, size_t bytes) {
            NVNmemoryPoolBuilder b;
            nvn.MemoryPoolBuilderSetDefaults(&b);
            nvn.MemoryPoolBuilderSetDevice(&b, nvnhook::Device());
            nvn.MemoryPoolBuilderSetFlags(&b, flags);
            nvn.MemoryPoolBuilderSetStorage(&b, storage, bytes);
            return nvn.MemoryPoolInitialize(pool, &b);
        }

        FfxErrorCode CreateTexture(int w, int h, FfxSurfaceFormat format, const wchar_t* name, FfxResourceInternal* out) {
            FfxCreateResourceDescription d{};
            d.heapType = FFX_HEAP_TYPE_DEFAULT;
            d.resourceDescription = {FFX_RESOURCE_TYPE_TEXTURE2D, format, {(uint32_t)w}, {(uint32_t)h}, {1}, 1, FFX_RESOURCE_FLAGS_NONE, FFX_RESOURCE_USAGE_UAV};
            d.initialState = FFX_RESOURCE_STATE_UNORDERED_ACCESS;
            d.name = name;
            d.initData = {FFX_RESOURCE_INIT_DATA_TYPE_UNINITIALIZED};
            return iface.fpCreateResource(&iface, &d, 0, out);
        }

        // Reference 7.73
        struct InitJob { int maxRenderW, maxRenderH; FfxErrorCode result; const char* step; };

        void InitOnStack(void* p) {
            InitJob& j = *static_cast<InitJob*>(p);
            FfxOpticalflowContextDescription od{};
            od.backendInterface = iface;
            od.resolution = {(uint32_t)displayW, (uint32_t)displayH};
            j.step = "optical flow context";
            if ((j.result = ffxOpticalflowContextCreate(ofContext, &od)) != FFX_OK) return;
            FfxOpticalflowSharedResourceDescriptions shared{};
            j.step = "optical flow shared resources";
            if ((j.result = ffxOpticalflowGetSharedResourceDescriptions(ofContext, &shared)) != FFX_OK) return;
            if ((j.result = iface.fpCreateResource(&iface, &shared.opticalFlowVector, 0, &ofVector)) != FFX_OK) return;
            if ((j.result = iface.fpCreateResource(&iface, &shared.opticalFlowSCD, 0, &ofScd)) != FFX_OK) return;
            FfxFrameInterpolationContextDescription fd{};
            fd.flags = 0;   // Reference 7.74
            fd.maxRenderSize = {(uint32_t)j.maxRenderW, (uint32_t)j.maxRenderH};
            fd.displaySize = {(uint32_t)displayW, (uint32_t)displayH};
            fd.backBufferFormat = backend::FormatOf(windowFormat);
            fd.previousInterpolationSourceFormat = fd.backBufferFormat;   // Reference 7.75
            fd.backendInterface = iface;
            j.step = "frame interpolation context";
            if ((j.result = ffxFrameInterpolationContextCreate(fiContext, &fd)) != FFX_OK) return;
            j.step = "HUD-less / real frame textures";
            if ((j.result = CreateTexture(displayW, displayH, fd.backBufferFormat, L"xc3fsr_hudless", &hudlessRes)) != FFX_OK) return;
            if ((j.result = CreateTexture(displayW, displayH, fd.backBufferFormat, L"xc3fsr_real", &realRes)) != FFX_OK) return;
            static const wchar_t* const kGenNames[MAX_GEN] = {L"xc3fsr_generated", L"xc3fsr_generated2", L"xc3fsr_generated3"};
            static const wchar_t* const kGenNamesB[MAX_GEN] = {L"xc3fsr_generated_b", L"xc3fsr_generated2_b", L"xc3fsr_generated3_b"};
            for (int set = 0; set < pipeline; set++)
                for (int k = 0; k < genCount; k++)
                    if ((j.result = CreateTexture(displayW, displayH, fd.backBufferFormat, set ? kGenNamesB[k] : kGenNames[k], &generatedRes[set][k])) != FFX_OK) return;
            realFullRes = realRes;
            // Reference 7.76
            if (!ownWindow && (displayW != winW || displayH != winH))
                j.result = CreateTexture(winW, winH, fd.backBufferFormat, L"xc3fsr_real_full", &realFullRes);
        }

        struct FrameJob {
            FfxOpticalflowDispatchDescription of;
            FfxFrameInterpolationDispatchDescription fi;
            NVNcommandBuffer* cmd;
            FfxErrorCode ofResult, fiResult;
            int count;                    // Reference 7.77
            float times[MAX_GEN];         // Reference 7.78
            FfxResource outputs[MAX_GEN];
        };

        // Reference 7.79
        void FrameOnStack(void* p) {
            FrameJob& j = *static_cast<FrameJob*>(p);
            backend::SetHalfTime(false);   // Reference 7.80
            j.ofResult = ffxOpticalflowContextDispatch(ofContext, &j.of);
            nvn.CommandBufferReportCounter(j.cmd, NVN_COUNTER_TYPE_TIMESTAMP, stampsGpu + (size_t)slot * TIMESTAMPS * 16 + 16);
            j.fiResult = FFX_OK;
            for (int k = 0; k < j.count && j.fiResult == FFX_OK; k++) {
                j.fi.output = j.outputs[k];
                j.fi.xc3fsrTime = j.count == 1 ? 0.0f : j.times[k];   // Reference 7.81
                j.fi.xc3fsrKeepPreviousSource = k < j.count - 1;
                // Reference 7.82
                backend::SetHalfTime(j.fi.xc3fsrTime == 0.0f || j.fi.xc3fsrTime == 0.5f);
                j.fiResult = ffxFrameInterpolationDispatch(fiContext, &j.fi);
                backend::SetHalfTime(false);
            }
        }

        void MemoryCallback(NVNcommandBuffer* cb, NVNcommandBufferMemoryEvent event, size_t minSize, void*);

        // Reference 7.167
        constexpr uint32_t Fnv(const char* t) { uint32_t h = 0x811C9DC5u; for (; *t; t++) h = (h ^ (uint8_t)*t) * 0x01000193u; return h; }
        constexpr uint32_t UI_CODE_BYTES = 1024, UI_CODE_CRC = 0xc9a78836u, UI_CONTROL_BYTES = 2120, UI_CONTROL_CRC = 0x447e4246u;
        bool UiFullInit() {
            if (!uiMemory) return false;
            NVNdevice* device = nvnhook::Device();
            uint8_t* code = codeMemory + backend::ShaderCodeBytes();
            uint8_t* control = controlMemory + ((backend::ShaderControlBytes() + 0xFF) & ~(size_t)0xFF);
            if (backend::ShaderCodeBytes() + 0x1000 > CODE_BYTES || (size_t)(control - controlMemory) + UI_CONTROL_BYTES > CONTROL_BYTES) { XLOG("fg: full-size UI: no shader memory\n"); return false; }
            if (!fsr::LoadShader(Fnv("fg/xc1fsr_ui_full.code.bin"), code, UI_CODE_BYTES, UI_CODE_CRC XDBG(, "fg/xc1fsr_ui_full", ".code.bin")) ||
                !fsr::LoadShader(Fnv("fg/xc1fsr_ui_full.control.bin"), control, UI_CONTROL_BYTES, UI_CONTROL_CRC XDBG(, "fg/xc1fsr_ui_full", ".control.bin"))) {
                XLOG("fg: full-size UI: shader missing or from another version\n"); return false;
            }
            NVNmemoryPoolBuilder b;
            nvn.MemoryPoolBuilderSetDefaults(&b);
            nvn.MemoryPoolBuilderSetDevice(&b, device);
            nvn.MemoryPoolBuilderSetFlags(&b, NVN_MEMORY_POOL_FLAGS_CPU_UNCACHED | NVN_MEMORY_POOL_FLAGS_GPU_CACHED | NVN_MEMORY_POOL_FLAGS_SHADER_CODE);
            nvn.MemoryPoolBuilderSetStorage(&b, code, 0x1000);
            if (!nvn.MemoryPoolInitialize(&uiCodePool, &b)) { XLOG("fg: full-size UI: shader pool failed\n"); return false; }
            NVNshaderData stage{nvn.MemoryPoolGetBufferAddress(&uiCodePool), control};
            if (!nvn.ProgramInitialize(&uiProgram, device) || !nvn.ProgramSetShaders(&uiProgram, 1, &stage)) { XLOG("fg: full-size UI: program failed\n"); return false; }
            if (!InitPool(&uiPool, NVN_MEMORY_POOL_FLAGS_CPU_NO_ACCESS | NVN_MEMORY_POOL_FLAGS_GPU_CACHED, uiMemory, uiBytes)) { XLOG("fg: full-size UI: memory pool failed\n"); return false; }
            size_t at = 0;
            auto make = [&](NVNtexture* t, int flags) -> bool {
                NVNtextureBuilder tb;
                nvn.TextureBuilderSetDefaults(&tb);
                nvn.TextureBuilderSetDevice(&tb, device);
                nvn.TextureBuilderSetFlags(&tb, flags);
                nvn.TextureBuilderSetTarget(&tb, NVN_TEXTURE_TARGET_2D);
                nvn.TextureBuilderSetFormat(&tb, (NVNformat)windowFormat);
                nvn.TextureBuilderSetSize2D(&tb, winW, winH);
                size_t align = nvn.TextureBuilderGetStorageAlignment(&tb);
                if (!align) align = 0x1000;
                at = (at + align - 1) & ~(align - 1);
                const size_t size = nvn.TextureBuilderGetStorageSize(&tb);
                if (!size || at + size > uiBytes) { XLOG("fg: full-size UI: textures don't fit (0x%lx of 0x%lx bytes)\n", (unsigned long)(at + size), (unsigned long)uiBytes); return false; }
                nvn.TextureBuilderSetStorage(&tb, &uiPool, (ptrdiff_t)at);
                at += size;
                return nvn.TextureInitialize(t, &tb);
            };
            int unused = -1;
            for (int i = 0; i < 2; i++)
                if (!make(&hudCap[i], 0) || !backend::RegisterTexture(&hudCap[i], &hudCapTex[i], &unused)) { XLOG("fg: full-size UI: HUD-less texture failed\n"); return false; }
            for (int set = 0; set < pipeline; set++)
                for (int k = 0; k < genCount; k++)
                    if (!make(&genFull[set][k], NVN_TEXTURE_FLAGS_IMAGE) || !backend::RegisterTexture(&genFull[set][k], &unused, &genFullImg[set][k]) || genFullImg[set][k] < 0 ||
                        !backend::RegisterTexture(genSets[set][k], &genTexId[set][k], &unused)) { XLOG("fg: full-size UI: output texture failed\n"); return false; }
            uiCb = static_cast<int32_t*>(backend::DataMemory((size_t)CMD_SLOTS * MAX_GEN * 256, 256, &uiCbGpu));
            if (!uiCb) { XLOG("fg: full-size UI: no constant memory\n"); return false; }
            XLOG("fg: full-size UI over generated frames: %dx%d, 0x%lx of 0x%lx bytes\n", winW, winH, (unsigned long)at, (unsigned long)uiBytes);
            return true;
        }
        int WindowTexId(const NVNtexture* t) {   // Reference 7.168
            for (WinTexId& w : winTexIds) if (w.t == t) return w.id;
            for (WinTexId& w : winTexIds)
                if (!w.t) { int unused = -1; if (!backend::RegisterTexture(t, &w.id, &unused)) return -1; w.t = t; return w.id; }
            return -1;
        }

        bool Init(int maxRenderW, int maxRenderH) {
            if (state == St::Ready) return true;
            if (state == St::Failed) return false;
            state = St::Failed;
            NVNdevice* device = nvnhook::Device();
            if (!backend::Init(textureMemory + ownBytes, textureBytes - ownBytes, dataMemory, DATA_BYTES, codeMemory, controlMemory)) return false;
            if (backend::ShaderCodeBytes() > CODE_BYTES || backend::ShaderControlBytes() > CONTROL_BYTES) { XLOG("fg: shader memory too small\n"); return false; }
            backend::GetInterface(&iface);
            const int flags = NVN_MEMORY_POOL_FLAGS_CPU_UNCACHED | NVN_MEMORY_POOL_FLAGS_GPU_CACHED;
            for (int i = 0; i < CMD_SLOTS; i++) {
                if (!nvn.SyncInitialize(&cmdSync[i], device)) return false;
                for (int k = 0; k < 2; k++)
                {
                    if (!InitPool(&cmdPool[i][k], flags, cmdStorage[i][k], CMD_BYTES[k]) || !nvn.CommandBufferInitialize(&cmdBuf[i][k], device)) {
                        XLOG("fg: command buffers failed\n");
                        return false;
                    }
                    nvn.CommandBufferSetMemoryCallback(&cmdBuf[i][k], MemoryCallback);
                }
            }
            if (!nvn.SyncInitialize(&acquireSync, device)) return false;
            stamps = static_cast<uint8_t*>(backend::DataMemory((size_t)CMD_SLOTS * TIMESTAMPS * 16, 256, &stampsGpu));
            if (!stamps) return false;
            memset(stamps, 0, (size_t)CMD_SLOTS * TIMESTAMPS * 16);
            XDBG(DebugProbeMemory();)   // Reference 7.83
            InitJob job{maxRenderW, maxRenderH, FFX_OK, ""};
            xc3fsr_call_on_stack(InitOnStack, &job, stack + STACK_BYTES);
            if (job.result != FFX_OK) { XLOG("fg: %s failed (0x%x)\n", job.step, (unsigned)job.result); return false; }
            hudless = backend::TextureOf(hudlessRes);
            real = backend::TextureOf(realRes);
            realFull = backend::TextureOf(realFullRes);
            for (int set = 0; set < pipeline; set++)
                for (int k = 0; k < genCount; k++) genSets[set][k] = backend::TextureOf(generatedRes[set][k]);
            if (pipeline < 2) for (int k = 0; k < genCount; k++) genSets[1][k] = genSets[0][k];
            generated = gens[0];
            uiFull = UiFullInit();   // Reference 7.169
            XLOG("fg: ready, display %dx%d format 0x%x, max render %dx%d, textures 0x%lx of 0x%lx bytes\n", displayW, displayH, windowFormat,
                 maxRenderW, maxRenderH, (unsigned long)backend::TextureBytesUsed(), (unsigned long)(textureBytes - ownBytes));
            state = St::Ready;
            return true;
        }

        // Reference 7.84
        void CopyRegion(NVNcommandBuffer* cmd, const NVNtexture* src, const NVNcopyRegion& from, const NVNtexture* dst, const NVNcopyRegion& to) {
            const bool same = from.width == to.width && from.height == to.height;
            nvn.CommandBufferCopyTextureToTexture(cmd, src, nullptr, &from, dst, nullptr, &to, same ? 0 : (NVN_COPY_FLAGS_ENGINE_2D_BIT | NVN_COPY_FLAGS_LINEAR_FILTER_BIT));
        }
        void ScaledCopy(NVNcommandBuffer* cmd, const NVNtexture* src, int sw, int sh, const NVNtexture* dst, int dw, int dh) {
            CopyRegion(cmd, src, NVNcopyRegion{0, 0, 0, sw, sh, 1}, dst, NVNcopyRegion{0, 0, 0, dw, dh, 1});
        }
        // Reference 7.85
        NVNcopyRegion Visible() {
            if (fsr::WindowCropped()) return NVNcopyRegion{0, fsr::WindowCropY(), 0, 1280, 720, 1};
            return NVNcopyRegion{0, 0, 0, winW, winH, 1};
        }
        NVNcopyRegion Display() { return NVNcopyRegion{0, 0, 0, displayW, displayH, 1}; }


        NVNcommandBuffer* Begin(int k) {
            NVNcommandBuffer* cb = &cmdBuf[slot][k];
            nvn.CommandBufferAddCommandMemory(cb, &cmdPool[slot][k], 0, CMD_BYTES[k]);
            nvn.CommandBufferAddControlMemory(cb, ctrlStorage[slot][k], CTRL_BYTES[k]);
            nvn.CommandBufferBeginRecording(cb);
            return cb;
        }

        // Reference 7.86
        void MemoryCallback(NVNcommandBuffer* cb, NVNcommandBufferMemoryEvent event, size_t minSize, void*) {
            XDBG(static int logged = 0;
            if (logged++ < 8)
                XLOG("fg: command buffer %p out of %s memory (%lu more needed; command 0x%lx used, control 0x%lx used)\n", cb,
                     event == NVN_COMMAND_BUFFER_MEMORY_EVENT_OUT_OF_COMMAND_MEMORY ? "command" : "control", (unsigned long)minSize,
                     (unsigned long)nvn.CommandBufferGetCommandMemoryUsed(cb), (unsigned long)nvn.CommandBufferGetControlMemoryUsed(cb));)
        }


        void Submit(NVNqueue* queue, NVNcommandBuffer* cb) {
            XDBG(const size_t command = nvn.CommandBufferGetCommandMemoryUsed(cb), control = nvn.CommandBufferGetControlMemoryUsed(cb);)
            XDBG(if (cb == &cmdBuf[slot][0]) DebugCommandPeak(command, control);)   // Reference 7.87
            const NVNcommandHandle handle = nvn.CommandBufferEndRecording(cb);
            nvn.QueueSubmitCommands(queue, 1, &handle);
        }

        void RestoreInterval(NVNwindow* window) {
            if (!intervalChanged || window == ownWindow) return;
            intervalChanged = false;
            if (!fps::ManagesInterval()) nvn.WindowSetPresentInterval(window, gameInterval);   // Reference 7.88
        }

        void ReadTimestamps() {
            // Reference 7.89
            if (!submitted[slot]) return;
            NVNdevice* device = nvnhook::Device();
            const NVNcounterData* d = reinterpret_cast<const NVNcounterData*>(stamps + (size_t)slot * TIMESTAMPS * 16);
            const uint64_t a = nvn.DeviceGetTimestampInNanoseconds(device, &d[0]), c = nvn.DeviceGetTimestampInNanoseconds(device, &d[2]);
            XDBG(rawStampA = d[0].timestamp; rawStampC = d[2].timestamp;)   // Reference 7.90
            if (c > a) lastGpuUs = (float)(c - a) / 1000.0f;
            XDBG(DebugGameGpu(a, nvn.DeviceGetTimestampInNanoseconds(device, &d[3]));)   // Reference 7.91
            XDBG(DebugProbeSummary();)   // Reference 7.92
        }
#ifdef XC3FSR_DEBUG
#include "debug/fg_debug.inc"
#endif
    }

    void Boot() {
        // Reference 7.93
        textureBytes = Hd() ? TEXTURE_BYTES_1080 : TEXTURE_BYTES_720;
        if (game::IsXc3) {   // Reference 7.177
            int mw = 0, mh = 0; fsr::MaxRenderSize(&mw, &mh);
            const size_t extra = (size_t)mw * mh > 1280u * 720u ? ((size_t)mw * mh - 1280u * 720u) * 22 + (1u << 20) : 0;
            textureBytes += (extra + 0xFFFF) & ~(size_t)0xFFFF;
            XLOG("frame generation: max render %dx%d, +%lu MB for render-size textures\n", mw, mh, (unsigned long)(extra >> 20));
        }
        {   // Reference 7.94
            const fsr::Config& c = fsr::Settings();
            genCount = std::clamp(c.fgMultiplier - 1, 1, MAX_GEN);
            const int div = c.fgResolution == 1 ? 2 : 1;
            const size_t w = (size_t)(Hd() ? 1920 : 1280) / div, h = (size_t)(Hd() ? 1080 : 720) / div;
            const size_t perTexture = ((w * h * 4 + 0xFFFF) & ~(size_t)0xFFFF) + 0x10000;
            textureBytes += (size_t)(genCount - 1) * perTexture;
            pipeline = c.fgPipeline >= 2 ? 2 : 1;
            if (pipeline == 2) textureBytes += (size_t)genCount * perTexture;   // Reference 7.95
            if (c.fgMultiplier >= 4) {   // Reference 7.96
                OWN_TEXTURES = 4;
                const size_t ww = Hd() ? 1920 : 1280, wh = Hd() ? 1080 : 720;
                textureBytes += ((ww * wh * 4 + 0xFFFF) & ~(size_t)0xFFFF) + 0x20000;
            }
        }
        auto take = [](size_t bytes, size_t align) { return static_cast<uint8_t*>(boot::GameHeap(bytes, align)); };
        bool reserved = false;
        if (fsr::Settings().fgReserveMemory) {   // Reference 7.97
            uintptr_t a = 0;
            const size_t blockBytes = (textureBytes + 0x1FFFFF) & ~(size_t)0x1FFFFF;
            if (R_SUCCEEDED(nn::os::AllocateMemoryBlock(&a, blockBytes)) && a) { textureMemory = reinterpret_cast<uint8_t*>(a); reserved = true; }
            XLOG("frame generation: textures (%lu MB) %s\n", (unsigned long)(blockBytes >> 20), textureMemory ? "from the memory heap outside the C heap" : "do not fit outside the C heap: from the C heap");
        }
        if (!textureMemory) textureMemory = take(textureBytes, 0x10000);
        dataMemory = take(DATA_BYTES, 0x1000);
        codeMemory = take(CODE_BYTES, 0x1000);
        controlMemory = take(CONTROL_BYTES, 0x100);
        stack = take(STACK_BYTES, 16);
        ofStorage = take(sizeof(FfxOpticalflowContext_Private), 16);
        fiStorage = take(sizeof(FfxFrameInterpolationContext_Private), 16);
        bool ok = textureMemory && dataMemory && codeMemory && controlMemory && stack && ofStorage && fiStorage;
        for (int i = 0; i < CMD_SLOTS; i++)
            for (int k = 0; k < 2; k++) {
                cmdStorage[i][k] = take(CMD_BYTES[k], 0x1000);
                ctrlStorage[i][k] = take(CTRL_BYTES[k], 0x100);
                ok = ok && cmdStorage[i][k] && ctrlStorage[i][k];
            }
        if (!ok) { XLOG("frame generation: not enough memory in the game's heap: off\n"); return; }
        {   // Reference 7.170
            const size_t w = Hd() ? 1920 : 1280, h = Hd() ? 1152 : 768;
            uiBytes = ((w * h * 4 + 0x20000) * (size_t)(2 + pipeline * genCount) + 0x1FFFFF) & ~(size_t)0x1FFFFF;
            uintptr_t a = 0;
            if (R_SUCCEEDED(nn::os::AllocateMemoryBlock(&a, uiBytes)) && a) uiMemory = reinterpret_cast<uint8_t*>(a);
            else uiMemory = take(uiBytes, 0x10000);
            XLOG("frame generation: full-size UI %lu MB %s\n", (unsigned long)(uiBytes >> 20), uiMemory ? (a ? "outside the C heap" : "from the C heap") : "not available");
            if (!uiMemory) uiBytes = 0;
        }
        memset(ofStorage, 0, sizeof(FfxOpticalflowContext_Private));
        memset(fiStorage, 0, sizeof(FfxFrameInterpolationContext_Private));
        ofContext = reinterpret_cast<FfxOpticalflowContext*>(ofStorage);
        fiContext = reinterpret_cast<FfxFrameInterpolationContext*>(fiStorage);
        booted = true;
        XLOG("frame generation: %lu MB from the game's heap\n", (unsigned long)(((reserved ? 0 : textureBytes) + DATA_BYTES + CODE_BYTES + CONTROL_BYTES + STACK_BYTES +
             CMD_SLOTS * (CMD_BYTES[0] + CTRL_BYTES[0] + CMD_BYTES[1] + CTRL_BYTES[1]) + sizeof(FfxOpticalflowContext_Private) + sizeof(FfxFrameInterpolationContext_Private)) >> 20));
        XDBG(fsr::LogMemoryNow("after frame generation");)
    }

    bool Enabled() { return booted; }

    void BootWindow() {   // Reference 7.153
        if (booted) { windowMemory = textureMemory; windowBytes = textureBytes / 2; return; }
        const bool hd = Hd();   // Reference 7.178
        const size_t w = hd ? 1920 : 1280, h = ((hd ? 1080 : 720) + 127) & ~(size_t)127;
        const size_t bytes = ((w * h * 4 + 0x20000) * (size_t)OWN_TEXTURES + (2u << 20) + 0x1FFFFF) & ~(size_t)0x1FFFFF;   // Reference 7.154
        uintptr_t a = 0;
        if (R_SUCCEEDED(nn::os::AllocateMemoryBlock(&a, bytes)) && a) windowMemory = reinterpret_cast<uint8_t*>(a);
        else windowMemory = static_cast<uint8_t*>(boot::GameHeap(bytes, 0x10000));
        windowBytes = windowMemory ? bytes : 0;
        XLOG("triple buffering: %lu MB %s\n", (unsigned long)(bytes >> 20), windowMemory ? (a ? "outside the C heap" : "from the C heap") : "not available: the game's window kept");
    }

    void OnWindowTextures(int count, NVNtexture* const* textures) {
        windowTextureCount = 0;
        for (int i = 0; i < count && i < MAX_WINDOW_TEXTURES; i++) windowTextures[windowTextureCount++] = textures[i];
    }

    // Reference 7.98
    NVNtexture* const* OwnWindowTextures(NVNwindowBuilder* builder, int count, NVNtexture* const* game, int* outCount) {
        if (ownBuilder == builder) ownBuilder = nullptr;
        if (!windowMemory || count != GAME_TEXTURES || !game || !game[0] || !game[1] || !nvnhook::ProcsReady()) return nullptr;
        NVNdevice* device = nvnhook::Device();
        const int w = nvn.TextureGetWidth(game[0]), h = nvn.TextureGetHeight(game[0]), format = nvn.TextureGetFormat(game[0]);
        const int flags = nvn.TextureGetFlags(game[0]), target = nvn.TextureGetTarget(game[0]);
        const bool made = ownPtrs[0] != nullptr;
        if (made && (w != ownW || h != ownH || format != ownFormat || flags != ownFlags || target != ownTarget)) {
            XLOG("fg: window textures changed (%dx%d format 0x%x) after the own ones were made (%dx%d): the game's window kept\n", w, h, format, ownW, ownH);
            return nullptr;
        }
        if (!made) {
            if (state != St::Off) return nullptr;   // Reference 7.99
            NVNtextureBuilder tb;
            auto setup = [&]() {
                nvn.TextureBuilderSetDefaults(&tb);
                nvn.TextureBuilderSetDevice(&tb, device);
                nvn.TextureBuilderSetFlags(&tb, flags);
                nvn.TextureBuilderSetTarget(&tb, (NVNtextureTarget)target);
                nvn.TextureBuilderSetFormat(&tb, (NVNformat)format);
                nvn.TextureBuilderSetSize2D(&tb, w, h);
            };
            setup();
            const size_t size = nvn.TextureBuilderGetStorageSize(&tb);
            size_t align = nvn.TextureBuilderGetStorageAlignment(&tb);
            if (!align) align = 0x1000;
            const size_t stride = (size + align - 1) & ~(align - 1);
            ownPoolBytes = (stride * OWN_TEXTURES + 0xFFFF) & ~(size_t)0xFFFF;
            NVNqueueBuilder qb;   // Reference 7.100
            nvn.QueueBuilderSetDevice(&qb, device);
            nvn.QueueBuilderSetDefaults(&qb);
            const size_t queueBytes = (nvn.QueueBuilderGetQueueMemorySize(&qb) + 0xFFF) & ~(size_t)0xFFF;
            const size_t bytes = (ownPoolBytes + queueBytes + 0xFFFF) & ~(size_t)0xFFFF;
            if (!size || !queueBytes || bytes > windowBytes) {
                XLOG("fg: own window: textures 0x%lx + queue 0x%lx bytes don't fit\n", (unsigned long)ownPoolBytes, (unsigned long)queueBytes);
                return nullptr;
            }
            if (!InitPool(&ownPool, NVN_MEMORY_POOL_FLAGS_CPU_NO_ACCESS | NVN_MEMORY_POOL_FLAGS_GPU_CACHED | NVN_MEMORY_POOL_FLAGS_COMPRESSIBLE, windowMemory, ownPoolBytes)) {
                XLOG("fg: own window memory pool failed\n");
                return nullptr;
            }
            for (int i = 0; i < OWN_TEXTURES; i++) {
                setup();
                nvn.TextureBuilderSetStorage(&tb, &ownPool, (ptrdiff_t)(stride * i));
                if (!nvn.TextureInitialize(&ownTex[i], &tb)) { XLOG("fg: own window texture %d failed\n", i); return nullptr; }
            }
            if (!PacerStart(queueBytes, windowMemory + ownPoolBytes, pacerStackStorage)) { pacerFailed = true; return nullptr; }
            pacerReady = true;
            for (int i = 0; i < OWN_TEXTURES; i++) ownPtrs[i] = &ownTex[i];
            ownBytes = bytes;
            ownW = w; ownH = h; ownFormat = format; ownFlags = flags; ownTarget = target;
            XLOG("fg: own window: %d textures %dx%d format 0x%x flags 0x%x (0x%lx bytes with the pace queue; the game's window had %d)\n", OWN_TEXTURES, w, h,
                 format, flags, (unsigned long)bytes, count);
        }
        // Reference 7.101
        while (sent.load(std::memory_order_acquire) != pushed.load(std::memory_order_acquire)) svcSleepThread(200'000);
        gameTex[0] = game[0]; gameTex[1] = game[1];
        lastUse[0] = lastUse[1] = 0;
        ownBuilder = builder;
        gameIndex = 0;
        *outCount = OWN_TEXTURES;
        return ownPtrs;
    }

    void OnWindowInitialized(NVNwindow* window, const NVNwindowBuilder* builder) {
        if (builder && builder == ownBuilder) {
            Lock();
            nvn.WindowSetPresentInterval(window, 1);   // Reference 7.102
            ownWindow = window;
            Unlock();
            gameIndex = 0;
        } else if (window == ownWindow) { Lock(); ownWindow = nullptr; Unlock(); }
    }

    void OnWindowFinalize(NVNwindow* window) {
        if (!window || window != ownWindow) return;
        [[maybe_unused]] const uint64_t t0 = Ticks();
        while (sent.load(std::memory_order_acquire) != pushed.load(std::memory_order_acquire)) svcSleepThread(200'000);
        XDBG(waitTicks[3] += Ticks() - t0;)
        Lock();
        ownWindow = nullptr;
        nvn.QueueFinish(&paceQueue);
        Unlock();
    }

    bool OwnsWindow(const NVNwindow* window) { return window && window == ownWindow; }
    bool IsPaceQueue(const NVNqueue* queue) { return queue && queue == &paceQueue; }

    // Reference 7.103
    namespace {
        int AcquireGameTexture() {
            const int idx = gameIndex;
            [[maybe_unused]] const uint64_t t0 = Ticks();
            while (sent.load(std::memory_order_acquire) < lastUse[idx]) svcSleepThread(100'000);   // Reference 7.104
            XDBG(waitTicks[0] += Ticks() - t0;)
            return idx;
        }
    }
    NVNwindowAcquireTextureResult AcquireOwn(NVNsync* sync, int* index) {
        const int idx = AcquireGameTexture();
        Lock();
        nvn.QueueFenceSync(&paceQueue, sync, NVN_SYNC_CONDITION_ALL_GPU_COMMANDS_COMPLETE, 0);   // Reference 7.105
        nvn.QueueFlush(&paceQueue);
        Unlock();
        *index = idx;
        return NVN_WINDOW_ACQUIRE_TEXTURE_RESULT_SUCCESS;
    }
    NVNqueueAcquireTextureResult QueueAcquireOwn(NVNqueue* queue, int* index) {
        const int idx = AcquireGameTexture();
        if (lastUse[idx]) nvn.QueueWaitSync(queue, &jobs[(lastUse[idx] - 1) % JOBS].done);
        *index = idx;
        return NVN_QUEUE_ACQUIRE_TEXTURE_RESULT_SUCCESS;
    }

    int ActiveTextures(const NVNwindowBuilder* builder, const NVNwindow* window, int count) {
        if ((builder && builder == ownBuilder) || (window && window == ownWindow)) return OWN_TEXTURES;
        return count;
    }

    bool SetPresentInterval(const NVNwindow* window, int interval) {
        if (!OwnsWindow(window)) return false;
        paceInterval.store(interval < 1 ? 1 : interval, std::memory_order_relaxed);
        return true;
    }
    int PresentInterval(const NVNwindow* window, int real) { return OwnsWindow(window) ? paceInterval.load(std::memory_order_relaxed) : real; }

    void OnSetRenderTargets(NVNcommandBuffer* cmd, int count, const NVNtexture* const* colors, [[maybe_unused]] uintptr_t site) {
        const fsr::Config& cfg = fsr::Settings();
        if (!booted || cfg.fgOffNow) return;
        CmdTarget* t = Target(cmd);
        t->window = count > 0 && colors && colors[0] ? WindowIndex(colors[0]) : -1;
        XDBG(if (cfg.log && logLeft > 0 && t->window >= 0)
            XLOG("fg: frame %u window %d bound as target (%d colors) at main+0x%lx, %d window draws before\n", frames, t->window, count,
                 (unsigned long)(site - game::Main()), windowDraws);)
    }

    // Reference 7.106
    void OnCopyTexture([[maybe_unused]] NVNcommandBuffer* cmd, [[maybe_unused]] const NVNtexture* src, [[maybe_unused]] const NVNtexture* dst,
                       [[maybe_unused]] uintptr_t site) {
        XDBG(DebugCopyLog(src, dst, site);)
    }

    // Reference 7.107
    void BeforeDraw(NVNcommandBuffer* cmd, [[maybe_unused]] uintptr_t site) {
        if (!booted) return;
        const fsr::Config& cfg = fsr::Settings();
        if (cfg.fgOffNow) return;
        CmdTarget* t = Target(cmd);
        if (t->window < 0) return;
        const int n = windowDraws;
        windowDraws = n + 1;
        XDBG(if (cfg.log && logLeft > 0) XLOG("fg: frame %u window %d draw %d from main+0x%lx\n", frames, t->window, n, (unsigned long)(site - game::Main()));)
        if (site == game::Main() + game::Tmaa_SharpnessDrawRet) { finalDraw = n; return; }   // Reference 7.160
        const int want = cfg.fgHudlessDraw < 0 ? -1 : finalDraw >= 0 ? finalDraw + 1 : cfg.fgHudlessDraw;
        // Reference 7.108
        if (n != want || state != St::Ready || capturedWindow >= 0 || !fps::FrameGenerationWanted()) return;
        nvn.CommandBufferBarrier(cmd, NVN_BARRIER_ORDER_FRAGMENTS_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT);
        const NVNcopyRegion vis = Visible();
        capturedFull = uiFull;
        if (uiFull) CopyRegion(cmd, windowTextures[t->window], vis, &hudCap[(frames + 1) & 1], NVNcopyRegion{0, 0, 0, vis.width, vis.height, 1});   // Reference 7.166
        else CopyRegion(cmd, windowTextures[t->window], vis, hudless, Display());
        nvn.CommandBufferBarrier(cmd, NVN_BARRIER_ORDER_PRIMITIVES_BIT);   // Reference 7.109
        capturedWindow = t->window;
        XDBG(if (cfg.log && logLeft > 0) XLOG("fg: frame %u HUD-less taken before draw %d (the game's final 3D draw: %d)\n", frames, n, finalDraw);)
    }

    namespace {
        // Reference 7.110
        struct Schedule { int refreshes; uint8_t gap[MAX_GEN + 1]; float times[MAX_GEN]; };
        int MinRefreshes() {   // Reference 7.111
            const double need = fps::MinRealFrameSeconds() * (double)TICK_HZ;
            return (int)(need / (double)period + 0.75);
        }
        void UpdateCutsceneRate(uint32_t frames) {
            XDBG(const bool log = fsr::Settings().log != 0;)
            if (!fps::Cutscene() || !fps::FrameGenerationWanted()) {
                XDBG(if (cutSlow && log) XLOG("fg: cutscene rate: 30 (cutscene over)\n");)
                cutSlow = false; cutProbing = false; cutProbe = 90;
                cutLate.store(0, std::memory_order_relaxed);
                cutWindowStart = frames;
                return;
            }
            const int fixed = fsr::Settings().fgCutsceneFps;   // Reference 7.112
            if (fixed == 15 || fixed == 20 || fixed == 30) {
                const bool slow = fixed == 20;
                XDBG(if (slow != cutSlow && log) XLOG("fg: cutscene rate: %d (fg_cutscene_fps)\n", fixed);)
                cutSlow = slow;
                return;
            }
            if (!cutSlow) {
                if (frames - cutWindowStart < 15) return;
                const uint32_t late = cutLate.exchange(0, std::memory_order_relaxed);
                cutWindowStart = frames;
                if (late >= 3) {
                    if (cutProbing) cutProbe = cutProbe * 2 > 720 ? 720 : cutProbe * 2;
                    cutProbing = false;
                    cutSlow = true; cutSlowSince = frames;
                    XDBG(if (log) XLOG("fg: cutscene rate: 20 (%u of 15 real frames late at 30; next try in %u frames)\n", late, cutProbe);)
                } else if (cutProbing && frames - cutProbeStart >= 45) {
                    cutProbing = false; cutProbe = 90;
                    XDBG(if (log) XLOG("fg: cutscene rate: 30 holds\n");)
                }
            } else if (frames - cutSlowSince >= cutProbe) {
                cutSlow = false; cutProbing = true; cutProbeStart = frames;
                cutLate.store(0, std::memory_order_relaxed);
                cutWindowStart = frames;
                XDBG(if (log) XLOG("fg: cutscene rate: trying 30 again\n");)
            }
        }
        Schedule MakeSchedule(int images) {
            Schedule s{};
            int r = MinRefreshes();
            if (r < images) r = images;
            s.refreshes = r;
            int prev = 0;
            for (int i = 0; i < images; i++) {
                const int at = (int)(((int64_t)(i + 1) * r * 2 + images) / (2 * images));   // Reference 7.113
                s.gap[i] = (uint8_t)(at - prev < 1 ? 1 : at - prev);
                if (i < images - 1) s.times[i] = (float)at / (float)r;
                prev = at;
            }
            return s;
        }

        void PushJob(NVNqueue* queue, int index, bool generate, const Schedule* schedule = nullptr, int genFrames = 1, bool full = false) {
            const uint64_t seq = pushed.load(std::memory_order_relaxed) + 1;
            Job& j = jobs[(seq - 1) % JOBS];
            j.gameIndex = index;
            j.set = pipeline == 2 ? (int)(seq & 1) : 0;
            j.generate = generate;
            j.genFrames = genFrames;
            for (int i = 0; i <= MAX_GEN; i++) j.gap[i] = schedule ? schedule->gap[i] : 1;
            j.overlayCount = menu::DrawnRects(j.overlay, 3);
            j.visible = Visible();
            j.full = generate && full;
            nvn.QueueFenceSync(queue, &j.ready, NVN_SYNC_CONDITION_ALL_GPU_COMMANDS_COMPLETE, 0);
            nvn.QueueFlush(queue);
            lastUse[index] = seq;
            gameIndex = index ^ 1;
            pushed.store(seq, std::memory_order_release);
        }
    }

    bool Present(NVNqueue* queue, NVNwindow* window, int index, PFNNVNQUEUEPRESENTTEXTUREPROC realPresent) {
        if (!booted && !(ownWindow && window == ownWindow)) return false;   // Reference 7.155
        const fsr::Config& cfg = fsr::Settings();
        [[maybe_unused]] const int draws = windowDraws;
        const int captured = capturedWindow;
        const bool capFull = capturedFull;
        windowDraws = 0;
        capturedWindow = -1;
        capturedFull = false;
        finalDraw = -1;
        frames++;
        UpdateCutsceneRate(frames);
        XDBG(if (cfg.log && logLeft > 0) { XLOG("fg: frame %u:%d window draws, HUD-less from %d, present %d\n", frames, draws, captured, index); logLeft--; })
        fsr::FgInputs in;
        const bool haveInputs = fsr::TakeFgInputs(&in);   // Reference 7.114
        // Reference 7.115
        XDBG(if (haveInputs && !hadInputs && cfg.logFrames > 0) logLeft = 3;
             else if (cfg.logEvery > 0 && frames % (uint32_t)cfg.logEvery == 0 && logLeft <= 0) logLeft = 1;
             hadInputs = haveInputs;)
        active = false;
        const bool own = ownWindow && window == ownWindow;   // Reference 7.116
        if (own) {
            if (index < 0 || index >= GAME_TEXTURES) return true;   // Reference 7.117
            // Reference 7.118
            if ((!haveInputs || !fps::FrameGenerationWanted()) &&
                pushed.load(std::memory_order_acquire) - sent.load(std::memory_order_acquire) > (pipeline == 2 ? 1u : 0u)) {
                [[maybe_unused]] const uint64_t t1 = Ticks();
                if (uPending) nvn.SyncWait(&uReady, ~0ull);
                else if (const uint64_t prev = pushed.load(std::memory_order_relaxed)) nvn.SyncWait(&jobs[(prev - 1) % JOBS].ready, ~0ull);
                XDBG(waitTicks[2] += Ticks() - t1;)
                nvn.QueueFenceSync(queue, &uReady, NVN_SYNC_CONDITION_ALL_GPU_COMMANDS_COMPLETE, 0);
                nvn.QueueFlush(queue);
                uPending = true;
                lastGenerated = false; prevValid = false; XDBG(prevEndNs = 0; lastExitTick = 0;)
                droppedNoFsr++;
                return true;
            }
            // Reference 7.119
            [[maybe_unused]] const uint64_t t0 = Ticks();
            // Reference 7.120
            const uint64_t inHand = pipeline == 2 ? 1 : 0;
            while (pushed.load(std::memory_order_acquire) - sent.load(std::memory_order_acquire) > inHand) svcSleepThread(100'000);
            [[maybe_unused]] const uint64_t t1 = Ticks();
            XDBG(waitTicks[1] += t1 - t0;)
            // Reference 7.121
            if (const uint64_t prev = pushed.load(std::memory_order_relaxed)) nvn.SyncWait(&jobs[(prev - 1) % JOBS].ready, ~0ull);
            if (uPending) { nvn.SyncWait(&uReady, ~0ull); uPending = false; }   // Reference 7.122
            XDBG(waitTicks[2] += Ticks() - t1;)
        }
        if (!fps::FrameGenerationWanted() || !haveInputs || index < 0 || index >= windowTextureCount || !nvnhook::ProcsReady()) {
            if (own) { lastGenerated = false; prevValid = false; XDBG(prevEndNs = 0; lastExitTick = 0;) PushJob(queue, index, false); return true; }
            RestoreInterval(window);
            lastGenerated = false;
            XDBG(prevEndNs = 0; lastExitTick = 0;)
            return false;
        }
        NVNtexture* back = windowTextures[index];
        if (state == St::Off) {
            winW = nvn.TextureGetWidth(back); winH = nvn.TextureGetHeight(back); windowFormat = nvn.TextureGetFormat(back);
            const int div = cfg.fgResolution == 1 ? 2 : 1;   // Reference 7.123
            displayW = winW / div; displayH = winH / div;
            if (backend::FormatOf(windowFormat) == FFX_SURFACE_FORMAT_UNKNOWN || !(nvn.TextureGetFlags(back) & NVN_TEXTURE_FLAGS_IMAGE)) {
                XLOG("fg: window texture format 0x%x flags 0x%x not usable\n", windowFormat, nvn.TextureGetFlags(back));
                state = St::Failed;
            }
        }
        if (!Init(nvn.TextureGetWidth(in.dilatedDepth), nvn.TextureGetHeight(in.dilatedDepth)) ||
            nvn.TextureGetWidth(back) != winW || nvn.TextureGetHeight(back) != winH) {
            if (own) { PushJob(queue, index, false); return true; }
            RestoreInterval(window);
            return false;
        }

        XDBG(const uint64_t enterTick = Ticks(); DebugPaceEnter(enterTick);)   // Reference 7.124

        // Reference 7.125
        slot = (slot + 1) % CMD_SLOTS;
        [[maybe_unused]] const uint64_t waitStart = Ticks();   // Reference 7.126
        if (submitted[slot]) nvn.SyncWait(&cmdSync[slot], ~0ull);
        XDBG(const float waitMs = (float)(Ticks() - waitStart) / 19200.0f;)
        ReadTimestamps();

        if (!own) {   // Reference 7.127
            if (!intervalChanged) { gameInterval = nvn.WindowGetPresentInterval(window); intervalChanged = true; }
            nvn.WindowSetPresentInterval(window, 1);
        }

        // Reference 7.128
        NVNcommandBuffer* cb = Begin(0);
        backend::SetCommandBuffer(cb);
        backend::BeginFrame();
        // Reference 7.129
        nvn.CommandBufferBarrier(cb, NVN_BARRIER_ORDER_PRIMITIVES_BIT | NVN_BARRIER_ORDER_FRAGMENTS_BIT);
        nvn.CommandBufferReportCounter(cb, NVN_COUNTER_TYPE_TIMESTAMP, stampsGpu + (size_t)slot * TIMESTAMPS * 16);
        nvn.CommandBufferBarrier(cb, NVN_BARRIER_ORDER_FRAGMENTS_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT);
        if (!own) ScaledCopy(cb, back, winW, winH, realFull, winW, winH);   // Reference 7.130
        if (own || realFull != real) CopyRegion(cb, back, Visible(), real, Display());
        // Reference 7.171
        const bool full = own && uiFull;
        const int cur = (int)(frames & 1);
        bool hudlessOk = captured == index && capFull == full;   // Reference 7.131
        if (full) {
            const NVNcopyRegion v = Visible(), at0{0, 0, 0, v.width, v.height, 1};
            if (hudlessOk) CopyRegion(cb, &hudCap[cur], at0, hudless, Display());
            else { CopyRegion(cb, back, v, &hudCap[cur], at0); CopyRegion(cb, back, v, hudless, Display()); }
            hudlessOk = true;
        }
        nvn.CommandBufferBarrier(cb, NVN_BARRIER_ORDER_PRIMITIVES_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT);
        const FfxSurfaceFormat format = backend::FormatOf(windowFormat);
        const FfxResource color = backend::Texture(real, format, false, L"xc3fsr_real");
        const FfxResource colorHudless = hudlessOk ? backend::Texture(hudless, format, false, L"xc3fsr_hudless") : color;
        // Reference 7.132
        static NVNcopyRegion lastVisible{};
        const NVNcopyRegion vis = Visible();
        const bool moved = vis.yoffset != lastVisible.yoffset || vis.width != lastVisible.width || vis.height != lastVisible.height;
        lastVisible = vis;
        const bool reset = in.reset || !lastGenerated || moved;
        XDBG(DebugAlive(in, reset, waitMs);)   // Reference 7.133
        static FrameJob job;
        memset(&job, 0, sizeof(job));
        job.cmd = cb;
        job.of.commandList = cb;
        job.of.color = colorHudless;
        job.of.reset = reset;
        job.of.backbufferTransferFunction = FFX_BACKBUFFER_TRANSFER_FUNCTION_SRGB;
        job.of.minMaxLuminance = {0.0f, 1.0f};
        job.of.opticalFlowVector = iface.fpGetResource(&iface, ofVector);
        job.of.opticalFlowSCD = iface.fpGetResource(&iface, ofScd);
        FfxFrameInterpolationDispatchDescription& fi = job.fi;
        fi.flags = 0;
        XDBG(fi.flags = cfg.fgDebug == 1 ? FFX_FRAMEINTERPOLATION_DISPATCH_DRAW_DEBUG_VIEW : cfg.fgDebug == 2 ? FFX_FRAMEINTERPOLATION_DISPATCH_DRAW_DEBUG_TEAR_LINES : 0;)   // Reference 7.134
        fi.commandList = cb;
        fi.displaySize = {(uint32_t)displayW, (uint32_t)displayH};
        fi.renderSize = {(uint32_t)in.renderW, (uint32_t)in.renderH};
        fi.currentBackBuffer = full ? colorHudless : color;   // Reference 7.172
        fi.currentBackBuffer_HUDLess = hudlessOk && !full ? colorHudless : FfxResource{};
        fi.output = backend::Texture(generated, format, true, L"xc3fsr_generated");
        // Reference 7.135
        int genFrames = own ? genCount : 1;
        // Reference 7.136
        if (own && fps::Cutscene()) { const int r = MinRefreshes(); if (genFrames > r - 1) genFrames = r - 1; }
        if (genFrames < 1) genFrames = 1;
        const Schedule schedule = MakeSchedule(genFrames + 1);
        // Reference 7.137
        const int set = own && pipeline == 2 ? (int)((pushed.load(std::memory_order_relaxed) + 1) & 1) : 0;
        const NVNtexture* const* outs = genSets[set];
        lastRealTicks = (uint64_t)schedule.refreshes * period;
        static const wchar_t* const kOutNames[MAX_GEN] = {L"xc3fsr_generated", L"xc3fsr_generated2", L"xc3fsr_generated3"};
        static const wchar_t* const kOutNamesB[MAX_GEN] = {L"xc3fsr_generated_b", L"xc3fsr_generated2_b", L"xc3fsr_generated3_b"};
        job.count = genFrames;
        for (int k = 0; k < genFrames; k++) {
            job.times[k] = schedule.times[k];
            job.outputs[k] = backend::Texture(outs[k], format, true, set ? kOutNamesB[k] : kOutNames[k]);
        }
        fi.interpolationRect = {0, 0, displayW, displayH};
        fi.opticalFlowVector = job.of.opticalFlowVector;
        fi.opticalFlowSceneChangeDetection = job.of.opticalFlowSCD;
        fi.opticalFlowBufferSize = {job.of.opticalFlowVector.description.width, job.of.opticalFlowVector.description.height};
        fi.opticalFlowScale = {1.0f / (float)displayW, 1.0f / (float)displayH};   // Reference 7.138
        fi.opticalFlowBlockSize = 8;
        fi.cameraNear = in.nearZ;
        fi.cameraFar = in.farZ;
        fi.cameraFovAngleVertical = in.fovY;
        fi.viewSpaceToMetersFactor = 1.0f;
        fi.frameTimeDelta = in.dtMs;
        fi.reset = reset;
        fi.backBufferTransferFunction = FFX_BACKBUFFER_TRANSFER_FUNCTION_SRGB;
        fi.minMaxLuminance[0] = 0.0f; fi.minMaxLuminance[1] = 1.0f;
        fi.frameID = ++frameId;
        fi.dilatedDepth = backend::Texture(in.dilatedDepth, FFX_SURFACE_FORMAT_R32_FLOAT, false, L"xc3fsr_dilated_depth");
        fi.dilatedMotionVectors = backend::Texture(in.dilatedMv, FFX_SURFACE_FORMAT_R16G16_FLOAT, false, L"xc3fsr_dilated_mv");
        fi.reconstructedPrevDepth = backend::Texture(in.reconPrevDepth, FFX_SURFACE_FORMAT_R32_UINT, false, L"xc3fsr_recon_depth");
        XDBG(DebugProbeMarker(cb, outs[0]);)   // Reference 7.139
        xc3fsr_call_on_stack(FrameOnStack, &job, stack + STACK_BYTES);
        nvn.CommandBufferBarrier(cb, NVN_BARRIER_ORDER_PRIMITIVES_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT);
        const bool dispatched = job.ofResult == FFX_OK && job.fiResult == FFX_OK;
        bool composited = false;
        XDBG(DebugProbeAllRecord(cb);)   // Reference 7.140
        if (dispatched) {
            // Reference 7.141
            const NVNcopyRegion region{0, 0, 0, displayW, displayH, 1};
            const float opaque[4] = {0.0f, 0.0f, 0.0f, 1.0f};
            for (int k = 0; k < genFrames; k++) nvn.CommandBufferClearTexture(cb, outs[k], nullptr, &region, opaque, NVN_CLEAR_COLOR_MASK_A_BIT);
            nvn.CommandBufferBarrier(cb, NVN_BARRIER_ORDER_PRIMITIVES_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT);
            const int curReal = full ? WindowTexId(back) : -1;
            if (curReal >= 0) {   // Reference 7.173
                composited = true;
                NVNdevice* device = nvnhook::Device();
                const int smp = backend::LinearSampler();
                const bool prevOk = prevValid && prevIndex >= 0 && prevIndex != index && !reset;
                const int prevReal = prevOk ? WindowTexId(windowTextures[prevIndex]) : -1;
                backend::BindPools(cb);
                nvn.CommandBufferBindProgram(cb, &uiProgram, NVN_SHADER_STAGE_COMPUTE_BIT);
                for (int k = 0; k < genFrames; k++) {
                    const bool useNew = prevReal < 0 || job.times[k] >= 0.5f || genFrames == 1;   // Reference 7.174
                    int32_t* c = uiCb + ((size_t)slot * MAX_GEN + k) * 64;
                    c[0] = vis.width; c[1] = vis.height; c[2] = vis.xoffset; c[3] = vis.yoffset;
                    float* f = reinterpret_cast<float*>(c + 4);
                    f[0] = 1.0f / (float)vis.width; f[1] = 1.0f / (float)vis.height; f[2] = f[3] = 0.0f;
                    nvn.CommandBufferBindTexture(cb, NVN_SHADER_STAGE_COMPUTE, 0, nvn.DeviceGetTextureHandle(device, genTexId[set][k], smp));
                    nvn.CommandBufferBindTexture(cb, NVN_SHADER_STAGE_COMPUTE, 1, nvn.DeviceGetTextureHandle(device, useNew ? curReal : prevReal, smp));
                    nvn.CommandBufferBindTexture(cb, NVN_SHADER_STAGE_COMPUTE, 2, nvn.DeviceGetTextureHandle(device, hudCapTex[useNew ? cur : cur ^ 1], smp));
                    nvn.CommandBufferBindImage(cb, NVN_SHADER_STAGE_COMPUTE, 0, nvn.DeviceGetImageHandle(device, genFullImg[set][k]));
                    nvn.CommandBufferBindUniformBuffer(cb, NVN_SHADER_STAGE_COMPUTE, 4, uiCbGpu + ((size_t)slot * MAX_GEN + k) * 256, 256);
                    nvn.CommandBufferDispatchCompute(cb, (vis.width + 7) / 8, (vis.height + 7) / 8, 1);
                }
                nvn.CommandBufferBarrier(cb, NVN_BARRIER_ORDER_PRIMITIVES_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT | NVN_BARRIER_INVALIDATE_SHADER_BIT);
            }
            XDBG(DebugProbeRows(cb, outs[0]);)   // Reference 7.142
        }
        if (dispatched && !own) CopyRegion(cb, generated, Display(), back, Visible());   // Reference 7.143
        nvn.CommandBufferBarrier(cb, NVN_BARRIER_ORDER_PRIMITIVES_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT);
        nvn.CommandBufferReportCounter(cb, NVN_COUNTER_TYPE_TIMESTAMP, stampsGpu + (size_t)slot * TIMESTAMPS * 16 + 32);
        backend::SetCommandBuffer(nullptr);
        // Reference 7.144
        if (own) {
            const uint64_t p = pushed.load(std::memory_order_relaxed), back = pipeline == 2 ? 2 : 1;
            if (p >= back) nvn.QueueWaitSync(queue, &jobs[(p - back) % JOBS].done);
        }
        Submit(queue, cb);
        if (own) {
            nvn.QueueFenceSync(queue, &cmdSync[slot], NVN_SYNC_CONDITION_ALL_GPU_COMMANDS_COMPLETE, 0);
            submitted[slot] = true;
            XDBG(prevEndNs = 0;)   // Reference 7.145
            if (!dispatched) {
                XLOG("fg: dispatch failed (optical flow 0x%x, interpolation 0x%x): frame generation off\n", (unsigned)job.ofResult, (unsigned)job.fiResult);
                state = St::Failed;
            }
            PushJob(queue, index, dispatched, &schedule, genFrames, composited);
            prevIndex = index; prevValid = composited;   // Reference 7.175
            XDBG(DebugProbeAllLog();
                 const uint64_t doneTick = Ticks(); pace.fgCpuMs += (double)(doneTick - enterTick) / 19200.0; lastExitTick = doneTick; pace.frames++;)
            active = dispatched;
            lastGenerated = dispatched;
            return true;
        }
        if (!dispatched) {
            // Reference 7.146
            XLOG("fg: dispatch failed (optical flow 0x%x, interpolation 0x%x): frame generation off\n", (unsigned)job.ofResult, (unsigned)job.fiResult);
            nvn.QueueFenceSync(queue, &cmdSync[slot], NVN_SYNC_CONDITION_ALL_GPU_COMMANDS_COMPLETE, 0);
            submitted[slot] = true;
            state = St::Failed;
            RestoreInterval(window);
            return false;
        }
        XDBG(const uint64_t presentTick = Ticks(); pace.fgCpuMs += (double)(presentTick - enterTick) / 19200.0;)   // Reference 7.147
        realPresent(queue, window, index);

        // Reference 7.148
        int next = -1;
        if (nvn.WindowAcquireTexture(window, &acquireSync, &next) != NVN_WINDOW_ACQUIRE_TEXTURE_RESULT_SUCCESS || next < 0 || next >= windowTextureCount) {
            XLOG("fg: no window texture for the real frame\n");
            XDBG(prevEndNs = 0; lastExitTick = 0;)   // Reference 7.149
            nvn.QueueFenceSync(queue, &cmdSync[slot], NVN_SYNC_CONDITION_ALL_GPU_COMMANDS_COMPLETE, 0);
            submitted[slot] = true;
            return true;
        }
        nvn.QueueWaitSync(queue, &acquireSync);
        NVNcommandBuffer* cb2 = Begin(1);
        ScaledCopy(cb2, realFull, winW, winH, windowTextures[next], winW, winH);
        nvn.CommandBufferBarrier(cb2, NVN_BARRIER_ORDER_PRIMITIVES_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT);
        nvn.CommandBufferReportCounter(cb2, NVN_COUNTER_TYPE_TIMESTAMP, stampsGpu + (size_t)slot * TIMESTAMPS * 16 + 48);
        Submit(queue, cb2);
        nvn.QueueFenceSync(queue, &cmdSync[slot], NVN_SYNC_CONDITION_ALL_GPU_COMMANDS_COMPLETE, 0);
        submitted[slot] = true;
        realPresent(queue, window, next);
        XDBG(if (cfg.fgFinish) nvn.QueueFinish(queue);   // Reference 7.150
             lastExitTick = Ticks(); pace.presentCpuMs += (double)(lastExitTick - presentTick) / 19200.0; pace.frames++;)   // Reference 7.151
        active = true;
        lastGenerated = true;
        XDBG(if (cfg.log && cfg.logEvery > 0 && frames % (uint32_t)cfg.logEvery == 0)
            XLOG("fg: frame %u: GPU %.0f us, render %dx%d, HUD-less %s (%d window draws)\n", frames, lastGpuUs, in.renderW, in.renderH,
                 hudlessOk ? "captured" : "missing", draws);)
        return true;
    }

    bool Active() { return active; }
    bool Failed() { return state == St::Failed; }
    float LastGpuUs() { return lastGpuUs; }
    float RefreshHz() { return (pacerReady || monitorOn) && vsync.ok && period ? (float)TICK_HZ / (float)period : 60.0f; }
    void StartRefreshMonitor() {
        static bool tried = false;
        if (tried || booted || pacerReady) return;   // Reference 7.159
        tried = true;
        if (!VsyncInit()) return;
        auto* thread = reinterpret_cast<nn::os::ThreadType*>(monitorThreadStorage);
        if (R_FAILED(nn::os::CreateThread(thread, Monitor, nullptr, monitorStack, MONITOR_STACK_BYTES, 10, -2))) { XLOG("refresh monitor: no thread\n"); return; }
        nn::os::StartThread(thread);
        monitorOn = true;
        XLOG("refresh monitor: running\n");
    }
    bool CutsceneSlow() { return cutSlow; }
    void TakeStats(Stats* out) {
        out->real = stReal.exchange(0); out->generated = stGen.exchange(0); out->genLate = stGenLate.exchange(0);
        out->realLate = stRealLate.exchange(0); out->plain = stPlain.exchange(0);
    }
    float RealFrameSeconds() { return lastRealTicks ? (float)lastRealTicks / (float)TICK_HZ : 1.0f / 30.0f; }
    int MaxMultiplier() { return booted ? genCount + 1 : 2; }
}
