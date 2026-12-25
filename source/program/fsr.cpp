// Reference 16.1
#include "fsr.hpp"
#include "xc3.hpp"
#include <iterator>
#include <span>
#include <algorithm>
#include <bit>
#include "fps.hpp"
#include "boot.hpp"
#include "nnlibc.hpp"
#include <cmath>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include "lib.hpp"
#include "nn/fs.hpp"
#include "log.hpp"
#include "nvnhook.hpp"
#include "fg.hpp"
#include "fsr_passes.hpp"
#include "shader_names.hpp"
#include "census.hpp"
#include "gputrace.hpp"
#include "debug.hpp"
#include <atomic>
#include "shaders_manifest.hpp"
#include "hid.hpp"
#include "menu.hpp"
namespace nn::fs { Result DeleteFile(char const* path); }
namespace nn::mem {   // Reference 16.2
    class StandardAllocator { public: size_t GetTotalFreeSize() const; size_t GetAllocatableSize() const; };
}
namespace nn::os { Result AllocateMemoryBlock(uintptr_t* address, size_t size); void FreeMemoryBlock(uintptr_t address, size_t size); }



namespace fsr {
    // Reference 16.4
    bool g_1080p = false;   // Reference 16.5
    int MAX_RENDER_W = 1280, MAX_RENDER_H = 720;
    int DISPLAY_W = 1280, DISPLAY_H = 720;
    using nvnhook::nvn;

    namespace {
        Config cfg;
        ProfileSnapshot g_profile{};

        // Reference 16.6
#ifndef XC3FSR_ARENA_MB
#define XC3FSR_ARENA_MB 96
#endif
        constexpr size_t ARENA_BYTES = (size_t)XC3FSR_ARENA_MB << 20;
        uint8_t* arena = nullptr;   // Reference 16.7
        size_t arenaUsed = 0;

        void* GpuMemory(size_t bytes) {
            bytes = (bytes + 0xFFF) & ~(size_t)0xFFF;
            if (!arena) return nullptr;   // Reference 16.8
            if (arenaUsed + bytes > ARENA_BYTES) {
                XLOG("arena: 0x%lx bytes wanted, 0x%lx left\n", (unsigned long)bytes, (unsigned long)(ARENA_BYTES - arenaUsed));
                return nullptr;
            }
            void* p = arena + arenaUsed;
            arenaUsed += bytes;
            return p;
        }

        bool InitPool(NVNmemoryPool* pool, int flags, void* storage, size_t bytes) {
            NVNmemoryPoolBuilder b;
            nvn.MemoryPoolBuilderSetDefaults(&b);
            nvn.MemoryPoolBuilderSetDevice(&b, nvnhook::Device());
            nvn.MemoryPoolBuilderSetFlags(&b, flags);
            nvn.MemoryPoolBuilderSetStorage(&b, storage, (bytes + 0xFFF) & ~(size_t)0xFFF);
            return nvn.MemoryPoolInitialize(pool, &b);
        }

        // Reference 16.9
        enum Res {
            R_ACC1, R_ACC2, R_LUMA1, R_LUMA2, R_FP16X1, R_SHADING_CHANGE, R_NEW_LOCKS,
            R_UPSCALED1, R_UPSCALED2, R_SPD_MIPS, R_FARTHEST_MIP1, R_LUMA_HIST1, R_LUMA_HIST2,
            R_SPD_ATOMIC, R_DILATED_REACTIVE, R_DEFAULT_REACTIVITY, R_DEFAULT_EXPOSURE, R_FRAME_INFO,
            R_DILATED_MV, R_DILATED_DEPTH, R_RECON_DEPTH, R_OUTPUT,
            R_COUNT
        };
        constexpr int SPD_LEVELS = 6;          // Reference 16.10
        constexpr int MAX_EXTERNAL = 32;       // Reference 16.11

        struct ResDesc { int format; int width; int height; int levels; };

        // Reference 16.12
        constexpr int ID_TEX = 0;                          // Reference 16.13
        constexpr int ID_IMG = R_COUNT;                    // Reference 16.14
        constexpr int ID_SPD_LEVEL = 2 * R_COUNT;          // Reference 16.15
        constexpr int ID_EXTERNAL = ID_SPD_LEVEL + SPD_LEVELS;
        constexpr int ID_EXTERNAL_IMG = ID_EXTERNAL + MAX_EXTERNAL;   // Reference 16.16
        constexpr int ID_COUNT = ID_EXTERNAL_IMG + MAX_EXTERNAL;

        constexpr int SAMPLER_LINEAR = 0, SAMPLER_POINT = 1, SAMPLER_LINEAR_MIP = 2, SAMPLER_COUNT = 3;

        constexpr int SLOTS = 3;                // Reference 16.17
        constexpr int UBO_PER_SLOT = 32;
        constexpr size_t UBO_STRIDE = 512;   // Reference 16.18
        // Reference 16.20
        constexpr int PROF_POINTS = 16, PROF_SLOTS = 4, PROF_LABELS = 32, PROF_PERIOD = 300;
        constexpr int PROF_CLEARS = 30, PROF_COPY = 31;   // Reference 16.21
        static_assert(PASS_COUNT < PROF_CLEARS, "profile labels overlap the passes");
        constexpr size_t PROF_BYTES = (size_t)PROF_POINTS * PROF_SLOTS * 16;
#ifdef XC3FSR_DEBUG
        constexpr size_t PROBE_BYTES = 0x1000;   // Reference 16.19
        // Reference 16.22
        constexpr int GT_POINTS = 8, GT_SLOTS = 4;
        constexpr size_t GT_BYTES = (size_t)GT_POINTS * GT_SLOTS * 16;   // Reference 16.23
        // Reference 16.24
        constexpr int TP_POINTS = 16, TP_TEXTURES = 7;   // Reference 16.25
        constexpr size_t TP_BYTES = (size_t)TP_POINTS * TP_TEXTURES * 16;   // Reference 16.26
        // Reference 16.27
        constexpr int BP_FRAMES = 16, BP_IN = 25, BP_HIST = 9, BP_OUT = 9, BP_COLOR = 27, BP_VEL = 1, BP_DEPTH = 9, BP_TAIL = 2,
                      BP_TEXELS = BP_IN + BP_HIST + BP_OUT + BP_COLOR + BP_VEL + BP_DEPTH + BP_TAIL;   // Reference 16.28
        constexpr size_t BP_BYTES = (size_t)BP_FRAMES * BP_TEXELS * 16;   // Reference 16.29
        enum GtLabel : uint8_t { GT_RENDER_BEGIN, GT_DRAWN, GT_SHARP_BEGIN, GT_SHARP_END, GT_RENDER_END };
#endif
        // Reference 16.30

        struct External { const NVNtexture* texture; int width, height, format; int imgWidth, imgHeight, imgFormat; uint64_t address; uint32_t lastFrame; };

        struct State {
            bool deviceReady = false, deviceFailed = false, loggedColorFormat = false;
            int reservedTextures = 0, reservedSamplers = 0, textureDescriptorSize = 0, samplerDescriptorSize = 0;

            NVNmemoryPool shaderPool, dataPool;
            uint8_t* dataCpu = nullptr;
            NVNbufferAddress dataGpu = 0;
            size_t uboOffset = 0, texturePoolOffset = 0, samplerPoolOffset = 0, profOffset = 0;
            // Reference 16.31
            int profCount[PROF_SLOTS] = {}; uint8_t profLabel[PROF_SLOTS][PROF_POINTS] = {}; int profSlot = 0;
            bool shadersMissing = false;
#ifdef XC3FSR_DEBUG
            size_t probeOffset = 0, gtOffset = 0, tpOffset = 0;
            size_t bpOffset = 0; int bpCount = 0, bpX = 0, bpY = 0; uint32_t bpFirst = 0, bpLogAt = 0; float bpExposure[BP_FRAMES] = {}; bool bpSkipped[BP_FRAMES] = {};
            uint32_t tpPendingFrame = 0; int tpW = 0, tpH = 0; float tpNear = 0, tpFar = 0;
            int gtCount[GT_SLOTS] = {}; uint8_t gtLabel[GT_SLOTS][GT_POINTS] = {}; int gtSlot = 0;
            uint64_t gtDraw = 0, gtSharp = 0, gtTotal = 0; uint32_t gtFrames = 0, gtSharpFrames = 0;
#endif
            uint64_t profSum[PROF_LABELS] = {}; uint64_t profTotal = 0; uint32_t profFrames = 0;
            NVNtexturePool texturePool;
            NVNsamplerPool samplerPool;
            NVNsampler samplers[SAMPLER_COUNT];
            NVNprogram programs[PASS_COUNT];

            // Reference 16.32
            bool texturesReady = false, texturesFailed = false;
            int maxRenderW = 0, maxRenderH = 0, maxUpscaleW = 0, maxUpscaleH = 0, outputFormat = 0;
            bool outputSmall = false;   // Reference 16.33
            int lastTargetFormat = -1, lastTargetFlags = -1, lastTexW = 0, lastTexH = 0;
            bool lastColorCopyOut = false;
            NVNmemoryPool texPool;
            void* texMemory = nullptr;
            size_t texBytes = 0;
            NVNtexture tex[R_COUNT];
            ResDesc desc[R_COUNT];
            NVNtextureView spdLevelView[SPD_LEVELS];

            External external[MAX_EXTERNAL];
            uint32_t externalReused = 0, externalRegistered = 0;
            int externalCount = 0;

            // Reference 16.34
            int slot = 0;
            int uboUsed = 0;
            bool firstExecution = true;
            int resourceFrameIndex = 0;
            uint64_t lastTick = 0;
            uint32_t frames = 0;
            uint32_t sizeChanges = 0;
            bool reconReset = false; int reconW = 0, reconH = 0;   // Reference 16.275

            // Reference 16.35
            float jitter[2] = {}, prevJitter[2] = {};
            int renderSize[2] = {}, prevRenderSize[2] = {}, upscaleSize[2] = {}, prevUpscaleSize[2] = {};
            float frameIndex = 0, jitterPhaseCount = 0;

            uint64_t prevButtons = 0;
            bool loggedPools = false, loggedProjection = false;
        };
        // Reference 16.36
        constinit State g_state{};
        constexpr size_t CONFIG_MAX_BYTES = 32768;   // Reference 16.37
        // Reference 16.38
        bool g_inTmaa = false;   // Reference 16.39
        float g_tmaaBlmScale = 0.0f;
        // Reference 16.40
        struct TmaaUniforms { float param0[4], inSize[4], outSize[4], blm[4]; uint32_t have; };
        TmaaUniforms g_tmaaU = {};
        enum : uint32_t { TU_PARAM = 1, TU_IN = 2, TU_OUT = 4, TU_BLM = 8, TU_ALL = 15 };
        constexpr uint32_t U_PS_GPARAM = 0, U_PS_GINPUTSIZE = 48, U_PS_GOUTPUTSIZE = 64, U_PS_GBLMPARM = 208;
        uint32_t g_uOfs[4] = {U_PS_GPARAM, U_PS_GINPUTSIZE, U_PS_GOUTPUTSIZE, U_PS_GBLMPARM};   // Reference 16.265
        // Reference 16.41
        float g_tmaaBlock[14][4] = {};   // Reference 16.42
        void CaptureTmaaBlock(uint32_t ofs, const float* v, int vec4s, bool array) {
            if (!v || (ofs & 15) || ofs >= sizeof(g_tmaaBlock)) return;
            if (ofs == 0 && !array) return;   // Reference 16.43
            for (int i = 0; i < vec4s && ofs / 16 + i < 14; i++) memcpy(g_tmaaBlock[ofs / 16 + i], v + i * 4, 16);
        }
        void CaptureTmaaUniform(uint32_t ofs, const float* v, bool array) {
            float* dst = nullptr; uint32_t bit = 0;
            if (array && ofs == g_uOfs[0]) { dst = g_tmaaU.param0; bit = TU_PARAM; }
            else if (!array && ofs == g_uOfs[1]) { dst = g_tmaaU.inSize; bit = TU_IN; }
            else if (!array && ofs == g_uOfs[2]) { dst = g_tmaaU.outSize; bit = TU_OUT; }
            else if (!array && ofs == g_uOfs[3]) { dst = g_tmaaU.blm; bit = TU_BLM; }
            if (!dst) return;
            memcpy(dst, v, 16);
            g_tmaaU.have |= bit;
        }
        bool g_tmaaMissLogged = false;
        bool g_tmaaBlmSet = false;   // Reference 16.44
        FgInputs g_fgInputs{};
        bool g_skipArmed = false, g_drawSkipped = false, g_fsrRanLastFrame = false, g_drawSkippedNow = false, g_auxDone = false;
        // Reference 16.297
        const NVNtexture* g_colorOverride = nullptr;
        const NVNtexture* g_finalTarget = nullptr;
        bool g_inFinal = false;
        State* s = &g_state;
#ifdef XC3FSR_DEBUG
#include "debug/fsr_debug_early.inc"
#endif

        // Reference 16.45
        void ParseConfig(char* text) {
            for (char* line = strtok(text, "\r\n"); line; line = strtok(nullptr, "\r\n")) {
                while (*line == ' ' || *line == '\t') line++;
                if (*line == '#' || *line == ';' || !*line) continue;
                char* eq = strchr(line, '=');
                if (!eq) continue;
                *eq = 0;
                char* key = line;
                const char* value = eq + 1;
                for (char* e = eq - 1; e >= key && (*e == ' ' || *e == '\t'); e--) *e = 0;
                while (*value == ' ' || *value == '\t') value++;
                const float f = (float)nnlibc::Atof(value);
                if (!strcmp(key, "mode")) { cfg.mode = atoi(value); if (cfg.mode < 0 || cfg.mode >= MODE_COUNT) cfg.mode = MODE_FSR; }
                else if (!strcmp(key, "shading_change")) cfg.shadingChange = atoi(value);
                else if (!strcmp(key, "frame_generation")) cfg.frameGeneration = atoi(value);
                else if (!strcmp(key, "output_1080p")) cfg.output1080p = atoi(value);
                else if (!strcmp(key, "stats_overlay")) cfg.statsOverlay = atoi(value);
                else if (!strcmp(key, "motion_blur")) cfg.motionBlur = atoi(value);
                else if (!strcmp(key, "anisotropic_filtering")) cfg.anisotropy = std::clamp(atoi(value), 0, 4);
                else if (!strcmp(key, "fg_mode")) cfg.fgMode = atoi(value);
                else if (!strcmp(key, "fg_multiplier")) cfg.fgMultiplier = std::clamp(atoi(value), 2, 4);
                else if (!strcmp(key, "vsync_interval")) cfg.vsyncInterval = std::clamp(atoi(value), 1, 4);
                else if (!strcmp(key, "thin_feature_locks")) cfg.thinFeatureLocks = atoi(value);
                else if (!strcmp(key, "history_bilinear")) cfg.historyBilinear = atoi(value);
                else if (!strcmp(key, "luma_instability")) cfg.lumaInstability = atoi(value);
                else if (!strcmp(key, "bloom_source")) cfg.bloomSource = atoi(value);
                else if (!strcmp(key, "tmaa_bloom_raw")) { const int v = atoi(value); cfg.bloomSource = v == 3 ? 2 : v == 2 ? 1 : v; }   // Reference 16.46
                else if (!strcmp(key, "fsr_sharpening")) cfg.fsrSharpening = std::clamp(atoi(value), 0, 2);
                else if (!strcmp(key, "fsr_sharpness")) cfg.fsrSharpness = f < -0.25f ? -0.25f : (f > 0.5f ? 0.5f : f);   // Reference 16.47
                else if (!strcmp(key, "game_sharpness")) cfg.gameSharpness = f;
                else if (!strcmp(key, "checkerboard")) cfg.checkerboard = atoi(value) ? 1 : 0;
                else if (!strcmp(key, "cb_dynres")) cfg.cbDynres = atoi(value) ? 1 : 0;
                else if (!strcmp(key, "cb_dynres_docked_min")) cfg.cbDockedMin = std::clamp(atoi(value), 160, CB_DOCKED_CAP);
                else if (!strcmp(key, "cb_dynres_docked_max")) cfg.cbDockedMax = std::clamp(atoi(value), 160, CB_DOCKED_CAP);
                else if (!strcmp(key, "cb_dynres_handheld_min")) cfg.cbHandheldMin = std::clamp(atoi(value), 160, CB_HANDHELD_CAP);
                else if (!strcmp(key, "cb_dynres_handheld_max")) cfg.cbHandheldMax = std::clamp(atoi(value), 160, CB_HANDHELD_CAP);
                else if (!strcmp(key, "dynres")) cfg.dynres = atoi(value);
                else if (!strcmp(key, "dynres_docked_min")) cfg.dynresDockedMin = atoi(value);
                else if (!strcmp(key, "dynres_docked_max")) cfg.dynresDockedMax = atoi(value);
                else if (!strcmp(key, "dynres_handheld_min")) cfg.dynresHandheldMin = atoi(value);
                else if (!strcmp(key, "dynres_handheld_max")) cfg.dynresHandheldMax = atoi(value);
                else if (!strcmp(key, "dynres_cutscenes")) cfg.dynresCutscenes = atoi(value);
                else if (!strcmp(key, "dynres_cut_docked_min")) cfg.dynresCutDockedMin = atoi(value);
                else if (!strcmp(key, "dynres_margin")) cfg.dynresMargin = std::clamp(atoi(value), 1, 20);
                else if (!strcmp(key, "dynres_cut_margin")) cfg.dynresCutMargin = std::clamp(atoi(value), 1, 20);
                else if (!strcmp(key, "dynres_cut_docked_max")) cfg.dynresCutDockedMax = atoi(value);
                else if (!strcmp(key, "dynres_cut_handheld_min")) cfg.dynresCutHandheldMin = atoi(value);
                else if (!strcmp(key, "dynres_cut_handheld_max")) cfg.dynresCutHandheldMax = atoi(value);
#ifdef XC3FSR_DEBUG
                else if (ParseDebugKey(key, value, f)) {}
#endif
            }
        }

        bool g_configTooLarge = false;   // Reference 16.48
        uint32_t g_configHash = 0;   // Reference 16.298
        uint32_t ConfigTextHash(const char* t, long n) { uint32_t x = 2166136261u; for (long i = 0; i < n; i++) x = (x ^ (uint8_t)t[i]) * 16777619u; return x; }
        void LoadConfig() {
            nn::fs::FileHandle h;
            if (R_FAILED(nn::fs::OpenFile(&h, XC3FSR_SD_DIR "/config.ini", nn::fs::OpenMode_Read))) {
                XLOG("config: " XC3FSR_SD_DIR "/config.ini not found, defaults\n");
                return;
            }
            long size = 0;
            nn::fs::GetFileSize(&size, h);
            if (size > 0 && size < (long)CONFIG_MAX_BYTES) {
                static char text[CONFIG_MAX_BYTES];
                if (R_SUCCEEDED(nn::fs::ReadFile(h, 0, text, size))) {
                    text[size] = 0;
                    g_configHash = ConfigTextHash(text, size);
                    ParseConfig(text);
                }
            } else if (size >= (long)CONFIG_MAX_BYTES) {
                g_configTooLarge = true;
                XLOG("config: %ld bytes, more than %u: not read, defaults\n", size, (unsigned)CONFIG_MAX_BYTES);
            }
            nn::fs::CloseFile(h);
            XLOG("config: mode %d sharpening %d %.2f | shading_change %d | probe %d\n",
                 cfg.mode, cfg.fsrSharpening, cfg.fsrSharpness, cfg.shadingChange, cfg.probe);
            XLOG("config: game_sharpness %.2f | dynres %d docked %d-%d handheld %d-%d\n", cfg.gameSharpness, cfg.dynres,
                 cfg.dynresDockedMin, cfg.dynresDockedMax, cfg.dynresHandheldMin, cfg.dynresHandheldMax);
        }

        // Reference 16.49
        static_assert(std::size(kShaderFiles) == PASS_COUNT, "shaders_manifest.hpp is out of date");

        size_t ShaderPoolBytes() {
            size_t total = 0;
            for (const ShaderFile& f : kShaderFiles) total += ((size_t)f.codeBytes + 0xFF) & ~(size_t)0xFF;
            return (total + 0x400 + 0xFFF) & ~(size_t)0xFFF;   // Reference 16.50
        }

