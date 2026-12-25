#pragma once
#include "nvn/nvn.h"
#include "debug.hpp"

#ifdef XC3FSR_DEBUG
// Reference 3.1
namespace census {
    enum DrawKind { D_ARRAYS, D_ELEMENTS, D_ELEMENTS_BV, D_ARRAYS_INST, D_ELEMENTS_INST, D_ARRAYS_IND, D_ELEMENTS_IND, D_COUNT };
    // Reference 3.2
    bool BeforeDraw(NVNcommandBuffer* cmd, uintptr_t site, DrawKind kind, int count, int instances, bool direct);
    void AfterDraw(NVNcommandBuffer* cmd, uintptr_t site, DrawKind kind, int count, int instances);
    void OnFrame();                                   // Reference 3.3
    void SetEnabled(bool on, bool walkStack, bool writeReport, int frames);
    // Reference 3.4
    void SetSkipSites(const uint32_t* sites, int count);
    void StepSkipSite();
    void SkipAllSites();   // Reference 3.5
    void SetDumpSite(uint32_t site);   // Reference 3.6
    void HdrWatch(const void* hdr0, const void* hdr1, int parity);   // Reference 3.7
    void HdrWatchOff();
    // Reference 3.8
    PFNNVNGENERICFUNCPTRPROC Wrap(const char* name, PFNNVNGENERICFUNCPTRPROC real);
}
#endif
