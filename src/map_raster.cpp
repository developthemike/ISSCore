#include "map_raster.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace iss {

namespace {

// Fills polygons with smooth edges. Every edge adds the area it covers to the pixels it crosses;
// adding these up along a row then gives how much of each pixel is inside. Rings that run the
// other way subtract, which makes holes.
class Coverage {
public:
    Coverage(int width, int height)
        : width_(width), height_(height), stride_(static_cast<size_t>(width) + 2), areas_(stride_ * static_cast<size_t>(height))
    {
    }

    void add_edge(float x0, float y0, float x1, float y1)
    {
        float direction = 1.0f;
        if (y0 > y1) {
            std::swap(x0, x1);
            std::swap(y0, y1);
            direction = -1.0f;
        }
        if (y0 == y1 || y1 <= 0.0f || y0 >= static_cast<float>(height_))
            return;
        const float slope = (x1 - x0) / (y1 - y0);
        const float limit = std::min(y1, static_cast<float>(height_));
        for (int row = std::max(0, static_cast<int>(y0)); static_cast<float>(row) < limit; ++row) {
            const float top    = std::max(y0, static_cast<float>(row));
            const float bottom = std::min(y1, static_cast<float>(row + 1));
            add_span(row, x0 + (top - y0) * slope, x0 + (bottom - y0) * slope, (bottom - top) * direction);
        }
    }

    void add_line(float x0, float y0, float x1, float y1, float width)
    {
        const float length = std::hypot(x1 - x0, y1 - y0);
        if (length <= 0.0f)
            return;
        const float nx = (y1 - y0) / length * width / 2.0f, ny = (x0 - x1) / length * width / 2.0f;
        add_edge(x0 + nx, y0 + ny, x1 + nx, y1 + ny);
        add_edge(x1 + nx, y1 + ny, x1 - nx, y1 - ny);
        add_edge(x1 - nx, y1 - ny, x0 - nx, y0 - ny);
        add_edge(x0 - nx, y0 - ny, x0 + nx, y0 + ny);
    }

    // Blends `color` into the image wherever something was added, and starts afresh.
    void paint(Image& image, uint32_t color)
    {
        const float channels[3] = {static_cast<float>(color >> 16 & 255), static_cast<float>(color >> 8 & 255),
                                   static_cast<float>(color & 255)};
        for (int row = 0; row < height_; ++row) {
            float*   area  = &areas_[static_cast<size_t>(row) * stride_];
            uint8_t* pixel = &image.rgba[static_cast<size_t>(row) * static_cast<size_t>(width_) * 4];
            float    sum   = 0.0f;
            for (int x = 0; x < width_; ++x, pixel += 4) {
                sum += area[x];
                const float inside = std::min(std::abs(sum), 1.0f);
                if (inside < 1.0f / 256.0f)
                    continue;
                for (int c = 0; c < 3; ++c)
                    pixel[c] = static_cast<uint8_t>(static_cast<float>(pixel[c]) * (1.0f - inside) +
                                                    channels[c] * inside + 0.5f);
            }
        }
        std::fill(areas_.begin(), areas_.end(), 0.0f);
    }

private:
    // The part of an edge within one row of pixels, going from xa to xb while it descends by
    // `height` (negative for an edge that runs upwards).
    void add_span(int row, float xa, float xb, float height)
    {
        float*      area  = &areas_[static_cast<size_t>(row) * stride_];
        const float right = static_cast<float>(width_);
        if (xa > xb)
            std::swap(xa, xb);
        xa = std::clamp(xa, 0.0f, right);
        xb = std::clamp(xb, 0.0f, right);
        const int first = static_cast<int>(xa), last = static_cast<int>(std::ceil(xb));
        if (last <= first + 1) {
            const float middle = 0.5f * (xa + xb) - static_cast<float>(first);
            area[first] += height * (1.0f - middle);
            area[first + 1] += height * middle;
            return;
        }
        // `covered` is the part of the pixel to the right of the edge, averaged over the span.
        const float per_pixel = 1.0f / (xb - xa);
        float       before    = 0.0f;
        for (int x = first; x < last; ++x) {
            const float from = std::max(xa, static_cast<float>(x)), to = std::min(xb, static_cast<float>(x + 1));
            const float passed  = (from - xa) * per_pixel;                // of the edge, left of this pixel
            const float within  = (to - from) * per_pixel;
            const float covered = passed + within * (static_cast<float>(x + 1) - 0.5f * (from + to));
            area[x] += height * (covered - before);
            before = covered;
        }
        area[last] += height * (1.0f - before);
    }

