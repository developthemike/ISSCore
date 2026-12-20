// Draws the built-in map into an image.
#pragma once

#include <cstdint>
#include <vector>

#include "geodesy.hpp"
#include "map_data.hpp"

namespace iss {

// Which part of the world a map shows, in an equirectangular projection: pixels are proportional
// to degrees of longitude and latitude.
struct MapView {
    double longitude = 0.0, latitude = 0.0;  // of the centre, degrees
    double x_scale = 1.0, y_scale = 1.0;     // pixels per degree
    int    width = 0, height = 0;            // pixels

    bool operator==(const MapView&) const = default;

    // The whole world, 360 x 180 degrees.
    static MapView world(int width, int height);
    // `radius` km to the nearest edges around a place, with distances true to scale at the centre.
    static MapView around(const Geodetic& place, double radius, int width, int height);

    // Pixel coordinates from the top left corner, using the copy of the longitude that is nearest
    // to the centre.
    double x(double longitude) const;
    double y(double latitude) const { return height / 2.0 - (latitude - this->latitude) * y_scale; }
};

struct Image {
    int                  width = 0, height = 0;
    std::vector<uint8_t> rgba;  // rows from top to bottom
};

struct MapColors {
    uint32_t sea, land, urban, lake, river, state, country;  // 0xRRGGBB
};

// `detailed` adds urban areas, rivers and state borders, for views of a region. `line_width` is
// in pixels.
Image draw_map(const MapView& view, const MapColors& colors, bool detailed, float line_width);

}  // namespace iss
