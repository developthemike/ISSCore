// The built-in map of the world: outlines and cities from Natural Earth (public domain), compiled
// in from data/map.bin. tools/make_map_data.py makes that file and describes its format.
#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <vector>

namespace iss {

// In the order of the file. The first three are polygons, the others lines.
enum MapLayer { kLand, kUrban, kLakes, kRivers, kStates, kCountries, kMapLayers };

struct MapPoint {
    float longitude, latitude;  // degrees
};

// A line, or one ring of a polygon. Outer rings run counter-clockwise and holes clockwise.
struct MapPath {
    int    rank;                       // the lower, the more important
    size_t first, count;               // in MapData::points
    float  west, east, south, north;   // degrees
};

struct City {
    std::string name;
    float       longitude, latitude;  // degrees
    int         population;           // thousands
};

struct MapData {
    std::vector<MapPoint>                         points;
    std::array<std::vector<MapPath>, kMapLayers>  layers;
    std::vector<City>                             cities;  // the largest first
};

// Decoded the first time it is called, which takes a few milliseconds.
const MapData& map_data();

}  // namespace iss
