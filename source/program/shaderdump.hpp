#pragma once
#include "debug.hpp"
#ifdef XC3FSR_DEBUG   // Reference 37.1
// Reference 37.2
#include "nvn/nvn.h"

namespace shaderdump {
    void OnSetShaders(const NVNprogram* program, int count, const NVNshaderData* data);   // Reference 37.3
    void OnBindProgram(const NVNprogram* program);                                         // Reference 37.4
    void DumpProgram(const NVNprogram* program, const char* prefix);   // Reference 37.5
}
#endif
