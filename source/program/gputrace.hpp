#pragma once
#include "debug.hpp"
#ifdef XC3FSR_DEBUG   // Reference 21.1
#include <cstdint>
#include "nvn/nvn.h"

// Reference 21.2
namespace gputrace {
    enum Kind : uint8_t { K_ARRAYS, K_ELEMENTS, K_ELEMENTS_BV, K_ARRAYS_INST, K_ELEMENTS_INST, K_ARRAYS_IND, K_ELEMENTS_IND,
                          K_DISPATCH, K_DISPATCH_IND, K_FSR, K_COUNT };
    void RequestDumps(uint32_t present, int count);   // Reference 21.3
    void Init();                        // Reference 21.4
    bool On();
    void After(NVNcommandBuffer* cmd, Kind kind, uint32_t a, uint32_t b, uintptr_t site);   // Reference 21.5
    void BindProgram(NVNcommandBuffer* cmd, const NVNprogram* program);
    const NVNprogram* CurrentProgram(NVNcommandBuffer* cmd);
    // Reference 21.6
    void OnTargets(NVNcommandBuffer* cmd, int count, const NVNtexture* const* colors, const NVNtexture* depth);
    void OnViewport(NVNcommandBuffer* cmd, int x, int y, int w, int h);
    void OnScissor(NVNcommandBuffer* cmd, int x, int y, int w, int h);
}
#endif
