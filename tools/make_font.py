#!/usr/bin/env python3
"""Writes render/font_data.cpp from TrueType files: black and white letters, ready to copy.

    tools/make_font.py small.ttf body.ttf title.ttf > render/font_data.cpp

The checked-in file was made from Inter 600, 500 and 700 (npm package @fontsource/inter
5.3.2, latin, converted from woff2). Needs Pillow.
"""
import sys
from PIL import Image, ImageDraw, ImageFont

SIZES = [("Small", 25), ("Body", 31), ("Title", 58)]
THRESHOLD = 120  # of 255 parts of ink, above which a pixel is black

print("// Made by tools/make_font.py from Inter; see third_party/inter/LICENSE.txt.")
print('#include "render/font_data.h"\n')
tables = []
for (name, size), path in zip(SIZES, sys.argv[1:]):
    font = ImageFont.truetype(path, size)
    ascent, descent = font.getmetrics()
    top = ascent - font.getbbox("H", anchor="ls")[3] + font.getbbox("H", anchor="ls")[1]
    cap = -font.getbbox("H", anchor="ls")[1]
    bits, glyphs = [], []
    for code in range(32, 127):
        c = chr(code)
        x0, y0, x1, y1 = font.getbbox(c, anchor="ls")
        w, h = max(x1 - x0, 0), max(y1 - y0, 0)
        offset = len(bits) // 8
        if w and h:
            image = Image.new("L", (w, h), 0)
            ImageDraw.Draw(image).text((-x0, -y0), c, font=font, fill=255, anchor="ls")
            for y in range(h):
                row = [int(image.getpixel((x, y)) > THRESHOLD) for x in range(w)]
                bits += row + [0] * (-w % 8)
        # Positions are from the top of the capital letters.
        glyphs.append((offset, w, h, x0, y0 + cap, round(font.getlength(c))))
    data = [sum(b << (7 - i) for i, b in enumerate(bits[k:k + 8])) for k in range(0, len(bits), 8)]
    print(f"static const uint8_t k{name}Bits[] = {{")
    for k in range(0, len(data), 24):
        print("    " + ",".join(map(str, data[k:k + 24])) + ",")
    print("};")
    print(f"static const Glyph k{name}Glyphs[] = {{")
    for k in range(0, len(glyphs), 5):
        print("    " + " ".join("{%d,%d,%d,%d,%d,%d}," % g for g in glyphs[k:k + 5]))
    print("};\n")
    tables.append(f"    {{k{name}Bits, k{name}Glyphs, {cap}}},")
print("const FontData kFonts[] = {")
print("\n".join(tables))
print("};")
