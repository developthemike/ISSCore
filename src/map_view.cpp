#include "map_view.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#define GL_SILENCE_DEPRECATION
#include <GLFW/glfw3.h>

#include "theme.hpp"

#ifndef GL_CLAMP_TO_EDGE  // the OpenGL header that comes with Windows stops at version 1.1
#define GL_CLAMP_TO_EDGE 0x812F
#endif

namespace iss {

namespace {

constexpr MapColors kMapColors{
    .sea = 0x0f1924, .land = 0x28323b, .urban = 0x44505a, .lake = 0x0f1924, .river = 0x1f3a50, .state = 0x414d57, .country = 0x65727d};

constexpr double kOrbit = 92.9 * 60.0;  // seconds; only decides how much of the track is drawn

std::vector<Geodetic> ground_track(const Sgp4& orbit, double from, double to, double step)
{
    std::vector<Geodetic> places;
    for (double t = from; t < to + step; t += step)
        if (const std::optional<Geodetic> place = place_at(orbit, std::min(t, to)))
            places.push_back(*place);
    return places;
}

// The observer's place: a ring with a dot, in white because it belongs to no data series.
void home(ImDrawList* draw, ImVec2 at)
{
    const float u = unit();
    draw->AddCircleFilled(at, 7.5f * u, fade(kPanel, 0.8f));
    draw->AddCircle(at, 6.0f * u, kText, 0, 1.5f * u);
    draw->AddCircleFilled(at, 2.5f * u, kText);
}

}  // namespace

// --- Texture ----------------------------------------------------------------------------

Texture::~Texture()
{
    if (name_)
        glDeleteTextures(1, &name_);
}

void Texture::upload(const Image& image)
{
    if (!name_)
        glGenTextures(1, &name_);
    glBindTexture(GL_TEXTURE_2D, name_);
    for (const GLenum filter : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER})
        glTexParameteri(GL_TEXTURE_2D, filter, GL_LINEAR);
    for (const GLenum wrap : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T})
        glTexParameteri(GL_TEXTURE_2D, wrap, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, image.width, image.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, image.rgba.data());
    glBindTexture(GL_TEXTURE_2D, 0);
}

// --- MapCanvas --------------------------------------------------------------------------

void MapCanvas::begin(ImDrawList* draw, ImVec2 origin, const MapView& view, bool detailed)
{
    draw_   = draw;
    origin_ = origin;
    view_   = view;

    // Draw the background in real pixels, so that it is sharp on high-density displays.
    const double ratio  = ImGui::GetIO().DisplayFramebufferScale.x;
    MapView      pixels = view;
    pixels.width        = std::max(1, static_cast<int>(std::lround(view.width * ratio)));
    pixels.height       = std::max(1, static_cast<int>(std::lround(view.height * ratio)));
    pixels.x_scale *= ratio;
    pixels.y_scale *= ratio;
    if (drawn_ != pixels) {
        background_.upload(draw_map(pixels, kMapColors, detailed, static_cast<float>(ratio) * unit() * (detailed ? 1.2f : 1.0f)));
        drawn_ = pixels;
    }
    const ImVec2 corner(origin.x + static_cast<float>(view.width), origin.y + static_cast<float>(view.height));
    draw->PushClipRect(origin, corner, true);
    draw->AddImage(background_.id(), origin, corner);
}

void MapCanvas::end()
{
    draw_->PopClipRect();
}

ImVec2 MapCanvas::at(const Geodetic& place) const
{
    return {origin_.x + static_cast<float>(view_.x(place.longitude)), origin_.y + static_cast<float>(view_.y(place.latitude))};
}

bool MapCanvas::contains(ImVec2 p, float margin) const
{
    return p.x >= origin_.x + margin && p.x <= origin_.x + static_cast<float>(view_.width) - margin &&
           p.y >= origin_.y + margin && p.y <= origin_.y + static_cast<float>(view_.height) - margin;
}

