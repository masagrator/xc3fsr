#include "game.hpp"
#include "lib.hpp"

namespace game {
    uintptr_t Main() { return exl::util::modules::GetTargetStart(); }

    namespace {
        template<typename R, typename... A> R Call(uintptr_t offset, A... args) {
            return reinterpret_cast<R (*)(A...)>(Main() + offset)(args...);
        }
        constexpr uintptr_t DrManPtr = 0x1BA4CB0;   // Reference 19.2
    }

    namespace {
        Mode mode = Mode::Off;
        template<size_t N> bool Matches(const CodeWord (&list)[N]) {   // Reference 19.1
            for (const CodeWord& c : list) if (At<const volatile uint32_t>(c.offset) != c.word) return false;
            return true;
        }
    }
    // Reference 19.3
    Mode DetectMode() {
        mode = !Matches(kBuildCheck) || !Matches(kLogoCheck) ? Mode::Off : Matches(kFpsLockerSites) ? Mode::Full : Mode::LogoOnly;
        return mode;
    }
    Mode CurrentMode() { return mode; }
    void* DrManInstance() { return At<void*>(DrManPtr); }
    uint32_t CurrentEventId() { return 0; }
    int EventCategory(uint32_t) { return 0; }

    NVNcommandBuffer* CurrentCommandBuffer() {
        void* ctx = At<void*>(GrlibContextPtr);
        if (!ctx) return nullptr;
        return Field<NVNcommandBuffer*>(ctx, GrlibCtx_CommandBuffer);
    }

    const NVNtexture* TextureOf(const void* pixlRenderTarget) {
        if (!pixlRenderTarget) return nullptr;
        const void* buffer = Field<const void*>(pixlRenderTarget, PixlRT_TexBuff);
        if (!buffer) return nullptr;
        return Field<const NVNtexture*>(buffer, TexBuff_Texture);
    }

    void* PixlMan(const TMAA* t) { return Field<void*>(t->drMan, DrMan_PixlMan); }
    void* GetPixlObj(void* pixlMan, int index) { return index < 0 || !pixlMan ? nullptr : Call<void*>(PixlMan_GetPixlObj, pixlMan, (long)index); }
    void* GetDeactivePixlObj(void* pixlMan, int index) { return index < 0 || !pixlMan ? nullptr : Call<void*>(PixlMan_GetDeactivePixlObj, pixlMan, (long)index); }
    void* GetDepthObj(void* pixlMan) { return pixlMan ? Call<void*>(PixlMan_GetDepthObj, pixlMan) : nullptr; }
    void* GetResponsiveAAMask(void* pixlMan) { return pixlMan ? Call<void*>(PixlMan_GetResponsiveAAMask, pixlMan) : nullptr; }

    const NVNtexture* DepthTexture(void* pixlMan) {
        void* depth = GetDepthObj(pixlMan);
        if (!depth) return nullptr;
        const void* buffer = Field<const void*>(depth, DepthObj_TexBuff);
        if (!buffer) return nullptr;
        return Field<const NVNtexture*>(buffer, TexBuff_Texture);
    }

    const void* View(const TMAA* t) {
        const void* holder = Field<const void*>(t->drMan, DrMan_ViewObj);
        if (!holder) return nullptr;
        return Field<const void*>(holder, 0x10);
    }
}
