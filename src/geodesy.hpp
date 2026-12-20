// Places on the Earth, and directions as seen from them.
#pragma once

#include <string>

#include "vec3.hpp"

namespace iss {

// A place on the WGS-84 ellipsoid.
struct Geodetic {
    double latitude  = 0.0;  // degrees, north positive
    double longitude = 0.0;  // degrees, east positive, -180 to 180
    double altitude  = 0.0;  // km
};

// Earth-fixed coordinates (km): x through latitude 0, longitude 0 and z through the north pole.
Vec3     to_earth_fixed(const Geodetic& place);
Geodetic to_geodetic(const Vec3& earth_fixed);

// Turns a state from SGP4's TEME frame into Earth-fixed coordinates. The velocity becomes
// relative to the ground, which is the one that matters for the Doppler shift.
State to_earth_fixed(const State& teme, double time);

// Where something appears to an observer.
struct Look {
    double azimuth    = 0.0;  // degrees clockwise from true north, 0 to 360
    double elevation  = 0.0;  // degrees above the horizon, ignoring refraction
    double range      = 0.0;  // km
    double range_rate = 0.0;  // km/s, positive when it is moving away
};

class Observer {
public:
    explicit Observer(const Geodetic& place);

    Look            look_at(const State& earth_fixed) const;
    const Geodetic& place() const { return place_; }

private:
    Geodetic place_;
    Vec3     position_, east_, north_, up_;
};

// Distance along the ground in km, and the place reached from `start` by travelling `distance`
// km in direction `bearing` (degrees). On a spherical Earth: good to 0.5 %, for drawing.
double   ground_distance(const Geodetic& a, const Geodetic& b);
Geodetic travel(const Geodetic& start, double bearing, double distance);

// How far away along the ground, in km, a satellite `altitude` km up is when it appears at
// `elevation` degrees. At 0 degrees this is the radius of the area that can see it.
double coverage_radius(double altitude, double elevation = 0.0);

// Where the sun is straight overhead, to about 0.01 degrees.
Geodetic subsolar_point(double time);

// Maidenhead grid locator with 6 characters, such as "EL29kn".
std::string grid_locator(const Geodetic& place);

// "29.5593 N, 95.0900 W"
std::string format_position(const Geodetic& place, int decimals = 4);

// The nearest of the 16 compass points: "N", "NNE", ...
const char* compass_point(double azimuth);

}  // namespace iss
