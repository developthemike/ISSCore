#include "map_data.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <stdexcept>

extern const unsigned char map_bin[];
extern const std::size_t   map_bin_size;

namespace iss {

namespace {

class Reader {
public:
    Reader(const unsigned char* data, size_t size) : next_(data), end_(data + size) {}

    unsigned char byte()
    {
        if (next_ == end_)
            throw std::runtime_error("the built-in map is damaged");
        return *next_++;
    }
    uint32_t varint()
    {
        uint32_t value = 0;
        for (int shift = 0; shift < 32; shift += 7) {
            const unsigned char b = byte();
            value |= static_cast<uint32_t>(b & 0x7F) << shift;
            if (b < 0x80)
                break;
        }
        return value;
    }
    int32_t zigzag()
    {
        const uint32_t v = varint();
        return static_cast<int32_t>(v >> 1) ^ -static_cast<int32_t>(v & 1);
    }

private:
    const unsigned char* next_;
    const unsigned char* end_;
};

constexpr float kStepsPerDegree = 1000.0f;

MapData decode()
{
    static constexpr char kMagic[] = "ISSMAP1\n";
    Reader in(map_bin, map_bin_size);
    for (const char* c = kMagic; *c; ++c)
        if (in.byte() != static_cast<unsigned char>(*c))
            throw std::runtime_error("the built-in map has the wrong format");

    MapData map;
    if (in.varint() != kMapLayers)
        throw std::runtime_error("the built-in map has the wrong layers");
    for (std::vector<MapPath>& layer : map.layers) {
        const uint32_t paths = in.varint();
        for (uint32_t p = 0; p < paths; ++p) {
            MapPath path{static_cast<int>(in.varint()), map.points.size(), in.varint(), 360.0f, -360.0f, 90.0f, -90.0f};
            int32_t x = 0, y = 0;
            for (size_t i = 0; i < path.count; ++i) {
                x += in.zigzag();
                y += in.zigzag();
                const MapPoint point{static_cast<float>(x) / kStepsPerDegree, static_cast<float>(y) / kStepsPerDegree};
                map.points.push_back(point);
                path.west  = std::min(path.west, point.longitude);
                path.east  = std::max(path.east, point.longitude);
                path.south = std::min(path.south, point.latitude);
                path.north = std::max(path.north, point.latitude);
            }
            layer.push_back(path);
        }
    }
    const uint32_t cities = in.varint();
    for (uint32_t i = 0; i < cities; ++i) {
        City city;
        city.longitude = static_cast<float>(in.zigzag()) / kStepsPerDegree;
        city.latitude  = static_cast<float>(in.zigzag()) / kStepsPerDegree;
        in.varint();  // rank: the cities are already in order of importance
        city.population = static_cast<int>(in.varint());
        for (uint32_t n = in.varint(); n > 0; --n)
            city.name += static_cast<char>(in.byte());
        map.cities.push_back(std::move(city));
    }
    return map;
}

}  // namespace

const MapData& map_data()
{
    static const MapData map = decode();
    return map;
}

}  // namespace iss