        uint32_t Crc32(const uint8_t* p, size_t n) {
            uint32_t c = 0xFFFFFFFFu;
            for (size_t i = 0; i < n; i++) {
                c ^= p[i];
                for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
            }
            return ~c;
        }

        // Reference 16.51
        constexpr uint32_t PAK_MAGIC = 0x4B505358u, PAK_VERSION = 2, PAK_MAX = 1024;
        struct PakEntry { uint32_t hash, offset, size, crc; };
        PakEntry pakIndex[PAK_MAX];
        int pakCount = -2;                       // Reference 16.52
        std::atomic_flag pakLock = ATOMIC_FLAG_INIT;   // Reference 16.53
        const char kPak[] = XC3FSR_SD_DIR "/shaders.pak";
        void ReadPakIndex() {   // Reference 16.54
            nn::fs::FileHandle h;
            if (R_FAILED(nn::fs::OpenFile(&h, kPak, nn::fs::OpenMode_Read))) { pakCount = -1; return; }
            uint32_t head[4] = {};
            pakCount = 0;
            const bool headOk = R_SUCCEEDED(nn::fs::ReadFile(h, 0, head, sizeof(head))) && head[0] == PAK_MAGIC && head[1] == PAK_VERSION && head[2] <= PAK_MAX;
            if (headOk && R_SUCCEEDED(nn::fs::ReadFile(h, 16, pakIndex, (size_t)head[2] * sizeof(PakEntry)))) pakCount = (int)head[2];
            XDBG(else XLOG(headOk ? "%s: index read failed\n" : "%s: not a shader archive of this version\n", kPak);)
            nn::fs::CloseFile(h);
        }
        // Reference 16.55
        int LoadShaderPak(uint32_t key, uint8_t* dst, uint32_t bytes, uint32_t crc XDBG(, const char* name, const char* suffix)) {
            while (pakLock.test_and_set(std::memory_order_acquire)) {}
            if (pakCount == -2) ReadPakIndex();
            pakLock.clear(std::memory_order_release);
            if (pakCount < 0) return -1;
            const std::span index(pakIndex, (size_t)pakCount);
            const auto it = std::ranges::lower_bound(index, key, {}, &PakEntry::hash);   // Reference 16.56
            if (it == index.end() || it->hash != key) { XDBG(XLOG("shader %s%s: not in %s\n", name, suffix, kPak);) return 0; }
            const PakEntry& e = *it;
            if (e.size != bytes) { XDBG(XLOG("shader %s%s: %u bytes in %s, this build expects %u (archive from another version)\n", name, suffix, e.size, kPak, bytes);) return 0; }
            nn::fs::FileHandle h;
            if (R_FAILED(nn::fs::OpenFile(&h, kPak, nn::fs::OpenMode_Read))) { XLOG("%s: open failed\n", kPak); return 0; }
            const bool read = R_SUCCEEDED(nn::fs::ReadFile(h, e.offset, dst, bytes));
            nn::fs::CloseFile(h);
            if (!read) { XDBG(XLOG("shader %s%s: read failed (%s)\n", name, suffix, kPak);) return 0; }
            const uint32_t got = Crc32(dst, bytes);
            if (got != crc) { XDBG(XLOG("shader %s%s: CRC32 %08x, this build expects %08x (archive from another version)\n", name, suffix, got, crc);) return 0; }
            return 1;
        }

        // Reference 16.57
#ifdef XC3FSR_DEBUG
#include "debug/fsr_debug_shaders.inc"
#endif
        bool LoadShaderFile(uint32_t key, uint8_t* dst, uint32_t bytes, uint32_t crc XDBG(, const char* name, const char* suffix)) {
            const int pak = LoadShaderPak(key, dst, bytes, crc XDBG(, name, suffix));
            XDBG(if (pak < 0 && name[0]) return LoadLooseShader(name, suffix, dst, bytes, crc);)
            return pak == 1;
        }

        bool BuildPrograms() {
            const size_t bytes = ShaderPoolBytes();
            uint8_t* code = (uint8_t*)GpuMemory(bytes);
            if (!code) { XLOG("shader memory (0x%lx) failed\n", (unsigned long)bytes); return false; }
            // Reference 16.58
            size_t controlBytes = 0;
            for (const ShaderFile& f : kShaderFiles) controlBytes += ((size_t)f.controlBytes + 0xFF) & ~(size_t)0xFF;
            uint8_t* control = (uint8_t*)GpuMemory(controlBytes);
            if (!control) { XLOG("shader control memory (0x%lx) failed\n", (unsigned long)controlBytes); return false; }
            size_t offsets[PASS_COUNT], controlOffsets[PASS_COUNT], at = 0, cat = 0;
            bool loaded = true;
            for (int p = 0; p < PASS_COUNT; p++) {
                const ShaderFile& f = kShaderFiles[p];
                offsets[p] = at; controlOffsets[p] = cat;
                loaded = LoadShaderFile(f.codeKey, code + at, f.codeBytes, f.codeCrc XDBG(, PassName(p), ".code.bin")) && loaded;
                loaded = LoadShaderFile(f.controlKey, control + cat, f.controlBytes, f.controlCrc XDBG(, PassName(p), ".control.bin")) && loaded;
                at += ((size_t)f.codeBytes + 0xFF) & ~(size_t)0xFF;
                cat += ((size_t)f.controlBytes + 0xFF) & ~(size_t)0xFF;
            }
            if (!loaded) {
                XLOG("FSR shaders missing or from another version (" XC3FSR_SD_DIR "/shaders.pak): FSR off, the game's TMAA kept\n");
                s->shadersMissing = true;
                return false;
            }
            if (!InitPool(&s->shaderPool, NVN_MEMORY_POOL_FLAGS_CPU_UNCACHED | NVN_MEMORY_POOL_FLAGS_GPU_CACHED | NVN_MEMORY_POOL_FLAGS_SHADER_CODE, code, bytes)) {
                XLOG("shader pool failed\n");
                return false;
            }
            const NVNbufferAddress base = nvn.MemoryPoolGetBufferAddress(&s->shaderPool);
            for (int p = 0; p < PASS_COUNT; p++) {
                NVNshaderData stage{base + offsets[p], control + controlOffsets[p]};
                if (!nvn.ProgramInitialize(&s->programs[p], nvnhook::Device()) || !nvn.ProgramSetShaders(&s->programs[p], 1, &stage)) {
                    XDBG(XLOG("program %s failed\n", PassName(p));)
                    return false;
                }
            }
            XLOG("programs ready (%d)\n", PASS_COUNT);
            return true;
        }

        bool BuildDevice() {
            NVNdevice* device = nvnhook::Device();
            nvn.DeviceGetInteger(device, NVN_DEVICE_INFO_RESERVED_TEXTURE_DESCRIPTORS, &s->reservedTextures);
            nvn.DeviceGetInteger(device, NVN_DEVICE_INFO_RESERVED_SAMPLER_DESCRIPTORS, &s->reservedSamplers);
            nvn.DeviceGetInteger(device, NVN_DEVICE_INFO_TEXTURE_DESCRIPTOR_SIZE, &s->textureDescriptorSize);
            nvn.DeviceGetInteger(device, NVN_DEVICE_INFO_SAMPLER_DESCRIPTOR_SIZE, &s->samplerDescriptorSize);
            int uboAlignment = 0, imageBindings = 0;
            nvn.DeviceGetInteger(device, NVN_DEVICE_INFO_UNIFORM_BUFFER_ALIGNMENT, &uboAlignment);
            nvn.DeviceGetInteger(device, NVN_DEVICE_INFO_IMAGE_BINDINGS_PER_STAGE, &imageBindings);
            XLOG("device: reserved textures %d samplers %d, descriptor sizes %d %d, UBO alignment %d, image bindings %d\n",
                 s->reservedTextures, s->reservedSamplers, s->textureDescriptorSize, s->samplerDescriptorSize, uboAlignment, imageBindings);
            if (uboAlignment > (int)UBO_STRIDE || s->textureDescriptorSize <= 0 || s->samplerDescriptorSize <= 0) return false;

            s->uboOffset = 0;
            s->texturePoolOffset = (SLOTS * UBO_PER_SLOT * UBO_STRIDE + 0xFFF) & ~(size_t)0xFFF;
            const size_t textureBytes = (size_t)(s->reservedTextures + ID_COUNT) * s->textureDescriptorSize;
            s->samplerPoolOffset = (s->texturePoolOffset + textureBytes + 0xFFF) & ~(size_t)0xFFF;
            const size_t samplerBytes = (size_t)(s->reservedSamplers + SAMPLER_COUNT) * s->samplerDescriptorSize;
            s->profOffset = (s->samplerPoolOffset + samplerBytes + 0xFFF) & ~(size_t)0xFFF;   // Reference 16.59
#ifdef XC3FSR_DEBUG
            s->probeOffset = s->profOffset; s->profOffset += PROBE_BYTES;
            s->gtOffset = s->profOffset + PROF_BYTES;
            s->tpOffset = s->gtOffset + GT_BYTES;
            s->bpOffset = s->tpOffset + TP_BYTES;
            const size_t dataBytes = s->bpOffset + BP_BYTES;
#else
            const size_t dataBytes = s->profOffset + PROF_BYTES;
#endif
            void* data = GpuMemory(dataBytes);
            if (!data || !InitPool(&s->dataPool, NVN_MEMORY_POOL_FLAGS_CPU_UNCACHED | NVN_MEMORY_POOL_FLAGS_GPU_CACHED, data, dataBytes)) {
                XLOG("data pool failed\n");
                return false;
            }
            s->dataCpu = (uint8_t*)nvn.MemoryPoolMap(&s->dataPool);
            s->dataGpu = nvn.MemoryPoolGetBufferAddress(&s->dataPool);
            if (!s->dataCpu) return false;
            if (!nvn.TexturePoolInitialize(&s->texturePool, &s->dataPool, (ptrdiff_t)s->texturePoolOffset, s->reservedTextures + ID_COUNT) ||
                !nvn.SamplerPoolInitialize(&s->samplerPool, &s->dataPool, (ptrdiff_t)s->samplerPoolOffset, s->reservedSamplers + SAMPLER_COUNT)) {
                XLOG("descriptor pools failed\n");
                return false;
            }
            for (int i = 0; i < SAMPLER_COUNT; i++) {
                NVNsamplerBuilder sb;
                nvn.SamplerBuilderSetDefaults(&sb);
                nvn.SamplerBuilderSetDevice(&sb, device);
                if (i == SAMPLER_LINEAR) nvn.SamplerBuilderSetMinMagFilter(&sb, NVN_MIN_FILTER_LINEAR, NVN_MAG_FILTER_LINEAR);
                else if (i == SAMPLER_POINT) nvn.SamplerBuilderSetMinMagFilter(&sb, NVN_MIN_FILTER_NEAREST, NVN_MAG_FILTER_NEAREST);
                else nvn.SamplerBuilderSetMinMagFilter(&sb, NVN_MIN_FILTER_LINEAR_MIPMAP_NEAREST, NVN_MAG_FILTER_LINEAR);
                nvn.SamplerBuilderSetWrapMode(&sb, NVN_WRAP_MODE_CLAMP_TO_EDGE, NVN_WRAP_MODE_CLAMP_TO_EDGE, NVN_WRAP_MODE_CLAMP_TO_EDGE);
                if (!nvn.SamplerInitialize(&s->samplers[i], &sb)) return false;
                nvn.SamplerPoolRegisterSampler(&s->samplerPool, s->reservedSamplers + i, &s->samplers[i]);
            }
            return BuildPrograms();
        }

        // Reference 16.60
        int Levels(int w, int h) { int l = 1; while ((w > 1 || h > 1) && l < 16) { w = w > 1 ? w / 2 : 1; h = h > 1 ? h / 2 : 1; l++; } return l; }

        void Describe(int maxW, int maxH, int upW, int upH, int outputFormat, bool outputSmall) {
            const int w = maxW, h = maxH, w2 = maxW / 2, h2 = maxH / 2;
            // Reference 16.61
            const ResDesc d[R_COUNT] = {
                /* Reference 16.62 */            {NVN_FORMAT_R8, w, h, 1},
                /* Reference 16.63 */            {NVN_FORMAT_R8, w, h, 1},
                /* Reference 16.64 */           {NVN_FORMAT_R16F, w, h, 1},
                /* Reference 16.65 */           {NVN_FORMAT_R16F, w, h, 1},
                /* Reference 16.66 */          {NVN_FORMAT_R16F, w, h, 1},
                /* Reference 16.67 */  {NVN_FORMAT_R8, w2, h2, 1},
                /* Reference 16.68 */       {NVN_FORMAT_R8, upW, upH, 1},
                /* Reference 16.69 */       {NVN_FORMAT_RGBA16F, upW, upH, 1},
                /* Reference 16.70 */       {NVN_FORMAT_RGBA16F, upW, upH, 1},
                /* Reference 16.71 */        {NVN_FORMAT_RG16F, w2, h2, Levels(w2, h2)},
                /* Reference 16.72 */   {NVN_FORMAT_R16F, w2, h2, 1},
                /* Reference 16.73 */      {NVN_FORMAT_RGBA8, w, h, 1},
                /* Reference 16.74 */      {NVN_FORMAT_RGBA8, w, h, 1},
                /* Reference 16.75 */      {NVN_FORMAT_R32UI, 1, 1, 1},
                /* Reference 16.76 */{NVN_FORMAT_RGBA8, w, h, 1},
                /* Reference 16.77 */{NVN_FORMAT_R8, 1, 1, 1},
                /* Reference 16.78 */{NVN_FORMAT_RG32F, 1, 1, 1},
                /* Reference 16.79 */      {NVN_FORMAT_RGBA32F, 1, 1, 1},
                /* Reference 16.80 */      {NVN_FORMAT_RG16F, w, h, 1},
                /* Reference 16.81 */   {NVN_FORMAT_R32F, w, h, 1},
                /* Reference 16.82 */     {NVN_FORMAT_R32UI, w, h, 1},
                /* Reference 16.83 */          {outputFormat, outputSmall ? 1 : upW, outputSmall ? 1 : upH, 1},   // Reference 16.84
            };
            memcpy(s->desc, d, sizeof(d));
        }

        void SetupBuilder(NVNtextureBuilder* b, const ResDesc& d) {
            nvn.TextureBuilderSetDefaults(b);
            nvn.TextureBuilderSetDevice(b, nvnhook::Device());
            nvn.TextureBuilderSetFlags(b, NVN_TEXTURE_FLAGS_IMAGE);
            nvn.TextureBuilderSetTarget(b, NVN_TEXTURE_TARGET_2D);
            nvn.TextureBuilderSetFormat(b, (NVNformat)d.format);
            nvn.TextureBuilderSetSize2D(b, d.width, d.height);
            nvn.TextureBuilderSetLevels(b, d.levels);
        }

        bool BuildTextures(int maxW, int maxH, int upW, int upH, int outputFormat, bool outputSmall) {
            Describe(maxW, maxH, upW, upH, outputFormat, outputSmall);
            size_t offsets[R_COUNT], total = 0;
            for (int r = 0; r < R_COUNT; r++) {
                NVNtextureBuilder b;
                SetupBuilder(&b, s->desc[r]);
                size_t align = nvn.TextureBuilderGetStorageAlignment(&b);
                if (!align) align = 0x1000;
                total = (total + align - 1) & ~(align - 1);
                offsets[r] = total;
                const size_t bytes = nvn.TextureBuilderGetStorageSize(&b);
                total += bytes;
                XLOG("FSR texture %2d: %4dx%-4d format 0x%02x levels %d: 0x%lx bytes at 0x%lx (align 0x%lx)\n", r, s->desc[r].width, s->desc[r].height,
                     s->desc[r].format, s->desc[r].levels, (unsigned long)bytes, (unsigned long)offsets[r], (unsigned long)align);
            }
            s->texBytes = (total + 0xFFF) & ~(size_t)0xFFF;
            s->texMemory = GpuMemory(s->texBytes);
            if (!s->texMemory || !InitPool(&s->texPool, NVN_MEMORY_POOL_FLAGS_CPU_NO_ACCESS | NVN_MEMORY_POOL_FLAGS_GPU_CACHED, s->texMemory, s->texBytes)) {
                XLOG("FSR textures need 0x%lx bytes: allocation failed\n", (unsigned long)s->texBytes);
                return false;
            }
            for (int r = 0; r < R_COUNT; r++) {
                NVNtextureBuilder b;
                SetupBuilder(&b, s->desc[r]);
                nvn.TextureBuilderSetStorage(&b, &s->texPool, (ptrdiff_t)offsets[r]);
                if (!nvn.TextureInitialize(&s->tex[r], &b)) { XLOG("texture %d failed\n", r); return false; }
                nvn.TexturePoolRegisterTexture(&s->texturePool, s->reservedTextures + ID_TEX + r, &s->tex[r], nullptr);
                nvn.TexturePoolRegisterImage(&s->texturePool, s->reservedTextures + ID_IMG + r, &s->tex[r], nullptr);
            }
            for (int level = 0; level < SPD_LEVELS && level < s->desc[R_SPD_MIPS].levels; level++) {
                nvn.TextureViewSetDefaults(&s->spdLevelView[level]);
                nvn.TextureViewSetLevels(&s->spdLevelView[level], level, 1);
                nvn.TexturePoolRegisterImage(&s->texturePool, s->reservedTextures + ID_SPD_LEVEL + level, &s->tex[R_SPD_MIPS], &s->spdLevelView[level]);
            }
            s->maxRenderW = maxW; s->maxRenderH = maxH; s->maxUpscaleW = upW; s->maxUpscaleH = upH; s->outputFormat = outputFormat; s->outputSmall = outputSmall;
            s->texturesReady = true;
            s->firstExecution = true;
            XLOG("FSR textures: render %dx%d, upscale %dx%d, output format 0x%x%s, 0x%lx bytes; arena 0x%lx of 0x%lx used\n", maxW, maxH, upW, upH, outputFormat,
                 outputSmall ? " (written in place, no output texture)" : "", (unsigned long)s->texBytes, (unsigned long)arenaUsed, (unsigned long)ARENA_BYTES);
            XDBG(LogMemory("after FSR textures");)
            return true;
        }

        // Reference 16.85
        int ExternalId(const NVNtexture* t) {
            const int w = nvn.TextureGetWidth(t), h = nvn.TextureGetHeight(t), f = nvn.TextureGetFormat(t);
            const uint64_t address = nvn.TextureGetTextureAddress(t);
            int i = -1;
            for (int k = 0; k < s->externalCount && i < 0; k++) if (s->external[k].texture == t) i = k;
            if (i < 0) {
                if (s->externalCount < MAX_EXTERNAL) i = s->externalCount++;
                else {
                    for (int k = 0; k < MAX_EXTERNAL; k++)
                        if (s->frames - s->external[k].lastFrame >= 2 && (i < 0 || s->external[k].lastFrame < s->external[i].lastFrame)) i = k;
                    if (i < 0) return -1;
                    s->externalReused++;
                }
                s->external[i] = {t, -1, -1, -1, -1, -1, -1, 0, 0};
            }
            External& e = s->external[i];
            if (e.width != w || e.height != h || e.format != f || e.address != address) {
                nvn.TexturePoolRegisterTexture(&s->texturePool, s->reservedTextures + ID_EXTERNAL + i, t, nullptr);
                e.width = w; e.height = h; e.format = f; e.address = address;
                e.imgWidth = -1;   // Reference 16.86
                s->externalRegistered++;
            }
            e.lastFrame = s->frames;
            return s->reservedTextures + ID_EXTERNAL + i;
        }

        int ExternalImageId(const NVNtexture* t) {
            const int id = ExternalId(t);
            if (id < 0) return -1;
            const int i = id - (s->reservedTextures + ID_EXTERNAL);
            External& e = s->external[i];
            if (e.imgWidth != e.width || e.imgHeight != e.height || e.imgFormat != e.format) {
                nvn.TexturePoolRegisterImage(&s->texturePool, s->reservedTextures + ID_EXTERNAL_IMG + i, t, nullptr);
                e.imgWidth = e.width; e.imgHeight = e.height; e.imgFormat = e.format;
            }
            return s->reservedTextures + ID_EXTERNAL_IMG + i;
        }

