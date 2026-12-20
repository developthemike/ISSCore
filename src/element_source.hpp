// Gets the ISS's current orbital elements: from CelesTrak, or from a file.
#pragma once

#include <string>

#include "elements.hpp"

namespace iss {

struct LoadedElements {
    Elements    elements;
    std::string origin;   // "CelesTrak" or the name of the file
    std::string warning;  // why these are not the latest elements; empty if they are
};

// CelesTrak looks for new data every 2 hours and asks programs not to download more often.
inline constexpr double kRefreshInterval = 2.0 * 3600.0;  // seconds

// Uses the copy from the last download if that is under 2 hours old, and otherwise downloads a
// new one, which can take up to 20 seconds. If that fails, falls back to the old copy with a
// warning. Throws std::runtime_error, with just the reason, if there is no old copy either.
LoadedElements load_current_elements();

// Reads a file in any format parse_elements() knows. Throws std::runtime_error.
LoadedElements load_elements_file(const std::string& path);

}  // namespace iss
