#pragma once
// Reference 33.1
#include <cstdint>
#include "nvn/nvn.h"
#include "nvn_procs.hpp"
#include "debug.hpp"

namespace nvnhook {
    XDBG(extern int g_rtTrace;)   // Reference 33.11
    // Reference 33.2
    #define XC3FSR_NVN_MEMBER(name, type) type name;
    struct Procs { XC3FSR_NVN_PROCS(XC3FSR_NVN_MEMBER) };
    #undef XC3FSR_NVN_MEMBER
    extern Procs nvn;

    void Install();
    NVNdevice* Device();
    bool ProcsReady();                 // Reference 33.3
    // Reference 33.4
    bool GamePools(NVNcommandBuffer* cmd, const NVNtexturePool** textures, const NVNsamplerPool** samplers);
    uint32_t PresentCount();
    // Reference 33.5
    void ReportShown(NVNqueue* queue, NVNwindow* window);
    void MarkFsr(NVNcommandBuffer* cmd);   // Reference 33.6
    // Reference 33.7
    bool FramesDoneSince(uint32_t mark);

    // Reference 33.8
    const void* GpuToCpu(uint64_t gpu, size_t* bytesLeft);

    // Reference 33.9
    uintptr_t FindSymbol(const char* name);

    // Reference 33.10
    int GameAnisotropy();
    int AnisotropyApplied();
}
