#include "nvnhook.hpp"
#include <span>
#include <iterator>
#include <algorithm>
#include "debug.hpp"
#include <cstring>
#include <atomic>
#include "lib.hpp"
#include "log.hpp"
#include "menu.hpp"
#include "fsr.hpp"
#include "drawhook.hpp"
#include "fg.hpp"
#include "fps.hpp"
#include "game.hpp"
#include "boot.hpp"
#ifdef XC3FSR_DEBUG
#include "gputrace.hpp"
#include "census.hpp"
#include "shaderdump.hpp"
#endif

namespace nvnhook {
    XDBG(int g_rtTrace = 0;)
    Procs nvn{};

    namespace {
        PFNNVNDEVICEGETPROCADDRESSPROC realGetProcAddress = nullptr;
        PFNNVNDEVICEINITIALIZEPROC realDeviceInitialize = nullptr;
        PFNNVNCOMMANDBUFFERSETTEXTUREPOOLPROC realSetTexturePool = nullptr;
        PFNNVNCOMMANDBUFFERSETSAMPLERPOOLPROC realSetSamplerPool = nullptr;
        PFNNVNQUEUEPRESENTTEXTUREPROC realPresentTexture = nullptr;
        PFNNVNWINDOWBUILDERSETTEXTURESPROC realWindowSetTextures = nullptr;
        PFNNVNCOMMANDBUFFERSETRENDERTARGETSPROC realSetRenderTargets = nullptr;
        PFNNVNCOMMANDBUFFERCOPYTEXTURETOTEXTUREPROC realCopyTexture = nullptr;
        // Reference 32.1
        typedef void (*PFNWINDOWBUILDERSETNUMACTIVE)(NVNwindowBuilder*, int);
        typedef void (*PFNWINDOWSETNUMACTIVE)(NVNwindow*, int);
        PFNNVNWINDOWINITIALIZEPROC realWindowInitialize = nullptr;
        PFNNVNWINDOWFINALIZEPROC realWindowFinalize = nullptr;
        PFNNVNWINDOWACQUIRETEXTUREPROC realWindowAcquire = nullptr;
        PFNNVNQUEUEACQUIRETEXTUREPROC realQueueAcquire = nullptr;
        PFNWINDOWBUILDERSETNUMACTIVE realBuilderSetNumActive = nullptr;
        PFNWINDOWSETNUMACTIVE realWindowSetNumActive = nullptr;

        NVNdevice* device = nullptr;
        bool procsReady = false;
        bool procsFailed = false;
        volatile uint32_t presents = 0;

        // Reference 32.2
        struct CmdPools { NVNcommandBuffer* cmd; const NVNtexturePool* textures; const NVNsamplerPool* samplers; };
        constexpr int MAX_CMDS = 16;
        CmdPools cmdPools[MAX_CMDS]{};
        const NVNtexturePool* lastTextures = nullptr;   // Reference 32.3
        const NVNsamplerPool* lastSamplers = nullptr;

