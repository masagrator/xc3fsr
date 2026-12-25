// Reference 41.1
        constexpr int kStripCycle[4] = {0, 8, 16, 32};
        int StripOverride(int n) {   // Reference 41.8
            const int s = fsr::Settings().fgStrips;
            return s > 0 ? s : s < 0 ? kStripCycle[(framesBegun / 60) % 4] : n;
        }
        bool DebugJobBefore(int pass, int part, int& n, uint32_t gx, uint32_t gy, uint32_t gz) {
            const fsr::Config& cfg = fsr::Settings();
            const char* name = FgPassName(pass);
            const bool skip = (jobLimit > 0 && n >= jobLimit) || n + 1 == cfg.fgSkipJob || (part == 2 && cfg.fgP2Test == 2);
            if (cfg.log && framesBegun <= 2)
                XLOG("fg: frame %u job %d: %s %ux%ux%u%s\n", framesBegun, n + 1, name, gx, gy, gz, skip ? " (skipped)" : "");
            if (rampLog && n + 1 == jobLimit)
                XLOG("fg: ramp frame %u: now %d jobs, the newest: %s %ux%ux%u%s\n", framesBegun, jobLimit, name, gx, gy, gz,
                     n + 1 == cfg.fgSkipJob ? " (skipped: fg_skip_job)" : "");
            if (skip) { n = -1; return false; }
            const bool profile = ProfileFrame(framesBegun) && checkCpu && n + 1 < MAX_CHECKS;
            if (profile && n == 0) {   // Reference 41.2
                Barrier();
                nvn.CommandBufferReportCounter(cmd, NVN_COUNTER_TYPE_TIMESTAMP, checkGpu);
            }
            if (!ranBefore[pass]) {   // Reference 41.3
                ranBefore[pass] = true;
                if (cfg.log) XLOG("fg: first run of %s %ux%ux%u (frame %u, job %d)\n", name, gx, gy, gz, framesBegun, n + 1);
            }
            return profile;
        }
        // Reference 41.4
        void DebugJobAfter(int pass, int n, bool profile, uint32_t gx, uint32_t gy) {
            if (!profile) return;
            nvn.CommandBufferReportCounter(cmd, NVN_COUNTER_TYPE_TIMESTAMP, checkGpu + (NVNbufferAddress)(n + 1) * 16);
            checkName[n] = FgPassName(pass);
            checkDims[n][0] = gx; checkDims[n][1] = gy;
            checkCount = n + 1;
        }
        // Reference 41.5
        void DebugLogProfile() {
            if (!checkCpu || !checkCount) return;
            NVNdevice* device = nvnhook::Device();
            const NVNcounterData* d = reinterpret_cast<const NVNcounterData*>(checkCpu);
            if (!d[0].timestamp) { XLOG("fg: profile of frame %u: no start stamp\n", profiledFrame); return; }
            const uint64_t start = nvn.DeviceGetTimestampInNanoseconds(device, &d[0]);
            uint64_t prev = start;
            int written = 0;
            for (int i = 0; i < checkCount; i++) {
                if (!d[i + 1].timestamp) {
                    XLOG("fg: profile of frame %u: job %d (%s) never finished: the GPU stopped there\n", profiledFrame, i + 1, checkName[i] ? checkName[i] : "?");
                    break;
                }
                const uint64_t t = nvn.DeviceGetTimestampInNanoseconds(device, &d[i + 1]);
                XLOG("fg: profile of frame %u: job %2d %-58s %3ux%-3u %7.3f ms\n", profiledFrame, i + 1, checkName[i] ? checkName[i] + 4 : "?",
                     checkDims[i][0], checkDims[i][1], (double)(t - prev) / 1e6);
                prev = t;
                written++;
            }
            XLOG("fg: profile of frame %u: %d dispatches, %.3f ms on the GPU (strips %d)\n", profiledFrame, written, (double)(prev - start) / 1e6,
                 fsr::Settings().fgStrips < 0 ? kStripCycle[profiledFrame / 60 % 4] : StripOverride(FG_STRIPS));
        }

        void DebugBeginFrame() {
            computeJobs = 0;
            if (fsr::Settings().log && profiledFrame && framesBegun == profiledFrame + 5) DebugLogProfile();
            if (ProfileFrame(framesBegun) && checkCpu) {
                memset(checkCpu, 0, MAX_CHECKS * 16);   // Reference 41.6
                profiledFrame = framesBegun;
                checkCount = 0;
            }
            const int m = fsr::Settings().fgMaxJobs;
            const int prev = jobLimit;
            const int from = fsr::Settings().fgRampFrom > 1 ? fsr::Settings().fgRampFrom : 1;
            jobLimit = m >= 0 ? m : from + (int)((framesBegun - 1) / RAMP_FRAMES);   // Reference 41.7
            rampLog = m < 0 && jobLimit != prev;
        }
