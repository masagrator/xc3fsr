// Reference 47.1
#include "frameprobe.hpp"
#include <cstdint>
#include "lib.hpp"
#include "log.hpp"
#include "game.hpp"

namespace frameprobe {
    namespace {
        constexpr double TICKS_PER_MS = 19200.0;   // Reference 47.2
        constexpr uint32_t REPORT_FRAMES = 300;    // Reference 47.3

        inline uint64_t Now() { uint64_t t; asm volatile("mrs %0, cntpct_el0" : "=r"(t)); return t; }

        // Reference 47.4
        volatile uint64_t mainFrame, update, endRender, renderWork, scnDraw, drApply, drRender, finalLoop, layerApply;
        volatile uint32_t mainFrames, renderFrames, drApplyCalls, drRenderCalls, finalLoops;
        volatile uint64_t lastBeginFrame, beginUpdateAt, finalLoopAt;

        // Reference 47.5
        #define XC2_ARGS uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7
        #define XC2_PASS a0, a1, a2, a3, a4, a5, a6, a7

        HOOK_DEFINE_TRAMPOLINE(BeginFrame) {   // Reference 47.6
            static uint64_t Callback(XC2_ARGS) {
                const uint64_t t = Now();
                if (lastBeginFrame) { mainFrame = mainFrame + (t - lastBeginFrame); mainFrames = mainFrames + 1; }
                lastBeginFrame = t;
                return Orig(XC2_PASS);
            }
        };
        HOOK_DEFINE_TRAMPOLINE(BeginUpdate) {   // Reference 47.7
            static uint64_t Callback(XC2_ARGS) { const uint64_t r = Orig(XC2_PASS); beginUpdateAt = Now(); return r; }
        };
        HOOK_DEFINE_TRAMPOLINE(EndUpdate) {
            static uint64_t Callback(XC2_ARGS) {
                if (beginUpdateAt) update = update + (Now() - beginUpdateAt);
                return Orig(XC2_PASS);
            }
        };
        HOOK_DEFINE_TRAMPOLINE(EndRender) {   // Reference 47.8
            static uint64_t Callback(XC2_ARGS) { const uint64_t t = Now(); const uint64_t r = Orig(XC2_PASS); endRender = endRender + (Now() - t); return r; }
        };

        void Report();
        HOOK_DEFINE_TRAMPOLINE(RenderWork) {   // Reference 47.9
            static uint64_t Callback(XC2_ARGS) {
                const uint64_t t = Now();
                const uint64_t r = Orig(XC2_PASS);
                renderWork = renderWork + (Now() - t);
                renderFrames = renderFrames + 1;
                if (renderFrames >= REPORT_FRAMES) Report();
                return r;
            }
        };
        HOOK_DEFINE_TRAMPOLINE(ScnDraw) {
            static uint64_t Callback(XC2_ARGS) { const uint64_t t = Now(); const uint64_t r = Orig(XC2_PASS); scnDraw = scnDraw + (Now() - t); return r; }
        };
        HOOK_DEFINE_TRAMPOLINE(DrApply) {
            static uint64_t Callback(XC2_ARGS) { const uint64_t t = Now(); const uint64_t r = Orig(XC2_PASS); drApply = drApply + (Now() - t); drApplyCalls = drApplyCalls + 1; return r; }
        };
        HOOK_DEFINE_TRAMPOLINE(DrRender) {
            static uint64_t Callback(XC2_ARGS) { const uint64_t t = Now(); const uint64_t r = Orig(XC2_PASS); drRender = drRender + (Now() - t); drRenderCalls = drRenderCalls + 1; return r; }
        };
        HOOK_DEFINE_TRAMPOLINE(LayerApply) {
            static uint64_t Callback(XC2_ARGS) { const uint64_t t = Now(); const uint64_t r = Orig(XC2_PASS); layerApply = layerApply + (Now() - t); return r; }
        };

