#include "fg_backend.hpp"
#include <bit>
#include <cstring>
#include <cwchar>
#include "fg_passes.hpp"
#include "fg_shaders_manifest.hpp"
#include "shader_names.hpp"
#include "fsr.hpp"
#include "nvnhook.hpp"
#include "log.hpp"
#include "debug.hpp"

// Reference 9.1
static_assert(fg::kFgScratchPerWarp == 0, "a frame generation shader needs scratch memory: remove its CRS / spill");

namespace fg::backend {
    using nvnhook::nvn;

    namespace {
        constexpr int MAX_RES = 96;           // Reference 9.2
        constexpr int MAX_MIPS = 13;
        constexpr int DESCRIPTORS = 640;      // Reference 9.3
        constexpr int CB_SLOTS = 3;           // Reference 9.4
        constexpr size_t CB_SLOT_BYTES = 64 * 1024, CB_ALIGN = 256;
        constexpr int MAX_UPLOADS = 8;

        struct Res {
            bool used, buffer, external;
            FfxResourceDescription desc;
            NVNtexture tex;                   // Reference 9.5
            const NVNtexture* ext;            // Reference 9.6
            uint64_t extAddress;              // Reference 9.7
            NVNbufferAddress addr;            // Reference 9.8
            size_t bytes;
            int texId, imgId[MAX_MIPS];
            NVNtextureView views[MAX_MIPS];
            int levels;
            char name[48];                    // Reference 9.9
        };

        Res res[MAX_RES];
        int resCount = 1;                     // Reference 9.10
        NVNmemoryPool texPool, dataPool;
        uint8_t* dataCpu = nullptr;
        NVNbufferAddress dataGpu = 0;
        size_t texUsed = 0, texCap = 0, dataUsed = 0, dataCap = 0;
        NVNtexturePool texturePool;
        NVNsamplerPool samplerPool;
        NVNsampler linearClamp;
        int reservedTex = 0, reservedSmp = 0, nextDesc = 0;
        size_t cbBase = 0, cbUsed = 0;
        int cbSlot = 0;
        NVNprogram programs[FGP_COUNT];
        NVNcommandBuffer* cmd = nullptr;
        struct Upload { int res; NVNbufferAddress src; size_t bytes; };
        Upload uploads[MAX_UPLOADS];
        int uploadCount = 0;
        uint32_t effectContexts = 0;
#ifdef XC3FSR_DEBUG
#include "debug/fg_backend_debug_state.inc"
#endif
        uint32_t framesBegun = 0;

        void* DataAlloc(size_t bytes, size_t align, NVNbufferAddress* gpu) {
            dataUsed = (dataUsed + align - 1) & ~(align - 1);
            if (dataUsed + bytes > dataCap) { XLOG("fg: data memory full (0x%lx wanted)\n", (unsigned long)bytes); return nullptr; }
            void* p = dataCpu + dataUsed;
            if (gpu) *gpu = dataGpu + dataUsed;
            dataUsed += bytes;
            return p;
        }

        int Bpp(FfxSurfaceFormat f) {
            switch (f) {
            case FFX_SURFACE_FORMAT_R32G32B32A32_TYPELESS: case FFX_SURFACE_FORMAT_R32G32B32A32_FLOAT: case FFX_SURFACE_FORMAT_R32G32B32A32_UINT: return 16;
            case FFX_SURFACE_FORMAT_R16G16B16A16_TYPELESS: case FFX_SURFACE_FORMAT_R16G16B16A16_FLOAT: case FFX_SURFACE_FORMAT_R32G32_TYPELESS:
            case FFX_SURFACE_FORMAT_R32G32_FLOAT: return 8;
            case FFX_SURFACE_FORMAT_R16_TYPELESS: case FFX_SURFACE_FORMAT_R16_FLOAT: case FFX_SURFACE_FORMAT_R16_UINT: case FFX_SURFACE_FORMAT_R16_UNORM:
            case FFX_SURFACE_FORMAT_R16_SNORM: case FFX_SURFACE_FORMAT_R8G8_TYPELESS: case FFX_SURFACE_FORMAT_R8G8_UNORM: case FFX_SURFACE_FORMAT_R8G8_UINT: return 2;
            case FFX_SURFACE_FORMAT_R8_UINT: case FFX_SURFACE_FORMAT_R8_TYPELESS: case FFX_SURFACE_FORMAT_R8_UNORM: return 1;
            default: return 4;
            }
        }

        NVNformat NvnFormat(FfxSurfaceFormat f) {
            switch (f) {
            case FFX_SURFACE_FORMAT_R32G32B32A32_TYPELESS: case FFX_SURFACE_FORMAT_R32G32B32A32_FLOAT: return NVN_FORMAT_RGBA32F;
            case FFX_SURFACE_FORMAT_R32G32B32A32_UINT: return NVN_FORMAT_RGBA32UI;
            case FFX_SURFACE_FORMAT_R16G16B16A16_TYPELESS: case FFX_SURFACE_FORMAT_R16G16B16A16_FLOAT: return NVN_FORMAT_RGBA16F;
            case FFX_SURFACE_FORMAT_R32G32_TYPELESS: case FFX_SURFACE_FORMAT_R32G32_FLOAT: return NVN_FORMAT_RG32F;
            case FFX_SURFACE_FORMAT_R8_UINT: return NVN_FORMAT_R8UI;
            case FFX_SURFACE_FORMAT_R32_TYPELESS: case FFX_SURFACE_FORMAT_R32_UINT: return NVN_FORMAT_R32UI;
            case FFX_SURFACE_FORMAT_R32_FLOAT: return NVN_FORMAT_R32F;
            case FFX_SURFACE_FORMAT_R8G8B8A8_TYPELESS: case FFX_SURFACE_FORMAT_R8G8B8A8_UNORM: return NVN_FORMAT_RGBA8;
            case FFX_SURFACE_FORMAT_R8G8B8A8_SNORM: return NVN_FORMAT_RGBA8SN;
            case FFX_SURFACE_FORMAT_R8G8B8A8_SRGB: return NVN_FORMAT_RGBA8_SRGB;
            case FFX_SURFACE_FORMAT_B8G8R8A8_TYPELESS: case FFX_SURFACE_FORMAT_B8G8R8A8_UNORM: return NVN_FORMAT_BGRA8;
            case FFX_SURFACE_FORMAT_B8G8R8A8_SRGB: return NVN_FORMAT_BGRA8_SRGB;
            case FFX_SURFACE_FORMAT_R11G11B10_FLOAT: return NVN_FORMAT_R11G11B10F;
            case FFX_SURFACE_FORMAT_R10G10B10A2_TYPELESS: case FFX_SURFACE_FORMAT_R10G10B10A2_UNORM: return NVN_FORMAT_RGB10A2;
            case FFX_SURFACE_FORMAT_R16G16_TYPELESS: case FFX_SURFACE_FORMAT_R16G16_FLOAT: return NVN_FORMAT_RG16F;
            case FFX_SURFACE_FORMAT_R16G16_UINT: return NVN_FORMAT_RG16UI;
            case FFX_SURFACE_FORMAT_R16G16_SINT: return NVN_FORMAT_RG16I;
            case FFX_SURFACE_FORMAT_R16_TYPELESS: case FFX_SURFACE_FORMAT_R16_FLOAT: return NVN_FORMAT_R16F;
            case FFX_SURFACE_FORMAT_R16_UINT: return NVN_FORMAT_R16UI;
            case FFX_SURFACE_FORMAT_R16_UNORM: return NVN_FORMAT_R16;
            case FFX_SURFACE_FORMAT_R16_SNORM: return NVN_FORMAT_R16SN;
            case FFX_SURFACE_FORMAT_R8_TYPELESS: case FFX_SURFACE_FORMAT_R8_UNORM: return NVN_FORMAT_R8;
            case FFX_SURFACE_FORMAT_R8G8_TYPELESS: case FFX_SURFACE_FORMAT_R8G8_UNORM: return NVN_FORMAT_RG8;
            case FFX_SURFACE_FORMAT_R8G8_UINT: return NVN_FORMAT_RG8UI;
            case FFX_SURFACE_FORMAT_R9G9B9E5_SHAREDEXP: return NVN_FORMAT_RGB9E5F;
            default: return NVN_FORMAT_NONE;
            }
        }

