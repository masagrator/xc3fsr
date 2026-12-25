#pragma once
// Reference 27.1
#include <cstdint>
#include "nvn/nvn.h"

namespace menu {
    void Init();                                   // Reference 27.2
    // Reference 27.3
    size_t GpuBytes();
    void SetGpuMemory(void* memory);               // Reference 27.4
    bool Visible();
    // Reference 27.5
    uint64_t RawHeld();
    // Reference 27.6
    void OnWindowTextures(int count, NVNtexture* const* textures);
    void OnPresent(NVNqueue* queue, NVNwindow* window, int index);
    // Reference 27.7
    int DrawnRects(NVNcopyRegion* out, int max);
}
