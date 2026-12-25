#include "log.hpp"
#include "lib.hpp"
#include "nn/fs.hpp"

// Reference 35.1
namespace xlog {
    namespace { bool mounted = false, mountFailed = false; }

    bool MountSd() {
        if (mounted) return true;
        if (mountFailed) return false;
        if (R_FAILED(nn::fs::MountSdCardForDebug("sd"))) { mountFailed = true; return false; }
        nn::fs::CreateDirectory(XC3FSR_SD_DIR);
        mounted = true;
        return true;
    }

    bool SdReady() { return mounted; }
}
