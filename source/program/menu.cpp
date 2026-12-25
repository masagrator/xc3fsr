#include "menu.hpp"
#include <iterator>
#include <algorithm>
#include "fg.hpp"
#include "fps.hpp"
#include "nnlibc.hpp"
#include <cstdio>
#include <cstring>
#include "lib.hpp"
#include "log.hpp"
#include "nvnhook.hpp"
#include "fsr.hpp"
#include "debug.hpp"
#include "hid.hpp"
#include "menu_font.hpp"
#include "game.hpp"
#include "release.hpp"

#ifndef XC3FSR_MENU
#define XC3FSR_MENU 1
#endif

// Reference 26.1
namespace menu {
    using nvnhook::nvn;

    namespace {
        // Reference 26.2
        bool open = false;
        bool padHooked = false;
        // Reference 26.3
        volatile bool holdAfterClose = false;

        // Reference 26.71
        volatile uint32_t titleFrame = 0;
        uint32_t PresentFrame();
        HOOK_DEFINE_TRAMPOLINE(TitleMenuUpdate) {
            static uint64_t Callback(void* menu, const void* info) {   // Reference 26.115
                titleFrame = PresentFrame();
                return Orig(menu, info);
            }
        };

        template<typename T> void Block(T* st) {
            if (!open && !holdAfterClose) return;
            st->buttons = 0;
            st->lx = st->ly = st->rx = st->ry = 0;
        }

        HOOK_DEFINE_TRAMPOLINE(PadFullKey) {
            static void Callback(nn::hid::NpadFullKeyState* st, const uint32_t& id) { Orig(st, id); Block(st); }
        };
        HOOK_DEFINE_TRAMPOLINE(PadHandheld) {
            static void Callback(nn::hid::NpadHandheldState* st, const uint32_t& id) { Orig(st, id); Block(st); }
        };
        HOOK_DEFINE_TRAMPOLINE(PadJoyDual) {
            static void Callback(nn::hid::NpadJoyDualState* st, const uint32_t& id) { Orig(st, id); Block(st); }
        };

        // Reference 26.4
        enum ItemType { IT_MODE, IT_BOOL, IT_FLOAT, IT_INT, IT_INT_INV, IT_CHOICE, IT_BLOOM, IT_RES, IT_CBRES, IT_PAGE, IT_BACK, IT_SAVE, IT_RESET, IT_CLOSE };
        struct Item { const char* label; ItemType type; void* value; float min, max, step; const char* const* names; int* partner; };
        const char* const kShadingChangeNames[] = {"off", "on", "fast"};
        const char* const kSharpenNames[] = {"off", "fixed", "adaptive"};   // Reference 26.97
        const char* const kBloomNames[] = {"off", "original", "fast", "XC2 fast"};   // Reference 26.5
        const char* const kFgModeNames[] = {"all frames", "cutscenes only"};
        const char* const kVsyncNames[] = {"1 (every refresh)", "2", "3", "4"};   // Reference 26.68
        const char* const kMarginNames[] = {"1%", "2%", "3%", "4%", "5%", "6%", "7%", "8%", "9%", "10%", "11%", "12%", "13%", "14%", "15%", "16%", "17%", "18%", "19%", "20%"};
        const char* const kFgMultiplierNames[] = {"2x", "3x (90 Hz)", "4x (120 Hz)"};   // Reference 26.6
        char fgMultStore[3][32];   // Reference 26.70
        const char* const kFgMultNames[] = {fgMultStore[0], fgMultStore[1], fgMultStore[2]};

        Item items[40];
        int page = 0;   // Reference 26.8
        int ParentPage(int p) { return p == 1 || p == 6 ? 3 : 0; }
        int PageItemIndex(int p);   // Reference 26.9
        int bootOutput1080p = 0, bootFrameGeneration = 0;   // Reference 26.10
        int bootAnisotropy = 0, bootCheckerboard = 0;
        char anisoGameName[16] = "game";
        const char* kAnisoNames[] = {anisoGameName, "2x", "4x", "8x", "16x"};   // Reference 26.96
        bool bootRecorded = false;
        int itemCount = 0;
        int selected = 0, scroll = 0;
#ifdef XC3FSR_DEBUG
        constexpr int VISIBLE_ITEMS = 14, INFO_ROWS = 14;
#else
        constexpr int VISIBLE_ITEMS = 12, INFO_ROWS = 4;   // Reference 26.87
#endif
        char status[64] = "";
        uint32_t statusUntil = 0;

        // Reference 26.11
        int GameHeight(int base, int pct) { const int n = (int)((float)base * ((float)pct * 0.01f)); return n + ((-n) & 7); }
        int ResCap(int base) { return game::IsXc3 ? base : base > 720 ? 728 : 720; }   // Reference 26.101
        // Reference 26.12
        int SnapHeight(int base, int h) {
            if (game::IsXc3) return std::clamp(h, 180, ResCap(base));   // Reference 26.102
            int best = 0;
            for (int p = 10; p <= 100; p++) {
                const int g = GameHeight(base, p);
                if (g > ResCap(base)) break;
                best = g;
                if (g >= h) break;
            }
            return best;
        }
        int StepHeight(int base, int h, int dir) {   // Reference 26.13
            if (game::IsXc3) return std::clamp(SnapHeight(base, h) + (dir > 0 ? 24 : -24), 180, ResCap(base));
            const int cur = SnapHeight(base, h);
            int prev = 0;
            for (int p = 10; p <= 100; p++) {
                const int g = GameHeight(base, p);
                if (g > ResCap(base)) break;
                if (g < 180 || g == prev) continue;
                if (dir > 0 && g > cur) return g;
                if (dir < 0 && g >= cur) return prev ? prev : cur;
                prev = g;
            }
            return dir > 0 ? cur : (prev ? prev : cur);
        }

