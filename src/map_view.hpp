// The two maps of the window: the ISS's track around the world, and the observer's surroundings.
#pragma once

#include <optional>
#include <vector>

#include "charts.hpp"
#include "map_raster.hpp"

namespace iss {

// A picture on the graphics card.
class Texture {
public:
    Texture() = default;
    ~Texture();
    Texture(const Texture&)            = delete;
    Texture& operator=(const Texture&) = delete;

    void        upload(const Image& image);
    ImTextureID id() const { return static_cast<ImTextureID>(name_); }

private:
    unsigned name_ = 0;
};

// A map background with functions to draw on it. The background is redrawn only when the view
// changes.
class MapCanvas {
public:
    // Draws the background with its top left corner at `origin`. Sizes in `view` are in layout
    // units, of which each has `pixel_ratio` pixels. Until end(), drawing is clipped to the map.
    void begin(ImDrawList* draw, ImVec2 origin, const MapView& view, bool detailed);
    void end();

    const MapView& view() const { return view_; }
    ImVec2         at(const Geodetic& place) const;
    bool           contains(ImVec2 point, float margin = 0.0f) const;

    // A line along places on the ground. It continues across the date line.
    void line(const std::vector<Geodetic>& places, ImU32 color, float thickness, bool closed = false);
    // The area within `radius` km of a place, as an outline and, if `fill` is not 0, filled.
    void circle(const Geodetic& centre, double radius, ImU32 outline, ImU32 fill, float thickness = 1.0f);
    // Darkens the part of the world where it is night.
    void night(double time);

private:
    template <typename Draw>
    void for_each_copy(const std::vector<Geodetic>& places, const Draw& draw);

    ImDrawList*            draw_ = nullptr;
    ImVec2                 origin_;
    MapView                view_;
    Texture                background_, shade_;
    std::optional<MapView> drawn_;  // the view in background_, in pixels
    double                 shaded_at_ = -1.0e9;
};

// Both fill the rectangle of `size` at the cursor. `pass` and `observer` may be missing.
struct MapInput {
    const Sgp4*     orbit    = nullptr;
    const Observer* observer = nullptr;
    const Pass*     pass     = nullptr;  // the one to highlight
    int             pass_number = 0;
    double          now  = 0.0;
    Zone            zone = Zone::Local;
    std::optional<double> cursor;        // a time to mark on the track
};

void draw_world_map(MapCanvas& canvas, const MapInput& in, ImVec2 size);

// `radius` is the distance in km from the observer to the nearest edge; the mouse wheel changes it.
void draw_local_map(MapCanvas& canvas, const MapInput& in, ImVec2 size, double& radius);

}  // namespace iss
