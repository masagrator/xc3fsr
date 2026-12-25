#include "lib.hpp"
#include "fsr.hpp"
#include "menu.hpp"
#include "boot.hpp"
#include "nnlibc.hpp"
#include "nn/fs.hpp"
#include "game.hpp"
#include "xc3.hpp"
#include "nvnhook.hpp"

namespace nn::fs { void SetResultHandledByApplication(bool handled); }

extern "C" void exl_main(void* x0, void* x1) {
    exl::hook::Initialize();
    const game::Mode mode = game::DetectMode();   // Reference 25.5
    if (mode == game::Mode::Off) return;
    nnlibc::Init();   // Reference 25.1
    if (mode == game::Mode::LogoOnly) {   // Reference 25.6
        boot::Install();
        nvnhook::Install();
        menu::Init();
        return;
    }
    nn::fs::SetResultHandledByApplication(true);   // Reference 25.2
    boot::Install();   // Reference 25.3
    xc3::Install();
    fsr::Init();
    menu::Init();
}

extern "C" NORETURN void exl_exception_entry() {
#ifdef XC3FSR_DEBUG
    EXL_ABORT("Default exception handler called!");
#else
    exl::diag::AbortSilent();   // Reference 25.4
#endif
}