        // Reference 16.87
        struct TmaaHist { NVNtexture tex[2], vel[2]; NVNmemoryPool pool; bool ready = false, failed = false, valid = false, color = false;
                          int w = 0, h = 0, k = 0, lastW = 0, lastH = 0; const NVNtexture* lastWritten = nullptr; };
        TmaaHist g_hist;
        bool TmaaHistReady(int w, int h, bool ownColor) {
            if (g_hist.ready || g_hist.failed) return g_hist.ready;
            const int first = ownColor ? 0 : 2;   // Reference 16.88
            size_t offs[4] = {}, total = 0;
            for (int i = first; i < 4; i++) {
                NVNtextureBuilder b;
                SetupBuilder(&b, ResDesc{i < 2 ? NVN_FORMAT_R11G11B10F : NVN_FORMAT_R16F, w, h, 1});
                size_t align = nvn.TextureBuilderGetStorageAlignment(&b); if (!align) align = 0x1000;
                total = (total + align - 1) & ~(align - 1); offs[i] = total; total += nvn.TextureBuilderGetStorageSize(&b);
            }
            total = (total + 0xFFF) & ~(size_t)0xFFF;
            void* mem = GpuMemory(total);
            if (!mem || !InitPool(&g_hist.pool, NVN_MEMORY_POOL_FLAGS_CPU_NO_ACCESS | NVN_MEMORY_POOL_FLAGS_GPU_CACHED, mem, total)) {
                g_hist.failed = true; XLOG("tmaa history: 0x%lx bytes not available, FSR's output is the history\n", (unsigned long)total); return false;
            }
            for (int i = first; i < 4; i++) {
                NVNtextureBuilder b;
                SetupBuilder(&b, ResDesc{i < 2 ? NVN_FORMAT_R11G11B10F : NVN_FORMAT_R16F, w, h, 1});
                nvn.TextureBuilderSetStorage(&b, &g_hist.pool, (ptrdiff_t)offs[i]);
                if (!nvn.TextureInitialize(i < 2 ? &g_hist.tex[i] : &g_hist.vel[i - 2], &b)) { g_hist.failed = true; XLOG("tmaa history: texture failed\n"); return false; }
            }
            g_hist.w = w; g_hist.h = h; g_hist.color = ownColor; g_hist.ready = true;
            XLOG("tmaa history: color in %s, 2 x %dx%d R16F velocity length, 0x%lx bytes; arena 0x%lx of 0x%lx used\n",
                 ownColor ? "2 own R11G11B10F textures" : "TMAA's hdr[0/1]", w, h, (unsigned long)total, (unsigned long)arenaUsed, (unsigned long)ARENA_BYTES);
            return true;
        }

        // Reference 16.89
        struct Frame {
            NVNcommandBuffer* cmd;
            int colorId, depthId, mvId, reactiveId;
            bool odd;
            int rcasInputId;   // Reference 16.90
            int outputId = -1; // Reference 16.91
            int xc2[4] = {-1, -1, -1, -1};   // Reference 16.92
            int bloom[3] = {-1, -1, -1};      // Reference 16.93
            int velLen = -1, velLenImg = -1;
            int histPrev = -1, histOutImg = -1;   // Reference 16.94
        };

        NVNbufferAddress PushUbo(const void* data, size_t size) {
            if (s->uboUsed >= UBO_PER_SLOT || size > UBO_STRIDE) return 0;
            const size_t offset = s->uboOffset + ((size_t)s->slot * UBO_PER_SLOT + s->uboUsed++) * UBO_STRIDE;
            memcpy(s->dataCpu + offset, data, size);
            return s->dataGpu + offset;
        }

        NVNtextureHandle TexHandle(int id, int sampler) {
            return nvn.DeviceGetTextureHandle(nvnhook::Device(), id, s->reservedSamplers + sampler);
        }
        NVNimageHandle ImgHandle(int id) { return nvn.DeviceGetImageHandle(nvnhook::Device(), id); }

        void ComputeBarrier(NVNcommandBuffer* cmd) {
            nvn.CommandBufferBarrier(cmd, NVN_BARRIER_ORDER_PRIMITIVES_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT | NVN_BARRIER_INVALIDATE_SHADER_BIT);
        }

        // Reference 16.95
        int ResolveName(const char* n, const Frame& f, bool image, int* sampler) {
            *sampler = SAMPLER_LINEAR;
            const int base = s->reservedTextures + (image ? ID_IMG : ID_TEX);
            auto own = [&](int r) { return base + r; };
            const bool odd = f.odd;
            // Reference 16.96
            const int accSrv = odd ? R_ACC2 : R_ACC1, accUav = odd ? R_ACC1 : R_ACC2;
            const int upSrv = odd ? R_UPSCALED2 : R_UPSCALED1, upUav = odd ? R_UPSCALED1 : R_UPSCALED2;
            const int histSrv = odd ? R_LUMA_HIST2 : R_LUMA_HIST1, histUav = odd ? R_LUMA_HIST1 : R_LUMA_HIST2;
            const int lumaCur = odd ? R_LUMA2 : R_LUMA1, lumaPrev = odd ? R_LUMA1 : R_LUMA2;

            if (!strncmp(n, "rw_spd_mip", 10)) {
                if (n[10] == 'x') return -1;
                const int level = n[10] - '0';
                return s->reservedTextures + ID_SPD_LEVEL + level;
            }
            if (!strcmp(n, "r_input_color_jittered")) return f.colorId;
            if (!strcmp(n, "r_input_depth")) { *sampler = SAMPLER_POINT; return f.depthId; }
            if (!strcmp(n, "r_input_motion_vectors")) return f.mvId;
            if (!strcmp(n, "r_reactive_mask")) return f.reactiveId >= 0 ? f.reactiveId : own(R_DEFAULT_REACTIVITY);
            if (!strcmp(n, "r_transparency_and_composition_mask")) return own(R_DEFAULT_REACTIVITY);
            if (!strcmp(n, "r_input_exposure")) return own(R_DEFAULT_EXPOSURE);
            if (!strcmp(n, "r_spd_mips")) { *sampler = SAMPLER_LINEAR_MIP; return own(R_SPD_MIPS); }
            if (!strcmp(n, "r_accumulation")) return own(accSrv);
            if (!strcmp(n, "rw_accumulation")) return own(accUav);
            if (!strcmp(n, "r_internal_upscaled_color")) return own(upSrv);
            if (!strcmp(n, "rw_internal_upscaled_color")) return own(upUav);
            if (!strcmp(n, "r_rcas_input")) return f.rcasInputId >= 0 ? f.rcasInputId : own(upUav);
            if (!strcmp(n, "r_luma_history")) return own(histSrv);
            if (!strcmp(n, "rw_luma_history")) return own(histUav);
            if (!strcmp(n, "r_current_luma") || !strcmp(n, "rw_current_luma")) return own(lumaCur);
            if (!strcmp(n, "r_previous_luma")) return own(lumaPrev);
            if (!strcmp(n, "r_farthest_depth") || !strcmp(n, "rw_farthest_depth")) return own(R_FP16X1);
            if (!strcmp(n, "r_luma_instability") || !strcmp(n, "rw_luma_instability")) return own(R_FP16X1);
            if (!strcmp(n, "r_farthest_depth_mip1") || !strcmp(n, "rw_farthest_depth_mip1")) return own(R_FARTHEST_MIP1);
            if (!strcmp(n, "r_shading_change") || !strcmp(n, "rw_shading_change")) return own(R_SHADING_CHANGE);
            if (!strcmp(n, "r_new_locks") || !strcmp(n, "rw_new_locks")) return own(R_NEW_LOCKS);
            if (!strcmp(n, "r_dilated_reactive_masks") || !strcmp(n, "rw_dilated_reactive_masks")) return own(R_DILATED_REACTIVE);
            if (!strcmp(n, "r_dilated_motion_vectors") || !strcmp(n, "rw_dilated_motion_vectors")) return own(R_DILATED_MV);
            if (!strcmp(n, "r_dilated_depth") || !strcmp(n, "rw_dilated_depth")) { *sampler = SAMPLER_POINT; return own(R_DILATED_DEPTH); }
            if (!strcmp(n, "r_reconstructed_previous_nearest_depth") || !strcmp(n, "rw_reconstructed_previous_nearest_depth")) { *sampler = SAMPLER_POINT; return own(R_RECON_DEPTH); }
            if (!strcmp(n, "rw_spd_global_atomic")) return own(R_SPD_ATOMIC);
            if (!strcmp(n, "r_frame_info") || !strcmp(n, "rw_frame_info")) return own(R_FRAME_INFO);
            if (!strcmp(n, "rw_upscaled_output") XDBG(|| !strcmp(n, "rw_debug_output"))) return f.outputId >= 0 ? f.outputId : own(R_OUTPUT);
            if (!strcmp(n, "r_velocity")) { *sampler = SAMPLER_POINT; return f.mvId; }
            if (!strcmp(n, "r_xc2_bloom_in")) return f.xc2[0];
            if (!strcmp(n, "r_xc2_bloom_prev")) return f.xc2[1];
            if (!strcmp(n, "rw_xc2_depth_out")) return f.xc2[2];
            if (!strcmp(n, "rw_xc2_bloom_out")) return f.xc2[3];
            if (!strcmp(n, "r_depth")) { *sampler = SAMPLER_POINT; return f.depthId; }
            if (!strcmp(n, "r_color")) { *sampler = SAMPLER_POINT; return f.bloom[0]; }
            if (!strcmp(n, "r_cur_hdr")) return f.colorId;
            if (!strcmp(n, "r_prev_hdr")) return f.bloom[1];
            if (!strcmp(n, "r_cur_bloom")) return f.xc2[0];
            if (!strcmp(n, "r_prev_bloom")) return f.xc2[1];
            if (!strcmp(n, "r_resp_mask")) return f.bloom[2];
            if (!strcmp(n, "rw_bloom_out")) return f.xc2[3];
            if (!strcmp(n, "tCurDepth")) { *sampler = SAMPLER_POINT; return f.depthId; }
            if (!strcmp(n, "tVelocity")) { *sampler = SAMPLER_POINT; return f.mvId; }
            if (!strcmp(n, "tCurHDR")) return f.colorId;
            if (!strcmp(n, "tPrevHDR")) return f.histPrev >= 0 ? f.histPrev : f.bloom[1];
            if (!strcmp(n, "rw_hist_out")) return f.histOutImg >= 0 ? f.histOutImg : f.xc2[3];   // Reference 16.97
            if (!strcmp(n, "tRespMask")) return f.bloom[2];
            if (!strcmp(n, "tVelLen")) return f.velLen;
            if (!strcmp(n, "tCurBloom")) return f.xc2[0];
            if (!strcmp(n, "tFsrColor")) return f.bloom[0];   // Reference 16.98
            if (!strcmp(n, "tPrevBloom")) return f.xc2[1];
            if (!strcmp(n, "rw_vel_len_out")) return f.velLenImg >= 0 ? f.velLenImg : f.xc2[3];   // Reference 16.99
            if (!strcmp(n, "p_upscaled")) { *sampler = SAMPLER_POINT; return own(upUav); }
            if (!strcmp(n, "p_accumulation")) { *sampler = SAMPLER_POINT; return own(accUav); }
            if (!strcmp(n, "p_new_locks")) { *sampler = SAMPLER_POINT; return own(R_NEW_LOCKS); }
            return -1;
        }

        struct Ubos { NVNbufferAddress fsr, spd, rcas, dims, XDBG(mvdebug, probe,) bloom; };

        void Stamp(NVNcommandBuffer* cmd, int label);   // Reference 16.100

        // Reference 16.278
        constexpr int GROUP_STRIPS = 16;
        int StripWidth(PassId p, int gx) {
            switch (p) {
                case PASS_PREPARE_INPUTS: case PASS_PREPARE_INPUTS_TMAA: case PASS_PREPARE_INPUTS_TMAA_DEPTH:
                case PASS_PREPARE_REACTIVITY: case PASS_PREPARE_REACTIVITY_NOLOCKS:
                case PASS_RCAS: case PASS_RCAS_ADAPT: case PASS_TMAA_BLOOM: case PASS_TMAA_BLOOM_RAW: case PASS_TMAA_BLOOM_FSR:
                case PASS_TMAA_BLOOM_RAW_XCDE: case PASS_TMAA_BLOOM_FSR_XCDE:
                    return GROUP_STRIPS;
                case PASS_ACCUMULATE: case PASS_ACCUMULATE_SHARP: case PASS_ACCUMULATE_LI: case PASS_ACCUMULATE_LI_SHARP:
                case PASS_ACCUMULATE_LI_BIL: case PASS_ACCUMULATE_LI_BIL_SHARP: case PASS_ACCUMULATE_NL: case PASS_ACCUMULATE_NL_SHARP:
                case PASS_ACCUMULATE_NL_BIL: case PASS_ACCUMULATE_NL_BIL_SHARP: {   // Reference 16.279
                    static const int kWidths[] = {16, 15, 17, 14, 18, 13, 19, 12, 20};
                    for (int w : kWidths)
                        if (gx % w == 0) return w;
                    return 0;
                }
                default:
                    return 0;
            }
        }

        // Reference 16.101
        bool Dispatch(PassId p, const Frame& f, const Ubos& u, int gx, int gy, bool barrier = true) {
            const PassInfo& pass = kPasses[p];
            nvn.CommandBufferBindProgram(f.cmd, &s->programs[p], NVN_SHADER_STAGE_COMPUTE_BIT);
            for (int i = 0; i < pass.count; i++) {
                const PassBind& b = pass.binds[i];
                XDBG(if (b.kind == BIND_STORAGE) {
                    nvn.CommandBufferBindStorageBuffer(f.cmd, NVN_SHADER_STAGE_COMPUTE, b.slot, s->dataGpu + s->probeOffset, PROBE_BYTES);
                    continue;
                })
                if (b.kind == BIND_UBO) {
                    NVNbufferAddress a = 0;
                    if (!strcmp(b.name, "cbFSR3UPSCALER_t")) a = u.fsr;
                    else if (!strcmp(b.name, "cbSPD_t")) a = u.spd;
                    else if (!strcmp(b.name, "cbRCAS_t")) a = u.rcas;
                    else if (!strcmp(b.name, "cbNvnDims_t")) a = u.dims;
                    XDBG(else if (!strcmp(b.name, "cbMvDebug_t")) a = u.mvdebug;
                         else if (!strcmp(b.name, "cbProbe_t")) a = u.probe;)
                    else if (!strcmp(b.name, "cbTmaaBloom_t") || !strcmp(b.name, "cbTmaaRaw_t")) a = u.bloom;
                    if (!a) { XDBG(XLOG("%s: no data for %s\n", PassName(p), b.name);) return false; }
                    nvn.CommandBufferBindUniformBuffer(f.cmd, NVN_SHADER_STAGE_COMPUTE, b.slot, a, UBO_STRIDE);
                    continue;
                }
                int sampler;
                const int id = ResolveName(b.name, f, b.kind == BIND_IMAGE, &sampler);
                if (id < 0) { XDBG(XLOG("%s: %s unresolved\n", PassName(p), b.name);) return false; }
                if (b.kind == BIND_IMAGE) nvn.CommandBufferBindImage(f.cmd, NVN_SHADER_STAGE_COMPUTE, b.slot, ImgHandle(id));
                else nvn.CommandBufferBindTexture(f.cmd, NVN_SHADER_STAGE_COMPUTE, b.slot, TexHandle(id, sampler));
            }
            if (const int w = gx > 0 && gy > 0 ? StripWidth(p, gx) : 0; w > 0) nvn.CommandBufferDispatchCompute(f.cmd, w, gy, (gx + w - 1) / w);
            else nvn.CommandBufferDispatchCompute(f.cmd, gx < 1 ? 1 : gx, gy < 1 ? 1 : gy, 1);
            XDBG(gputrace::After(f.cmd, gputrace::K_FSR, (uint32_t)p, (uint32_t)(gx * gy), 0);)
            if (barrier) ComputeBarrier(f.cmd);
            Stamp(f.cmd, p);
            return true;
        }

        void Clear(NVNcommandBuffer* cmd, int r, float a, float b, float c, float d) {
            const float color[4] = {a, b, c, d};
            for (int level = 0; level < s->desc[r].levels; level++) {
                NVNtextureView view;
                nvn.TextureViewSetDefaults(&view);
                nvn.TextureViewSetLevels(&view, level, 1);
                const int w = s->desc[r].width >> level, h = s->desc[r].height >> level;
                NVNcopyRegion region{0, 0, 0, w > 0 ? w : 1, h > 0 ? h : 1, 1};
                nvn.CommandBufferClearTexture(cmd, &s->tex[r], &view, &region, color, 0xF);
            }
        }

        // Reference 16.102
        void ClearUint(NVNcommandBuffer* cmd, int r, uint32_t value, int w = 0, int h = 0) {
            const uint32_t color[4] = {value, value, value, value};
            NVNcopyRegion region{0, 0, 0, w > 0 && w < s->desc[r].width ? w : s->desc[r].width, h > 0 && h < s->desc[r].height ? h : s->desc[r].height, 1};
            nvn.CommandBufferClearTextureui(cmd, &s->tex[r], nullptr, &region, color, 0xF);
        }

        // Reference 16.103
        void SpdSetup(uint32_t groups[2], uint32_t offset[2], uint32_t numAndMips[2], int w, int h) {
            offset[0] = 0; offset[1] = 0;
            const uint32_t endX = (uint32_t)(w - 1) / 64, endY = (uint32_t)(h - 1) / 64;
            groups[0] = endX + 1; groups[1] = endY + 1;
            numAndMips[0] = groups[0] * groups[1];
            const float resolution = (float)(w > h ? w : h);
            int mips = (int)floorf(log2f(resolution));
            numAndMips[1] = (uint32_t)(mips < 12 ? mips : 12);
        }

        struct alignas(16) FsrConstants {
            int32_t iRenderSize[2], iPreviousFrameRenderSize[2], iUpscaleSize[2], iPreviousFrameUpscaleSize[2], iMaxRenderSize[2], iMaxUpscaleSize[2];
            float fDeviceToViewDepth[4];
            float fJitter[2], fPreviousFrameJitter[2], fMotionVectorScale[2], fDownscaleFactor[2], fMotionVectorJitterCancellation[2];
            float fTanHalfFOV, fJitterSequenceLength, fDeltaTime, fDeltaPreExposure, fViewSpaceToMetersFactor, fFrameIndex,
                  fVelocityFactor, fReactivenessScale, fShadingChangeScale, fAccumulationAddedPerFrame, fMinDisocclusionAccumulation;
        };
        static_assert(offsetof(FsrConstants, fDeviceToViewDepth) == 48 && offsetof(FsrConstants, fTanHalfFOV) == 104);
        struct SpdConstants { uint32_t mips, numWorkGroups, workGroupOffset[2], renderSize[2]; };
        struct NvnDims { int32_t spdMipDims[3][4]; int32_t maskDims[4]; int32_t farthestDims[4]; float mvDecode[4]; float mvEncoding[4]; int32_t depthDims[4]; float nativeOffSq[12]; float nativeBoxW[12]; float nativeLanczosW[12]; float u[24]; float xc2Tmaa[12]; };
        static_assert(sizeof(NvnDims) <= UBO_STRIDE, "NvnDims must fit one uniform buffer slot");
        // Reference 16.104
        void NativeUpsampleConstants(const float jitter[2], float offSq[12], float boxW[12], float lanczosW[12]) {
            const float bx = -jitter[0], by = -jitter[1];
            const bool flipCol = bx > 0.0f, flipRow = by > 0.0f;
            const float x0 = bx + (flipCol ? 1.0f : -1.0f), x2 = bx + (flipCol ? -1.0f : 1.0f);
            const float y0 = by + (flipRow ? 1.0f : -1.0f), y2 = by + (flipRow ? -1.0f : 1.0f);
            const float xs0 = x0 * x0, xs2 = x2 * x2, ys0 = y0 * y0, ys2 = y2 * y2, bxs = bx * bx, bys = by * by;
            const float v[9] = {bxs + bys, xs0 + ys0, xs2 + ys0, xs0 + ys2, xs2 + ys2, xs0 + bys, xs2 + bys, bxs + ys0, bxs + ys2};
            for (int i = 0; i < 12; i++) { offSq[i] = i < 9 ? v[i] : 0.0f; boxW[i] = i < 9 ? expf(-2.3f * v[i]) : 0.0f; }
            // Reference 16.105
            for (int i = 0; i < 12; i++) {
                const float x = i < 9 ? fminf(v[i], 4.0f) : 4.0f, b = 0.25f * x - 1.0f;
                lanczosW[i] = i < 9 ? (b * b) * (b * x - b) : 0.0f;
            }
        }