// Follows the places without jumping at the date line, which can lead off the edge of the map,
// and calls draw(points) for every 360 degree shift with which a part of the line is in view.
template <typename Draw>
void MapCanvas::for_each_copy(const std::vector<Geodetic>& places, const Draw& draw)
{
    if (places.size() < 2)
        return;
    std::vector<ImVec2> points;
    double x = view_.x(places[0].longitude), previous = places[0].longitude, low = x, high = x;
    for (const Geodetic& place : places) {
        x += std::remainder(place.longitude - previous, 360.0) * view_.x_scale;
        previous = place.longitude;
        low      = std::min(low, x);
        high     = std::max(high, x);
        points.push_back({origin_.x + static_cast<float>(x), origin_.y + static_cast<float>(view_.y(place.latitude))});
    }
    const double world = 360.0 * view_.x_scale;
    for (double copy = std::ceil(-high / world); copy * world + low < view_.width; copy += 1.0) {
        std::vector<ImVec2> shifted = points;
        for (ImVec2& p : shifted)
            p.x += static_cast<float>(copy * world);
        draw(shifted);
    }
}

void MapCanvas::line(const std::vector<Geodetic>& places, ImU32 color, float thickness, bool closed)
{
    for_each_copy(places, [&](const std::vector<ImVec2>& p) {
        draw_->AddPolyline(p.data(), static_cast<int>(p.size()), color, thickness, closed ? ImDrawFlags_Closed : ImDrawFlags_None);
    });
}

void MapCanvas::circle(const Geodetic& centre, double radius, ImU32 outline, ImU32 fill, float thickness)
{
    std::vector<Geodetic> edge;
    for (int bearing = 0; bearing < 360; bearing += 4)
        edge.push_back(travel(centre, bearing, radius));
    for_each_copy(edge, [&](const std::vector<ImVec2>& p) {
        const int count = static_cast<int>(p.size());
        if (fill)
            draw_->AddConcavePolyFilled(p.data(), count, fill);
        draw_->AddPolyline(p.data(), count, outline, thickness, ImDrawFlags_Closed);
    });
}

void MapCanvas::night(double time)
{
    constexpr int kWidth = 256, kHeight = 128;
    if (std::abs(time - shaded_at_) > 60.0) {
        // How high the sun is at every point of a small world map. The shadow starts at sunset and
        // is complete at the end of nautical twilight.
        constexpr double kRadians = std::numbers::pi / 180.0;
        const Geodetic   sun      = subsolar_point(time);
        Image            image{kWidth, kHeight, std::vector<uint8_t>(static_cast<size_t>(kWidth * kHeight * 4), 0)};
        for (int y = 0; y < kHeight; ++y)
            for (int x = 0; x < kWidth; ++x) {
                const double lat = (90.0 - (y + 0.5) * 180.0 / kHeight) * kRadians;
                const double lon = (-180.0 + (x + 0.5) * 360.0 / kWidth - sun.longitude) * kRadians;
                const double height = std::asin(std::sin(lat) * std::sin(sun.latitude * kRadians) +
                                                std::cos(lat) * std::cos(sun.latitude * kRadians) * std::cos(lon)) / kRadians;
                const double dark = std::clamp((0.8 - height) / 12.8, 0.0, 1.0);
                image.rgba[static_cast<size_t>((y * kWidth + x) * 4 + 3)] = static_cast<uint8_t>(dark * 80.0);
            }
        shade_.upload(image);
        shaded_at_ = time;
    }
    const float left = origin_.x + static_cast<float>(view_.width / 2.0 - (180.0 + view_.longitude) * view_.x_scale);
    draw_->AddImage(shade_.id(), {left, origin_.y + static_cast<float>(view_.y(90.0))},
                    {left + static_cast<float>(360.0 * view_.x_scale), origin_.y + static_cast<float>(view_.y(-90.0))});
}

// --- The ISS around the world -----------------------------------------------------------

