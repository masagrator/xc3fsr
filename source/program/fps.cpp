#include "fps.hpp"
#include "xc3.hpp"
#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstring>
#include <atomic>
#include "lib.hpp"
#include "log.hpp"
#include "game.hpp"
#include "fsr.hpp"
#include "fg.hpp"
#include "nvnhook.hpp"
#include "nnlibc.hpp"
#include "debug.hpp"

namespace fps {
    using nvnhook::nvn;

    namespace {
        // Reference 13.1
        constexpr float STEP_30 = 1.0f / 30.0f;
        constexpr float TICKS_PER_SECOND = 19200000.0f;   // Reference 13.2
        // Reference 13.3
        constexpr float DR_MARGIN = 0.85f;

        bool hooked = false;            // Reference 13.4
        volatile bool cutscene = false, locked = true, fgWanted = false, unlocked = false, eventActive = false;
        int setInterval = 0, shownInterval = 0;   // Reference 13.64
        int ForcedInterval() { return unlocked && setInterval > 0 && shownInterval > 0 && shownInterval != setInterval ? shownInterval : 0; }
        uint64_t lastTick = 0;
        float gameSpeed = STEP_30;      // Reference 13.5

        template<typename T> T* MainVar(uintptr_t offset) { return reinterpret_cast<T*>(game::Main() + offset); }
#ifdef XC3FSR_DEBUG
#include "debug/fps_debug.inc"
#endif

        constexpr float MAX_FPS = 120.0f;   // Reference 13.44
        constexpr float MIN_HZ = 40.0f;
        constexpr int CUTSCENE_LOCK_TYPE = 3;
        // Reference 13.6
        float MaxFps() {
            const float hz = std::clamp(fg::RefreshHz(), MIN_HZ, MAX_FPS);
            const int forced = locked ? 0 : ForcedInterval();
            return hz / (float)(forced ? forced : std::clamp(fsr::Settings().vsyncInterval, 1, 4));
        }

        float LimiterSeconds();

