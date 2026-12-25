#pragma once
// Reference 65.1
#include "debug.hpp"
namespace fsr {
#ifdef XC3FSR_DEBUG
    const char* PassName(int pass);
#else
    inline const char* PassName(int) { return ""; }
#endif
}
namespace fg {
#ifdef XC3FSR_DEBUG
    const char* FgPassName(int pass);
#else
    inline const char* FgPassName(int) { return ""; }
#endif
}