        // Reference 16.106
        constexpr float MV_SCALE_X = 1.0f, MV_SCALE_Y = -1.0f;
        // Reference 16.107
        constexpr float JITTER_SCALE_X = -0.5f, JITTER_SCALE_Y = 0.5f;
        constexpr float ADAPTIVE_SHARPNESS = -0.25f;   // Reference 16.274
        constexpr float FOV_Y_FALLBACK = 40.0f * 3.14159265f / 180.0f;   // Reference 16.108
        void MvDecode(float out[4]) { out[0] = 1.0f; out[1] = 1.0f; out[2] = 0.0f; out[3] = 0.0f; }
        void MvScale(float out[2]) { out[0] = cfg.mvScaleX; out[1] = cfg.mvScaleY; }

        uint32_t AsUint(float f) { return std::bit_cast<uint32_t>(f); }

        // Reference 16.109
        void Stamp(NVNcommandBuffer* cmd, int label) {
            const int slot = s->profSlot, n = s->profCount[slot];
            if (n >= PROF_POINTS) return;
            nvn.CommandBufferReportCounter(cmd, NVN_COUNTER_TYPE_TIMESTAMP, s->dataGpu + s->profOffset + ((size_t)slot * PROF_POINTS + n) * 16);
            s->profLabel[slot][n] = (uint8_t)label;
            s->profCount[slot] = n + 1;
        }

        // Reference 16.110
        template<typename C> void UniformConstants(const C& c, int mip1W, int mip1H, float u[24]) {
            const float rw = (float)c.iRenderSize[0], rh = (float)c.iRenderSize[1];
            const float prw = (float)c.iPreviousFrameRenderSize[0], prh = (float)c.iPreviousFrameRenderSize[1];
            const float v[24] = {
                1.0f / (float)c.iUpscaleSize[0], 1.0f / (float)c.iUpscaleSize[1], c.fJitter[0] / rw, c.fJitter[1] / rh,
                rw, rh, 1.0f / (float)c.iMaxRenderSize[0], 1.0f / (float)c.iMaxRenderSize[1],
                (float)(c.iRenderSize[0] / 2), (float)(c.iRenderSize[1] / 2), 1.0f / (float)mip1W, 1.0f / (float)mip1H,
                prw, prh, c.fPreviousFrameJitter[0] / prw, c.fPreviousFrameJitter[1] / prh,
                1.0f / rw, 1.0f / rh, (float)c.iPreviousFrameUpscaleSize[0], (float)c.iPreviousFrameUpscaleSize[1],
                1.0f / (float)c.iMaxUpscaleSize[0], 1.0f / (float)c.iMaxUpscaleSize[1], 0.1f / c.fJitterSequenceLength, 0.0f};
            for (int i = 0; i < 24; i++) u[i] = v[i];
        }

        // Reference 16.111
        void ProfileBegin() {
            s->profSlot = (s->profSlot + 1) % PROF_SLOTS;
            const int slot = s->profSlot, n = s->profCount[slot];
            NVNcounterData* d = reinterpret_cast<NVNcounterData*>(s->dataCpu + s->profOffset + (size_t)slot * PROF_POINTS * 16);
            NVNdevice* device = nvnhook::Device();
            bool valid = n >= 2;
            for (int i = 0; i < n && valid; i++) if (d[i].timestamp == 0) valid = false;
            if (valid) {
                uint64_t prev = nvn.DeviceGetTimestampInNanoseconds(device, &d[0]), first = prev;
                for (int i = 1; i < n; i++) {
                    const uint64_t ns = nvn.DeviceGetTimestampInNanoseconds(device, &d[i]);
                    if (ns >= prev && s->profLabel[slot][i] < PROF_LABELS) s->profSum[s->profLabel[slot][i]] += ns - prev;
                    prev = ns;
                }
                if (prev > first) { s->profTotal += prev - first; s->profFrames++; }
            }
            for (int i = 0; i < PROF_POINTS; i++) { d[i].counter = 0; d[i].timestamp = 0; }
            s->profCount[slot] = 0;
            // Reference 16.112
            const bool quick = menu::Visible();
            if (s->profFrames >= (quick ? 30u : (uint32_t)PROF_PERIOD)) {
                const double f = 1000.0 * s->profFrames;   // Reference 16.113
                ProfileSnapshot& snap = g_profile;
                snap.totalUs = (float)(s->profTotal / f); snap.clearsUs = (float)(s->profSum[PROF_CLEARS] / f);
                snap.copyUs = (float)(s->profSum[PROF_COPY] / f); snap.count = 0;
                for (int p = 0; p < PASS_COUNT && snap.count < 16; p++)
                    if (s->profSum[p]) { XDBG(snap.names[snap.count] = PassName(p);) snap.us[snap.count] = (float)(s->profSum[p] / f); snap.count++; }
                snap.valid = true;
                XDBG(if (!quick && cfg.profile) {
                    XLOG("profile (%u frames, render %dx%d): total %.0f us | clears %.0f", s->profFrames, s->renderSize[0], s->renderSize[1],
                         s->profTotal / f, s->profSum[PROF_CLEARS] / f);
                    XDBG(for (int p = 0; p < PASS_COUNT; p++) if (s->profSum[p]) XLOG(" | %s %.0f", PassName(p), s->profSum[p] / f);)
                    XLOG(" | copy out %.0f\n", s->profSum[PROF_COPY] / f);
                })
                for (int i = 0; i < PROF_LABELS; i++) s->profSum[i] = 0;
                s->profTotal = 0; s->profFrames = 0;
            }
        }

        // Reference 16.114
        bool BeginFrame(NVNcommandBuffer* cmd) {
            const NVNtexturePool* gameTextures; const NVNsamplerPool* gameSamplers;
            if (!nvnhook::GamePools(cmd, &gameTextures, &gameSamplers)) {
                if (!s->loggedPools) { XLOG("game pools of command buffer %p unknown, skipped\n", cmd); s->loggedPools = true; }
                return false;
            }
            s->slot = (s->slot + 1) % SLOTS;
            s->uboUsed = 0;
            nvn.CommandBufferBarrier(cmd, NVN_BARRIER_ORDER_FRAGMENTS_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT);
            nvn.CommandBufferSetTexturePool(cmd, &s->texturePool);
            nvn.CommandBufferSetSamplerPool(cmd, &s->samplerPool);
            return true;
        }

        void EndFrame(NVNcommandBuffer* cmd) {
            const NVNtexturePool* gameTextures; const NVNsamplerPool* gameSamplers;
            nvnhook::GamePools(cmd, &gameTextures, &gameSamplers);
            nvn.CommandBufferSetTexturePool(cmd, gameTextures);
            nvn.CommandBufferSetSamplerPool(cmd, gameSamplers);
        }

        // Reference 16.115
        void CopyOut(NVNcommandBuffer* cmd, const NVNtexture* target, int w, int h) {
            nvn.CommandBufferBarrier(cmd, NVN_BARRIER_ORDER_PRIMITIVES_BIT | NVN_BARRIER_ORDER_FRAGMENTS_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT);
            NVNcopyRegion region{0, 0, 0, w, h, 1};
            nvn.CommandBufferCopyTextureToTexture(cmd, &s->tex[R_OUTPUT], nullptr, &region, target, nullptr, &region, 0);
            nvn.CommandBufferBarrier(cmd, NVN_BARRIER_ORDER_PRIMITIVES_BIT | NVN_BARRIER_ORDER_FRAGMENTS_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT);
        }