        XDBG(int DebugPageItems(Item* items, fsr::Config& c);)   // Reference 26.14
        int PageItemIndex(int p) { for (int i = 0; i < itemCount; i++) if (items[i].type == IT_PAGE && (int)items[i].min == p) return i; return 0; }
        void BuildItems() {
            fsr::Config& c = fsr::Settings();
            int n = 0;
            if (!bootRecorded) { bootOutput1080p = c.output1080p; bootFrameGeneration = c.frameGeneration; bootAnisotropy = c.anisotropy; bootCheckerboard = c.checkerboard; bootRecorded = true; }
            if (page == 1) {   // Reference 26.15
                const float dockBase = game::IsXc3 || fsr::Output1080p() ? 1080 : 720;
                const float handBase = fsr::Output1080p() && !c.handheldCrop ? 1080 : 720;
                items[n++] = {"Gameplay", IT_INT, &c.dynres, 0, 1, 1};
                items[n++] = {"  docked min", IT_RES, &c.dynresDockedMin, dockBase, 0, -1, nullptr, &c.dynresDockedMax};
                items[n++] = {"  docked max", IT_RES, &c.dynresDockedMax, dockBase, 0, 1, nullptr, &c.dynresDockedMin};
                items[n++] = {"  handheld min", IT_RES, &c.dynresHandheldMin, handBase, 0, -1, nullptr, &c.dynresHandheldMax};
                items[n++] = {"  handheld max", IT_RES, &c.dynresHandheldMax, handBase, 0, 1, nullptr, &c.dynresHandheldMin};
                items[n++] = {"  safety margin", IT_CHOICE, &c.dynresMargin, 1, 20, 1, kMarginNames};
                items[n++] = {"Cutscenes", IT_INT, &c.dynresCutscenes, 0, 1, 1};
                items[n++] = {"  docked min", IT_RES, &c.dynresCutDockedMin, dockBase, 0, -1, nullptr, &c.dynresCutDockedMax};
                items[n++] = {"  docked max", IT_RES, &c.dynresCutDockedMax, dockBase, 0, 1, nullptr, &c.dynresCutDockedMin};
                items[n++] = {"  handheld min", IT_RES, &c.dynresCutHandheldMin, handBase, 0, -1, nullptr, &c.dynresCutHandheldMax};
                items[n++] = {"  handheld max", IT_RES, &c.dynresCutHandheldMax, handBase, 0, 1, nullptr, &c.dynresCutHandheldMin};
                items[n++] = {"  safety margin", IT_CHOICE, &c.dynresCutMargin, 1, 20, 1, kMarginNames};
                items[n++] = {"Back", IT_BACK, nullptr, 0, 0, 0};
                itemCount = n;
                return;
            }
            if (page == 2) {   // Reference 26.16
                // Reference 26.17
                items[n++] = {"Frame generation (restart)", IT_INT, &c.frameGeneration, 0, 1, 1};
                if (fg::Enabled()) {
                    items[n++] = {"  FG: disable temporarily", IT_INT, &c.fgOffNow, 0, 1, 1};   // Reference 26.98
                    items[n++] = {"  FG: mode", IT_CHOICE, &c.fgMode, 0, 1, 1, kFgModeNames};
                    // Reference 26.18
                    for (int m = 2; m <= 4; m++)
                        nnlibc::Snprintf(fgMultStore[m - 2], sizeof(fgMultStore[m - 2]), "%s", kFgMultiplierNames[m - 2]);
                    items[n++] = {"  FG: multiplier (restart)", IT_CHOICE, &c.fgMultiplier, 2, 4, 1, kFgMultNames};
                }
                if (game::IsXc3) items[n++] = {"720p output in docked", IT_INT_INV, &c.output1080p, 0, 1, 1};   // Reference 26.103
                items[n++] = {"FSR sharpening (RCAS)", IT_CHOICE, &c.fsrSharpening, 0, 2, 1, kSharpenNames};
                items[n++] = {"Fixed sharpness (<0=extra)", IT_FLOAT, &c.fsrSharpness, -0.25f, 0.5f, 0.05f};
                if (game::HasTmaaBloom) items[n++] = {"Bloom", IT_BLOOM, &c.bloomSource, 0, 3, 1, kBloomNames};
                items[n++] = {"Shading change", IT_CHOICE, &c.shadingChange, 0, 2, 1, kShadingChangeNames};
                items[n++] = {"Thin-feature locks", IT_INT, &c.thinFeatureLocks, 0, 1, 1};
                items[n++] = {"History: bilinear (fast)", IT_INT, &c.historyBilinear, 0, 1, 1};
                items[n++] = {"Stabilize luma", IT_INT, &c.lumaInstability, 0, 1, 1};
                items[n++] = {"Game sharpness", IT_FLOAT, &c.gameSharpness, 0, 2, 0.05f};
                items[n++] = {"Back", IT_BACK, nullptr, 0, 0, 0};
                itemCount = n;
                return;
            }
            XDBG(if (page == 5) { n = DebugPageItems(items, c); itemCount = n; return; })   // Reference 26.19
            if (page == 3) {   // Reference 26.20
                if (game::IsXc3 && fsr::CheckerboardBoot()) items[n++] = {"Checkerboard resolution", IT_PAGE, nullptr, 6, 0, 0};   // Reference 26.104
                else items[n++] = {"Dynamic resolution", IT_PAGE, nullptr, 1, 0, 0};
                items[n++] = {"Motion blur", IT_INT, &c.motionBlur, 0, 1, 1};
                if (const int g = nvnhook::GameAnisotropy()) nnlibc::Snprintf(anisoGameName, sizeof(anisoGameName), "game (%dx)", g);
                items[n++] = {"Aniso filtering (restart)", IT_CHOICE, &c.anisotropy, 0, 4, 1, kAnisoNames};
                items[n++] = {"Back", IT_BACK, nullptr, 0, 0, 0};
                itemCount = n;
                return;
            }
            if (page == 6) {   // Reference 26.105
                items[n++] = {"Dynamic resolution", IT_INT, &c.cbDynres, 0, 1, 1};
                items[n++] = {"  docked min", IT_CBRES, &c.cbDockedMin, 160, fsr::CB_DOCKED_CAP, -1, nullptr, &c.cbDockedMax};
                items[n++] = {"  docked max", IT_CBRES, &c.cbDockedMax, 160, fsr::CB_DOCKED_CAP, 1, nullptr, &c.cbDockedMin};
                items[n++] = {"  handheld min", IT_CBRES, &c.cbHandheldMin, 160, fsr::CB_HANDHELD_CAP, -1, nullptr, &c.cbHandheldMax};
                items[n++] = {"  handheld max", IT_CBRES, &c.cbHandheldMax, 160, fsr::CB_HANDHELD_CAP, 1, nullptr, &c.cbHandheldMin};
                items[n++] = {"Back", IT_BACK, nullptr, 0, 0, 0};
                itemCount = n;
                return;
            }
            if (page == 4) {   // Reference 26.21
                // Reference 26.22
                if (!game::IsXc3) items[n++] = {"1080p output (restart)", IT_INT, &c.output1080p, 0, 1, 1};
                items[n++] = {"VSync interval", IT_CHOICE, &c.vsyncInterval, 1, 4, 1, kVsyncNames};
                items[n++] = {"Statistics overlay", IT_INT, &c.statsOverlay, 0, 1, 1};
                items[n++] = {"Back", IT_BACK, nullptr, 0, 0, 0};
                itemCount = n;
                return;
            }
            const bool cb = game::IsXc3 && fsr::CheckerboardBoot();   // Reference 26.106
            if (!cb) items[n++] = {"Mode", IT_MODE, &c.mode, 0, (float)fsr::MODE_FSR, 1};   // Reference 26.23
            if (game::IsXc3) items[n++] = {"Checkerboard (restart)", IT_INT, &c.checkerboard, 0, 1, 1};
            items[n++] = {"FSR settings", IT_PAGE, nullptr, 2, 0, 0};
            items[n++] = {"Game settings", IT_PAGE, nullptr, 3, 0, 0};
            items[n++] = {"Mod settings", IT_PAGE, nullptr, 4, 0, 0};
            XDBG(items[n++] = {"Debug", IT_PAGE, nullptr, 5, 0, 0};)
            items[n++] = {"Save to config.ini", IT_SAVE, nullptr, 0, 0, 0};
            items[n++] = {"Reset to default settings", IT_RESET, nullptr, 0, 0, 0};
            items[n++] = {"Close menu", IT_CLOSE, nullptr, 0, 0, 0};
            itemCount = n;
        }

