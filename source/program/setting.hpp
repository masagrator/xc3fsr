#pragma once

#include "common.hpp"

#define EXL_MODULE_NAME "xc3fsr"

#ifdef XC3FSR_DEBUG   // Reference 36.1
#define EXL_DEBUG
#endif
#define EXL_USE_FAKEHEAP

// Reference 36.2

namespace exl::setting {
    // Reference 36.3
    constexpr size_t HeapSize = 0x80000;

    // Reference 36.4
    constexpr size_t JitSize = 0x8000;   // Reference 36.5

    // Reference 36.6
    constexpr size_t InlinePoolSize = 0x2000;

    // Reference 36.7
    constexpr size_t LogBufferSize = 512;

    // Reference 36.8
    static_assert(ALIGN_UP(JitSize, PAGE_SIZE) == JitSize, "");
    static_assert(ALIGN_UP(InlinePoolSize, PAGE_SIZE) == InlinePoolSize, "");
}
