// Reference 53.1
#include "log.hpp"
#include "nnlibc.hpp"
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include "lib.hpp"
#include "nn/fs.hpp"
namespace nn::fs { Result DeleteFile(char const* path); }

namespace xlog {
    namespace {
        bool logging = false;   // Reference 53.2
        bool off = false;       // Reference 53.3
        long offset = 0;
        constexpr const char* PATH = XC3FSR_SD_DIR "/log.txt";

        // Reference 53.4
        char early[4096];
        size_t earlyUsed = 0;

        void Write(const char* text, size_t length) {
            nn::fs::FileHandle handle;
            if (R_FAILED(nn::fs::OpenFile(&handle, PATH, nn::fs::OpenMode_Write | nn::fs::OpenMode_Append))) return;
            if (R_SUCCEEDED(nn::fs::WriteFile(handle, offset, text, length, nn::fs::WriteOption::CreateOption(nn::fs::WriteOptionFlag_Flush))))
                offset += (long)length;
            nn::fs::CloseFile(handle);
        }
    }

    void Start(bool enabled) {
        if (logging || off) return;
        if (!enabled || !SdReady()) { off = true; earlyUsed = 0; return; }
        nn::fs::DeleteFile(PATH);
        if (R_FAILED(nn::fs::CreateFile(PATH, 0))) { off = true; earlyUsed = 0; return; }
        logging = true;
        if (earlyUsed) Write(early, earlyUsed);
        earlyUsed = 0;
    }

    void Print(const char* fmt, ...) {
        if (off) return;
        char buffer[512];
        va_list args;
        va_start(args, fmt);
        int length = nnlibc::Vsnprintf(buffer, sizeof(buffer), fmt, args);
        va_end(args);
        if (length <= 0) return;
        if (length >= (int)sizeof(buffer)) length = sizeof(buffer) - 1;
        if (!logging) {
            if (earlyUsed + length < sizeof(early)) { memcpy(early + earlyUsed, buffer, length); earlyUsed += length; }
            return;
        }
        Write(buffer, length);
    }

    void PrintBlock(const char* text, size_t length) {
        if (off || !logging || !length) return;
        Write(text, length);
    }
}