        // Reference 16.116
        bool SetupTmaaAux(game::TMAA* self, Frame& f, float k[12], int renderW, int renderH) {
            if (!game::HasTmaaBloom) return false;   // Reference 16.299
            const int parity = game::At<int>(game::TmaaParity) & 1;
            void* pm = game::PixlMan(self);
            const NVNtexture* depthOut = game::TextureOf(game::GetPixlObj(pm, game::PIXL_DEPTH_OUT));
            const NVNtexture* bloomIn = game::TextureOf(game::GetPixlObj(pm, game::PIXL_BLOOM));
            const NVNtexture* bloomOut = game::TextureOf(self->bloom[parity]);
            const NVNtexture* bloomPrev = game::TextureOf(self->bloom[parity ^ 1]);
            const void* view = game::View(self);
            if (!depthOut || !bloomIn || !bloomOut || !bloomPrev || !view) return false;
            if (!(nvn.TextureGetFlags(depthOut) & NVN_TEXTURE_FLAGS_IMAGE) || !(nvn.TextureGetFlags(bloomOut) & NVN_TEXTURE_FLAGS_IMAGE)) return false;
            for (const NVNtexture* t : {depthOut, bloomIn, bloomOut})   // Reference 16.117
                if (nvn.TextureGetWidth(t) < renderW || nvn.TextureGetHeight(t) < renderH) return false;
            k[0] = game::Field<float>(view, game::View_Near); k[1] = game::Field<float>(view, game::View_Far);
            k[2] = cfg.skipBloomWeight;   // Reference 16.118
            k[3] = cfg.skipBloomFall;     // Reference 16.119
            k[4] = (float)renderW; k[5] = (float)renderH;
            k[6] = 1.0f / (float)nvn.TextureGetWidth(bloomPrev); k[7] = 1.0f / (float)nvn.TextureGetHeight(bloomPrev);
            k[8] = cfg.bloomSource == 0 ? 0.0f : cfg.skipBloomGain; k[9] = k[10] = k[11] = 0.0f;   // Reference 16.120
            f.xc2[0] = ExternalId(bloomIn); f.xc2[1] = ExternalId(bloomPrev);
            f.xc2[2] = ExternalImageId(depthOut); f.xc2[3] = ExternalImageId(bloomOut);
            return f.xc2[0] >= 0 && f.xc2[1] >= 0 && f.xc2[2] >= 0 && f.xc2[3] >= 0;
        }

#ifdef XC3FSR_DEBUG
#include "debug/fsr_debug_frame.inc"
#endif
        void RunFsr(game::TMAA* self, NVNcommandBuffer* cmd, const NVNtexture* target, int renderW, int renderH, int upW, int upH) {
            void* pm = game::PixlMan(self);
            const NVNtexture* color = g_colorOverride ? g_colorOverride : game::TextureOf(game::GetPixlObj(pm, game::PIXL_HDR));
            const NVNtexture* depth = game::DepthTexture(pm);
            const NVNtexture* mv = game::TextureOf(game::GetPixlObj(pm, game::PIXL_VELOCITY));
            const NVNtexture* reactive = nullptr;   // Reference 16.121
            if (!color || !depth || !mv) { XDBG(g_diag.state = "FSR skipped: no color / depth / velocity";) return; }
            if (!BeginFrame(cmd)) { XDBG(g_diag.state = "FSR skipped: no command memory";) return; }
            nvnhook::MarkFsr(cmd);
            ProfileBegin();
            Stamp(cmd, PROF_CLEARS);   // Reference 16.122

            Frame f{cmd, ExternalId(color), ExternalId(depth), ExternalId(mv), reactive ? ExternalId(reactive) : -1, (s->resourceFrameIndex & 1) != 0, -1};
            if (f.colorId < 0 || f.depthId < 0 || f.mvId < 0) { XDBG(g_diag.state = "FSR skipped: texture ids full";) EndFrame(cmd); return; }
            // Reference 16.123
            if (nvn.TextureGetFlags(target) & NVN_TEXTURE_FLAGS_IMAGE) f.outputId = ExternalImageId(target);
            if (f.outputId < 0 && s->outputSmall) { XDBG(g_diag.state = "FSR skipped: target image id";) EndFrame(cmd); return; }

            const bool reset = s->firstExecution || (self->flags & 1);
            if (s->firstExecution) {
                Clear(cmd, R_ACC1, 0, 0, 0, 0); Clear(cmd, R_ACC2, 0, 0, 0, 0);
                Clear(cmd, R_LUMA1, 0, 0, 0, 0); Clear(cmd, R_LUMA2, 0, 0, 0, 0);
                Clear(cmd, R_DEFAULT_REACTIVITY, 0, 0, 0, 0); Clear(cmd, R_DEFAULT_EXPOSURE, 0, 0, 0, 0);
            }

            // Reference 16.124
            const void* view = game::View(self);
            float jx = 0, jy = 0, nearZ = 0.1f, farZ = 1000.0f, fovY = FOV_Y_FALLBACK;
            if (view) {
                const float* j = reinterpret_cast<const float*>((const uint8_t*)view + game::View_Jitter);
                // Reference 16.125
                jx = j[0] * (float)renderW * cfg.jitterScaleX; jy = j[1] * (float)renderH * cfg.jitterScaleY;
                const float cot = reinterpret_cast<const float*>((const uint8_t*)view + game::View_Projection)[5];
                if (cot > 0.0f) fovY = 2.0f * atanf(1.0f / cot);
                nearZ = game::Field<float>(view, game::View_Near);
                farZ = game::Field<float>(view, game::View_Far);
            }
            FsrConstants c{};
            s->prevJitter[0] = s->jitter[0]; s->prevJitter[1] = s->jitter[1];
            s->jitter[0] = jx; s->jitter[1] = jy;
            s->prevRenderSize[0] = s->renderSize[0]; s->prevRenderSize[1] = s->renderSize[1];
            s->renderSize[0] = renderW; s->renderSize[1] = renderH;
            s->prevUpscaleSize[0] = s->upscaleSize[0]; s->prevUpscaleSize[1] = s->upscaleSize[1];
            s->upscaleSize[0] = upW; s->upscaleSize[1] = upH;             // Reference 16.126
            if (s->prevRenderSize[0] && (s->prevRenderSize[0] != renderW || s->prevRenderSize[1] != renderH || s->prevUpscaleSize[0] != upW || s->prevUpscaleSize[1] != upH)) {
                s->sizeChanges++;
                XDBG(if (cfg.logEvery > 0 && s->sizeChanges <= 200)   // Reference 16.127
                    XLOG("frame %u: size change %u: render %dx%d -> %dx%d, upscale %dx%d -> %dx%d\n", s->frames, s->sizeChanges,
                         s->prevRenderSize[0], s->prevRenderSize[1], renderW, renderH, s->prevUpscaleSize[0], s->prevUpscaleSize[1], upW, upH);)
            }
            memcpy(c.iRenderSize, s->renderSize, 8);
            memcpy(c.iPreviousFrameRenderSize, s->prevRenderSize, 8);
            memcpy(c.iUpscaleSize, s->upscaleSize, 8);
            memcpy(c.iPreviousFrameUpscaleSize, s->prevUpscaleSize, 8);
            c.iMaxRenderSize[0] = s->maxRenderW; c.iMaxRenderSize[1] = s->maxRenderH;
            c.iMaxUpscaleSize[0] = s->maxUpscaleW; c.iMaxUpscaleSize[1] = s->maxUpscaleH;
            memcpy(c.fJitter, s->jitter, 8);
            memcpy(c.fPreviousFrameJitter, s->prevJitter, 8);

            const float aspect = (float)renderW / (float)renderH;
            c.fTanHalfFOV = tanf(fovY * 0.5f);   // Reference 16.128
            c.fViewSpaceToMetersFactor = 1.0f;
            {   // Reference 16.129
                float fMin = nearZ < farZ ? nearZ : farZ, fMax = nearZ < farZ ? farZ : nearZ;
                const float fQ = fMax / (fMin - fMax);
                c.fDeviceToViewDepth[0] = -1.0f * fQ;
                c.fDeviceToViewDepth[1] = fQ * fMin;
                const float cotHalfFovY = cosf(0.5f * fovY) / sinf(0.5f * fovY);
                c.fDeviceToViewDepth[2] = 1.0f / (cotHalfFovY / aspect);
                c.fDeviceToViewDepth[3] = 1.0f / cotHalfFovY;
            }
            c.fDownscaleFactor[0] = (float)renderW / (float)s->upscaleSize[0];
            c.fDownscaleFactor[1] = (float)renderH / (float)s->upscaleSize[1];
            c.fDeltaPreExposure = 1.0f;
            MvScale(c.fMotionVectorScale);
            // Reference 16.130
            const int phases = (int)(8.0f * powf((float)s->upscaleSize[0] / (float)renderW, 2.0f));
            if (reset || s->jitterPhaseCount == 0) s->jitterPhaseCount = (float)phases;
            else if (phases > (int)s->jitterPhaseCount) s->jitterPhaseCount += 1;
            else if (phases < (int)s->jitterPhaseCount) s->jitterPhaseCount -= 1;
            c.fJitterSequenceLength = s->jitterPhaseCount;
            uint64_t now;
            asm volatile("mrs %0, cntpct_el0" : "=r"(now));
            float dt = s->lastTick ? (float)((double)(now - s->lastTick) / 19200000.0) : (1.0f / 30.0f);
            s->lastTick = now;
            c.fDeltaTime = std::clamp(dt, 0.0f, 1.0f);
            s->frameIndex = reset ? 0.0f : s->frameIndex + 1.0f;
            c.fFrameIndex = s->frameIndex;
            c.fVelocityFactor = 1.0f;   // Reference 16.280
            c.fReactivenessScale = 1.0f;
            c.fShadingChangeScale = cfg.shadingChange ? 1.0f : 0.0f;   // Reference 16.131
            c.fAccumulationAddedPerFrame = 1.0f / 3.0f;
            c.fMinDisocclusionAccumulation = -1.0f / 3.0f;

            uint32_t groups[2], offset[2], numAndMips[2];
            SpdSetup(groups, offset, numAndMips, renderW, renderH);
            SpdConstants spd{numAndMips[1], numAndMips[0], {offset[0], offset[1]}, {(uint32_t)renderW, (uint32_t)renderH}};

            NvnDims dims{};
            const ResDesc& sd = s->desc[R_SPD_MIPS];
            for (int level = 0; level < 6; level++) {
                const int w = sd.width >> level, h = sd.height >> level;
                dims.spdMipDims[level / 2][(level & 1) * 2 + 0] = w > 0 ? w : 1;
                dims.spdMipDims[level / 2][(level & 1) * 2 + 1] = h > 0 ? h : 1;
            }
            const NVNtexture* maskTex = reactive ? reactive : &s->tex[R_DEFAULT_REACTIVITY];
            dims.maskDims[0] = nvn.TextureGetWidth(maskTex); dims.maskDims[1] = nvn.TextureGetHeight(maskTex);
            dims.maskDims[2] = 1; dims.maskDims[3] = 1;
            dims.farthestDims[0] = s->desc[R_FP16X1].width; dims.farthestDims[1] = s->desc[R_FP16X1].height;
            dims.farthestDims[2] = s->desc[R_FARTHEST_MIP1].width; dims.farthestDims[3] = s->desc[R_FARTHEST_MIP1].height;
            MvDecode(dims.mvDecode);
            dims.mvEncoding[0] = 1.0f;
            dims.depthDims[0] = nvn.TextureGetWidth(depth); dims.depthDims[1] = nvn.TextureGetHeight(depth);   // Reference 16.132
            NativeUpsampleConstants(s->jitter, dims.nativeOffSq, dims.nativeBoxW, dims.nativeLanczosW);
            UniformConstants(c, dims.farthestDims[2], dims.farthestDims[3], dims.u);
            const bool resetRecon = !fg::Enabled();   // Reference 16.276
            dims.u[23] = resetRecon ? 1.0f : 0.0f;
            // Reference 16.133
            const bool tmaaAux = g_drawSkippedNow && SetupTmaaAux(self, f, dims.xc2Tmaa, renderW, renderH);
            // Reference 16.134
            const bool rawPlanned = tmaaAux && cfg.bloomSource && g_tmaaU.have == TU_ALL &&
                game::TextureOf(self->hdr[(game::At<int>(game::TmaaParity) & 1) ^ 1]) &&
                game::TextureOf(game::GetResponsiveAAMask(game::PixlMan(self))) &&
                game::TextureOf(game::GetPixlObj(game::PixlMan(self), game::PIXL_VEL_LEN));
            g_auxDone = tmaaAux && !rawPlanned;
            XDBG(g_diag.bloomFiltered = tmaaAux;)

            Ubos u{};
            u.fsr = PushUbo(&c, sizeof(c));
            u.spd = PushUbo(&spd, sizeof(spd));
            u.dims = PushUbo(&dims, sizeof(dims));
            // Reference 16.135
            const float stops = cfg.fsrSharpening == 2 ? ADAPTIVE_SHARPNESS : cfg.fsrSharpness < -0.25f ? -0.25f : (cfg.fsrSharpness > 0.5f ? 0.5f : cfg.fsrSharpness);   // Reference 16.136
            uint32_t rcas[4] = {AsUint(exp2f(-stops)), 0, 0, 0};
            u.rcas = PushUbo(rcas, sizeof(rcas));

            // Reference 16.137
            if (reset) {   // Reference 16.138
                Clear(cmd, f.odd ? R_ACC2 : R_ACC1, 0, 0, 0, 0);
                Clear(cmd, R_SPD_MIPS, 0, 0, 0, 0);
                Clear(cmd, R_FRAME_INFO, -1.0f, 1.0f, 0, 0);
                if (!cfg.shadingChange) Clear(cmd, R_SHADING_CHANGE, 0, 0, 0, 0);
            }
            // Reference 16.139
            if (!(resetRecon && s->reconReset && !reset && s->reconW == renderW && s->reconH == renderH)) ClearUint(cmd, R_RECON_DEPTH, AsUint(1.0f), renderW, renderH);
            s->reconReset = false;
            ComputeBarrier(cmd);
            Stamp(cmd, PROF_CLEARS);

            // Reference 16.140
            const int srcX = (renderW + 7) / 8, srcY = (renderH + 7) / 8;
            // Reference 16.141
#ifndef XC3FSR_MERGED_LI
#define XC3FSR_MERGED_LI 1
#endif
            // Reference 16.142
            const bool mergedLi = XC3FSR_MERGED_LI && renderW == upW && renderH == upH;
            if (mergedLi && !s->loggedColorFormat && nvn.TextureGetFormat(color) != NVN_FORMAT_R11G11B10F) {
                XLOG("input color format 0x%x is not R11G11B10F: negative colors are not clamped by the native accumulate\n", nvn.TextureGetFormat(color));
                s->loggedColorFormat = true;
            }
            const bool noLi = mergedLi && !cfg.lumaInstability;
            const PassId accumulatePass =
                noLi ? (cfg.historyBilinear ? (cfg.fsrSharpening ? PASS_ACCUMULATE_NL_BIL_SHARP : PASS_ACCUMULATE_NL_BIL)
                                            : (cfg.fsrSharpening ? PASS_ACCUMULATE_NL_SHARP : PASS_ACCUMULATE_NL))
                : mergedLi ? (cfg.historyBilinear ? (cfg.fsrSharpening ? PASS_ACCUMULATE_LI_BIL_SHARP : PASS_ACCUMULATE_LI_BIL)
                                                  : (cfg.fsrSharpening ? PASS_ACCUMULATE_LI_SHARP : PASS_ACCUMULATE_LI))
                : (cfg.fsrSharpening ? PASS_ACCUMULATE_SHARP : PASS_ACCUMULATE);
            const int dstX = (s->upscaleSize[0] + 7) / 8, dstY = (s->upscaleSize[1] + 7) / 8;
            const int scX = ((int)(renderW * 0.5f) + 7) / 8, scY = ((int)(renderH * 0.5f) + 7) / 8;
            // Reference 16.143
            const bool shadingChange = cfg.shadingChange != 0;
            // Reference 16.144
            bool ok = Dispatch(rawPlanned ? PASS_PREPARE_INPUTS_TMAA_DEPTH : tmaaAux ? PASS_PREPARE_INPUTS_TMAA : PASS_PREPARE_INPUTS, f, u, srcX, srcY)
                   && (!shadingChange || Dispatch(cfg.shadingChange == 2 ? PASS_SHADING_CHANGE_PYRAMID_FAST : PASS_SHADING_CHANGE_PYRAMID, f, u, (int)groups[0], (int)groups[1], false))
                   && (!shadingChange || Dispatch(PASS_SHADING_CHANGE, f, u, scX, scY))
                   && Dispatch(cfg.thinFeatureLocks ? PASS_PREPARE_REACTIVITY : PASS_PREPARE_REACTIVITY_NOLOCKS, f, u, srcX, srcY)
                   && (mergedLi || Dispatch(PASS_LUMA_INSTABILITY, f, u, srcX, srcY))
                   && Dispatch(accumulatePass, f, u, dstX, dstY);
            if (ok && resetRecon) { s->reconReset = true; s->reconW = renderW; s->reconH = renderH; }
            // Reference 16.145
            if (ok) g_fgInputs = FgInputs{true, &s->tex[R_DILATED_DEPTH], &s->tex[R_DILATED_MV], &s->tex[R_RECON_DEPTH], renderW, renderH,
                                          nearZ, farZ, fovY, c.fDeltaTime * 1000.0f, reset};
            XDBG(if (ok) ok = ProbeFsr(f, u, view, reset, c, renderW, renderH);)   // Reference 16.146
            if (ok && cfg.fsrSharpening) ok = Dispatch(cfg.fsrSharpening == 2 ? PASS_RCAS_ADAPT : PASS_RCAS, f, u, (s->upscaleSize[0] + 15) / 16, (s->upscaleSize[1] + 15) / 16);
            // Reference 16.147
            if (ok && tmaaAux && g_tmaaU.have != TU_ALL && !g_tmaaMissLogged) {
                g_tmaaMissLogged = true;
                XLOG("tmaa bloom: TMAA uniforms incomplete (have 0x%x of 0xf: 1 gParam 2 gInputSize 4 gOutputSize 8 gBlmParm)\n", g_tmaaU.have);
            }
            if (ok && tmaaAux && g_tmaaU.have == TU_ALL) {
                const NVNtexture* prevHdr = game::TextureOf(self->hdr[(game::At<int>(game::TmaaParity) & 1) ^ 1]);
                const NVNtexture* resp = game::TextureOf(game::GetResponsiveAAMask(game::PixlMan(self)));
                f.bloom[0] = f.outputId >= 0 ? ExternalId(target) : s->reservedTextures + ID_TEX + R_OUTPUT;
                f.bloom[1] = prevHdr ? ExternalId(prevHdr) : -1;
                f.bloom[2] = resp ? ExternalId(resp) : -1;
                const NVNtexture* velLen = game::TextureOf(game::GetPixlObj(game::PixlMan(self), game::PIXL_VEL_LEN));
                f.velLen = velLen ? ExternalId(velLen) : -1;
                f.velLenImg = -1;
                if (cfg.bloomSource && f.bloom[1] >= 0 && f.bloom[2] >= 0 && f.velLen >= 0) {
                    // Reference 16.148
                    struct { float c4[14][4]; float uv[4]; int32_t size[4]; float histScale[4]; } b{};
                    memcpy(b.c4, g_tmaaBlock, sizeof(b.c4));
                    const int cw = nvn.TextureGetWidth(color), ch = nvn.TextureGetHeight(color);
                    b.uv[0] = 1.0f / (float)cw; b.uv[1] = 1.0f / (float)ch;
                    b.size[0] = renderW; b.size[1] = renderH; b.size[2] = f.velLenImg >= 0 ? 1 : 0;
                    b.histScale[0] = b.histScale[1] = 1.0f;
                    b.histScale[2] = b.histScale[3] = 1.0f;
                    const int par = game::At<int>(game::TmaaParity) & 1;
                    const NVNtexture* hCur = game::TextureOf(self->hdr[par]);
                    const NVNtexture* hOut = game::TextureOf(self->hdr[par ^ 1]);
                    // Reference 16.149
                    const bool gameColor = hCur && hOut && hCur != hOut && target != hCur && target != hOut && (nvn.TextureGetFlags(hCur) & nvn.TextureGetFlags(hOut) & NVN_TEXTURE_FLAGS_IMAGE) &&
                                           nvn.TextureGetFormat(hCur) == NVN_FORMAT_R11G11B10F && nvn.TextureGetFormat(hOut) == NVN_FORMAT_R11G11B10F &&
                                           nvn.TextureGetWidth(hOut) >= cw && nvn.TextureGetHeight(hOut) >= ch &&
                                           nvn.TextureGetWidth(hCur) == nvn.TextureGetWidth(hOut) && nvn.TextureGetHeight(hCur) == nvn.TextureGetHeight(hOut);
                    {   // Reference 16.150
                        static int lastSource = -1;
                        if (cfg.bloomSource != lastSource) { g_hist.valid = false; g_hist.lastWritten = nullptr; lastSource = cfg.bloomSource; XLOG("bloom source %d\n", lastSource); }
                    }
                    bool ownHistory = false;   // Reference 16.151
                    const bool original = cfg.bloomSource == 1, xc2Bloom = cfg.bloomSource == 3;   // Reference 16.295
                    if (original && TmaaHistReady(MAX_RENDER_W, MAX_RENDER_H, !gameColor) && cw <= g_hist.w && ch <= g_hist.h && (gameColor || g_hist.color)) {
                        const bool useGame = gameColor;   // Reference 16.152
                        // Reference 16.153
                        const bool reset = s->firstExecution || (self->flags & 1) || cw != g_hist.lastW || ch != g_hist.lastH ||
                                           (useGame && hCur != g_hist.lastWritten) || (!useGame && g_hist.lastWritten);
                        if (reset) g_hist.valid = false;
                        g_hist.lastW = cw; g_hist.lastH = ch;
                        g_hist.k ^= 1;
                        f.histOutImg = useGame ? ExternalImageId(hOut) : ExternalImageId(&g_hist.tex[g_hist.k]);
                        const int velOut = ExternalImageId(&g_hist.vel[g_hist.k]);
                        if (g_hist.valid) {   // Reference 16.154
                            if (useGame) {
                                f.histPrev = ExternalId(hCur);
                                b.histScale[0] = (float)cw / (float)nvn.TextureGetWidth(hCur); b.histScale[1] = (float)ch / (float)nvn.TextureGetHeight(hCur);
                            } else {
                                f.histPrev = ExternalId(&g_hist.tex[g_hist.k ^ 1]);
                                b.histScale[0] = (float)cw / (float)g_hist.w; b.histScale[1] = (float)ch / (float)g_hist.h;
                            }
                            const int velPrev = ExternalId(&g_hist.vel[g_hist.k ^ 1]);
                            if (velPrev >= 0) { f.velLen = velPrev; b.histScale[2] = (float)cw / (float)g_hist.w; b.histScale[3] = (float)ch / (float)g_hist.h; }
                        } else {   // Reference 16.155
                            f.histPrev = ExternalId(color);
                            if (velLen) { b.histScale[2] = (float)cw / (float)nvn.TextureGetWidth(velLen); b.histScale[3] = (float)ch / (float)nvn.TextureGetHeight(velLen); }
                        }
                        if (velOut >= 0) { f.velLenImg = velOut; b.size[2] = 1; }
                        b.size[3] = f.histOutImg >= 0 ? 1 : 0;
                        g_hist.valid = f.histOutImg >= 0 && velOut >= 0;
                        ownHistory = f.histOutImg >= 0;
                        g_hist.lastWritten = g_hist.valid && useGame ? hOut : nullptr;
                        XDBG(static int loggedMode = -1;
                        if (loggedMode != (int)useGame) { loggedMode = useGame; XLOG("tmaa history (frame %u): color %s\n", s->frames, useGame ? "in TMAA's hdr[0/1]" : "in own textures"); })
                    }
                    XDBG({   // Reference 16.156
                        const NVNtexture* cb6 = game::TextureOf(game::GetPixlObj(game::PixlMan(self), game::PIXL_BLOOM));
                        const int bw = cb6 ? nvn.TextureGetWidth(cb6) : 0, bh = cb6 ? nvn.TextureGetHeight(cb6) : 0;
                        static int lastKey = 0;
                        const int key = cw * 131 + ch * 7 + bw * 3 + bh + (int)b.c4[3][0] * 17 + (int)b.c4[3][1] * 5;
                        if (key != lastKey) { lastKey = key; XLOG("tmaa raw sizes: color %dx%d bloom %dx%d gInputSize %.0fx%.0f (1/ %.8g %.8g)\n", cw, ch, bw, bh, b.c4[3][0], b.c4[3][1], b.c4[3][2], b.c4[3][3]); }
                    })
                    const bool fsrBlend = !ownHistory;   // Reference 16.157
                    if (fsrBlend) {
                        // Reference 16.158
                        const NVNtexture* prev = game::TextureOf(self->hdr[par ^ 1]);
                        if (prev) { b.histScale[0] = (float)cw / (float)nvn.TextureGetWidth(prev); b.histScale[1] = (float)ch / (float)nvn.TextureGetHeight(prev); }
                        // Reference 16.159
                        const int ow = f.outputId >= 0 ? nvn.TextureGetWidth(target) : s->desc[R_OUTPUT].width;
                        const int oh = f.outputId >= 0 ? nvn.TextureGetHeight(target) : s->desc[R_OUTPUT].height;
                        b.uv[2] = (float)cw * (float)upW / ((float)renderW * (float)ow); b.uv[3] = (float)ch * (float)upH / ((float)renderH * (float)oh);
                        f.histPrev = -1; f.histOutImg = -1; f.velLenImg = -1; b.size[2] = 0; b.size[3] = 0;
                    }
                    u.bloom = PushUbo(&b, sizeof(b));
                    ok = Dispatch(fsrBlend ? (xc2Bloom ? PASS_TMAA_BLOOM_FSR : PASS_TMAA_BLOOM_FSR_XCDE) : (xc2Bloom ? PASS_TMAA_BLOOM_RAW : PASS_TMAA_BLOOM_RAW_XCDE), f, u, srcX, srcY);
                    if (ok) g_auxDone = true;
                    XDBG(g_diag.bloomExact = ok;)
                    XDBG(static bool logged = false;
                    if (!logged) {
                        logged = true;
                        XLOG("tmaa bloom raw: c4[0] %.6g %.6g %.6g %.6g [1] %.6g %.6g %.6g %.6g [3] %.6g %.6g %.6g %.6g [4] %.6g %.6g [13] %.6g %.6g %.6g %.6g, vel len %s\n",
                             b.c4[0][0], b.c4[0][1], b.c4[0][2], b.c4[0][3], b.c4[1][0], b.c4[1][1], b.c4[1][2], b.c4[1][3],
                             b.c4[3][0], b.c4[3][1], b.c4[3][2], b.c4[3][3], b.c4[4][0], b.c4[4][1], b.c4[13][0], b.c4[13][1], b.c4[13][2], b.c4[13][3],
                             f.velLenImg >= 0 ? "written" : "read only");
                    })
                } else if (f.bloom[0] >= 0 && f.bloom[1] >= 0 && f.bloom[2] >= 0) {
                    struct { float in[4], out[4], param0[4], blm[4], uv[4]; int32_t size[4]; } b{};
                    memcpy(b.in, g_tmaaU.inSize, 16); memcpy(b.out, g_tmaaU.outSize, 16);
                    memcpy(b.param0, g_tmaaU.param0, 16); memcpy(b.blm, g_tmaaU.blm, 16);
                    b.uv[0] = 1.0f / (float)nvn.TextureGetWidth(color); b.uv[1] = 1.0f / (float)nvn.TextureGetHeight(color);
                    b.uv[2] = (float)upW / (float)renderW; b.uv[3] = (float)upH / (float)renderH;
                    b.size[0] = renderW; b.size[1] = renderH;
                    u.bloom = PushUbo(&b, sizeof(b));
                    ok = Dispatch(PASS_TMAA_BLOOM, f, u, srcX, srcY);
                    XDBG(g_diag.bloomExact = ok;)
                    XDBG(static bool logged = false;
                    if (!logged) {
                        logged = true;
                        XLOG("tmaa bloom: gParam[0] %.6g %.6g %.6g %.6g, gInputSize %.6g %.6g %.6g %.6g, gOutputSize %.6g %.6g %.6g %.6g, gBlmParm %.6g %.6g %.6g %.6g, color texel %.6g %.6g\n",
                             b.param0[0], b.param0[1], b.param0[2], b.param0[3], b.in[0], b.in[1], b.in[2], b.in[3], b.out[0], b.out[1], b.out[2], b.out[3],
                             b.blm[0], b.blm[1], b.blm[2], b.blm[3], b.uv[0], b.uv[1]);
                    })
                }
            }
            XDBG(if (!ok) g_diag.state = "FSR failed: a pass did not dispatch";)
            if (ok) {
                g_fsrRanLastFrame = true;
                if (f.outputId >= 0)   // Reference 16.160
                    nvn.CommandBufferBarrier(cmd, NVN_BARRIER_ORDER_PRIMITIVES_BIT | NVN_BARRIER_ORDER_FRAGMENTS_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT);
                else
                    CopyOut(cmd, target, upW, upH);
                Stamp(cmd, PROF_COPY);
            }
            EndFrame(cmd);
            s->firstExecution = false;
            s->resourceFrameIndex = (s->resourceFrameIndex + 1) % 2;
        }

        void PollButtons() {}   // Reference 16.161
    }

    // Reference 16.162
    bool g_cropHandheld = false;   // Reference 16.163
    int g_cropY = 0;               // Reference 16.164

    // Reference 16.165
    void CapMain(game::ViewSizes* v, bool final) {
        if (v->mainW <= MAX_RENDER_W && v->mainH <= MAX_RENDER_H) return;
        const float scale = fminf((float)MAX_RENDER_W / (float)v->mainW, (float)MAX_RENDER_H / (float)v->mainH);
        v->mainW = (int)(v->mainW * scale) & ~1;
        v->mainH = (int)(v->mainH * scale) & ~1;
        v->mainPixels = v->mainW * v->mainH;
        if (final) { v->finalW = v->mainW; v->finalH = v->mainH; }
    }

    // Reference 16.166
    HOOK_DEFINE_INLINE(DrManSizesInit) {
        static void Callback(exl::hook::InlineCtx* ctx) {
            game::ViewSizes* v = game::Sizes(reinterpret_cast<void*>(ctx->X[19]));
            if (!v) return;
            XDBG(const int w = v->mainW, h = v->mainH;)
            CapMain(v, true);
            XDBG(XLOG("DrMan init: main %dx%d -> %dx%d, base %dx%d\n", w, h, v->mainW, v->mainH, v->baseW, v->baseH);)
        }
    };

    HOOK_DEFINE_TRAMPOLINE(DrManBeginSetup) {
        static void Callback(void* drMan) {
            {   // Reference 16.167
                game::ViewSizes* v0 = game::Sizes(drMan);
                // Reference 16.168
                const bool want = cfg.handheldCrop && game::Field<int>(drMan, game::DrMan_Docked) == 0;
                static bool pending = false;
                static uint32_t mark = 0;
                bool crop = g_cropHandheld;
                if (want == g_cropHandheld) pending = false;
                else {
                    if (!pending) { pending = true; mark = nvnhook::PresentCount(); }
                    if (nvnhook::FramesDoneSince(mark)) { crop = want; pending = false; }
                }
                if (v0 && v0->baseW > 0 && (crop || g_cropHandheld)) {   // Reference 16.169
                    if (crop != g_cropHandheld) XLOG("handheld crop %s: base %dx%d\n", crop ? "on" : "off", crop ? 1280 : DISPLAY_W, crop ? 720 : DISPLAY_H);
                    v0->baseW = crop ? 1280 : DISPLAY_W;
                    v0->baseH = crop ? 720 : DISPLAY_H;
                    g_cropHandheld = crop;
                }
            }
            Orig(drMan);
            game::ViewSizes* v = game::Sizes(drMan);
            if (!v) return;
            // Reference 16.170
            CapMain(v, false);
            // Reference 16.171
        }
    };