        void ValueText(const Item& it, char* out, size_t size) {
            switch (it.type) {
            case IT_MODE: { const int m = *(int*)it.value; nnlibc::Snprintf(out, size, "%d %s", m, (m >= 0 && m < fsr::MODE_COUNT) ? fsr::kModeNames[m] : "?"); break; }
            case IT_BOOL: nnlibc::Snprintf(out, size, "%s", *(bool*)it.value ? "on" : "off"); break;
            case IT_INT: nnlibc::Snprintf(out, size, "%s", *(int*)it.value ? "on" : "off"); break;
            case IT_INT_INV: nnlibc::Snprintf(out, size, "%s", *(int*)it.value ? "off" : "on"); break;
            case IT_FLOAT: nnlibc::Snprintf(out, size, "%.2f", *(float*)it.value); break;
            case IT_RES: { const int h = SnapHeight((int)it.min, *(int*)it.value);   // Reference 26.107
                if (game::IsXc3 && it.partner && (it.value == &fsr::Settings().dynresDockedMax || it.value == &fsr::Settings().dynresCutDockedMax) && h > fsr::FSR_DOCKED_MAX) nnlibc::Snprintf(out, size, "%dp (FSR 3.1: %dp)", h, fsr::FSR_DOCKED_MAX);
                else nnlibc::Snprintf(out, size, "%dp", h);
                break; }
            case IT_CBRES: nnlibc::Snprintf(out, size, "%dp", *(int*)it.value); break;   // Reference 26.108
            case IT_BLOOM: { const int v = *(int*)it.value; nnlibc::Snprintf(out, size, "%s", v >= 0 && v <= 3 ? kBloomNames[v] : "?"); break; }
            case IT_PAGE: nnlibc::Snprintf(out, size, ">"); break;
            case IT_CHOICE: { const int v = *(int*)it.value; nnlibc::Snprintf(out, size, "%s", (v >= (int)it.min && v <= (int)it.max) ? it.names[v - (int)it.min] : "?"); break; }
            default: out[0] = 0; break;
            }
        }

        void SetStatus(const char* text, uint32_t frame) { nnlibc::Snprintf(status, sizeof(status), "%s", text); statusUntil = frame + 90; }

        // Reference 26.24
        void Change(Item& it, int dir, uint32_t frame) {
            switch (it.type) {
            case IT_MODE: {
                const int count = (int)it.max + 1;   // Reference 26.25
                const int step = dir == 0 ? 1 : dir;
                int m = *(int*)it.value;
                for (int tries = 0; tries < count; tries++) {   // Reference 26.109
                    m += step;
                    if (m < 0) m = count - 1;
                    if (m >= count) m = 0;
                    if (!(game::IsXc3 && fsr::CheckerboardBoot()) || m == fsr::MODE_TMAA || m == fsr::MODE_TMAA_SHARP) break;
                }
                fsr::ApplyMode(m);
                break;
            }
            case IT_BOOL: *(bool*)it.value = !*(bool*)it.value; break;
            case IT_INT: case IT_INT_INV: *(int*)it.value = *(int*)it.value ? 0 : 1; break;
            case IT_FLOAT: {
                if (dir == 0) break;
                float v = *(float*)it.value + dir * it.step;
                v = std::clamp(v, it.min, it.max);
                // Reference 26.26
                const float k = v / it.step;
                v = (float)(int)(k + (k >= 0 ? 0.5f : -0.5f)) * it.step;
                *(float*)it.value = v;
                break;
            }
            case IT_RES: {   // Reference 26.27
                if (dir == 0) break;
                const int base = (int)it.min;
                int v = StepHeight(base, *(int*)it.value, dir);
                const int other = SnapHeight(base, *it.partner);
                if (it.step < 0 && v > other) v = other;
                if (it.step > 0 && v < other) v = other;
                *(int*)it.value = v;
                break;
            }
            case IT_CBRES: {   // Reference 26.110
                if (dir == 0) break;
                int v = std::clamp((*(int*)it.value + 8) / 16 * 16 + 16 * dir, (int)it.min, (int)it.max);
                if (it.step < 0 && v > *it.partner) v = *it.partner;
                if (it.step > 0 && v < *it.partner) v = *it.partner;
                *(int*)it.value = v;
                break;
            }
            case IT_BLOOM: {   // Reference 26.28
                static const int order[4] = {0, 2, 3, 1};
                int k = 0;
                for (int i = 0; i < 4; i++) if (order[i] == *(int*)it.value) k = i;
                k = (k + (dir < 0 ? 3 : 1)) % 4;
                *(int*)it.value = order[k];
                break;
            }
            case IT_PAGE: if (dir == 0) { page = (int)it.min; BuildItems(); selected = 0; scroll = 0; } break;
            case IT_BACK: if (dir == 0) { const int from = page; page = ParentPage(from); BuildItems(); selected = PageItemIndex(from); scroll = 0; } break;
            case IT_CHOICE: {   // Reference 26.29
                const int count = (int)it.max - (int)it.min + 1;
                const int v = *(int*)it.value - (int)it.min + (dir < 0 ? count - 1 : 1);
                *(int*)it.value = (int)it.min + v % count;
                break;
            }
            case IT_SAVE: {
                if (dir != 0) break;
                const fsr::Config& c = fsr::Settings();
                const bool bootChanged = (c.output1080p != bootOutput1080p && !game::IsXc3) || c.frameGeneration != bootFrameGeneration || c.anisotropy != bootAnisotropy || c.checkerboard != bootCheckerboard || (fg::Enabled() && c.fgMultiplier != fg::MaxMultiplier());
                SetStatus(!fsr::SaveConfig() ? "save failed" XDBG(" (see log.txt)")
                          : bootChanged ? "saved: restart the game for boot settings" : "saved to config.ini", frame);
                break;
            }
            case IT_RESET: if (dir == 0) { fsr::ResetSettings(); BuildItems(); SetStatus("defaults restored (Save to keep them)", frame); } break;
            case IT_CLOSE: if (dir == 0) { open = false; holdAfterClose = true; } break;
            }
        }