        CmdPools* Entry(NVNcommandBuffer* cmd, bool create) {
            if (const auto e = std::ranges::find(cmdPools, cmd, &CmdPools::cmd); e != std::end(cmdPools)) return e;
            if (!create) return nullptr;
            if (const auto e = std::ranges::find(cmdPools, nullptr, &CmdPools::cmd); e != std::end(cmdPools)) { e->cmd = cmd; return e; }
            return &cmdPools[(uintptr_t)cmd / 8 % MAX_CMDS];   // Reference 32.4
        }

#ifdef XC3FSR_DEBUG
#include "debug/nvnhook_debug.inc"
#endif
        void LoadProcs() {
            if (procsReady || procsFailed || !device || !realGetProcAddress) return;
            #define XC3FSR_NVN_LOAD(name, type) \
                nvn.name = reinterpret_cast<type>(realGetProcAddress(device, "nvn" #name)); \
                if (!nvn.name) { XLOG("nvn%s missing\n", #name); procsFailed = true; return; }
            XC3FSR_NVN_PROCS(XC3FSR_NVN_LOAD)
            #undef XC3FSR_NVN_LOAD
            XDBG(if (!game::LogoOnly()) OwnPoolWrap();)   // Reference 32.5
            procsReady = true;
            XLOG("NVN functions resolved\n");
        }

        NVNboolean HookDeviceInitialize(NVNdevice* dev, const NVNdeviceBuilder* builder) {
            NVNdeviceBuilder copy = *builder;
            XDBG(if (!device && !game::LogoOnly()) DebugDeviceFlags(builder, &copy);)   // Reference 32.6
            NVNboolean ok = realDeviceInitialize(dev, &copy);
            if (ok && !device) {
                device = dev;
                XLOG("NVN device %p\n", dev);
                XDBG(if (!game::LogoOnly()) DebugDeviceReady(dev);)
            }
            return ok;
        }

        void HookSetTexturePool(NVNcommandBuffer* cmd, const NVNtexturePool* pool) {
            if (CmdPools* e = Entry(cmd, true)) e->textures = pool;
            lastTextures = pool;
            realSetTexturePool(cmd, pool);
        }

        void HookSetSamplerPool(NVNcommandBuffer* cmd, const NVNsamplerPool* pool) {
            if (CmdPools* e = Entry(cmd, true)) e->samplers = pool;
            lastSamplers = pool;
            realSetSamplerPool(cmd, pool);
        }


#ifdef XC3FSR_DEBUG
        void TraceTargets(int count, const NVNtexture* const* colors, const NVNtexture* depth) {   // Reference 32.37
            char sites[96]; int o = 0, n = 0;
            const uintptr_t main = game::Main(), end = main + game::MainTextSize;
            const uintptr_t* fp = reinterpret_cast<const uintptr_t*>(__builtin_frame_address(0));
            for (int i = 0; i < 12 && fp && n < 4; i++) {
                const uintptr_t lr = fp[1];
                if (lr >= main && lr < end) { o += snprintf(sites + o, sizeof(sites) - o, " %06lx", (unsigned long)(lr - main)); n++; }
                fp = reinterpret_cast<const uintptr_t*>(fp[0]);
            }
            const NVNtexture* c = count > 0 && colors ? colors[0] : nullptr;
            char labels[64]; fsr::TraceLabels(count, colors, depth, labels, sizeof(labels));
            XLOG("  rt %d: %s | color0 %dx%d f%d (%d) depth %dx%d | at%s\n", g_rtTrace, labels, c ? nvn.TextureGetWidth(c) : 0, c ? nvn.TextureGetHeight(c) : 0,
                 c ? nvn.TextureGetFormat(c) : 0, count, depth ? nvn.TextureGetWidth(depth) : 0, depth ? nvn.TextureGetHeight(depth) : 0, sites);
        }
#endif
        // Reference 32.33
        namespace sizes {
            constexpr int SLOTS = 64, DEPTHS = 16;
            constexpr uint32_t MAX_CALLS = 4096;
            struct Slot { std::atomic<uint32_t> key{0}, total{0}; uint32_t reported = 0, frameStart = 0, lastFrame = 0; };
            Slot viewports[SLOTS], depths[DEPTHS];
            alignas(16) NVNtexture depthTexture[DEPTHS];
            std::atomic<bool> depthReady[DEPTHS]{};
            std::atomic_flag busy = ATOMIC_FLAG_INIT;
            uint8_t replayId;
            NVNcommandBuffer* Replay() { return reinterpret_cast<NVNcommandBuffer*>(&replayId); }   // Reference 32.34
            PFNNVNCOMMANDBUFFERSETVIEWPORTPROC realViewport = nullptr, wrapperViewport = nullptr;
            PFNNVNCOMMANDBUFFERSETVIEWPORTSPROC realViewports = nullptr;
            PFNNVNCOMMANDBUFFERSETRENDERTARGETSPROC wrapperTargets = nullptr;

            int Count(Slot* slots, int n, uint32_t w, uint32_t h) {
                const uint32_t key = (w << 16) | (h & 0xFFFF);
                for (int i = 0; i < n; i++) {
                    uint32_t k = slots[i].key.load(std::memory_order_acquire);
                    if (!k && slots[i].key.compare_exchange_strong(k, key, std::memory_order_acq_rel)) k = key;
                    if (k == key) { slots[i].total.fetch_add(1, std::memory_order_relaxed); return i; }
                }
                return -1;
            }
            void HookViewport(NVNcommandBuffer* cmd, int x, int y, int w, int h) {
                if (cmd == Replay()) return;
                if (!x && !y && w > 1 && h > 1) Count(viewports, SLOTS, (uint32_t)w, (uint32_t)h);
                realViewport(cmd, x, y, w, h);
            }
            void HookViewports(NVNcommandBuffer* cmd, int first, int count, const float* v) {
                if (v) for (int i = 0; i < count; i++)
                    if (v[4 * i] == 0.0f && v[4 * i + 1] == 0.0f && v[4 * i + 2] > 1.0f && v[4 * i + 3] > 1.0f)
                        Count(viewports, SLOTS, (uint32_t)v[4 * i + 2], (uint32_t)v[4 * i + 3]);
                realViewports(cmd, first, count, v);
            }
            void OnTargets(const NVNtexture* const* colors, const NVNtexture* depth) {
                if (!colors || !depth || !nvn.TextureGetWidth || !nvn.TextureGetHeight) return;
                const int i = Count(depths, DEPTHS, (uint32_t)nvn.TextureGetWidth(depth), (uint32_t)nvn.TextureGetHeight(depth));
                if (i < 0 || depthReady[i].load(std::memory_order_acquire)) return;
                static std::atomic_flag copying = ATOMIC_FLAG_INIT;
                if (copying.test_and_set(std::memory_order_acquire)) return;
                if (!depthReady[i].load(std::memory_order_acquire)) { memcpy(&depthTexture[i], depth, sizeof(NVNtexture)); depthReady[i].store(true, std::memory_order_release); }
                copying.clear(std::memory_order_release);
            }
            void Lock() { while (busy.test_and_set(std::memory_order_acquire)) svcSleepThread(20'000); }
            void Unlock() { busy.clear(std::memory_order_release); }
            // Reference 32.35
            template <typename Send> void Fill(Slot* slots, int n, bool real, Send send) {
                for (int i = 0; i < n; i++) {
                    Slot& s = slots[i];
                    if (!s.key.load(std::memory_order_acquire)) break;
                    const uint32_t total = s.total.load(std::memory_order_relaxed), have = total - s.reported;
                    const uint32_t want = real ? total - s.frameStart : s.lastFrame;
                    for (uint32_t c = have; c < want && c < MAX_CALLS; c++) send(i, s.key.load(std::memory_order_relaxed));
                    if (real) { s.lastFrame = want; s.frameStart = total; }
                    s.reported = total;
                }
            }
            PFNNVNGENERICFUNCPTRPROC MainProc(const char* name);
            void BeforeCount(bool real) {
                if (!wrapperViewport) {
                    wrapperViewport = reinterpret_cast<PFNNVNCOMMANDBUFFERSETVIEWPORTPROC>(MainProc("nvnCommandBufferSetViewport"));
                    wrapperTargets = reinterpret_cast<PFNNVNCOMMANDBUFFERSETRENDERTARGETSPROC>(MainProc("nvnCommandBufferSetRenderTargets"));
                }
                if (!wrapperViewport || !wrapperTargets) return;
                Fill(viewports, SLOTS, real, [](int, uint32_t key) { wrapperViewport(Replay(), 0, 0, (int)(key >> 16), (int)(key & 0xFFFF)); });
                Fill(depths, DEPTHS, real, [](int i, uint32_t) {
                    static const NVNtexture* const none[1] = {nullptr};
                    if (depthReady[i].load(std::memory_order_acquire)) wrapperTargets(Replay(), 0, none, nullptr, &depthTexture[i], nullptr);
                });
            }
            PFNNVNGENERICFUNCPTRPROC Hook(const char* name, PFNNVNGENERICFUNCPTRPROC real) {
                if (!strcmp(name, "nvnCommandBufferSetViewport")) { realViewport = reinterpret_cast<PFNNVNCOMMANDBUFFERSETVIEWPORTPROC>(real); return reinterpret_cast<PFNNVNGENERICFUNCPTRPROC>(HookViewport); }
                if (!strcmp(name, "nvnCommandBufferSetViewports")) { realViewports = reinterpret_cast<PFNNVNCOMMANDBUFFERSETVIEWPORTSPROC>(real); return reinterpret_cast<PFNNVNGENERICFUNCPTRPROC>(HookViewports); }
                return nullptr;
            }
        }

        void HookSetRenderTargets(NVNcommandBuffer* cmd, int count, const NVNtexture* const* colors, const NVNtextureView* const* views,
                                  const NVNtexture* depth, const NVNtextureView* depthView) {
            if (cmd == sizes::Replay()) return;   // Reference 32.38
            sizes::OnTargets(colors, depth);
            XDBG(if (g_rtTrace > 0) { TraceTargets(count, colors, depth); g_rtTrace--; })
            fsr::OnSetRenderTargets(count, colors);
            fg::OnSetRenderTargets(cmd, count, colors, reinterpret_cast<uintptr_t>(__builtin_return_address(0)));
            XDBG(gputrace::OnTargets(cmd, count, colors, depth); fsr::ProbeTargets(cmd, count, colors);)
            realSetRenderTargets(cmd, count, colors, views, depth, depthView);
        }

        void HookCopyTexture(NVNcommandBuffer* cmd, const NVNtexture* src, const NVNtextureView* srcView, const NVNcopyRegion* srcRegion,
                             const NVNtexture* dst, const NVNtextureView* dstView, const NVNcopyRegion* dstRegion, int flags) {
            fg::OnCopyTexture(cmd, src, dst, reinterpret_cast<uintptr_t>(__builtin_return_address(0)));
            realCopyTexture(cmd, src, srcView, srcRegion, dst, dstView, dstRegion, flags);
        }

        // Reference 32.7
        PFNNVNGENERICFUNCPTRPROC MainProc(const char* name) {
            using Loader = PFNNVNGENERICFUNCPTRPROC (*)(const char*);
            const Loader loader = *reinterpret_cast<Loader*>(game::Main() + game::NvnBootstrapLoaderSlot);
            if (!loader || !device) return nullptr;
            const auto getProc = reinterpret_cast<PFNNVNDEVICEGETPROCADDRESSPROC>(loader("nvnDeviceGetProcAddress"));
            return getProc ? getProc(device, name) : nullptr;
        }
        PFNNVNGENERICFUNCPTRPROC sizes::MainProc(const char* name) { return nvnhook::MainProc(name); }
        bool fromMain = false;   // Reference 32.8
        NVNtexture* const* fromMainTextures = nullptr;   // Reference 32.9

        void HookWindowSetTextures(NVNwindowBuilder* builder, int count, NVNtexture* const* textures) {
            if (game::LogoOnly()) { menu::OnWindowTextures(count, textures); realWindowSetTextures(builder, count, textures); return; }   // Reference 32.41
            if (fromMain) { realWindowSetTextures(builder, count, fromMainTextures ? fromMainTextures : textures); return; }
            menu::OnWindowTextures(count, textures);   // Reference 32.10
            fg::OnWindowTextures(count, textures);
            int ownCount = 0;
            if (NVNtexture* const* own = fg::OwnWindowTextures(builder, count, textures, &ownCount)) {
                // Reference 32.11
                static NVNtexture* shown[8];
                for (int i = 0; i < ownCount && i < 8; i++) shown[i] = i < count ? textures[i] : own[i];
                if (const auto set = reinterpret_cast<PFNNVNWINDOWBUILDERSETTEXTURESPROC>(MainProc("nvnWindowBuilderSetTextures"))) {
                    fromMain = true; fromMainTextures = own; set(builder, ownCount, shown); fromMain = false; fromMainTextures = nullptr;
                } else realWindowSetTextures(builder, ownCount, own);
                return;
            }
            realWindowSetTextures(builder, count, textures);
        }

        NVNboolean HookWindowInitialize(NVNwindow* window, const NVNwindowBuilder* builder) {
            const NVNboolean ok = realWindowInitialize(window, builder);
            if (ok) fg::OnWindowInitialized(window, builder);
            return ok;
        }
        void HookWindowFinalize(NVNwindow* window) {
            fg::OnWindowFinalize(window);
            realWindowFinalize(window);
        }
        // Reference 32.12
        NVNwindowAcquireTextureResult HookWindowAcquire(NVNwindow* window, NVNsync* sync, int* index) {
            if (fg::OwnsWindow(window) && sync && index) return fg::AcquireOwn(sync, index);
            return realWindowAcquire(window, sync, index);
        }
        NVNqueueAcquireTextureResult HookQueueAcquire(NVNqueue* queue, NVNwindow* window, int* index) {
            if (fg::OwnsWindow(window) && queue && index) return fg::QueueAcquireOwn(queue, index);
            return realQueueAcquire(queue, window, index);
        }
        typedef void (*PFNSETINTERVAL)(NVNwindow*, int);
        typedef int (*PFNGETINTERVAL)(const NVNwindow*);
        PFNSETINTERVAL realSetInterval = nullptr;
        PFNGETINTERVAL realGetInterval = nullptr;
        void HookSetInterval(NVNwindow* window, int interval) { if (!fg::SetPresentInterval(window, interval)) realSetInterval(window, interval); }
        PFNNVNWINDOWSETCROPPROC realSetCrop = nullptr;
        void HookSetCrop(NVNwindow* window, int x, int y, int w, int h) { fsr::OnGameCrop(y, w, h); realSetCrop(window, x, y, w, h); }   // Reference 32.39
        int HookGetInterval(const NVNwindow* window) { return fg::PresentInterval(window, realGetInterval(window)); }
        void HookBuilderSetNumActive(NVNwindowBuilder* builder, int count) {
            const int n = fg::ActiveTextures(builder, nullptr, count);
            if (n != count && !fromMain)
                if (const auto set = reinterpret_cast<PFNWINDOWBUILDERSETNUMACTIVE>(MainProc("nvnWindowBuilderSetNumActiveTextures"))) {
                    fromMain = true; set(builder, n); fromMain = false; return;
                }
            realBuilderSetNumActive(builder, n);
        }
        void HookWindowSetNumActive(NVNwindow* window, int count) {
            const int n = fg::ActiveTextures(nullptr, window, count);
            if (n != count && !fromMain)
                if (const auto set = reinterpret_cast<PFNWINDOWSETNUMACTIVE>(MainProc("nvnWindowSetNumActiveTextures"))) {
                    fromMain = true; set(window, n); fromMain = false; return;
                }
            realWindowSetNumActive(window, n);
        }

        // Reference 32.13
        PFNNVNGENERICFUNCPTRPROC WindowHook(const char* name, PFNNVNGENERICFUNCPTRPROC real) {
            #define XC3FSR_WINDOW_HOOK(str, var, type, hook) \
                if (!strcmp(name, str)) { var = reinterpret_cast<type>(real); return reinterpret_cast<PFNNVNGENERICFUNCPTRPROC>(hook); }
            XC3FSR_WINDOW_HOOK("nvnWindowInitialize", realWindowInitialize, PFNNVNWINDOWINITIALIZEPROC, HookWindowInitialize)
            XC3FSR_WINDOW_HOOK("nvnWindowFinalize", realWindowFinalize, PFNNVNWINDOWFINALIZEPROC, HookWindowFinalize)
            XC3FSR_WINDOW_HOOK("nvnWindowAcquireTexture", realWindowAcquire, PFNNVNWINDOWACQUIRETEXTUREPROC, HookWindowAcquire)
            XC3FSR_WINDOW_HOOK("nvnQueueAcquireTexture", realQueueAcquire, PFNNVNQUEUEACQUIRETEXTUREPROC, HookQueueAcquire)
            XC3FSR_WINDOW_HOOK("nvnWindowBuilderSetNumActiveTextures", realBuilderSetNumActive, PFNWINDOWBUILDERSETNUMACTIVE, HookBuilderSetNumActive)
            XC3FSR_WINDOW_HOOK("nvnWindowSetNumActiveTextures", realWindowSetNumActive, PFNWINDOWSETNUMACTIVE, HookWindowSetNumActive)
            XC3FSR_WINDOW_HOOK("nvnWindowSetPresentInterval", realSetInterval, PFNSETINTERVAL, HookSetInterval)
            XC3FSR_WINDOW_HOOK("nvnWindowSetCrop", realSetCrop, PFNNVNWINDOWSETCROPPROC, HookSetCrop)
            XC3FSR_WINDOW_HOOK("nvnWindowGetPresentInterval", realGetInterval, PFNGETINTERVAL, HookGetInterval)
            #undef XC3FSR_WINDOW_HOOK
            return nullptr;
        }

        // Reference 32.14
        constexpr int PRESENT_SYNCS = 4;
        NVNsync presentSync[PRESENT_SYNCS];
        bool presentSyncReady = false;
        std::atomic<uint32_t> fencedPresent{0};   // Reference 32.15

        // Reference 32.16
        PFNNVNQUEUEPRESENTTEXTUREPROC saltyPresent = nullptr;
        bool saltyChecked = false;
        void FindWrapper(uintptr_t lr) {
            saltyChecked = true;
            const uintptr_t main = game::Main();
            if (lr >= main && lr < main + game::MainTextSize) { XLOG("present: called by the game directly (no wrapper above ours)\n"); return; }
            for (uintptr_t p = (lr & ~(uintptr_t)3) - 4, end = lr - 0x800; p > end; p -= 4) {
                const uint32_t insn = *reinterpret_cast<const uint32_t*>(p);
                if ((insn & 0xFFC07FFFu) == 0xA9807BFDu) {   // Reference 32.17
                    saltyPresent = reinterpret_cast<PFNNVNQUEUEPRESENTTEXTUREPROC>(p);
                    XLOG("present: wrapper above ours at %p (called from %p): generated images reported to it\n", (void*)p, (void*)lr);
                    return;
                }
            }
            XLOG("present: caller %p, no function start found: generated images not reported\n", (void*)lr);
        }
        void HookPresentTexture(NVNqueue* queue, NVNwindow* window, int index) {
            if (game::LogoOnly()) { menu::OnPresent(queue, window, index); realPresentTexture(queue, window, index); return; }   // Reference 32.42
            if (index < 0 && fg::IsPaceQueue(queue)) return;   // Reference 32.18
            if (!saltyChecked) FindWrapper(reinterpret_cast<uintptr_t>(__builtin_return_address(0)));
            const uint32_t n = presents + 1;
            presents = n;
            XDBG(DebugPresentGap(n); CheckQueueError(queue, n);)   // Reference 32.19
            menu::OnPresent(queue, window, index);
            fsr::OnPresentWindow(window);
            fps::OnPresent(window);   // Reference 32.20
            // Reference 32.21
            XDBG(if (OrderLogging()) XLOG("order: present %u (queue %p) begins: frame generation, then the real present\n", n, queue);)
            // Reference 32.22
            if (!fg::Present(queue, window, index, realPresentTexture)) { realPresentTexture(queue, window, index); fps::AfterPresent(window); }   // Reference 32.32
            if (!presentSyncReady && ProcsReady() && device) {
                presentSyncReady = true;
                for (NVNsync& sy : presentSync) presentSyncReady = presentSyncReady && nvn.SyncInitialize(&sy, device);
            }
            if (presentSyncReady) {
                nvn.QueueFenceSync(queue, &presentSync[n % PRESENT_SYNCS], NVN_SYNC_CONDITION_ALL_GPU_COMMANDS_COMPLETE, 0);
                fencedPresent.store(n, std::memory_order_release);
            }
            if (saltyPresent) { sizes::Lock(); sizes::BeforeCount(true); sizes::Unlock(); }   // Reference 32.36
        }

        // Reference 32.30
        PFNNVNSAMPLERBUILDERSETMAXANISOTROPYPROC realSetMaxAnisotropy = nullptr;
        PFNNVNSAMPLERBUILDERGETMINMAGFILTERPROC realGetMinMagFilter = nullptr;
        int anisoForced = -1;
        uint32_t anisoGame[17] = {};
        uint32_t anisoApplied = 0;
        void HookSetMaxAnisotropy(NVNsamplerBuilder* builder, float value) {
            if (anisoForced < 0) anisoForced = fsr::Settings().anisotropy;   // Reference 32.31
            NVNminFilter minFilter = NVN_MIN_FILTER_NEAREST;
            NVNmagFilter magFilter = NVN_MAG_FILTER_NEAREST;
            if (realGetMinMagFilter) realGetMinMagFilter(builder, &minFilter, &magFilter);
            const bool mipLinear = magFilter == NVN_MAG_FILTER_LINEAR && (minFilter == NVN_MIN_FILTER_LINEAR_MIPMAP_LINEAR || minFilter == NVN_MIN_FILTER_LINEAR_MIPMAP_NEAREST);
            XDBG(const float asked = value;)
            if (mipLinear) {
                const int g = value < 1.0f ? 1 : value > 16.0f ? 16 : (int)value;
                anisoGame[g]++;
                if (anisoForced > 0) { value = (float)(1 << anisoForced); anisoApplied++; }
            }
            XDBG(static int logged = 0; if (logged < 48) { logged++; XLOG("sampler: max anisotropy %.0f asked, min %d mag %d -> %.0f\n", (double)asked, (int)minFilter, (int)magFilter, (double)value); })
            realSetMaxAnisotropy(builder, value);
        }

        PFNNVNGENERICFUNCPTRPROC SamplerHook(const NVNdevice* dev, const char* name, PFNNVNGENERICFUNCPTRPROC real) {
            if (strcmp(name, "nvnSamplerBuilderSetMaxAnisotropy")) return nullptr;
            realSetMaxAnisotropy = reinterpret_cast<PFNNVNSAMPLERBUILDERSETMAXANISOTROPYPROC>(real);
            if (!realGetMinMagFilter && realGetProcAddress)
                realGetMinMagFilter = reinterpret_cast<PFNNVNSAMPLERBUILDERGETMINMAGFILTERPROC>(realGetProcAddress(dev, "nvnSamplerBuilderGetMinMagFilter"));
            return realGetMinMagFilter ? reinterpret_cast<PFNNVNGENERICFUNCPTRPROC>(HookSetMaxAnisotropy) : real;
        }

        PFNNVNGENERICFUNCPTRPROC LogoHook(const char* name, PFNNVNGENERICFUNCPTRPROC real) {   // Reference 32.43
            if (!strcmp(name, "nvnWindowBuilderSetTextures")) {
                realWindowSetTextures = reinterpret_cast<PFNNVNWINDOWBUILDERSETTEXTURESPROC>(real);
                return reinterpret_cast<PFNNVNGENERICFUNCPTRPROC>(HookWindowSetTextures);
            }
            if (!strcmp(name, "nvnQueuePresentTexture")) {
                realPresentTexture = reinterpret_cast<PFNNVNQUEUEPRESENTTEXTUREPROC>(real);
                return reinterpret_cast<PFNNVNGENERICFUNCPTRPROC>(HookPresentTexture);
            }
            // Reference 32.44
            if (!strcmp(name, "nvnWindowSetCrop")) {
                realSetCrop = reinterpret_cast<PFNNVNWINDOWSETCROPPROC>(real);
                return reinterpret_cast<PFNNVNGENERICFUNCPTRPROC>(HookSetCrop);
            }
            return real;
        }

        PFNNVNGENERICFUNCPTRPROC HookGetProcAddress(const NVNdevice* dev, const char* name) {
            PFNNVNGENERICFUNCPTRPROC real = realGetProcAddress(dev, name);
            if (!real || !name) return real;
            if (!strcmp(name, "nvnDeviceInitialize")) {
                realDeviceInitialize = reinterpret_cast<PFNNVNDEVICEINITIALIZEPROC>(real);
                return reinterpret_cast<PFNNVNGENERICFUNCPTRPROC>(HookDeviceInitialize);
            }
            if (!strcmp(name, "nvnDeviceGetProcAddress")) {
                return reinterpret_cast<PFNNVNGENERICFUNCPTRPROC>(HookGetProcAddress);
            }
            if (game::LogoOnly()) return LogoHook(name, real);
            if (!strcmp(name, "nvnCommandBufferSetTexturePool")) {
                realSetTexturePool = reinterpret_cast<PFNNVNCOMMANDBUFFERSETTEXTUREPOOLPROC>(real);
                return reinterpret_cast<PFNNVNGENERICFUNCPTRPROC>(HookSetTexturePool);
            }
            if (!strcmp(name, "nvnCommandBufferSetSamplerPool")) {
                realSetSamplerPool = reinterpret_cast<PFNNVNCOMMANDBUFFERSETSAMPLERPOOLPROC>(real);
                return reinterpret_cast<PFNNVNGENERICFUNCPTRPROC>(HookSetSamplerPool);
            }
            if (!strcmp(name, "nvnWindowBuilderSetTextures")) {
                realWindowSetTextures = reinterpret_cast<PFNNVNWINDOWBUILDERSETTEXTURESPROC>(real);
                return reinterpret_cast<PFNNVNGENERICFUNCPTRPROC>(HookWindowSetTextures);
            }
            if (!strcmp(name, "nvnCommandBufferCopyTextureToTexture")) {
                realCopyTexture = reinterpret_cast<PFNNVNCOMMANDBUFFERCOPYTEXTURETOTEXTUREPROC>(real);
                return reinterpret_cast<PFNNVNGENERICFUNCPTRPROC>(HookCopyTexture);
            }
            if (!strcmp(name, "nvnCommandBufferSetRenderTargets")) {
                realSetRenderTargets = reinterpret_cast<PFNNVNCOMMANDBUFFERSETRENDERTARGETSPROC>(real);
                return reinterpret_cast<PFNNVNGENERICFUNCPTRPROC>(HookSetRenderTargets);
            }
            if (!strcmp(name, "nvnQueuePresentTexture")) {
                realPresentTexture = reinterpret_cast<PFNNVNQUEUEPRESENTTEXTUREPROC>(real);
                return reinterpret_cast<PFNNVNGENERICFUNCPTRPROC>(HookPresentTexture);
            }
            if (PFNNVNGENERICFUNCPTRPROC w = WindowHook(name, real)) return w;
            if (PFNNVNGENERICFUNCPTRPROC a = SamplerHook(dev, name, real)) return a;
            XDBG(if (PFNNVNGENERICFUNCPTRPROC d = DebugProcHook(name, real)) { if (PFNNVNGENERICFUNCPTRPROC v = sizes::Hook(name, d)) return v; return d; })
            if (PFNNVNGENERICFUNCPTRPROC v = sizes::Hook(name, real)) return v;
            return drawhook::Wrap(name, real);   // Reference 32.23
        }
    }

    HOOK_DEFINE_TRAMPOLINE(BootstrapLoader) {
        static PFNNVNGENERICFUNCPTRPROC Callback(const char* name) {
            PFNNVNGENERICFUNCPTRPROC real = Orig(name);
            if (real && name && !strcmp(name, "nvnDeviceGetProcAddress")) {
                realGetProcAddress = reinterpret_cast<PFNNVNDEVICEGETPROCADDRESSPROC>(real);
                return reinterpret_cast<PFNNVNGENERICFUNCPTRPROC>(HookGetProcAddress);
            }
            if (real && name && !strcmp(name, "nvnDeviceInitialize")) {
                realDeviceInitialize = reinterpret_cast<PFNNVNDEVICEINITIALIZEPROC>(real);
                return reinterpret_cast<PFNNVNGENERICFUNCPTRPROC>(HookDeviceInitialize);
            }
            if (game::LogoOnly()) return real && name ? LogoHook(name, real) : real;
            // Reference 32.24
            if (real && name && !strcmp(name, "nvnWindowBuilderSetTextures")) {
                realWindowSetTextures = reinterpret_cast<PFNNVNWINDOWBUILDERSETTEXTURESPROC>(real);
                return reinterpret_cast<PFNNVNGENERICFUNCPTRPROC>(HookWindowSetTextures);
            }
            if (real && name && !strcmp(name, "nvnCommandBufferCopyTextureToTexture")) {
                realCopyTexture = reinterpret_cast<PFNNVNCOMMANDBUFFERCOPYTEXTURETOTEXTUREPROC>(real);
                return reinterpret_cast<PFNNVNGENERICFUNCPTRPROC>(HookCopyTexture);
            }
            if (real && name && !strcmp(name, "nvnCommandBufferSetRenderTargets")) {
                realSetRenderTargets = reinterpret_cast<PFNNVNCOMMANDBUFFERSETRENDERTARGETSPROC>(real);
                return reinterpret_cast<PFNNVNGENERICFUNCPTRPROC>(HookSetRenderTargets);
            }
            if (real && name && !strcmp(name, "nvnQueuePresentTexture")) {
                realPresentTexture = reinterpret_cast<PFNNVNQUEUEPRESENTTEXTUREPROC>(real);
                return reinterpret_cast<PFNNVNGENERICFUNCPTRPROC>(HookPresentTexture);
            }
            if (real && name) if (PFNNVNGENERICFUNCPTRPROC w = WindowHook(name, real)) return w;
            if (real && name) if (PFNNVNGENERICFUNCPTRPROC a = SamplerHook(device, name, real)) return a;
            if (real && name) if (PFNNVNGENERICFUNCPTRPROC v = sizes::Hook(name, real)) return v;
            return real && name ? drawhook::Wrap(name, real) : real;
        }
    };

#ifdef XC3FSR_DEBUG
#include "debug/nvnhook_debug_api.inc"
#endif
    uintptr_t FindSymbol(const char* name) {
        using exl::util::ModuleIndex;
        for (int i = static_cast<int>(ModuleIndex::Start); i < static_cast<int>(ModuleIndex::End); i++) {
            const auto index = static_cast<ModuleIndex>(i);
            if (index == ModuleIndex::Main || index == exl::util::mem_layout::s_SelfModuleIdx) continue;
            if (!exl::util::HasModule(index)) continue;
            const Elf_Sym* sym = exl::reloc::GetSymbol(index, name);
            if (sym && sym->st_value) return exl::util::GetModuleInfo(index).m_Total.m_Start + sym->st_value;
        }
        return 0;
    }

    void ReportShown(NVNqueue* queue, NVNwindow* window) {
        if (!saltyPresent) return;
        sizes::Lock();
        sizes::BeforeCount(false);   // Reference 32.40
        saltyPresent(queue, window, -1);   // Reference 32.25
        sizes::Unlock();
    }

    void Install() {
        const uintptr_t loader = FindSymbol("nvnBootstrapLoader");
        if (!loader) { XLOG("nvnBootstrapLoader not found\n"); return; }
        BootstrapLoader::InstallAtPtr(loader);
        XLOG("nvnBootstrapLoader hooked at %lx\n", (unsigned long)loader);
    }

    NVNdevice* Device() { return device; }

    int GameAnisotropy() {
        int best = 0;
        for (int i = 1; i <= 16; i++) if (anisoGame[i] > anisoGame[best]) best = i;
        return best;
    }
    int AnisotropyApplied() { return (int)anisoApplied; }

    bool ProcsReady() {
        LoadProcs();
        return procsReady;
    }

    bool GamePools(NVNcommandBuffer* cmd, const NVNtexturePool** textures, const NVNsamplerPool** samplers) {
        CmdPools* e = Entry(cmd, false);
        *textures = e && e->textures ? e->textures : lastTextures;   // Reference 32.26
        *samplers = e && e->samplers ? e->samplers : lastSamplers;
        return *textures && *samplers;
    }


    uint32_t PresentCount() { return presents; }
    void MarkFsr([[maybe_unused]] NVNcommandBuffer* cmd) { XDBG(if (RecState* r = Rec(cmd)) r->fsr = true;) }   // Reference 32.27

    bool FramesDoneSince(uint32_t mark) {
        // Reference 32.28
        const uint32_t f = fencedPresent.load(std::memory_order_acquire);
        if (!presentSyncReady || f < mark + 3) return false;
        const uint32_t oldest = f - PRESENT_SYNCS + 1, need = mark + 2 > oldest ? mark + 2 : oldest;   // Reference 32.29
        return nvn.SyncWait(&presentSync[need % PRESENT_SYNCS], 0) != NVN_SYNC_WAIT_RESULT_TIMEOUT_EXPIRED;
    }
}
