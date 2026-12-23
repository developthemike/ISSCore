#include "report.hpp"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>

namespace iss {

namespace {

[[gnu::format(printf, 2, 3)]] void append(std::string& out, const char* format, ...)
{
    char    buffer[256];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof buffer, format, args);
    va_end(args);
    out += buffer;
}

// Azimuths are printed as whole degrees, where 359.7 must become 0, not 360.
int whole_azimuth(double azimuth)
{
    return static_cast<int>(std::lround(azimuth)) % 360;
}

}  // namespace

double shift_khz(double corrected_mhz, double nominal_mhz)
{
    return std::round((corrected_mhz - nominal_mhz) * 1.0e4) / 10.0 + 0.0;  // + 0.0 turns -0.0 into 0.0
}

std::string status_report(const LoadedElements& source, const Sgp4& orbit, const Observer& observer, double now,
                          Zone zone)
{
    const Geodetic& here = observer.place();
    std::string     out;
    append(out, "Location   %s, %.0f m above sea level, grid %s\n", format_position(here).c_str(),
           here.altitude * 1000.0, grid_locator(here).c_str());
    append(out, "Now        %s %s", format_time(now, zone, "%a %d %b %Y %H:%M:%S").c_str(),
           zone_name(now, zone).c_str());
    if (zone != Zone::Utc)
        append(out, " (%s UTC)", format_time(now, Zone::Utc, "%H:%M:%S").c_str());
    out += "\n";

    const std::optional<Geodetic> place = place_at(orbit, now);
    const std::optional<Look>     look  = look_at(orbit, observer, now);
    if (place && look) {
        append(out, "ISS        over %s, %.0f km up; ", format_position(*place, 1).c_str(), place->altitude);
        if (look->elevation > 0.0)
            append(out, "IN VIEW at azimuth %d, elevation %.0f\n", whole_azimuth(look->azimuth), look->elevation);
        else
            append(out, "below your horizon\n");
    }

    const double age = now - source.elements.epoch;
    append(out, "Elements   %s, epoch %s UTC, %s %s\n", source.origin.c_str(),
           format_time(source.elements.epoch, Zone::Utc, "%d %b %Y %H:%M").c_str(), format_age(std::abs(age)).c_str(),
           age >= 0.0 ? "old" : "in the future");
    return out;
}

std::string pass_list(const std::vector<Pass>& passes, Zone zone)
{
    std::string out = "  #  Date        AOS        Az  Highest    Az  El  LOS        Az  Length\n";
    for (size_t i = 0; i < passes.size(); ++i) {
        const Pass& p = passes[i];
        const auto  clock = [&](const Sighting& s) { return format_time(s.time, zone, "%H:%M:%S"); };
        append(out, " %2zu  %s  %s  %3d  %s  %3d  %2.0f  %s  %3d  %6s\n", i + 1,
               format_time(p.aos.time, zone, "%a %d %b").c_str(), clock(p.aos).c_str(),
               whole_azimuth(p.aos.look.azimuth), clock(p.peak).c_str(), whole_azimuth(p.peak.look.azimuth),
               p.peak.look.elevation, clock(p.los).c_str(), whole_azimuth(p.los.look.azimuth),
               format_countdown(p.duration()).c_str());
    }
    return out;
}

std::vector<Sighting> tuning_moments(const Pass& pass, const Sgp4& orbit, const Observer& observer, double step)
{
    std::vector<Sighting> moments{pass.aos, pass.peak, pass.los};
    for (double t = std::ceil(pass.aos.time / step) * step; t < pass.los.time; t += step)
        if (const std::optional<Look> look = look_at(orbit, observer, t))
            moments.push_back({t, *look});
    std::sort(moments.begin(), moments.end(), [](const Sighting& a, const Sighting& b) { return a.time < b.time; });
    return moments;
}

std::string tuning_table(const Pass& pass, int number, const Sgp4& orbit, const Observer& observer,
                         const Radio& radio, double step, Zone zone)
{
    std::string out;
    append(out, "Tuning for pass %d, %s: transmit for %.4f MHz up, receive %.4f MHz down\n\n", number,
           format_time(pass.aos.time, zone, "%a %d %b").c_str(), radio.uplink, radio.downlink);
    out += "  Time       Az  El  Range km  Transmit MHz    kHz  Receive MHz    kHz\n";
    for (const Sighting& s : tuning_moments(pass, orbit, observer, step)) {
        const double tx = transmit_frequency(radio.uplink, s.look.range_rate);
        const double rx = receive_frequency(radio.downlink, s.look.range_rate);
        const char*  event = s.time == pass.aos.time    ? "  AOS"
                             : s.time == pass.peak.time ? "  highest"
                             : s.time == pass.los.time  ? "  LOS"
                                                        : "";
        append(out, "  %s  %3d  %2.0f  %8.0f  %12.4f  %+5.1f  %11.4f  %+5.1f%s\n",
               format_time(s.time, zone, "%H:%M:%S").c_str(), whole_azimuth(s.look.azimuth),
               std::abs(s.look.elevation), s.look.range, tx, shift_khz(tx, radio.uplink), rx,
               shift_khz(rx, radio.downlink), event);
    }
    return out;
}

std::string tuning_json(const Pass& pass, const Sgp4& orbit, const Observer& observer, const Radio& radio, double step)
{
    const Geodetic& here = observer.place();
    std::string     out  = "{\n";
    append(out, "  \"latitude_deg\": %.6f,\n  \"longitude_deg\": %.6f,\n  \"altitude_m\": %.1f,\n", here.latitude,
           here.longitude, here.altitude * 1000.0);
    append(out, "  \"uplink_mhz\": %.4f,\n  \"downlink_mhz\": %.4f,\n  \"points\": [", radio.uplink, radio.downlink);
    const char* separator = "\n";
    for (const Sighting& s : tuning_moments(pass, orbit, observer, step)) {
        const double azimuth = std::fmod(std::round(s.look.azimuth * 10.0) / 10.0, 360.0);  // 359.97 is 0, not 360
        append(out, "%s    {\"time\": \"%s\", \"az_deg\": %.1f, \"el_deg\": %.1f, \"transmit_mhz\": %.4f, \"receive_mhz\": %.4f}",
               separator, format_time(s.time, Zone::Utc, "%Y-%m-%dT%H:%M:%SZ").c_str(), azimuth, std::abs(s.look.elevation),
               transmit_frequency(radio.uplink, s.look.range_rate), receive_frequency(radio.downlink, s.look.range_rate));
        separator = ",\n";
    }
    out += "\n  ]\n}\n";
    return out;
}

}  // namespace iss
