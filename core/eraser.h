#pragma once
#include <optional>
#include <utility>
#include <vector>

#include "core/camera.h"
#include "core/stroke.h"

constexpr float kEraserRadiusPx = 16;
constexpr float kEraserRadii[] = {8, kEraserRadiusPx, 36};
constexpr int kEraserSizeCount = 3;

// What is left of each stroke that an eraser touches on its way over the screen, as
// Document::replaceStrokes takes it. Ink hidden behind a face stays.
std::vector<std::pair<size_t, std::vector<Stroke>>> eraseInk(const Camera& camera,
                                                             const std::vector<Stroke>& strokes,
                                                             const std::vector<Face>& faces,
                                                             const std::vector<Vec2>& path,
                                                             float radius = kEraserRadiusPx);
