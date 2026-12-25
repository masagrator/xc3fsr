#!/usr/bin/env python3
# Reference 60.1
import os, sys
from PIL import Image, ImageDraw, ImageFont
W, H, SIZE = (int(v) for v in sys.argv[2:5]) if len(sys.argv) > 4 else (11, 22, 18)
font = ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf', SIZE)
rows = []
for c in range(32, 127):
    img = Image.new('L', (W, H), 0)
    ImageDraw.Draw(img).text((0, 0), chr(c), fill=255, font=font)
    rows.append(list(img.tobytes()))
# Reference 60.2
out = sys.argv[1]
with open(os.path.join(os.path.dirname(out), 'menu_font.glyphs'), 'wb') as f:
    for g in rows: f.write(bytes(g))
with open(out, 'w') as f:
    f.write('#pragma once\n// Reference 28.1\n')
    f.write('#include <cstdint>\nnamespace menu { constexpr int FONT_W = %d, FONT_H = %d, FONT_FIRST = 32, FONT_COUNT = 95;\n' % (W, H))
    f.write('inline constexpr uint8_t kFont[FONT_COUNT * FONT_W * FONT_H] = {\n#embed "menu_font.glyphs"\n};\n')
    f.write('static_assert(sizeof(kFont) == FONT_COUNT * FONT_W * FONT_H);\n}\n')