    namespace { bool g_cropped = false; }   // Reference 16.172
    void OnPresentWindow(NVNwindow* window) {
        XDBG(DebugSharpCount();)   // Reference 16.173
        if (!g_1080p) return;   // Reference 16.174
        static int applied = -1;   // Reference 16.175
        const int want = g_cropHandheld ? 1 : 0;
        if (!window || want == applied || !nvnhook::ProcsReady()) return;
        // Reference 16.176
        const bool lowerLeft = nvn.DeviceGetWindowOriginMode(nvnhook::Device()) == NVN_WINDOW_ORIGIN_MODE_LOWER_LEFT;
        g_cropY = want ? (lowerLeft ? DISPLAY_H - 720 : 0) : 0;
        if (want) nvn.WindowSetCrop(window, 0, g_cropY, 1280, 720);
        else nvn.WindowSetCrop(window, 0, 0, DISPLAY_W, DISPLAY_H);
        XLOG("window crop: %s, rows %d.. (origin %s)\n", want ? "1280x720" : "full", g_cropY, lowerLeft ? "lower left" : "upper left");
        applied = want;
        g_cropped = want == 1;
    }
    void OnGameCrop(int y, int w, int h) {   // Reference 16.300
        if (!game::IsXc3) return;
        g_cropY = w == 1280 && h == 720 ? y : 0;
        g_cropped = w == 1280 && h == 720;
        XLOG("window crop by the game: %dx%d, rows %d..\n", w, h, y);
    }
    int WindowCropY() { return g_cropY; }
    bool WindowCropped() { return g_cropped; }

    HOOK_DEFINE_INLINE(ViewportDefault) {   // Reference 16.180
        static void Callback(exl::hook::InlineCtx* ctx) {
            float* wh = reinterpret_cast<float*>(ctx->X[20] + game::Viewport_Ctx_Size);
            wh[0] = (float)DISPLAY_W; wh[1] = (float)DISPLAY_H;
            XDBG(XLOG("default viewport size at %p\n", wh);)
        }
    };

    // Reference 16.285
    namespace crop {
        bool onMain = true;          // Reference 16.287
        float last[6] = {};          // Reference 16.289
        bool IsFull(const float* vp) { return vp[0] == 0.0f && vp[1] == 0.0f && vp[2] == (float)DISPLAY_W && vp[3] == (float)DISPLAY_H; }
    }
    HOOK_DEFINE_TRAMPOLINE(GrlibSetViewport) {
        static void Callback(const float* vp) {
            if (!g_cropHandheld || !vp) { Orig(vp); return; }
            for (int i = 0; i < 6; i++) crop::last[i] = vp[i];
            if (crop::onMain && crop::IsFull(vp)) {
                const float cropped[6] = {0.0f, 0.0f, 1280.0f, 720.0f, vp[4], vp[5]};
                Orig(cropped);
                return;
            }
            Orig(vp);
        }
    };
    // Reference 16.288
    HOOK_DEFINE_TRAMPOLINE(GrlibEndRegisterTarget) {
        static void Callback() {
            Orig();
            if (!g_cropHandheld) { crop::onMain = true; return; }
            const uint8_t* state = **reinterpret_cast<uint8_t* const* const*>(game::Main() + game::GrlibState_Got);
            using GetMain = const uint8_t* (*)();
            const uint8_t* mainTarget = reinterpret_cast<GetMain>(game::Main() + game::GrlibState_GetMainRenderTarget)();
            const bool was = crop::onMain;
            crop::onMain = *reinterpret_cast<const uint8_t* const*>(state + game::GrlibState_Color0) == mainTarget + game::GrlibTarget_ColorRef;
            if (was != crop::onMain && crop::IsFull(crop::last)) {   // Reference 16.290
                const float cropped[6] = {0.0f, 0.0f, 1280.0f, 720.0f, crop::last[4], crop::last[5]};
                GrlibSetViewport::Orig(crop::onMain ? cropped : crop::last);
            }
        }
    };

    // Reference 16.291
    HOOK_DEFINE_INLINE(GsBlurUv) {
        static void Callback(exl::hook::InlineCtx* ctx) {
            if (!g_cropHandheld) return;
            const uint8_t* view = reinterpret_cast<const uint8_t*>(ctx->X[22]);
            const uint8_t* rt = view ? *reinterpret_cast<const uint8_t* const*>(view + 8) : nullptr;
            if (rt && *reinterpret_cast<const void* const*>(rt + 16)) return;
            float* uv = reinterpret_cast<float*>(ctx->X[9]);
            float k = 1280.0f / (float)DISPLAY_W;
            XDBG(if (cfg.debug1080p & 2048) k = 1.0f / k;)
            uv[0] = k; uv[1] = k;
        }
    };

    // Reference 16.296
    HOOK_DEFINE_INLINE(CaptureMainUv) {
        static void Callback(exl::hook::InlineCtx* ctx) {
            if (!g_cropHandheld) return;
            float* scale = reinterpret_cast<float*>(ctx->X[2]);
            scale[0] *= 1280.0f / (float)DISPLAY_W;
            scale[1] *= 720.0f / (float)DISPLAY_H;
        }
    };

    void Patch1080p() {
        auto put = [](uintptr_t offset, uint32_t inst) { exl::patch::CodePatcher p(offset); p.Write<uint32_t>(inst); };
        put(game::Display_Width, 0x5280F015);    // Reference 16.177
        put(game::Display_Height, 0x52808716);   // Reference 16.178
        // Reference 16.179
        XDBG(const int skip = cfg.debug1080p;
             if (skip) XLOG("debug_1080p %d: left out:%s%s%s%s%s%s%s\n", skip, skip & 1 ? " (1: layout 1920x1080 instead)" : "", skip & 2 ? " buffer layout 1288x728" : "",
                       skip & 4 ? " default viewport" : "", skip & 8 ? " beginSetup hook" : "", skip & 128 ? " layer group rects" : "", skip & 256 ? " linked layout scale" : "", skip & 512 ? " window frame borders" : "");)
        XDBG(if (!(skip & 4))) ViewportDefault::InstallAtOffset(game::Viewport_AfterStore);
        put(game::ViLayer_Adrp, game::ViLayer_Inst[0]);    // Reference 16.182
        put(game::ViLayer_Load, game::ViLayer_Inst[1]);
        put(game::ViLayer_Store, game::ViLayer_Inst[2]);   // Reference 16.183
#ifdef XC3FSR_SCREEN_FULL
        // Reference 16.184
        put(game::Screen_Width, 0x5280F000);     // Reference 16.185
        put(game::Screen_Height, 0x52808700);    // Reference 16.186
#else
        // Reference 16.187
        XDBG(if (skip & 1) {   // Reference 16.188
            for (const uintptr_t at : game::PixlMem_RootWidthCalls) put(at, 0x5280F000);    // Reference 16.189
            for (const uintptr_t at : game::PixlMem_RootHeightCalls) put(at, 0x52808700);   // Reference 16.190
        } else if (!(skip & 2))) {
            for (const uintptr_t at : game::PixlMem_RootWidthCalls) put(at, 0x5280A100);    // Reference 16.191
            for (const uintptr_t at : game::PixlMem_RootHeightCalls) put(at, 0x52805B00);   // Reference 16.192
        }
#endif
        // Reference 16.264
        XDBG(if (!(cfg.debug1080p & 128))) {
            put(game::LayerRect_LoadW, game::LayerRect_LoadW_Layout);
            put(game::LayerRect_LoadH, game::LayerRect_LoadH_Layout);
        }
        // Reference 16.283
        XDBG(if (!(cfg.debug1080p & 256))) put(game::LayerGrp_EndLinkInvScale, game::LayerGrp_EndLinkInvScale_One);
        XDBG(if (!(cfg.debug1080p & 512))) put(game::LayerMesh_WinHeightNdc, game::LayerMesh_WinHeightNdc_One);   // Reference 16.284
        XDBG(if (!(cfg.debug1080p & 1024))) { GrlibSetViewport::InstallAtOffset(game::GrlibState_SetViewport); GrlibEndRegisterTarget::InstallAtOffset(game::GrlibState_EndRegisterTarget); GsBlurUv::InstallAtOffset(game::LayerGsBlur_UvStored); CaptureMainUv::InstallAtOffset(game::DrPixl_CaptureMainUvSet); }   // Reference 16.286
        // Reference 16.204
        XDBG(if (!(skip & 8))) DrManBeginSetup::InstallAtOffset(game::DrMan_BeginSetup);
        DrManSizesInit::InstallAtOffset(game::DrMan_SizesInit);
    }

    void Boot1080p() {
        g_1080p = true;
        MAX_RENDER_W = 1288; MAX_RENDER_H = 728;
        DISPLAY_W = 1920; DISPLAY_H = 1080;
        Patch1080p();
        XLOG("1080p output: display 1920x1080, 3D at most %dx%d, FSR upscales\n", MAX_RENDER_W, MAX_RENDER_H);
    }
    bool Output1080p() { return g_1080p; }

    // Reference 16.205
    float gameDrInput = 0;
    int g_drHeight = 0;   // Reference 16.301
    int DrHeight() { return g_drHeight; }
    HOOK_DEFINE_INLINE(GpuCostInput) {
        static void Callback(exl::hook::InlineFloatCtx* ctx) { gameDrInput = ctx->S[0]; }
    };

    HOOK_DEFINE_TRAMPOLINE(GpuCostUpdate) {
        static void Callback(uint8_t* cost, const void* parm) {
            Orig(cost, parm);
            void* drMan = game::DrManInstance();
            game::ViewSizes* v = game::Sizes(drMan);
            if (!v || v->baseH <= 0) return;
            const bool docked = game::Field<int>(drMan, game::DrMan_Docked) != 0;
            if (game::IsXc3 && CheckerboardBoot()) {   // Reference 16.302
                const float base = docked ? 1080.0f : 720.0f;
                int lo = docked ? cfg.cbDockedMin : cfg.cbHandheldMin, hi = docked ? cfg.cbDockedMax : cfg.cbHandheldMax;
                if (lo > hi) lo = hi;
                auto scale = [&](int lines) { return std::min(1.0f, 2.0f * (float)lines / base); };   // Reference 16.303
                const float mx = scale(hi), mn = cfg.cbDynres ? scale(lo) : mx;
                float* f = reinterpret_cast<float*>(cost);
                f[game::GpuCost_MaxX / 4] = mx; f[game::GpuCost_MaxY / 4] = mx; f[game::GpuCost_MinX / 4] = mn; f[game::GpuCost_MinY / 4] = mn;
                XDBG(if (cfg.log) { static int lastH = -1; if (v->mainH != lastH) { lastH = v->mainH; XLOG("checkerboard dr: main %dx%d render %dx%d, range %.3f-%.3f (%s)\n", v->mainW, v->mainH, v->renderW, v->renderH, mn, mx, docked ? "docked" : "handheld"); } })
                return;
            }
            XDBG(static int loggedDocked = -1;
                 if (loggedDocked != (int)docked) {
                     loggedDocked = docked;
                     const float* f = reinterpret_cast<const float*>(cost);
                     XLOG("dynres: %s, game range x %.3f-%.3f y %.3f-%.3f (docked base; handheld scales it), used %d, base %dx%d\n",
                          docked ? "docked" : "handheld", f[game::GpuCost_MinX / 4], f[game::GpuCost_MaxX / 4], f[game::GpuCost_MinY / 4],
                          f[game::GpuCost_MaxY / 4], cost[game::GpuCost_Enabled], v->baseW, v->baseH);
                 })
            const bool cut = fps::Cutscene();   // Reference 16.206
            int lo = cut ? (docked ? FsrDocked(cfg.dynresCutDockedMin) : cfg.dynresCutHandheldMin) : (docked ? FsrDocked(cfg.dynresDockedMin) : cfg.dynresHandheldMin);
            int hi = cut ? (docked ? FsrDocked(cfg.dynresCutDockedMax) : cfg.dynresCutHandheldMax) : (docked ? FsrDocked(cfg.dynresDockedMax) : cfg.dynresHandheldMax);
            bool dynOn = cut ? cfg.dynresCutscenes != 0 : cfg.dynres != 0;
            XDBG(if (cfg.drToggle > 0) {   // Reference 16.207
                static uint32_t calls = 0;
                dynOn = ((calls++ / (uint32_t)cfg.drToggle) & 1) != 0;
            })
            if (lo > hi) lo = hi;
            int level = *reinterpret_cast<const int*>(cost + game::GpuCost_Level);
            XDBG(if (cfg.log) {   // Reference 16.208
                static int lastLevel = -1;
                if (level != lastLevel)
                    XLOG("dr: game level %d -> %d, its input %.1f, load %.1f (target %.1f, counter %d)\n", lastLevel, level, gameDrInput, fps::LastDrLoad(),
                         *reinterpret_cast<const float*>(cost + 4), *reinterpret_cast<const int*>(cost + 56));
                lastLevel = level;
            })
            level = std::clamp(level, 0, 5);
            // Reference 16.209
            constexpr int DYNRES_SETTLE = 4, DYNRES_EARLY_N = 4;
            constexpr uint64_t DYNRES_MEMORY_TICKS = 19200000ull * 3;   // Reference 16.267
            constexpr float DYNRES_LIGHTER = 0.9f;
            constexpr uint64_t DYNRES_HOLD_TICKS = 19200000 / 2;
            constexpr float DYNRES_UP_MARGIN = 4.0f, DYNRES_EARLY = 1.15f;
            static int applied = -1, held = 0, appliedDocked = -1, loadN = 0;
            static float loadSum = 0;
            constexpr int DYNRES_STEP = 16, DYNRES_MAX_LEVELS = 1088 / DYNRES_STEP;   // Reference 16.259
            static float seenLoad[DYNRES_MAX_LEVELS + 1] = {};
            static uint64_t seenAt[DYNRES_MAX_LEVELS + 1] = {};
            static int memLevel = -1;   // Reference 16.268
            static float memLoad = 0, memFrame = 0;
            static bool memArm = false;
            static uint64_t heldSince = 0;
            static float frameSum = 0, seenFrame[DYNRES_MAX_LEVELS + 1] = {};   // Reference 16.258
            static uint64_t seenFrameAt[DYNRES_MAX_LEVELS + 1] = {};
            const float margin = 1.0f + 0.01f * (float)std::clamp(cut ? cfg.dynresCutMargin : cfg.dynresMargin, 1, 20);   // Reference 16.261
            const bool capped = (float)fps::TargetFps() * margin > fps::FrameRateCap() - 0.5f;   // Reference 16.263
            const bool fpsRule = dynOn && !fps::Locked() && !fps::FrameGenerationWanted() && !capped;
            uint64_t now; asm volatile("mrs %0, cntpct_el0" : "=r"(now));
            const int DYNRES_LEVELS = dynOn ? std::clamp((hi - lo + DYNRES_STEP - 1) / DYNRES_STEP, 0, DYNRES_MAX_LEVELS) : 0;
            auto levelH = [&](int l) { return dynOn ? std::max(lo, hi - DYNRES_STEP * l) : 720; };
            const float target = *reinterpret_cast<const float*>(cost + 4);
            static int rangeLo = -1, rangeHi = -1;   // Reference 16.260
            if (applied >= 0 && (lo != rangeLo || hi != rangeHi)) {
                const int oldH = rangeHi - DYNRES_STEP * applied;
                applied = std::clamp((hi - oldH + DYNRES_STEP / 2) / DYNRES_STEP, 0, DYNRES_LEVELS);
                for (uint64_t& a : seenAt) a = 0;
                for (uint64_t& a : seenFrameAt) a = 0;
            }
            rangeLo = lo; rangeHi = hi;
            if (appliedDocked != (int)docked || applied < 0) { applied = level * DYNRES_LEVELS / 5; held = 0; for (uint64_t& a : seenAt) a = 0; for (uint64_t& a : seenFrameAt) a = 0; loadSum = 0; frameSum = 0; loadN = 0; appliedDocked = docked; heldSince = now; memLevel = -1; memArm = false; }   // Reference 16.210
            else {
                if (++held > (fpsRule ? 2 : DYNRES_SETTLE)) { loadSum += gameDrInput; frameSum += fps::FrameSeconds(); loadN++; }
                const float run = loadN > 0 ? loadSum / (float)loadN : 0.0f;
                const float goal = 1.0f / (float)fps::TargetFps(), frameRun = loadN > 0 ? frameSum / (float)loadN : 0.0f;
                const float over = fpsRule ? frameRun / goal * 100.0f : run, limit = fpsRule ? 100.0f / margin : cut || (capped && !fps::FrameGenerationWanted()) ? 3.0f + 100.0f / margin : target;
                const bool early = applied < DYNRES_LEVELS && (fpsRule ? loadN >= 3 && over > limit : loadN >= DYNRES_EARLY_N && over > limit * DYNRES_EARLY);   // Reference 16.257
                if ((now - heldSince >= DYNRES_HOLD_TICKS || early) && loadN > 0) {
                    const float avg = run, frame = frameRun;
                    seenLoad[applied] = avg; seenAt[applied] = now;
                    seenFrame[applied] = frame; seenFrameAt[applied] = now;
                    if (memArm) { memArm = false; memLevel = applied; memLoad = avg; memFrame = frame; }
                    else if (memLevel >= 0) {   // Reference 16.269
                        const float hm = (float)levelH(memLevel), ha = (float)levelH(applied), k = (hm * hm) / (ha * ha);
                        if (fpsRule ? frame * k < memFrame * DYNRES_LIGHTER : avg * k < memLoad * DYNRES_LIGHTER) {
                            for (uint64_t& a : seenAt) a = 0;
                            for (uint64_t& a : seenFrameAt) a = 0;
                            memLevel = -1;
                        }
                    }
                    auto fresh = [&](const uint64_t* at, int l) { return at[l] != 0 && now - at[l] < DYNRES_MEMORY_TICKS; };
                    int next = applied;
                    if (over > limit && applied < DYNRES_LEVELS) {   // Reference 16.262
                        const float hc = (float)levelH(applied);
                        next = applied + 1;
                        const float aim = fpsRule ? 100.0f / (2.0f * margin - 1.0f) : limit;
                        while (next < DYNRES_LEVELS) { const float hn = (float)levelH(next); if (over * (hn * hn) / (hc * hc) <= aim) break; next++; }
                    }
                    else if (applied > 0 && fpsRule) {   // Reference 16.270
                        const float hc = (float)levelH(applied);
                        for (int u = applied - 1; u >= 0; u--) {
                            const float hu = (float)levelH(u);
                            const bool seenSlow = fresh(seenFrameAt, u) && seenFrame[u] > goal / margin;
                            if (frame * (hu * hu) / (hc * hc) < goal / (1.0f + 1.6f * (margin - 1.0f)) && !seenSlow) next = u; else break;
                        }
                    }
                    else if (applied > 0) {
                        const float hc = (float)levelH(applied);
                        for (int u = applied - 1; u >= 0; u--) {
                            const float hu = (float)levelH(u);
                            float pred = avg * (hu * hu) / (hc * hc);
                            if (fresh(seenAt, u) && seenLoad[u] > pred) pred = seenLoad[u];
                            if (pred < limit - DYNRES_UP_MARGIN) next = u; else break;
                        }
                    }
                    if (next > applied) memArm = true;
                    XDBG(if (cfg.log && next != applied) XLOG("dr: level %d -> %d (load %.1f over %d updates, target %.1f)\n", applied, next, avg, loadN, target);)
                    if (next != applied) applied = next;
                    held = 0; loadSum = 0; frameSum = 0; loadN = 0; heldSince = now;
                }
            }
            *reinterpret_cast<int*>(cost + game::GpuCost_Level) = DYNRES_LEVELS ? (applied * 5 + DYNRES_LEVELS / 2) / DYNRES_LEVELS : 0;
            const int h = levelH(applied);
            if (game::IsXc3) {   // Reference 16.304
                XDBG(if (cfg.log && h != g_drHeight) XLOG("dr: render height %d -> %d (%s, range %d-%d)\n", g_drHeight, h, docked ? "docked" : "handheld", lo, hi);)
                g_drHeight = dynOn ? h : hi;
                return;
            }
            // Reference 16.211
            auto gameSize = [](int base, int pct) { int n = (int)((float)base * ((float)pct * 0.01f)); return n + ((-n) & 7); };
            // Reference 16.212
            auto fits = [&](int p) { return gameSize(v->baseH, p) <= MAX_RENDER_H && gameSize(v->baseW, p) <= MAX_RENDER_W; };
            int percent = 100;
            for (int p = 10; p <= 100; p++) if (gameSize(v->baseH, p) >= h) { percent = p; break; }
            while (percent > 10 && !fits(percent)) percent--;
            const float scale = percent >= 100 ? 1.0f : ((float)percent + 0.5f) / 100.0f;   // Reference 16.213
            *reinterpret_cast<float*>(cost + game::GpuCost_ScaleX) = scale;
            *reinterpret_cast<float*>(cost + game::GpuCost_ScaleY) = scale;
            // Reference 16.214
            if (g_1080p) cost[game::GpuCost_Enabled] = 1;
        }
    };