        // Reference 26.30
        uint64_t lastTick = 0, tickSum = 0;
        uint32_t tickFrames = 0;
        float frameMs = 0.0f;

        uint64_t Ticks() { uint64_t t; asm volatile("mrs %0, cntpct_el0" : "=r"(t)); return t; }   // Reference 26.31

        void CountFrame() {
            const uint64_t now = Ticks();
            if (lastTick) { tickSum += now - lastTick; tickFrames++; }
            lastTick = now;
            if (tickFrames >= 30) { frameMs = (float)((double)tickSum / tickFrames / 19200.0); tickSum = 0; tickFrames = 0; }
        }

        // Reference 26.32
        uint64_t prevHeld = 0;
        int repeatFrames = 0;
        uint32_t frame = 0;
        uint32_t PresentFrame() { return frame; }   // Reference 26.72

        void HandleInput() {
            const uint64_t held = RawHeld();
            const uint64_t pressed = held & ~prevHeld;
            prevHeld = held;
            const bool combo = (held & pad::ZL) != 0;   // Reference 26.33
            if (holdAfterClose && !(held & 0xFFFFu)) holdAfterClose = false;   // Reference 26.34
            if (combo && (pressed & pad::Down) && !open) {
                open = true;
                if (itemCount == 0) BuildItems();
                return;
            }
            if (!open || combo) return;
            // Reference 26.35
            const uint64_t dirs = pad::Up | pad::Down | pad::Left | pad::Right;
            uint64_t act = pressed;
            if (held & dirs) {
                if (pressed & dirs) repeatFrames = 0;
                else if (++repeatFrames >= 12 && (repeatFrames - 12) % 3 == 0) act |= held & dirs;
            }
            if (act & pad::Up) selected = (selected + itemCount - 1) % itemCount;
            if (act & pad::Down) selected = (selected + 1) % itemCount;
            if (act & pad::Left) Change(items[selected], -1, frame);
            if (act & pad::Right) Change(items[selected], +1, frame);
            if (pressed & pad::A) Change(items[selected], 0, frame);
            if ((pressed & pad::B) && page != 0) { const int from = page; page = ParentPage(from); BuildItems(); selected = PageItemIndex(from); scroll = 0; }
            if (selected < scroll) scroll = selected;
            if (selected >= scroll + VISIBLE_ITEMS) scroll = selected - VISIBLE_ITEMS + 1;
        }

        // Reference 26.36
        constexpr int COLS = 60, ROWS = 1 + VISIBLE_ITEMS + 1 + INFO_ROWS + 1;   // Reference 26.88
        constexpr int MAX_SCALE = 1;   // Reference 26.37
        constexpr int MAX_W = COLS * FONT_W * MAX_SCALE, MAX_H = ROWS * FONT_H * MAX_SCALE;
        // Reference 26.38
        uint32_t* target = nullptr;   // Reference 26.39
        int targetFormat = 0;
        uint32_t rowBg[ROWS];
        int canvasW = 0, canvasH = 0, scale = 1;

        bool FormatSupported(int format) {
            return format == NVN_FORMAT_RGBA8 || format == NVN_FORMAT_RGBA8_SRGB || format == NVN_FORMAT_BGRA8 || format == NVN_FORMAT_BGRA8_SRGB
                || format == NVN_FORMAT_RGB10A2;
        }

        // Reference 26.40
        uint32_t Convert(uint32_t c) {
            switch (targetFormat) {
            case NVN_FORMAT_BGRA8: case NVN_FORMAT_BGRA8_SRGB: return (c & 0xFF00FF00u) | ((c & 0xFF) << 16) | ((c >> 16) & 0xFF);
            case NVN_FORMAT_RGB10A2: {
                const uint32_t r = (c & 0xFF) * 1023 / 255, g = ((c >> 8) & 0xFF) * 1023 / 255, b = ((c >> 16) & 0xFF) * 1023 / 255;
                return r | (g << 10) | (b << 20) | (3u << 30);
            }
            default: return c;
            }
        }

        uint32_t Rgb(int r, int g, int b) { return (uint32_t)r | ((uint32_t)g << 8) | ((uint32_t)b << 16) | 0xFF000000u; }
        const uint32_t BG = Rgb(16, 18, 26), BG_SEL = Rgb(48, 72, 128), BG_HEAD = Rgb(36, 40, 56);
        const uint32_t FG = Rgb(230, 230, 235), FG_DIM = Rgb(140, 145, 160), FG_VAL = Rgb(255, 214, 102), FG_OK = Rgb(130, 220, 140);

        void FillRow(int row, uint32_t color) {
            if (row < 0 || row >= ROWS) return;
            rowBg[row] = color;
            const uint32_t v = Convert(color);
            const int y0 = row * FONT_H * scale, y1 = y0 + FONT_H * scale;
            for (int y = y0; y < y1 && y < canvasH; y++) for (int x = 0; x < canvasW; x++) target[y * canvasW + x] = v;
        }

        uint32_t Blend(uint32_t bg, uint32_t fg, int a) {
            uint32_t out = 0xFF000000u;
            for (int c = 0; c < 3; c++) {
                const int b = (bg >> (8 * c)) & 0xFF, f = (fg >> (8 * c)) & 0xFF;
                out |= (uint32_t)((b * (255 - a) + f * a) / 255) << (8 * c);
            }
            return out;
        }

