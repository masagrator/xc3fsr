#pragma once
// Reference 14.1
#include "debug.hpp"
#include "nvn/nvn.h"

namespace fps {
    void Boot();                           // Reference 14.2
    bool Cutscene();
    bool FrameGenerationWanted();          // Reference 14.4
    void OnPresent(NVNwindow* window);     // Reference 14.5
#ifdef XC3FSR_DEBUG
    float LastDrLoad();                    // Reference 14.6
#endif
    bool Locked();                         // Reference 14.7
    void AfterPresent(NVNwindow* window);   // Reference 14.11
    int Forced();
    float MinRealFrameSeconds();           // Reference 14.8
    bool ManagesInterval();                // Reference 14.9
    float FrameSeconds();                  // Reference 14.10
    float TargetFps();
    float FrameRateCap();
    int EventCategory();
    bool EventActive();
    float CutsceneFrame();   // Reference 14.12
}
