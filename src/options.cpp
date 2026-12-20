#include "options.hpp"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

#include "time_utils.hpp"

namespace iss {

const char* const kUsage =
    R"(Usage: isscore --lat DEGREES --lon DEGREES [--alt METRES] [options]

Predicts when the International Space Station passes over a place, and the Doppler-corrected
frequencies to use on the way. Opens a window with maps and charts; --no-gui prints text instead.

Place
  --lat DEGREES         latitude, north positive: 29.5593, -33.87 or 33.87S
  --lon DEGREES         longitude, east positive: -95.09 or 95.09W
  --alt METRES          height above sea level, or in feet: 46ft. Default 0

Passes
  --passes N            how many passes to list, 1 to 100. Default 12
  --min-elevation DEG   count the ISS as in view above this elevation, 0 to 89. Default 0
  --time UTC            start from this time instead of now: 2026-12-24T18:00
  --utc                 show times in UTC instead of local time

Radio
  --tx MHZ              uplink, what the ISS listens to. Default 144.490
  --rx MHZ              downlink, what the ISS transmits on. Default 145.800

Output
  --no-gui              print the passes and a tuning table, then exit
  --pass N              the pass to print the tuning table for. Default 1, the next one
  --step SECONDS        time between its rows, 1 to 600. Default 30
  --snapshot FILE       save a picture of the window as a PNG, then exit
  --size WxH            window size, at least 1260x700

Orbit
  --elements FILE       use the orbital elements in this file (CelesTrak CSV or TLE) instead of
                        downloading the latest ones

  -h, --help            show this help
)";

namespace {

// A number followed by an optional unit: returns the number and leaves the unit, lower case and
// without spaces, in `unit`.
double number_and_unit(const std::string& text, std::string& unit)
{
    char*        end   = nullptr;
    const double value = std::strtod(text.c_str(), &end);
    if (end == text.c_str() || !std::isfinite(value))
        throw std::invalid_argument("\"" + text + "\" is not a number");
    unit.clear();
    for (; *end; ++end)
        if (!std::isspace(static_cast<unsigned char>(*end)))
            unit += static_cast<char>(std::tolower(static_cast<unsigned char>(*end)));
    return value;
}

// Degrees with an optional letter for the direction instead of a sign.
double parse_degrees(const std::string& text, char positive, char negative)
{
    std::string  unit;
    const double value = number_and_unit(text, unit);
    if (unit.empty())
        return value;
    if (unit.size() != 1 || (unit[0] != positive && unit[0] != negative) || value < 0.0)
        throw std::invalid_argument("\"" + text + "\" is not in decimal degrees");
    return unit[0] == negative ? -value : value;
}

double parse_number(const std::string& text, double low, double high)
{
    std::string  unit;
    const double value = number_and_unit(text, unit);
    if (!unit.empty())
        throw std::invalid_argument("\"" + text + "\" is not a number");
    if (value < low || value > high) {
        char message[96];
        std::snprintf(message, sizeof message, "%s is outside the range %g to %g", text.c_str(), low, high);
        throw std::invalid_argument(message);
    }
    return value;
}

int parse_whole(const std::string& text, int low, int high)
{
    const double value = parse_number(text, low, high);
    if (value != std::floor(value))
        throw std::invalid_argument(text + " is not a whole number");
    return static_cast<int>(value);
}

}  // namespace

double parse_latitude(const std::string& text)
{
    const double value = parse_degrees(text, 'n', 's');
    if (std::abs(value) > 90.0)
        throw std::invalid_argument("latitude must be between -90 and 90");
    return value;
}

double parse_longitude(const std::string& text)
{
    const double value = parse_degrees(text, 'e', 'w');
    if (value < -180.0 || value > 360.0)
        throw std::invalid_argument("longitude must be between -180 and 180");
    return value > 180.0 ? value - 360.0 : value;
}

double parse_altitude(const std::string& text)
{
    std::string unit;
    double      metres = number_and_unit(text, unit);
    if (unit == "ft" || unit == "'")
        metres *= 0.3048;
    else if (!unit.empty() && unit != "m")
        throw std::invalid_argument("\"" + text + "\" is not an altitude in metres (m) or feet (ft)");
    if (metres < -500.0 || metres > 50000.0)
        throw std::invalid_argument("altitude must be between -500 and 50000 metres");
    return metres / 1000.0;
}

Options parse_options(const std::vector<std::string>& args)
{
    Options o;
    std::optional<double> latitude, longitude, altitude;

    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& name  = args[i];
        const auto         value = [&]() -> const std::string& {
            if (i + 1 >= args.size())
                throw std::invalid_argument("it needs a value");
            return args[++i];
        };
        try {
            if (name == "-h" || name == "--help")
                o.help = true;
            else if (name == "--lat")
                latitude = parse_latitude(value());
            else if (name == "--lon")
                longitude = parse_longitude(value());
            else if (name == "--alt")
                altitude = parse_altitude(value());
            else if (name == "--passes")
                o.passes = parse_whole(value(), 1, 100);
            else if (name == "--min-elevation")
                o.min_elevation = parse_number(value(), 0.0, 89.0);
            else if (name == "--time") {
                double time = 0.0;
                if (!parse_utc(value(), time))
                    throw std::invalid_argument("expected a UTC time such as 2026-12-24T18:00");
                o.start = time;
            } else if (name == "--utc")
                o.zone = Zone::Utc;
            else if (name == "--tx")
                o.radio.uplink = parse_number(value(), 1.0, 100000.0);
            else if (name == "--rx")
                o.radio.downlink = parse_number(value(), 1.0, 100000.0);
            else if (name == "--no-gui")
                o.text_only = true;
            else if (name == "--pass")
                o.pass = parse_whole(value(), 1, 100);
            else if (name == "--step")
                o.step = parse_number(value(), 1.0, 600.0);
            else if (name == "--snapshot")
                o.snapshot = value();
            else if (name == "--size") {
                char extra = 0;
                if (std::sscanf(value().c_str(), "%dx%d%c", &o.width, &o.height, &extra) != 2 || o.width < kMinWidth ||
                    o.height < kMinHeight || o.width > 8192 || o.height > 8192)
                    throw std::invalid_argument("expected WIDTHxHEIGHT, from 1260x700 to 8192x8192");
            } else if (name == "--elements")
                o.elements_file = value();
            else
                throw std::invalid_argument("unknown option");
        } catch (const std::invalid_argument& error) {
            throw std::invalid_argument(name + ": " + error.what());
        }
    }

    if (latitude.has_value() != longitude.has_value() || (altitude && !latitude))
        throw std::invalid_argument("give both --lat and --lon");
    if (latitude)
        o.place = Geodetic{*latitude, *longitude, altitude.value_or(0.0)};
    if (o.text_only && !o.place && !o.help)
        throw std::invalid_argument("--no-gui needs a place: give --lat and --lon");
    if (o.pass > o.passes)
        o.passes = o.pass;
    return o;
}

}  // namespace iss