        // Reference 9.11
        bool IntegerFormat(FfxSurfaceFormat f) {
            switch (f) {
            case FFX_SURFACE_FORMAT_R32G32B32A32_UINT: case FFX_SURFACE_FORMAT_R8_UINT: case FFX_SURFACE_FORMAT_R32_UINT:
            case FFX_SURFACE_FORMAT_R32_TYPELESS: case FFX_SURFACE_FORMAT_R16G16_UINT: case FFX_SURFACE_FORMAT_R16G16_SINT:
            case FFX_SURFACE_FORMAT_R16_UINT: case FFX_SURFACE_FORMAT_R8G8_UINT: return true;
            default: return false;
            }
        }

        int FullLevels(int w, int h) { int l = 1; while (w > 1 || h > 1) { w = w > 1 ? w / 2 : 1; h = h > 1 ? h / 2 : 1; l++; } return l; }

        int NewDescriptor() {
            if (nextDesc >= DESCRIPTORS) { XLOG("fg: texture descriptors full\n"); return -1; }
            return reservedTex + nextDesc++;
        }

        // Reference 9.12
        bool Describe(Res& r, const NVNtexture* t) {
            if (r.texId < 0) r.texId = NewDescriptor();
            if (r.texId < 0) return false;
            nvn.TexturePoolRegisterTexture(&texturePool, r.texId, t, nullptr);
            const int imageMips = r.levels < MAX_MIPS ? r.levels : MAX_MIPS;
            const bool image = (nvn.TextureGetFlags(t) & NVN_TEXTURE_FLAGS_IMAGE) != 0;
            for (int m = 0; image && m < imageMips; m++) {
                if (r.imgId[m] < 0) r.imgId[m] = NewDescriptor();
                if (r.imgId[m] < 0) return false;
                nvn.TextureViewSetDefaults(&r.views[m]);
                nvn.TextureViewSetLevels(&r.views[m], m, 1);
                nvn.TexturePoolRegisterImage(&texturePool, r.imgId[m], t, &r.views[m]);
            }
            return true;
        }

        const NVNtexture* Tex(const Res& r) { return r.external ? r.ext : &r.tex; }

        Res* Get(FfxResourceInternal i) { return (i.internalIndex >= 0 && i.internalIndex < resCount && res[i.internalIndex].used) ? &res[i.internalIndex] : nullptr; }

        void Barrier() {
            nvn.CommandBufferBarrier(cmd, NVN_BARRIER_ORDER_PRIMITIVES_BIT | NVN_BARRIER_ORDER_FRAGMENTS_BIT |
                                          NVN_BARRIER_INVALIDATE_TEXTURE_BIT | NVN_BARRIER_INVALIDATE_SHADER_BIT);
        }

        void FlushUploads() {
            for (int i = 0; i < uploadCount; i++) {
                Res& r = res[uploads[i].res];
                if (r.buffer) { nvn.CommandBufferCopyBufferToBuffer(cmd, uploads[i].src, r.addr, uploads[i].bytes, 0); continue; }
                const NVNcopyRegion region{0, 0, 0, (int)r.desc.width, (int)(r.desc.height ? r.desc.height : 1), 1};
                nvn.CommandBufferCopyBufferToTexture(cmd, uploads[i].src, &r.tex, nullptr, &region, 0);
            }
            if (uploadCount) Barrier();
            uploadCount = 0;
        }

        // Reference 9.13
        FfxVersionNumber GetSDKVersion(FfxInterface*) { return FFX_SDK_MAKE_VERSION(1, 1, 4); }

        FfxErrorCode GetEffectGpuMemoryUsage(FfxInterface*, FfxUInt32, FfxEffectMemoryUsage* out) {
            if (out) { out->totalUsageInBytes = texUsed; out->aliasableUsageInBytes = 0; }
            return FFX_OK;
        }

        FfxErrorCode CreateBackendContext(FfxInterface*, FfxEffect, FfxEffectBindlessConfig*, FfxUInt32* id) {
            *id = effectContexts++;
            return FFX_OK;
        }

        FfxErrorCode GetDeviceCapabilities(FfxInterface*, FfxDeviceCapabilities* c) {
            memset(c, 0, sizeof(*c));
            c->maximumSupportedShaderModel = FFX_SHADER_MODEL_5_1;
            c->waveLaneCountMin = c->waveLaneCountMax = 32;   // Reference 9.14
            return FFX_OK;
        }

        FfxErrorCode DestroyBackendContext(FfxInterface*, FfxUInt32) { return FFX_OK; }