void draw_world_map(MapCanvas& canvas, const MapInput& in, ImVec2 size)
{
    const float  u      = unit();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImDrawList*  draw   = ImGui::GetWindowDrawList();
    ImGui::Dummy(size);

    // Fit the width. If the height is then too small for both poles, crop them: the ISS stays
    // within 52 degrees of the equator. Only an observer near a pole moves the middle.
    MapView view = MapView::world(static_cast<int>(size.x), static_cast<int>(size.y));
    view.x_scale = view.y_scale = std::max(size.x / 360.0, size.y / 180.0);
    const double half = size.y / 2.0 / view.y_scale, margin = 4.0;  // degrees
    if (in.observer && half < 90.0) {
        const double latitude = in.observer->place().latitude;
        view.latitude = std::clamp(0.0, latitude + margin - half, latitude - margin + half);
        view.latitude = std::clamp(view.latitude, half - 90.0, 90.0 - half);
    }
    canvas.begin(draw, origin, view, false);
    canvas.night(in.now);

    if (in.orbit) {
        const std::optional<Geodetic> place = place_at(*in.orbit, in.now);
        LabelSpace space(draw, {origin.x, origin.y, origin.x + size.x, origin.y + size.y});
        const auto track = [&](double from, double to, ImU32 color, float thickness) {
            const std::vector<Geodetic> places = ground_track(*in.orbit, from, to, 15.0);
            canvas.line(places, color, thickness);
            for (const Geodetic& under : places)
                space.avoid(canvas.at(under), thickness);
        };
        track(in.now - kOrbit / 2.0, in.now, fade(kIss, 0.35f), 1.5f * u);
        track(in.now, in.now + 2.0 * kOrbit, fade(kIss, 0.75f), 1.5f * u);
        if (in.pass)
            track(in.pass->aos.time, in.pass->los.time, kText, 3.5f * u);
        if (in.observer) {
            home(draw, canvas.at(in.observer->place()));
            space.reserve(canvas.at(in.observer->place()), 8.0f * u);
        }
        if (place) {
            const ImVec2 here = canvas.at(*place);
            canvas.circle(*place, coverage_radius(place->altitude), fade(kIss, 0.8f), fade(kIss, 0.10f), 1.0f * u);
            marker(draw, here, 5.5f * u, kIss);
            space.reserve(here, 8.0f * u);
            space.put_beside(here, 11.0f * u, kText, "ISS");
        }
        if (in.pass)
            if (const std::optional<Geodetic> end = place_at(*in.orbit, in.pass->los.time))
                space.put_beside(canvas.at(*end), 8.0f * u, kText,
                                 text_of("Pass %d, %s", in.pass_number, format_time(in.pass->aos.time, in.zone, "%H:%M").c_str()));
        // Where it will be when: a dot every 10 minutes, with the time at every third.
        for (double t = std::ceil(in.now / 600.0) * 600.0; t < in.now + 2.0 * kOrbit; t += 600.0)
            if (const std::optional<Geodetic> then = place_at(*in.orbit, t)) {
                const ImVec2 p = canvas.at(*then);
                draw->AddCircleFilled(p, 2.5f * u, kIss);
                if (std::fmod(t, 1800.0) == 0.0)
                    space.put_beside(p, 6.0f * u, kSoftText, format_time(t, in.zone, "%H:%M"), 0.87f);
            }
        if (in.cursor)
            if (const std::optional<Geodetic> then = place_at(*in.orbit, *in.cursor))
                marker(draw, canvas.at(*then), 4.0f * u, kText);
    } else if (in.observer) {
        home(draw, canvas.at(in.observer->place()));
    }
    canvas.end();
}

// --- The observer's surroundings --------------------------------------------------------

