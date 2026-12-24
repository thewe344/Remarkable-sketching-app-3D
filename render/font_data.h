#pragma once
#include <cstdint>

struct Glyph {
    uint32_t offset;  // into the bits; rows start on whole bytes, leftmost pixel first
    uint8_t width, height;
    int8_t x, y;      // of the top left corner, from the pen and the top of the capitals
    uint8_t advance;
};
struct FontData {
    const uint8_t* bits;
    const Glyph* glyphs;  // of the characters 32 to 126
    int height;           // of the capitals
};
extern const FontData kFonts[];  // by Font
