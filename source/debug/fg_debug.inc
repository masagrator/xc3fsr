// Reference 44.1
        bool DebugSendTest(Job& j, int k) {
            const int mode = fsr::Settings().fgDebug;
            if (mode == 3) SendImage(gameTex[j.gameIndex], ownW, ownH, k == 0 ? &j.ready : nullptr, nullptr);
            else if (mode == 4) SendImage(real, displayW, displayH, k == 0 ? &j.ready : nullptr, nullptr, &j.visible);
            return mode == 3 || mode == 4;
        }
        // Reference 44.2
        void DebugPaceStats() {
            if (++pst.jobs < 60) return;
            if (fsr::Settings().log)
                XLOG("fg pacer: %u frames (%u generated): generated shown late %u, real shown late %u, copy wait %.2f ms, gap wait %.2f ms, refresh %.2f ms%s\n",
                     pst.jobs, pst.generated, pst.genLate, pst.realLate, pst.readyMs / (pst.jobs + pst.generated), pst.waitMs / pst.jobs,
                     (double)period / 19200.0, pst.noVsync ? " (NO VSYNC EVENT)" : "");
            pst = {};
        }
        void DebugProbeMemory() {
            probe = static_cast<uint8_t*>(backend::DataMemory(CMD_SLOTS * PROBE_SLOT_BYTES, 256, &probeGpu));
            if (!probe) XLOG("fg: no memory for the output probe\n");
            // Reference 44.3
            if (fsr::Settings().log && fsr::Settings().logEvery > 0) probeAll = static_cast<uint8_t*>(backend::DataMemory(PROBE_ALL_MAX * backend::PROBE_BYTES, 256, &probeAllGpu));
        }
        void DebugCommandPeak(size_t command, size_t control) {
            if (command <= peakCommand && control <= peakControl) return;
            peakCommand = command > peakCommand ? command : peakCommand;
            peakControl = control > peakControl ? control : peakControl;
            if (fsr::Settings().log) XLOG("fg: command memory peak: command 0x%lx of 0x%lx, control 0x%lx of 0x%lx\n", (unsigned long)command,
                                          (unsigned long)CMD_BYTES[0], (unsigned long)control, (unsigned long)CTRL_BYTES[0]);
        }
        // Reference 44.4
        void DebugGameGpu(uint64_t start, uint64_t end) {
            if (prevEndNs && start > prevEndNs) { pace.gameGpuMs += (double)(start - prevEndNs) / 1e6; pace.gpuFrames++; }
            prevEndNs = end;
        }
        void DebugProbeSummary() {
            static uint32_t probed = 0;
            if (probe && probeWritten[slot] && ++probed % 30 == 0) {
                probeWritten[slot] = false;
                double sum[3][4] = {};
                int zero[3] = {};
                for (int t = 0; t < 3; t++)
                    for (int row = 0; row < PROBE_ROWS; row++) {
                        const uint8_t* px = probe + slot * PROBE_SLOT_BYTES + ((size_t)t * PROBE_ROWS + row) * PROBE_MAX_W * 4;
                        for (int x = 0; x < displayW; x++, px += 4) {
                            for (int c = 0; c < 4; c++) sum[t][c] += px[c];
                            zero[t] += px[0] == 0 && px[1] == 0 && px[2] == 0;
                        }
                    }
                const double n = (double)PROBE_ROWS * displayW;
                XLOG("fg: probe: generated avg %.0f %.0f %.0f a %.0f, black %d of %d | real avg %.0f %.0f %.0f a %.0f, black %d | HUD-less avg %.0f %.0f %.0f a %.0f, black %d\n",
                     sum[0][0] / n, sum[0][1] / n, sum[0][2] / n, sum[0][3] / n, zero[0], (int)n, sum[1][0] / n, sum[1][1] / n, sum[1][2] / n,
                     sum[1][3] / n, zero[1], sum[2][0] / n, sum[2][1] / n, sum[2][2] / n, sum[2][3] / n, zero[2]);
            }
        }
        void DebugCopyLog(const NVNtexture* src, const NVNtexture* dst, uintptr_t site) {
            const fsr::Config& cfg = fsr::Settings();
            if (!booted || cfg.fgOffNow || !cfg.log || logLeft <= 0 || !nvnhook::ProcsReady()) return;
            const int w = WindowIndex(dst);
            if (w < 0) return;
            XLOG("fg: frame %u copy into window %d from %dx%d format 0x%x at main+0x%lx, %d window draws before\n", frames, w,
                 nvn.TextureGetWidth(src), nvn.TextureGetHeight(src), nvn.TextureGetFormat(src), (unsigned long)(site - game::Main()), windowDraws);
        }
        void DebugPaceEnter(uint64_t enterTick) {
            // Reference 44.5
            if (submitted[slot] && nvn.SyncWait(&cmdSync[slot], 0) == NVN_SYNC_WAIT_RESULT_TIMEOUT_EXPIRED) pace.gpuBehind++;
            if (lastExitTick) pace.gameCpuMs += (double)(enterTick - lastExitTick) / 19200.0;   // Reference 44.6
        }
        // Reference 44.7
        uint32_t generatedFrames = 0;
        void DebugAlive(const fsr::FgInputs& in, bool reset, float waitMs) {
            if (fsr::Settings().log && (reset || generatedFrames % 15 == 0)) {
                XLOG("fg: alive: generated frame %u (present %u)%s, render %dx%d, dt %.1f ms, FG GPU %.2f ms (stamps 0x%lx 0x%lx), waited %.2f ms for the GPU\n",
                     generatedFrames, frames, reset ? " RESET" : "", in.renderW, in.renderH, in.dtMs, lastGpuUs / 1000.0f,
                     (unsigned long)rawStampA, (unsigned long)rawStampC, waitMs);
                if (pace.frames > 0)
                    XLOG("fg: pacing over %d frames: game GPU %.2f ms, game CPU %.2f ms, FG CPU %.2f ms, presents CPU %.2f ms, GPU still busy at %d of %d presents\n",
                         pace.frames, pace.gpuFrames ? pace.gameGpuMs / pace.gpuFrames : 0.0, pace.gameCpuMs / pace.frames, pace.fgCpuMs / pace.frames,
                         pace.presentCpuMs / pace.frames, pace.gpuBehind, pace.frames);
                pace = {};
            }
            generatedFrames++;
        }
        // Reference 44.8
        void DebugProbeMarker(NVNcommandBuffer* cb, const NVNtexture* out) {
            if (!fsr::Settings().log) return;
            const NVNcopyRegion all{0, 0, 0, displayW, displayH, 1};
            const float magenta[4] = {1.0f, 0.0f, 1.0f, 1.0f};
            nvn.CommandBufferClearTexture(cb, out, nullptr, &all, magenta, NVN_CLEAR_COLOR_MASK_RGBA);
            nvn.CommandBufferBarrier(cb, NVN_BARRIER_ORDER_PRIMITIVES_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT);
        }
        void DebugProbeAllRecord(NVNcommandBuffer* cb) {
            if (probeAll && generatedFrames % 300 == 61) {   // Reference 44.9
                memset(probeAll, 0, PROBE_ALL_MAX * backend::PROBE_BYTES);
                probeAllCount = backend::ProbeRecord(cb, probeAllGpu, PROBE_ALL_MAX);
            }
        }
        void DebugProbeAllLog() {
            if (!probeAllCount) return;
            nvn.SyncWait(&cmdSync[slot], ~0ull);
            XLOG("fg: probe of every resource after generated frame %u:\n", generatedFrames - 1);
            backend::ProbeLog(probeAll, probeAllCount);
            probeAllCount = 0;
        }
        void DebugProbeRows(NVNcommandBuffer* cb, const NVNtexture* out) {
            if (!probe || !fsr::Settings().log || displayW > PROBE_MAX_W) return;
            for (int t = 0; t < 3; t++)
                for (int row = 0; row < PROBE_ROWS; row++) {
                    const NVNcopyRegion line{0, displayH * (row + 1) / (PROBE_ROWS + 1), 0, displayW, 1, 1};
                    nvn.CommandBufferCopyTextureToBuffer(cb, t == 0 ? out : t == 1 ? real : hudless, nullptr, &line,
                        probeGpu + slot * PROBE_SLOT_BYTES + ((size_t)t * PROBE_ROWS + row) * PROBE_MAX_W * 4, 0);
                }
            probeWritten[slot] = true;
        }
    }   // Reference 44.10
    void TakeWaits(double ms[4]) { for (int i = 0; i < 4; i++) ms[i] = (double)waitTicks[i].exchange(0) / 19200.0; }
    namespace {
