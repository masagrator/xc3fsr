#pragma once
#include <cstdint>

namespace nn::hid {
    struct NpadBaseState {
        int64_t samplingNumber;
        uint64_t buttons;
        int32_t lx, ly, rx, ry;
        uint32_t attributes;
        uint32_t reserved;
    };
    struct NpadFullKeyState : NpadBaseState {};
    struct NpadHandheldState : NpadBaseState {};
    struct NpadJoyDualState : NpadBaseState {};
    void GetNpadState(NpadFullKeyState* state, const uint32_t& id);
    void GetNpadState(NpadHandheldState* state, const uint32_t& id);
}

namespace pad {
    enum Button : uint64_t {
        A = 1 << 0, B = 1 << 1, X = 1 << 2, Y = 1 << 3, StickL = 1 << 4, StickR = 1 << 5,
        L = 1 << 6, R = 1 << 7, ZL = 1 << 8, ZR = 1 << 9, Plus = 1 << 10, Minus = 1 << 11,
        Left = 1 << 12, Up = 1 << 13, Right = 1 << 14, Down = 1 << 15,
    };
    // Reference 22.1
    inline uint64_t Held() {
        nn::hid::NpadFullKeyState full{};
        nn::hid::NpadHandheldState handheld{};
        const uint32_t player1 = 0, handheldId = 0x20;
        nn::hid::GetNpadState(&full, player1);
        nn::hid::GetNpadState(&handheld, handheldId);
        return full.buttons | handheld.buttons;
    }
}
