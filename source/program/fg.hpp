#pragma once
// Reference 8.1
#include <cstdint>
#include "nvn/nvn.h"
#include "debug.hpp"

namespace fg {
    void Boot();                           // Reference 8.2
    bool Enabled();                        // Reference 8.3
    void BootWindow();                     // Reference 8.24
    void OnWindowTextures(int count, NVNtexture* const* textures);
    // Reference 8.4
    void OnSetRenderTargets(NVNcommandBuffer* cmd, int count, const NVNtexture* const* colors, uintptr_t site);
    void OnCopyTexture(NVNcommandBuffer* cmd, const NVNtexture* src, const NVNtexture* dst, uintptr_t site);   // Reference 8.5
    void BeforeDraw(NVNcommandBuffer* cmd, uintptr_t site);   // Reference 8.6
    // Reference 8.7
    bool Present(NVNqueue* queue, NVNwindow* window, int index, PFNNVNQUEUEPRESENTTEXTUREPROC realPresent);
    // Reference 8.8
    NVNtexture* const* OwnWindowTextures(NVNwindowBuilder* builder, int count, NVNtexture* const* game, int* outCount);   // Reference 8.9
    void OnWindowInitialized(NVNwindow* window, const NVNwindowBuilder* builder);
    void OnWindowFinalize(NVNwindow* window);
    bool OwnsWindow(const NVNwindow* window);
    bool IsPaceQueue(const NVNqueue* queue);   // Reference 8.10
    NVNwindowAcquireTextureResult AcquireOwn(NVNsync* sync, int* index);      // Reference 8.11
    NVNqueueAcquireTextureResult QueueAcquireOwn(NVNqueue* queue, int* index);
    int ActiveTextures(const NVNwindowBuilder* builder, const NVNwindow* window, int count);   // Reference 8.12
    bool SetPresentInterval(const NVNwindow* window, int interval);           // Reference 8.13
    int PresentInterval(const NVNwindow* window, int real);
#ifdef XC3FSR_DEBUG
    void TakeWaits(double ms[4]);           // Reference 8.14
                                           // Reference 8.15
#endif
    bool Active();                         // Reference 8.16
    bool Failed();                         // Reference 8.17
    float LastGpuUs();                     // Reference 8.18
    float RefreshHz();                     // Reference 8.19
    void StartRefreshMonitor();            // Reference 8.25
    bool CutsceneSlow();                   // Reference 8.20
    // Reference 8.21
    struct Stats { uint32_t real, generated, genLate, realLate, plain; };
    void TakeStats(Stats* out);
    float RealFrameSeconds();              // Reference 8.22
    int MaxMultiplier();                   // Reference 8.23
}
