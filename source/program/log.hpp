#pragma once
// Reference 23.1
#define XC3FSR_SD_DIR "sd:/atmosphere/contents/010074F013262000/xc3fsr"
#include <cstddef>
#include "debug.hpp"
namespace xlog {
    // Reference 23.2
    bool MountSd();
    bool SdReady();
#ifdef XC3FSR_DEBUG
    // Reference 23.3
    void Start(bool enabled);
    void Print(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
    // Reference 23.4
    void PrintBlock(const char* text, size_t length);
#endif
}
#ifdef XC3FSR_DEBUG
#define XLOG(...) xlog::Print(__VA_ARGS__)
#else
// Reference 23.5
#define XLOG(...) ((void)0)
#endif