    // Reference 16.215
    // Reference 16.271
    bool g_secondaryView = false;
    bool MainView(const game::TMAA* t) {
        const game::ViewSizes* v = game::Sizes(t->drMan);
        return !v || v->finalW >= 512;
    }
    HOOK_DEFINE_TRAMPOLINE(TmaaRender) {
        static void Callback(void* self) {
            g_secondaryView = !MainView(static_cast<const game::TMAA*>(self));
            if (g_secondaryView) { Orig(self); return; }   // Reference 16.272
            xc3::RestorePostTargets();   // Reference 16.305
            XDBG(GameTimingBegin(game::CurrentCommandBuffer());)
            g_skipArmed = cfg.mode == MODE_FSR && cfg.skipTmaaDraw && g_fsrRanLastFrame && !xc3::TmaaDepthNeeded();   // Reference 16.306
            XDBG(g_uniLog = !g_skipArmed && cfg.logEvery > 0 && (s->frames + 1) % cfg.logEvery == 0;)
            g_inTmaa = true;
            g_tmaaBlmSet = false;
            g_tmaaU.have = 0;
            XDBG(DebugTmaaRenderBegin();)
            g_drawSkipped = false;
            Orig(self);
            g_skipArmed = false;
            XDBG(GameStamp(game::CurrentCommandBuffer(), GT_RENDER_END);)
        }
    };
    HOOK_DEFINE_TRAMPOLINE(SetF32SetVec4) {
        static void Callback(void* self, uint32_t ofs, const float* v) {
            XDBG(DebugVec4(ofs, v);)   // Reference 16.216
            if (g_inTmaa && v && ofs == g_uOfs[3]) { g_tmaaBlmScale = v[0]; g_tmaaBlmSet = true; }
            if (g_inTmaa && v) CaptureTmaaUniform(ofs, v, false);
            if (g_inTmaa && v) CaptureTmaaBlock(ofs, v, 1, false);
            Orig(self, ofs, v);
        }
    };
    HOOK_DEFINE_TRAMPOLINE(SetF32SetVec4Array) {
        static void Callback(void* self, uint32_t ofs, const float* v, int count) {
            XDBG(DebugVec4Array(ofs, v, count);)
            if (g_inTmaa && v && count > 0) CaptureTmaaUniform(ofs, v, true);
            if (g_inTmaa && v && count > 0) CaptureTmaaBlock(ofs, v, count, true);
            Orig(self, ofs, v, count);
        }
    };

    // Reference 16.217
    HOOK_DEFINE_TRAMPOLINE(DrawIndexed) {
        static void Callback(void* list) {
            if (g_skipArmed) { g_skipArmed = false; g_drawSkipped = true; return; }
            Orig(list);
        }
    };
    float EventFrame();
#ifdef XC3FSR_DEBUG
#include "debug/fsr_debug_hooks.inc"
#endif
    // Reference 16.266
    HOOK_DEFINE_TRAMPOLINE(UniformOfs) {
        static int Callback(const void* shader, uint32_t block, const char* name) {
            const int ofs = Orig(shader, block, name);
            if (g_inTmaa && name && ofs >= 0) {
                static const char* const kNames[4] = {"gParam[0]", "gInputSize", "gOutputSize", "gBlmParm"};
                for (int i = 0; i < 4; i++) if (!strcmp(name, kNames[i])) g_uOfs[i] = (uint32_t)ofs;
            }
            XDBG(DebugUniformOfs(name, block, ofs);)
            return ofs;
        }
    };
    // Reference 16.218
    HOOK_DEFINE_TRAMPOLINE(MotionBlurRender) {
        static void Callback(void* self) {
            if (!cfg.motionBlur) return;
            XDBG(g_inBlur = true; g_blurSet = false;)
            Orig(self);
            XDBG(DebugBlurEnd();)
        }
    };

    // Reference 16.219
    HOOK_DEFINE_TRAMPOLINE(TmaaSharpness) {
        static float Callback(const void* parm, unsigned int index) {
            const float scale = cfg.mode == MODE_TMAA_SHARP ? 1.0f : cfg.mode == MODE_TMAA ? 0.0f : g_secondaryView ? 1.0f : cfg.mode == MODE_FSR ? cfg.gameSharpness : 0.0f;   // Reference 16.273
            XDBG(g_diag.sharpCalls++;)
            return Orig(parm, index) * scale;
        }
    };

    // Reference 16.220
    HOOK_DEFINE_INLINE(JitterOn) {
        static void Callback(exl::hook::InlineCtx* ctx) { if (cfg.mode == MODE_NO_AA) ctx->X[0] = 0; }
    };

    HOOK_DEFINE_INLINE(TmaaDrawn) {
        static void Callback(exl::hook::InlineCtx* ctx) {
            if (g_secondaryView) return;
            // Reference 16.221
            OnTmaaDrawn(reinterpret_cast<game::TMAA*>(ctx->X[game::TmaaObj_Reg]), *reinterpret_cast<const uint8_t*>(ctx->X[game::TmaaParm_Reg] + game::TmaaParm_ColorCopyOut) != 0);
        }
    };

    // Reference 16.307
    void RunFinal(game::TMAA* self) {
        const NVNtexture* target = g_finalTarget;
        g_finalTarget = nullptr;
        if (!s->deviceReady || !target || !self) return;
        NVNcommandBuffer* cmd = game::CurrentCommandBuffer();
        uint8_t* pm = static_cast<uint8_t*>(game::PixlMan(self));
        const uint8_t* post = pm ? *reinterpret_cast<uint8_t* const*>(pm + 5840) : nullptr;
        const NVNtexture* color = post ? game::TextureOf(*reinterpret_cast<void* const*>(post + 488)) : nullptr;
        const game::ViewSizes* v = game::Sizes(self->drMan);
        if (!cmd || !color || !v) return;
        const int renderW = v->mainW, renderH = v->mainH;
        const int upW = nvn.TextureGetWidth(target), upH = nvn.TextureGetHeight(target);
        XDBG(const bool log = (int)s->frames <= cfg.logFrames || (cfg.logEvery > 0 && s->frames % cfg.logEvery == 0);
             if (log) XLOG("final pass (frame %u): colour %p %dx%d f%d, target %p %dx%d f%d flags 0x%x, render %dx%d\n", s->frames, color, nvn.TextureGetWidth(color),
                          nvn.TextureGetHeight(color), nvn.TextureGetFormat(color), target, upW, upH, nvn.TextureGetFormat(target), nvn.TextureGetFlags(target), renderW, renderH);)
        if (renderW <= 0 || renderH <= 0 || renderW > MAX_RENDER_W || renderH > MAX_RENDER_H || upW > DISPLAY_W || upH > DISPLAY_H || upW < renderW || upH < renderH) {
            XDBG(g_diag.state = "final pass: sizes out of range";)
            return;
        }
        if (!s->texturesReady) {
            if (s->texturesFailed) return;
            if (!BuildTextures(MAX_RENDER_W, MAX_RENDER_H, DISPLAY_W, DISPLAY_H, nvn.TextureGetFormat(target), (nvn.TextureGetFlags(target) & NVN_TEXTURE_FLAGS_IMAGE) != 0)) { s->texturesFailed = true; return; }
        }
        {
            const int format = nvn.TextureGetFormat(target), flags = nvn.TextureGetFlags(target);
            if (!(flags & NVN_TEXTURE_FLAGS_IMAGE) && (format != s->outputFormat || s->outputSmall)) { s->firstExecution = true; XDBG(g_diag.state = "final pass: target not an image";) return; }
        }
        XDBG(g_diag.state = "FSR ran (final pass)"; g_diag.targetW = upW; g_diag.targetH = upH; g_diag.targetFormat = nvn.TextureGetFormat(target);)
        g_colorOverride = color;
        RunFsr(self, cmd, target, renderW, renderH, upW, upH);
        g_colorOverride = nullptr;
    }

    XDBG(uint32_t TmaaFrames() { return s->frames; })
    XDBG(void TraceLabels(int count, const NVNtexture* const* colors, const NVNtexture* depth, char* out, size_t n) {
        int o = 0;
        for (int i = 0; i < count && i < 4; i++) o += snprintf(out + o, n - o, "%s%s", i ? "," : "", colors && colors[i] ? TexLabel(colors[i]) : "-");
        snprintf(out + o, n - o, " depth %s", depth ? TexLabel(depth) : "-");
    })
    void OnSetRenderTargets(int count, const NVNtexture* const* colors) {
        if (g_inFinal && !g_finalTarget && count > 0 && colors && colors[0]) g_finalTarget = colors[0];
    }

    HOOK_DEFINE_TRAMPOLINE(FinalPass) {
        static void Callback(game::TMAA* self, uint32_t mode) {
            if (!game::FsrInFinalPass) { Orig(self, mode); xc3::RestorePostTargets(); return; }   // Reference 16.308
            if (cfg.mode != MODE_FSR || (mode != 2 && mode != 4) || g_secondaryView) { Orig(self, mode); return; }
            if (xc3::VideoPlaying()) { s->firstExecution = true; Orig(self, mode); return; }   // Reference 16.309
            g_inFinal = true; g_finalTarget = nullptr;
            Orig(self, mode);
            g_inFinal = false;
            RunFinal(self);
        }
    };

    void Init() {
        nvnhook::Install();
        FinalPass::InstallAtOffset(game::TMAA_RenderSharpness);
        TmaaDrawn::InstallAtOffset(game::TMAA_RenderTMAA_AfterDraw);
        TmaaRender::InstallAtOffset(game::TMAA_Render);
        DrawIndexed::InstallAtOffset(game::Grlib_DrawIndexed);
        SetF32SetVec4::InstallAtOffset(game::Grlib_SetF32SetVec4);
        SetF32SetVec4Array::InstallAtOffset(game::Grlib_SetF32SetVec4Array);
        JitterOn::InstallAtOffset(game::ViewWork_Begin_TmaaOnCheck);
        TmaaSharpness::InstallAtOffset(game::PostParm_GetTMAASharpness);
        MotionBlurRender::InstallAtOffset(game::MotionBlur2_Render);
        UniformOfs::InstallAtOffset(game::Grlib_GetUniformBlockValOfs);
        GpuCostUpdate::InstallAtOffset(game::DrCalcGpuCost_Update);
        if (game::Ported(game::DrCalcGpuCost_Update)) GpuCostInput::InstallAtOffset(game::GpuCost_InputSite);   // Reference 16.222
        XDBG(InstallDebugHooks();)   // Reference 16.223
    }

    // Reference 16.224
    void CopyInputOut(game::TMAA* self, bool colorCopyOut XDBG(, bool log)) {
        NVNcommandBuffer* cmd = game::CurrentCommandBuffer();
        const NVNtexture* target = colorCopyOut ? game::TextureOf(game::GetPixlObj(game::PixlMan(self), game::PIXL_COLOR_COPY))
                                                : game::TextureOf(self->hdr[game::At<int>(game::TmaaParity) & 1]);
        const NVNtexture* color = game::TextureOf(game::GetPixlObj(game::PixlMan(self), game::PIXL_HDR));
        if (!cmd || !target || !color) { XDBG(g_diag.state = "skipped: no target / color";) return; }
        int w = nvn.TextureGetWidth(color), h = nvn.TextureGetHeight(color);
        if (nvn.TextureGetWidth(target) < w) w = nvn.TextureGetWidth(target);
        if (nvn.TextureGetHeight(target) < h) h = nvn.TextureGetHeight(target);
        if (const game::ViewSizes* v = game::Sizes(self->drMan)) {
            if (v->mainW > 0 && v->mainH > 0 && v->mainW <= w && v->mainH <= h) { w = v->mainW; h = v->mainH; }
        }
        XDBG(if (log) XLOG("  no AA: input copied to %s, %dx%d\n", colorCopyOut ? "color copy (15)" : "hdr[parity]", w, h);)
        nvn.CommandBufferBarrier(cmd, NVN_BARRIER_ORDER_PRIMITIVES_BIT | NVN_BARRIER_ORDER_FRAGMENTS_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT);
        NVNcopyRegion region{0, 0, 0, w, h, 1};
        nvn.CommandBufferCopyTextureToTexture(cmd, color, nullptr, &region, target, nullptr, &region, 0);
        nvn.CommandBufferBarrier(cmd, NVN_BARRIER_ORDER_PRIMITIVES_BIT | NVN_BARRIER_ORDER_FRAGMENTS_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT);
    }


    // Reference 16.225
    void FillSkippedBloom(game::TMAA* self) {
        if (!game::HasTmaaBloom) return;
        NVNcommandBuffer* cmd = game::CurrentCommandBuffer();
        void* pm = game::PixlMan(self);
        const NVNtexture* bloomIn = game::TextureOf(game::GetPixlObj(pm, game::PIXL_BLOOM));
        const NVNtexture* bloomOut = game::TextureOf(self->bloom[game::At<int>(game::TmaaParity) & 1]);
        const NVNtexture* hdrIn = game::TextureOf(game::GetPixlObj(pm, game::PIXL_HDR));
        const NVNtexture* hdrOut = game::TextureOf(self->hdr[game::At<int>(game::TmaaParity) & 1]);
        const game::ViewSizes* v = game::Sizes(self->drMan);
        if (!cmd || !bloomIn || !bloomOut || !hdrIn || !hdrOut || !v) return;
        const int inTexW = nvn.TextureGetWidth(hdrIn), inTexH = nvn.TextureGetHeight(hdrIn);
        const int outTexW = nvn.TextureGetWidth(hdrOut), outTexH = nvn.TextureGetHeight(hdrOut);
        if (inTexW <= 0 || inTexH <= 0 || outTexW <= 0 || outTexH <= 0) return;
        const int mainW = v->mainW > 0 && v->mainW <= inTexW ? v->mainW : inTexW, mainH = v->mainH > 0 && v->mainH <= inTexH ? v->mainH : inTexH;
        const int finalW = v->finalW > 0 && v->finalW <= outTexW ? v->finalW : outTexW, finalH = v->finalH > 0 && v->finalH <= outTexH ? v->finalH : outTexH;
        const int bInW = nvn.TextureGetWidth(bloomIn), bInH = nvn.TextureGetHeight(bloomIn);
        const int bOutW = nvn.TextureGetWidth(bloomOut), bOutH = nvn.TextureGetHeight(bloomOut);
        const int srcW = (int)((int64_t)bInW * mainW / inTexW), srcH = (int)((int64_t)bInH * mainH / inTexH);
        const int dstW = (int)((int64_t)bOutW * finalW / outTexW), dstH = (int)((int64_t)bOutH * finalH / outTexH);
        if (srcW <= 0 || srcH <= 0 || dstW <= 0 || dstH <= 0) return;
        static int loggedKey = 0;
        const int key = srcW * 7919 + srcH * 31 + dstW * 3 + dstH;
        if (loggedKey != key) {
            loggedKey = key;
            XLOG("skip_tmaa_draw: bloom in %dx%d format 0x%x region %dx%d -> bloom out %dx%d format 0x%x region %dx%d (main %dx%d of %dx%d, final %dx%d of %dx%d)\n",
                 bInW, bInH, nvn.TextureGetFormat(bloomIn), srcW, srcH, bOutW, bOutH, nvn.TextureGetFormat(bloomOut), dstW, dstH,
                 mainW, mainH, inTexW, inTexH, finalW, finalH, outTexW, outTexH);
        }
        nvn.CommandBufferBarrier(cmd, NVN_BARRIER_ORDER_PRIMITIVES_BIT | NVN_BARRIER_ORDER_FRAGMENTS_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT);
        NVNcopyRegion src{0, 0, 0, srcW, srcH, 1}, dst{0, 0, 0, dstW, dstH, 1};
        const int flags = (srcW == dstW && srcH == dstH) ? NVN_COPY_FLAGS_NONE : (NVN_COPY_FLAGS_LINEAR_FILTER_BIT | NVN_COPY_FLAGS_ENGINE_2D_BIT);
        nvn.CommandBufferCopyTextureToTexture(cmd, bloomIn, nullptr, &src, bloomOut, nullptr, &dst, flags);
        nvn.CommandBufferBarrier(cmd, NVN_BARRIER_ORDER_PRIMITIVES_BIT | NVN_BARRIER_ORDER_FRAGMENTS_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT);
    }

    void OnTmaaDrawnBody(game::TMAA* self, bool colorCopyOut);

    // Reference 16.226
    float EventFrame() {
        if (!game::Ported(game::EventFrameMan_Got)) return fps::EventActive() ? fps::CutsceneFrame() : -1;   // Reference 16.282
        if (!fps::EventActive()) return -1;
        const uint8_t* fm = *reinterpret_cast<uint8_t* const*>(game::Main() + game::EventFrameMan_Got);
        return fm ? *reinterpret_cast<const float*>(fm + game::EventFrameMan_Frame) : -1;
    }
    uint32_t CutsceneFrame() { const float f = EventFrame(); return f > 0 ? (uint32_t)f : 0; }
    void OnTmaaDrawn(game::TMAA* self, bool colorCopyOut) {
        XDBG(g_lastTmaaDbg = self;)
        XDBG(DebugOnTmaaDrawn();)   // Reference 16.227
        g_skipArmed = false;   // Reference 16.228
        XDBG(g_uniLog = false;)
        g_inTmaa = false;
        const bool drawSkipped = g_drawSkipped;
        g_drawSkipped = false;
        g_drawSkippedNow = drawSkipped;
        g_auxDone = false;
        XDBG(g_diag.bloomFiltered = false; g_diag.bloomExact = false; g_diag.bloomScale = g_tmaaBlmScale; g_diag.bloomScaleSet = g_tmaaBlmSet;)
        g_fsrRanLastFrame = false;
        OnTmaaDrawnBody(self, colorCopyOut);
        XDBG(DebugTmaaProbes(self, drawSkipped);)   // Reference 16.229
        if (!drawSkipped) return;
        // Reference 16.230
        if (!g_fsrRanLastFrame) CopyInputOut(self, colorCopyOut XDBG(, false));
        // Reference 16.231
        if (!g_auxDone) FillSkippedBloom(self);   // Reference 16.232
        if (colorCopyOut) {   // Reference 16.233
            NVNcommandBuffer* cmd = game::CurrentCommandBuffer();
            const NVNtexture* copy = game::TextureOf(game::GetPixlObj(game::PixlMan(self), game::PIXL_COLOR_COPY));
            const NVNtexture* hdrOut = game::TextureOf(self->hdr[game::At<int>(game::TmaaParity) & 1]);
            if (cmd && copy && hdrOut && copy != hdrOut) {
                const int w = nvn.TextureGetWidth(copy) < nvn.TextureGetWidth(hdrOut) ? nvn.TextureGetWidth(copy) : nvn.TextureGetWidth(hdrOut);
                const int h = nvn.TextureGetHeight(copy) < nvn.TextureGetHeight(hdrOut) ? nvn.TextureGetHeight(copy) : nvn.TextureGetHeight(hdrOut);
                NVNcopyRegion region{0, 0, 0, w, h, 1};
                const int flags = nvn.TextureGetFormat(copy) == nvn.TextureGetFormat(hdrOut) ? NVN_COPY_FLAGS_NONE : NVN_COPY_FLAGS_ENGINE_2D_BIT;
                nvn.CommandBufferCopyTextureToTexture(cmd, copy, nullptr, &region, hdrOut, nullptr, &region, flags);
                nvn.CommandBufferBarrier(cmd, NVN_BARRIER_ORDER_PRIMITIVES_BIT | NVN_BARRIER_ORDER_FRAGMENTS_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT);
            }
        }
        XDBG(g_diag.state = g_fsrRanLastFrame ? "FSR ran (TMAA draw skipped)" : "TMAA draw skipped, FSR missing: input copied";)
    }