        FfxErrorCode CreateResource(FfxInterface*, const FfxCreateResourceDescription* in, FfxUInt32, FfxResourceInternal* out) {
            if (resCount >= MAX_RES) { XLOG("fg: resources full\n"); return FFX_ERROR_OUT_OF_MEMORY; }
            const int index = resCount;
            Res& r = res[index];
            memset(&r, 0, sizeof(r));
            r.texId = -1;
            for (int& id : r.imgId) id = -1;
            r.desc = in->resourceDescription;
            const FfxResourceInitData& init = in->initData;
            if (r.desc.type == FFX_RESOURCE_TYPE_BUFFER) {
                r.buffer = true;
                r.bytes = r.desc.size ? r.desc.size : 4;
                void* p = DataAlloc(r.bytes, 256, &r.addr);
                if (!p) return FFX_ERROR_OUT_OF_MEMORY;
                if (init.type == FFX_RESOURCE_INIT_DATA_TYPE_BUFFER && init.buffer) memcpy(p, init.buffer, init.size < r.bytes ? init.size : r.bytes);
                else memset(p, init.type == FFX_RESOURCE_INIT_DATA_TYPE_VALUE ? init.value : 0, r.bytes);
            } else {
                const int w = (int)r.desc.width, h = r.desc.height ? (int)r.desc.height : 1;
                const NVNformat format = NvnFormat(r.desc.format);
                if (format == NVN_FORMAT_NONE) { XLOG("fg: format %d not handled\n", (int)r.desc.format); return FFX_ERROR_INVALID_ENUM; }
                r.levels = r.desc.mipCount ? (int)r.desc.mipCount : FullLevels(w, h);
                r.desc.mipCount = r.levels;
                NVNtextureBuilder b;
                nvn.TextureBuilderSetDefaults(&b);
                nvn.TextureBuilderSetDevice(&b, nvnhook::Device());
                nvn.TextureBuilderSetFlags(&b, NVN_TEXTURE_FLAGS_IMAGE);
                nvn.TextureBuilderSetTarget(&b, NVN_TEXTURE_TARGET_2D);
                nvn.TextureBuilderSetFormat(&b, format);
                nvn.TextureBuilderSetSize2D(&b, w, h);
                nvn.TextureBuilderSetLevels(&b, r.levels);
                size_t align = nvn.TextureBuilderGetStorageAlignment(&b);
                if (!align) align = 0x1000;
                const size_t bytes = nvn.TextureBuilderGetStorageSize(&b);
                texUsed = (texUsed + align - 1) & ~(align - 1);
                if (texUsed + bytes > texCap) {
                    XLOG("fg: texture memory full: %dx%d format %d needs 0x%lx, 0x%lx of 0x%lx used\n", w, h, (int)r.desc.format,
                         (unsigned long)bytes, (unsigned long)texUsed, (unsigned long)texCap);
                    return FFX_ERROR_OUT_OF_MEMORY;
                }
                nvn.TextureBuilderSetStorage(&b, &texPool, (ptrdiff_t)texUsed);
                char name[48] = "?";
                if (in->name) { int k = 0; for (; k < 47 && in->name[k]; k++) name[k] = (char)in->name[k]; name[k] = 0; }
                memcpy(r.name, name, sizeof(name));
                XLOG("fg: texture %-40s %4dx%-4d format %2d levels %2d %s: 0x%lx bytes at 0x%lx (align 0x%lx)\n", name, w, h, (int)r.desc.format, r.levels,
                     (r.desc.flags & FFX_RESOURCE_FLAGS_ALIASABLE) ? "aliasable" : "kept     ", (unsigned long)bytes, (unsigned long)texUsed, (unsigned long)align);
                texUsed += bytes;
                if (!nvn.TextureInitialize(&r.tex, &b)) { XLOG("fg: texture %dx%d failed\n", w, h); return FFX_ERROR_BACKEND_API_ERROR; }
                if (!Describe(r, &r.tex)) return FFX_ERROR_OUT_OF_MEMORY;
                if (init.type != FFX_RESOURCE_INIT_DATA_TYPE_UNINITIALIZED && uploadCount < MAX_UPLOADS) {
                    NVNbufferAddress src = 0;
                    const size_t n = init.size;
                    void* p = DataAlloc(n ? n : 4, 256, &src);
                    if (!p) return FFX_ERROR_OUT_OF_MEMORY;
                    if (init.type == FFX_RESOURCE_INIT_DATA_TYPE_BUFFER && init.buffer) memcpy(p, init.buffer, n);
                    else memset(p, init.value, n);
                    uploads[uploadCount++] = {index, src, n};
                }
            }
            r.used = true;
            resCount++;
            out->internalIndex = index;
            return FFX_OK;
        }

        FfxErrorCode RegisterResource(FfxInterface*, const FfxResource* in, FfxUInt32, FfxResourceInternal* out) {
            if (!in->resource) { out->internalIndex = 0; return FFX_OK; }   // Reference 9.15
            const NVNtexture* t = static_cast<const NVNtexture*>(in->resource);
            int index = -1;
            for (int i = 1; i < resCount && index < 0; i++) if (res[i].used && res[i].external && res[i].ext == t) index = i;
            if (index < 0) {
                if (resCount >= MAX_RES) { XLOG("fg: resources full\n"); out->internalIndex = 0; return FFX_ERROR_OUT_OF_MEMORY; }
                index = resCount++;
                Res& n = res[index];
                memset(&n, 0, sizeof(n));
                n.texId = -1;
                for (int& id : n.imgId) id = -1;
                n.used = n.external = true;
                n.ext = t;
            }
            Res& r = res[index];
            const uint64_t address = nvn.TextureGetTextureAddress(t);
            const int w = nvn.TextureGetWidth(t), h = nvn.TextureGetHeight(t);
            // Reference 9.16
            if (r.extAddress != address || (int)r.desc.width != w || (int)r.desc.height != h || r.desc.format != in->description.format) {
                r.desc = in->description;
                r.desc.width = w; r.desc.height = h;
                r.levels = nvn.TextureGetLevels(t);
                r.desc.mipCount = r.levels;
                r.extAddress = address;
                if (!Describe(r, t)) { out->internalIndex = 0; return FFX_ERROR_OUT_OF_MEMORY; }
            }
            out->internalIndex = index;
            return FFX_OK;
        }

        FfxResource GetResource(FfxInterface*, FfxResourceInternal i) {
            FfxResource out{};
            if (Res* r = Get(i)) {
                out.resource = r->buffer ? nullptr : const_cast<NVNtexture*>(Tex(*r));
                out.description = r->desc;
                out.state = FFX_RESOURCE_STATE_UNORDERED_ACCESS;
            }
            return out;
        }

        FfxErrorCode UnregisterResources(FfxInterface*, FfxCommandList, FfxUInt32) { return FFX_OK; }   // Reference 9.17

        FfxResourceDescription GetResourceDescription(FfxInterface*, FfxResourceInternal i) {
            if (Res* r = Get(i)) return r->desc;
            return FfxResourceDescription{};
        }

        FfxErrorCode DestroyResource(FfxInterface*, FfxResourceInternal, FfxUInt32) { return FFX_OK; }   // Reference 9.18

        FfxErrorCode StageConstantBufferData(FfxInterface*, void* data, FfxUInt32 size, FfxConstantBuffer* cb) {
            if (!data || !cb) return FFX_ERROR_INVALID_POINTER;
            const size_t n = (size + CB_ALIGN - 1) & ~(CB_ALIGN - 1);
            if (cbUsed + n > CB_SLOT_BYTES) {   // Reference 9.19
                XLOG("fg: constants of one frame over 0x%lx bytes: frame generation off\n", (unsigned long)CB_SLOT_BYTES);
                return FFX_ERROR_OUT_OF_MEMORY;
            }
            uint8_t* dst = dataCpu + cbBase + (size_t)cbSlot * CB_SLOT_BYTES + cbUsed;
            memcpy(dst, data, size);
            cbUsed += n;
            cb->data = reinterpret_cast<uint32_t*>(dst);
            cb->num32BitEntries = size / 4;
            return FFX_OK;
        }

