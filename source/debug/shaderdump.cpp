// Reference 57.1
#include "shaderdump.hpp"
#include <span>
#include <algorithm>
#include <atomic>
#include <cstring>
#include "lib.hpp"
#include "log.hpp"
#include "fsr.hpp"
#include "game.hpp"
#include "nvnhook.hpp"
#include "nnlibc.hpp"
#include "nn/fs.hpp"
namespace nn::fs { Result DeleteFile(char const* path); }

namespace shaderdump {
    namespace {
        constexpr int MAX_PROGRAMS = 2048, MAX_STAGES = 6, MAX_DUMPS = 8;
        constexpr uint32_t CONTROL_MAGIC = 0x98761234;     // Reference 57.2
        constexpr size_t CONTROL_SIZE_OFFSET = 0x20;        // Reference 57.3
        constexpr size_t MAX_CONTROL = 0x40000, MAX_CODE = 0x10000;
        struct Program { const NVNprogram* program; int count; NVNshaderData data[MAX_STAGES]; };
        Program programs[MAX_PROGRAMS];
        int programCount = 0;
        std::atomic_flag lock = ATOMIC_FLAG_INIT;
        const NVNprogram* dumped[MAX_DUMPS] = {};
        int dumpCount = 0;

        // Reference 57.4
        __attribute__((noinline, optimize("no-omit-frame-pointer"))) bool FromTmaa() {
            const auto& m = exl::util::GetMainModuleInfo().m_Total;
            const uintptr_t lo = m.m_Start + game::TMAA_Render, hi = m.m_Start + game::TMAA_RenderSharpness;
            const uintptr_t* fp = reinterpret_cast<const uintptr_t*>(__builtin_frame_address(0));
            for (int i = 0; i < 12 && fp; i++) {
                const uintptr_t ret = fp[1];
                if (ret >= lo && ret < hi) return true;
                const uintptr_t* next = reinterpret_cast<const uintptr_t*>(fp[0]);
                if (next <= fp || (uintptr_t)(next - fp) > 0x20000 / 8 || ((uintptr_t)next & 15)) break;
                fp = next;
            }
            return false;
        }

        void Write(const char* name, const void* data, size_t bytes) {
            char path[160];
            nnlibc::Snprintf(path, sizeof(path), XC3FSR_SD_DIR "/dump/%s", name);
            nn::fs::DeleteFile(path);
            nn::fs::FileHandle h;
            if (R_FAILED(nn::fs::CreateFile(path, (s64)bytes)) || R_FAILED(nn::fs::OpenFile(&h, path, nn::fs::OpenMode_Write))) {
                XLOG("shader dump: %s not written\n", path);
                return;
            }
            nn::fs::WriteFile(h, 0, data, bytes, nn::fs::WriteOption::CreateOption(nn::fs::WriteOptionFlag_Flush));
            nn::fs::CloseFile(h);
        }

        void DumpNamed(const Program& p, const char* prefix);
        void Dump(const Program& p, int index) {
            nn::fs::CreateDirectory(XC3FSR_SD_DIR "/dump");
            for (int s = 0; s < p.count && s < MAX_STAGES; s++) {
                char name[64];
                const uint32_t* control = static_cast<const uint32_t*>(p.data[s].control);
                size_t controlBytes = 0;
                if (control && control[0] == CONTROL_MAGIC) {
                    controlBytes = control[CONTROL_SIZE_OFFSET / 4];
                    if (controlBytes > MAX_CONTROL) controlBytes = MAX_CONTROL;
                    nnlibc::Snprintf(name, sizeof(name), "tmaa_p%d_s%d.control.bin", index, s);
                    Write(name, control, controlBytes);
                }
                size_t left = 0;
                const void* code = nvnhook::GpuToCpu(p.data[s].data, &left);
                const size_t codeBytes = code ? (left < MAX_CODE ? left : MAX_CODE) : 0;
                if (code) {
                    nnlibc::Snprintf(name, sizeof(name), "tmaa_p%d_s%d.code.bin", index, s);
                    Write(name, code, codeBytes);
                }
                XLOG("shader dump: TMAA program %d (%p) stage %d: control %p 0x%lx bytes, code gpu 0x%lx %s 0x%lx bytes\n", index, p.program, s,
                     control, (unsigned long)controlBytes, (unsigned long)p.data[s].data, code ? "written" : "NOT MAPPED", (unsigned long)codeBytes);
            }
        }
    }

