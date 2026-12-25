#pragma once
// Reference 10.1
#include "debug.hpp"
#include <cstddef>
#include <cstdint>
#include "nvn/nvn.h"
#include "FidelityFX/host/ffx_interface.h"

namespace fg::backend {
    // Reference 10.2
    bool Init(void* textureMemory, size_t textureBytes, void* dataMemory, size_t dataBytes, void* codeMemory, void* controlMemory);
    size_t ShaderCodeBytes();
    size_t ShaderControlBytes();
    void GetInterface(FfxInterface* out);
    // Reference 10.3
    void SetCommandBuffer(NVNcommandBuffer* cmd);
    void SetHalfTime(bool half);                           // Reference 10.4
    void BeginFrame();                                    // Reference 10.5
    // Reference 10.6
    FfxResource Texture(const NVNtexture* texture, FfxSurfaceFormat format, bool uav, const wchar_t* name);
    FfxSurfaceFormat FormatOf(int nvnFormat);              // Reference 10.7
    size_t TextureBytesUsed();
    void* DataMemory(size_t bytes, size_t align, NVNbufferAddress* gpu);   // Reference 10.8
    const NVNtexture* TextureOf(FfxResourceInternal r);   // Reference 10.9
    // Reference 10.11
    bool RegisterTexture(const NVNtexture* t, int* texId, int* imgId);
    void BindPools(NVNcommandBuffer* cmd);
    int LinearSampler();
#ifdef XC3FSR_DEBUG
    constexpr size_t PROBE_BYTES = 1024;
    int ProbeRecord(NVNcommandBuffer* cmd, NVNbufferAddress gpu, int max);   // Reference 10.10
    void ProbeLog(const uint8_t* cpu, int count);
#endif
}
