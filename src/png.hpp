#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace iss {

// Writes an RGB image (rows top to bottom, 3 bytes per pixel) as an uncompressed PNG.
bool write_png(const std::string& path, int width, int height, const std::vector<uint8_t>& rgb);

}  // namespace iss