    namespace {
        void DumpNamed(const Program& p, const char* prefix) {
            nn::fs::CreateDirectory(XC3FSR_SD_DIR "/dump");
            for (int s = 0; s < p.count && s < MAX_STAGES; s++) {
                char name[64];
                const uint32_t* control = static_cast<const uint32_t*>(p.data[s].control);
                size_t controlBytes = 0;
                if (control && control[0] == CONTROL_MAGIC) {
                    controlBytes = control[CONTROL_SIZE_OFFSET / 4];
                    if (controlBytes > MAX_CONTROL) controlBytes = MAX_CONTROL;
                    nnlibc::Snprintf(name, sizeof(name), "%s_s%d.control.bin", prefix, s);
                    Write(name, control, controlBytes);
                }
                size_t left = 0;
                const void* code = nvnhook::GpuToCpu(p.data[s].data, &left);
                const size_t codeBytes = code ? (left < MAX_CODE ? left : MAX_CODE) : 0;
                if (code) { nnlibc::Snprintf(name, sizeof(name), "%s_s%d.code.bin", prefix, s); Write(name, code, codeBytes); }
                XLOG("shader dump: %s stage %d: control 0x%lx bytes, code %s 0x%lx bytes\n", prefix, s, (unsigned long)controlBytes, code ? "written" : "NOT MAPPED", (unsigned long)codeBytes);
            }
        }
    }

    void DumpProgram(const NVNprogram* program, const char* prefix) {
        if (!program) { XLOG("shader dump: %s: no program bound\n", prefix); return; }
        Program copy{}; bool found = false;
        while (lock.test_and_set(std::memory_order_acquire)) {}
        for (int i = 0; i < programCount; i++) if (programs[i].program == program) { copy = programs[i]; found = true; break; }
        lock.clear(std::memory_order_release);
        if (!found) { XLOG("shader dump: %s (%p): shaders set before the hook\n", prefix, program); return; }
        DumpNamed(copy, prefix);
    }

    void OnSetShaders(const NVNprogram* program, int count, const NVNshaderData* data) {
        if (!program || !data || count <= 0) return;
        while (lock.test_and_set(std::memory_order_acquire)) {}
        int slot = -1;
        for (int i = 0; i < programCount; i++) if (programs[i].program == program) { slot = i; break; }
        if (slot < 0) slot = programCount < MAX_PROGRAMS ? programCount++ : (int)(((uintptr_t)program >> 4) % MAX_PROGRAMS);
        Program& p = programs[slot];
        p.program = program;
        p.count = count < MAX_STAGES ? count : MAX_STAGES;
        for (int i = 0; i < p.count; i++) p.data[i] = data[i];
        lock.clear(std::memory_order_release);
    }

    void OnBindProgram(const NVNprogram* program) {
        if (!fsr::Settings().dumpTmaaShader || dumpCount >= MAX_DUMPS || !program) return;
        if (std::ranges::contains(std::span(dumped, (size_t)dumpCount), program)) return;
        if (!FromTmaa()) return;
        Program copy{};
        bool found = false;
        while (lock.test_and_set(std::memory_order_acquire)) {}
        for (int i = 0; i < programCount; i++) if (programs[i].program == program) { copy = programs[i]; found = true; break; }
        lock.clear(std::memory_order_release);
        const int index = dumpCount;
        dumped[dumpCount++] = program;
        if (!found) { XLOG("shader dump: TMAA program %d (%p): its shaders were set before the hook\n", index, program); return; }
        Dump(copy, index);
    }
}
