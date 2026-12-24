#pragma once
#include <optional>
#include <string>

#include "core/camera.h"
#include "core/document.h"

// A sketch as stored on disk: the drawing and the view it was left in, not the undo
// history. Little-endian binary; see file.cpp for the layout.
struct Sketch {
    Document document;
    float yaw = 0, pitch = 0;
    float scale = 1;  // relative to the smaller side of the screen
    Vec3 target;

    static Sketch from(const Document& document, const Camera& camera);
    // The stored view, on a screen of this size.
    Camera camera(int width, int height) const;
};

std::string encodeSketch(const Sketch& sketch);
// Nothing if the data is damaged or from a newer version.
std::optional<Sketch> decodeSketch(const std::string& data);

// Replaces the file in one step, so that a crash leaves the old or the new version.
bool saveSketch(const std::string& path, const Sketch& sketch);
std::optional<Sketch> loadSketch(const std::string& path);