        // Reference 13.7
        HOOK_DEFINE_INLINE(RenderSyncLimit) {
            static void Callback(exl::hook::InlineFloatCtx* ctx) {
                float& limit = ctx->S[game::RenderSyncLimit_Reg];
                if (unlocked && !game::IsXc3) limit = LimiterSeconds();   // Reference 13.46
                const float left = limit - ctx->S[8];
                if (left < 0.0f) return;   // Reference 13.8
                if (left > 0.0015f) svcSleepThread((int64_t)((left < 0.05f ? left - 0.001f : 0.049f) * 1e9f));
                else svcSleepThread(10'000);
            }
        };

        // Reference 13.9
        HOOK_DEFINE_INLINE(WorkCpuSyncPolled) {
            static void Callback(exl::hook::InlineCtx* ctx) {
                if ((uint32_t)ctx->X[28] == 0) svcSleepThread(50'000);
            }
        };

        bool EventPlaying() {
            if (!game::Ported(game::EventManagerInstance)) return false;
            const uint8_t* manager = *MainVar<uint8_t*>(game::EventManagerInstance);
            return manager && (*reinterpret_cast<const uint32_t*>(manager + game::EventManager_Flags) & 1u) != 0;
        }

        // Reference 13.53
        HOOK_DEFINE_INLINE(RenderSpeed) {
            static void Callback(exl::hook::InlineFloatCtx* ctx) {
                if (unlocked) ctx->S[0] *= gameSpeed * 30.0f;
            }
        };
        HOOK_DEFINE_INLINE(EfxStep) {   // Reference 13.91
            static void Callback(exl::hook::InlineFloatCtx* ctx) {
                if (unlocked) ctx->S[0] *= gameSpeed * 30.0f;
            }
        };
        HOOK_DEFINE_INLINE(EventEndMargin) {   // Reference 13.92
            static void Callback(exl::hook::InlineFloatCtx* ctx) {
                const float step = *reinterpret_cast<const float*>(ctx->X[19] + 0x58);
                if (step > 0.002f && step < ctx->S[1]) ctx->S[1] = step;
            }
        };
        HOOK_DEFINE_INLINE(EventVariableStep) {   // Reference 13.93
            static void Callback(exl::hook::InlineFloatCtx* ctx) {
                if (unlocked && !locked) ctx->W[8] &= ~4u;
            }
        };
        HOOK_DEFINE_INLINE(EventMotionSpeed) {   // Reference 13.94
            static void Callback(exl::hook::InlineFloatCtx* ctx) {
                const float step = ctx->S[8];
                if (step > 0.002f && step < ctx->S[9]) ctx->S[9] = step;
            }
        };
        HOOK_DEFINE_INLINE(RenderSpeedBits) {   // Reference 13.57
            static void Callback(exl::hook::InlineFloatCtx* ctx) {
                if (!unlocked) return;
                const float k = gameSpeed * 30.0f;
                ctx->S[0] *= k;
                ctx->W[8] = std::bit_cast<uint32_t>(std::bit_cast<float>((uint32_t)ctx->W[8]) * k);
            }
        };

        // Reference 13.58
        bool native = false;
        volatile bool csEvent = false, scriptEvent = false;
        volatile float rtmFrame = 0;   // Reference 13.66
        HOOK_DEFINE_TRAMPOLINE(CsEnter) { static void Callback(void* seq) { rtmFrame = 0; Orig(seq); csEvent = true; } };
        HOOK_DEFINE_TRAMPOLINE(CsLeave) { static void Callback(void* seq) { Orig(seq); csEvent = false; rtmFrame = 0; } };
        // Reference 13.69
        volatile bool inTitle = false, inTheater = false;
        HOOK_DEFINE_TRAMPOLINE(TitleEnter) { static void Callback(void* seq) { inTitle = true; inTheater = false; Orig(seq); } };
        HOOK_DEFINE_TRAMPOLINE(TitleLeave) { static void Callback(void* seq) { Orig(seq); inTitle = false; inTheater = false; } };
        HOOK_DEFINE_TRAMPOLINE(TitleState) { static bool Callback(void* seq, const void* info) { inTheater = false; return Orig(seq, info); } };
        HOOK_DEFINE_TRAMPOLINE(TitleState2) { static bool Callback(void* seq, const void* info) { inTheater = false; return Orig(seq, info); } };
        HOOK_DEFINE_TRAMPOLINE(TitleTheater) { static bool Callback(void* seq, const void* info) { inTheater = true; return Orig(seq, info); } };
        HOOK_DEFINE_TRAMPOLINE(RtmPlayFrameSec) {
            static void Callback(uint8_t* seq, float sec, bool flag) {
                Orig(seq, sec, flag);
                rtmFrame = *reinterpret_cast<const float*>(seq + game::RtmSeq_PlaySec) * 30.0f;
            }
        };
        // Reference 13.72
        void* movieManager = nullptr;
        bool movieOpen = false;
        HOOK_DEFINE_TRAMPOLINE(MovieOpen) {
            static bool Callback(void* mgr, void* alloc, const char* name) {
                const bool ok = Orig(mgr, alloc, name);
                movieManager = mgr; movieOpen = ok;
                XDBG(XLOG("movie open %s: %s\n", name ? name : "?", ok ? "ok" : "failed");)
                return ok;
            }
        };
        HOOK_DEFINE_TRAMPOLINE(MovieClose) { static void Callback(void* mgr) { Orig(mgr); movieOpen = false; XDBG(XLOG("movie closed\n");) } };
        bool MoviePlaying() {
            if (game::IsXc3) return xc3::VideoPlaying();
            if (!movieOpen || !movieManager || !*reinterpret_cast<void* const*>(static_cast<uint8_t*>(movieManager) + 24)) return false;
            using IsPlaying = bool (*)(void*);
            return reinterpret_cast<IsPlaying>(game::Main() + game::Movie_IsPlaying)(movieManager);
        }
        // Reference 13.75
        HOOK_DEFINE_TRAMPOLINE(UiInputUpdate) {
            static void Callback(void* mgr, const float* info, const void* input, uint32_t pad) {
                if (!native || !unlocked) { Orig(mgr, info, input, pad); return; }
                float scaled[5];
                memcpy(scaled, info, sizeof(scaled));
                scaled[1] = info[1] * gameSpeed * 30.0f;
                Orig(mgr, scaled, input, pad);
            }
        };
        // Reference 13.78
        struct StuckFrames { const uint8_t* cc; float acc; };
        StuckFrames stuckFrames[64] = {};
        HOOK_DEFINE_INLINE(CcStuckCount) {
            static void Callback(exl::hook::InlineCtx* ctx) {
                if (!native || !unlocked) return;
                const uint8_t* cc = reinterpret_cast<const uint8_t*>(ctx->X[19]);
                const float dt = *reinterpret_cast<const float*>(cc + game::Cc_Dt);
                if (!(dt > 0.0f) || dt >= STEP_30) return;
                StuckFrames* slot = nullptr;
                for (StuckFrames& f : stuckFrames) if (f.cc == cc) { slot = &f; break; }
                if (!slot) { slot = &stuckFrames[0]; for (StuckFrames& f : stuckFrames) if (!f.cc) { slot = &f; break; } *slot = StuckFrames{cc, 0.0f}; }
                const int count = (int)ctx->W[8];
                if (count == 0) slot->acc = 0.0f;   // Reference 13.79
                slot->acc += dt / STEP_30;
                const int steps = (int)slot->acc;
                slot->acc -= (float)steps;
                ctx->W[8] = (uint32_t)(count + steps - 1);
                XDBG(StuckDebug(count, steps);)
            }
        };
        // Reference 13.80
        HOOK_DEFINE_INLINE(SunTimeEase) {
            static void Callback(exl::hook::InlineFloatCtx* ctx) {
                XDBG(SunEaseLog(ctx->S[0], ctx->S[1], gameSpeed);)
                if (!native || !unlocked || gameSpeed >= STEP_30) return;
                const float x = -0.1053605f * (gameSpeed / STEP_30);
                const float e = 1.0f + x * (1.0f + x * (0.5f + x * (1.0f / 6.0f + x * (1.0f / 24.0f + x * (1.0f / 120.0f)))));
                ctx->S[2] = 1.0f - e;
            }
        };
        // Reference 13.85
        volatile uint32_t presentsSinceCut = 1000;
        HOOK_DEFINE_INLINE(EnvZoneBlendStart) {
            static void Callback(exl::hook::InlineFloatCtx* ctx) {
                const bool cut = presentsSinceCut <= 15;
                XDBG(if (fsr::Settings().log) XLOG("environment zone change: %u presents after a cut%s\n", (unsigned)presentsSinceCut, cut ? ", applied at once" : "");)
                if (cut) ctx->D[0] = std::bit_cast<double>(0x3F80000000000000ull);   // Reference 13.86
            }
        };
        // Reference 13.89
        HOOK_DEFINE_INLINE(EnvWeatherBlendStart) {
            static void Callback(exl::hook::InlineCtx* ctx) {
                const bool cut = presentsSinceCut <= 15;
                XDBG(if (fsr::Settings().log) XLOG("environment weather blend: %.1f frames, %u presents after a cut%s\n", (double)std::bit_cast<float>((uint32_t)ctx->W[8]), (unsigned)presentsSinceCut, cut ? ", applied at once" : "");)
                if (cut) ctx->W[8] = 0;
            }
        };
        // Reference 13.82
        HOOK_DEFINE_INLINE(EnvLightBlendRate) {
            static void Callback(exl::hook::InlineFloatCtx* ctx) {
                XDBG(EnvBlendLog(ctx->S[0], gameSpeed);)
                if (!native || !unlocked) return;
                const float speed = *reinterpret_cast<const float*>(ctx->X[20] + game::DrMan_FrameSpeed);
                if (!(speed > 0.0f) || speed >= 1.0f || !(ctx->S[0] > 0.0f) || ctx->S[0] >= 1.0f) return;
                ctx->S[0] = std::min(1.0f, ctx->S[0] * speed);
            }
        };
        HOOK_DEFINE_TRAMPOLINE(ScriptEnter) { static void Callback(void* seq) { Orig(seq); scriptEvent = true; } };
        HOOK_DEFINE_TRAMPOLINE(ScriptLeave) { static void Callback(void* seq) { Orig(seq); scriptEvent = false; } };

        // Reference 13.10
        HOOK_DEFINE_INLINE(FrameStep) {
            static void Callback(exl::hook::InlineCtx*) {
                uint64_t now;
                asm volatile("mrs %0, cntpct_el0" : "=r"(now));
                const uint64_t last = lastTick;
                lastTick = now;
                if (!unlocked || !last) { gameSpeed = STEP_30; *MainVar<float>(game::FrameSec) = STEP_30; return; }   // Reference 13.11
                float step = (float)(now - last) / TICKS_PER_SECOND;
                // Reference 13.12
                const float lo = cutscene || locked ? STEP_30 : 1.0f / MAX_FPS;
                const float hi = cutscene ? STEP_30 : (locked || fgWanted) ? 2.0f * STEP_30 : std::max(2.0f / 60.0f, 2.0f / MaxFps());
                step = std::clamp(step, lo, hi);
                gameSpeed = step;
                *MainVar<float>(game::FrameSec) = step;   // Reference 13.47
                XDBG(DebugCutTicks(now, last, step);)   // Reference 13.13
                if (uint8_t* a = *MainVar<uint8_t*>(game::SpeedObjA)) {
                    float* f = reinterpret_cast<float*>(a + game::SpeedObjA_Step);
                    f[0] = step; f[1] = step;
                    if (uint8_t* b = *MainVar<uint8_t*>(game::SpeedObjB)) *reinterpret_cast<float*>(b + game::SpeedObjB_Step) = step;
                }
            }
        };

        // Reference 13.14
        HOOK_DEFINE_INLINE(EffectSpeed) {
            static void Callback(exl::hook::InlineCtx* ctx) {
                if (!unlocked) return;
                const float speed = *reinterpret_cast<const float*>(ctx->X[20] + 4) * 30.0f;
                ctx->W[8] = std::bit_cast<uint32_t>(speed);
            }
        };

        // Reference 13.15
        HOOK_DEFINE_INLINE(MenuWait) {
            static void Callback(exl::hook::InlineCtx* ctx) {
                if (!unlocked) return;
                ctx->W[8] = (uint32_t)((float)ctx->W[8] / (gameSpeed * 30.0f) + 0.5f);
            }
        };

        // Reference 13.16
        HOOK_DEFINE_INLINE(WindStep) {
            static void Callback(exl::hook::InlineFloatCtx* ctx) {
                if (unlocked) ctx->S[6] = gameSpeed;
            }
        };


        // Reference 13.17
        HOOK_DEFINE_INLINE(CameraStick) {
            static void Callback(exl::hook::InlineFloatCtx* ctx) {
                if (!unlocked) return;
                const float k = gameSpeed * 30.0f;
                ctx->S[8] *= k;
                ctx->S[9] *= k;
            }
        };

        // Reference 13.18
        HOOK_DEFINE_INLINE(DrBudget) {
            static void Callback(exl::hook::InlineFloatCtx* ctx) {
                if (!*MainVar<void*>(game::DrObject)) return;   // Reference 13.19
                if (fg::Active()) {
                    // Reference 13.20
                    const float realFrame = fg::RealFrameSeconds();
                    float budget = DR_MARGIN * realFrame - fg::LastGpuUs() * 1e-6f;
                    if (budget < 0.25f * realFrame) budget = 0.25f * realFrame;
                    ctx->S[0] = budget;   // Reference 13.21
                } else if (unlocked && !locked) {
                    ctx->S[0] = 1.0f / (float)TargetFps();   // Reference 13.22
                } else if (unlocked) {
                    ctx->S[0] = LimiterSeconds();   // Reference 13.48
                }
                if (game::IsXc3) {   // Reference 13.95
                    const uint32_t iv = *MainVar<uint32_t>(game::PresentInterval);
                    if (iv > 1 && (fg::Active() || unlocked)) ctx->S[0] /= (float)iv;
                }
                XDBG(DebugDrLog(ctx->S[0]);)   // Reference 13.23
            }
        };

        // Reference 13.52
        HOOK_DEFINE_INLINE(FrameworkBeginFrame) {
            static void Callback(exl::hook::InlineCtx* ctx) {
                if (!unlocked) return;
                float* info = reinterpret_cast<float*>(ctx->X[0] + game::Framework_UpdateInfo);
                if (info[1] == 0.0f) return;
                info[0] = gameSpeed;
                info[1] = gameSpeed * info[2];
            }
        };

        // Reference 13.54
        struct EventInfo { uint32_t magic, id, category, count; };
        volatile EventInfo eventInfo = {0x56455843u, 0, 0, 0};

        // Reference 13.49
        HOOK_DEFINE_TRAMPOLINE(FrameSyncSec) {
            static float Callback() { return unlocked ? gameSpeed : Orig(); }
        };

        // Reference 13.24
        std::atomic<uint32_t> drawEnds{0};
        uint32_t kickSeq = 0, orderWaits = 0, orderTimeouts = 0;
        HOOK_DEFINE_INLINE(DrManEnd) {
            static void Callback(exl::hook::InlineCtx*) { drawEnds.fetch_add(1, std::memory_order_release); }
        };
        HOOK_DEFINE_INLINE(BeforeUpdate) {
            static void Callback(exl::hook::InlineCtx* ctx) {
                if (fsr::Settings().cutsceneSerialRender != 2 || !cutscene) return;
                if (!*reinterpret_cast<volatile uint8_t*>(ctx->X[23])) return;   // Reference 13.25
                uint64_t t0; asm volatile("mrs %0, cntpct_el0" : "=r"(t0));
                bool waited = false;
                while (drawEnds.load(std::memory_order_acquire) == kickSeq) {
                    uint64_t t; asm volatile("mrs %0, cntpct_el0" : "=r"(t));
                    if (t - t0 > 960000) { orderTimeouts++; break; }   // Reference 13.26
                    waited = true;
                    svcSleepThread(100'000);
                }
                if (waited) orderWaits++;
            }
        };
        // Reference 13.27
        volatile bool loadingIcon = false;
        HOOK_DEFINE_TRAMPOLINE(DispLoading) {
            static void Callback(bool on, uint16_t id) {
                XDBG(if (on != loadingIcon && fsr::Settings().log) XLOG("loading icon %s\n", on ? "on" : "off");)
                loadingIcon = on;
                Orig(on, id);
            }
        };
        bool serialActive = false;
        uint8_t savedThreadRender = 1;
        HOOK_DEFINE_INLINE(ThreadRenderRead) {
            static void Callback(exl::hook::InlineCtx* ctx) {
                kickSeq = drawEnds.load(std::memory_order_acquire);   // Reference 13.28
                {
                    static bool wasCut = false;
                    XDBG(if (wasCut && !cutscene && fsr::Settings().log && fsr::Settings().cutsceneSerialRender == 2)
                        XLOG("cutscene render order: update waited for the render thread %u times, %u timeouts\n", orderWaits, orderTimeouts);)
                    if (!wasCut && cutscene) orderWaits = orderTimeouts = 0;
                    wasCut = cutscene;
                }
                const bool want = fsr::Settings().cutsceneSerialRender == 1 && cutscene;
                if (want == serialActive) return;
                using SetThreadRender = void (*)(bool);
                const auto set = reinterpret_cast<SetThreadRender>(game::Main() + game::WorkRoot_SetThreadRender);
                volatile uint8_t* flag = reinterpret_cast<volatile uint8_t*>(ctx->X[23]);
                if (want) { savedThreadRender = *flag; set(false); }
                else set(savedThreadRender != 0);
                serialActive = want;
                XDBG(if (fsr::Settings().log) XLOG("cutscene render: %s (game's threaded render %d)\n", want ? "serial" : "threaded", (int)savedThreadRender);)
            }
        };

        void Code(uintptr_t offset, uint32_t inst) { exl::patch::CodePatcher p(offset); p.Write<uint32_t>(inst); }
    }

    void Boot() {
        const fsr::Config& cfg = fsr::Settings();
        if (game::Ported(game::RenderSyncLimit)) RenderSyncLimit::InstallAtOffset(game::RenderSyncLimit);   // Reference 13.31
        if (game::Ported(game::CsEvent_OnEnter)) {   // Reference 13.59
            CsEnter::InstallAtOffset(game::CsEvent_OnEnter); CsLeave::InstallAtOffset(game::CsEvent_OnLeave);
            RtmPlayFrameSec::InstallAtOffset(game::RtmSeq_PlayFrameSec);
            TitleEnter::InstallAtOffset(game::SeqTitle_OnEnter); TitleLeave::InstallAtOffset(game::SeqTitle_OnLeave);
            TitleState::InstallAtOffset(game::SeqTitle_PlayEvent); TitleState2::InstallAtOffset(game::SeqTitle_OpenTitle);
            TitleTheater::InstallAtOffset(game::SeqTitle_SetupEventTheater2);
            ScriptEnter::InstallAtOffset(game::ScriptEvent_OnEnter); ScriptLeave::InstallAtOffset(game::ScriptEvent_OnLeave);
            MovieOpen::InstallAtOffset(game::Movie_Open); MovieClose::InstallAtOffset(game::Movie_Close);   // Reference 13.73
            UiInputUpdate::InstallAtOffset(game::UiInput_UpdateEvents);   // Reference 13.76
        }
        if (!game::Ported(game::FrameStep)) {   // Reference 13.56
            if (!game::NativeVariableStep || !game::Ported(game::PresentInterval)) {
                XLOG("frame rate: the game's own (frame rate unlock not ported to this game yet)\n");
                return;
            }
            native = true;   // Reference 13.60
            hooked = true;
            if (game::Ported(game::DrBudgetUse)) DrBudget::InstallAtOffset(game::DrBudgetUse);
            if (game::Ported(game::DrMan_SpeedStoreA)) RenderSpeedBits::InstallAtOffset(game::DrMan_SpeedStoreA);
            if (game::Ported(game::DrMan_SpeedStoreB)) RenderSpeed::InstallAtOffset(game::DrMan_SpeedStoreB);
            XDBG(if (game::Ported(game::DrMeasured)) DrMeasure::InstallAtOffset(game::DrMeasured);)
            if (game::IsXc3) EfxStep::InstallAtOffset(game::Efx_FrameStep);   // Reference 13.96
            if (game::IsXc3) EventEndMargin::InstallAtOffset(game::Event_EndMargin);   // Reference 13.97
            if (game::IsXc3) { EventVariableStep::InstallAtOffset(game::Doc_FixedStepTest); EventMotionSpeed::InstallAtOffset(game::Event_MotionSpeedDiv); }   // Reference 13.98
            CcStuckCount::InstallAtOffset(game::Cc_StuckCountAdd);   // Reference 13.77
            SunTimeEase::InstallAtOffset(game::DrMan_SunTimeEaseMul);   // Reference 13.81
            EnvLightBlendRate::InstallAtOffset(game::DrEnvTime_BlendRateStore);   // Reference 13.83
            if (game::Ported(game::CsEvent_OnEnter)) EnvZoneBlendStart::InstallAtOffset(game::EnvColi_ZoneBlendStore);   // Reference 13.88
            if (game::Ported(game::CsEvent_OnEnter)) for (uintptr_t at : game::EnvColi_WeatherBlendStores) EnvWeatherBlendStart::InstallAtOffset(at);   // Reference 13.90
            XDBG(if (!game::IsXc3) { SunDirCalc::InstallAtOffset(0x63EE90); ShadowCacheBuff::InstallAtOffset(0x6B3100); ShadowCacheMdl::InstallAtOffset(0x634870); LightDirUpdate::InstallAtOffset(0x64A8F0); })   // Reference 13.84
            XLOG("frame rate: unlocked (the game's own frame time step), fg_mode %d\n", cfg.fgMode);
            return;
        }
        FrameStep::InstallAtOffset(game::FrameStep);
        EffectSpeed::InstallAtOffset(game::EffectSpeedStore);
        MenuWait::InstallAtOffset(game::MenuWaitStoreA);
        MenuWait::InstallAtOffset(game::MenuWaitStoreB);
        WindStep::InstallAtOffset(game::WindStepMul);
        CameraStick::InstallAtOffset(game::CameraStickRotate);
        Code(game::QteFactor, 0x1E2E1008);   // Reference 13.29
        hooked = true;
        WorkCpuSyncPolled::InstallAtOffset(game::WorkCpuSyncPolled);   // Reference 13.30
        DrBudget::InstallAtOffset(game::DrBudgetUse);
        FrameSyncSec::InstallAtOffset(game::DevGraph_GetFrameSyncSec);
        FrameworkBeginFrame::InstallAtOffset(game::Framework_BeginFrameTail);
        RenderSpeed::InstallAtOffset(game::DrMan_SpeedStoreA);
        RenderSpeed::InstallAtOffset(game::DrMan_SpeedStoreB);
        ThreadRenderRead::InstallAtOffset(game::RunSingle_ThreadRenderRead);   // Reference 13.32
        BeforeUpdate::InstallAtOffset(game::RunSingle_BeginUpdateCall);
        if (cfg.frameGeneration) DispLoading::InstallAtOffset(game::MenuFade_DispLoading);
        DrManEnd::InstallAtOffset(game::DrMan_End);
        XDBG(DrMeasure::InstallAtOffset(game::DrMeasured);)   // Reference 13.33
        XLOG("frame rate: unlocked, fg_mode %d\n", cfg.fgMode);
    }

    bool Cutscene() { return cutscene; }
    bool FrameGenerationWanted() { return fgWanted; }
    XDBG(float LastDrLoad() { return lastLoad; })
    bool Locked() { return locked; }
    void AfterPresent(NVNwindow* window) {   // Reference 13.65
        if (!unlocked || !window || !setInterval || !nvnhook::ProcsReady()) return;
        const int shown = nvn.WindowGetPresentInterval(window);
        XDBG(if (shown != shownInterval && fsr::Settings().log) XLOG("present interval after present: %d (set %d)\n", shown, setInterval);)
        shownInterval = shown;
    }
    int Forced() { return locked ? 0 : ForcedInterval(); }
    float MinRealFrameSeconds() {
        if (!locked) return 1.0f / MaxFps();
        if (cutscene && fgWanted && fsr::Settings().fgCutsceneFps == 15) return 1.0f / 15.0f;   // Reference 13.34
        return cutscene && fgWanted && fg::CutsceneSlow() ? 1.0f / 20.0f : STEP_30;   // Reference 13.35
    }
    bool ManagesInterval() { return unlocked; }
    float FrameSeconds() { return gameSpeed; }
    float FrameRateCap() { return MaxFps(); }
    int EventCategory() { return (int)eventInfo.category; }
    bool EventActive() { return eventActive; }
    float CutsceneFrame() { return game::IsXc3 ? xc3::CutsceneFrame() : csEvent ? rtmFrame : -1.0f; }   // Reference 13.68
    float TargetFps() { return MaxFps(); }   // Reference 13.63
    namespace { float LimiterSeconds() { return fgWanted && fg::Active() ? fg::RealFrameSeconds() : MinRealFrameSeconds(); } }

    void OnPresent(NVNwindow* window) {
        const fsr::Config& cfg = fsr::Settings();
        if (!fg::Enabled()) fg::StartRefreshMonitor();
        XDBG(const bool was = cutscene;)
        // Reference 13.36
        if (game::Ported(game::CsEvent_OnEnter)) {   // Reference 13.61
            eventActive = (csEvent && rtmFrame > 1.0f && (!inTitle || inTheater)) || scriptEvent;   // Reference 13.67
            const uint32_t category = csEvent ? (uint32_t)game::CsEvent_Category : scriptEvent ? (uint32_t)game::ScriptEvent_Category : 0u;
            if (category != eventInfo.category) { eventInfo.category = category; eventInfo.count = eventInfo.count + 1; }
        } else if (game::IsXc3) {   // Reference 13.99
            eventActive = xc3::CutsceneActive();
            const uint32_t category = eventActive ? (uint32_t)xc3::CutsceneCategory() : 0u;
            if (category != eventInfo.category) { eventInfo.category = category; eventInfo.count = eventInfo.count + 1; }
        } else {
            const uint8_t* fm = game::Ported(game::EventFrameMan_Got) ? *MainVar<uint8_t*>(game::EventFrameMan_Got) : nullptr;
            eventActive = EventPlaying() && fm && *reinterpret_cast<const float*>(fm + game::EventFrameMan_Frame) > 1.0f;
            if (eventActive) {
                const uint32_t id = game::CurrentEventId();
                if (id != eventInfo.id) { eventInfo.id = id; eventInfo.category = (uint32_t)game::EventCategory(id); eventInfo.count = eventInfo.count + 1; }
            }
        }
        {
            const bool wasCut = cutscene;
            cutscene = eventActive && (int)eventInfo.category >= CUTSCENE_LOCK_TYPE;   // Reference 13.55
            presentsSinceCut = wasCut != cutscene ? 0u : std::min<uint32_t>(presentsSinceCut + 1, 1000);   // Reference 13.87
        }
        XDBG(if (was != cutscene && cfg.log) XLOG("cutscene %s\n", cutscene ? "starts" : "ends");)
        XDBG(const bool wasWanted = fgWanted;)
        const bool movie = MoviePlaying();   // Reference 13.74
        XDBG(static bool wasMovie = false; if (movie != wasMovie && cfg.log) XLOG("movie %s\n", movie ? "playing: no frame generation" : "stopped"); wasMovie = movie;)
        // Reference 13.37
        fgWanted = fg::Enabled() && !cfg.fgOffNow && cfg.mode == fsr::MODE_FSR && !loadingIcon && !movie &&
                   (cfg.fgMode == 0 || (cfg.fgMode == 1 && cutscene));   // Reference 13.38
        XDBG(if (wasWanted != fgWanted && cfg.log) XLOG("fg: wanted %s (fg_mode %d)\n", fgWanted ? "on" : "off", cfg.fgMode);)
        unlocked = hooked;
        locked = !unlocked || cutscene || (game::IsXc3 && movie);   // Reference 13.39
        if (!unlocked) return;   // Reference 13.40
        XDBG(if (!game::IsXc3) { DebugPartyTick(); SunTimeTick(); ShadowParmTick(); })   // Reference 13.100
        if (native) {   // Reference 13.62
            uint64_t now;
            asm volatile("mrs %0, cntpct_el0" : "=r"(now));
            const uint64_t last = lastTick;
            lastTick = now;
            const float step = last ? std::clamp((float)(now - last) / TICKS_PER_SECOND, locked ? STEP_30 : 1.0f / MAX_FPS, 2.0f * STEP_30) : STEP_30;
            gameSpeed = step;
            if (uint8_t* layer = *MainVar<uint8_t*>(game::SpeedObjB)) *reinterpret_cast<float*>(layer + game::SpeedObjB_Step) = step;
        }
        // Reference 13.41
        const float hz = fg::RefreshHz();
        uint32_t interval = 1;
        if (!fgWanted) {   // Reference 13.42
            const int n = locked ? (int)(hz / 30.0f + 0.1f) : std::clamp(cfg.vsyncInterval, 1, 4);   // Reference 13.51
            interval = n < 1 ? 1 : (uint32_t)n;
        }
        XDBG(static uint32_t lastInterval = 0; static uint32_t lastGameInterval = 0;
             if (interval != lastInterval && cfg.log) XLOG("present interval %u\n", interval);
             lastInterval = interval;)
        // Reference 13.43
        const uint32_t gameInterval = game::IsXc3 && (locked || movie) ? 2u : 1u;
        XDBG(if (gameInterval != lastGameInterval && cfg.log) XLOG("game interval %u (window %u)\n", gameInterval, interval);
             lastGameInterval = gameInterval;)
        *MainVar<uint32_t>(game::PresentInterval) = gameInterval;
        *MainVar<uint32_t>(game::PresentIntervalApplied) = gameInterval;
        if (window && nvnhook::ProcsReady() && !fg::SetPresentInterval(window, (int)interval)) { nvn.WindowSetPresentInterval(window, (int)interval); setInterval = (int)interval; }
    }
}
