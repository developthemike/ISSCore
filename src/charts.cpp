#include "charts.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

#include "theme.hpp"

namespace iss {

namespace {

constexpr int kSamples = 120;  // points per curve

// Sightings at regular intervals from AOS to LOS.
std::vector<Sighting> sample(const ChartInput& in)
{
    std::vector<Sighting> points;
    for (int i = 0; i <= kSamples; ++i) {
        const double t = in.pass->aos.time + in.pass->duration() * i / kSamples;
        if (const std::optional<Look> look = look_at(*in.orbit, *in.observer, t))
            points.push_back({t, *look});
    }
    return points;
}

bool during(const Pass& pass, double time) { return time >= pass.aos.time && time <= pass.los.time; }

}  // namespace

std::optional<double> draw_sky_chart(const ChartInput& in, ImVec2 size)
{
    const float  u      = unit();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImDrawList*  draw   = ImGui::GetWindowDrawList();
    ImGui::InvisibleButton("sky", size);

    // As on a compass: north is up, east is right, the zenith is in the middle.
    const ImVec2 c(origin.x + size.x / 2, origin.y + size.y / 2);
    const float  radius = std::min(size.x / 2 - 70 * u, size.y / 2 - 20 * u);
    const auto   at     = [&](double azimuth, double elevation) {
        const double r = radius * (90.0 - std::clamp(elevation, 0.0, 90.0)) / 90.0;
        const double a = azimuth * std::numbers::pi / 180.0;
        return ImVec2(c.x + static_cast<float>(r * std::sin(a)), c.y - static_cast<float>(r * std::cos(a)));
    };

    for (int azimuth = 0; azimuth < 180; azimuth += 45)
        draw->AddLine(at(azimuth, 0), at(azimuth + 180, 0), kGridLine, u);
    for (const int elevation : {30, 60})
        draw->AddCircle(c, radius * static_cast<float>(90 - elevation) / 90.0f, kGridLine, 0, u);
    draw->AddCircle(c, radius, kAxisLine, 0, u);
    LabelSpace space(draw, {origin.x, origin.y, origin.x + size.x, origin.y + size.y});
    for (int i = 0; i < 4; ++i)
        space.put(at(i * 90, 8), {0.5f, 0.5f}, kSoftText, std::string(1, "NESW"[i]));
    const auto ring_names = [&] {  // after everything that matters more
        for (const int elevation : {30, 60})
            for (const double azimuth : {22.5, 202.5, 112.5, 292.5})
                if (space.put(at(azimuth, elevation), {0.5f, 0.5f}, kSoftText, text_of("%d\u00b0", elevation), 0.87f))
                    break;
    };
    if (!in.pass) {
        ring_names();
        return std::nullopt;
    }

    const std::vector<Sighting> points = sample(in);
    std::vector<ImVec2>         path;
    for (const Sighting& s : points) {
        path.push_back(at(s.look.azimuth, s.look.elevation));
        space.avoid(path.back(), 2.0f * u);
    }
    draw->AddPolyline(path.data(), static_cast<int>(path.size()), kIss, 2.0f * u);

    // An arrow head shows the direction of travel.
    if (path.size() > 12) {
        const ImVec2 tip = path[path.size() * 4 / 5], tail = path[path.size() * 4 / 5 - 3];
        const float  length = std::max(0.001f, std::hypot(tip.x - tail.x, tip.y - tail.y));
        const ImVec2 d((tip.x - tail.x) / length * 5 * u, (tip.y - tail.y) / length * 5 * u);
        draw->AddTriangleFilled({tip.x + d.x, tip.y + d.y}, {tip.x - d.x - d.y, tip.y - d.y + d.x},
                                {tip.x - d.x + d.y, tip.y - d.y - d.x}, kIss);
    }

    // The ends are named outside the horizon circle, the highest point beside the path.
    const auto end = [&](const Sighting& s, const char* name) {
        const double a = s.look.azimuth * std::numbers::pi / 180.0;
        const ImVec2 p = at(s.look.azimuth, s.look.elevation);
        marker(draw, p, 4.0f * u, kIss);
        const float sx = static_cast<float>(std::sin(a)), sy = static_cast<float>(-std::cos(a));
        const std::string text = text_of("%s %s", name, format_time(s.time, in.zone, "%H:%M").c_str());
        if (!space.put({p.x + 9 * u * sx, p.y + 9 * u * sy}, {0.5f - 0.5f * sx, 0.5f - 0.5f * sy}, kText, text, 0.87f))
            space.put_beside(p, 9.0f * u, kText, text, 0.87f);
    };
    end(in.pass->aos, "AOS");
    end(in.pass->los, "LOS");
    const Look&  peak = in.pass->peak.look;
    const ImVec2 top  = at(peak.azimuth, peak.elevation);
    marker(draw, top, 4.0f * u, kIss);
    space.put_beside(top, 9.0f * u, kText, text_of("%.0f\u00b0", peak.elevation));

    if (during(*in.pass, in.now))
        if (const std::optional<Look> look = look_at(*in.orbit, *in.observer, in.now)) {
            const ImVec2 p = at(look->azimuth, look->elevation);
            marker(draw, p, 6.0f * u, kInView);
            space.put_beside(p, 11.0f * u, kText, "now", 0.87f);
        }
    ring_names();
    if (in.cursor && during(*in.pass, *in.cursor))
        if (const std::optional<Look> look = look_at(*in.orbit, *in.observer, *in.cursor))
            marker(draw, at(look->azimuth, look->elevation), 4.5f * u, kText);

    // Point at the path to read it: the nearest point counts, within reason.
    if (!ImGui::IsItemHovered())
        return std::nullopt;
    const ImVec2 mouse   = ImGui::GetIO().MousePos;
    size_t       nearest = 0;
    float        best    = 1.0e9f;
    for (size_t i = 0; i < path.size(); ++i)
        if (const float d = std::hypot(path[i].x - mouse.x, path[i].y - mouse.y); d < best)
            best = d, nearest = i;
    if (best > 24.0f * u)
        return std::nullopt;
    const Sighting& s = points[nearest];
    ImGui::SetTooltip("%s\nazimuth %.0f\u00b0 %s\nelevation %.0f\u00b0\nrange %.0f km",
                      format_time(s.time, in.zone, "%H:%M:%S").c_str(), s.look.azimuth, compass_point(s.look.azimuth),
                      std::abs(s.look.elevation), s.look.range);
    return s.time;
}

std::optional<double> draw_doppler_chart(const ChartInput& in, ImVec2 size)
{
    const float  u      = unit();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImDrawList*  draw   = ImGui::GetWindowDrawList();
    ImGui::InvisibleButton("doppler", size);
    if (!in.pass)
        return std::nullopt;

    const std::vector<Sighting> points = sample(in);
    const auto tx = [&](const Look& l) { return (transmit_frequency(in.radio.uplink, l.range_rate) - in.radio.uplink) * 1000.0; };
    const auto rx = [&](const Look& l) { return (receive_frequency(in.radio.downlink, l.range_rate) - in.radio.downlink) * 1000.0; };

    // A symmetric axis in kHz that fits both curves, with a round step.
    double largest = 0.1;
    for (const Sighting& s : points)
        largest = std::max({largest, std::abs(tx(s.look)), std::abs(rx(s.look))});
    const double decade = std::pow(10.0, std::floor(std::log10(largest)));
    const double step   = largest / decade > 5.0 ? 5.0 * decade : largest / decade > 2.0 ? 2.0 * decade : decade;
    const double limit  = largest * 1.18;

    const ImVec2 low(origin.x + 38 * u, origin.y + 10 * u), high(origin.x + size.x - 18 * u, origin.y + size.y - 22 * u);
    const double start = in.pass->aos.time, length = in.pass->duration();
    const auto   x_at  = [&](double t) { return low.x + static_cast<float>((t - start) / length) * (high.x - low.x); };
    const auto   y_at  = [&](double khz) {
        return (low.y + high.y) / 2 - static_cast<float>(khz / limit) * (high.y - low.y) / 2;
    };

    for (double khz = -step * std::floor(limit / step); khz <= limit; khz += step) {
        const bool zero = std::abs(khz) < step / 2;
        draw->AddLine({low.x, y_at(khz)}, {high.x, y_at(khz)}, zero ? kAxisLine : kGridLine, u);
        label(draw, {low.x - 6 * u, y_at(khz)}, {1.0f, 0.5f}, kSoftText, zero ? "0" : text_of("%+g", khz), 0.87f);
    }
    label(draw, {low.x - 6 * u, origin.y - 2 * u}, {1.0f, 0.0f}, kSoftText, "kHz", 0.87f);
    const float room     = label_box({0, 0}, {0, 0}, "00:00", 0.87f).z + 10 * u;  // for one time label
    double      interval = 600.0;
    for (const double shorter : {300.0, 120.0, 60.0})
        if (shorter / length * (high.x - low.x) >= room)
            interval = shorter;
    for (double t = std::ceil(start / interval) * interval; t <= in.pass->los.time; t += interval) {
        draw->AddLine({x_at(t), high.y}, {x_at(t), high.y + 4 * u}, kAxisLine, u);
        const std::string text = format_time(t, in.zone, "%H:%M");
        if (const ImVec4 box = label_box({x_at(t), high.y + 6 * u}, {0.5f, 0.0f}, text, 0.87f);
            box.x > origin.x && box.z < origin.x + size.x)
            label(draw, {x_at(t), high.y + 6 * u}, {0.5f, 0.0f}, kSoftText, text, 0.87f);
    }

    const float peak = x_at(in.pass->peak.time);
    draw->AddLine({peak, low.y}, {peak, high.y}, kGridLine, u);

    const auto curve = [&](const auto& khz, ImU32 color) {
        std::vector<ImVec2> line;
        for (const Sighting& s : points)
            line.push_back({x_at(s.time), y_at(khz(s.look))});
        draw->AddPolyline(line.data(), static_cast<int>(line.size()), color, 2.0f * u);
    };
    curve(tx, kTransmit);
    curve(rx, kReceive);
    // Named where they are furthest apart. The text is neutral; the line beside it has the colour.
    const Look& first = in.pass->aos.look;
    label(draw, {low.x + 6 * u, y_at(rx(first)) - 5 * u}, {0.0f, 1.0f}, kText, "Receive", 0.87f, true);
    label(draw, {low.x + 6 * u, y_at(tx(first)) + 5 * u}, {0.0f, 0.0f}, kText, "Transmit", 0.87f, true);

    const auto at_time = [&](double t, ImU32 color) {
        const std::optional<Look> look = look_at(*in.orbit, *in.observer, t);
        if (!look || !during(*in.pass, t))
            return;
        draw->AddLine({x_at(t), low.y}, {x_at(t), high.y}, fade(color, 0.6f), u);
        marker(draw, {x_at(t), y_at(tx(*look))}, 4.0f * u, kTransmit);
        marker(draw, {x_at(t), y_at(rx(*look))}, 4.0f * u, kReceive);
    };
    at_time(in.now, kInView);
    if (in.cursor)
        at_time(*in.cursor, kText);

    if (!ImGui::IsItemHovered())
        return std::nullopt;
    return std::clamp(start + (ImGui::GetIO().MousePos.x - low.x) / (high.x - low.x) * length, start, in.pass->los.time);
}

}  // namespace iss