    void OnTmaaDrawnBody(game::TMAA* self, bool colorCopyOut) {
        XDBG(DebugTmaaBodyBegin(self, colorCopyOut);)   // Reference 16.234
        s->frames++;
        XDBG(if (cfg.gpuTrace && cfg.log && s->frames % 300 == 1) LogGlibPools("every 300 frames, gpu_trace");)
        PollButtons();
        const int parity = game::At<int>(game::TmaaParity) & 1;
        XDBG(const bool log = (int)s->frames <= cfg.logFrames || (cfg.logEvery > 0 && s->frames % cfg.logEvery == 0);)
        XDBG(DebugTmaaFrame();)   // Reference 16.235
        if (!nvnhook::ProcsReady()) { XDBG(g_diag.state = "NVN not ready";) return; }
        XDBG(if (log) LogFrame(self, parity);)
        if (!s->deviceReady) {   // Reference 16.236
            if (s->deviceFailed) { XDBG(g_diag.state = s->shadersMissing ? "FSR off: shaders missing (log.txt)" : "FSR off: device setup failed";) return; }
            if (!BuildDevice()) { s->deviceFailed = true; XLOG("FSR device setup failed, TMAA kept\n"); return; }
            s->deviceReady = true;
        }
        XDBG(GameStamp(game::CurrentCommandBuffer(), GT_DRAWN);)
        if (cfg.mode == MODE_TMAA || cfg.mode == MODE_TMAA_SHARP) { XDBG(g_diag.state = "TMAA (game)";) return; }
        if (game::IsXc3 && CheckerboardBoot()) { XDBG(g_diag.state = "checkerboard: TMAA (game)";) return; }
        if (cfg.mode == MODE_NO_AA) { CopyInputOut(self, colorCopyOut XDBG(, log)); XDBG(g_diag.state = "no AA: input copied";) return; }
        if (game::FsrInFinalPass && cfg.mode == MODE_FSR && xc3::VideoPlaying()) { XDBG(g_diag.state = "video: game's TMAA";) return; }
        if (game::FsrInFinalPass && cfg.mode == MODE_FSR) {   // Reference 16.310
            CopyInputOut(self, colorCopyOut XDBG(, log));
            XDBG(g_diag.state = "TMAA output = input (FSR in the final pass)";)
            return;
        }
        NVNcommandBuffer* cmd = game::CurrentCommandBuffer();
        // Reference 16.311
        void* post14 = nullptr; void* post1 = nullptr; void* big14 = nullptr;
        if (!game::FsrInFinalPass && cfg.mode == MODE_FSR && !xc3::VideoPlaying()) {
            const game::ViewSizes* v = game::Sizes(self->drMan);
            // Reference 16.312
            const bool docked = game::Field<int>(self->drMan, game::DrMan_Docked) != 0;
            const bool hd = docked && cfg.output1080p;   // Reference 16.313
            const int fw = hd ? 1920 : 1280, fh = hd ? 1080 : 720;
            (void)v;
            if (xc3::PreparePostTargets(self->drMan, fw, fh)) {
                post14 = game::GetPixlObj(game::PixlMan(self), game::PIXL_COLOR_COPY);
                post1 = game::GetPixlObj(game::PixlMan(self), 1);
                big14 = xc3::BigPostTarget(14);
            }
        }
        // Reference 16.237
        const NVNtexture* target = big14 ? game::TextureOf(big14)
                                 : colorCopyOut ? game::TextureOf(game::GetPixlObj(game::PixlMan(self), game::PIXL_COLOR_COPY))
                                                : game::TextureOf(self->hdr[parity]);
        XDBG(if (log) XLOG("  output to %s (%p)\n", colorCopyOut ? "color copy (15)" : "hdr[parity]", target);)
        const NVNtexture* color = game::TextureOf(game::GetPixlObj(game::PixlMan(self), game::PIXL_HDR));
        if (!cmd || !target || !color) return;
        // Reference 16.238
        const int texW = nvn.TextureGetWidth(target), texH = nvn.TextureGetHeight(target);
        int renderW = texW, renderH = texH, upW = texW, upH = texH;
        if (const game::ViewSizes* v = game::Sizes(self->drMan)) {
            // Reference 16.314
            if (v->renderW > 0 && v->renderH > 0 && v->renderW <= v->mainW && v->renderH <= v->mainH) { renderW = v->renderW; renderH = v->renderH; }
            if (big14) { renderW = v->mainW; renderH = v->mainH; upW = texW; upH = texH; }   // Reference 16.315
            else if (v->mainW >= renderW && v->mainH >= renderH && v->mainW <= texW && v->mainH <= texH) { upW = v->mainW; upH = v->mainH; }
            else { upW = renderW; upH = renderH; }
        }
        // Reference 16.239
        if (renderW > MAX_RENDER_W || renderH > MAX_RENDER_H) {
            if (cfg.mode == MODE_FSR) { XDBG(g_diag.state = "skipped: render size above the cap";) return; }   // Reference 16.240
        }
        if (upW > DISPLAY_W || upH > DISPLAY_H || texW > DISPLAY_W || texH > DISPLAY_H) {   // Reference 16.241
            XDBG(if (log) XLOG("  target %dx%d larger than the display, skipped\n", texW, texH);)
            XDBG(g_diag.state = "skipped: target larger than the display";)
            return;
        }

        if (!s->texturesReady) {
            if (s->texturesFailed) { XDBG(g_diag.state = "FSR off: texture setup failed";) return; }
            // Reference 16.242
            if (!BuildTextures(MAX_RENDER_W, MAX_RENDER_H, DISPLAY_W, DISPLAY_H, nvn.TextureGetFormat(target), (nvn.TextureGetFlags(target) & NVN_TEXTURE_FLAGS_IMAGE) != 0)) { s->texturesFailed = true; return; }
        }
        {   // Reference 16.243
            const int format = nvn.TextureGetFormat(target), flags = nvn.TextureGetFlags(target);
            if (format != s->lastTargetFormat || flags != s->lastTargetFlags || colorCopyOut != s->lastColorCopyOut || texW != s->lastTexW || texH != s->lastTexH) {
                XLOG("frame %u: target %s %p %dx%d format 0x%x flags 0x%x (render %dx%d), game textures registered %u, slots reused %u\n", s->frames,
                     colorCopyOut ? "color copy" : "hdr[parity]", target, texW, texH, format, flags, renderW, renderH, s->externalRegistered, s->externalReused);
                s->lastTargetFormat = format; s->lastTargetFlags = flags; s->lastColorCopyOut = colorCopyOut; s->lastTexW = texW; s->lastTexH = texH;
            }
            // Reference 16.244
            if (!(flags & NVN_TEXTURE_FLAGS_IMAGE) && (format != s->outputFormat || s->outputSmall)) { s->firstExecution = true; XDBG(g_diag.state = "skipped: target not an image";) return; }   // Reference 16.245
        }
        XDBG(if (log) XLOG("  sizes: main %dx%d final %dx%d target %dx%d\n", renderW, renderH, upW, upH, texW, texH);)

        XDBG(g_diag.state = cfg.mode == MODE_FSR ? "FSR ran" : "debug view ran";
             g_diag.targetW = texW; g_diag.targetH = texH; g_diag.targetFormat = nvn.TextureGetFormat(target); g_diag.colorCopyOut = colorCopyOut;)
        if (cfg.mode == MODE_FSR) {
            g_fsrRanLastFrame = false;
            RunFsr(self, cmd, target, renderW, renderH, upW, upH);
            if (big14 && g_fsrRanLastFrame) xc3::SwapPostTargets(game::PixlMan(self), post14, post1);
        }
        XDBG(else if (cfg.mode == MODE_MV_RAW || cfg.mode == MODE_MV_DECODED) RunMvDebug(self, cmd, target, renderW, renderH);)
    }

    // Reference 16.246
    const char* const kModeNames[MODE_COUNT] = {"no AA", "TMAA", "TMAA + sharpening", "FSR 3.1" XDBG(, "debug: velocity raw", "debug: motion")};

    Config& Settings() { return cfg; }

    namespace { int g_cbBoot = -1; }
    bool CheckerboardBoot() { return g_cbBoot >= 0 ? g_cbBoot > 0 : cfg.checkerboard != 0; }   // Reference 16.316
    void ApplyMode(int mode) {
        if (mode < 0 || mode >= MODE_COUNT) return;
        if (game::IsXc3 && CheckerboardBoot() && mode != MODE_TMAA && mode != MODE_TMAA_SHARP) return;   // Reference 16.317
        cfg.mode = mode;
        s->firstExecution = true;
        g_profile.valid = false;   // Reference 16.247
        XDBG(g_gameTiming.valid = false;)
        XLOG("mode %d (menu)\n", mode);
    }

    const ProfileSnapshot& LastProfile() { return g_profile; }
    const char* Problem() {
        if (s->deviceFailed) return s->shadersMissing ? "FSR off: shaders missing (shaders.pak)" : "FSR off: device setup failed";
        if (s->texturesFailed) return "FSR off: texture setup failed";
        if (g_configTooLarge) return "config.ini too large, not read: defaults";
        return nullptr;
    }

    void MaxRenderSize(int* w, int* h) { *w = MAX_RENDER_W; *h = MAX_RENDER_H; }
    int RenderWidth() { game::ViewSizes* v = game::Sizes(game::DrManInstance()); return v ? v->mainW : 0; }
    void LoadBootConfig() {
        if (xlog::MountSd()) LoadConfig();
        g_cbBoot = cfg.checkerboard;
        if (game::IsXc3 && cfg.checkerboard && cfg.mode != MODE_TMAA && cfg.mode != MODE_TMAA_SHARP) cfg.mode = MODE_TMAA_SHARP;   // Reference 16.318
        XDBG(xlog::Start(cfg.log != 0);)
        {   // Reference 16.319
            const int dh = std::clamp(FsrDocked(std::max(cfg.dynresDockedMax, cfg.dynresCutDockedMax)), 360, 1080), hh = std::clamp(std::max(cfg.dynresHandheldMax, cfg.dynresCutHandheldMax), 360, 720);
            MAX_RENDER_W = std::max((1920 * dh / 1080 + 7) & ~7, (1280 * hh / 720 + 7) & ~7);
            MAX_RENDER_H = std::max((dh + 7) & ~7, (hh + 7) & ~7);
            DISPLAY_W = 1920; DISPLAY_H = 1080;
        }
        XLOG("xc3fsr: Xenoblade Chronicles 3, FSR 3.1 upscaler | mode %d, checkerboard %d, render cap %dx%d, display %dx%d, frame_generation %d\n",
             cfg.mode, cfg.checkerboard, MAX_RENDER_W, MAX_RENDER_H, DISPLAY_W, DISPLAY_H, cfg.frameGeneration);
    }

    void BootMemory() {
        uintptr_t block = 0;   // Reference 16.281
        if (R_SUCCEEDED(nn::os::AllocateMemoryBlock(&block, ARENA_BYTES)) && block) {
            arena = reinterpret_cast<uint8_t*>(block);
            XLOG("FSR arena: %lu MB outside the C heap\n", (unsigned long)(ARENA_BYTES >> 20));
        } else {
            arena = static_cast<uint8_t*>(boot::GameHeap(ARENA_BYTES));
            if (arena) XLOG("FSR arena: %lu MB from the game's heap\n", (unsigned long)(ARENA_BYTES >> 20));
        }
        menu::SetGpuMemory(GpuMemory(menu::GpuBytes()));   // Reference 16.248
        XDBG(LogMemory("boot");)
    }

    bool TakeFgInputs(FgInputs* out) {
        if (!g_fgInputs.valid) return false;
        *out = g_fgInputs;
        g_fgInputs.valid = false;
        return true;
    }

    bool LoadShader(uint32_t key, uint8_t* dst, uint32_t bytes, uint32_t crc XDBG(, const char* name, const char* suffix)) { return LoadShaderFile(key, dst, bytes, crc XDBG(, name, suffix)); }

    int RenderHeight() { game::ViewSizes* v = game::Sizes(game::DrManInstance()); return v ? v->mainH : 0; }
    bool Docked() { void* m = game::DrManInstance(); return m && game::Field<int>(m, game::DrMan_Docked) != 0; }


    void ResetSettings() {
        Config d;   // Reference 16.249
        d.mode = MODE_FSR;
        d.fsrSharpening = 2; d.fsrSharpness = -0.25f;
        d.gameSharpness = 0.0f;
        d.shadingChange = 2; d.thinFeatureLocks = 1; d.historyBilinear = 1;
        XDBG(d.log = cfg.log; d.logFrames = cfg.logFrames; d.logEvery = cfg.logEvery; d.profile = cfg.profile; d.bloomProbe = cfg.bloomProbe;
             d.probe = cfg.probe; d.probeX = cfg.probeX; d.probeY = cfg.probeY; d.nvnDebug = cfg.nvnDebug;)   // Reference 16.250
        d.output1080p = cfg.output1080p; d.frameGeneration = cfg.frameGeneration;   // Reference 16.251
        XDBG(d.fgResolution = cfg.fgResolution;)
        d.statsOverlay = cfg.statsOverlay;   // Reference 16.252
        d.anisotropy = cfg.anisotropy;
        d.checkerboard = cfg.checkerboard;   // Reference 16.320
        if (game::IsXc3 && CheckerboardBoot()) d.mode = MODE_TMAA_SHARP;
        const bool modeChanged = d.mode != cfg.mode;
        cfg = d;
        if (modeChanged) ApplyMode(d.mode);
        XLOG("settings reset to defaults (menu)\n");
    }

    namespace {
        enum KeyType { KEY_INT, KEY_BOOL, KEY_FLOAT };
        struct Key { const char* name; KeyType type; void* value; };
        // Reference 16.253
        const Key kKeys[] = {
            {"mode", KEY_INT, &cfg.mode}, {"fsr_sharpening", KEY_INT, &cfg.fsrSharpening}, {"fsr_sharpness", KEY_FLOAT, &cfg.fsrSharpness},
            {"shading_change", KEY_INT, &cfg.shadingChange},
            {"thin_feature_locks", KEY_INT, &cfg.thinFeatureLocks}, {"history_bilinear", KEY_INT, &cfg.historyBilinear}, {"luma_instability", KEY_INT, &cfg.lumaInstability}, {"bloom_source", KEY_INT, &cfg.bloomSource},
            {"game_sharpness", KEY_FLOAT, &cfg.gameSharpness},
            {"checkerboard", KEY_INT, &cfg.checkerboard}, {"cb_dynres", KEY_INT, &cfg.cbDynres}, {"cb_dynres_docked_min", KEY_INT, &cfg.cbDockedMin}, {"cb_dynres_docked_max", KEY_INT, &cfg.cbDockedMax},
            {"cb_dynres_handheld_min", KEY_INT, &cfg.cbHandheldMin}, {"cb_dynres_handheld_max", KEY_INT, &cfg.cbHandheldMax}, {"dynres", KEY_INT, &cfg.dynres}, {"dynres_docked_min", KEY_INT, &cfg.dynresDockedMin},
            {"dynres_docked_max", KEY_INT, &cfg.dynresDockedMax}, {"dynres_handheld_min", KEY_INT, &cfg.dynresHandheldMin},
            {"dynres_handheld_max", KEY_INT, &cfg.dynresHandheldMax}, {"dynres_cutscenes", KEY_INT, &cfg.dynresCutscenes},
            {"dynres_cut_docked_min", KEY_INT, &cfg.dynresCutDockedMin}, {"dynres_cut_docked_max", KEY_INT, &cfg.dynresCutDockedMax},
            {"dynres_margin", KEY_INT, &cfg.dynresMargin}, {"dynres_cut_margin", KEY_INT, &cfg.dynresCutMargin},
            {"dynres_cut_handheld_min", KEY_INT, &cfg.dynresCutHandheldMin}, {"dynres_cut_handheld_max", KEY_INT, &cfg.dynresCutHandheldMax},
            {"output_1080p", KEY_INT, &cfg.output1080p}, {"stats_overlay", KEY_INT, &cfg.statsOverlay}, {"motion_blur", KEY_INT, &cfg.motionBlur}, {"anisotropic_filtering", KEY_INT, &cfg.anisotropy}, {"frame_generation", KEY_INT, &cfg.frameGeneration},
            {"fg_mode", KEY_INT, &cfg.fgMode}, {"fg_multiplier", KEY_INT, &cfg.fgMultiplier}, {"vsync_interval", KEY_INT, &cfg.vsyncInterval},
#ifdef XC3FSR_DEBUG
#include "debug/fsr_debug_keys.inc"
#endif
        };
        constexpr int KEY_COUNT = (int)std::size(kKeys);

        int FormatValue(char* out, size_t size, const Key& k) {
            if (k.type == KEY_INT) return nnlibc::Snprintf(out, size, "%d", *(const int*)k.value);
            if (k.type == KEY_BOOL) return nnlibc::Snprintf(out, size, "%d", *(const bool*)k.value ? 1 : 0);
            return nnlibc::Snprintf(out, size, "%.3f", *(const float*)k.value);
        }
    }

    // Reference 16.254
    bool SaveConfig() {
        constexpr const char* PATH = XC3FSR_SD_DIR "/config.ini";
        static char in[CONFIG_MAX_BYTES], out[CONFIG_MAX_BYTES * 2];
        long inSize = 0;
        nn::fs::FileHandle h;
        if (R_SUCCEEDED(nn::fs::OpenFile(&h, PATH, nn::fs::OpenMode_Read))) {
            nn::fs::GetFileSize(&inSize, h);
            if (inSize >= (long)sizeof(in)) { nn::fs::CloseFile(h); XLOG("save: config.ini too large to rewrite\n"); return false; }   // Reference 16.255
            if (inSize < 0) inSize = 0;
            if (inSize > 0 && R_FAILED(nn::fs::ReadFile(h, 0, in, inSize))) inSize = 0;
            nn::fs::CloseFile(h);
        }
        bool written[KEY_COUNT] = {};
        size_t used = 0;
        auto put = [&](const char* text, size_t n) { if (used + n < sizeof(out)) { memcpy(out + used, text, n); used += n; } };
        size_t pos = 0;
        while (pos < (size_t)inSize) {
            size_t end = pos;
            while (end < (size_t)inSize && in[end] != '\n') end++;
            const size_t lineEnd = end < (size_t)inSize ? end + 1 : end;
            size_t a = pos;
            while (a < end && (in[a] == ' ' || in[a] == '\t')) a++;
            int match = -1;
            if (a < end && in[a] != '#' && in[a] != ';') {
                for (int i = 0; i < KEY_COUNT && match < 0; i++) {
                    const size_t n = strlen(kKeys[i].name);
                    if (a + n <= end && !memcmp(in + a, kKeys[i].name, n)) {
                        size_t b = a + n;
                        while (b < end && (in[b] == ' ' || in[b] == '\t')) b++;
                        if (b < end && in[b] == '=') match = i;
                    }
                }
            }
            if (match >= 0 && !written[match]) {
                char line[96];
                int n = nnlibc::Snprintf(line, sizeof(line), "%s = ", kKeys[match].name);
                n += FormatValue(line + n, sizeof(line) - n, kKeys[match]);
                line[n++] = '\n';
                put(line, n);
                written[match] = true;
            } else {
                put(in + pos, lineEnd - pos);
                if (lineEnd == end) put("\n", 1);
            }
            pos = lineEnd;
        }
        for (int i = 0; i < KEY_COUNT; i++) {
            if (written[i]) continue;
            char line[96];
            int n = nnlibc::Snprintf(line, sizeof(line), "%s = ", kKeys[i].name);
            n += FormatValue(line + n, sizeof(line) - n, kKeys[i]);
            line[n++] = '\n';
            put(line, n);
        }
        nn::fs::DeleteFile(PATH);
        if (R_FAILED(nn::fs::CreateFile(PATH, (s64)used))) { XLOG("config: save failed (create)\n"); return false; }
        if (R_FAILED(nn::fs::OpenFile(&h, PATH, nn::fs::OpenMode_Write))) { XLOG("config: save failed (open)\n"); return false; }
        const bool ok = R_SUCCEEDED(nn::fs::WriteFile(h, 0, out, used, nn::fs::WriteOption::CreateOption(nn::fs::WriteOptionFlag_Flush)));
        nn::fs::CloseFile(h);
        XLOG("config: saved from the menu (%s)\n", ok ? "ok" : "write failed");
        return ok;
    }
}