    int                width_, height_;
    size_t             stride_;
    std::vector<float> areas_;
};

// Calls draw(x, y, next_x, next_y) for every piece of every path that is in view.
template <typename Draw>
void for_each_piece(const MapView& view, MapLayer layer, bool closed, int max_rank, const Draw& draw)
{
    const MapData& map        = map_data();
    const double   half_width = view.width / 2.0 / view.x_scale, half_height = view.height / 2.0 / view.y_scale;
    for (const MapPath& path : map.layers[layer]) {
        if (path.rank > max_rank || path.south > view.latitude + half_height || path.north < view.latitude - half_height)
            continue;
        // The world repeats every 360 degrees: a view across the date line shows two copies.
        for (const double shift : {-360.0, 0.0, 360.0}) {
            if (path.west + shift > view.longitude + half_width || path.east + shift < view.longitude - half_width)
                continue;
            const auto x = [&](size_t i) {
                return static_cast<float>((map.points[path.first + i].longitude + shift - view.longitude) * view.x_scale +
                                          view.width / 2.0);
            };
            const auto y = [&](size_t i) { return static_cast<float>(view.y(map.points[path.first + i].latitude)); };
            for (size_t i = 1; i < path.count; ++i)
                draw(x(i - 1), y(i - 1), x(i), y(i));
            if (closed)
                draw(x(path.count - 1), y(path.count - 1), x(0), y(0));
        }
    }
}

}  // namespace

MapView MapView::world(int width, int height)
{
    return {0.0, 0.0, width / 360.0, height / 180.0, width, height};
}

MapView MapView::around(const Geodetic& place, double radius, int width, int height)
{
    constexpr double kKmPerDegree = 111.195;
    const double     scale        = std::min(width, height) / 2.0 / radius * kKmPerDegree;
    // A degree of longitude gets shorter towards the poles; stop before it vanishes.
    const double shrink = std::max(0.02, std::cos(place.latitude * std::numbers::pi / 180.0));
    return {place.longitude, place.latitude, scale * shrink, scale, width, height};
}

double MapView::x(double lon) const
{
    return width / 2.0 + std::remainder(lon - longitude, 360.0) * x_scale;
}

Image draw_map(const MapView& view, const MapColors& colors, bool detailed, float line_width)
{
    Image image{view.width, view.height, {}};
    image.rgba.resize(static_cast<size_t>(view.width) * static_cast<size_t>(view.height) * 4);
    for (size_t i = 0; i < image.rgba.size(); i += 4) {
        image.rgba[i]     = static_cast<uint8_t>(colors.sea >> 16);
        image.rgba[i + 1] = static_cast<uint8_t>(colors.sea >> 8);
        image.rgba[i + 2] = static_cast<uint8_t>(colors.sea);
        image.rgba[i + 3] = 255;
    }

    Coverage   coverage(view.width, view.height);
    const auto fill = [&](MapLayer layer, uint32_t color, int max_rank) {
        for_each_piece(view, layer, true, max_rank,
                       [&](float x0, float y0, float x1, float y1) { coverage.add_edge(x0, y0, x1, y1); });
        coverage.paint(image, color);
    };
    const auto stroke = [&](MapLayer layer, uint32_t color, float width, int max_rank) {
        for_each_piece(view, layer, false, max_rank, [&](float x0, float y0, float x1, float y1) {
            coverage.add_line(x0, y0, x1, y1, width);
        });
        coverage.paint(image, color);
    };

    constexpr int kAll = 99;
    fill(kLand, colors.land, kAll);
    if (detailed)
        fill(kUrban, colors.urban, kAll);
    fill(kLakes, colors.lake, detailed ? kAll : 3);
    if (detailed) {
        stroke(kRivers, colors.river, line_width, kAll);
        stroke(kStates, colors.state, line_width, kAll);
    }
    stroke(kCountries, colors.country, line_width, kAll);
    return image;
}

}  // namespace iss
