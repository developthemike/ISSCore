#include "check.hpp"
#include "geodesy.hpp"
#include "time_utils.hpp"

#include <string>

using namespace iss;

TEST(earth_fixed_coordinates_match_a_textbook_example)
{
    // Vallado, Fundamentals of Astrodynamics, example 3-3.
    const Geodetic g = to_geodetic({6524.834, 6862.875, 6448.296});
    CHECK_NEAR(g.latitude, 34.352496, 1e-6);
    CHECK_NEAR(g.longitude, 46.4464, 1e-4);
    CHECK_NEAR(g.altitude, 5085.22, 0.01);
}

TEST(coordinates_survive_a_round_trip)
{
    for (const double lat : {-90.0, -51.6, -0.001, 0.0, 29.5593, 89.9, 90.0})
        for (const double lon : {-179.9, -95.09, 0.0, 178.4})
            for (const double alt : {0.0, 0.014, 419.0}) {
                const Geodetic g = to_geodetic(to_earth_fixed(Geodetic{lat, lon, alt}));
                CHECK_NEAR(g.latitude, lat, 1e-9);
                CHECK_NEAR(g.altitude, alt, 1e-6);
                if (std::abs(lat) < 90.0)
                    CHECK_NEAR(g.longitude, lon, 1e-9);
            }
}

TEST(directions_are_right)
{
    const Geodetic here{45.0, 10.0, 0.1};
    const Observer observer(here);
    const auto     look = [&](double lat, double lon, double alt) {
        return observer.look_at({to_earth_fixed(Geodetic{lat, lon, alt}), {}});
    };
    CHECK_NEAR(look(45.0, 10.0, 420.1).elevation, 90.0, 1e-6);
    CHECK_NEAR(look(45.0, 10.0, 420.1).range, 420.0, 1e-6);
    CHECK_NEAR(std::sin(look(50.0, 10.0, 400.0).azimuth * 0.017453292519943295), 0.0, 1e-8);  // 0 or 359.99...
    CHECK(look(50.0, 10.0, 400.0).azimuth < 360.0);
    CHECK_NEAR(look(40.0, 10.0, 400.0).azimuth, 180.0, 1e-6);
    CHECK(look(45.0, 12.0, 400.0).azimuth > 80.0 && look(45.0, 12.0, 400.0).azimuth < 90.0);
    CHECK(look(45.0, 8.0, 400.0).azimuth > 270.0 && look(45.0, 8.0, 400.0).azimuth < 280.0);
    CHECK(look(-45.0, -170.0, 400.0).elevation < -89.0);  // the other side of the Earth
}

TEST(range_rate_has_the_right_sign)
{
    const Observer observer(Geodetic{0.0, 0.0, 0.0});
    const Vec3     position = to_earth_fixed(Geodetic{0.0, 10.0, 400.0});
    CHECK(observer.look_at({position, {0.0, 7.0, 0.0}}).range_rate > 0.0);   // eastwards: away
    CHECK(observer.look_at({position, {0.0, -7.0, 0.0}}).range_rate < 0.0);  // westwards: closer
}

TEST(grid_locators_match_known_stations)
{
    CHECK(grid_locator({48.14666, 11.60833, 0.0}) == "JN58td");    // Munich
    CHECK(grid_locator({41.714775, -72.727260, 0.0}) == "FN31pr"); // W1AW, ARRL headquarters
    CHECK(grid_locator({-34.91, -56.21166, 0.0}) == "GF15vc");     // Montevideo
    CHECK(grid_locator({-90.0, -180.0, 0.0}) == "AA00aa");
    CHECK(grid_locator({90.0, 180.0, 0.0}) == "RR99xx");
}

TEST(travel_and_distance_agree)
{
    const Geodetic suva{-18.14, 178.44, 0.0};
    for (double bearing = 0.0; bearing < 360.0; bearing += 45.0) {
        const Geodetic there = travel(suva, bearing, 2250.0);
        CHECK_NEAR(ground_distance(suva, there), 2250.0, 1e-6);
        CHECK(there.longitude >= -180.0 && there.longitude < 180.0);  // also across the date line
    }
    CHECK_NEAR(travel({0.0, 0.0, 0.0}, 90.0, 111.195).longitude, 1.0, 1e-5);
}

TEST(coverage_radius_is_consistent_with_the_elevation)
{
    // Seen from the edge of the area, a satellite must appear at the elevation asked for. The
    // radius assumes a round Earth, hence the tolerance.
    for (const double elevation : {0.0, 10.0, 30.0, 60.0}) {
        const Observer observer(Geodetic{0.0, 0.0, 0.0});
        Geodetic       satellite = travel({0.0, 0.0, 0.0}, 45.0, coverage_radius(420.0, elevation));
        satellite.altitude       = 420.0;
        CHECK_NEAR(observer.look_at({to_earth_fixed(satellite), {}}).elevation, elevation, 0.2);
    }
}

TEST(the_sun_is_overhead_at_the_right_place)
{
    // Equinox, 2026-03-20 14:46 UTC: over the equator. Solstice, 2026-12-21 20:50 UTC: over the
    // tropic of Capricorn. The equation of time (-7.5 and +1.9 minutes) gives the longitudes.
    const Geodetic equinox = subsolar_point(utc_from_date(2026, 3, 20.0) + 14 * 3600 + 46 * 60);
    CHECK_NEAR(equinox.latitude, 0.0, 0.02);
    CHECK_NEAR(equinox.longitude, -(2.0 * 60.0 + 46.0 - 7.5) / 4.0, 0.1);
    const Geodetic solstice = subsolar_point(utc_from_date(2026, 12, 21.0) + 20 * 3600 + 50 * 60);
    CHECK_NEAR(solstice.latitude, -23.436, 0.01);
    CHECK_NEAR(solstice.longitude, -(8.0 * 60.0 + 50.0 + 1.9) / 4.0, 0.1);
}

TEST(positions_and_bearings_are_formatted)
{
    CHECK(format_position({29.5593, -95.09, 0.0}) == "29.5593 N, 95.0900 W");
    CHECK(format_position({-33.87, 151.21, 0.0}, 1) == "33.9 S, 151.2 E");
    CHECK(std::string(compass_point(0.0)) == "N");
    CHECK(std::string(compass_point(359.0)) == "N");
    CHECK(std::string(compass_point(45.0)) == "NE");
    CHECK(std::string(compass_point(202.9)) == "SSW");
}