        void Text(int col, int row, const char* text, uint32_t color) {
            if (row < 0 || row >= ROWS) return;
            for (; *text && col < COLS; text++, col++) {
                const int ch = (unsigned char)*text;
                if (ch < FONT_FIRST || ch >= FONT_FIRST + FONT_COUNT || ch == ' ') continue;
                const uint8_t* glyph = &kFont[(ch - FONT_FIRST) * FONT_W * FONT_H];
                for (int gy = 0; gy < FONT_H; gy++) for (int gx = 0; gx < FONT_W; gx++) {
                    const int a = glyph[gy * FONT_W + gx];
                    if (!a) continue;
                    for (int sy = 0; sy < scale; sy++) for (int sx = 0; sx < scale; sx++) {
                        const int x = (col * FONT_W + gx) * scale + sx, y = (row * FONT_H + gy) * scale + sy;
                        if (x < canvasW && y < canvasH) target[y * canvasW + x] = Convert(Blend(rowBg[row], color, a));
                    }
                }
            }
        }

#ifdef XC3FSR_DEBUG
#include "debug/menu_debug.inc"
#endif
        // Reference 26.86
        bool NowText(const Item& it, char* out, size_t size) {
            fsr::Config& c = fsr::Settings();
            if (it.value == &c.output1080p && !game::IsXc3) nnlibc::Snprintf(out, size, "now %s", fsr::Output1080p() ? "on" : "off");
            else if (it.value == &c.frameGeneration) nnlibc::Snprintf(out, size, "now %s", fg::Enabled() ? "on" : "off");
            else if (it.value == &c.checkerboard) nnlibc::Snprintf(out, size, "now %s", fsr::CheckerboardBoot() ? "on" : "off");   // Reference 26.111
            else if (it.value == &c.fgMultiplier) nnlibc::Snprintf(out, size, "now %s", kFgMultiplierNames[std::clamp(fg::MaxMultiplier(), 2, 4) - 2]);
            else return false;
            return true;
        }

        void Draw() {
            for (int i = 0; i < ROWS; i++) FillRow(i, BG);
            int row = 0;
            FillRow(row, BG_HEAD);
            static const char* const kTitles[] = {"xc3fsr", "xc3fsr > Game > Dynamic resolution", "xc3fsr > FSR settings",
                                                  "xc3fsr > Game settings", "xc3fsr > Mod settings", "xc3fsr > Debug", "xc3fsr > Game > Checkerboard resolution"};
            Text(1, row++, kTitles[page >= 0 && page < (int)std::size(kTitles) ? page : 0], FG);
            for (int i = scroll; i < itemCount && i < scroll + VISIBLE_ITEMS; i++, row++) {
                if (i == selected) FillRow(row, BG_SEL);
                Text(2, row, items[i].label, FG);
                char v[48];
                ValueText(items[i], v, sizeof(v));
                Text(29, row, v, FG_VAL);
                if (NowText(items[i], v, sizeof(v))) Text(44, row, v, FG_DIM);   // Reference 26.85
            }
            // Reference 26.41
            if (status[0] && frame < statusUntil) Text(1, row, status, FG_OK);
            else Text(1, row, itemCount > scroll + VISIBLE_ITEMS ? "  ... more below" : (scroll > 0 ? "  ... more above" : ""), FG_DIM);
            row++;
            // Reference 26.42
            static char infoText[16][64];
            uint32_t infoColor[16];
            int infoCount = 0;
            auto line_ = [&](const char* t, uint32_t c) {
                if (infoCount < 16) { nnlibc::Snprintf(infoText[infoCount], sizeof(infoText[infoCount]), "%s", t); infoColor[infoCount++] = c; }
            };
            char line[96];
            XDBG(DebugGpuLines(line_, line, sizeof(line));)   // Reference 26.43
            if (frameMs > 0.0f) {
                nnlibc::Snprintf(line, sizeof(line), "Frame %.1f ms (%.1f fps)", frameMs, 1000.0f / frameMs);
                line_(line, FG_DIM);
            }
            if (!fg::Enabled()) {
            } else if (fg::Active()) {
#ifdef XC3FSR_DEBUG
                nnlibc::Snprintf(line, sizeof(line), "Frame generation GPU time %.2f ms", fg::LastGpuUs() / 1000.0f);
                line_(line, FG_OK);
#else
                line_("Frame generation: running", FG_OK);
#endif
            } else {
                line_(fsr::Settings().fgOffNow ? "Frame generation: disabled temporarily" : fg::Failed() ? "Frame generation: FAILED (old shaders?" XDBG(" see log") ")" : "Frame generation: not running", FG_DIM);
            }
            XDBG(DebugLastLine(line_, line, sizeof(line), frame);)   // Reference 26.44
            if (const char* problem = fsr::Problem())   // Reference 26.45
                if (!XC3FSR_DEBUG_BUILD || !strncmp(problem, "config", 6)) line_(problem, FG_OK);
            if (fsr::RenderHeight() > 0) {
                const game::ViewSizes* cbv = game::IsXc3 && fsr::CheckerboardBoot() ? game::Sizes(game::DrManInstance()) : nullptr;   // Reference 26.112
                if (cbv && cbv->renderH > 0) nnlibc::Snprintf(line, sizeof(line), "Render %dx%d (CB) (%s)", cbv->renderW, cbv->renderH, fsr::Docked() ? "docked" : "handheld");
                else nnlibc::Snprintf(line, sizeof(line), "Render %dx%d (%s)", fsr::RenderWidth(), fsr::RenderHeight(), fsr::Docked() ? "docked" : "handheld");
                line_(line, FG_DIM);
            }
            {
                int r = ROWS - 1 - infoCount;
                int first = 0;
                if (r < row) { first = row - r; r = row; }   // Reference 26.46
                for (int i = first; i < infoCount; i++, r++) Text(1, r, infoText[i], infoColor[i]);
            }
            {   // Reference 26.89
                const ItemType t = selected < itemCount ? items[selected].type : IT_CLOSE;
                char hint[64];   // Reference 26.95
                nnlibc::Snprintf(hint, sizeof(hint), "%s%s", t == IT_PAGE ? "Up/Down select  A enter" : t >= IT_BACK ? "Up/Down select  A confirm"
                                                              : "Up/Down select  Left/Right change", page != 0 ? "  B back" : "");
                Text(1, ROWS - 1, hint, FG_DIM);
            }
        }