void draw_local_map(MapCanvas& canvas, const MapInput& in, ImVec2 size, double& radius)
{
    const float  u      = unit();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 corner(origin.x + size.x, origin.y + size.y);
    ImDrawList*  draw = ImGui::GetWindowDrawList();
    ImGui::InvisibleButton("local map", size);
    if (!in.observer) {
        draw->AddRectFilled(origin, corner, rgb(kMapColors.sea));
        label(draw, {(origin.x + corner.x) / 2, (origin.y + corner.y) / 2}, {0.5f, 0.5f}, kSoftText, "Enter your position above.");
        return;
    }
    if (ImGui::IsItemHovered() && ImGui::GetIO().MouseWheel != 0.0f)
        radius = std::clamp(radius * std::pow(1.2, -ImGui::GetIO().MouseWheel), 25.0, 3000.0);

    const Geodetic& here = in.observer->place();
    canvas.begin(draw, origin, MapView::around(here, radius, static_cast<int>(size.x), static_cast<int>(size.y)), true);
    LabelSpace space(draw, {origin.x + 2 * u, origin.y + 2 * u, corner.x - 2 * u, corner.y - 2 * u});

    // Rings of equal elevation: while the ISS is over a ring, it is that high in the observer's
    // sky. Shown once the view is wide enough for a pass to cross them.
    const std::optional<Geodetic> peak = in.orbit ? place_at(*in.orbit, in.pass ? in.pass->peak.time : in.now) : std::nullopt;
    if (peak && radius > coverage_radius(peak->altitude, 30.0)) {
        for (const int elevation : {0, 10, 30, 60}) {
            const double ring = coverage_radius(peak->altitude, elevation);
            canvas.circle(here, ring, fade(kSoftText, 0.35f), 0, 1.0f * u);
            space.put(canvas.at(travel(here, 0.0, ring)), {0.5f, 0.5f}, kSoftText,
                      elevation ? text_of("%d\u00b0 up", elevation) : "horizon", 0.87f);
        }
    }

    const ImVec2 centre = canvas.at(here);
    space.reserve(centre, 9.0f * u);

    // Scale bar: the longest round distance that fits in a quarter of the width.
    const double km_per_unit = 111.195 / canvas.view().y_scale;
    const double longest     = size.x / 4.0 * km_per_unit;
    const double decade      = std::pow(10.0, std::floor(std::log10(longest)));
    const double bar         = longest >= 5.0 * decade ? 5.0 * decade : longest >= 2.0 * decade ? 2.0 * decade : decade;
    const ImVec2 bar_end(origin.x + 10 * u + static_cast<float>(bar / km_per_unit), corner.y - 12 * u);
    const ImVec4 bar_text = label_box({bar_end.x + 6 * u, bar_end.y}, {0.0f, 0.5f}, text_of("%.0f km", bar), 0.87f);
    const ImVec4 bar_area(origin.x + 4 * u, bar_text.y - 2 * u, bar_text.z + 6 * u, bar_text.w + 2 * u);
    space.reserve(bar_area);

    // Where the selected pass goes, with a tick and the time at every whole minute.
    if (in.orbit && in.pass) {
        canvas.line(ground_track(*in.orbit, in.pass->aos.time, in.pass->los.time, 10.0), kIss, 2.5f * u);
        for (double t = std::ceil(in.pass->aos.time / 60.0) * 60.0; t < in.pass->los.time; t += 60.0) {
            const std::optional<Geodetic> place = place_at(*in.orbit, t);
            if (!place || ground_distance(here, *place) > 8.0 * radius)
                continue;
            const ImVec2 p = canvas.at(*place);
            if (!canvas.contains(p))
                continue;
            marker(draw, p, 3.0f * u, kIss);
            space.reserve(p, 5.0f * u);
            space.put_beside(p, 8.0f * u, kText, format_time(t, in.zone, "%H:%M"), 0.87f);
        }
        if (in.cursor)
            if (const std::optional<Geodetic> then = place_at(*in.orbit, *in.cursor))
                marker(draw, canvas.at(*then), 4.5f * u, kText);
    }

    // The largest cities that have room for their names.
    int named = 0;
    for (const City& city : map_data().cities) {
        const Geodetic place{city.latitude, city.longitude, 0.0};
        if (std::abs(place.latitude - here.latitude) > 0.5 * size.y / canvas.view().y_scale)
            continue;
        const ImVec2 p = canvas.at(place);
        if (!space.is_free({p.x - 2 * u, p.y - 2 * u, p.x + 2 * u, p.y + 2 * u}) ||
            !space.put_beside(p, 6.0f * u, kSoftText, city.name, 0.87f))
            continue;
        draw->AddCircleFilled(p, 2.0f * u, kSoftText);
        space.reserve(p, 3.0f * u);
        if (++named == 16)
            break;
    }
    home(draw, centre);

    draw->AddRectFilled({bar_area.x, bar_area.y}, {bar_area.z, bar_area.w}, fade(kPanel, 0.75f), 3.0f * u);
    draw->AddLine({origin.x + 10 * u, bar_end.y}, bar_end, kText, 2.0f * u);
    label(draw, {bar_text.x, bar_text.y}, {0.0f, 0.0f}, kText, text_of("%.0f km", bar), 0.87f);
    canvas.end();
}

}  // namespace iss
