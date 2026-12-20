// Mean orbital elements ("GP data"), the input of the SGP4 orbit model, and their file formats.
#pragma once

#include <string>
#include <vector>

namespace iss {

inline constexpr int kIssCatalogNumber = 25544;

struct Elements {
    std::string name;
    int         catalog_number = 0;
    double      epoch          = 0.0;  // UTC, seconds since 1970
    double      inclination    = 0.0;  // degrees
    double      raan           = 0.0;  // right ascension of the ascending node, degrees
    double      eccentricity   = 0.0;
    double      arg_perigee    = 0.0;  // degrees
    double      mean_anomaly   = 0.0;  // degrees
    double      mean_motion    = 0.0;  // revolutions per day
    double      bstar          = 0.0;  // drag term, per Earth radius
};

// Reads every element set in `text`, which is either CelesTrak's CSV format (recognised by its
// header line) or two-line element sets, with or without name lines. Sets that are damaged (a
// wrong checksum, a missing field) are skipped.
std::vector<Elements> parse_elements(const std::string& text);

// Finds the ISS in `text`; the newest set if there are several. Throws std::runtime_error, saying
// what is wrong, if it is not there.
Elements parse_iss_elements(const std::string& text);

}  // namespace iss