        // Reference 26.47
        constexpr int OV_COLS = 26, OV_ROWS = 6;   // Reference 26.48
        constexpr int OV_W = OV_COLS * FONT_W, OV_H = OV_ROWS * FONT_H;
        int ovRows[2] = {OV_ROWS, OV_ROWS};
        int DrawStats() {   // Reference 26.90
            for (int i = 0; i < OV_ROWS; i++) FillRow(i, BG);
            char line[64];
            int row = 0;
            if (frameMs > 0.0f) nnlibc::Snprintf(line, sizeof(line), "%5.1f fps %6.1f ms", 1000.0f / frameMs, frameMs);
            else nnlibc::Snprintf(line, sizeof(line), "fps: measuring");
            Text(1, row++, line, FG);
            const fsr::Config& c = fsr::Settings();
            const fsr::ProfileSnapshot& p = fsr::LastProfile();
            if (c.mode == fsr::MODE_FSR && p.valid) {   // Reference 26.49
                nnlibc::Snprintf(line, sizeof(line), "FSR %5.2f ms", p.totalUs / 1000.0f);
                Text(1, row++, line, FG_OK);
            }
            if (fg::Enabled() && c.mode == fsr::MODE_FSR) {   // Reference 26.113
                if (fg::Active()) nnlibc::Snprintf(line, sizeof(line), "FG  %5.2f ms", fg::LastGpuUs() / 1000.0f);
                else nnlibc::Snprintf(line, sizeof(line), "FG  %s", c.fgOffNow ? "disabled" : "waiting");
                Text(1, row++, line, FG_OK);
                // Reference 26.50
                static fg::Stats st{};
                static uint64_t statsTick = 0;
                const uint64_t now = Ticks();
                if (!statsTick || now - statsTick > 4 * 19200000ull) { fg::Stats old; fg::TakeStats(&old); statsTick = now; }   // Reference 26.51
                if (now - statsTick >= 19200000ull) {
                    fg::Stats raw{};
                    fg::TakeStats(&raw);
                    const double k = 19200000.0 / (double)(now - statsTick);
                    st = {(uint32_t)(raw.real * k + 0.5), (uint32_t)(raw.generated * k + 0.5), raw.genLate, raw.realLate, (uint32_t)(raw.plain * k + 0.5)};
                    statsTick = now;
                }
                if (st.real || st.generated || st.plain) {
                    nnlibc::Snprintf(line, sizeof(line), "real %2u + gen %3u /s", st.real + st.plain, st.generated);
                    Text(1, row++, line, FG_DIM);
                }
            }
            const game::ViewSizes* vs = game::IsXc3 && fsr::CheckerboardBoot() ? game::Sizes(game::DrManInstance()) : nullptr;
            if (vs && vs->renderH > 0) {   // Reference 26.114
                nnlibc::Snprintf(line, sizeof(line), "%dx%d (CB) %s", vs->renderW, vs->renderH, fsr::Docked() ? "docked" : "handheld");
                Text(1, row++, line, FG_DIM);
            } else if (fsr::RenderHeight() > 0) {
                nnlibc::Snprintf(line, sizeof(line), "%dx%d %s", fsr::RenderWidth(), fsr::RenderHeight(), fsr::Docked() ? "docked" : "handheld");
                Text(1, row++, line, FG_DIM);
            }
            if (fps::EventActive()) nnlibc::Snprintf(line, sizeof(line), "%s T%d cutscene %u", fps::Locked() ? "30 FPS" : "unlocked", fps::EventCategory(), fsr::CutsceneFrame());
            else if (const int forced = fps::Forced()) nnlibc::Snprintf(line, sizeof(line), "unlocked, vsync %d forced", forced);   // Reference 26.99
            else nnlibc::Snprintf(line, sizeof(line), "%s", fps::Locked() ? "30 FPS" : "unlocked");
            Text(1, row++, line, FG_DIM);
            return row;
        }

        // Reference 26.52
        constexpr size_t CMD_BYTES = 0x10000, CTRL_BYTES = 0x2000, PANEL_BYTES = (size_t)MAX_W * MAX_H * 4;
        // Reference 26.53
        constexpr int CMD_SLOTS = 3, PANELS = 2;
        constexpr size_t PANEL_STRIDE = (PANEL_BYTES + 0xFFF) & ~(size_t)0xFFF;
        constexpr size_t OV_STRIDE = ((size_t)OV_W * OV_H * 4 + 0xFFF) & ~(size_t)0xFFF;
        constexpr size_t GPU_BYTES_MENU = CMD_SLOTS * CMD_BYTES + PANELS * PANEL_STRIDE + PANELS * OV_STRIDE;
        constexpr int LABEL_PAD_X = 6, LABEL_PAD_Y = 2;
        constexpr size_t LABEL_BYTES = (((size_t)((sizeof("xc3fsr " XC3FSR_VERSION) - 1) * FONT_W + 2 * LABEL_PAD_X) * (FONT_H + 2 * LABEL_PAD_Y) * 4 + 0xFFF) & ~(size_t)0xFFF);
        constexpr size_t GPU_BYTES = GPU_BYTES_MENU + LABEL_BYTES;   // Reference 26.80
        uint8_t* gpuMemory = nullptr;   // Reference 26.54
        uint8_t* CmdStorage(int i) { return gpuMemory + (size_t)i * CMD_BYTES; }
        uint8_t* PanelStorage(int i) { return gpuMemory + CMD_SLOTS * CMD_BYTES + (size_t)i * PANEL_STRIDE; }
        uint8_t* OvStorage(int i) { return gpuMemory + CMD_SLOTS * CMD_BYTES + PANELS * PANEL_STRIDE + (size_t)i * OV_STRIDE; }
        alignas(64) uint8_t ctrlStorage[CMD_SLOTS][CTRL_BYTES];
        NVNmemoryPool cmdPool[CMD_SLOTS], panelPool[PANELS], ovPool[PANELS];
        int ovReader[PANELS] = {-1, -1};   // Reference 26.55
        NVNcommandBuffer cmdBuf[CMD_SLOTS];
        NVNsync sync[CMD_SLOTS];
        bool submitted[CMD_SLOTS] = {};
        int panelReader[PANELS] = {-1, -1};          // Reference 26.56
        int panelW[PANELS] = {}, panelH[PANELS] = {}, panelFormat[PANELS] = {-1, -1};   // Reference 26.57
        int lastDrawn = -1;
        int lastOv = -1;   // Reference 26.58
        bool gpuReady = false, gpuFailed = false;
        NVNtexture* windowTextures[8] = {};
        int windowTextureCount = 0;
        bool loggedNoTexture = false, loggedFormat = false;

        bool InitPool(NVNmemoryPool* pool, int flags, void* storage, size_t bytes) {
            NVNmemoryPoolBuilder b;
            nvn.MemoryPoolBuilderSetDefaults(&b);
            nvn.MemoryPoolBuilderSetDevice(&b, nvnhook::Device());
            nvn.MemoryPoolBuilderSetFlags(&b, flags);
            nvn.MemoryPoolBuilderSetStorage(&b, storage, (bytes + 0xFFF) & ~(size_t)0xFFF);
            return nvn.MemoryPoolInitialize(pool, &b);
        }

        bool InitGpu() {
            if (gpuReady) return true;
            if (gpuFailed) return false;
            NVNdevice* dev = nvnhook::Device();
            const int flags = NVN_MEMORY_POOL_FLAGS_CPU_UNCACHED | NVN_MEMORY_POOL_FLAGS_GPU_CACHED;
            bool ok = dev != nullptr && gpuMemory != nullptr;
            for (int i = 0; ok && !game::LogoOnly() && i < PANELS; i++) ok = InitPool(&panelPool[i], flags, PanelStorage(i), PANEL_STRIDE) && InitPool(&ovPool[i], flags, OvStorage(i), OV_STRIDE);
            for (int i = 0; ok && i < CMD_SLOTS; i++)
                ok = InitPool(&cmdPool[i], flags, CmdStorage(i), CMD_BYTES) && nvn.CommandBufferInitialize(&cmdBuf[i], dev) && nvn.SyncInitialize(&sync[i], dev);
            if (!ok) {
                XLOG("menu: GPU objects failed%s\n", gpuMemory ? "" : " (no memory: FSR's arena missing)");
                gpuFailed = true;
                return false;
            }
            gpuReady = true;
            XLOG("menu: ready\n");
            return true;
        }


