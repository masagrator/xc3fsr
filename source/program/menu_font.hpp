#pragma once
// Reference 28.1
#include <cstdint>
namespace menu { constexpr int FONT_W = 11, FONT_H = 22, FONT_FIRST = 32, FONT_COUNT = 95;
inline constexpr uint8_t kFont[FONT_COUNT * FONT_W * FONT_H] = {
#embed "menu_font.glyphs"
};
static_assert(sizeof(kFont) == FONT_COUNT * FONT_W * FONT_H);
}
