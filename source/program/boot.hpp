#pragma once
// Reference 2.1
#include <cstddef>

namespace boot {
    void Install();                                        // Reference 2.2
    void* GameHeap(size_t bytes, size_t align = 0x1000);   // Reference 2.3
}