        // Reference 9.20
        int FindPass(FfxEffect effect, FfxPass pass, int part) {
            const FgEffect e = effect == FFX_EFFECT_OPTICALFLOW ? FG_OPTICALFLOW : FG_FRAMEINTERPOLATION;
            for (int p = 0; p < FGP_COUNT; p++)
                if (!kFgPasses[p].half && kFgPasses[p].effect == e && kFgPasses[p].ffxPass == (uint32_t)pass && kFgPasses[p].part == part) return p;
            return -1;
        }

        // Reference 9.21
        int HalfVariant(int p) {
            for (int q = 0; q < FGP_COUNT; q++)
                if (kFgPasses[q].half && kFgPasses[q].effect == kFgPasses[p].effect && kFgPasses[q].ffxPass == kFgPasses[p].ffxPass &&
                    kFgPasses[q].part == kFgPasses[p].part) return q;
            return -1;
        }
        bool halfTime = false;   // Reference 9.22

        // Reference 9.23
        const char* Narrow(const wchar_t* w) {
            static char buf[64];
            int i = 0;
            for (; w[i] && i < 63; i++) buf[i] = (char)w[i];
            buf[i] = 0;
            return buf;
        }

        void Widen(const char* s, wchar_t* d) { int i = 0; for (; s[i] && i < FFX_RESOURCE_NAME_SIZE - 1; i++) d[i] = (wchar_t)s[i]; d[i] = 0; }

        bool SameName(const wchar_t* w, const char* s) { while (*w && *s) { if (*w != (wchar_t)*s) return false; w++; s++; } return *w == 0 && *s == 0; }

        void AddBinding(FfxResourceBinding* list, uint32_t* count, uint32_t max, const char* name, uint32_t slot, int part) {
            for (uint32_t i = 0; i < *count; i++)
                if (SameName(list[i].name, name)) { (part == 2 ? list[i].arrayIndex : list[i].slotIndex) = slot; return; }
            if (*count >= max) return;
            FfxResourceBinding& b = list[(*count)++];
            b.slotIndex = part == 2 ? 0xFF : slot;
            b.arrayIndex = part == 2 ? slot : 0xFF;
            b.resourceIdentifier = 0;
            Widen(name, b.name);
        }

        FfxErrorCode CreatePipeline(FfxInterface*, FfxEffect effect, FfxPass pass, uint32_t, const FfxPipelineDescription*, FfxUInt32, FfxPipelineState* out) {
            memset(out, 0, sizeof(*out));
            const int whole = FindPass(effect, pass, 0), p1 = FindPass(effect, pass, 1), p2 = FindPass(effect, pass, 2);
            const int first = whole >= 0 ? whole : p1;
            // Reference 9.24
            if (first < 0 && !XC3FSR_DEBUG_BUILD && effect == FFX_EFFECT_FRAMEINTERPOLATION && pass == FFX_FRAMEINTERPOLATION_PASS_DEBUG_VIEW) return FFX_OK;
            if (first < 0) { XLOG("fg: no shader for effect %d pass %d\n", (int)effect, (int)pass); return FFX_ERROR_INVALID_ARGUMENT; }
            out->passId = pass;
            out->pipeline = reinterpret_cast<FfxPipeline>((intptr_t)(first + 1));
            const int parts[2] = {first, whole >= 0 ? -1 : p2};
            for (int k = 0; k < 2; k++) {
                if (parts[k] < 0) continue;
                const int part = k == 0 ? (whole >= 0 ? 0 : 1) : 2;
                const FgPassInfo& info = kFgPasses[parts[k]];
                for (int i = 0; i < info.count; i++) {
                    const FgBind& b = info.binds[i];
                    switch (b.kind) {
                    case FG_SRV_TEX: AddBinding(out->srvTextureBindings, &out->srvTextureCount, FFX_MAX_NUM_SRVS, b.name, b.slot, part); break;
                    case FG_UAV_TEX: AddBinding(out->uavTextureBindings, &out->uavTextureCount, FFX_MAX_NUM_UAVS, b.name, b.slot, part); break;
                    case FG_SRV_BUF: AddBinding(out->srvBufferBindings, &out->srvBufferCount, FFX_MAX_NUM_SRVS, b.name, b.slot, part); break;
                    case FG_UAV_BUF: AddBinding(out->uavBufferBindings, &out->uavBufferCount, FFX_MAX_NUM_UAVS, b.name, b.slot, part); break;
                    case FG_CB: AddBinding(out->constantBufferBindings, &out->constCount, FFX_MAX_NUM_CONST_BUFFERS, b.name, b.slot, part); break;
                    }
                }
            }
            return FFX_OK;
        }

        FfxErrorCode DestroyPipeline(FfxInterface*, FfxPipelineState*, FfxUInt32) { return FFX_OK; }

        // Reference 9.47
        constexpr int FG_STRIPS = 16;
        XDBG(int StripOverride(int n);)
        int StripWidth(int pass, uint32_t gx, uint32_t gz) {
            if (gz != 1) return 0;
            switch (pass) {
                case FGP_FRAMEINTERPOLATION_SETUP_PASS: case FGP_FRAMEINTERPOLATION_RECONSTRUCT_AND_DILATE_PASS:
                case FGP_FRAMEINTERPOLATION_RECONSTRUCT_PREVIOUS_DEPTH_PASS: case FGP_FRAMEINTERPOLATION_RECONSTRUCT_PREVIOUS_DEPTH_PASS_T2:
                case FGP_FRAMEINTERPOLATION_GAME_MOTION_VECTOR_FIELD_PASS: case FGP_FRAMEINTERPOLATION_GAME_MOTION_VECTOR_FIELD_PASS_T2:
                case FGP_FRAMEINTERPOLATION_OPTICAL_FLOW_VECTOR_FIELD_PASS: case FGP_FRAMEINTERPOLATION_OPTICAL_FLOW_VECTOR_FIELD_PASS_T2:
                case FGP_FRAMEINTERPOLATION_DISOCCLUSION_MASK_PASS: case FGP_FRAMEINTERPOLATION_DISOCCLUSION_MASK_PASS_T2:
                case FGP_FRAMEINTERPOLATION_INPAINTING_PASS: case FGP_FRAMEINTERPOLATION_PASS: case FGP_FRAMEINTERPOLATION_PASS_T2:
                case FGP_OPTICALFLOW_PREPARE_LUMA_PASS: case FGP_OPTICALFLOW_COMPUTE_OPTICAL_FLOW_ADVANCED_PASS_V5:
                case FGP_OPTICALFLOW_FILTER_OPTICAL_FLOW_PASS_V5:
                    break;
                default:
                    return 0;
            }
            int n = FG_STRIPS;
            XDBG(n = StripOverride(n);)
            for (int d = 0; n > 0 && d <= n / 4; d++) {
                if (n - d > 0 && gx % (uint32_t)(n - d) == 0) return n - d;
                if (gx % (uint32_t)(n + d) == 0) return n + d;
            }
            return 0;
        }