        // Reference 26.73
        const char kLabel[] = "xc3fsr " XC3FSR_VERSION;
        constexpr int LABEL_W = (int)(sizeof(kLabel) - 1) * FONT_W + 2 * LABEL_PAD_X, LABEL_H = FONT_H + 2 * LABEL_PAD_Y;   // Reference 26.74
        NVNmemoryPool labelPool;
        int labelReader = -1, labelFormat = -1;   // Reference 26.75
        bool labelReady = false;

        bool InitLabel() {   // Reference 26.81
            if (labelReady) return true;
            const int flags = NVN_MEMORY_POOL_FLAGS_CPU_UNCACHED | NVN_MEMORY_POOL_FLAGS_GPU_CACHED;
            if (!gpuMemory || !InitPool(&labelPool, flags, gpuMemory + (game::LogoOnly() ? CMD_SLOTS * CMD_BYTES : GPU_BYTES_MENU), LABEL_BYTES)) return false;
            labelReady = true;
            return true;
        }

        bool TitleShown() { return titleFrame && (int)(frame - titleFrame) <= 3 && (game::IsXc3 || !fps::Cutscene()); }   // Reference 26.76

        // Reference 26.77
        void BlendPixel(uint32_t* p, int value, int a) {
            uint32_t v = *p;
            if (targetFormat == NVN_FORMAT_RGB10A2) {
                for (int c = 0; c < 3; c++) {
                    const int s = 10 * c, old = (int)((v >> s) & 0x3FF), t = value * 1023 / 255;
                    v = (v & ~(0x3FFu << s)) | ((uint32_t)((old * (255 - a) + t * a) / 255) << s);
                }
            } else {
                for (int c = 0; c < 3; c++) {
                    const int s = 8 * c, old = (int)((v >> s) & 0xFF);
                    v = (v & ~(0xFFu << s)) | ((uint32_t)((old * (255 - a) + value * a) / 255) << s);
                }
            }
            *p = v;
        }
        void DrawLabel(uint32_t* px) {   // Reference 26.78
            const bool red = game::LogoOnly();   // Reference 26.116
            const uint32_t box = targetFormat == NVN_FORMAT_RGB10A2 ? (red ? 0xC0000300u : 0xC0000000u) : (red ? 0xFF0000C0u : 0xFF000000u);
            for (int i = 0; i < LABEL_W * LABEL_H; i++) px[i] = box;
            for (int i = 0; kLabel[i]; i++) {
                const int ch = (unsigned char)kLabel[i];
                if (ch <= FONT_FIRST || ch >= FONT_FIRST + FONT_COUNT) continue;
                const uint8_t* glyph = &kFont[(ch - FONT_FIRST) * FONT_W * FONT_H];
                for (int gy = 0; gy < FONT_H; gy++) for (int gx = 0; gx < FONT_W; gx++)
                    if (const int a = glyph[gy * FONT_W + gx]) BlendPixel(&px[(gy + LABEL_PAD_Y) * LABEL_W + LABEL_PAD_X + i * FONT_W + gx], 255, a);
            }
        }
    }

    void Init() {
        if (!XC3FSR_MENU) return;
        TitleMenuUpdate::InstallAtOffset(game::TitleMenu_Update);   // Reference 26.79
        if (game::LogoOnly()) return;   // Reference 26.117
        // Reference 26.59
        const uintptr_t full = nvnhook::FindSymbol("_ZN2nn3hid12GetNpadStateEPNS0_16NpadFullKeyStateERKj");
        const uintptr_t handheld = nvnhook::FindSymbol("_ZN2nn3hid12GetNpadStateEPNS0_17NpadHandheldStateERKj");
        const uintptr_t joyDual = nvnhook::FindSymbol("_ZN2nn3hid12GetNpadStateEPNS0_16NpadJoyDualStateERKj");
        if (full && handheld && joyDual) {
            PadFullKey::InstallAtPtr(full);
            PadHandheld::InstallAtPtr(handheld);
            PadJoyDual::InstallAtPtr(joyDual);
            padHooked = true;
        } else {
            XLOG("menu: pad functions not found (%lx %lx %lx), menu can't block the game's input\n", (unsigned long)full, (unsigned long)handheld, (unsigned long)joyDual);
        }
    }

    size_t GpuBytes() { return game::LogoOnly() ? CMD_SLOTS * CMD_BYTES + LABEL_BYTES : GPU_BYTES; }   // Reference 26.118
    void SetGpuMemory(void* memory) { gpuMemory = static_cast<uint8_t*>(memory); }

    bool Visible() { return open; }

    uint64_t RawHeld() {
        if (!padHooked) return pad::Held();
        nn::hid::NpadFullKeyState full{};
        nn::hid::NpadHandheldState handheld{};
        nn::hid::NpadJoyDualState joyDual{};   // Reference 26.100
        const uint32_t player1 = 0, handheldId = 0x20;
        PadFullKey::Orig(&full, player1);
        PadHandheld::Orig(&handheld, handheldId);
        PadJoyDual::Orig(&joyDual, player1);
        return full.buttons | handheld.buttons | joyDual.buttons;
    }

    void OnWindowTextures(int count, NVNtexture* const* textures) {
        windowTextureCount = 0;
        for (int i = 0; i < count && i < 8; i++) windowTextures[windowTextureCount++] = textures[i];
        XLOG("menu: window has %d textures\n", windowTextureCount);
    }

    namespace { NVNcopyRegion drawnRects[3]; int drawnCount = 0; }
    int DrawnRects(NVNcopyRegion* out, int max) {
        int n = drawnCount < max ? drawnCount : max;
        for (int i = 0; i < n; i++) out[i] = drawnRects[i];
        return n;
    }