        // Reference 47.10
        uint64_t lastSignature = 0;
        void LogCallbacks(const uint8_t* drMan) {
            const int n = game::Field<int>(drMan, game::DrMan_CallbackCount);
            void* const* list = reinterpret_cast<void* const*>(drMan + game::DrMan_Callbacks);
            uint64_t sig = (uint64_t)n;
            for (int i = 0; i < n && i < 16; i++) sig = sig * 1000003u ^ reinterpret_cast<uintptr_t>(list[i]);
            if (sig == lastSignature) return;
            lastSignature = sig;
            const uintptr_t main = game::Main();
            XLOG("frame probe: %d draw callbacks\n", n);
            for (int i = 0; i < n && i < 16; i++) {
                const uintptr_t* vt = list[i] ? *reinterpret_cast<const uintptr_t* const*>(list[i]) : nullptr;
                if (!vt) { XLOG("  [%d] null\n", i); continue; }
                XLOG("  [%d] %p vtable main+%lx apply main+%lx finalRender main+%lx lastRender main+%lx alphaRender main+%lx\n", i, list[i],
                     (unsigned long)(reinterpret_cast<uintptr_t>(vt) - main),
                     (unsigned long)(vt[game::DrawCallback_Apply / 8] - main), (unsigned long)(vt[game::DrawCallback_FinalRender / 8] - main),
                     (unsigned long)(vt[56 / 8] - main), (unsigned long)(vt[48 / 8] - main));
            }
        }

        HOOK_DEFINE_INLINE(FinalLoop) {   // Reference 47.11
            static void Callback(exl::hook::InlineCtx* ctx) {
                finalLoopAt = Now();
                LogCallbacks(reinterpret_cast<const uint8_t*>(ctx->X[19]));
            }
        };
        HOOK_DEFINE_INLINE(FinalLoopEnd) {
            static void Callback(exl::hook::InlineCtx*) {
                if (finalLoopAt) { finalLoop = finalLoop + (Now() - finalLoopAt); finalLoops = finalLoops + 1; finalLoopAt = 0; }
            }
        };

        void Report() {
            const double rf = renderFrames ? (double)renderFrames : 1.0, mf = mainFrames ? (double)mainFrames : 1.0;
            XLOG("frame probe (%u render / %u main frames, ms per frame): main frame %.2f, update %.2f, endRender (hand-over + wait) %.2f | "
                 "render thread %.2f: Scn::draw %.2f, DrMan apply %.2f (%u calls), DrMan render %.2f (%u calls), 2D finalRender loop %.2f (%u), layer apply %.2f\n",
                 renderFrames, mainFrames, mainFrame / mf / TICKS_PER_MS, update / mf / TICKS_PER_MS, endRender / mf / TICKS_PER_MS,
                 renderWork / rf / TICKS_PER_MS, scnDraw / rf / TICKS_PER_MS, drApply / rf / TICKS_PER_MS, drApplyCalls, drRender / rf / TICKS_PER_MS,
                 drRenderCalls, finalLoop / rf / TICKS_PER_MS, finalLoops, layerApply / rf / TICKS_PER_MS);
            mainFrame = 0; update = 0; endRender = 0; renderWork = 0; scnDraw = 0; drApply = 0; drRender = 0; finalLoop = 0; layerApply = 0;
            mainFrames = 0; renderFrames = 0; drApplyCalls = 0; drRenderCalls = 0; finalLoops = 0;
        }
    }

    void Install() {
        if (!game::Ported(game::DrMan_FinalLoop)) { XLOG("frame probe: not ported to this game\n"); return; }
        BeginFrame::InstallAtOffset(game::WorkCpu_BeginFrame);
        BeginUpdate::InstallAtOffset(game::WorkCpu_BeginUpdate);
        EndUpdate::InstallAtOffset(game::WorkCpu_EndUpdate);
        EndRender::InstallAtOffset(game::WorkCpu_EndRender);
        RenderWork::InstallAtOffset(game::WorkRoot_RenderWork);
        ScnDraw::InstallAtOffset(game::Scn_Draw);
        DrApply::InstallAtOffset(game::DrMan_Apply);
        DrRender::InstallAtOffset(game::DrMan_Render);
        LayerApply::InstallAtOffset(game::LayerManager_Apply);
        FinalLoop::InstallAtOffset(game::DrMan_FinalLoop);
        FinalLoopEnd::InstallAtOffset(game::DrMan_FinalLoopEnd);
        XLOG("frame probe: hooks in\n");
    }
}
