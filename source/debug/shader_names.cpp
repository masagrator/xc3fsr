// Reference 66.1
#include "shader_names.hpp"
#include "fsr_passes.hpp"
#include "fg_passes.hpp"
#include "nnlibc.hpp"
#if __has_include("../../dev/shader_names.hpp")
#include "../../dev/shader_names.hpp"
#define XC3FSR_SHADER_NAMES 1
#endif

namespace {
    // Reference 66.2
    const char* Numbered(char (*store)[16], int count, const char* kind, int pass) {
        if (pass < 0 || pass >= count) return "?";
        if (!store[pass][0]) nnlibc::Snprintf(store[pass], sizeof(store[pass]), "%s %d", kind, pass);
        return store[pass];
    }
}

namespace fsr {
    const char* PassName(int pass) {
#ifdef XC3FSR_SHADER_NAMES
        static_assert(sizeof(kPassNames) / sizeof(kPassNames[0]) == PASS_COUNT);
        return pass >= 0 && pass < PASS_COUNT ? kPassNames[pass] : "?";
#else
        static char store[PASS_COUNT][16];
        return Numbered(store, PASS_COUNT, "pass", pass);
#endif
    }
}

namespace fg {
    const char* FgPassName(int pass) {
#ifdef XC3FSR_SHADER_NAMES
        static_assert(sizeof(kFgPassNames) / sizeof(kFgPassNames[0]) == FGP_COUNT);
        return pass >= 0 && pass < FGP_COUNT ? kFgPassNames[pass] : "?";
#else
        static char store[FGP_COUNT][16];
        return Numbered(store, FGP_COUNT, "fg pass", pass);
#endif
    }
}