        // Reference 9.25
        void RecordPart(const FfxComputeJobDescription& j, int pass, int part, uint32_t gx, uint32_t gy, uint32_t gz);
#ifdef XC3FSR_DEBUG
#include "debug/fg_backend_debug.inc"
#endif
        void RecordPart(const FfxComputeJobDescription& j, int pass, int part, uint32_t gx, uint32_t gy, uint32_t gz) {
            const FfxPipelineState& p = j.pipeline;
            auto slotOf = [&](const FfxResourceBinding& b) { return part == 2 ? b.arrayIndex : b.slotIndex; };
            nvn.CommandBufferBindProgram(cmd, &programs[pass], NVN_SHADER_STAGE_COMPUTE_BIT);
            XDBG(const bool logBindings = fsr::Settings().log && framesBegun <= 2;)   // Reference 9.26
            const int sampler = reservedSmp;   // Reference 9.27
            for (uint32_t i = 0; i < p.srvTextureCount; i++) {
                const uint32_t slot = slotOf(p.srvTextureBindings[i]);
                if (slot == 0xFF) continue;
                const Res* r = Get(j.srvTextures[i].resource);
                const bool missing = !r || r->texId < 0;
                XDBG(if (missing || (logBindings && r == &res[0]))   // Reference 9.28
                    XLOG("fg: %s: texture %s (slot %u): %s\n", FgPassName(pass), Narrow(p.srvTextureBindings[i].name), slot,
                         missing ? "MISSING, the null texture bound instead" : "the null resource");
                else if (logBindings)
                    XLOG("fg: %s: texture %s (slot %u): %ux%u id %d\n", FgPassName(pass), Narrow(p.srvTextureBindings[i].name), slot,
                         r->desc.width, r->desc.height, r->texId);)
                // Reference 9.29
                nvn.CommandBufferBindTexture(cmd, NVN_SHADER_STAGE_COMPUTE, slot,
                                             nvn.DeviceGetTextureHandle(nvnhook::Device(), missing ? res[0].texId : r->texId, sampler));
            }
            for (uint32_t i = 0; i < p.uavTextureCount; i++) {
                const uint32_t slot = slotOf(p.uavTextureBindings[i]);
                if (slot == 0xFF) continue;
                const Res* r = Get(j.uavTextures[i].resource);
                int id = -1, mip = 0;
                if (r) {
                    // Reference 9.30
                    const int last = (r->levels < MAX_MIPS ? r->levels : MAX_MIPS) - 1;
                    mip = (int)j.uavTextures[i].mip > last ? last : (int)j.uavTextures[i].mip;
                    XDBG(if (part == 2 && fsr::Settings().fgP2Test == 1 && mip > 5) mip = 5;)   // Reference 9.31
                    if (mip >= 0) id = r->imgId[mip];
                }
                XDBG(if (id < 0 || (logBindings && r == &res[0]))   // Reference 9.32
                    XLOG("fg: %s: image %s (slot %u) mip %d: %s\n", FgPassName(pass), Narrow(p.uavTextureBindings[i].name), slot, mip,
                         id < 0 ? (r ? "NO IMAGE of that mip, the null image bound instead" : "MISSING, the null image bound instead") : "the null resource");
                else if (logBindings)
                    XLOG("fg: %s: image %s (slot %u) mip %d: %ux%u id %d\n", FgPassName(pass), Narrow(p.uavTextureBindings[i].name), slot, mip,
                         r->desc.width, r->desc.height, id);)
                nvn.CommandBufferBindImage(cmd, NVN_SHADER_STAGE_COMPUTE, slot, nvn.DeviceGetImageHandle(nvnhook::Device(), id < 0 ? res[0].imgId[0] : id));
            }
            for (uint32_t i = 0; i < p.uavBufferCount; i++) {
                const uint32_t slot = slotOf(p.uavBufferBindings[i]);
                const Res* r = Get(j.uavBuffers[i].resource);
                XDBG(if (slot != 0xFF && (!r || !r->buffer)) XLOG("fg: %s: storage buffer %s (slot %u) MISSING\n", FgPassName(pass), Narrow(p.uavBufferBindings[i].name), slot);)
                if (slot == 0xFF || !r || !r->buffer) continue;
                nvn.CommandBufferBindStorageBuffer(cmd, NVN_SHADER_STAGE_COMPUTE, slot, r->addr + j.uavBuffers[i].offset, r->bytes - j.uavBuffers[i].offset);
            }
            for (uint32_t i = 0; i < p.srvBufferCount; i++) {
                const uint32_t slot = slotOf(p.srvBufferBindings[i]);
                const Res* r = Get(j.srvBuffers[i].resource);
                XDBG(if (slot != 0xFF && (!r || !r->buffer)) XLOG("fg: %s: buffer %s (slot %u) MISSING\n", FgPassName(pass), Narrow(p.srvBufferBindings[i].name), slot);)
                if (slot == 0xFF || !r || !r->buffer) continue;
                nvn.CommandBufferBindStorageBuffer(cmd, NVN_SHADER_STAGE_COMPUTE, slot, r->addr + j.srvBuffers[i].offset, r->bytes - j.srvBuffers[i].offset);
            }
            for (uint32_t i = 0; i < p.constCount; i++) {
                const uint32_t slot = slotOf(p.constantBufferBindings[i]);
                const FfxConstantBuffer& cb = j.cbs[i];
                if (slot != 0xFF && !cb.data) XLOG("fg: %s: constants %s (slot %u) MISSING\n", FgPassName(pass), Narrow(p.constantBufferBindings[i].name), slot);
                if (slot == 0xFF || !cb.data) continue;
                const NVNbufferAddress a = dataGpu + (NVNbufferAddress)(reinterpret_cast<const uint8_t*>(cb.data) - dataCpu);
                nvn.CommandBufferBindUniformBuffer(cmd, NVN_SHADER_STAGE_COMPUTE, slot, a, ((size_t)cb.num32BitEntries * 4 + CB_ALIGN - 1) & ~(CB_ALIGN - 1));
            }
            if (const int w = gx && gy ? StripWidth(pass, gx, gz) : 0; w > 0) nvn.CommandBufferDispatchCompute(cmd, w, gy, gx / w);   // Reference 9.48
            else nvn.CommandBufferDispatchCompute(cmd, gx ? gx : 1, gy ? gy : 1, gz ? gz : 1);
            Barrier();
        }