    void OnPresent(NVNqueue* queue, NVNwindow* window, int index) {
        (void)window;
        drawnCount = 0;
        if (!XC3FSR_MENU) return;
        frame++;
        CountFrame();
        if (!nvnhook::ProcsReady()) return;
        const bool logoOnly = game::LogoOnly();   // Reference 26.119
        if (!logoOnly) HandleInput();
        const bool stats = !logoOnly && fsr::Settings().statsOverlay != 0;
        const bool label = TitleShown();
        if (!open && !stats && !label) return;
        if (index < 0 || index >= windowTextureCount) {
            if (!loggedNoTexture) { XLOG("menu: present index %d, %d window textures known: nothing to draw on\n", index, windowTextureCount); loggedNoTexture = true; }
            return;
        }
        NVNtexture* tex = windowTextures[index];
        if (!InitGpu()) return;
        auto done = [](int i) { return !submitted[i] || nvn.SyncWait(&sync[i], 0) != NVN_SYNC_WAIT_RESULT_TIMEOUT_EXPIRED; };
        int slot = -1;   // Reference 26.60
        for (int i = 0; i < CMD_SLOTS && slot < 0; i++) if (done(i)) slot = i;
        if (slot < 0) {   // Reference 26.61
            slot = 0;
            nvn.SyncWait(&sync[slot], ~0ull);
        }

        const int texW = nvn.TextureGetWidth(tex), texH = nvn.TextureGetHeight(tex), format = nvn.TextureGetFormat(tex);
        if (!FormatSupported(format)) {
            if (!loggedFormat) { XLOG("menu: window format 0x%x not handled\n", format); loggedFormat = true; }
            return;
        }
        targetFormat = format;
        scale = 1;
        const int cropY = fsr::WindowCropY();   // Reference 26.62
        const int visibleW = fsr::WindowCropped() ? 1280 : texW;

        // Reference 26.63
        int p = -1, x0 = 16, y0 = 16 + cropY;
        if (open) {
            canvasW = COLS * FONT_W; canvasH = ROWS * FONT_H;
            if (x0 + canvasW <= texW && y0 + canvasH <= texH) {
                for (int i = 0; i < PANELS && p < 0; i++) if (i != lastDrawn && (panelReader[i] < 0 || done(panelReader[i]))) p = i;   // Reference 26.64
                if (p < 0 && lastDrawn >= 0 && done(panelReader[lastDrawn])) p = lastDrawn;
                if (p >= 0) {
                    target = reinterpret_cast<uint32_t*>(nvn.MemoryPoolMap(&panelPool[p]));
                    if (target) {
                        Draw();
                        panelW[p] = canvasW; panelH[p] = canvasH; panelFormat[p] = format;
                        lastDrawn = p;
                    } else p = -1;
                } else {
                    p = lastDrawn;   // Reference 26.65
                    if (p >= 0 && (panelW[p] != canvasW || panelH[p] != canvasH || panelFormat[p] != format)) p = -1;
                }
            }
        }
        // Reference 26.66
        int q = -1;
        const int ox = visibleW - OV_W - 16, oy = 16 + cropY;
        if (stats && ox >= 0 && oy + OV_H <= texH) {
            for (int i = 0; i < PANELS && q < 0; i++) if (i != lastOv && (ovReader[i] < 0 || done(ovReader[i]))) q = i;
            if (q < 0 && lastOv >= 0 && done(ovReader[lastOv])) q = lastOv;
            if (q >= 0) {
                target = reinterpret_cast<uint32_t*>(nvn.MemoryPoolMap(&ovPool[q]));
                if (target) { canvasW = OV_W; canvasH = OV_H; ovRows[q] = DrawStats(); lastOv = q; } else q = -1;
            } else q = lastOv;   // Reference 26.67
        }
        // Reference 26.82
        bool lp = false;
        int lx = 0, ly = 0;
        if (label && InitLabel()) {
            const int visibleH = fsr::WindowCropped() ? 720 : texH;
            lx = visibleW * 1256 / 1280 - LABEL_W + LABEL_PAD_X; ly = cropY + visibleH * 632 / 720 - LABEL_H + LABEL_PAD_Y;
            if (lx >= 0 && ly >= 0 && lx + LABEL_W <= texW && ly + LABEL_H <= texH) {
                if (labelFormat != format && (labelReader < 0 || done(labelReader))) {   // Reference 26.83
                    if (uint32_t* out = reinterpret_cast<uint32_t*>(nvn.MemoryPoolMap(&labelPool))) { DrawLabel(out); labelFormat = format; }
                }
                lp = labelFormat == format;
            }
        }
        if (p < 0 && q < 0 && !lp) return;
        if (!loggedFormat) { XLOG("menu: drawing on %dx%d format 0x%x flags 0x%x\n", texW, texH, format, nvn.TextureGetFlags(tex)); loggedFormat = true; }

        NVNcommandBuffer* cb = &cmdBuf[slot];
        nvn.CommandBufferAddCommandMemory(cb, &cmdPool[slot], 0, CMD_BYTES);
        nvn.CommandBufferAddControlMemory(cb, ctrlStorage[slot], CTRL_BYTES);
        nvn.CommandBufferBeginRecording(cb);
        nvn.CommandBufferBarrier(cb, NVN_BARRIER_ORDER_FRAGMENTS_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT);
        if (lp) {   // Reference 26.84
            labelReader = slot;
            NVNcopyRegion region{lx, ly, 0, LABEL_W, LABEL_H, 1};
            nvn.CommandBufferCopyBufferToTexture(cb, nvn.MemoryPoolGetBufferAddress(&labelPool), tex, nullptr, &region, 0);
            drawnRects[drawnCount++] = region;
        }
        if (p >= 0) {
            panelReader[p] = slot;
            NVNcopyRegion region{x0, y0, 0, panelW[p], panelH[p], 1};
            nvn.CommandBufferCopyBufferToTexture(cb, nvn.MemoryPoolGetBufferAddress(&panelPool[p]), tex, nullptr, &region, 0);
            drawnRects[drawnCount++] = region;
        }
        if (q >= 0) {
            ovReader[q] = slot;
            NVNcopyRegion region{ox, oy, 0, OV_W, ovRows[q] * FONT_H, 1};
            nvn.CommandBufferCopyBufferToTexture(cb, nvn.MemoryPoolGetBufferAddress(&ovPool[q]), tex, nullptr, &region, 0);
            drawnRects[drawnCount++] = region;
        }
        nvn.CommandBufferBarrier(cb, NVN_BARRIER_ORDER_PRIMITIVES_BIT | NVN_BARRIER_ORDER_FRAGMENTS_BIT | NVN_BARRIER_INVALIDATE_TEXTURE_BIT);
        const NVNcommandHandle handle = nvn.CommandBufferEndRecording(cb);
        nvn.QueueSubmitCommands(queue, 1, &handle);
        nvn.QueueFenceSync(queue, &sync[slot], NVN_SYNC_CONDITION_ALL_GPU_COMMANDS_COMPLETE, 0);
        submitted[slot] = true;
    }
}
