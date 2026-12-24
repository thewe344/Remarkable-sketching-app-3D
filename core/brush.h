#pragma once
#include <cstdint>

// What a stroke looks like. Stored in sketches by number, so only add at the end.
enum class Brush : uint32_t { Pen, Fineliner, Pencil, Paint, Marker, Charcoal };
constexpr int kBrushes = 6;
constexpr const char* kBrushNames[kBrushes] = {"PEN", "FINELINER", "PENCIL", "BRUSH", "MARKER", "CHARCOAL"};

// Widths to choose from, as multiples of the brush's own.
constexpr float kBrushSizes[] = {0.6f, 1.0f, 2.0f, 4.0f};
constexpr int kBrushSizeCount = 4;

// Greys for surfaces, from paper white to black.
constexpr float kTones[] = {0.0f, 0.15f, 0.35f, 0.6f, 1.0f};
constexpr int kToneCount = 5;
constexpr const char* kToneNames[kToneCount] = {"WHITE", "LIGHT", "MIDDLE", "DARK", "BLACK"};