        // Reference 9.33
        void RecordJob(const FfxComputeJobDescription& j, int pass, int part, uint32_t gx, uint32_t gy, uint32_t gz) {
            XDBG(int n = computeJobs++; const bool profile = DebugJobBefore(pass, part, n, gx, gy, gz); if (n < 0) return;)
            RecordPart(j, pass, part, gx, gy, gz);
            XDBG(DebugJobAfter(pass, n, profile, gx, gy);)
        }

        void RecordCompute(const FfxComputeJobDescription& j) {
            int pass = (int)(intptr_t)j.pipeline.pipeline - 1;
            if (pass < 0 || pass >= FGP_COUNT) return;
            // Reference 9.34
            if (halfTime) {
                static int half[FGP_COUNT];
                static bool mapped = false;
                if (!mapped) { for (int p = 0; p < FGP_COUNT; p++) half[p] = HalfVariant(p); mapped = true; }
                if (half[pass] >= 0) pass = half[pass];
            }
            const FgPassInfo& info = kFgPasses[pass];
            RecordJob(j, pass, info.part, j.dimensions[0], j.dimensions[1], j.dimensions[2]);
            if (info.part == 1 && pass + 1 < FGP_COUNT && kFgPasses[pass + 1].part == 2)   // Reference 9.35
                RecordJob(j, pass + 1, 2, 1, 1, j.dimensions[2]);
        }

        void RecordClear(const FfxClearFloatJobDescription& c) {
            Res* r = Get(c.target);
            if (!r) return;
            if (r->buffer) {
                nvn.CommandBufferClearBuffer(cmd, r->addr, r->bytes & ~(size_t)3, std::bit_cast<uint32_t>(c.color[0]));
                Barrier();
                return;
            }
            const NVNtexture* t = Tex(*r);
            const bool integer = IntegerFormat(r->desc.format);
            for (int m = 0; m < r->levels && m < MAX_MIPS; m++) {
                const int w = ((int)r->desc.width >> m) > 0 ? ((int)r->desc.width >> m) : 1;
                const int h = ((int)(r->desc.height ? r->desc.height : 1) >> m) > 0 ? ((int)(r->desc.height ? r->desc.height : 1) >> m) : 1;
                const NVNcopyRegion region{0, 0, 0, w, h, 1};
                NVNtextureView view;
                nvn.TextureViewSetDefaults(&view);
                nvn.TextureViewSetLevels(&view, m, 1);
                if (integer) {
                    uint32_t bits[4];
                    memcpy(bits, c.color, sizeof(bits));
                    nvn.CommandBufferClearTextureui(cmd, t, &view, &region, bits, 0xF);
                } else {
                    nvn.CommandBufferClearTexture(cmd, t, &view, &region, c.color, 0xF);
                }
            }
            Barrier();
        }

        void RecordCopy(const FfxCopyJobDescription& c) {
            Res* s = Get(c.src);
            Res* d = Get(c.dst);
            if (!s || !d) return;
            if (s->buffer && d->buffer) {
                const size_t n = c.size ? c.size : (s->bytes < d->bytes ? s->bytes : d->bytes);
                nvn.CommandBufferCopyBufferToBuffer(cmd, s->addr + c.srcOffset, d->addr + c.dstOffset, n, 0);
            } else if (!s->buffer && !d->buffer) {
                const int w = (int)(s->desc.width < d->desc.width ? s->desc.width : d->desc.width);
                const int sh = s->desc.height ? (int)s->desc.height : 1, dh = d->desc.height ? (int)d->desc.height : 1;
                const NVNcopyRegion region{0, 0, 0, w, sh < dh ? sh : dh, 1};
                const int flags = NvnFormat(s->desc.format) == NvnFormat(d->desc.format) ? NVN_COPY_FLAGS_NONE : NVN_COPY_FLAGS_ENGINE_2D_BIT;
                nvn.CommandBufferCopyTextureToTexture(cmd, Tex(*s), nullptr, &region, Tex(*d), nullptr, &region, flags);
            }
            Barrier();
        }

        FfxErrorCode ScheduleGpuJob(FfxInterface*, const FfxGpuJobDescription* job) {
            if (!cmd) return FFX_ERROR_INVALID_ARGUMENT;
            if (uploadCount) FlushUploads();
            switch (job->jobType) {
            case FFX_GPU_JOB_COMPUTE: RecordCompute(job->computeJobDescriptor); break;
            case FFX_GPU_JOB_CLEAR_FLOAT: RecordClear(job->clearJobDescriptor); break;
            case FFX_GPU_JOB_COPY: RecordCopy(job->copyJobDescriptor); break;
            case FFX_GPU_JOB_BARRIER: Barrier(); break;
            default: break;   // Reference 9.36
            }
            return FFX_OK;
        }

        FfxErrorCode ExecuteGpuJobs(FfxInterface*, FfxCommandList, FfxUInt32) { return FFX_OK; }   // Reference 9.37

        FfxErrorCode NotMapped(FfxInterface*, FfxResourceInternal, void**) { return FFX_ERROR_BACKEND_API_ERROR; }
        FfxErrorCode NotUnmapped(FfxInterface*, FfxResourceInternal) { return FFX_ERROR_BACKEND_API_ERROR; }
        FfxErrorCode NoStatic(FfxInterface*, const FfxStaticResourceDescription*, FfxUInt32) { return FFX_ERROR_BACKEND_API_ERROR; }

        // Reference 9.38
        bool LoadPrograms(uint8_t* code, size_t codeBytes, uint8_t* control) {
            static NVNmemoryPool pool;
            NVNmemoryPoolBuilder b;
            size_t at = 0, cat = 0, offsets[FGP_COUNT], controlOffsets[FGP_COUNT];
            bool loaded = true;
            for (int p = 0; p < FGP_COUNT; p++) {
                const fsr::ShaderFile& f = kFgShaderFiles[p];
                offsets[p] = at; controlOffsets[p] = cat;
                loaded = fsr::LoadShader(f.codeKey, code + at, f.codeBytes, f.codeCrc XDBG(, FgPassName(p), ".code.bin")) && loaded;
                loaded = fsr::LoadShader(f.controlKey, control + cat, f.controlBytes, f.controlCrc XDBG(, FgPassName(p), ".control.bin")) && loaded;
                at += ((size_t)f.codeBytes + 0xFF) & ~(size_t)0xFF;
                cat += ((size_t)f.controlBytes + 0xFF) & ~(size_t)0xFF;
            }
            if (!loaded) { XLOG("frame generation shaders missing or from another version: frame generation off\n"); return false; }
            nvn.MemoryPoolBuilderSetDefaults(&b);
            nvn.MemoryPoolBuilderSetDevice(&b, nvnhook::Device());
            nvn.MemoryPoolBuilderSetFlags(&b, NVN_MEMORY_POOL_FLAGS_CPU_UNCACHED | NVN_MEMORY_POOL_FLAGS_GPU_CACHED | NVN_MEMORY_POOL_FLAGS_SHADER_CODE);
            nvn.MemoryPoolBuilderSetStorage(&b, code, codeBytes);
            if (!nvn.MemoryPoolInitialize(&pool, &b)) { XLOG("fg: shader pool failed\n"); return false; }
            const NVNbufferAddress base = nvn.MemoryPoolGetBufferAddress(&pool);
            for (int p = 0; p < FGP_COUNT; p++) {
                NVNshaderData stage{base + offsets[p], control + controlOffsets[p]};
                if (!nvn.ProgramInitialize(&programs[p], nvnhook::Device()) || !nvn.ProgramSetShaders(&programs[p], 1, &stage)) {
                    XLOG("fg: program %s failed\n", FgPassName(p));
                    return false;
                }
            }
            return true;
        }
    }

