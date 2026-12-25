#include "boot.hpp"
#include <cstdint>
#include "lib.hpp"
#include "log.hpp"
#include "game.hpp"
#include "fsr.hpp"
#include "fg.hpp"
#include "fps.hpp"
#include "nvnhook.hpp"
#include "frameprobe.hpp"
#include "menu.hpp"

namespace boot {
    namespace {
        bool booted = false;

        void Boot() {
            if (booted) return;
            booted = true;
            if (game::LogoOnly()) { menu::SetGpuMemory(GameHeap(menu::GpuBytes(), 0x1000)); return; }   // Reference 1.12
            fsr::LoadBootConfig();                        // Reference 1.1
            const fsr::Config& cfg = fsr::Settings();
            if (cfg.output1080p && game::Ported(game::Display_Width)) fsr::Boot1080p();        // Reference 1.2
            fsr::BootMemory();                            // Reference 1.3
            if (game::Ported(game::WorkRoot_DebugMemSize)) { exl::patch::CodePatcher(game::WorkRoot_DebugMemSize).Write<uint32_t>(game::WorkRoot_DebugMemSize_Small);   // Reference 1.10
            XLOG("the game's debug heap 260 -> 16 MB\n"); }
            if (cfg.output1080p && game::Ported(game::WorkRoot_GraphicMemSize)) {   // Reference 1.11
                exl::patch::CodePatcher(game::WorkRoot_GraphicMemSize).Write<uint32_t>(game::WorkRoot_GraphicMemSize_Grown);
                exl::patch::CodePatcher(game::Glib_PxlPoolSize).Write<uint32_t>(game::Glib_PxlPoolSize_Grown);
                XLOG("1080p: the game's graphic heap 512 -> 576 MB, render-target pool (GLIBPXL) 350 -> 414 MB\n");
            }
            if (cfg.frameGeneration && !(game::IsXc3 && fsr::CheckerboardBoot())) fg::Boot();   // Reference 1.4
            fg::BootWindow();                             // Reference 1.9
            fps::Boot();                                  // Reference 1.5
            XDBG(if (cfg.frameProbe && cfg.log) frameprobe::Install();)   // Reference 1.6
        }

        // Reference 1.7
        constexpr const char* FS_SET_ALLOCATOR = "_ZN2nn2fs12SetAllocatorEPFPvmEPFvS1_mE";
        HOOK_DEFINE_TRAMPOLINE(FsSetAllocator) {
            static void Callback(void* (*allocate)(size_t), void (*deallocate)(void*, size_t)) {
                Orig(allocate, deallocate);
                Boot();
            }
        };

        // Reference 1.8
        HOOK_DEFINE_TRAMPOLINE(NnMain) {
            static void Callback() {
                Boot();
                Orig();
            }
        };
    }

    void Install() {
        if (const uintptr_t setAllocator = nvnhook::FindSymbol(FS_SET_ALLOCATOR)) FsSetAllocator::InstallAtPtr(setAllocator);
        else NnMain::InstallAtOffset(game::NnMain);
    }

    void* GameHeap(size_t bytes, size_t align) {
        using AlignedAlloc = void* (*)(size_t, size_t);
        void* p = reinterpret_cast<AlignedAlloc>(game::Main() + game::Main_AlignedAlloc)(align, bytes);
        if (!p) XLOG("game heap: 0x%lx bytes (%lu MB) not available\n", (unsigned long)bytes, (unsigned long)(bytes >> 20));
        return p;
    }
}
