// Reference 55.1
        PFNNVNMEMORYPOOLINITIALIZEPROC ownPoolInit = nullptr;   // Reference 55.2
        NVNboolean OwnPoolInit(NVNmemoryPool* pool, const NVNmemoryPoolBuilder* builder);
        PFNNVNTEXTUREINITIALIZEPROC ownTexInitFwd = nullptr;
        NVNboolean OwnTexInit(NVNtexture* tex, const NVNtextureBuilder* b);
        void OwnTexFinalize(NVNtexture* tex);
        PFNNVNTEXTUREFINALIZEPROC ownTexFinalizeFwd = nullptr;
        // Reference 55.3
        std::atomic<int> debugMessages{0};
        struct DebugId { int id; int count; };
        DebugId debugIds[64];
        int debugIdCount = 0;

        void DebugCallback(NVNdebugCallbackSource source, NVNdebugCallbackType type, int id, NVNdebugCallbackSeverity severity,
                           const unsigned char* message, void*) {
            if (debugMessages.load() >= 400) return;
            int* count = nullptr;
            for (int i = 0; i < debugIdCount && !count; i++) if (debugIds[i].id == id) count = &debugIds[i].count;
            if (!count && debugIdCount < 64) { debugIds[debugIdCount] = {id, 0}; count = &debugIds[debugIdCount++].count; }
            if (count && ++*count > 3) return;
            debugMessages++;
            XLOG("nvn debug: present %u, source %d type %d id %d severity %d: %s\n", presents, (int)source, (int)type, id, (int)severity,
                 message ? reinterpret_cast<const char*>(message) : "");
        }

        void DebugDeviceFlags(const NVNdeviceBuilder* builder, NVNdeviceBuilder* copy) {
            const int level = fsr::Settings().nvnDebug;
            if (level <= 0) return;
            typedef int (*GetFlags)(const NVNdeviceBuilder*);
            auto getFlags = reinterpret_cast<GetFlags>(realGetProcAddress(nullptr, "nvnDeviceBuilderGetFlags"));
            auto setFlags = reinterpret_cast<PFNNVNDEVICEBUILDERSETFLAGSPROC>(realGetProcAddress(nullptr, "nvnDeviceBuilderSetFlags"));
            const int levels[5] = {0, NVN_DEVICE_FLAG_DEBUG_ENABLE_LEVEL_1, NVN_DEVICE_FLAG_DEBUG_ENABLE_LEVEL_2,
                                   NVN_DEVICE_FLAG_DEBUG_ENABLE_LEVEL_2 | NVN_DEVICE_FLAG_DEBUG_ENABLE_LEVEL_3,
                                   NVN_DEVICE_FLAG_DEBUG_ENABLE_LEVEL_2 | NVN_DEVICE_FLAG_DEBUG_ENABLE_LEVEL_3 | NVN_DEVICE_FLAG_DEBUG_ENABLE_LEVEL_4};
            const int old = getFlags ? getFlags(builder) : 0;
            if (setFlags) setFlags(copy, old | levels[level > 4 ? 4 : level]);
            XLOG("nvn_debug %d: device flags 0x%x -> 0x%x (%s)\n", level, old, old | levels[level > 4 ? 4 : level],
                 setFlags ? "set" : "nvnDeviceBuilderSetFlags missing");
        }
        void DebugDeviceReady(NVNdevice* dev) {
            if (fsr::Settings().nvnDebug <= 0) return;
            int supported = -1;
            auto getInteger = reinterpret_cast<PFNNVNDEVICEGETINTEGERPROC>(realGetProcAddress(dev, "nvnDeviceGetInteger"));
            if (getInteger) getInteger(dev, NVN_DEVICE_INFO_SUPPORTS_DEBUG_LAYER, &supported);
            auto install = reinterpret_cast<PFNNVNDEVICEINSTALLDEBUGCALLBACKPROC>(realGetProcAddress(dev, "nvnDeviceInstallDebugCallback"));
            if (install) install(dev, DebugCallback, nullptr, 1);
            XLOG("nvn_debug: debug layer supported %d, callback %s\n", supported, install ? "installed" : "missing");
        }
        // Reference 55.4
        PFNNVNCOMMANDBUFFERBEGINRECORDINGPROC realBeginRecording = nullptr;
        PFNNVNCOMMANDBUFFERENDRECORDINGPROC realEndRecording = nullptr;
        PFNNVNQUEUESUBMITCOMMANDSPROC realSubmit = nullptr;
        struct RecState { std::atomic<NVNcommandBuffer*> cmd; bool fsr; };
        RecState recStates[16];
        struct HandleFsr { NVNcommandHandle handle; bool fsr; };
        HandleFsr handleFsr[64];
        std::atomic<uint32_t> handleNext{0};
        bool OrderLogging() { const uint32_t p = presents; return fsr::Settings().log && p >= 600 && p < 608; }
        RecState* Rec(NVNcommandBuffer* cmd) {
            for (RecState& r : recStates) if (r.cmd.load(std::memory_order_relaxed) == cmd) return &r;
            for (RecState& r : recStates) { NVNcommandBuffer* e = nullptr; if (r.cmd.compare_exchange_strong(e, cmd) || e == cmd) return &r; }
            return nullptr;
        }
        void HookBeginRecording(NVNcommandBuffer* cmd) { if (RecState* r = Rec(cmd)) r->fsr = false; realBeginRecording(cmd); }
        NVNcommandHandle HookEndRecording(NVNcommandBuffer* cmd) {
            const NVNcommandHandle h = realEndRecording(cmd);
            RecState* r = Rec(cmd);
            handleFsr[handleNext.fetch_add(1) % 64] = {h, r && r->fsr};
            return h;
        }
        void HookSubmit(NVNqueue* queue, int count, const NVNcommandHandle* handles) {
            if (OrderLogging()) {
                int withFsr = 0;
                for (int i = 0; i < count; i++) for (const HandleFsr& e : handleFsr) if (e.handle == handles[i] && e.fsr) withFsr++;
                uint64_t tls; asm volatile("mrs %0, tpidrro_el0" : "=r"(tls));
                XLOG("order: present %u: queue %p submit %d handles, %d with FSR (thread tls %lx)\n", presents, queue, count, withFsr, (unsigned long)tls);
            }
            realSubmit(queue, count, handles);
        }

        // Reference 55.5
        struct PoolEntry { const NVNmemoryPool* pool; uint64_t gpu, size; uintptr_t caller; uint32_t born, died, flags; };
        constexpr int MAX_POOLS = 2048;
        PoolEntry poolMap[MAX_POOLS];
        int poolCount = 0;
        std::atomic_flag poolLock = ATOMIC_FLAG_INIT;
        PFNNVNMEMORYPOOLINITIALIZEPROC realPoolInit = nullptr;
        PFNNVNMEMORYPOOLFINALIZEPROC realPoolFinalize = nullptr;   // Reference 55.6
        PFNNVNMEMORYPOOLGETBUFFERADDRESSPROC poolGpu = nullptr;
        PFNNVNMEMORYPOOLGETSIZEPROC poolSize = nullptr;
        PFNNVNMEMORYPOOLGETFLAGSPROC poolFlags = nullptr;

        std::atomic<uint64_t> mapTicks{0};   // Reference 55.7
        struct MapTimer {
            uint64_t t0;
            MapTimer() { asm volatile("mrs %0, cntpct_el0" : "=r"(t0)); }
            ~MapTimer() { uint64_t t; asm volatile("mrs %0, cntpct_el0" : "=r"(t)); mapTicks += t - t0; }
        };
        bool PoolMapOn() { const fsr::Config& c = fsr::Settings(); return (c.log && c.gpuTrace) || c.dumpTmaaShader; }
        void PoolMapProcs() {
            if (poolGpu || !realGetProcAddress) return;
            poolSize = reinterpret_cast<PFNNVNMEMORYPOOLGETSIZEPROC>(realGetProcAddress(nullptr, "nvnMemoryPoolGetSize"));
            poolFlags = reinterpret_cast<PFNNVNMEMORYPOOLGETFLAGSPROC>(realGetProcAddress(nullptr, "nvnMemoryPoolGetFlags"));
            poolGpu = reinterpret_cast<PFNNVNMEMORYPOOLGETBUFFERADDRESSPROC>(realGetProcAddress(nullptr, "nvnMemoryPoolGetBufferAddress"));
        }
        void PoolMapAdd(const NVNmemoryPool* pool, uintptr_t caller) {
            PoolMapProcs();
            if (!poolGpu || !poolSize || !poolFlags) return;
            const PoolEntry e{pool, (uint64_t)poolGpu(pool), (uint64_t)poolSize(pool), caller, presents, 0, (uint32_t)poolFlags(pool)};
            while (poolLock.test_and_set(std::memory_order_acquire)) {}
            int slot = -1;
            for (int i = 0; i < poolCount; i++) if (poolMap[i].died && poolMap[i].pool == pool && poolMap[i].gpu == e.gpu) { slot = i; break; }
            if (slot < 0 && poolCount < MAX_POOLS) slot = poolCount++;
            if (slot >= 0) poolMap[slot] = e;
            poolLock.clear(std::memory_order_release);
        }
        void PoolMapRemove(const NVNmemoryPool* pool) {
            while (poolLock.test_and_set(std::memory_order_acquire)) {}
            for (int i = 0; i < poolCount; i++) if (poolMap[i].pool == pool && !poolMap[i].died) poolMap[i].died = presents ? presents : 1;
            poolLock.clear(std::memory_order_release);
        }
        NVNboolean HookPoolInit(NVNmemoryPool* pool, const NVNmemoryPoolBuilder* builder) {
            const NVNboolean ok = realPoolInit(pool, builder);
            if (ok && PoolMapOn()) PoolMapAdd(pool, (uintptr_t)__builtin_return_address(0));
            return ok;
        }
        void HookPoolFinalize(NVNmemoryPool* pool) {
            if (PoolMapOn()) PoolMapRemove(pool);
            realPoolFinalize(pool);
        }
        NVNboolean OwnPoolInit(NVNmemoryPool* pool, const NVNmemoryPoolBuilder* builder) {
            const NVNboolean ok = ownPoolInit(pool, builder);
            if (ok && PoolMapOn()) PoolMapAdd(pool, 0);
            return ok;
        }

        // Reference 55.8
        typedef const NVNmemoryPool* (*PFNTEXBUILDERPOOL)(const NVNtextureBuilder*);   // Reference 55.9
        struct TexEntry { const NVNtexture* tex; uint64_t gpu; uint32_t size, caller, born, died; uint16_t w, h, format, flags; uint32_t bt[3]; };
        constexpr int TEX_SLOTS = 32768;   // Reference 55.10
        TexEntry* texMap = nullptr;        // Reference 55.11
        bool texMapFailed = false;
        PFNNVNTEXTUREINITIALIZEPROC realTexInit = nullptr;
        PFNNVNTEXTUREFINALIZEPROC realTexFinalize = nullptr;
        PFNTEXBUILDERPOOL texBuilderPool = nullptr;
        PFNNVNTEXTUREBUILDERGETMEMORYOFFSETPROC texBuilderOffset = nullptr;
        PFNNVNTEXTUREBUILDERGETSTORAGESIZEPROC texBuilderSize = nullptr;
        PFNNVNTEXTUREBUILDERGETWIDTHPROC texBuilderW = nullptr;
        PFNNVNTEXTUREBUILDERGETHEIGHTPROC texBuilderH = nullptr;
        PFNNVNTEXTUREBUILDERGETFORMATPROC texBuilderFormat = nullptr;
        PFNNVNTEXTUREBUILDERGETFLAGSPROC texBuilderFlags = nullptr;

        // Reference 55.12
        __attribute__((noinline, optimize("no-omit-frame-pointer"))) void Callers(uint32_t out[3]) {
            const auto& m = exl::util::GetMainModuleInfo().m_Total;
            const uintptr_t* fp = reinterpret_cast<const uintptr_t*>(__builtin_frame_address(0));
            int n = 0;
            for (int i = 0; i < 10 && fp && n < 3; i++) {
                const uintptr_t ret = fp[1];
                if (m.InRange(ret)) out[n++] = (uint32_t)(ret - m.m_Start);
                const uintptr_t* next = reinterpret_cast<const uintptr_t*>(fp[0]);
                if (next <= fp || (uintptr_t)(next - fp) > 0x20000 / 8 || ((uintptr_t)next & 15)) break;
                fp = next;
            }
            for (; n < 3; n++) out[n] = 0;
        }
        int overlapLines = 0;
        uint64_t overlapKeys[40];
        void TexDesc(const char* what, const TexEntry& t) {
            XLOG("    %s %ux%u format 0x%x flags 0x%x gpu 0x%lx..0x%lx (0x%x), made at present %u, callers main+%x < %x < %x (finalized: its finalizer's)%s\n", what, t.w, t.h,
                 t.format, t.flags, (unsigned long)t.gpu, (unsigned long)(t.gpu + t.size), t.size, t.born, t.bt[0], t.bt[1], t.bt[2],
                 t.died ? " (finalized)" : "");
        }
        // Reference 55.13
        void LogOverlaps(const TexEntry& e, const char* event) {
            if (!e.gpu || overlapLines >= 40) return;
            for (int i = 0; i < TEX_SLOTS && overlapLines < 40; i++) {
                const TexEntry& o = texMap[i];
                if (!o.tex || o.tex == e.tex || o.died || !o.gpu || o.gpu + o.size <= e.gpu || o.gpu >= e.gpu + e.size) continue;
                if (o.gpu == e.gpu && o.size == e.size) continue;   // Reference 55.14
                // Reference 55.15
                const uint64_t key = ((uint64_t)e.bt[0] << 32 | o.bt[0]) ^ ((uint64_t)e.w << 48 | (uint64_t)o.w << 32 | (uint64_t)e.h << 16 | o.h) ^ (uint64_t)(event[0] == 'f');
                if (std::ranges::contains(std::span(overlapKeys, (size_t)overlapLines), key)) continue;
                overlapKeys[overlapLines] = key;
                XLOG("texture overlap at present %u (%s):\n", presents, event);
                TexDesc(event, e);
                TexDesc("live", o);
                overlapLines++;
            }
        }
        TexEntry* TexSlot(const NVNtexture* tex, bool create) {
            uint32_t h = (uint32_t)(((uintptr_t)tex >> 3) * 2654435761u) & (TEX_SLOTS - 1);
            for (int n = 0; n < TEX_SLOTS; n++, h = (h + 1) & (TEX_SLOTS - 1)) {
                if (texMap[h].tex == tex) return &texMap[h];
                if (!texMap[h].tex) return create ? &texMap[h] : nullptr;
            }
            return nullptr;   // Reference 55.16
        }
        void TexMapAdd(const NVNtexture* tex, const NVNtextureBuilder* b, uintptr_t caller, const uint32_t bt[3]) {
            const MapTimer _;   // Reference 55.17
            if (!texMap && !texMapFailed) {
                texMap = static_cast<TexEntry*>(boot::GameHeap(sizeof(TexEntry) * TEX_SLOTS, 16));
                if (texMap) memset(texMap, 0, sizeof(TexEntry) * TEX_SLOTS); else texMapFailed = true;
            }
            if (!texMap) return;
            if (!texBuilderPool) {
                texBuilderOffset = reinterpret_cast<PFNNVNTEXTUREBUILDERGETMEMORYOFFSETPROC>(realGetProcAddress(nullptr, "nvnTextureBuilderGetMemoryOffset"));
                texBuilderSize = reinterpret_cast<PFNNVNTEXTUREBUILDERGETSTORAGESIZEPROC>(realGetProcAddress(nullptr, "nvnTextureBuilderGetStorageSize"));
                texBuilderW = reinterpret_cast<PFNNVNTEXTUREBUILDERGETWIDTHPROC>(realGetProcAddress(nullptr, "nvnTextureBuilderGetWidth"));
                texBuilderH = reinterpret_cast<PFNNVNTEXTUREBUILDERGETHEIGHTPROC>(realGetProcAddress(nullptr, "nvnTextureBuilderGetHeight"));
                texBuilderFormat = reinterpret_cast<PFNNVNTEXTUREBUILDERGETFORMATPROC>(realGetProcAddress(nullptr, "nvnTextureBuilderGetFormat"));
                texBuilderFlags = reinterpret_cast<PFNNVNTEXTUREBUILDERGETFLAGSPROC>(realGetProcAddress(nullptr, "nvnTextureBuilderGetFlags"));
                texBuilderPool = reinterpret_cast<PFNTEXBUILDERPOOL>(realGetProcAddress(nullptr, "nvnTextureBuilderGetMemoryPool"));
            }
            if (!texBuilderPool || !texBuilderOffset || !texBuilderSize || !texBuilderW || !texBuilderH || !texBuilderFormat || !texBuilderFlags) return;
            const NVNmemoryPool* pool = texBuilderPool(b);
            uint64_t base = 0;
            const auto& m = exl::util::GetMainModuleInfo().m_Total;
            while (poolLock.test_and_set(std::memory_order_acquire)) {}
            for (int i = 0; i < poolCount; i++) if (poolMap[i].pool == pool && !poolMap[i].died) { base = poolMap[i].gpu; break; }
            if (TexEntry* e = TexSlot(tex, true)) {
                *e = TexEntry{tex, base ? base + (uint64_t)texBuilderOffset(b) : 0, (uint32_t)texBuilderSize(b),
                              m.InRange(caller) ? (uint32_t)(caller - m.m_Start) : 0, presents, 0, (uint16_t)texBuilderW(b),
                              (uint16_t)texBuilderH(b), (uint16_t)texBuilderFormat(b), (uint16_t)texBuilderFlags(b), {bt[0], bt[1], bt[2]}};
                LogOverlaps(*e, "made");
            }
            poolLock.clear(std::memory_order_release);
        }
        void TexMapRemove(const NVNtexture* tex) {
            const MapTimer _;   // Reference 55.18
            if (!texMap) return;
            while (poolLock.test_and_set(std::memory_order_acquire)) {}
            if (TexEntry* e = TexSlot(tex, false))
                if (!e->died) {
                    Callers(e->bt);   // Reference 55.19
                    LogOverlaps(*e, "finalized");
                    e->died = presents ? presents : 1;
                }
            poolLock.clear(std::memory_order_release);
        }
        NVNboolean HookTexInit(NVNtexture* tex, const NVNtextureBuilder* b) {
            const NVNboolean ok = realTexInit(tex, b);
            if (ok && PoolMapOn()) { uint32_t bt[3]; Callers(bt); TexMapAdd(tex, b, (uintptr_t)__builtin_return_address(0), bt); }
            return ok;
        }
        void HookTexFinalize(NVNtexture* tex) { if (PoolMapOn()) TexMapRemove(tex); realTexFinalize(tex); }
        NVNboolean OwnTexInit(NVNtexture* tex, const NVNtextureBuilder* b) {
            const NVNboolean ok = ownTexInitFwd(tex, b);
            if (ok && PoolMapOn()) { const uint32_t bt[3] = {0, 0, 0}; TexMapAdd(tex, b, 0, bt); }
            return ok;
        }
        void OwnTexFinalize(NVNtexture* tex) { if (PoolMapOn()) TexMapRemove(tex); ownTexFinalizeFwd(tex); }

        // Reference 55.20
        void TexLines(uint64_t lo, uint64_t hi) {
            if (!texMap) { XLOG("    (no texture map)\n"); return; }
            int n = 0;
            for (int i = 0; i < TEX_SLOTS && n < 12; i++) {
                const TexEntry& t = texMap[i];
                if (!t.tex || !t.gpu || t.gpu + t.size <= lo || t.gpu >= hi) continue;
                XLOG("    texture %p gpu 0x%lx..0x%lx %ux%u format 0x%x flags 0x%x from %s+%x, made at present %u, %s %u\n", t.tex,
                     (unsigned long)t.gpu, (unsigned long)(t.gpu + t.size), t.w, t.h, t.format, t.flags, t.caller ? "main" : "xc3fsr",
                     t.caller, t.born, t.died ? "finalized at present" : "alive", t.died);
                n++;
            }
            if (!n) XLOG("    no texture there\n");
        }

        void PoolLine(const char* what, const PoolEntry& e) {
            const auto& m = exl::util::GetMainModuleInfo().m_Total;
            char who[32];
            if (!e.caller) strcpy(who, "xc3fsr");
            else if (m.InRange(e.caller)) snprintf(who, sizeof(who), "main+%lx", (unsigned long)(e.caller - m.m_Start));
            else snprintf(who, sizeof(who), "%lx", (unsigned long)e.caller);
            XLOG("  %s pool %p gpu 0x%lx..0x%lx (0x%lx bytes) flags 0x%x from %s, made at present %u, %s %u\n", what, e.pool, (unsigned long)e.gpu,
                 (unsigned long)(e.gpu + e.size), (unsigned long)e.size, e.flags, who, e.born, e.died ? "finalized at present" : "alive", e.died);
        }
        void PoolMapLookup(uint64_t address) {
            if (!PoolMapOn()) return;
            while (poolLock.test_and_set(std::memory_order_acquire)) {}
            int hits = 0;
            for (int i = 0; i < poolCount; i++) {
                const PoolEntry& e = poolMap[i];
                if (address >= e.gpu && address < e.gpu + e.size) { PoolLine("IN", e); hits++; }
            }
            if (!hits) XLOG("  0x%lx is in no pool's buffer range (%d pools known)\n", (unsigned long)address, poolCount);
            // Reference 55.21
            for (int i = 0; i < poolCount; i++) {
                const PoolEntry& e = poolMap[i];
                for (uint64_t k = 1; k <= 3; k++) {
                    if (address < e.gpu + k * e.size || address >= e.gpu + (k + 1) * e.size) continue;
                    const uint64_t off = address - e.gpu - k * e.size;
                    XLOG("  as view %lu of pool %p: offset 0x%lx\n", (unsigned long)k, e.pool, (unsigned long)off);
                    TexLines(e.gpu + off, e.gpu + off + 1);
                }
            }
            XLOG("  textures at the address itself:\n");
            TexLines(address, address + 1);
            // Reference 55.22
            XLOG("  all pools by GPU address:\n");
            uint64_t last = 0;
            for (int n = 0; n < poolCount; n++) {
                int next = -1;
                for (int i = 0; i < poolCount; i++)
                    if ((poolMap[i].gpu > last || (n == 0 && poolMap[i].gpu >= last)) && (next < 0 || poolMap[i].gpu < poolMap[next].gpu)) next = i;
                if (next < 0) break;
                PoolLine("", poolMap[next]);
                last = poolMap[next].gpu;
            }
            poolLock.clear(std::memory_order_release);
        }

        // Reference 55.23
        PFNNVNPROGRAMSETSHADERSPROC realSetShaders = nullptr;
        NVNboolean HookSetShaders(NVNprogram* program, int count, const NVNshaderData* data) {
            const NVNboolean ok = realSetShaders(program, count, data);
            if (ok && fsr::Settings().dumpTmaaShader) shaderdump::OnSetShaders(program, count, data);
            return ok;
        }

        // Reference 55.24
        void CheckQueueError(NVNqueue* queue, uint32_t present) {
            static int logged = 0;
            if (logged >= 4 || !ProcsReady()) return;
            alignas(16) uint64_t info[32] = {};
            const NVNqueueGetErrorResult r = nvn.QueueGetError(queue, reinterpret_cast<NVNqueueErrorInfo*>(info));
            if (r == NVN_QUEUE_GET_ERROR_RESULT_GPU_NO_ERROR) return;
            logged++;
            static const char* const names[] = {"none", "unknown", "MMU fault", "PBDMA exception", "engine exception", "timeout"};
            XLOG("GPU ERROR at present %u: %s (%d); info %lx %lx %lx %lx %lx %lx %lx %lx\n", present, (int)r <= 5 ? names[(int)r] : "?", (int)r,
                 (unsigned long)info[0], (unsigned long)info[1], (unsigned long)info[2], (unsigned long)info[3],
                 (unsigned long)info[4], (unsigned long)info[5], (unsigned long)info[6], (unsigned long)info[7]);
            if (logged == 1 && r == NVN_QUEUE_GET_ERROR_RESULT_GPU_ERROR_MMU_FAULT) PoolMapLookup(info[0]);
        }

        // Reference 55.25
        void DebugPresentGap(uint32_t n) {
            {
                static uint64_t last = 0;
                uint64_t now; asm volatile("mrs %0, cntpct_el0" : "=r"(now));
                double waits[4];
                fg::TakeWaits(waits);
                const double mapMs = (double)mapTicks / 19200.0;
                mapTicks = 0;
                if (last && fsr::Settings().log && now - last > 19200000ull / 4)
                    XLOG("present gap %.0f ms before present %u: xc3fsr waited acquire %.0f, hand-over %.0f, previous frame %.0f, finalize %.0f ms; pool/texture map %.0f ms\n",
                         (double)(now - last) / 19200.0, n, waits[0], waits[1], waits[2], waits[3], mapMs);
                last = now;
            }
        }
        // Reference 55.26
        PFNNVNGENERICFUNCPTRPROC DebugProcHook(const char* name, PFNNVNGENERICFUNCPTRPROC real) {
            #define XC3FSR_DEBUG_HOOK(str, var, type, hook) \
                if (!strcmp(name, str)) { var = reinterpret_cast<type>(real); return reinterpret_cast<PFNNVNGENERICFUNCPTRPROC>(hook); }
            XC3FSR_DEBUG_HOOK("nvnCommandBufferBeginRecording", realBeginRecording, PFNNVNCOMMANDBUFFERBEGINRECORDINGPROC, HookBeginRecording)
            XC3FSR_DEBUG_HOOK("nvnCommandBufferEndRecording", realEndRecording, PFNNVNCOMMANDBUFFERENDRECORDINGPROC, HookEndRecording)
            XC3FSR_DEBUG_HOOK("nvnQueueSubmitCommands", realSubmit, PFNNVNQUEUESUBMITCOMMANDSPROC, HookSubmit)
            XC3FSR_DEBUG_HOOK("nvnMemoryPoolInitialize", realPoolInit, PFNNVNMEMORYPOOLINITIALIZEPROC, HookPoolInit)
            XC3FSR_DEBUG_HOOK("nvnMemoryPoolFinalize", realPoolFinalize, PFNNVNMEMORYPOOLFINALIZEPROC, HookPoolFinalize)
            XC3FSR_DEBUG_HOOK("nvnTextureInitialize", realTexInit, PFNNVNTEXTUREINITIALIZEPROC, HookTexInit)
            XC3FSR_DEBUG_HOOK("nvnTextureFinalize", realTexFinalize, PFNNVNTEXTUREFINALIZEPROC, HookTexFinalize)
            XC3FSR_DEBUG_HOOK("nvnProgramSetShaders", realSetShaders, PFNNVNPROGRAMSETSHADERSPROC, HookSetShaders)
            #undef XC3FSR_DEBUG_HOOK
            return nullptr;
        }
        void OwnPoolWrap() {
            ownPoolInit = nvn.MemoryPoolInitialize; nvn.MemoryPoolInitialize = OwnPoolInit;
            ownTexInitFwd = nvn.TextureInitialize; nvn.TextureInitialize = OwnTexInit;
            ownTexFinalizeFwd = nvn.TextureFinalize; nvn.TextureFinalize = OwnTexFinalize;
        }