    size_t ShaderCodeBytes() {
        size_t n = 0x400;   // Reference 9.39
        for (const fsr::ShaderFile& f : kFgShaderFiles) n += ((size_t)f.codeBytes + 0xFF) & ~(size_t)0xFF;
        return (n + 0xFFF) & ~(size_t)0xFFF;
    }

    size_t ShaderControlBytes() {
        size_t n = 0;
        for (const fsr::ShaderFile& f : kFgShaderFiles) n += ((size_t)f.controlBytes + 0xFF) & ~(size_t)0xFF;
        return n;
    }

    bool Init(void* textureMemory, size_t textureBytes, void* dataMemory, size_t dataBytes, void* codeMemory, void* controlMemory) {
        NVNdevice* device = nvnhook::Device();
        NVNmemoryPoolBuilder b;
        nvn.MemoryPoolBuilderSetDefaults(&b);
        nvn.MemoryPoolBuilderSetDevice(&b, device);
        nvn.MemoryPoolBuilderSetFlags(&b, NVN_MEMORY_POOL_FLAGS_CPU_NO_ACCESS | NVN_MEMORY_POOL_FLAGS_GPU_CACHED);
        nvn.MemoryPoolBuilderSetStorage(&b, textureMemory, textureBytes);
        if (!nvn.MemoryPoolInitialize(&texPool, &b)) { XLOG("fg: texture pool failed\n"); return false; }
        texCap = textureBytes;
        nvn.MemoryPoolBuilderSetDefaults(&b);
        nvn.MemoryPoolBuilderSetDevice(&b, device);
        nvn.MemoryPoolBuilderSetFlags(&b, NVN_MEMORY_POOL_FLAGS_CPU_UNCACHED | NVN_MEMORY_POOL_FLAGS_GPU_CACHED);
        nvn.MemoryPoolBuilderSetStorage(&b, dataMemory, dataBytes);
        if (!nvn.MemoryPoolInitialize(&dataPool, &b)) { XLOG("fg: data pool failed\n"); return false; }
        dataCpu = static_cast<uint8_t*>(nvn.MemoryPoolMap(&dataPool));
        dataGpu = nvn.MemoryPoolGetBufferAddress(&dataPool);
        dataCap = dataBytes;
        if (!dataCpu) return false;

        int descriptorSize = 0, samplerSize = 0;
        nvn.DeviceGetInteger(device, NVN_DEVICE_INFO_RESERVED_TEXTURE_DESCRIPTORS, &reservedTex);
        nvn.DeviceGetInteger(device, NVN_DEVICE_INFO_RESERVED_SAMPLER_DESCRIPTORS, &reservedSmp);
        nvn.DeviceGetInteger(device, NVN_DEVICE_INFO_TEXTURE_DESCRIPTOR_SIZE, &descriptorSize);
        nvn.DeviceGetInteger(device, NVN_DEVICE_INFO_SAMPLER_DESCRIPTOR_SIZE, &samplerSize);
        int sepTex = 0, sepSmp = 0;
        nvn.DeviceGetInteger(device, NVN_DEVICE_INFO_SEPARATE_TEXTURE_BINDINGS_PER_STAGE, &sepTex);
        nvn.DeviceGetInteger(device, NVN_DEVICE_INFO_SEPARATE_SAMPLER_BINDINGS_PER_STAGE, &sepSmp);
        XLOG("fg: separate texture bindings per stage %d, separate sampler bindings %d\n", sepTex, sepSmp);
        // Reference 9.40
        const size_t texturePoolBytes = (size_t)(reservedTex + DESCRIPTORS) * descriptorSize;
        const size_t samplerPoolOffset = (texturePoolBytes + 0xFFF) & ~(size_t)0xFFF;
        const size_t samplerPoolBytes = (size_t)(reservedSmp + 1) * samplerSize;
        dataUsed = (samplerPoolOffset + samplerPoolBytes + 0xFFF) & ~(size_t)0xFFF;
        if (!nvn.TexturePoolInitialize(&texturePool, &dataPool, 0, reservedTex + DESCRIPTORS) ||
            !nvn.SamplerPoolInitialize(&samplerPool, &dataPool, (ptrdiff_t)samplerPoolOffset, reservedSmp + 1)) {
            XLOG("fg: descriptor pools failed\n");
            return false;
        }
        NVNsamplerBuilder sb;
        nvn.SamplerBuilderSetDefaults(&sb);
        nvn.SamplerBuilderSetDevice(&sb, device);
        nvn.SamplerBuilderSetMinMagFilter(&sb, NVN_MIN_FILTER_LINEAR, NVN_MAG_FILTER_LINEAR);   // Reference 9.41
        nvn.SamplerBuilderSetWrapMode(&sb, NVN_WRAP_MODE_CLAMP_TO_EDGE, NVN_WRAP_MODE_CLAMP_TO_EDGE, NVN_WRAP_MODE_CLAMP_TO_EDGE);
        if (!nvn.SamplerInitialize(&linearClamp, &sb)) return false;
        nvn.SamplerPoolRegisterSampler(&samplerPool, reservedSmp, &linearClamp);

        NVNbufferAddress unused;
        const uint8_t* cbMemory = static_cast<const uint8_t*>(DataAlloc(CB_SLOTS * CB_SLOT_BYTES, CB_ALIGN, &unused));
        if (!cbMemory) return false;
        cbBase = (size_t)(cbMemory - dataCpu);   // Reference 9.42
        XDBG(checkCpu = static_cast<uint64_t*>(DataAlloc(MAX_CHECKS * 16, 256, &checkGpu));
             if (checkCpu) memset(checkCpu, 0, MAX_CHECKS * 16);)   // Reference 9.43

        // Reference 9.44
        memset(&res[0], 0, sizeof(res[0]));
        res[0].texId = -1;
        for (int& id : res[0].imgId) id = -1;
        FfxCreateResourceDescription nullDesc{};
        nullDesc.resourceDescription = {FFX_RESOURCE_TYPE_TEXTURE2D, FFX_SURFACE_FORMAT_R8G8B8A8_UNORM, {1}, {1}, {1}, 1, FFX_RESOURCE_FLAGS_NONE, FFX_RESOURCE_USAGE_UAV};
        nullDesc.initData = FfxResourceInitData::FfxResourceInitValue(4, 0);
        resCount = 0;
        FfxResourceInternal nullRes;
        if (CreateResource(nullptr, &nullDesc, 0, &nullRes) != FFX_OK || nullRes.internalIndex != 0) return false;
        return LoadPrograms(static_cast<uint8_t*>(codeMemory), ShaderCodeBytes(), static_cast<uint8_t*>(controlMemory));
    }

