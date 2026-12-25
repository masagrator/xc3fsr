// Reference 46.1
#ifndef XC3FSR_CUT_TICK_LOG
#define XC3FSR_CUT_TICK_LOG 0   // Reference 46.2
#endif
        // Reference 46.3
        void DebugCutTicks(uint64_t now, uint64_t last, float step) {
            if (XC3FSR_CUT_TICK_LOG && cutscene && fsr::Settings().log) {
                static float prevEv = -1; static uint32_t hist[4] = {}, ticks = 0; static float fracMax = 0;
                const uint8_t* fm = *MainVar<uint8_t*>(game::EventFrameMan_Got);
                const float ev = fm ? *reinterpret_cast<const float*>(fm + game::EventFrameMan_Frame) : 0.0f;
                {   // Reference 46.4
                    static char seq[20][12]; static int ns = 0; static uint32_t firstEv = 0;
                    if (ns == 0) firstEv = (uint32_t)ev;
                    const int d = prevEv >= 0 ? (int)(ev - prevEv + 0.5f) : -1;
                    nnlibc::Snprintf(seq[ns], sizeof(seq[ns]), "%d/%.0f", d, (double)(now - last) / 19200.0);
                    if (++ns == 20) {
                        XLOG("cutscene seq from %u: %s %s %s %s %s %s %s %s %s %s %s %s %s %s %s %s %s %s %s %s\n", firstEv,
                             seq[0], seq[1], seq[2], seq[3], seq[4], seq[5], seq[6], seq[7], seq[8], seq[9], seq[10], seq[11],
                             seq[12], seq[13], seq[14], seq[15], seq[16], seq[17], seq[18], seq[19]);
                        ns = 0;
                    }
                }
                if (prevEv >= 0) {
                    const float d = ev - prevEv;
                    hist[d < 0.25f ? 0 : d < 1.25f ? 1 : d < 2.25f ? 2 : 3]++;
                    const float fr = ev - (float)(int)ev;
                    if (fr > fracMax) fracMax = fr;
                    if (++ticks == 60) {
                        XLOG("cutscene ticks: event advance 0:%u 1:%u 2:%u more:%u (largest fraction %.3f), step %.4f\n",
                             hist[0], hist[1], hist[2], hist[3], fracMax, step);
                        ticks = 0; hist[0] = hist[1] = hist[2] = hist[3] = 0; fracMax = 0;
                    }
                }
                prevEv = ev;
            }
        }
        uint32_t measuredNs = 0;   // Reference 46.5
        float lastLoad = 0;        // Reference 46.6
        void DebugDrLog(float budget) {
            const fsr::Config& cfg = fsr::Settings();
            if (cfg.log) {   // Reference 46.7
                static uint32_t calls = 0, spikes = 0;
                static double sum = 0, peak = 0;
                const double measured = (double)measuredNs * 1e-9;
                const uint32_t interval = game::Ported(game::PresentInterval) ? *MainVar<uint32_t>(game::PresentInterval) : 2;
                const float limit = budget * (float)(interval ? interval : 2);
                lastLoad = (float)(measured / limit * 100.0 + 3.0);
                sum += measured; if (measured > peak) peak = measured;
                if (measured > limit) spikes++;
                if (++calls % 30 == 0) {
                    XLOG("dr: game GPU avg %.2f ms, max %.2f ms, over the limit %u of 30 | limit %.2f ms (budget %.2f x interval %u), render %dx%d, FG %s %.2f ms\n",
                         sum / 30 * 1000, peak * 1000, spikes, limit * 1000, budget * 1000, interval, fsr::RenderWidth(), fsr::RenderHeight(),
                         fg::Active() ? "on" : "off", fg::LastGpuUs() / 1000.0f);
                    sum = peak = 0; spikes = 0;
                }
            }
        }
        // Reference 46.8
        HOOK_DEFINE_INLINE(DrMeasure) {
            static void Callback(exl::hook::InlineCtx* ctx) {
                measuredNs = (uint32_t)ctx->X[0];
            }
        };

        // Reference 46.9
        uint32_t stuckCalls = 0, stuckSteps = 0, stuckMax = 0;
        void StuckDebug(int count, int steps) { stuckCalls++; stuckSteps += steps; if ((uint32_t)(count + steps) > stuckMax) stuckMax = count + steps; }
        void DebugPartyTick() {
            static uint32_t presents = 0;
            if (!fsr::Settings().log || ++presents % 60) return;
            if (stuckCalls) XLOG("move counter: %u increments asked, %u counted (30 FPS frames), highest %u\n", stuckCalls, stuckSteps, stuckMax);
            stuckCalls = stuckSteps = stuckMax = 0;
        }
        // Reference 46.10
        void SunEaseLog(float eased, float gap, float step) {
            static uint32_t calls = 0;
            calls++;
            if (!fsr::Settings().log || (gap < 0.0005f && gap > -0.0005f) || calls % 10) return;
            XLOG("sun ease: eased time %.4f, gap to clock %.4f (%.1f min), step %.4f\n", (double)eased, (double)gap, (double)gap * 1440.0, (double)step);
        }
        // Reference 46.12
        void EnvBlendLog(float rate, float step) {
            static bool blending = false;
            const bool now = rate > 0.0f && rate < 1.0f;
            if (now == blending || !fsr::Settings().log) { blending = now; return; }
            blending = now;
            if (now) XLOG("environment light blend: starts, %.1f frames left (step %.4f)\n", 1.0 / (double)rate, (double)step);
            else XLOG("environment light blend: ends (step %.4f)\n", (double)step);
        }
        // Reference 46.13
        uint32_t dbgPresent = 0;
        struct SunDirSeen { const uint8_t* obj; float v[3]; uint32_t present; };
        SunDirSeen sunDirs[4] = {};
        HOOK_DEFINE_TRAMPOLINE(SunDirCalc) {
            static void Callback(uint8_t* obj, const void* data, float frame) {
                Orig(obj, data, frame);
                if (!fsr::Settings().log) return;
                SunDirSeen* slot = nullptr;
                for (SunDirSeen& d : sunDirs) if (d.obj == obj) { slot = &d; break; }
                if (!slot) for (SunDirSeen& d : sunDirs) if (!d.obj) { slot = &d; *slot = SunDirSeen{obj, {9, 9, 9}, 0}; break; }
                if (!slot || slot->present == dbgPresent) return;
                const float* v = reinterpret_cast<const float*>(obj + 112);
                float m = 0;
                for (int i = 0; i < 3; i++) { const float d = v[i] - slot->v[i]; m = std::max(m, d < 0 ? -d : d); }
                if (m < 0.002f) return;
                slot->present = dbgPresent;
                for (int i = 0; i < 3; i++) slot->v[i] = v[i];
                XLOG("sun dir p%u light %d: %.4f %.4f %.4f (frame %.2f, step %.4f, cutscene %d)\n", dbgPresent, (int)(slot - sunDirs),
                     (double)v[0], (double)v[1], (double)v[2], (double)frame, (double)gameSpeed, (int)cutscene);
            }
        };
        HOOK_DEFINE_TRAMPOLINE(ShadowCacheBuff) {
            static void Callback(void* man) {
                Orig(man);
                if (fsr::Settings().log) XLOG("shadow cache p%u: buffer update\n", dbgPresent);
            }
        };
        HOOK_DEFINE_TRAMPOLINE(ShadowCacheMdl) {
            static void Callback(void* mdl, uint64_t mask) {
                Orig(mdl, mask);
                static uint32_t lastP = 0, count = 0;
                if (!fsr::Settings().log) return;
                if (mask == ~0ull) { XLOG("shadow cache p%u: full refresh\n", dbgPresent); return; }
                if (dbgPresent - lastP > 30) { XLOG("shadow cache p%u: tile updates 0x%llx (%u since p%u)\n", dbgPresent, (unsigned long long)mask, count, lastP); count = 0; lastP = dbgPresent; }
                count++;
            }
        };
        // Reference 46.15
        HOOK_DEFINE_TRAMPOLINE(LightDirUpdate) {
            static void Callback(uint8_t* lm) {
                Orig(lm);
                if (!fsr::Settings().log) return;
                static float last[3] = {9, 9, 9};
                static uint32_t lastP = 0;
                const float* v = reinterpret_cast<const float*>(lm + 272);
                float m = 0;
                for (int i = 0; i < 3; i++) { const float d = v[i] - last[i]; m = std::max(m, d < 0 ? -d : d); }
                if (m < 0.001f || lastP == dbgPresent) return;
                lastP = dbgPresent;
                for (int i = 0; i < 3; i++) last[i] = v[i];
                char buf[256]; int n = 0;
                const uint8_t* o = *reinterpret_cast<uint8_t* const*>(lm + 16);
                for (int k = 0; o && k < 4; k++, o = *reinterpret_cast<uint8_t* const*>(o + 16)) {
                    const float* d = reinterpret_cast<const float*>(o + 112);
                    n += snprintf(buf + n, sizeof(buf) - n, " | %d: %.3f %.3f %.3f f%x", k, (double)d[0], (double)d[1], (double)d[2], *reinterpret_cast<const uint32_t*>(o + 28));
                    if (n >= (int)sizeof(buf)) break;
                }
                XLOG("light dir p%u: %.4f %.4f %.4f (step %.4f, cutscene %d)%s\n", dbgPresent, (double)v[0], (double)v[1], (double)v[2], (double)gameSpeed, (int)cutscene, buf);
            }
        };
        // Reference 46.16
        void ShadowParmTick() {
            const uint8_t* dr = static_cast<const uint8_t*>(game::DrManInstance());
            if (!dr || !fsr::Settings().log) return;
            const int idx = *reinterpret_cast<const int32_t*>(dr + 14424);
            if (idx < 0 || idx > 1) return;
            const uint8_t* pp = *reinterpret_cast<uint8_t* const*>(dr + 416 + 8 * idx);
            if (!pp) return;
            static const uint16_t kRanges[][2] = {{860, 944}, {4400, 4432}, {4544, 4572}};
            static float last[64] = {};
            static bool init = false;
            char buf[512]; int n = 0, slot = 0;
            for (const auto& r : kRanges)
                for (uint16_t o = r[0]; o < r[1] && slot < 64; o += 4, slot++) {
                    const float v = *reinterpret_cast<const float*>(pp + o);
                    const float d = v - last[slot];
                    const float a = v < 0 ? -v : v;
                    if (init && (d > 0.0005f * (a + 1.0f) || d < -0.0005f * (a + 1.0f)) && n < (int)sizeof(buf) - 40)
                        n += snprintf(buf + n, sizeof(buf) - n, " +%u %.4g", o, (double)v);
                    if (!init || d > 0.0005f * (a + 1.0f) || d < -0.0005f * (a + 1.0f)) last[slot] = v;
                }
            init = true;
            if (n) XLOG("shadow parm p%u (buf %d, step %.4f, cutscene %d):%s\n", dbgPresent, idx, (double)gameSpeed, (int)cutscene, buf);
        }
        // Reference 46.11
        void SunTimeTick() {
            if (!fsr::Settings().log) return;
            const uint8_t* dr = static_cast<const uint8_t*>(game::DrManInstance());
            if (!dr) return;
            static float last[4] = {-1, -1, -1, -1};
            static uint32_t presents = 0;
            presents++;
            dbgPresent = presents;
            float v[4];
            bool changed = false;
            for (int i = 0; i < 4; i++) {
                v[i] = *reinterpret_cast<const float*>(dr + 14436 + 4 * i);
                const float d = v[i] - last[i];
                if (d > 0.0003f || d < -0.0003f) changed = true;
            }
            if (!changed) return;
            for (int i = 0; i < 4; i++) last[i] = v[i];
            XLOG("time of day p%u: clock %.4f %.4f eased %.4f %.4f (step %.4f, cutscene %d)\n", presents, (double)v[0], (double)v[1], (double)v[2], (double)v[3], (double)gameSpeed, (int)cutscene);
        }
