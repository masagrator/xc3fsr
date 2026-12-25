#pragma once
// Reference 72.1
namespace xc3 {
    void OnBeginSetup();     // Reference 72.2
    void Install();          // Reference 72.3
    bool CheckerboardOff();
    bool VideoPlaying();     // Reference 72.4
    bool CutsceneActive();   // Reference 72.5
    float CutsceneFrame();
    int CutsceneCategory();  // Reference 72.6
    bool PreparePostTargets(void* drMan, int w, int h);   // Reference 72.7
    void* BigPostTarget(int pixlIndex);
    void SwapPostTargets(void* pm, void* orig14, void* orig1);
    void RestorePostTargets();
    bool TmaaDepthNeeded();        // Reference 72.8
    bool PostTargetsSwapped();
}