    void GetInterface(FfxInterface* out) {
        memset(out, 0, sizeof(*out));
        out->fpGetSDKVersion = GetSDKVersion;
        out->fpGetEffectGpuMemoryUsage = GetEffectGpuMemoryUsage;
        out->fpCreateBackendContext = CreateBackendContext;
        out->fpGetDeviceCapabilities = GetDeviceCapabilities;
        out->fpDestroyBackendContext = DestroyBackendContext;
        out->fpCreateResource = CreateResource;
        out->fpRegisterResource = RegisterResource;
        out->fpGetResource = GetResource;
        out->fpUnregisterResources = UnregisterResources;
        out->fpRegisterStaticResource = NoStatic;
        out->fpGetResourceDescription = GetResourceDescription;
        out->fpDestroyResource = DestroyResource;
        out->fpMapResource = NotMapped;
        out->fpUnmapResource = NotUnmapped;
        out->fpStageConstantBufferDataFunc = StageConstantBufferData;
        out->fpCreatePipeline = CreatePipeline;
        out->fpDestroyPipeline = DestroyPipeline;
        out->fpScheduleGpuJob = ScheduleGpuJob;
        out->fpExecuteGpuJobs = ExecuteGpuJobs;
        out->device = nvnhook::Device();
    }

    void SetHalfTime(bool half) { halfTime = half; }

    void SetCommandBuffer(NVNcommandBuffer* c) {
        if (!c && cmd) {
            // Reference 9.45
            const NVNtexturePool* gameTextures; const NVNsamplerPool* gameSamplers;
            if (nvnhook::GamePools(cmd, &gameTextures, &gameSamplers)) {
                nvn.CommandBufferSetTexturePool(cmd, gameTextures);
                nvn.CommandBufferSetSamplerPool(cmd, gameSamplers);
            }
        }
        cmd = c;
        if (!cmd) return;
        nvn.CommandBufferSetTexturePool(cmd, &texturePool);
        nvn.CommandBufferSetSamplerPool(cmd, &samplerPool);
    }

    void BeginFrame() {
        cbSlot = (cbSlot + 1) % CB_SLOTS; cbUsed = 0; framesBegun++;
        XDBG(DebugBeginFrame();)   // Reference 9.46
    }

    FfxResource Texture(const NVNtexture* t, FfxSurfaceFormat format, bool uav, const wchar_t* name) {
        FfxResource r{};
        r.resource = const_cast<NVNtexture*>(t);
        r.description.type = FFX_RESOURCE_TYPE_TEXTURE2D;
        r.description.format = format;
        r.description.width = t ? nvn.TextureGetWidth(t) : 0;
        r.description.height = t ? nvn.TextureGetHeight(t) : 0;
        r.description.depth = 1;
        r.description.mipCount = 1;
        r.description.usage = uav ? FFX_RESOURCE_USAGE_UAV : FFX_RESOURCE_USAGE_READ_ONLY;
        r.state = uav ? FFX_RESOURCE_STATE_UNORDERED_ACCESS : FFX_RESOURCE_STATE_COMPUTE_READ;
        if (name) { int i = 0; for (; name[i] && i < FFX_RESOURCE_NAME_SIZE - 1; i++) r.name[i] = name[i]; r.name[i] = 0; }
        return r;
    }

    FfxSurfaceFormat FormatOf(int f) {
        switch (f) {
        case NVN_FORMAT_RGBA8: return FFX_SURFACE_FORMAT_R8G8B8A8_UNORM;
        case NVN_FORMAT_RGBA8_SRGB: return FFX_SURFACE_FORMAT_R8G8B8A8_SRGB;
        case NVN_FORMAT_BGRA8: return FFX_SURFACE_FORMAT_B8G8R8A8_UNORM;
        case NVN_FORMAT_BGRA8_SRGB: return FFX_SURFACE_FORMAT_B8G8R8A8_SRGB;
        case NVN_FORMAT_RGB10A2: return FFX_SURFACE_FORMAT_R10G10B10A2_UNORM;
        case NVN_FORMAT_RGBA16F: return FFX_SURFACE_FORMAT_R16G16B16A16_FLOAT;
        case NVN_FORMAT_R11G11B10F: return FFX_SURFACE_FORMAT_R11G11B10_FLOAT;
        case NVN_FORMAT_RG16F: return FFX_SURFACE_FORMAT_R16G16_FLOAT;
        case NVN_FORMAT_R32F: return FFX_SURFACE_FORMAT_R32_FLOAT;
        case NVN_FORMAT_R32UI: return FFX_SURFACE_FORMAT_R32_UINT;
        case NVN_FORMAT_RG16I: return FFX_SURFACE_FORMAT_R16G16_SINT;
        default: return FFX_SURFACE_FORMAT_UNKNOWN;
        }
    }

    size_t TextureBytesUsed() { return texUsed; }

    void* DataMemory(size_t bytes, size_t align, NVNbufferAddress* gpu) { return DataAlloc(bytes, align, gpu); }

    // Reference 9.60
    bool RegisterTexture(const NVNtexture* t, int* texId, int* imgId) {
        *texId = NewDescriptor();
        if (*texId < 0) return false;
        nvn.TexturePoolRegisterTexture(&texturePool, *texId, t, nullptr);
        *imgId = -1;
        if (nvn.TextureGetFlags(t) & NVN_TEXTURE_FLAGS_IMAGE) {
            *imgId = NewDescriptor();
            if (*imgId < 0) return false;
            static NVNtextureView level0;
            nvn.TextureViewSetDefaults(&level0);
            nvn.TextureViewSetLevels(&level0, 0, 1);
            nvn.TexturePoolRegisterImage(&texturePool, *imgId, t, &level0);
        }
        return true;
    }
    void BindPools(NVNcommandBuffer* c) {
        nvn.CommandBufferSetTexturePool(c, &texturePool);
        nvn.CommandBufferSetSamplerPool(c, &samplerPool);
    }
    int LinearSampler() { return reservedSmp; }

#ifdef XC3FSR_DEBUG
#include "debug/fg_backend_debug_api.inc"
#endif
    const NVNtexture* TextureOf(FfxResourceInternal i) {
        const Res* r = Get(i);
        return r && !r->buffer ? Tex(*r) : nullptr;
    }
}
