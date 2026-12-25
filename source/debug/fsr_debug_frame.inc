// Reference 49.1
        void LogTexture(const char* name, const NVNtexture* t) {
            if (!t) { XLOG("  %-14s none\n", name); return; }
            XLOG("  %-14s %p %dx%d format 0x%x flags 0x%x target %d levels %d\n", name, t, nvn.TextureGetWidth(t), nvn.TextureGetHeight(t),
                 nvn.TextureGetFormat(t), nvn.TextureGetFlags(t), nvn.TextureGetTarget(t), nvn.TextureGetLevels(t));
        }

        void LogFrame(game::TMAA* self, int parity) {
            void* pm = game::PixlMan(self);
            void* hdrIn = game::GetPixlObj(pm, game::PIXL_HDR);
            XLOG("frame %u: TMAA %p flags 0x%x parity %d, render %ux%u\n", s->frames, self, self->flags, parity,
                 hdrIn ? game::Field<uint32_t>(hdrIn, game::PixlRT_Width) : 0, hdrIn ? game::Field<uint32_t>(hdrIn, game::PixlRT_Height) : 0);
            LogTexture("hdr in (5)", game::TextureOf(hdrIn));
            LogTexture("velocity (3)", game::TextureOf(game::GetPixlObj(pm, game::PIXL_VELOCITY)));
            LogTexture("etc (1)", game::TextureOf(game::GetPixlObj(pm, game::PIXL_ETC)));
            LogTexture("bloom (6)", game::TextureOf(game::GetPixlObj(pm, game::PIXL_BLOOM)));
            LogTexture("depth", game::DepthTexture(pm));
            LogTexture("responsive", game::TextureOf(game::GetResponsiveAAMask(pm)));
            LogTexture("hdr out", game::TextureOf(self->hdr[parity]));
            LogTexture("hdr history", game::TextureOf(self->hdr[parity ^ 1]));
            if (game::HasTmaaBloom) LogTexture("bloom out", game::TextureOf(self->bloom[parity]));
            LogTexture("depth out(13)", game::TextureOf(game::GetPixlObj(pm, game::PIXL_DEPTH_OUT)));
            LogTexture("color copy(15)", game::TextureOf(game::GetPixlObj(pm, game::PIXL_COLOR_COPY)));
            LogTexture("vel len (17)", game::TextureOf(game::GetPixlObj(pm, game::PIXL_VEL_LEN)));
            if (const void* view = game::View(self)) {
                const float* j = reinterpret_cast<const float*>((const uint8_t*)view + game::View_Jitter);
                XLOG("  view %p jitter %.6f %.6f %.6f %.6f near %.4f far %.2f\n", view, j[0], j[1], j[2], j[3],
                     game::Field<float>(view, game::View_Near), game::Field<float>(view, game::View_Far));
                {   // Reference 49.10
                    const float* inv = reinterpret_cast<const float*>((const uint8_t*)view + 1088);
                    XLOG("  projInv +1088: %.6g %.6g %.6g %.6g | %.6g %.6g %.6g %.6g | %.6g %.6g %.6g %.6g | %.6g %.6g %.6g %.6g\n", inv[0], inv[1], inv[2], inv[3],
                         inv[4], inv[5], inv[6], inv[7], inv[8], inv[9], inv[10], inv[11], inv[12], inv[13], inv[14], inv[15]);
                    const float cot = inv[5] != 0.0f ? 1.0f / inv[5] : 0.0f;
                    const float* v = reinterpret_cast<const float*>(view);
                    for (int o = 0; o < 3400 / 4 - 16; o++)
                        if (cot != 0.0f && fabsf(v[o + 5] - cot) < 1e-3f * fabsf(cot) && fabsf(v[o]) > 0.1f)
                            XLOG("  proj? +%d: %.6g %.6g %.6g %.6g | %.6g %.6g %.6g %.6g | %.6g %.6g %.6g %.6g | %.6g %.6g %.6g %.6g\n", o * 4, v[o], v[o + 1], v[o + 2], v[o + 3],
                                 v[o + 4], v[o + 5], v[o + 6], v[o + 7], v[o + 8], v[o + 9], v[o + 10], v[o + 11], v[o + 12], v[o + 13], v[o + 14], v[o + 15]);
                }
            }
            XLOG("  command buffer %p\n", game::CurrentCommandBuffer());
        }

        struct MvDebugConstants { float params[4]; float decode[4]; float scale[4]; int32_t size[4]; };
        // Reference 49.2
        constinit GameTiming g_gameTiming{};
        bool GameTimingOn() { return s->deviceReady && (menu::Visible() || cfg.profile); }

        void GameStamp(NVNcommandBuffer* cmd, GtLabel label) {
            if (!cmd || !GameTimingOn()) return;
            const int slot = s->gtSlot, n = s->gtCount[slot];
            if (n >= GT_POINTS) return;
            nvn.CommandBufferBarrier(cmd, NVN_BARRIER_ORDER_PRIMITIVES_BIT | NVN_BARRIER_ORDER_FRAGMENTS_BIT);
            nvn.CommandBufferReportCounter(cmd, NVN_COUNTER_TYPE_TIMESTAMP, s->dataGpu + s->gtOffset + ((size_t)slot * GT_POINTS + n) * 16);
            s->gtLabel[slot][n] = label;
            s->gtCount[slot] = n + 1;
        }

        // Reference 49.3
        void GameTimingBegin(NVNcommandBuffer* cmd) {
            if (!cmd || !GameTimingOn()) return;
            s->gtSlot = (s->gtSlot + 1) % GT_SLOTS;
            const int slot = s->gtSlot, n = s->gtCount[slot];
            NVNcounterData* d = reinterpret_cast<NVNcounterData*>(s->dataCpu + s->gtOffset + (size_t)slot * GT_POINTS * 16);
            NVNdevice* device = nvnhook::Device();
            uint64_t t[5] = {}; bool have[5] = {};
            uint64_t sharp = 0, sharpBegin = 0; bool inSharp = false, sharpSeen = false, ok = n >= 2;
            for (int i = 0; i < n && ok; i++) {
                if (d[i].timestamp == 0) { ok = false; break; }
                const uint64_t ns = nvn.DeviceGetTimestampInNanoseconds(device, &d[i]);
                const int l = s->gtLabel[slot][i];
                if (l == GT_SHARP_BEGIN) { sharpBegin = ns; inSharp = true; }
                else if (l == GT_SHARP_END && inSharp) { if (ns >= sharpBegin) sharp += ns - sharpBegin; inSharp = false; sharpSeen = true; }
                if (!have[l]) { t[l] = ns; have[l] = true; }
            }
            if (ok && have[GT_RENDER_BEGIN] && have[GT_RENDER_END] && t[GT_RENDER_END] >= t[GT_RENDER_BEGIN]) {
                s->gtTotal += t[GT_RENDER_END] - t[GT_RENDER_BEGIN];
                if (have[GT_DRAWN] && t[GT_DRAWN] >= t[GT_RENDER_BEGIN]) s->gtDraw += t[GT_DRAWN] - t[GT_RENDER_BEGIN];
                if (sharpSeen) { s->gtSharp += sharp; s->gtSharpFrames++; }
                s->gtFrames++;
            }
            for (int i = 0; i < GT_POINTS; i++) { d[i].counter = 0; d[i].timestamp = 0; }
            s->gtCount[slot] = 0;
            const bool quick = menu::Visible();
            if (s->gtFrames >= (quick ? 30u : (uint32_t)PROF_PERIOD)) {
                const float f = 1000.0f * (float)s->gtFrames;
                g_gameTiming.drawUs = (float)s->gtDraw / f;
                g_gameTiming.totalUs = (float)s->gtTotal / f;
                g_gameTiming.sharpUs = s->gtSharpFrames ? (float)s->gtSharp / (1000.0f * (float)s->gtSharpFrames) : 0.0f;
                g_gameTiming.sharpFraction = (float)s->gtSharpFrames / (float)s->gtFrames;
                g_gameTiming.mode = cfg.mode;
                g_gameTiming.valid = true;
                if (!quick && cfg.profile)
                    XLOG("game TMAA (mode %d, %u frames): draw %.0f us, sharpening %.0f us (in %.0f%% of frames), render() total %.0f us\n",
                         cfg.mode, s->gtFrames, g_gameTiming.drawUs, g_gameTiming.sharpUs, 100.0f * g_gameTiming.sharpFraction, g_gameTiming.totalUs);
                s->gtDraw = s->gtSharp = s->gtTotal = 0; s->gtFrames = s->gtSharpFrames = 0;
            }
            GameStamp(cmd, GT_RENDER_BEGIN);
        }

        // Reference 49.4
        void RunMvDebug(game::TMAA* self, NVNcommandBuffer* cmd, const NVNtexture* target, int w, int h) {
            const NVNtexture* mv = game::TextureOf(game::GetPixlObj(game::PixlMan(self), game::PIXL_VELOCITY));
            if (!mv || !BeginFrame(cmd)) return;
            const NVNtexture* depth = game::DepthTexture(game::PixlMan(self));
            Frame f{cmd, -1, depth ? ExternalId(depth) : -1, ExternalId(mv), -1, false, -1};
            if (nvn.TextureGetFlags(target) & NVN_TEXTURE_FLAGS_IMAGE) f.outputId = ExternalImageId(target);
            if (f.mvId < 0 || f.depthId < 0 || (f.outputId < 0 && s->outputSmall)) { EndFrame(cmd); return; }
            // Reference 49.5
            if (s->frames % 60 == 30) {
                const float* pr = reinterpret_cast<const float*>(s->dataCpu + s->probeOffset);
                XLOG("velocity probe (frame %u, %dx%d): texel r g b a | depth\n", s->frames, w, h);
                for (int i = 0; i < 48; i++)
                    XLOG("  %4.0f,%4.0f  %.5f %.5f %.5f %.3f | %.6f\n", pr[(48 + i) * 4 + 1], pr[(48 + i) * 4 + 2],
                         pr[i * 4 + 0], pr[i * 4 + 1], pr[i * 4 + 2], pr[i * 4 + 3], pr[(48 + i) * 4 + 0]);
            }
            MvDebugConstants k{};
            k.params[0] = cfg.mode == MODE_MV_DECODED ? 1.0f : 0.0f; k.params[1] = cfg.mvDebugGain; k.params[2] = 1.0f;
            MvDecode(k.decode);
            MvScale(k.scale); k.scale[2] = (float)w; k.scale[3] = (float)h;
            k.size[0] = w; k.size[1] = h;
            Ubos u{};
            u.mvdebug = PushUbo(&k, sizeof(k));
            if (Dispatch(PASS_MVDEBUG, f, u, (w + 7) / 8, (h + 7) / 8)) {
                if (f.outputId >= 0) nvn.CommandBufferBarrier(cmd, NVN_BARRIER_ORDER_PRIMITIVES_BIT | NVN_BARRIER_ORDER_FRAGMENTS_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT);
                else CopyOut(cmd, target, w, h);
            }
            EndFrame(cmd);
        }

        // Reference 49.6
        bool ProbeFsr(Frame& f, Ubos& u, const void* view, bool reset, const FsrConstants& c, int renderW, int renderH) {
            // Reference 49.7
            const uint32_t phase = s->frames % 300;
            bool ok = true;
            if (cfg.probe && phase >= 150 && phase < 166) {
                // Reference 49.8
                const int px = cfg.probeX >= 0 ? cfg.probeX * renderW / 1280 : renderW / 2 - 8;
                const int py = cfg.probeY >= 0 ? cfg.probeY * renderH / 720 : renderH / 2;
                int32_t origin[4] = {px, py, 0, 0};
                u.probe = PushUbo(origin, sizeof(origin));
                ok = Dispatch(PASS_FSRPROBE, f, u, 1, 1);
                if (view) {
                    const float* g = reinterpret_cast<const float*>((const uint8_t*)view + game::View_Jitter);
                    XLOG("probe frame %u reset %d index %.0f phases %.0f | jitter px %.4f %.4f prev %.4f %.4f | game +AC0 %.6f %.6f %.6f %.6f +AD0 %.6f %.6f %.6f %.6f +AE0 %.6f %.6f\n",
                         s->frames, reset ? 1 : 0, c.fFrameIndex, c.fJitterSequenceLength, c.fJitter[0], c.fJitter[1], c.fPreviousFrameJitter[0], c.fPreviousFrameJitter[1],
                         g[0], g[1], g[2], g[3], g[4], g[5], g[6], g[7], g[8], g[9]);
                    if (phase == 150 && !s->loggedProjection) {
                        s->loggedProjection = true;
                        const float* m = reinterpret_cast<const float*>((const uint8_t*)view + game::View_Projection);
                        XLOG("view +384 (projection?) %.5f %.5f %.5f %.5f | %.5f %.5f %.5f %.5f | %.5f %.5f %.5f %.5f | %.5f %.5f %.5f %.5f\n",
                             m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], m[9], m[10], m[11], m[12], m[13], m[14], m[15]);
                    }
                }
                const float* pr = reinterpret_cast<const float*>(s->dataCpu + s->probeOffset);
                const float* k = pr + 208 * 4;
                XLOG("  GPU sees cbFSR3UPSCALER: render %.0fx%.0f max %.0fx%.0f | jitter %.4f %.4f mvscale %.4f %.4f | tanfov %.4f phases %.1f dt %.4f index %.0f\n"
                     "    velocity_factor %.3f reactiveness %.3f shading_change %.3f acc_per_frame %.4f min_disocc %.4f preexposure %.3f meters %.3f | d2v %.6f %.6f %.6f %.6f\n",
                     k[0], k[1], k[2], k[3], k[4], k[5], k[6], k[7], k[8], k[9], k[10], k[11], k[12], k[13], k[14], k[15], k[16], k[17], k[18],
                     k[20], k[21], k[22], k[23]);
                {
                    // Reference 49.9
                    auto solve = [&](int slot, float* out) {
                        const float* A = pr + slot * 4;
                        const float* B = pr + (slot + 1) * 4;
                        const float det = A[0] * A[2] - A[1] * A[1];
                        out[0] = out[1] = 0.0f;
                        if (det != 0.0f) { out[0] = -(A[2] * B[0] - A[1] * B[1]) / det; out[1] = -(A[0] * B[1] - A[1] * B[0]) / det; }
                        out[2] = B[3] > 0.0f ? B[2] / B[3] : 0.0f;
                        out[3] = B[3] > 0.0f ? A[3] / B[3] : 0.0f;
                    };
                    float inIn[4], outOut[4], inOut[4];
                    float reproj[4];
                    solve(214, inIn); solve(216, outOut); solve(218, inOut); solve(221, reproj);
                    const float* mm = pr + 223 * 4;
                    const float mvn = mm[3] > 0.0f ? mm[3] : 1.0f;
                    XLOG("  motion index %.0f: mean mv %.3f %.3f px, mean |mv| %.3f px | in-vs-reprojected-prev-in %.4f %.4f (want J-Jprev %.4f %.4f, mean diff %.5f, used %.2f) vs not reprojected mean diff %.5f\n",
                         k[11], mm[0] / mvn, mm[1] / mvn, mm[2] / mvn, reproj[0], reproj[1], k[4] - (pr + 220 * 4)[0], k[5] - (pr + 220 * 4)[1], reproj[2], reproj[3], inIn[2]);
                    const float* pj = pr + 220 * 4;
                    XLOG("  shift index %.0f: J %.4f %.4f prev %.4f %.4f | in-vs-prev-in %.4f %.4f (want J-Jprev, mean diff %.5f) | out-vs-prev-out %.4f %.4f (want 0, mean diff %.5f, used %.2f) | in-vs-out %.4f %.4f (want J, mean diff %.5f)\n",
                         k[11], k[4], k[5], pj[0], pj[1], inIn[0], inIn[1], inIn[2], outOut[0], outOut[1], outOut[2], outOut[3], inOut[0], inOut[1], inOut[2]);
                }
                for (int i = 0; i < 16; i++) {
                    const float* v = pr + i * 16;
                    const float* a = pr + (192 + i) * 4;
                    XLOG("  x %d: react %.3f disocc %.3f shading %.3f accum %.3f | acc read %.3f written %.3f newlock %.3f | instab %.3f depth %.5f mv %.6f %.6f | in %.4f %.4f %.4f | hist %.4f %.4f %.4f lock %.3f\n",
                         px + i, v[0], v[1], v[2], v[3], a[0], v[11], a[1], v[4], v[5], v[6], v[7], v[8], v[9], v[10], v[12], v[13], v[14], v[15]);
                }
            }
            return ok;
        }
