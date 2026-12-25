// Reference 43.1
        int computeJobs = 0;                  // Reference 43.2
        int jobLimit = 0;                     // Reference 43.3
        bool rampLog = false;                 // Reference 43.4
        constexpr uint32_t RAMP_FRAMES = 60;
        constexpr int MAX_CHECKS = 64;
        uint64_t* checkCpu = nullptr;          // Reference 43.5
        NVNbufferAddress checkGpu = 0;
        const char* checkName[MAX_CHECKS] = {};
        uint32_t checkDims[MAX_CHECKS][2] = {};
        uint32_t profiledFrame = 0;
        // Reference 43.6
        bool ProfileFrame(uint32_t f) { return fsr::Settings().fgStrips < 0 ? f % 60 == 30 : f == 1 || (f >= 20 && (f - 20) % 300 == 0); }
        int checkCount = 0;
        bool ranBefore[FGP_COUNT] = {};       // Reference 43.7
