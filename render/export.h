#pragma once
#include <string>

#include "core/document.h"
#include "render/canvas.h"

// A black and white PNG file.
std::string encodePng(const Canvas& canvas);

// A sketch as a Wavefront OBJ model: ink as thin tubes, shapes as faces. `materials` is
// the name of the file that goes with it.
std::string encodeObj(const Document& document, const std::string& materials);
std::string objMaterials();

// Replaces a file in one step. False if that failed.
bool writeFile(const std::string& path, const std::string& data);
