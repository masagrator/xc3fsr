// Reference 45.1
        constexpr int PROBE_ROWS = 3, PROBE_MAX_W = 1280;
        constexpr size_t PROBE_SLOT_BYTES = 3 * PROBE_ROWS * PROBE_MAX_W * 4;
        uint8_t* probe = nullptr;
        NVNbufferAddress probeGpu = 0;
        bool probeWritten[3] = {};
        uint8_t* probeAll = nullptr;            // Reference 45.2
        NVNbufferAddress probeAllGpu = 0;
        int probeAllCount = 0;
        constexpr int PROBE_ALL_MAX = 96;
        // Reference 45.3
        uint64_t prevEndNs = 0;                 // Reference 45.4
        uint64_t lastExitTick = 0;              // Reference 45.5
        struct Pacing { double gameGpuMs, gameCpuMs, fgCpuMs, presentCpuMs; int gpuFrames, frames, gpuBehind; };
        Pacing pace = {};
        // Reference 45.6
        int logLeft = 0;
        bool hadInputs = false;
        // Reference 45.7
        std::atomic<uint64_t> waitTicks[4] = {};
        // Reference 45.8
        struct PaceStats { uint32_t jobs, generated, realLate, genLate, noVsync; double readyMs, waitMs; } pst{};
        size_t peakCommand = 0, peakControl = 0;
        uint64_t rawStampA = 0, rawStampC = 0;   // Reference 45.9
        // Reference 45.10
        struct Job;
        bool DebugSendTest(Job& j, int k);
        void DebugPaceStats();
        void DebugProbeMemory();
        void DebugCommandPeak(size_t command, size_t control);
        void DebugGameGpu(uint64_t start, uint64_t end);
        void DebugProbeSummary();
