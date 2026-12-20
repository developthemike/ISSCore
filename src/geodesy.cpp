#include "geodesy.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

#include "time_utils.hpp"

namespace iss {

namespace {

constexpr double kRadians = std::numbers::pi / 180.0;

// WGS-84
constexpr double kEquatorialRadius = 6378.137;  // km
constexpr double kFlattening       = 1.0 / 298.257223563;
constexpr double kEccentricity2    = kFlattening * (2.0 - kFlattening);

constexpr double kMeanRadius    = 6371.0;             // km
constexpr double kRotationSpeed = 7.292115146706e-5;  // radians per second

double wrap_longitude(double degrees)
{
    return degrees - 360.0 * std::floor((degrees + 180.0) / 360.0);
}

}  // namespace

Vec3 to_earth_fixed(const Geodetic& place)
{
    const double lat = place.latitude * kRadians, lon = place.longitude * kRadians;
    const double n   = kEquatorialRadius / std::sqrt(1.0 - kEccentricity2 * std::sin(lat) * std::sin(lat));
    const double rho = (n + place.altitude) * std::cos(lat);
    return {rho * std::cos(lon), rho * std::sin(lon), (n * (1.0 - kEccentricity2) + place.altitude) * std::sin(lat)};
}

Geodetic to_geodetic(const Vec3& p)
{
    const double rho = std::hypot(p.x, p.y);
    double lat = std::atan2(p.z, rho * (1.0 - kEccentricity2));
    double n   = kEquatorialRadius;
    for (int i = 0; i < 6; ++i) {  // converges to well below a millimetre
        n   = kEquatorialRadius / std::sqrt(1.0 - kEccentricity2 * std::sin(lat) * std::sin(lat));
        lat = std::atan2(p.z + kEccentricity2 * n * std::sin(lat), rho);
    }
    // This form of the height also works at the poles, where rho / cos(lat) does not.
    const double altitude = rho * std::cos(lat) + p.z * std::sin(lat) - kEquatorialRadius * kEquatorialRadius / n;
    return {lat / kRadians, std::atan2(p.y, p.x) / kRadians, altitude};
}

State to_earth_fixed(const State& teme, double time)
{
    const double angle = sidereal_angle(time);
    const double c = std::cos(angle), s = std::sin(angle);
    const auto   turn = [&](const Vec3& v) { return Vec3{c * v.x + s * v.y, c * v.y - s * v.x, v.z}; };
    State        out{turn(teme.position), turn(teme.velocity)};
    out.velocity = out.velocity - Vec3{-kRotationSpeed * out.position.y, kRotationSpeed * out.position.x, 0.0};
    return out;
}

Observer::Observer(const Geodetic& place) : place_(place), position_(to_earth_fixed(place))
{
    const double lat = place.latitude * kRadians, lon = place.longitude * kRadians;
    east_  = {-std::sin(lon), std::cos(lon), 0.0};
    north_ = {-std::sin(lat) * std::cos(lon), -std::sin(lat) * std::sin(lon), std::cos(lat)};
    up_    = {std::cos(lat) * std::cos(lon), std::cos(lat) * std::sin(lon), std::sin(lat)};
}

Look Observer::look_at(const State& earth_fixed) const
{
    const Vec3   line  = earth_fixed.position - position_;
    const double range = length(line);
    Look look;
    look.azimuth    = std::atan2(dot(line, east_), dot(line, north_)) / kRadians;
    if (look.azimuth < 0.0)
        look.azimuth += 360.0;
    if (look.azimuth >= 360.0)  // a tiny negative angle plus 360 rounds to 360
        look.azimuth = 0.0;
    look.elevation  = std::asin(std::clamp(dot(line, up_) / range, -1.0, 1.0)) / kRadians;
    look.range      = range;
    look.range_rate = dot(line, earth_fixed.velocity) / range;
    return look;
}

double ground_distance(const Geodetic& a, const Geodetic& b)
{
    const double lat1 = a.latitude * kRadians, lat2 = b.latitude * kRadians;
    const double half_lat = std::sin((lat2 - lat1) / 2.0);
    const double half_lon = std::sin((b.longitude - a.longitude) * kRadians / 2.0);
    const double h = half_lat * half_lat + std::cos(lat1) * std::cos(lat2) * half_lon * half_lon;
    return 2.0 * kMeanRadius * std::asin(std::sqrt(std::clamp(h, 0.0, 1.0)));
}

Geodetic travel(const Geodetic& start, double bearing, double distance)
{
    const double angle = distance / kMeanRadius, azimuth = bearing * kRadians;
    const double lat1 = start.latitude * kRadians;
    const double sin_lat = std::sin(lat1) * std::cos(angle) + std::cos(lat1) * std::sin(angle) * std::cos(azimuth);
    const double turned  = std::atan2(std::sin(azimuth) * std::sin(angle) * std::cos(lat1),
                                      std::cos(angle) - std::sin(lat1) * sin_lat);
    return {std::asin(std::clamp(sin_lat, -1.0, 1.0)) / kRadians,
            wrap_longitude(start.longitude + turned / kRadians), start.altitude};
}

double coverage_radius(double altitude, double elevation)
{
    const double e = elevation * kRadians;
    return kMeanRadius * (std::acos(kMeanRadius * std::cos(e) / (kMeanRadius + altitude)) - e);
}

Geodetic subsolar_point(double time)
{
    // The low-precision formulas of the Astronomical Almanac.
    const double days      = time / kSecondsPerDay - 10957.5;  // since 2000-01-01 12:00
    const double anomaly   = (357.528 + 0.9856003 * days) * kRadians;
    const double longitude = (280.460 + 0.9856474 * days + 1.915 * std::sin(anomaly) + 0.020 * std::sin(2.0 * anomaly)) * kRadians;
    const double tilt      = (23.439 - 0.0000004 * days) * kRadians;
    const double ascension = std::atan2(std::cos(tilt) * std::sin(longitude), std::cos(longitude));
    return {std::asin(std::sin(tilt) * std::sin(longitude)) / kRadians,
            wrap_longitude((ascension - sidereal_angle(time)) / kRadians), 0.0};
}

std::string grid_locator(const Geodetic& place)
{
    // 18 x 18 fields of 20 x 10 degrees, then 10 x 10 squares, then 24 x 24 subsquares.
    const double lon = std::clamp(place.longitude + 180.0, 0.0, 359.999999) / 20.0;
    const double lat = std::clamp(place.latitude + 90.0, 0.0, 179.999999) / 10.0;
    const auto   digit = [](double x, double steps) { return static_cast<int>(std::fmod(x * steps, 240.0)); };
    const int    x = digit(lon, 240.0), y = digit(lat, 240.0);  // subsquares within the field
    std::string  grid;
    grid += static_cast<char>('A' + static_cast<int>(lon));
    grid += static_cast<char>('A' + static_cast<int>(lat));
    grid += static_cast<char>('0' + x / 24);
    grid += static_cast<char>('0' + y / 24);
    grid += static_cast<char>('a' + x % 24);
    grid += static_cast<char>('a' + y % 24);
    return grid;
}

std::string format_position(const Geodetic& place, int decimals)
{
    char buffer[64];
    std::snprintf(buffer, sizeof buffer, "%.*f %c, %.*f %c", decimals, std::abs(place.latitude),
                  place.latitude < 0.0 ? 'S' : 'N', decimals, std::abs(place.longitude),
                  place.longitude < 0.0 ? 'W' : 'E');
    return buffer;
}

const char* compass_point(double azimuth)
{
    static const char* const names[16] = {"N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE",
                                          "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW"};
    return names[static_cast<int>(std::floor(azimuth / 22.5 + 0.5)) & 15];
}

}  // namespace iss
